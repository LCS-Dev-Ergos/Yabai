// A scripting-addition request must fit the payload's message size; one that
// does not is refused before it is built past its buffer or sent. It has
// succeeded only when the payload says so.

struct sa_request_listener
{
    int sockfd;
    int received;
    char reply; // Sent after the request unless it is 0.
    useconds_t delay;
};

// Reads one request as the payload does, length first, answers and hangs up.
static void *sa_request_serve(void *context)
{
    struct sa_request_listener *listener = context;

    int sockfd = accept(listener->sockfd, NULL, NULL);
    if (sockfd == -1) return NULL;

    int16_t length = 0;
    if (read(sockfd, &length, sizeof(length)) == sizeof(length)) {
        char message[SA_SOCKET_BUFF_LEN];
        int received = 0;

        while (received < length) {
            ssize_t count = read(sockfd, message + received, length - received);
            if (count <= 0) break;
            received += count;
        }

        listener->received = sizeof(length) + received;
    }

    usleep(listener->delay);
    if (listener->reply) send(sockfd, &listener->reply, 1, MSG_NOSIGNAL);
    close(sockfd);
    return NULL;
}

static enum sa_result sa_request_focus(struct sa_request_listener *listener, char reply, useconds_t delay)
{
    listener->reply = reply;
    listener->delay = delay;

    pthread_t server;
    pthread_create(&server, NULL, sa_request_serve, listener);
    enum sa_result result = scripting_addition_try_focus_space(1);
    pthread_join(server, NULL);
    return result;
}

static TEST_SIG(sa_request_bounds)
{
    char *test_name = "sa_request_bounds";
    bool result = true;

    char path[64];
    snprintf(path, sizeof(path), "/tmp/yabai-sa-test-%d.socket", getpid());
    unlink(path);

    struct sockaddr_un address = { .sun_family = AF_UNIX };
    snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);

    struct sa_request_listener listener = { .sockfd = socket(AF_UNIX, SOCK_STREAM, 0), .reply = SA_REPLY_DONE };
    if (listener.sockfd == -1) return false;
    if (bind(listener.sockfd, (struct sockaddr *) &address, sizeof(address)) != 0 || listen(listener.sockfd, 4) != 0) {
        close(listener.sockfd);
        unlink(path);
        return false;
    }

    char saved_path[sizeof(g_sa_socket_file)];
    memcpy(saved_path, g_sa_socket_file, sizeof(saved_path));
    snprintf(g_sa_socket_file, sizeof(g_sa_socket_file), "%s", path);

    // Length, opcode, Space and count take 15 bytes: 1020 windows fill 4095
    // of the 4096, and the payload reads them all.
    static uint32_t windows[4000];
    pthread_t server;
    pthread_create(&server, NULL, sa_request_serve, &listener);
    TEST_CHECK(scripting_addition_move_window_list_to_space(1, windows, 1020), true);
    pthread_join(server, NULL);
    TEST_CHECK(listener.received, 4095);

    // One more window, or far more, is refused without connecting.
    TEST_CHECK(scripting_addition_move_window_list_to_space(1, windows, 1021), false);
    TEST_CHECK(scripting_addition_move_window_list_to_space(1, windows, 4000), false);

    struct pollfd pending = { .fd = listener.sockfd, .events = POLLIN };
    TEST_CHECK(poll(&pending, 1, 0), 0);

    TEST_CHECK(sa_request_focus(&listener, SA_REPLY_DONE, 0), SA_RESULT_DONE);
    TEST_CHECK(listener.received, 11);
    TEST_CHECK(sa_request_focus(&listener, SA_REPLY_REFUSED, 0), SA_RESULT_FAILED);

    // Dock went away, or answers after the daemon stopped waiting.
    TEST_CHECK(sa_request_focus(&listener, 0, 0), SA_RESULT_UNCONFIRMED);
    TEST_CHECK(sa_request_focus(&listener, SA_REPLY_DONE, 1200000), SA_RESULT_UNCONFIRMED);

    close(listener.sockfd);
    unlink(path);
    TEST_CHECK(scripting_addition_try_focus_space(1), SA_RESULT_FAILED);
    memcpy(g_sa_socket_file, saved_path, sizeof(saved_path));
    return result;
}
