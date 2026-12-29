// Exercise the production callsites with the system calls they make replaced.
#define TEST_IPC_PORT 123

struct test_ipc_payload {
    uint32_t event;
    uint32_t count;
    uint32_t proxy_wid[512];
    uint32_t real_wid[512];
};

static int test_ipc_lookup_count;
static int test_ipc_send_count;
static int test_ipc_deallocate_count;
static int test_ipc_wait_count;
static bool test_ipc_lookup_fails;
static bool test_ipc_send_fails;
static bool test_ipc_bad_size;
static struct test_ipc_payload test_ipc_payloads[4];

kern_return_t bootstrap_look_up(mach_port_t bootstrap, const name_t service, mach_port_t *port)
{
    ++test_ipc_lookup_count;
    if (test_ipc_lookup_fails) return KERN_FAILURE;
    *port = TEST_IPC_PORT;
    return KERN_SUCCESS;
}

mach_msg_return_t mach_msg(mach_msg_header_t *header, mach_msg_option_t option, mach_msg_size_t send_size,
                           mach_msg_size_t receive_size, mach_port_name_t receive_name,
                           mach_msg_timeout_t timeout, mach_port_name_t notify)
{
    if (header->msgh_remote_port != TEST_IPC_PORT) {
        return TEST_SYSTEM(mach_msg)(header, option, send_size, receive_size, receive_name, timeout, notify);
    }

    // As mach_send lays it out.
    struct {
        mach_msg_header_t header;
        mach_msg_size_t descriptor_count;
        mach_msg_ool_descriptor_t descriptor;
    } *message = (void *) header;

    if (send_size != sizeof(*message) || message->descriptor_count != 1 ||
        message->descriptor.size != sizeof(struct test_ipc_payload)) {
        test_ipc_bad_size = true;
    } else if (test_ipc_send_count < array_count(test_ipc_payloads)) {
        memcpy(&test_ipc_payloads[test_ipc_send_count], message->descriptor.address, sizeof(struct test_ipc_payload));
    }
    ++test_ipc_send_count;

    // The caller of mach_send still owns the port it looked up, sent or not.
    return test_ipc_send_fails ? MACH_SEND_INVALID_DEST : MACH_MSG_SUCCESS;
}

kern_return_t mach_port_deallocate(ipc_space_t task, mach_port_name_t port)
{
    if (port != TEST_IPC_PORT) return TEST_SYSTEM(mach_port_deallocate)(task, port);
    ++test_ipc_deallocate_count;
    return KERN_SUCCESS;
}

int usleep(useconds_t duration)
{
    __atomic_add_fetch(&test_ipc_wait_count, 1, __ATOMIC_RELAXED);
    return TEST_SYSTEM(usleep)(duration);
}

static void test_ipc_reset(void)
{
    test_ipc_lookup_count = 0;
    test_ipc_send_count = 0;
    test_ipc_deallocate_count = 0;
    test_ipc_wait_count = 0;
    test_ipc_lookup_fails = false;
    test_ipc_send_fails = false;
    test_ipc_bad_size = false;
    memset(test_ipc_payloads, 0, sizeof(test_ipc_payloads));
}

TEST_FUNC(jankyborders_resource_lifetime,
    mach_port_t saved_port = g_bs_port;
    g_bs_port = 1;
    struct window_animation animations[1025] = {0};
    for (int i = 0; i < array_count(animations); ++i) {
        animations[i].proxy.id = 10000 + i;
        animations[i].wid = 20000 + i;
    }

    test_ipc_reset();
    test_ipc_lookup_fails = true;
    unit_window_manager_notify_jankyborders(animations, 1, 1325, false, true);
    TEST_CHECK(test_ipc_send_count, 0);
    TEST_CHECK(test_ipc_deallocate_count, 0);
    TEST_CHECK(test_ipc_wait_count, 0);

    test_ipc_reset();
    test_ipc_send_fails = true;
    unit_window_manager_notify_jankyborders(animations, 1, 1325, false, true);
    TEST_CHECK(test_ipc_send_count, 1);
    TEST_CHECK(test_ipc_deallocate_count, 1);
    TEST_CHECK(test_ipc_wait_count, 1);

    test_ipc_reset();
    unit_window_manager_notify_jankyborders(animations, 0, 1325, false, false);
    TEST_CHECK(test_ipc_send_count, 1);
    TEST_CHECK(test_ipc_payloads[0].count, 0);
    TEST_CHECK(test_ipc_deallocate_count, 1);

    test_ipc_reset();
    animations[0].skip = true;
    unit_window_manager_notify_jankyborders(animations, 1, 1325, true, false);
    TEST_CHECK(test_ipc_send_count, 1);
    TEST_CHECK(test_ipc_payloads[0].count, 0);
    TEST_CHECK(test_ipc_deallocate_count, 1);
    animations[0].skip = false;

    test_ipc_reset();
    animations[1].skip = true;
    unit_window_manager_notify_jankyborders(animations, 1025, 1326, true, true);
    TEST_CHECK(test_ipc_lookup_count, 1);
    TEST_CHECK(test_ipc_send_count, 2);
    TEST_CHECK(test_ipc_deallocate_count, 1);
    TEST_CHECK(test_ipc_wait_count, 1);
    TEST_CHECK(test_ipc_bad_size, false);
    TEST_CHECK(test_ipc_payloads[0].event, 1326);
    TEST_CHECK(test_ipc_payloads[0].count, 512);
    TEST_CHECK(test_ipc_payloads[1].count, 512);
    TEST_CHECK(test_ipc_payloads[0].proxy_wid[0], 10000);
    TEST_CHECK(test_ipc_payloads[0].proxy_wid[1], 10002);
    TEST_CHECK(test_ipc_payloads[1].real_wid[511], 21024);

    test_ipc_reset();
    animations[1].skip = false;
    unit_window_manager_notify_jankyborders(animations, 1025, 1325, false, false);
    TEST_CHECK(test_ipc_send_count, 3);
    TEST_CHECK(test_ipc_payloads[0].count, 512);
    TEST_CHECK(test_ipc_payloads[1].count, 512);
    TEST_CHECK(test_ipc_payloads[2].count, 1);
    TEST_CHECK(test_ipc_payloads[2].real_wid[0], 21024);
    TEST_CHECK(test_ipc_deallocate_count, 1);

    test_ipc_reset();
    for (int i = 0; i < 20; ++i) {
        unit_window_manager_notify_jankyborders(animations, 1, 1325, false, false);
    }
    TEST_CHECK(test_ipc_lookup_count, 20);
    TEST_CHECK(test_ipc_send_count, 20);
    TEST_CHECK(test_ipc_deallocate_count, 20);
    g_bs_port = saved_port;
)

static int test_mouse_create_count;
static int test_mouse_release_count;
static int test_mouse_invalidate_count;
static int test_mouse_add_count;
static int test_mouse_remove_count;
static int test_mouse_disable_count;
static bool test_mouse_create_fails;
static bool test_mouse_tap_disabled;
static bool test_mouse_source_fails;

#define TEST_MOUSE_TAP ((CFMachPortRef) (uintptr_t) 0x100)
#define TEST_MOUSE_SOURCE ((CFRunLoopSourceRef) (uintptr_t) 0x200)

CFMachPortRef CGEventTapCreate(CGEventTapLocation tap, CGEventTapPlacement place, CGEventTapOptions options,
                               CGEventMask events, CGEventTapCallBack callback, void *context)
{
    ++test_mouse_create_count;
    return test_mouse_create_fails ? NULL : TEST_MOUSE_TAP;
}

bool CGEventTapIsEnabled(CFMachPortRef tap)
{
    return !test_mouse_tap_disabled;
}

void CGEventTapEnable(CFMachPortRef tap, bool enable)
{
    if (!enable) ++test_mouse_disable_count;
}

CFRunLoopSourceRef CFMachPortCreateRunLoopSource(CFAllocatorRef allocator, CFMachPortRef port, CFIndex order)
{
    return test_mouse_source_fails ? NULL : TEST_MOUSE_SOURCE;
}

void CFMachPortInvalidate(CFMachPortRef port)
{
    if (port == TEST_MOUSE_TAP) ++test_mouse_invalidate_count;
}

void CFRelease(CFTypeRef value)
{
    if (value == TEST_MOUSE_TAP || value == TEST_MOUSE_SOURCE) {
        ++test_mouse_release_count;
    } else {
        TEST_SYSTEM(CFRelease)(value);
    }
}

void CFRunLoopAddSource(CFRunLoopRef loop, CFRunLoopSourceRef source, CFRunLoopMode mode)
{
    if (source == TEST_MOUSE_SOURCE) {
        ++test_mouse_add_count;
    } else {
        TEST_SYSTEM(CFRunLoopAddSource)(loop, source, mode);
    }
}

void CFRunLoopRemoveSource(CFRunLoopRef loop, CFRunLoopSourceRef source, CFRunLoopMode mode)
{
    if (source == TEST_MOUSE_SOURCE) {
        ++test_mouse_remove_count;
    } else {
        TEST_SYSTEM(CFRunLoopRemoveSource)(loop, source, mode);
    }
}

TEST_FUNC(mouse_tap_resource_lifetime,
    struct mouse_state state = {0};
    test_mouse_create_count = test_mouse_release_count = test_mouse_invalidate_count = 0;
    test_mouse_add_count = test_mouse_remove_count = test_mouse_disable_count = 0;

    test_mouse_create_fails = true;
    TEST_CHECK(mouse_handler_begin(&state, 0), false);
    TEST_CHECK(state.handle == NULL, true);
    test_mouse_create_fails = false;

    test_mouse_tap_disabled = true;
    TEST_CHECK(mouse_handler_begin(&state, 0), false);
    TEST_CHECK(state.handle == NULL, true);
    TEST_CHECK(state.runloop_source == NULL, true);
    TEST_CHECK(test_mouse_invalidate_count, 1);
    TEST_CHECK(test_mouse_release_count, 1);
    mouse_handler_end(&state);
    TEST_CHECK(test_mouse_release_count, 1);
    test_mouse_tap_disabled = false;

    test_mouse_source_fails = true;
    TEST_CHECK(mouse_handler_begin(&state, 0), false);
    TEST_CHECK(state.handle == NULL, true);
    TEST_CHECK(state.runloop_source == NULL, true);
    TEST_CHECK(test_mouse_invalidate_count, 2);
    TEST_CHECK(test_mouse_release_count, 2);
    test_mouse_source_fails = false;

    TEST_CHECK(mouse_handler_begin(&state, 0), true);
    TEST_CHECK(mouse_handler_begin(&state, 0), true);
    TEST_CHECK(test_mouse_create_count, 4);
    TEST_CHECK(test_mouse_add_count, 1);
    mouse_handler_end(&state);
    TEST_CHECK(state.handle == NULL, true);
    TEST_CHECK(state.runloop_source == NULL, true);
    TEST_CHECK(test_mouse_remove_count, 1);
    TEST_CHECK(test_mouse_disable_count, 1);
    TEST_CHECK(test_mouse_invalidate_count, 3);
    TEST_CHECK(test_mouse_release_count, 4);
    mouse_handler_end(&state);
    TEST_CHECK(test_mouse_release_count, 4);
)

// Releasing a process starts by dropping its observations, on this thread.
static int test_process_release_count;
static bool test_process_released_on_main;

void workspace_application_destroy_running_ns_application(void *context, struct process *process)
{
    test_process_released_on_main = pthread_main_np();
    ++test_process_release_count;
}

static void *test_process_destroy(void *process)
{
    process_destroy(process);
    return NULL;
}

// The event loop drops a process while the main thread, here, is still inside a
// notification that reads it.
TEST_FUNC(process_lifetime,
    struct process *process = calloc(1, sizeof(struct process));
    assert(process);
    process->name = strdup("process");
    process->pid = 77;

    pthread_t event_loop;
    assert(pthread_create(&event_loop, NULL, test_process_destroy, process) == 0);
    pthread_join(event_loop, NULL);

    TEST_CHECK(test_process_release_count, 0);
    if (test_process_release_count == 0) TEST_CHECK(process->pid, 77);

    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true);
    TEST_CHECK(test_process_release_count, 1);
    TEST_CHECK(test_process_released_on_main, true);
)
