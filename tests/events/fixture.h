// Runs the Space handlers with simulated SkyLight and CoreFoundation calls.

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../src/events/macos_capabilities.h"

#define EVENT_HANDLER(event_type) void EVENT_HANDLER_##event_type(void *context __unused, int param1 __unused)
#define debug(...) ((void)0)

// CoreFoundation strings are C strings here; CFRelease only counts.
typedef const char *CFStringRef;
#define CFSTR(text) (text)

enum event_type { MISSION_CONTROL_SHOW_ALL_WINDOWS = 1, MISSION_CONTROL_EXIT };
enum signal_type { SIGNAL_SPACE_CREATED = 1, SIGNAL_SPACE_DESTROYED, SIGNAL_SPACE_CHANGED };

struct view { int root; };
struct window { uint32_t id; };

static struct
{
    int view;
    uint64_t current_space_id, last_space_id;
} g_space_manager;
static struct { float menubar_opacity; } g_window_manager;
static int g_mouse_state, g_event_loop, g_connection;

static volatile bool __pending_synthesized_gesture;

uint32_t g_macos_capabilities;
static uint64_t overlay_sid;
static int space_type;
static CFStringRef space_name;
static int names_copied, names_released;
static int posted[4], post_count, signal_count;
static struct view found_view;

static bool space_navigation_snapshot_owns_space(uint64_t sid) { return sid == overlay_sid; }
static void space_navigation_snapshot_space_changed(void) {}
static int SLSSpaceGetType(int cid, uint64_t sid) { return space_type; }
static void SLSSetMenuBarInsetAndAlpha(int cid, double u1, double u2, float alpha) {}

static CFStringRef SLSSpaceCopyName(int cid, uint64_t sid)
{
    if (space_name) ++names_copied;
    return space_name;
}

static bool CFEqual(CFStringRef a, CFStringRef b) { return strcmp(a, b) == 0; }
static void CFRelease(CFStringRef value) { ++names_released; }

static void event_loop_post(void *event_loop, enum event_type type, void *context, int param1)
{
    assert(post_count < 4);
    posted[post_count++] = type;
}

static void event_signal_push(enum signal_type type, void *context) { ++signal_count; }

static struct view *space_manager_find_view(void *sm, uint64_t sid) { return &found_view; }
static void space_manager_remove_label_for_space(void *sm, uint64_t sid) {}
static bool space_manager_refresh_application_windows(void *sm) { return false; }
static void *table_find(void *table, void *key) { return NULL; }
static void table_remove(void *table, void *key) {}
static void view_destroy(struct view *view) {}
#define free(memory) ((void)(memory))
static bool view_is_invalid(struct view *view) { return false; }
static void view_update(struct view *view) {}
static bool view_is_dirty(struct view *view) { return false; }
enum { VIEW_IS_DIRTY = 1 };
static void view_clear_flag(struct view *view, int flag) {}
static void window_node_flush(int node) {}
static uint32_t display_manager_active_display_id(void) { return 1; }
static uint64_t display_space_id(uint32_t did) { return 7; }
static bool space_is_fullscreen(uint64_t sid) { return false; }
static bool space_is_user(uint64_t sid) { return true; }
static bool mission_control_is_active(void) { return false; }
static struct window *window_manager_focused_window(void *wm) { return NULL; }
static bool window_manager_find_lost_focused_event(void *wm, uint32_t id) { return false; }
static void window_manager_remove_lost_focused_event(void *wm, uint32_t id) {}
static void window_did_receive_focus(void *wm, void *ms, struct window *window) {}
static void window_manager_validate_and_check_for_windows_on_space(void *sm, void *wm, uint64_t sid) {}

#include "../../src/events/handlers/spaces.c"

static void reset(void)
{
    g_macos_capabilities = macos_capabilities_of(27);
    overlay_sid = 0;
    space_type = 3;
    space_name = "SpacesBarWindowController";
    names_copied = names_released = 0;
    post_count = signal_count = 0;
    __pending_synthesized_gesture = false;
    g_window_manager.menubar_opacity = 1.0f;
}

static void create(uint64_t sid) { EVENT_HANDLER_SLS_SPACE_CREATED((void *)(intptr_t) sid, 0); }
static void destroy(uint64_t sid) { EVENT_HANDLER_SLS_SPACE_DESTROYED((void *)(intptr_t) sid, 0); }
