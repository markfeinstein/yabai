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

TEST_FUNC(mouse_handler_strip_pan_cancel_pending_survives_momentum_and_non_chord_scroll,
{
    TEST_OVERRIDE(strip_wheel_mode, STRIP_WHEEL_SNAP);
    struct mouse_state mouse_state = {0};
    struct mouse_handler_context context = {
        .mouse_state = &mouse_state,
        .strip_pan_claimed = true,
        .strip_pan_tracking = true,
        .strip_pan_cancel_pending = false,
    };

    // With g_event_loop stopped, event_loop_try_post returns false, simulating a full queue.
    CGEventRef ended = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, 0, -20);
    CGEventRef momentum = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, 0, -10);
    CGEventRef plain_began = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, 0, -10);
    TEST_CHECK(ended != NULL && momentum != NULL && plain_began != NULL, true);
    if (ended && momentum && plain_began) {
        CGEventSetFlags(ended, kCGEventFlagMaskControl | kCGEventFlagMaskAlternate);
        CGEventSetIntegerValueField(ended, kCGScrollWheelEventScrollPhase, kCGScrollPhaseEnded);
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, ended, &context) == NULL, true);
        TEST_CHECK(context.strip_pan_tracking, false);
        TEST_CHECK(context.strip_pan_cancel_pending, true);

        // Momentum and subsequent non-chord scrolls must not discard strip_pan_cancel_pending.
        CGEventSetIntegerValueField(momentum, kCGScrollWheelEventMomentumPhase, kCGMomentumScrollPhaseContinue);
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, momentum, &context) == NULL, true);
        TEST_CHECK(context.strip_pan_cancel_pending, true);

        CGEventSetFlags(plain_began, 0);
        CGEventSetIntegerValueField(plain_began, kCGScrollWheelEventScrollPhase, kCGScrollPhaseBegan);
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, plain_began, &context) == plain_began, true);
        TEST_CHECK(context.strip_pan_claimed, false);
        TEST_CHECK(context.strip_pan_cancel_pending, true);
    }
    if (ended) CFRelease(ended);
    if (momentum) CFRelease(momentum);
    if (plain_began) CFRelease(plain_began);
})

TEST_FUNC(mouse_handler_strip_pan_handles_unphased_momentum_end_nonchord_and_tap_disabled,
{
    TEST_OVERRIDE(strip_wheel_mode, STRIP_WHEEL_SNAP);
    struct mouse_state mouse_state = {0};
    struct mouse_handler_context context = {
        .mouse_state = &mouse_state,
        .strip_pan_claimed = true,
        .strip_pan_tracking = true,
        .strip_pan_cancel_pending = false,
    };

    // An unphased mouse wheel event during an active pan passes through without
    // clearing strip_pan_claimed or stranding the active trackpad gesture.
    CGEventRef wheel = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, -5, 0);
    CGEventRef momentum_end = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, 0, -2);
    CGEventRef nonchord_may_begin = CGEventCreateScrollWheelEvent(NULL, kCGScrollEventUnitPixel, 2, 0, -2);
    TEST_CHECK(wheel != NULL && momentum_end != NULL && nonchord_may_begin != NULL, true);
    if (wheel && momentum_end && nonchord_may_begin) {
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, wheel, &context) == wheel, true);
        TEST_CHECK(context.strip_pan_claimed, true);
        TEST_CHECK(context.strip_pan_tracking, true);

        // Non-chord MayBegin while still tracking cancels (setting cancel_pending on full queue).
        CGEventSetFlags(nonchord_may_begin, 0);
        CGEventSetIntegerValueField(nonchord_may_begin, kCGScrollWheelEventScrollPhase, kCGScrollPhaseMayBegin);
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, nonchord_may_begin, &context) == nonchord_may_begin, true);
        TEST_CHECK(context.strip_pan_claimed, false);
        TEST_CHECK(context.strip_pan_tracking, false);
        TEST_CHECK(context.strip_pan_cancel_pending, true);

        // kCGMomentumScrollPhaseEnd clears strip_pan_claimed once tracking is false.
        context.strip_pan_claimed = true;
        context.strip_pan_tracking = false;
        context.strip_pan_cancel_pending = false;
        CGEventSetIntegerValueField(momentum_end, kCGScrollWheelEventMomentumPhase, kCGMomentumScrollPhaseEnd);
        TEST_CHECK(mouse_handler(NULL, kCGEventScrollWheel, momentum_end, &context) == NULL, true);
        TEST_CHECK(context.strip_pan_claimed, false);

        // kCGEventTapDisabledByTimeout preserves strip_pan_cancel_pending if the queue is full.
        context.strip_pan_claimed = true;
        context.strip_pan_tracking = true;
        context.strip_pan_cancel_pending = false;
        (void) mouse_handler(NULL, kCGEventTapDisabledByTimeout, wheel, &context);
        TEST_CHECK(context.strip_pan_claimed, false);
        TEST_CHECK(context.strip_pan_tracking, false);
        TEST_CHECK(context.strip_pan_cancel_pending, true);
    }
    if (wheel) CFRelease(wheel);
    if (momentum_end) CFRelease(momentum_end);
    if (nonchord_may_begin) CFRelease(nonchord_may_begin);
})

#undef MOUSE_HANDLER_TEST_SETUP
