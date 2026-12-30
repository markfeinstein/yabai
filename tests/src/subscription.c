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

TEST_FUNC(subscription_client_accepts_large_complete_state_frames,
{
    int pair[2];
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    int capacity = 65536;
    TEST_CHECK(setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &capacity, sizeof(capacity)), 0);
    TEST_CHECK(setsockopt(pair[1], SOL_SOCKET, SO_RCVBUF, &capacity, sizeof(capacity)), 0);
    char line[8192];
    memset(line, ' ', sizeof(line));
    line[sizeof(line)-1] = '\n';
    struct daemon_response_frame frame = { .magic = DAEMON_RESPONSE_FRAME_MAGIC, .length = sizeof(line) };
    TEST_CHECK(write(pair[0], &frame, sizeof(frame)), (ssize_t)sizeof(frame));
    TEST_CHECK(write(pair[0], line, sizeof(line)), (ssize_t)sizeof(line));
    frame.length = WORKSPACE_STATE_MAX_BYTES + 1;
    TEST_CHECK(write(pair[0], &frame, sizeof(frame)), (ssize_t)sizeof(frame));
    close(pair[0]);
    FILE *out = tmpfile();
    TEST_CHECK(client_read_subscription(pair[1], out, stderr), EXIT_FAILURE);
    TEST_CHECK(ftell(out), (long)sizeof(line));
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

static int subscription_state_test_connect(const char *body, int length, int send_buffer, int *server_fd)
{
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return -1;
    if (send_buffer && setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &send_buffer, sizeof(send_buffer)) != 0) goto fail;
    if (!daemon_message_admission_acquire(&g_daemon_message_admission)) goto fail;
    if (!daemon_io_enqueue_fd(pair[0])) {
        daemon_message_admission_release(&g_daemon_message_admission);
        goto fail;
    }
    if (server_fd) *server_fd = pair[0];
    uint64_t deadline = socket_io_deadline_after_ms(1000);
    if (socket_io_write_all_until(pair[1], &length, sizeof(length), deadline) &&
        socket_io_write_all_until(pair[1], body, (size_t) length, deadline)) return pair[1];
    close(pair[1]);
    return -1;
fail:
    close(pair[0]);
    close(pair[1]);
    return -1;
}

static NSDictionary *subscription_state_test_read(int fd, uint32_t timeout_ms, uint32_t *length)
{
    struct daemon_response_frame frame;
    uint64_t deadline = socket_io_deadline_after_ms(timeout_ms);
    if (!socket_io_read_exact_until(fd, &frame, sizeof(frame), deadline) ||
        !daemon_response_frame_is_valid(&frame) || frame.failed || !frame.length ||
        frame.length > WORKSPACE_STATE_MAX_BYTES) return nil;
    NSMutableData *data = [NSMutableData dataWithLength:frame.length];
    char *bytes = [data mutableBytes];
    if (!socket_io_read_exact_until(fd, bytes, frame.length, deadline) ||
        bytes[frame.length - 1] != '\n' || memchr(bytes, '\n', frame.length - 1)) return nil;
    if (length) *length = frame.length;
    return [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
}

static int subscription_state_test_phase;

static bool subscription_state_test_next_phase(void *context)
{
    (void) context;
    ++subscription_state_test_phase;
    return true;
}

static bool subscription_state_test_space_query(FILE *rsp, enum workspace_state_section section, uint64_t properties)
{
    if (section != WORKSPACE_STATE_SPACES || (properties & (SPACE_PROPERTY_UUID | SPACE_PROPERTY_LABEL))) return false;
    static const char *inventories[] = {
        "[\n{\"id\":9007199254740993,\"index\":8},{\"id\":18446744073709551615,\"index\":4},{\"id\":4,\"index\":3}]\n",
        "[{\"id\":4,\"index\":3},{\"id\":18446744073709551615,\"index\":4},{\"id\":9007199254740993,\"index\":8}]",
        "[{\"id\":18446744073709551615,\"index\":6},{\"id\":5,\"index\":2}]",
        "[{\"id\":18446744073709551615,\"index\":6},{\"id\":5,\"index\":2},{\"id\":9007199254740993,\"index\":7}]",
        "[{\"id\":5},{\"id\":5}]"
    };
    fputs(inventories[subscription_state_test_phase], rsp);
    return true;
}

TEST_FUNC(subscription_state_snapshot_and_deltas_over_daemon_ipc,
{
    TEST_OVERRIDE(workspace_state_test_query, subscription_state_test_space_query);
    subscription_state_test_phase = 0;
    struct event_loop saved;
    struct daemon_message_admission admission;
    if (!daemon_io_test_start(test_name, &saved, &admission)) return false;
    const char body[] = "subscribe\0--state\0spaces\0";
    int fd = subscription_state_test_connect(body, sizeof(body), 0, NULL);
    TEST_CHECK(fd >= 0, true);
    if (fd >= 0) {
        NSDictionary *snapshot = subscription_state_test_read(fd, 1000, NULL);
        TEST_CHECK([snapshot[@"event"] isEqual:@"snapshot"], true);
        TEST_CHECK([snapshot[@"revision"] isEqual:@0], true);
        NSDictionary *state = snapshot[@"state"];
        TEST_CHECK([state count], 1U);
        TEST_CHECK(([state[@"spaces"] isEqual:@[@{@"id": @9007199254740993ULL, @"index": @8},
                                                @{@"id": @(UINT64_MAX), @"index": @4},
                                                @{@"id": @4, @"index": @3}]]), true);
        TEST_CHECK(daemon_io_test_wait_for_admission(0, 1000), true);

        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_next_phase, NULL), true);
        struct pollfd peer = { .fd = fd, .events = POLLIN };
        TEST_CHECK(poll(&peer, 1, 300), 0); // Reorder alone must not advance the revision.

        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_next_phase, NULL), true);
        NSDictionary *delta = subscription_state_test_read(fd, 1000, NULL);
        TEST_CHECK([delta[@"event"] isEqual:@"delta"], true);
        TEST_CHECK([delta[@"revision"] isEqual:@1], true);
        TEST_CHECK([delta[@"changes"] count], 1U);
        NSDictionary *change = delta[@"changes"][@"spaces"];
        TEST_CHECK(([change[@"remove"] isEqual:@[@4, @9007199254740993ULL]]), true);
        TEST_CHECK(([change[@"upsert"] isEqual:@[@{@"id": @(UINT64_MAX), @"index": @6}, @{@"id": @5, @"index": @2}]]), true);

        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_next_phase, NULL), true);
        delta = subscription_state_test_read(fd, 1000, NULL);
        TEST_CHECK([delta[@"revision"] isEqual:@2], true);
        change = delta[@"changes"][@"spaces"];
        TEST_CHECK([change[@"remove"] isEqual:@[]], true);
        TEST_CHECK(([change[@"upsert"] isEqual:@[@{@"id": @9007199254740993ULL, @"index": @7}]]), true);

        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_next_phase, NULL), true);
        char byte;
        size_t ignored;
        TEST_CHECK(socket_io_read_some_until(fd, &byte, 1, socket_io_deadline_after_ms(1000), &ignored), SOCKET_IO_READ_EOF);
        close(fd);
    }
    daemon_io_test_stop(saved, admission);
    TEST_CHECK(subscription_count, 0);
    TEST_CHECK(event_loop_subscription_timer == NULL, true);
});

static bool subscription_state_test_basic_query(FILE *rsp, enum workspace_state_section section, uint64_t properties)
{
    const uint64_t redacted[] = {
        WINDOW_PROPERTY_PID | WINDOW_PROPERTY_APP | WINDOW_PROPERTY_TITLE |
        WINDOW_PROPERTY_IDENTIFIER | WINDOW_PROPERTY_MARK | WINDOW_PROPERTY_SCRATCHPAD,
        SPACE_PROPERTY_UUID | SPACE_PROPERTY_LABEL,
        DISPLAY_PROPERTY_UUID | DISPLAY_PROPERTY_LABEL
    };
    if (!(properties & 1) || (properties & redacted[section])) return false;
    fprintf(rsp, "[{\"id\":%u}]", (unsigned) section + 1);
    return true;
}

TEST_FUNC(subscription_state_sections_default_and_malformed_lists,
{
    TEST_OVERRIDE(workspace_state_test_query, subscription_state_test_basic_query);
    int pair[2];
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    FILE *errors = tmpfile();
    const char *invalid[] = {
        "--state\0windows,windows\0", "--state\0spaces,\0", "--state\0,displays\0", "--state\0spaces, displays\0",
        "--state\0windows,unknown\0", "--state\0windows\0spaces\0", "window_focused\0--state\0"
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        TEST_CHECK(subscription_open(pair[0], invalid[i], errors), false);
    }
    TEST_CHECK(subscription_count, 0);
    rewind(errors);
    TEST_CHECK(fgetc(errors), (int) DAEMON_MESSAGE_FAILURE_MARKER);
    TEST_CHECK(subscription_open(pair[0], "--state\0", errors), true);
    NSDictionary *state = subscription_state_test_read(pair[1], 1000, NULL)[@"state"];
    TEST_CHECK(([state isEqual:@{@"windows": @[@{@"id": @1}], @"spaces": @[@{@"id": @2}],
                                @"displays": @[@{@"id": @3}]}]), true);
    subscription_close_all();
    close(pair[1]);
    TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);
    TEST_CHECK(subscription_open(pair[0], "--state\0displays,windows\0", errors), true);
    state = subscription_state_test_read(pair[1], 1000, NULL)[@"state"];
    TEST_CHECK(([state isEqual:@{@"windows": @[@{@"id": @1}], @"displays": @[@{@"id": @3}]}]), true);
    subscription_close_all();
    close(pair[1]);
    fclose(errors);
});

static bool subscription_state_test_incomplete_query(FILE *rsp, enum workspace_state_section section, uint64_t properties)
{
    int count;
    CFArrayRef spaces = (CFArrayRef)@[@{@"id64": @42}, @{}];
    (void)display_space_list_from_spaces(spaces, &count);
    return fputs("[{\"id\":42}]",rsp) >= 0;
}

TEST_FUNC(subscription_state_rejects_partially_serialized_spaces,
{
    TEST_OVERRIDE(workspace_state_test_query, subscription_state_test_incomplete_query);
    struct workspace_state_inventory inventory = workspace_state_capture_section(WORKSPACE_STATE_SPACES);
    TEST_CHECK(inventory.by_id == nil, true);
    int count = 0;
    (void)display_space_list_from_spaces((CFArrayRef)@[@{@"id64": @42}, @{}], &count);
    TEST_CHECK(count, 1);
});

static bool subscription_state_test_failing_space_query(FILE *rsp, enum workspace_state_section section, uint64_t properties)
{
    if (!subscription_state_test_phase) return subscription_state_test_basic_query(rsp, section, properties);
    if (section == WORKSPACE_STATE_SPACES) return false;
    return fputs("[{\"id\":1,\"has-focus\":true}]", rsp) >= 0;
}

static bool subscription_state_test_quiet_refresh(void *context)
{
    (void) context;
    ++subscription_state_test_phase;
    // Exercise the idle refresh without waiting for its production interval.
    subscription_state_sample_due = socket_io_monotonic_ns() + 25 * NSEC_PER_MSEC;
    return true;
}

TEST_FUNC(subscription_state_unavailable_section_does_not_end_other_subsets,
{
    TEST_OVERRIDE(workspace_state_test_query, subscription_state_test_failing_space_query);
    subscription_state_test_phase = 0;
    struct event_loop saved;
    struct daemon_message_admission admission;
    if (!daemon_io_test_start(test_name, &saved, &admission)) return false;
    const char space_request[] = "subscribe\0--state\0spaces\0";
    const char window_request[] = "subscribe\0--state\0windows\0";
    int spaces = subscription_state_test_connect(space_request, sizeof(space_request), 0, NULL);
    int windows = subscription_state_test_connect(window_request, sizeof(window_request), 0, NULL);
    TEST_CHECK(spaces >= 0 && windows >= 0, true);
    if (spaces >= 0 && windows >= 0) {
        TEST_CHECK(subscription_state_test_read(spaces, 1000, NULL) != nil, true);
        TEST_CHECK(subscription_state_test_read(windows, 1000, NULL) != nil, true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_quiet_refresh, NULL), true);
        NSDictionary *delta = subscription_state_test_read(windows, 1000, NULL);
        TEST_CHECK([delta[@"revision"] isEqual:@1], true);
        TEST_CHECK([delta[@"changes"][@"windows"][@"upsert"] count], 1U);
        char byte;
        size_t ignored;
        TEST_CHECK(socket_io_read_some_until(spaces, &byte, 1, socket_io_deadline_after_ms(1000), &ignored), SOCKET_IO_READ_EOF);

        int unavailable = subscription_state_test_connect(space_request, sizeof(space_request), 0, NULL);
        TEST_CHECK(unavailable >= 0, true);
        if (unavailable >= 0) {
            FILE *errors = tmpfile();
            TEST_CHECK(client_read_response_fd(unavailable, errors, errors, 1000), EXIT_FAILURE);
            rewind(errors);
            char message[128];
            TEST_CHECK(fgets(message, sizeof(message), errors) && strstr(message, "inventory unavailable"), true);
            fclose(errors);
            close(unavailable);
        }
    }
    if (windows >= 0) close(windows);
    if (spaces >= 0) close(spaces);
    daemon_io_test_stop(saved, admission);
});

static bool subscription_state_test_large_query(FILE *rsp, enum workspace_state_section section, uint64_t properties)
{
    (void) section;
    (void) properties;
    fputc('[', rsp);
    for (unsigned i = 1; i <= 1000; ++i) fprintf(rsp, "%s{\"id\":%u,\"has-focus\":false}", i > 1 ? "," : "", i);
    return fputs("]\n", rsp) >= 0;
}

static bool subscription_state_test_expire_pending(void *context)
{
    int fd = *(int *) context;
    for (int i = 0; i < subscription_count; ++i) {
        struct subscription *sub = &subscriptions[i];
        if (sub->fd != fd || !sub->pending_frame) continue;
        // Advance just this frame's deadline so the test needn't wait five seconds.
        sub->write_deadline = socket_io_monotonic_ns();
        subscription_state_write_due = sub->write_deadline;
        return true;
    }
    return false;
}

static bool subscription_state_test_peer_removed(void *context)
{
    int fd = *(int *) context;
    for (int i = 0; i < subscription_count; ++i) {
        if (subscriptions[i].fd == fd) return false;
    }
    return true;
}

TEST_FUNC(subscription_state_large_frames_and_slow_reader_eviction,
{
    TEST_OVERRIDE(workspace_state_test_query, subscription_state_test_large_query);
    struct event_loop saved;
    struct daemon_message_admission admission;
    if (!daemon_io_test_start(test_name, &saved, &admission)) return false;
    const char body[] = "subscribe\0--state\0windows\0";
    int slow_server = -1;
    int slow = subscription_state_test_connect(body, sizeof(body), 1024, &slow_server);
    int fast = subscription_state_test_connect(body, sizeof(body), 4096, NULL);
    TEST_CHECK(slow >= 0 && fast >= 0, true);
    if (slow >= 0 && fast >= 0) {
        uint32_t length = 0;
        NSDictionary *snapshot = subscription_state_test_read(fast, 3000, &length);
        TEST_CHECK([snapshot[@"state"][@"windows"] count], 1000U);
        TEST_CHECK(length > 4096, true);
        TEST_CHECK(daemon_io_test_wait_for_admission(0, 1000), true);
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_expire_pending, &slow_server), true);

        // Check on the event worker before draining the socket, so the slow
        // peer can't complete its frame in response to this test's reads.
        TEST_CHECK(event_loop_perform_sync(&g_event_loop, subscription_state_test_peer_removed, &slow_server), true);
        struct daemon_response_frame header;
        uint64_t deadline = socket_io_deadline_after_ms(1000);
        TEST_CHECK(socket_io_read_exact_until(slow, &header, sizeof(header), deadline), true);
        TEST_CHECK(daemon_response_frame_is_valid(&header), true);
        TEST_CHECK(header.length, length);
        char block[1024];
        size_t received = 0, count;
        enum socket_io_read_result status;
        while ((status = socket_io_read_some_until(slow, block, sizeof(block), deadline, &count)) == SOCKET_IO_READ_DATA) {
            received += count;
        }
        TEST_CHECK(status, SOCKET_IO_READ_EOF);
        TEST_CHECK(received > 0 && received < length, true);
    }
    if (slow >= 0) close(slow);
    if (fast >= 0) close(fast);
    daemon_io_test_stop(saved, admission);
    TEST_CHECK(subscription_count, 0);
});
