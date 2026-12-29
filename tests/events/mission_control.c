// Runs the Mission Control handlers with a simulated window list.

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <ApplicationServices/ApplicationServices.h>

#include "../../src/events/macos_capabilities.h"

#define EVENT_HANDLER(event_type) void EVENT_HANDLER_##event_type(void *context __unused, int param1 __unused)
#define debug(...) ((void)0)

enum event_type { MISSION_CONTROL_CHECK_FOR_EXIT = 1, MISSION_CONTROL_EXIT };
enum signal_type { SIGNAL_MISSION_CONTROL_ENTER = 1, SIGNAL_MISSION_CONTROL_EXIT };
enum mission_control_mode
{
    MISSION_CONTROL_MODE_INACTIVE,
    MISSION_CONTROL_MODE_SHOW,
    MISSION_CONTROL_MODE_SHOW_ALL_WINDOWS,
    MISSION_CONTROL_MODE_SHOW_FRONT_WINDOWS,
    MISSION_CONTROL_MODE_SHOW_DESKTOP
};

static enum mission_control_mode g_mission_control_mode;
static uint64_t mission_control_sid;
static struct { float menubar_opacity; } g_window_manager = { 1.0f };
static struct { uint64_t current_space_id; } g_space_manager;
static int g_event_loop, g_connection;

uint32_t g_macos_capabilities;
static const char *window_owner;
static int window_layer;
static int posted[4], post_count, enter_count, exit_count, correct_count, cancel_count;

static bool mission_control_is_active(void) { return g_mission_control_mode != MISSION_CONTROL_MODE_INACTIVE; }
static void space_navigation_snapshot_cancel(void) { ++cancel_count; }
static bool space_is_fullscreen(uint64_t sid) { return false; }
static void SLSSetMenuBarInsetAndAlpha(int cid, double u1, double u2, float alpha) {}
static void window_manager_correct_for_mission_control_changes(void *sm, void *wm) { ++correct_count; }

static void event_loop_post(void *event_loop, enum event_type type, void *context, int param1)
{
    assert(post_count < 4);
    posted[post_count++] = type;
}

static void event_signal_push(enum signal_type type, void *context)
{
    if (type == SIGNAL_MISSION_CONTROL_ENTER) ++enter_count;
    else ++exit_count;
}

// One window of another application, and one of the given owner and layer.
static CFArrayRef copy_window_list(CGWindowListOption option, CGWindowID relative_to)
{
    const char *owners[] = { "Finder", window_owner };
    int layers[] = { 19, window_layer };
    CFTypeRef windows[2];
    int count = window_owner ? 2 : 1;

    for (int i = 0; i < count; ++i) {
        CFStringRef owner = CFStringCreateWithCString(NULL, owners[i], kCFStringEncodingUTF8);
        CFNumberRef layer = CFNumberCreate(NULL, kCFNumberIntType, &layers[i]);
        const void *keys[] = { kCGWindowOwnerName, kCGWindowLayer };
        const void *values[] = { owner, layer };
        windows[i] = CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFRelease(owner);
        CFRelease(layer);
    }

    CFArrayRef list = CFArrayCreate(NULL, windows, count, &kCFTypeArrayCallBacks);
    for (int i = 0; i < count; ++i) CFRelease(windows[i]);
    return list;
}

#define CGWindowListCopyWindowInfo copy_window_list
#define dispatch_after(when, queue, ...) (__VA_ARGS__)()

#include "../../src/events/handlers/mission_control.c"

static void reset(void)
{
    g_macos_capabilities = macos_capabilities_of(27);
    g_mission_control_mode = MISSION_CONTROL_MODE_INACTIVE;
    mission_control_sid = 0;
    window_owner = NULL;
    post_count = enter_count = exit_count = correct_count = cancel_count = 0;
}

static void show(const char *owner, int layer) { window_owner = owner; window_layer = layer; }
static void enter(void) { EVENT_HANDLER_MISSION_CONTROL_ENTER(NULL, 0); }
static void check_for_exit(void) { EVENT_HANDLER_MISSION_CONTROL_CHECK_FOR_EXIT(NULL, 0); }

int main(void)
{
    // On macOS 27 the notification also follows a Space change, which has none
    // of Mission Control's windows and leaves a navigation effect alone.
    reset();
    enter();
    assert(!mission_control_is_active() && !post_count && !enter_count && !cancel_count);

    // Other windows of WindowManager and Dock are not Mission Control.
    show("WindowManager", 14);
    enter();
    show("Dock", 20);
    enter();
    assert(!mission_control_is_active() && !post_count && !enter_count);

    // Its shield is. The notification that closes it does not enter again.
    show("WindowManager", 19);
    enter();
    enter();
    assert(mission_control_is_active() && enter_count == 1 && cancel_count == 1);
    assert(post_count == 1 && posted[0] == MISSION_CONTROL_CHECK_FOR_EXIT);

    // It ends when the shield is gone, once, and corrects the layout.
    check_for_exit();
    assert(post_count == 2 && posted[1] == MISSION_CONTROL_CHECK_FOR_EXIT);
    show(NULL, 0);
    check_for_exit();
    assert(post_count == 3 && posted[2] == MISSION_CONTROL_EXIT);
    EVENT_HANDLER_MISSION_CONTROL_EXIT(NULL, 0);
    check_for_exit();
    assert(!mission_control_is_active() && post_count == 3);
    assert(exit_count == 1 && correct_count == 1);

    // Releases that give it a Space of its own are followed through that.
    reset();
    mission_control_sid = 40;
    show("WindowManager", 19);
    enter();
    assert(!enter_count && !post_count);

    // Before macOS 11.3 the notification is only Mission Control's, whose
    // windows belong to Dock.
    reset();
    g_macos_capabilities = macos_capabilities_of(11);
    enter();
    assert(mission_control_is_active() && enter_count == 1);
    show("Dock", 18);
    check_for_exit();
    assert(post_count == 2 && posted[1] == MISSION_CONTROL_CHECK_FOR_EXIT);
    show("WindowManager", 19);
    check_for_exit();
    assert(post_count == 3 && posted[2] == MISSION_CONTROL_EXIT);

    puts("mission control: on macOS 27 it is open while its shield is on screen");
    return 0;
}
