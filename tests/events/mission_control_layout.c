// Runs the layout correction that follows Mission Control with simulated
// Spaces: 1 is visible, 2 is not.

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum { VIEW_BSP, VIEW_FLOAT };
enum { VIEW_IS_VALID = 1, VIEW_IS_DIRTY = 2 };
enum { LAYER_NORMAL, LAYER_BELOW };

struct window { uint32_t id; };
struct view { uint64_t sid; int layout, flags, root; };
struct space_manager { int unused; };
struct window_manager { float window_animation_duration; };

static struct view views[3];
static int update_count, flush_count, updates_at_flush;

static bool view_is_invalid(struct view *view) { return !(view->flags & VIEW_IS_VALID); }
static bool view_is_dirty(struct view *view) { return view->flags & VIEW_IS_DIRTY; }
static void view_set_flag(struct view *view, int flag) { view->flags |= flag; }
static void view_clear_flag(struct view *view, int flag) { view->flags &= ~flag; }
static void view_update(struct view *view) { ++update_count; view->flags |= VIEW_IS_VALID | VIEW_IS_DIRTY; }
static void window_node_flush(int root) { ++flush_count; updates_at_flush = update_count; }

static struct view *space_manager_find_view(struct space_manager *sm, uint64_t sid) { return &views[sid]; }
static void space_manager_mark_view_invalid(struct space_manager *sm, uint64_t sid) { views[sid].flags &= ~VIEW_IS_VALID; }
static void space_manager_refresh_view(struct space_manager *sm, uint64_t sid) {}
static bool space_is_visible(uint64_t sid) { return sid == 1; }
static bool space_is_user(uint64_t sid) { return true; }
static uint64_t display_space_id(uint32_t did) { return 1; }

static uint32_t *display_manager_active_display_list(int *count)
{
    static uint32_t displays[] = { 1 };
    *count = 1;
    return displays;
}

static uint64_t *display_space_list(uint32_t did, int *count)
{
    static uint64_t spaces[] = { 1, 2 };
    *count = 2;
    return spaces;
}

// No window moved: only the validity of the views matters here.
static uint32_t *space_window_list(uint64_t sid, int *count, bool include_minimized) { *count = 0; return NULL; }
static uint32_t *view_find_window_list(struct view *view, int *count) { *count = 0; return NULL; }
static struct window *window_manager_find_window(struct window_manager *wm, uint32_t id) { return NULL; }
static struct view *window_manager_find_managed_window(struct window_manager *wm, struct window *window) { return NULL; }
static bool window_manager_should_manage_window(struct window *window) { return false; }
static void window_manager_adjust_layer(struct window *window, int layer) {}
static void window_manager_add_managed_window(struct window_manager *wm, struct window *window, struct view *view) {}
static void window_manager_remove_managed_window(struct window_manager *wm, uint32_t id) {}
static void window_manager_purify_window(struct window_manager *wm, struct window *window) {}
static void view_remove_window_node(struct view *view, struct window *window) {}
static void *view_add_window_node(struct view *view, struct window *window) { return NULL; }

#include "../../src/windows/window_manager/spaces.c"

static struct window_manager wm = { 0.2f };

static void leave_mission_control(int layout, int flags)
{
    views[1] = (struct view) { .sid = 1, .layout = layout, .flags = flags };
    views[2] = (struct view) { .sid = 2, .layout = VIEW_BSP, .flags = VIEW_IS_VALID };
    update_count = flush_count = updates_at_flush = 0;
    window_manager_correct_for_mission_control_changes(NULL, &wm);
}

int main(void)
{
    // The Space reached from Mission Control had a stale layout.
    leave_mission_control(VIEW_BSP, 0);
    assert(update_count == 1 && flush_count == 1 && updates_at_flush == 1);
    assert(views[1].flags == VIEW_IS_VALID && view_is_invalid(&views[2]));
    assert(wm.window_animation_duration == 0.2f);

    // Nothing to do for a current layout, nor for a floating Space.
    leave_mission_control(VIEW_BSP, VIEW_IS_VALID);
    assert(!update_count && !flush_count);
    leave_mission_control(VIEW_FLOAT, 0);
    assert(!update_count && !flush_count);

    puts("mission control layout: a stale Space reached from it is laid out again");
    return 0;
}
