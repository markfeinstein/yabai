static unsigned mouse_handler_test_attempts;
static CGEventMask mouse_handler_test_last_mask;
static bool mouse_handler_test_available;
static bool mouse_handler_test_enabled;
static bool mouse_handler_test_fail_enable;

static void mouse_handler_test_port_callback(CFMachPortRef port, void *message, CFIndex size, void *context)
{
}

static CFMachPortRef mouse_handler_test_create_tap(CGEventTapLocation location,
                                                  CGEventTapPlacement placement,
                                                  CGEventTapOptions options,
                                                  CGEventMask mask,
                                                  CGEventTapCallBack callback, void *context)
{
    ++mouse_handler_test_attempts;
    mouse_handler_test_last_mask = mask;
    if (!mouse_handler_test_available) return NULL;
    mouse_handler_test_enabled = true;
    return CFMachPortCreate(NULL, mouse_handler_test_port_callback, NULL, NULL);
}

static void mouse_handler_test_enable_tap(CFMachPortRef port, bool enable)
{
    mouse_handler_test_enabled = enable && !mouse_handler_test_fail_enable;
}

static bool mouse_handler_test_tap_is_enabled(CFMachPortRef port)
{
    return mouse_handler_test_enabled;
}

#define MOUSE_HANDLER_TEST_SETUP(available) do { \
    TEST_OVERRIDE(mouse_handler_tap_create, mouse_handler_test_create_tap); \
    TEST_OVERRIDE(mouse_handler_tap_enable, mouse_handler_test_enable_tap); \
    TEST_OVERRIDE(mouse_handler_tap_is_enabled, mouse_handler_test_tap_is_enabled); \
    TEST_OVERRIDE(mouse_handler_test_available, (available)); \
    TEST_OVERRIDE(mouse_handler_test_fail_enable, false); \
    TEST_OVERRIDE(mouse_handler_test_enabled, false); \
    TEST_OVERRIDE(mouse_handler_test_attempts, 0); \
    TEST_OVERRIDE(mouse_handler_test_last_mask, 0); \
} while (0)

TEST_FUNC(mocked_upstream_mouse_handler_failed_start_does_not_retry_immediately,
{
    struct mouse_state state = {0};
    MOUSE_HANDLER_TEST_SETUP(false);

    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK), false);
    TEST_CHECK(state.handle == NULL && !state.thread_started, true);
    CFRunLoopTimerRef initial_timer = state.retry_timer;
    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK_FFM), false);
    TEST_CHECK(mouse_handler_test_attempts, 1);
    TEST_CHECK(mouse_handler_test_last_mask, MOUSE_EVENT_MASK);
    TEST_CHECK(state.retry_timer && state.retry_timer == initial_timer, true);
    if (state.retry_timer) {
        CFRunLoopTimerRef timer = state.retry_timer;
        CFRetain(timer);
        TEST_CHECK(CFRunLoopContainsTimer(CFRunLoopGetMain(), timer, kCFRunLoopCommonModes), true);
        TEST_CHECK(CFRunLoopTimerGetInterval(timer), 5.0);
        TEST_CHECK(CFRunLoopTimerGetNextFireDate(timer) > CFAbsoluteTimeGetCurrent(), true);

        // A retry sees the latest request and reuses the timer if creation still fails.
        mouse_handler_retry(timer, &state);
        TEST_CHECK(mouse_handler_test_attempts, 2);
        TEST_CHECK(mouse_handler_test_last_mask, MOUSE_EVENT_MASK_FFM);
        TEST_CHECK(state.retry_timer == timer, true);
        TEST_CHECK(state.handle == NULL && !state.thread_started, true);

        // Failure after worker creation must also leave no installed resources.
        mouse_handler_test_available = true;
        mouse_handler_test_fail_enable = true;
        mouse_handler_retry(timer, &state);
        TEST_CHECK(mouse_handler_test_attempts, 3);
        TEST_CHECK(state.retry_timer == timer, true);
        TEST_CHECK(state.handle == NULL && !state.thread_started, true);

        mouse_handler_test_fail_enable = false;
        mouse_handler_retry(timer, &state);
        TEST_CHECK(mouse_handler_test_attempts, 4);
        TEST_CHECK(state.handle != NULL && state.thread_started, true);
        TEST_CHECK(mouse_handler_test_enabled, true);
        TEST_CHECK(state.retry_timer == NULL && !CFRunLoopTimerIsValid(timer), true);
        CFRelease(timer);
    }
    mouse_handler_end(&state);
    TEST_CHECK(state.handle == NULL && !state.thread_started, true);
    TEST_CHECK(mouse_handler_test_enabled, false);
})

TEST_FUNC(mocked_upstream_mouse_handler_normal_start_and_restart_ignore_cancelled_retry,
{
    struct mouse_state state = {0};
    MOUSE_HANDLER_TEST_SETUP(true);

    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK_FFM), true);
    TEST_CHECK(state.handle != NULL && state.thread_started, true);
    TEST_CHECK(state.retry_timer == NULL, true);
    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK_FFM), true);
    TEST_CHECK(mouse_handler_test_attempts, 1);
    mouse_handler_end(&state);
    TEST_CHECK(state.handle == NULL && state.runloop == NULL && !state.thread_started, true);

    mouse_handler_test_available = false;
    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK_FFM), false);
    TEST_CHECK(state.retry_timer != NULL, true);
    CFRunLoopTimerRef old_timer = state.retry_timer;
    if (old_timer) CFRetain(old_timer);
    mouse_handler_end(&state);
    TEST_CHECK(state.retry_timer == NULL, true);
    if (old_timer) TEST_CHECK(CFRunLoopTimerIsValid(old_timer), false);

    TEST_CHECK(mouse_handler_begin(&state, MOUSE_EVENT_MASK), false);
    TEST_CHECK(state.retry_timer != NULL && state.retry_timer != old_timer, true);
    mouse_handler_test_available = true;
    if (old_timer) {
        mouse_handler_retry(old_timer, &state);
        TEST_CHECK(mouse_handler_test_attempts, 3);
        CFRelease(old_timer);
    }
    if (state.retry_timer) mouse_handler_retry(state.retry_timer, &state);
    TEST_CHECK(mouse_handler_test_attempts, 4);
    TEST_CHECK(mouse_handler_test_last_mask, MOUSE_EVENT_MASK);
    TEST_CHECK(state.handle != NULL && state.thread_started, true);
    mouse_handler_end(&state);
    mouse_handler_end(&state);
    TEST_CHECK(state.handle == NULL && state.runloop == NULL && !state.thread_started, true);
    TEST_CHECK(mouse_handler_test_enabled, false);
})

#undef MOUSE_HANDLER_TEST_SETUP
