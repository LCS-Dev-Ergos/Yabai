// Mission Control entry, mode changes and exit.
// Runs on the event-loop thread.

static EVENT_HANDLER(MISSION_CONTROL_SHOW_ALL_WINDOWS)
{
    space_navigation_snapshot_cancel();
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_FRONT_WINDOWS)
{
    space_navigation_snapshot_cancel();
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_SHOW_DESKTOP)
{
    space_navigation_snapshot_cancel();
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW_DESKTOP;
    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

// Whether the window Mission Control and App Expose keep on screen is there.
// WindowManager draws it on macOS 27, Dock did before.
static bool mission_control_window_is_visible(void)
{
    CFArrayRef window_list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, 0);
    if (!window_list) return false;

    bool window_manager = macos_has(MACOS_MISSION_CONTROL_WINDOW_MANAGER);
    CFStringRef expected_owner = window_manager ? CFSTR("WindowManager") : CFSTR("Dock");
    int expected_layer = window_manager ? 19 : 18;
    int window_count = CFArrayGetCount(window_list);
    bool found = false;

    for (int i = 0; i < window_count && !found; ++i) {
        CFDictionaryRef dictionary = CFArrayGetValueAtIndex(window_list, i);

        // Dock's was told apart by its missing name; WindowManager's has one,
        // shown only to processes allowed to record the screen.
        if (!window_manager && CFDictionaryGetValue(dictionary, kCGWindowName)) continue;

        CFStringRef owner = CFDictionaryGetValue(dictionary, kCGWindowOwnerName);
        CFNumberRef layer_ref = CFDictionaryGetValue(dictionary, kCGWindowLayer);
        if (!owner || !layer_ref) continue;

        int layer = 0;
        CFNumberGetValue(layer_ref, kCFNumberIntType, &layer);
        found = layer == expected_layer && CFEqual(owner, expected_owner);
    }

    CFRelease(window_list);
    return found;
}

static EVENT_HANDLER(MISSION_CONTROL_ENTER)
{
    // The notification behind this event on macOS 27 also reports Space changes
    // and the end of Mission Control. Where Mission Control has a Space of its
    // own, that one is followed instead, see SLS_SPACE_CREATED.
    if (macos_has(MACOS_MISSION_CONTROL_WINDOW_MANAGER) &&
        (mission_control_is_active() || mission_control_sid || !mission_control_window_is_visible())) return;

    space_navigation_snapshot_cancel();
    debug("%s:\n", __FUNCTION__);
    g_mission_control_mode = MISSION_CONTROL_MODE_SHOW;

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        event_loop_post(&g_event_loop, MISSION_CONTROL_CHECK_FOR_EXIT, NULL, 0);
    });

    event_signal_push(SIGNAL_MISSION_CONTROL_ENTER, (void*)(uintptr_t)g_mission_control_mode);
}

static EVENT_HANDLER(MISSION_CONTROL_CHECK_FOR_EXIT)
{
    if (!mission_control_is_active()) return;

    if (mission_control_window_is_visible()) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.1f * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            event_loop_post(&g_event_loop, MISSION_CONTROL_CHECK_FOR_EXIT, NULL, 0);
        });
    } else {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 0.0f), dispatch_get_main_queue(), ^{
            event_loop_post(&g_event_loop, MISSION_CONTROL_EXIT, NULL, 0);
        });
    }
}

static EVENT_HANDLER(MISSION_CONTROL_EXIT)
{
    debug("%s:\n", __FUNCTION__);

    if (g_window_manager.menubar_opacity != 1.0f) {
        float alpha = space_is_fullscreen(g_space_manager.current_space_id) ? 1.0f : g_window_manager.menubar_opacity;
        SLSSetMenuBarInsetAndAlpha(g_connection, 0, 1, alpha);
    }

    if (g_mission_control_mode == MISSION_CONTROL_MODE_SHOW || g_mission_control_mode == MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS) {
        window_manager_correct_for_mission_control_changes(&g_space_manager, &g_window_manager);
    }

    event_signal_push(SIGNAL_MISSION_CONTROL_EXIT, (void*)(uintptr_t)g_mission_control_mode);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
}
