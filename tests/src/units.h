#ifndef TEST_UNITS_H
#define TEST_UNITS_H

// What the tests and the daemon_message fuzzer reach inside the daemon's
// units. Each file in units/ compiles one production unit, unchanged, and
// exports the static functions and state listed here under a unit_ prefix.
#include "../../src/applications/application.h"
#include "../../src/applications/process_manager.h"
#include "../../src/events/event_loop.h"
#include "../../src/ipc/message.h"
#include "../../src/misc/hashtable.h"
#include "../../src/spaces/view.h"
#include "../../src/windows/window.h"

#define UNIT_EXPORT(name) __typeof__(name) *const unit_##name = name;

// yabai_main.m
extern char *(*const unit_client_request)(int argc, char **argv, size_t *size);
extern int (*const unit_client_exchange)(int sockfd, const char *request, size_t size, FILE *output, FILE *errors);

// misc.m
extern void (*const unit_cgimage_restore_alpha_pixels)(uint32_t *pixel, size_t pixel_count);
extern bool (*const unit_service_relabel)(char *legacy_path, char *path, char *exe_path);

// navigation_effects.m
extern bool (*const unit_space_navigation_number)(struct token token, float *number);
extern int (*const unit_space_navigation_request_direction)(const char *bytes, int length);
bool unit_space_navigation_queue_is_empty(void);
void unit_space_navigation_queue_clear(void);

// sa_unity.m
extern char *const unit_osax_bin_payload; // MAXLEN bytes, as the loader's.
extern char *const unit_osax_bin_loader;
extern bool (*const unit_scripting_addition_prepare_binaries)(const char *codesign_path);
extern bool (*const unit_scripting_addition_parse_sudo_uid)(const char *value, uid_t *uid);
extern bool (*const unit_scripting_addition_login_uid)(uid_t *uid);
extern bool (*const unit_scripting_addition_parse_handshake)(const char *reply, size_t length, char *version, size_t version_size, uint32_t *attrib);
extern bool (*const unit_scripting_addition_read_handshake)(int sockfd, char *version, size_t version_size, uint32_t *attrib, unsigned timeout_seconds);
extern bool (*const unit_scripting_addition_request_handshake)(char *version, size_t version_size, uint32_t *attrib);

// applications.m
extern OBSERVER_CALLBACK((*const unit_application_notification_handler));

// spaces.m and windows.m
extern table_hash_func *const unit_hash_view;
extern table_compare_func *const unit_compare_view;
extern table_hash_func *const unit_hash_wm;
extern table_compare_func *const unit_compare_wm;
extern void (*const unit_window_manager_notify_jankyborders)(struct window_animation *animation_list, int animation_count, uint32_t event, bool skip, bool wait);

// events.m
extern bool (*const unit_event_loop_init)(struct event_loop *event_loop);

// handlers.m
extern const int unit_daemon_message_max_length;
extern const int unit_daemon_message_timeout_ms;
extern char *(*const unit_daemon_message_read)(int sockfd, int timeout_ms, const char **failure);
extern bool (*const unit_daemon_message_reply)(int sockfd, const char *bytes, size_t length, int timeout_ms);
extern bool (*const unit_window_notification_list_append)(uint32_t **window_list, int *window_count, int *capacity, uint32_t window_id);
extern bool (*const unit_application_batch_add_window)(struct view *view, struct window *window, uint32_t insertion_point);
extern uint64_t (*const unit_application_ax_retry_delay_ns)(uint8_t failures);
extern void (*const unit_application_ax_schedule_retry)(struct process *process);
extern void (*const unit_application_ax_retry_succeeded)(struct process *process);

// ipc.m
extern const int unit_message_loop_max_pending;
extern int *const unit_message_loop_pending;
extern const double unit_pattern_cost_limit;
extern const int unit_pattern_max_depth;
extern bool (*const unit_message_loop_admit)(int sockfd);
extern bool (*const unit_token_prefix)(struct token token, char *match);
extern double (*const unit_pattern_cost)(const char *pattern);

#endif
