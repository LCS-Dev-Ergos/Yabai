// The requests yabai sends to the payload in Dock, one connection each.
#include "sa.h"

char g_sa_socket_file[MAXLEN];

// A request is built in one buffer of the payload's message size. One that
// does not fit, such as a window list of about a thousand windows, is not
// sent, and its caller sees the failure of a Dock that did not answer.
#define sa_payload_init() char bytes[SA_SOCKET_BUFF_LEN]; int16_t length = 1+sizeof(length); bool fits = true
#define pack(v) do { if (length + sizeof(v) <= sizeof(bytes)) { memcpy(bytes+length, &v, sizeof(v)); length += sizeof(v); } else { fits = false; } } while (0)
#define sa_payload_send(op) (fits ? (*(int16_t*)bytes = length-sizeof(length), bytes[sizeof(length)] = op, scripting_addition_send_bytes(bytes, length)) : scripting_addition_refuse(__FUNCTION__))

static bool scripting_addition_refuse(const char *function)
{
    warn("%s: request exceeds %d bytes and was not sent\n", function, SA_SOCKET_BUFF_LEN);
    return false;
}

// Sends one request and waits for the payload's answer, one byte sent once the
// request has been handled.
static enum sa_result scripting_addition_exchange(char *bytes, int length)
{
    int sockfd;
    enum sa_result result = SA_RESULT_FAILED;

    if (socket_open(&sockfd)) {
        // A Dock that stops answering must not hold the event loop.
        struct timeval timeout = { .tv_sec = 1 };
        setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

        if (socket_connect(sockfd, g_sa_socket_file) && send(sockfd, bytes, length, 0) == length) {
            char reply;
            if (recv(sockfd, &reply, sizeof(reply), 0) != sizeof(reply)) {
                result = SA_RESULT_UNCONFIRMED;
            } else if (reply == SA_REPLY_DONE) {
                result = SA_RESULT_DONE;
            }
        }

        socket_close(sockfd);
    }

    return result;
}

static bool scripting_addition_send_bytes(char *bytes, int length)
{
    return scripting_addition_exchange(bytes, length) == SA_RESULT_DONE;
}

enum sa_result scripting_addition_try_focus_space(uint64_t sid)
{
    char bytes[sizeof(int16_t) + 1 + sizeof(sid)];
    int16_t length = sizeof(bytes) - sizeof(length);
    memcpy(bytes, &length, sizeof(length));
    bytes[sizeof(length)] = SA_OPCODE_SPACE_FOCUS;
    memcpy(bytes + sizeof(length) + 1, &sid, sizeof(sid));
    return scripting_addition_exchange(bytes, sizeof(bytes));
}

bool scripting_addition_focus_space(uint64_t sid)
{
    return scripting_addition_try_focus_space(sid) == SA_RESULT_DONE;
}

bool scripting_addition_create_space(uint64_t sid)
{
    sa_payload_init();
    pack(sid);
    return sa_payload_send(SA_OPCODE_SPACE_CREATE);
}

bool scripting_addition_destroy_space(uint64_t sid)
{
    sa_payload_init();
    pack(sid);
    return sa_payload_send(SA_OPCODE_SPACE_DESTROY);
}

bool scripting_addition_move_space_to_display(uint64_t src_sid, uint64_t dst_sid, uint64_t src_prev_sid, bool focus)
{
    sa_payload_init();
    pack(src_sid);
    pack(dst_sid);
    pack(src_prev_sid);
    pack(focus);
    return sa_payload_send(SA_OPCODE_SPACE_MOVE);
}

bool scripting_addition_move_space_after_space(uint64_t src_sid, uint64_t dst_sid, bool focus)
{
    uint64_t dummy_sid = 0;
    sa_payload_init();
    pack(src_sid);
    pack(dst_sid);
    pack(dummy_sid);
    pack(focus);
    return sa_payload_send(SA_OPCODE_SPACE_MOVE);
}

bool scripting_addition_move_window(uint32_t wid, int x, int y)
{
    sa_payload_init();
    pack(wid);
    pack(x);
    pack(y);
    return sa_payload_send(SA_OPCODE_WINDOW_MOVE);
}

bool scripting_addition_set_opacity(uint32_t wid, float opacity, float duration)
{
    sa_payload_init();
    pack(wid);
    pack(opacity);
    pack(duration);
    return sa_payload_send(duration > 0.0f ? SA_OPCODE_WINDOW_OPACITY_FADE : SA_OPCODE_WINDOW_OPACITY);
}

bool scripting_addition_set_focus_opacity(uint32_t wid, float opacity, float duration)
{
    sa_payload_init();
    pack(wid);
    pack(opacity);
    pack(duration);
    return sa_payload_send(SA_OPCODE_WINDOW_OPACITY_FOCUS);
}

bool scripting_addition_set_opacity_batch(uint32_t display, uint8_t phase, float alpha, float duration,
                                         float interval, struct sa_window_opacity *windows, uint32_t count)
{
    if (count > SA_OPACITY_BATCH_MAX) return false;

    sa_payload_init();
    pack(display);
    pack(phase);
    pack(alpha);
    pack(duration);
    pack(interval);
    pack(count);

    for (uint32_t i = 0; i < count; ++i) {
        pack(windows[i].wid);
        pack(windows[i].alpha);
    }

    return sa_payload_send(SA_OPCODE_WINDOW_OPACITY_BATCH);
}

bool scripting_addition_set_layer(uint32_t wid, int layer)
{
    sa_payload_init();
    pack(wid);
    pack(layer);
    return sa_payload_send(SA_OPCODE_WINDOW_LAYER);
}

bool scripting_addition_set_sticky(uint32_t wid, bool sticky)
{
    sa_payload_init();
    pack(wid);
    pack(sticky);
    return sa_payload_send(SA_OPCODE_WINDOW_STICKY);
}

bool scripting_addition_set_shadow(uint32_t wid, bool shadow)
{
    sa_payload_init();
    pack(wid);
    pack(shadow);
    return sa_payload_send(SA_OPCODE_WINDOW_SHADOW);
}

bool scripting_addition_focus_window(uint32_t wid)
{
    sa_payload_init();
    pack(wid);
    return sa_payload_send(SA_OPCODE_WINDOW_FOCUS);
}

bool scripting_addition_scale_window(uint32_t wid, float x, float y, float w, float h)
{
    sa_payload_init();
    pack(wid);
    pack(x);
    pack(y);
    pack(w);
    pack(h);
    return sa_payload_send(SA_OPCODE_WINDOW_SCALE);
}

bool scripting_addition_swap_window_proxy_in(struct window_animation *animation_list, int animation_count)
{
    uint32_t dummy_wid = 0;
    sa_payload_init();
    pack(animation_count);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&animation_list[i].skip, __ATOMIC_RELAXED)) {
            pack(dummy_wid);
        } else {
            pack(animation_list[i].wid);
            pack(animation_list[i].proxy.id);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_SWAP_PROXY_IN);
}

bool scripting_addition_swap_window_proxy_out(struct window_animation *animation_list, int animation_count)
{
    uint32_t dummy_wid = 0;
    sa_payload_init();
    pack(animation_count);
    for (int i = 0; i < animation_count; ++i) {
        if (__atomic_load_n(&animation_list[i].skip, __ATOMIC_RELAXED)) {
            pack(dummy_wid);
        } else {
            pack(animation_list[i].wid);
            pack(animation_list[i].proxy.id);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_SWAP_PROXY_OUT);
}

bool scripting_addition_order_window(uint32_t a_wid, int order, uint32_t b_wid)
{
    sa_payload_init();
    pack(a_wid);
    pack(order);
    pack(b_wid);
    return sa_payload_send(SA_OPCODE_WINDOW_ORDER);
}

bool scripting_addition_order_window_in(uint32_t *window_list, int window_count)
{
    uint32_t dummy_wid = 0;
    uint8_t ordered_in = 0;

    sa_payload_init();
    pack(window_count);
    for (int i = 0; i < window_count; ++i) {
        SLSWindowIsOrderedIn(g_connection, window_list[i], &ordered_in);
        if (ordered_in) {
            pack(dummy_wid);
        } else {
            pack(window_list[i]);
        }
    }
    return sa_payload_send(SA_OPCODE_WINDOW_ORDER_IN);
}

bool scripting_addition_move_window_list_to_space(uint64_t sid, uint32_t *window_list, int window_count)
{
    sa_payload_init();
    pack(sid);
    pack(window_count);
    for (int i = 0; i < window_count; ++i) {
        pack(window_list[i]);
    }
    return sa_payload_send(SA_OPCODE_WINDOW_LIST_TO_SPACE);
}

#undef sa_payload_init
#undef pack
#undef sa_payload_send
