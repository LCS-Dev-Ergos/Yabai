// Only validated, accepted focus navigation contributes to the burst clock.
// Times come from admission, so event-loop or capture delays do not hide a burst.
static uint64_t space_navigation_last_ingress;

void space_navigation_focus_schedule(int generation, uint64_t delay_ns)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, delay_ns), dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        event_loop_post(&g_event_loop, SPACE_NAVIGATION_FOCUS, NULL, generation);
    });
}

void space_navigation_schedule_after(uint64_t delay_ns)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, delay_ns), dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        event_loop_post(&g_event_loop, SPACE_NAVIGATION_DISPATCH, NULL, 0);
    });
}

// Called from the capture's queue and, at the capture's deadline, from a
// global queue; see effects/snapshot.h.
void space_navigation_snapshot_captured(int token)
{
    event_loop_post(&g_event_loop, SPACE_NAVIGATION_CAPTURED, NULL, token);
}

uint64_t space_navigation_active_space(void)
{
    // Read WindowServer's active display directly; querying the focused
    // application's AX window during every switch can stall navigation.
    return space_navigation_current_space(space_navigation_display_space(display_manager_active_display_id()));
}

// A command that can change focus ends the anchor: relative navigation then
// starts from where that command left the user. It also wins over a deferred
// navigation focus and over the navigation still queued.
void space_navigation_note_message(char *message)
{
    struct token domain = get_token(&message);
    if (token_equals(domain, DOMAIN_QUERY)) return;
    if (token_equals(domain, DOMAIN_SPACE) && token_equals(get_token(&message), COMMAND_SPACE_NAVIGATE)) return;

    space_navigation_last_ingress = 0;
    space_navigation_step_cancel();
    space_navigation_snapshot_cancel();
    space_navigation_forget();
    space_navigation_focus_cancel();
    space_navigation_schedule_cancel();
}

// Starts one switch of a queued request: `steps` Desktops from where
// navigation stands, one except for a jump, or the request's own Desktop when
// 0, or no switch when it names none. A jump from a Desktop number counts from
// that Desktop. A request handled at once reuses its snapshot of the Desktops;
// a later one takes its own. A crossfade step returns while its capture is
// under way, see step.h; a veil step does not.
enum space_navigation_result space_navigation_execute(struct space_navigation_request *request, int steps,
                                                      bool activate, bool settle, float duration)
{
    bool loaded = space_navigation_spaces_loaded();
    if (!loaded) space_navigation_spaces_read();

    uint64_t current = space_navigation_active_space();
    uint64_t from = request->sid ? request->sid : current;
    uint64_t sid = steps ? space_navigation_spaces_offset(from, steps) : request->sid ? request->sid : current;

    struct space_navigation_step step = {
        .sid = sid,
        .move = request->move,
        .crossfade = request->crossfade,
        .veil = request->veil,
        .alpha = request->alpha,
        .duration = duration,
        .activate = activate,
        .settle = settle
    };

    enum space_navigation_result result = current && sid ? space_navigation_begin_step(current, &step)
                                                         : SPACE_NAVIGATION_FAILED;

    if (!loaded) space_navigation_spaces_unload();
    return result;
}

static bool space_navigation_number(struct token token, float *number)
{
    struct token_value value = token_to_value(token);

    if (value.type == TOKEN_TYPE_FLOAT) {
        *number = value.float_value;
    } else if (value.type == TOKEN_TYPE_INT) {
        *number = (float) value.int_value;
    } else {
        return false;
    }

    return isfinite(*number) && *number >= 0.0f && *number <= 1.0f;
}

// Relative requests that joined this one and mission-control indices resolve
// from the snapshot; other selectors go through the ordinary parser.
static struct selector space_navigation_selector(char **message, uint64_t current, bool move)
{
    char *start = *message;
    struct token token = get_token(message);
    struct token_value value = token_to_value(token);
    struct space_navigation_claim claim = space_navigation_queue_claimed();

    // Requests that joined this one while it waited move it further.
    if (!move && claim.active && current) {
        uint64_t sid = claim.steps ? space_navigation_spaces_offset(current, claim.steps) : current;

        return (struct selector) { .token = token, .did_parse = true, .sid = sid };
    }

    if (value.type == TOKEN_TYPE_INT) {
        return (struct selector) { .token = token, .did_parse = true, .sid = space_navigation_spaces_at(value.int_value) };
    }

    *message = start;
    struct selector selector = parse_space_selector(NULL, message, current, false);

    if (!selector.sid && token_equals(selector.token, ARGUMENT_COMMON_SEL_NEXT)) {
        selector.sid = space_manager_first_space();
    }

    if (!selector.sid && token_equals(selector.token, ARGUMENT_COMMON_SEL_PREV)) {
        selector.sid = space_manager_last_space();
    }

    return selector;
}

// The Desktops a relative request moves: the steps of the requests that
// joined it, or one for a plain next or prev. 0 for any other selector.
static int space_navigation_relative_steps(char *message, bool move, bool *repeat)
{
    *repeat = false;
    struct space_navigation_claim claim = space_navigation_queue_claimed();

    if (!move && claim.active) {
        *repeat = claim.repeat && abs(claim.steps) == 1;
        return claim.steps;
    }

    struct token token = get_token(&message);
    if (token_equals(token, ARGUMENT_COMMON_SEL_NEXT)) return 1;
    if (token_equals(token, ARGUMENT_COMMON_SEL_PREV)) return -1;

    return 0;
}

static void space_navigation_run_request(FILE *rsp, char **message)
{
    struct token action = get_token(message);
    bool move = token_equals(action, "move");

    // Admission has already told the two apart: step only never counts as a key repeat.
    if (!move && !token_equals(action, "focus") && !token_equals(action, "step")) {
        daemon_fail(rsp, "navigate expects focus, step or move.\n");
        return;
    }

    bool repeat;
    bool joined = !move && space_navigation_queue_claimed().active;
    int steps = space_navigation_relative_steps(*message, move, &repeat);

    uint64_t current = space_navigation_active_space();
    struct selector selector = space_navigation_selector(message, current, move);

    // A request that names no effect and duration takes both from the
    // daemon's settings, so they can change without changing its sender.
    float alpha = 1.0f;
    float duration = g_window_manager.navigation_effect_duration;
    struct token from = get_token(message);
    struct token time = get_token(message);
    bool settings = from.length == 0;
    bool crossfade = settings ? g_window_manager.navigation_effect_type == SPACE_NAVIGATION_EFFECT_CROSSFADE
                              : token_equals(from, "crossfade");
    bool veil = settings ? g_window_manager.navigation_effect_type == SPACE_NAVIGATION_EFFECT_VEIL
                         : token_equals(from, "veil");

    if (!current || !selector.did_parse || !selector.sid
        || (!settings && !crossfade && !veil && (!space_navigation_number(from, &alpha) || alpha == 0.0f))
        || (!settings && !space_navigation_number(time, &duration))) {
        daemon_fail(rsp, "navigate expects SPACE_SEL, then optionally crossfade, veil or an opacity in (0,1] and a duration in [0,1] seconds.\n");
        return;
    }

    if (!space_navigation_schedule_pacing()) {
        space_navigation_last_ingress = 0;
        struct space_navigation_step step = {
            .sid = selector.sid,
            .move = move,
            .crossfade = crossfade,
            .veil = veil,
            .alpha = alpha,
            .duration = duration,
            .activate = true
        };

        if (!space_navigation_run_step(current, &step)) {
            daemon_fail(rsp, "navigation failed: check window space membership, scripting addition, Mission Control, display animation and window eligibility.\n");
        }

        return;
    }

    // Joined requests whose steps cancelled out leave nothing to do.
    struct space_navigation_claim claim = space_navigation_queue_claimed();
    if (joined && !steps) {
        space_navigation_last_ingress = claim.time;
        return;
    }

    // A window move keeps its effect however quickly it was pressed.
    uint64_t gap = claim.gap;
    if (claim.first_time && space_navigation_last_ingress && claim.first_time >= space_navigation_last_ingress) {
        uint64_t since = claim.first_time - space_navigation_last_ingress;
        if (since < gap) gap = since;
    }
    struct space_navigation_request request = {
        .move = move,
        .steps = steps,
        .sid = steps ? 0 : selector.sid,
        .fast = !move && claim.time && gap < SPACE_NAVIGATION_FAST_NS,
        .crossfade = crossfade,
        .veil = veil,
        .alpha = alpha,
        .duration = duration,
        .time = claim.first_time
    };

    if (!space_navigation_schedule_add(&request, repeat)) {
        daemon_fail(rsp, "navigation queue is full.\n");
        return;
    }

    space_navigation_last_ingress = move ? 0 : claim.time;
    space_navigation_schedule_pump();
}

void space_navigation_command(FILE *rsp, char **message)
{
    space_navigation_spaces_read();
    space_navigation_run_request(rsp, message);
    space_navigation_spaces_unload();
}
