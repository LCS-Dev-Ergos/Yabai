// Owns the event queue consumer, shared event flags and handler dispatch. The
// handlers are in handlers/, compiled as handlers.m, and run on this thread.

struct event_loop g_event_loop;
volatile bool __pending_window_focus;
volatile uint32_t __pending_window_focus_id;
volatile bool __pending_gesture;
volatile bool __pending_synthesized_gesture;
volatile uint64_t __last_gesture_time;
volatile uint64_t __last_cmd_tab_time;

static void *event_loop_run(void *context)
{
    struct event event;
    struct event_loop *event_loop = context;

    while (event_loop->is_running) {
        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];

        while (event_queue_pop(&event_loop->queue, &event)) {
            profile_begin();

            uint64_t started = read_os_timer();

            switch (event.type) {
#define EVENT_TYPE_ENTRY(value) case value: EVENT_HANDLER_##value(event.context, event.param1); break;
                EVENT_TYPE_LIST
#undef EVENT_TYPE_ENTRY
            }

            event_signal_flush();
            ts_reset();
            event_loop_trace(event.type, started);

            profile_end_and_print();
        }

        [pool drain];
        dispatch_semaphore_wait(event_loop->semaphore, DISPATCH_TIME_FOREVER);
    }

    return NULL;
}

// What a dropped event carries is released here, as its handler would have.
static void event_loop_release_dropped(struct event *event)
{
    switch (event->type) {
    case WINDOW_CREATED:
    case MOUSE_DOWN:
    case MOUSE_UP:
    case MOUSE_DRAGGED:
    case MOUSE_MOVED:
        if (event->context) CFRelease(event->context);
        break;
    case DAEMON_MESSAGE:
        message_loop_dropped(event->param1);
        break;
    default:
        break;
    }
}

void event_loop_post(struct event_loop *event_loop, enum event_type type, void *context, int param1)
{
    struct event replaced;
    uint32_t capacity;

    // Consecutive mouse moves keep only the latest; its handler releases the
    // event it is given, and we release the one it replaced. The move it
    // replaced was still queued, so its wake-up is still due: one more would
    // only wake the event loop to an empty queue.
    struct event event = { .type = type, .param1 = param1, .context = context };
    enum event_queue_result result = event_queue_push(&event_loop->queue, event, type == MOUSE_MOVED, &replaced, &capacity);

    if (result == EVENT_QUEUE_MERGED) {
        CFRelease(replaced.context);
        return;
    } else if (result == EVENT_QUEUE_GREW) {
        warn("%s: the event loop is falling behind, its queue now holds %u events\n", __FUNCTION__, capacity);
    } else if (result == EVENT_QUEUE_FULL) {
        warn("%s: could not grow the event queue, event %d dropped\n", __FUNCTION__, type);
        event_loop_release_dropped(&event);
        return;
    }

    dispatch_semaphore_signal(event_loop->semaphore);
}

// The wake-ups go through a semaphore of this process alone. A named one
// lives in a namespace every local account shares: a process that opened the
// name first could take our wake-ups, or keep us from starting.
static bool event_loop_init(struct event_loop *event_loop)
{
    if (!event_queue_init(&event_loop->queue, EVENT_QUEUE_CAPACITY)) return false;

    event_loop->semaphore = dispatch_semaphore_create(0);
    return event_loop->semaphore != NULL;
}

bool event_loop_begin(struct event_loop *event_loop)
{
    if (!event_loop_init(event_loop)) return false;

    event_loop->is_running = true;
    if (pthread_create(&event_loop->thread, NULL, &event_loop_run, event_loop) != 0) {
        event_loop->is_running = false;
        return false;
    }

    return true;
}
