// Window animations, see src/windows/window_manager/animation.c, with SkyLight,
// Dock, JankyBorders and the display link simulated: no request to Dock or
// JankyBorders holds the animation lock, a replaced animation's frames race
// with nothing (run under thread-sanitize), an unknown easing is linear, and
// an animation that cannot be set up moves its windows directly.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreVideo/CoreVideo.h>
#include <assert.h>
#include <mach/mach.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TIME_BODY(label, c) c
#define TIME_FUNCTION
#define lerp(a, t, b) (((1.0-t)*a) + (t*b))

#define ANIMATION_EASING_TYPE_LIST ANIMATION_EASING_TYPE_ENTRY(ease_linear)
enum { ease_linear_type };
static float ease_linear(float t) { return t; }

struct application { void *ref; };
struct window { struct application *application; void *ref; uint32_t id; };

struct window_capture
{
    struct window *window;
    float x, y, w, h;
};

struct window_proxy
{
    uint32_t id;
    CGContextRef context;
    float tx, ty, tw, th;
    CGRect frame;
    int level;
    int sub_level;
    CGImageRef image;
};

struct window_animation
{
    struct window *window;
    uint32_t wid;
    float x, y, w, h;
    int cid;
    struct window_proxy proxy;
    volatile bool skip;
};

struct window_animation_context
{
    int animation_connection;
    int animation_easing;
    float animation_duration;
    uint64_t animation_clock;
    struct window_animation *animation_list;
    int animation_count;
};

// The animation table, keyed by window id.
struct test_table { struct window_animation *entries[8]; };

static void *table_find(struct test_table *table, uint32_t *wid)
{
    for (int i = 0; i < 8; ++i) {
        if (table->entries[i] && table->entries[i]->wid == *wid) return table->entries[i];
    }
    return NULL;
}

static void table_add(struct test_table *table, uint32_t *wid, struct window_animation *animation)
{
    if (table_find(table, wid)) return;
    for (int i = 0; i < 8; ++i) {
        if (!table->entries[i]) { table->entries[i] = animation; return; }
    }
    assert(!"animation table full");
}

static void table_remove(struct test_table *table, uint32_t *wid)
{
    for (int i = 0; i < 8; ++i) {
        if (table->entries[i] && table->entries[i]->wid == *wid) table->entries[i] = NULL;
    }
}

static struct
{
    pthread_mutex_t window_animations_lock;
    struct test_table window_animations_table;
    float window_animation_duration;
    int window_animation_easing;
} g_window_manager = { .window_animations_lock = PTHREAD_MUTEX_INITIALIZER };

static double g_cv_host_clock_frequency = 1.0;
static mach_port_t g_bs_port;

static void *ts_alloc_list_memory(size_t size)
{
    static char memory[4096];
    assert(size <= sizeof(memory));
    return memory;
}
#define ts_alloc_list(type, count) ((type *) ts_alloc_list_memory(sizeof(type) * (count)))

// Waiting on Dock or JankyBorders while the animation lock is held keeps the
// event loop from starting another animation for as long as it takes.
static int requests;
static _Thread_local bool holding_lock;

static int test_lock(pthread_mutex_t *mutex)
{
    int result = pthread_mutex_lock(mutex);
    holding_lock = true;
    return result;
}

static int test_unlock(pthread_mutex_t *mutex)
{
    holding_lock = false;
    return pthread_mutex_unlock(mutex);
}

static void expect_lock_free(void)
{
    ++requests;
    assert(!holding_lock);
}

static kern_return_t test_bootstrap_look_up(mach_port_t *port) { *port = 1; return KERN_SUCCESS; }
static void test_mach_send(void) { ++requests; }
static void test_usleep(void) { expect_lock_free(); }
#define bootstrap_look_up(bootstrap, name, port) test_bootstrap_look_up(port)
#define mach_send(port, data, size) test_mach_send()
#define mach_port_deallocate(task, port) KERN_SUCCESS
#define usleep(usec) test_usleep()

static int swaps_in, swaps_out;
static bool scripting_addition_swap_window_proxy_in(struct window_animation *list, int count) { ++swaps_in; return true; }
static bool scripting_addition_swap_window_proxy_out(struct window_animation *list, int count) { ++swaps_out; expect_lock_free(); return true; }

// SkyLight: windows 1 and 2 sit at (10, 20), 100 x 50. Captures fail, so
// proxies have no window of their own, as when a capture is refused.
static bool fail_connection;
static int connections;

static CGError SLSNewConnection(int zero, int *cid) { if (fail_connection) return kCGErrorFailure; *cid = 7; ++connections; return kCGErrorSuccess; }
static CGError SLSReleaseConnection(int cid) { --connections; return kCGErrorSuccess; }
static CGError SLSGetWindowBounds(int cid, uint32_t wid, CGRect *frame) { *frame = CGRectMake(10, 20, 100, 50); return kCGErrorSuccess; }
static CGError SLSGetWindowAlpha(int cid, uint32_t wid, float *alpha) { *alpha = 1.0f; return kCGErrorSuccess; }
static CFArrayRef SLSHWCaptureWindowList(int cid, uint32_t *list, int count, uint32_t options) { return NULL; }
static CGError SLSDisableUpdate(int cid) { return kCGErrorSuccess; }
static CGError SLSReenableUpdate(int cid) { return kCGErrorSuccess; }
static CFTypeRef SLSTransactionCreate(int cid) { return CFArrayCreate(NULL, NULL, 0, NULL); }
static CGError SLSTransactionCommit(CFTypeRef transaction, int synchronous) { return kCGErrorSuccess; }
static CGError SLSTransactionSetWindowTransform(CFTypeRef transaction, uint32_t wid, int a, int b, CGAffineTransform t) { return kCGErrorSuccess; }
static CGError SLSTransactionSetWindowAlpha(CFTypeRef transaction, uint32_t wid, float alpha) { return kCGErrorSuccess; }
static CGError SLSTransactionSetWindowSystemAlpha(CFTypeRef transaction, uint32_t wid, float alpha) { return kCGErrorSuccess; }
static CGError SLSTransactionOrderWindowGroup(CFTypeRef transaction, uint32_t wid, int order, uint32_t relative) { return kCGErrorSuccess; }
static CGError SLSReleaseWindow(int cid, uint32_t wid) { return kCGErrorSuccess; }
static int window_level(uint32_t wid) { return 0; }
static int window_sub_level(uint32_t wid) { return 0; }
static CGImageRef cgimage_restore_alpha(CGImageRef image) { return image; }

// Never reached: proxies without an image create no window.
#define CGSNewRegionWithRect(...) abort()
#define CGRegionCreateEmptyRegion() (abort(), (CFTypeRef) NULL)
#define SLSNewWindowWithOpaqueShapeAndContext(...) abort()
#define sls_window_disable_shadow(...) abort()
#define SLSSetWindowOpacity(...) abort()
#define SLSSetWindowResolution(...) abort()
#define SLSSetWindowColorSpace(...) abort()
#define SLSSetWindowAlpha(...) abort()
#define SLSSetWindowLevel(...) abort()
#define SLSSetWindowSubLevel(...) abort()
#define SLWindowContextCreate(...) (abort(), (CGContextRef) NULL)

// The display link: the test plays its frames.
static CVDisplayLinkOutputCallback link_callback;
static void *link_context;
static bool fail_link;
static int links;

static CVReturn test_link_create(CVDisplayLinkRef *link) { if (fail_link) return kCVReturnError; *link = (CVDisplayLinkRef) &links; ++links; return kCVReturnSuccess; }
static CVReturn test_link_set_callback(CVDisplayLinkOutputCallback callback, void *context) { link_callback = callback; link_context = context; return kCVReturnSuccess; }
#define CVDisplayLinkCreateWithActiveCGDisplays(link) test_link_create(link)
#define CVDisplayLinkSetOutputCallback(link, callback, context) test_link_set_callback(callback, context)
#define CVDisplayLinkStart(link) kCVReturnSuccess
#define CVDisplayLinkStop(link) kCVReturnSuccess
#define CVDisplayLinkRelease(link) (--links)

// Frames set through AX: three writes each (size, position, size).
static int frame_writes;
#define AX_ENHANCED_UI_WORKAROUND(r, c) { c }
#define kAXValueTypeCGPoint 1
#define kAXValueTypeCGSize 2
#define kAXSizeAttribute CFSTR("AXSize")
#define kAXPositionAttribute CFSTR("AXPosition")
#define AXValueCreate(type, value) CFArrayCreate(NULL, NULL, 0, NULL)
#define AXUIElementSetAttributeValue(element, attribute, value) (++frame_writes)

static int allocations_left = -1;
static void *test_malloc(size_t size)
{
    if (allocations_left == 0) return NULL;
    if (allocations_left > 0) --allocations_left;
    return malloc(size);
}

void window_manager_set_window_frame(struct window *window, float x, float y, float width, float height);

#define malloc test_malloc
#define pthread_mutex_lock test_lock
#define pthread_mutex_unlock test_unlock
#include "../../src/windows/window_manager/animation.c"
#undef malloc
#undef pthread_mutex_lock
#undef pthread_mutex_unlock

static struct application app;
static struct window windows[2] = { { &app, NULL, 1 }, { &app, NULL, 2 } };

static struct window_capture captures(int i, float x)
{
    return (struct window_capture) { &windows[i], x, 200, 300, 150 };
}

// Plays one frame at `t` of the animation the display link was last given.
static void frame(void *context, double t)
{
    struct window_animation_context *animation = context;
    CVTimeStamp now = { .hostTime = 1000 };
    CVTimeStamp output = { .hostTime = 1000 + (uint64_t) (t * animation->animation_duration) };
    window_manager_animate_window_list_thread_proc((CVDisplayLinkRef) &links, &now, &output, 0, NULL, context);
}

static void reset(void)
{
    requests = swaps_in = swaps_out = frame_writes = 0;
    fail_connection = fail_link = false;
    allocations_left = -1;
    link_callback = NULL;
    link_context = NULL;
    g_bs_port = 1;
    g_window_manager.window_animation_duration = 1000.0f;
    g_window_manager.window_animation_easing = ease_linear_type;
}

// The last frame swaps the proxies out and tells JankyBorders, both without
// the lock, and leaves nothing behind.
static void test_finish_without_lock(void)
{
    reset();
    struct window_capture list[2] = { captures(0, 400), captures(1, 500) };
    window_manager_animate_window_list(list, 2);
    assert(swaps_in == 1 && frame_writes == 6 && link_context);

    frame(link_context, 1.0);
    assert(swaps_out == 1 && requests >= 3);
    assert(!table_find(&g_window_manager.window_animations_table, &windows[0].id));
    assert(!table_find(&g_window_manager.window_animations_table, &windows[1].id));
    assert(connections == 0 && links == 0);
}

// An easing outside the list moves linearly instead of by an undefined amount.
static void test_unknown_easing(void)
{
    reset();
    g_window_manager.window_animation_easing = 77;
    struct window_capture list[1] = { captures(0, 410) };
    window_manager_animate_window_list(list, 1);
    struct window_animation_context *context = link_context;

    frame(context, 0.5);
    assert(context->animation_list[0].proxy.tx == 210.0f);
    assert(context->animation_list[0].proxy.tw == 200.0f);
    frame(context, 1.0);
}

// Without memory, a connection or a display link, the windows still reach
// their frames, and what was set up is released.
static void test_setup_failure(void)
{
    struct window_capture list[2] = { captures(0, 400), captures(1, 500) };

    for (int left = 0; left < 2; ++left) {
        reset();
        allocations_left = left;
        window_manager_animate_window_list(list, 2);
        assert(frame_writes == 6 && !link_context && swaps_in == 0);
    }

    reset();
    fail_connection = true;
    window_manager_animate_window_list(list, 2);
    assert(frame_writes == 6 && !link_context && swaps_in == 0);

    reset();
    fail_link = true;
    window_manager_animate_window_list(list, 2);
    assert(frame_writes == 6 && swaps_in == 1 && swaps_out == 1);
    assert(!table_find(&g_window_manager.window_animations_table, &windows[0].id));
    assert(connections == 0 && links == 0);
}

// The display link plays frames of the first animation while the event loop
// replaces it and reads where it got to.
static volatile bool playing;

static void *play(void *context)
{
    for (int i = 0; __atomic_load_n(&playing, __ATOMIC_ACQUIRE); ++i) frame(context, (i % 100) / 100.0);
    return NULL;
}

static void test_replace_while_playing(void)
{
    reset();
    struct window_capture first[1] = { captures(0, 400) };
    window_manager_animate_window_list(first, 1);
    void *replaced = link_context;

    pthread_t thread;
    __atomic_store_n(&playing, true, __ATOMIC_RELEASE);
    assert(pthread_create(&thread, NULL, play, replaced) == 0);

    struct window_capture second[1] = { captures(0, 600) };
    for (int i = 0; i < 200; ++i) {
        window_manager_animate_window_list(second, 1);
        frame(link_context, 1.0);
    }

    __atomic_store_n(&playing, false, __ATOMIC_RELEASE);
    pthread_join(thread, NULL);
    frame(replaced, 1.0);
    assert(!table_find(&g_window_manager.window_animations_table, &windows[0].id));
    assert(connections == 0 && links == 0);
}

int main(void)
{
    test_finish_without_lock();
    test_unknown_easing();
    test_setup_failure();
    test_replace_while_playing();

    puts("animation: lock-free requests, easing, setup failure and replacement passed");
    return 0;
}
