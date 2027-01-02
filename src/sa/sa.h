#ifndef SA_H
#define SA_H

#include <stdbool.h>
#include <stdint.h>
#include "../misc/macros.h"
#include "../osax/common.h"

struct window_animation;

// Area: sa_install.m installs the scripting addition, sa_load.m loads it into
// Dock, and sa_request.c sends bounded requests to the payload there.
// Threads: startup loads the payload; event-loop commands and animation
// workers can send requests to its socket.
// State: g_sa_socket_file, set at startup; requests use local buffers.
// Callers: space and window management, navigation and effects.
// Calls: the Dock payload socket and loader.

extern unsigned char __src_osax_payload[];
extern unsigned int __src_osax_payload_len;
extern unsigned char __src_osax_loader[];
extern unsigned int __src_osax_loader_len;

int scripting_addition_load(void);
int scripting_addition_uninstall(void);
bool scripting_addition_is_sip_friendly(void);

// How a request ended. An unconfirmed one reached Dock, which did not answer in
// time: it may still be carried out, so it must not be replaced by another way
// of doing the same unless doing it twice is harmless.
enum sa_result
{
    SA_RESULT_FAILED,
    SA_RESULT_UNCONFIRMED,
    SA_RESULT_DONE
};

// The functions that return a bool are true only for SA_RESULT_DONE.
bool scripting_addition_create_space(uint64_t sid);
bool scripting_addition_destroy_space(uint64_t sid);
bool scripting_addition_focus_space(uint64_t sid);
enum sa_result scripting_addition_try_focus_space(uint64_t sid);
bool scripting_addition_move_space_to_display(uint64_t src_sid, uint64_t dst_sid, uint64_t src_prev_sid, bool focus);
bool scripting_addition_move_space_after_space(uint64_t src_sid, uint64_t dst_sid, bool focus);
bool scripting_addition_move_window(uint32_t wid, int x, int y);
bool scripting_addition_set_opacity(uint32_t wid, float opacity, float duration);
bool scripting_addition_set_focus_opacity(uint32_t wid, float opacity, float duration);
bool scripting_addition_set_opacity_batch(uint32_t display, uint8_t phase, float alpha, float duration,
                                         float interval, struct sa_window_opacity *windows, uint32_t count);
bool scripting_addition_set_layer(uint32_t wid, int layer);
bool scripting_addition_set_sticky(uint32_t wid, bool sticky);
bool scripting_addition_set_shadow(uint32_t wid, bool shadow);
bool scripting_addition_focus_window(uint32_t wid);
bool scripting_addition_scale_window(uint32_t wid, float x, float y, float w, float h);
bool scripting_addition_swap_window_proxy_in(struct window_animation *animation_list, int animation_count);
bool scripting_addition_swap_window_proxy_out(struct window_animation *animation_list, int animation_count);
bool scripting_addition_order_window(uint32_t a_wid, int order, uint32_t b_wid);
bool scripting_addition_order_window_in(uint32_t *window_list, int window_count);
bool scripting_addition_move_window_list_to_space(uint64_t sid, uint32_t *window_list, int window_count);

extern char g_sa_socket_file[MAXLEN];

#endif
