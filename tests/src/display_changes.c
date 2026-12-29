// Which event a change of the displays posts. CoreGraphics reports a display
// that starts or stops mirroring another one with flags of its own, along with
// the ones for a move.
static CGDirectDisplayID test_display_mirrors;

CGDirectDisplayID CGDisplayMirrorsDisplay(CGDirectDisplayID display)
{
    return test_display_mirrors;
}

// The event posted for display 3, or -1 for none.
static int test_display_change(CGDisplayChangeSummaryFlags flags, CGDirectDisplayID mirrors)
{
    struct event event;
    test_display_mirrors = mirrors;
    display_handler(3, flags, NULL);
    if (!event_queue_pop(&g_event_loop.queue, &event)) return -1;
    return (uint32_t)(intptr_t) event.context == 3 ? (int) event.type : -2;
}

TEST_FUNC(display_changes,
    struct event_loop saved_event_loop = g_event_loop;
    memset(&g_event_loop, 0, sizeof(g_event_loop));
    TEST_CHECK(unit_event_loop_init(&g_event_loop), true);

    TEST_CHECK(test_display_change(kCGDisplayBeginConfigurationFlag, 0), -1);
    TEST_CHECK(test_display_change(kCGDisplayAddFlag, 0), DISPLAY_ADDED);
    TEST_CHECK(test_display_change(kCGDisplayRemoveFlag, 0), DISPLAY_REMOVED);
    TEST_CHECK(test_display_change(kCGDisplayMovedFlag | kCGDisplaySetModeFlag, 0), DISPLAY_MOVED);
    TEST_CHECK(test_display_change(kCGDisplayDesktopShapeChangedFlag, 0), DISPLAY_RESIZED);

    // As macOS 27.4 reports them.
    TEST_CHECK(test_display_change(0x140a, 1), DISPLAY_REMOVED);
    TEST_CHECK(test_display_change(0x180a, 0), DISPLAY_ADDED);

    // The display that the others mirror keeps its Spaces.
    TEST_CHECK(test_display_change(kCGDisplayMirrorFlag | kCGDisplayDesktopShapeChangedFlag, 0), DISPLAY_RESIZED);

    free(g_event_loop.queue.events);
    pthread_mutex_destroy(&g_event_loop.queue.lock);
    dispatch_release(g_event_loop.semaphore);
    g_event_loop = saved_event_loop;
)
