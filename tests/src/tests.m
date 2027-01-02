// Unit tests of the daemon, linked with its production units (units/). What the
// tests must not reach is replaced at link time by a definition here or next to
// the tests that use it: a system function because the linker prefers the
// executable's own definition to a library's, a function of the daemon because
// units/ marks its production definition weak.
#define PROFILE 1
#include "units.h"
#include <assert.h>
#include <bootstrap.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <regex.h>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>

#include "../../src/displays/display.h"
#include "../../src/displays/display_manager.h"
#include "../../src/effects/snapshot.h"
#include "../../src/events/event_signal.h"
#include "../../src/events/mouse_handler.h"
#include "../../src/misc/clock.h"
#include "../../src/misc/config_file.h"
#include "../../src/misc/image_alpha.h"
#include "../../src/misc/log.h"
#include "../../src/misc/macros.h"
#include "../../src/misc/memory_pool.h"
#include "../../src/misc/notify.h"
#include "../../src/misc/process.h"
#include "../../src/misc/sbuffer.h"
#include "../../src/misc/text.h"
#include "../../src/misc/timer.h"
#include "../../src/misc/ts.h"
#include "../../src/navigation/step.h"
#include "../../src/sa/sa.h"
#include "../../src/spaces/space.h"
#include "../../src/spaces/space_manager.h"
#include "../../src/windows/rule.h"
#include "../../src/windows/window_manager.h"

// The system's definition of a function replaced here.
#define TEST_SYSTEM(name) ((__typeof__(name) *) dlsym(RTLD_NEXT, #name))

static struct window test_command_window = { .id = 501 };
uint32_t display_manager_active_display_id(void)
{
    return 7;
}

uint64_t space_manager_active_space(void)
{
    return 42;
}

struct window *window_manager_focused_window(struct window_manager *wm)
{
    return &test_command_window;
}

static uint32_t test_direction_window_order[8];
static int test_direction_window_count;
uint32_t *space_window_list(uint64_t sid, int *count, bool include_minimized)
{
    *count = test_direction_window_count;
    return test_direction_window_count ? test_direction_window_order : NULL;
}

static int test_rule_floating_calls;
static int test_rule_sticky_calls;
static bool test_rule_last_float;
static bool test_rule_last_sticky;
void window_manager_make_window_floating(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_float, bool force)
{
    test_rule_floating_calls++;
    test_rule_last_float = should_float;
    if (should_float) {
        window_set_flag(window, WINDOW_FLOAT);
    } else {
        window_clear_flag(window, WINDOW_FLOAT);
    }
}

void window_manager_make_window_sticky(struct space_manager *sm, struct window_manager *wm, struct window *window, bool should_sticky)
{
    test_rule_sticky_calls++;
    test_rule_last_sticky = should_sticky;
}

uint32_t space_display_id(uint64_t sid)
{
    return 1;
}

CGRect display_bounds_constrained(uint32_t did, bool ignore_external_bar)
{
    return CGRectMake(0, 0, 1000, 600);
}

bool space_is_visible(uint64_t sid)
{
    return false;
}

#define TEST_SIG(name) bool test_##name(void)
typedef TEST_SIG(function);

#define TEST_FUNC(name, ...) static TEST_SIG(name) { __unused char *test_name = #name; bool result = true; __VA_ARGS__ return result; }
#define TEST_CHECK(r, e) if ((r) != (e)) { printf("                   \e[1;33m%s\e[m\e[1;31m#%d %s == %s\e[m \e[1;31m(%d == %d)\e[m\n", test_name, __LINE__, #r, #e, r, e); result = false; }

#include "area.c"
#include "view_tree.c"
#include "security_bounds.c"
#include "image_restore.c"
#include "view_layout.c"
#include "window_rules.c"
#include "command_domains.c"
#include "command_values.c"
#include "query_labels.c"
#include "query_lists.c"
#include "duplicate_keys.c"
#include "pattern_cost.c"
#include "config_file.c"
#include "navigation_args.c"
#include "signal_dispatch.c"
#include "signal_environment.c"
#include "opacity_policy.c"
#include "string_escape.c"
#include "daemon_message_io.c"
#include "client_reply.c"
#include "event_loop_wakeups.c"
#include "display_changes.c"
#include "sa_request.c"
#include "sa_handshake.c"
#include "sa_install.c"
#include "resource_lifetime.c"
#include "application_observation.c"
#include "service_label.c"

#define TEST_ENTRY(name) { #name, test_##name },
#define TEST_LIST                                              \
    TEST_ENTRY(application_observation)                        \
    TEST_ENTRY(opacity_policy)                                 \
    TEST_ENTRY(service_relabel)                                \
    TEST_ENTRY(string_escape)                                  \
    TEST_ENTRY(daemon_message_bounded_read)                    \
    TEST_ENTRY(daemon_message_bounded_reply)                   \
    TEST_ENTRY(daemon_message_round_trip)                      \
    TEST_ENTRY(daemon_message_busy)                            \
    TEST_ENTRY(daemon_message_queue_full)                      \
    TEST_ENTRY(client_request_and_reply)                       \
    TEST_ENTRY(event_loop_wakeups)                             \
    TEST_ENTRY(display_changes)                                \
    TEST_ENTRY(signal_socket_lifetime)                         \
    TEST_ENTRY(signal_storage_bound)                           \
    TEST_ENTRY(sa_request_bounds)                              \
    TEST_ENTRY(sa_handshake_reply)                             \
    TEST_ENTRY(sa_install_inputs)                              \
    TEST_ENTRY(signal_environment)                             \
    TEST_ENTRY(signal_standard_output)                         \
    TEST_ENTRY(signal_responsibility)                          \
    TEST_ENTRY(navigation_numbers)                             \
    TEST_ENTRY(display_area_is_in_direction)                   \
    TEST_ENTRY(closest_display_in_direction)                  \
    TEST_ENTRY(view_tree_insert_and_remove)                   \
    TEST_ENTRY(view_tree_warp_captures_once)                  \
    TEST_ENTRY(view_tree_split_preferences)                   \
    TEST_ENTRY(view_tree_rotation_and_mirror)                 \
    TEST_ENTRY(view_tree_balance_and_equalize)                \
    TEST_ENTRY(view_tree_fence_and_traversal)                  \
    TEST_ENTRY(window_notifications_capacity)                 \
    TEST_ENTRY(view_stack_capacity)                           \
    TEST_ENTRY(view_stack_rejected_ingress)                   \
    TEST_ENTRY(view_tree_min_depth_growth)                    \
    TEST_ENTRY(cgimage_restore_alpha_tail)                    \
    TEST_ENTRY(cgimage_restore_alpha_colour_space)            \
    TEST_ENTRY(view_layout_padding_and_gap_commands)          \
    TEST_ENTRY(view_layout_tree_commands)                      \
    TEST_ENTRY(view_layout_type_command)                       \
    TEST_ENTRY(window_rule_matching_and_effects)               \
    TEST_ENTRY(window_tree_lookup_and_direction)              \
    TEST_ENTRY(command_domain_errors)                          \
    TEST_ENTRY(command_domain_state_changes)                  \
    TEST_ENTRY(config_navigation_fade_curve)                  \
    TEST_ENTRY(config_navigation_veil_blur)                   \
    TEST_ENTRY(config_navigation_effect_settings)             \
    TEST_ENTRY(config_decimal_values)                         \
    TEST_ENTRY(window_value_bounds)                           \
    TEST_ENTRY(rule_grid_bounds)                              \
    TEST_ENTRY(scratchpad_reserved_names)                     \
    TEST_ENTRY(query_label_escape)                            \
    TEST_ENTRY(query_lists)                                   \
    TEST_ENTRY(duplicate_rule_and_signal_keys)                \
    TEST_ENTRY(rule_scratchpad_released)                      \
    TEST_ENTRY(pattern_cost_bounds)                           \
    TEST_ENTRY(pattern_commands)                              \
    TEST_ENTRY(config_file_path)                              \
    TEST_ENTRY(jankyborders_resource_lifetime)                \
    TEST_ENTRY(mouse_tap_resource_lifetime)                   \
    TEST_ENTRY(process_lifetime)

static struct {
    char *name;
    test_function *func;
} tests[] = {
    TEST_LIST
};

int main(int argc, char **argv)
{
    int succeeded = 0;
    int failed = 0;
    int total = 0;
    for (int i = 0; i < array_count(tests); ++i) {
        if (argc == 1 || strcmp(argv[1], tests[i].name) == 0) ++total;
    }
    if (total == 0) return EXIT_FAILURE;

    printf("\e[1;34m -- Running %d tests\e[m\n\n", total);

    uint64_t cpu_freq  = read_cpu_freq();
    uint64_t begin_tsc = read_cpu_timer();

    for (int i = 0; i < array_count(tests); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name) != 0) continue;
        uint64_t tsc = read_cpu_timer();
        bool result = tests[i].func();
        double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - tsc) / (double)cpu_freq;

        printf("(%0.4fms) %s \e[1;33m%s\e[m\n", ms_elapsed, result ? "\e[1;32msuccess\e[m" : " \e[1;31mfailed\e[m", tests[i].name);
        if (result) ++succeeded; else ++failed;
    }

    double ms_elapsed = 1000.0 * (double)(read_cpu_timer() - begin_tsc) / (double)cpu_freq;
    printf("\n\e[1;34m -- Completed (%0.4fms)\e[m\n", ms_elapsed);
    printf("\t%d \e[1;32msucceeded\e[m\n", succeeded);
    printf("\t%d \e[1;31mfailed\e[m\n", failed);
    printf("\t%d \e[1;33mtotal\e[m\n", total);

    return total == succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
}
