// Coalesces relative space navigation requests.
//
// A navigation waits on WindowServer and applications for tens of
// milliseconds, while a held key repeats every 30 ms. Queuing every request
// would keep switching long after the key is released. The accept thread
// therefore lets a `space --navigate focus|step next|prev` request join the one
// already waiting in the event queue, and answers it at once.
//
// A key repeat, which arrives less than SPACE_NAVIGATION_REPEAT_NS after the
// previous request, only keeps the pending step. A separate key press adds a
// step, so pressing a key three times still moves three spaces. A group that
// a repeat starts is marked, so that the navigation schedule, which queues
// the steps of groups already handled, keeps at most one of them pending too.
//
// Each request reaches us through skhd, a shell and the yabai client, whose
// start varies with load: during a switch, repeats sent 30 ms apart arrived
// more than 50 ms apart, counted as presses, and a held key went on for two
// Desktops after its release. Presses a person makes in a row are at least
// about 100 ms apart, so the bound sits between the two.
//
// Load compresses the gaps between presses too: two presses 100 ms apart
// can arrive 70 ms apart, and the second would count as a repeat and be lost.
// A held key is not released between its repeats, so a key released since
// shortly before the previous request makes a request a press however soon
// it came. The previous request may have reached us after its own key was
// released, when skhd, the shell or the client was slow, by up to
// SPACE_NAVIGATION_RELEASE_NS.
//
// Requests sent without a key, as by a script, only have the timing. A sender
// that wants every request to count says `step` instead of `focus`: such a
// request is a press whatever its timing.

#define SPACE_NAVIGATION_ABSOLUTE 2
#define SPACE_NAVIGATION_PRESS    3 // Times the direction, for `step`.

#define SPACE_NAVIGATION_REPEAT_NS  75000000ULL
#define SPACE_NAVIGATION_RELEASE_NS 150000000ULL

struct space_navigation_group
{
    struct space_navigation_group *next;
    int owner;
    int steps;
    int direction;
    uint64_t first_time;
    uint64_t time;
    bool repeat;
    uint64_t gap;       // The shortest gap inside this relative group.
};

static struct
{
    pthread_mutex_t lock;
    struct space_navigation_group *first;
    struct space_navigation_group *last;
    bool open;

    // The last relative request, grouped or not.
    int direction;
    uint64_t time;
} g_space_navigation_queue = {
    .lock = PTHREAD_MUTEX_INITIALIZER
};

static struct space_navigation_claim g_space_navigation_claim;

static bool space_navigation_request_token(const char **cursor, const char *end, const char **token)
{
    const char *terminator = memchr(*cursor, '\0', end - *cursor);
    if (!terminator) return false;

    *token = *cursor;
    *cursor = terminator + 1;

    return true;
}

static bool space_navigation_request_number(const char *token, bool allow_zero)
{
    char *number_end = NULL;
    float value = strtof(token, &number_end);

    if (number_end == token || *number_end != '\0' || !isfinite(value)) return false;

    return value <= 1.0f && (allow_zero ? value >= 0.0f : value > 0.0f);
}

// Mission Control indices use the same decimal digits and INT_MAX bound as
// token_to_value. Resolution against the topology stays on the event loop.
static bool space_navigation_request_index(const char *token)
{
    if (!*token) return false;
    int index = 0;
    for (const char *cursor = token; *cursor; ++cursor) {
        if (*cursor < '0' || *cursor > '9') return false;
        int digit = *cursor - '0';
        if (index > (INT_MAX - digit) / 10) return false;
        index = index * 10 + digit;
    }
    return true;
}

// Returns 1 for `space --navigate focus next [<effect> <duration>]`, where the
// effect is crossfade, veil or a starting opacity, -1 for prev, and 0 for
// anything else, including an incomplete message. Without an effect the
// daemon's settings choose it. With `step` for focus the direction is
// multiplied by SPACE_NAVIGATION_PRESS. A decimal index returns
// SPACE_NAVIGATION_ABSOLUTE: it carries timing but is never coalesced.
static int space_navigation_request_direction(const char *bytes, int length)
{
    int size;
    if (length < (int) sizeof(size)) return 0;

    memcpy(&size, bytes, sizeof(size));
    if (size <= 0 || size != length - (int) sizeof(size)) return 0;

    // The message ends with an empty token: the fifth without an effect, the
    // seventh with one.
    const char *cursor = bytes + sizeof(size);
    const char *end = cursor + size;
    const char *token[7];
    int count = 0;

    while (cursor != end) {
        if (count == 7 || !space_navigation_request_token(&cursor, end, &token[count])) return 0;
        ++count;
    }

    if ((count != 5 && count != 7) || *token[count - 1] != '\0') return 0;
    if (strcmp(token[0], "space") != 0 || strcmp(token[1], "--navigate") != 0) return 0;

    bool press = strcmp(token[2], "step") == 0;
    if (!press && strcmp(token[2], "focus") != 0) return 0;

    if (count == 7) {
        if (strcmp(token[4], "crossfade") != 0 && strcmp(token[4], "veil") != 0
            && !space_navigation_request_number(token[4], false)) return 0;
        if (!space_navigation_request_number(token[5], true)) return 0;
    }

    if (strcmp(token[3], "next") == 0) return press ? SPACE_NAVIGATION_PRESS : 1;
    if (strcmp(token[3], "prev") == 0) return press ? -SPACE_NAVIGATION_PRESS : -1;
    if (space_navigation_request_index(token[3])) return SPACE_NAVIGATION_ABSOLUTE;

    return 0;
}

// Seconds since a key was last released, anywhere.
static double space_navigation_seconds_since_key_up(void)
{
    return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGEventKeyUp);
}

// Accept thread. Returns true when the request joined the waiting one, and
// must be answered instead of posted. Any other request closes the group, so
// requests still run in the order they arrived.
static bool space_navigation_queue_join(int sockfd, int direction, uint64_t now)
{
    bool absolute = direction == SPACE_NAVIGATION_ABSOLUTE;
    bool press = abs(direction) == SPACE_NAVIGATION_PRESS;
    if (absolute) direction = 0;
    if (press) direction /= SPACE_NAVIGATION_PRESS;
    bool joined = false;
    double key_up = direction ? space_navigation_seconds_since_key_up() : 0.0;

    pthread_mutex_lock(&g_space_navigation_queue.lock);

    struct space_navigation_group *last = g_space_navigation_queue.last;
    uint64_t since = now - g_space_navigation_queue.time;
    bool released = key_up * 1e9 < (double) (since + SPACE_NAVIGATION_RELEASE_NS);
    bool repeat = !press && direction && direction == g_space_navigation_queue.direction
               && since < SPACE_NAVIGATION_REPEAT_NS && !released;

    if (direction) {
        g_space_navigation_queue.direction = direction;
        g_space_navigation_queue.time = now;
    }

    if (absolute) {
        g_space_navigation_queue.direction = 0;
        g_space_navigation_queue.time = now;
        g_space_navigation_queue.open = false;
    }

    if (!direction && !absolute) {
        g_space_navigation_queue.open = false;
    } else if (direction && last && g_space_navigation_queue.open) {
        if (!repeat) last->steps += direction;
        if (since < last->gap) last->gap = since;

        last->direction = direction;
        last->time = now;
        joined = true;
    } else {
        struct space_navigation_group *group = malloc(sizeof(*group));
        g_space_navigation_queue.open = direction && group != NULL;

        if (group) {
            *group = (struct space_navigation_group) {
                .owner = sockfd,
                .steps = direction,
                .direction = direction,
                .first_time = now,
                .time = now,
                .repeat = repeat,
                .gap = UINT64_MAX
            };

            if (last) last->next = group;
            else g_space_navigation_queue.first = group;

            g_space_navigation_queue.last = group;
        }
    }

    pthread_mutex_unlock(&g_space_navigation_queue.lock);

    return joined;
}

// Event loop, before each daemon message is read. The waiting request takes
// the steps of its group; its socket stays open until then, so no other
// connection can reuse the descriptor.
void space_navigation_queue_claim(int sockfd)
{
    pthread_mutex_lock(&g_space_navigation_queue.lock);

    struct space_navigation_group *first = g_space_navigation_queue.first;
    bool matched = first && first->owner == sockfd;
    g_space_navigation_claim = (struct space_navigation_claim) {
        .active = matched && first->direction != 0,
        .steps = matched ? first->steps : 0,
        .repeat = matched && first->repeat,
        .gap = matched ? first->gap : UINT64_MAX,
        .first_time = matched ? first->first_time : 0,
        .time = matched ? first->time : 0
    };

    if (matched) {
        g_space_navigation_queue.first = first->next;

        if (g_space_navigation_queue.last == first) {
            g_space_navigation_queue.last = NULL;
            g_space_navigation_queue.open = false;
        }

        free(first);
    }

    pthread_mutex_unlock(&g_space_navigation_queue.lock);
}

// Accept thread, for a request that space_navigation_accept left to be posted
// and that is refused or dropped instead. Its group would wait for a claim
// that never comes and take the steps of later presses.
void space_navigation_queue_withdraw(int sockfd)
{
    pthread_mutex_lock(&g_space_navigation_queue.lock);

    struct space_navigation_group *previous = NULL;
    for (struct space_navigation_group *group = g_space_navigation_queue.first; group; previous = group, group = group->next) {
        if (group->owner != sockfd) continue;

        if (previous) previous->next = group->next;
        else g_space_navigation_queue.first = group->next;

        if (g_space_navigation_queue.last == group) {
            g_space_navigation_queue.last = previous;
            g_space_navigation_queue.open = false;
        }

        free(group);
        break;
    }

    pthread_mutex_unlock(&g_space_navigation_queue.lock);
}

// Event loop, while the claimed request is handled.
struct space_navigation_claim space_navigation_queue_claimed(void)
{
    return g_space_navigation_claim;
}

// Accept thread. The client sends its whole request right after connecting;
// a request that is not readable almost at once is posted as usual.
bool space_navigation_accept(int sockfd)
{
    char bytes[128];
    int direction = 0;
    struct pollfd readable = { .fd = sockfd, .events = POLLIN };

    if (poll(&readable, 1, 10) == 1) {
        ssize_t length = recv(sockfd, bytes, sizeof(bytes), MSG_PEEK);
        if (length > 0) direction = space_navigation_request_direction(bytes, (int) length);
    }

    if (!space_navigation_queue_join(sockfd, direction, read_os_timer())) return false;

    while (recv(sockfd, bytes, sizeof(bytes), MSG_DONTWAIT) > 0);
    socket_close(sockfd);

    return true;
}
