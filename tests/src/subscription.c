TEST_FUNC(subscription_client_prints_complete_frames_only,
{
    int pair[2];
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    const char line[] = "{\"event\":\"system_woke\"}\n";
    struct daemon_response_frame frame = { .magic = DAEMON_RESPONSE_FRAME_MAGIC, .length = sizeof(line) - 1 };
    for (int i = 0; i < 3; ++i) {
        size_t length = i == 2 ? 5 : frame.length;
        TEST_CHECK(write(pair[0], &frame, sizeof(frame)), (ssize_t) sizeof(frame));
        TEST_CHECK(write(pair[0], line, length), (ssize_t) length);
    }
    close(pair[0]);
    FILE *out = tmpfile();
    TEST_CHECK(client_read_subscription(pair[1], out, stderr), EXIT_FAILURE);
    TEST_CHECK(ftell(out), (long) (2 * frame.length));
    fclose(out);
    close(pair[1]);
});

static bool subscription_test_emit(void *context)
{
    struct window window = { .id = 481 };
    event_signal_push(SIGNAL_SPACE_CHANGED, NULL);
    event_signal_push(SIGNAL_WINDOW_FOCUSED, &window);
    return true;
}

TEST_FUNC(subscription_streams_initial_state_then_only_requested_events,
{
    struct event_loop saved;
    struct daemon_message_admission admission;
    if (!daemon_io_test_start(test_name, &saved, &admission)) return false;
    int pair[2];
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    TEST_CHECK(daemon_message_admission_acquire(&g_daemon_message_admission), true);
    TEST_CHECK(daemon_io_enqueue_fd(pair[0]), true);
    char body[] = "subscribe\0window_focused\0";
    int length = sizeof(body);
    TEST_CHECK(write(pair[1], &length, sizeof(length)), (ssize_t) sizeof(length));
    TEST_CHECK(write(pair[1], body, sizeof(body)), (ssize_t) sizeof(body));
    FILE *out = tmpfile();
    TEST_CHECK(client_read_response_fd(pair[1], out, out, 1000), EXIT_SUCCESS);
    TEST_CHECK(daemon_io_test_wait_for_admission(0, 1000), true);
    TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_test_emit, NULL), true);
    TEST_CHECK(client_read_response_fd(pair[1], out, out, 1000), EXIT_SUCCESS);
    rewind(out);
    char line[512] = {0};
    TEST_CHECK(fgets(line, sizeof(line), out) && strstr(line, "\"event\":\"snapshot\""), true);
    TEST_CHECK(fgets(line, sizeof(line), out) && strstr(line, "\"event\":\"window_focused\"") &&
               strstr(line, "\"window\":481") && strstr(line, "\"sequence\":1"), true);
    fclose(out);
    close(pair[1]);
    daemon_io_test_stop(saved, admission);
    TEST_CHECK(subscription_count, 0);
});

TEST_FUNC(subscription_rejects_unknown_filters_and_drops_slow_peers,
{
    int pair[2];
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    FILE *errors = tmpfile();
    TEST_CHECK(subscription_open(pair[0], "not_an_event", errors), false);
    rewind(errors);
    TEST_CHECK(fgetc(errors), (int) DAEMON_MESSAGE_FAILURE_MARKER);
    int size = 1024;
    TEST_CHECK(setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof(size)), 0);
    TEST_CHECK(subscription_open(pair[0], "", errors), true);
    TEST_CHECK(subscription_count, 1);
    for (int i = 0; i < 10000 && subscription_count; ++i) subscription_publish(SIGNAL_SYSTEM_WOKE, NULL);
    TEST_CHECK(subscription_count, 0);
    subscription_close_all();
    close(pair[1]);
    fclose(errors);
});
