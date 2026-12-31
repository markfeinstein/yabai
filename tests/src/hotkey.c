TEST_FUNC(hotkey_matcher_selects_application_and_window_conditions_before_default,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":["
      "{\"key\":\"h\",\"modifiers\":[\"cmd\"],\"cases\":["
        "{\"application\":{\"bundle_id\":\"com.example.rex\",\"name\":\"Rex Beta\"},"
         "\"window\":{\"title\":\"Main\"},\"disposition\":\"remap\","
         "\"action\":{\"type\":\"synthesize_key\",\"key\":\"h\"}},"
        "{\"disposition\":\"consume_only\"}]},"
      "{\"key\":\"j\",\"modifiers\":[\"ctrl\"],\"cases\":["
        "{\"application\":{\"name\":\"Rex Beta\"},\"window\":{\"title_prefix\":\"Settings - \"},"
         "\"disposition\":\"consume\",\"action\":{\"type\":\"focus_window\",\"direction\":\"south\",\"robust\":true}},"
        "{\"application\":{\"name\":\"Rex Beta\"},\"disposition\":\"pass_through\"},"
        "{\"disposition\":\"consume\",\"action\":{\"type\":\"focus_window\",\"direction\":\"south\",\"robust\":true}}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "match.jsonc", &model, &error), true);
    if (model) {
        struct hotkey_match_result match;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_H,
                                     HOTKEY_MODIFIER_COMMAND, "com.example.rex", "Rex Beta", "Main", &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_REMAP);
        TEST_CHECK(match.repeat, true);
        TEST_CHECK(match.action_count, 1U);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_H,
                                     HOTKEY_MODIFIER_COMMAND, "com.example.rex", "Rex Beta", "Other", &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_CONSUME_ONLY);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_H,
                                     HOTKEY_MODIFIER_COMMAND, "com.apple.Safari", "Safari", NULL, &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_CONSUME_ONLY);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_J,
                                     HOTKEY_MODIFIER_CONTROL, NULL, "Rex Beta", "Settings - Server", &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_CONSUME);
        TEST_CHECK(match.actions[0].data.focus_window.robust, true);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_J,
                                     HOTKEY_MODIFIER_CONTROL, NULL, "Rex Beta", "yabai - calm-reef", &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_PASS_THROUGH);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT, kVK_ANSI_J,
                                     HOTKEY_MODIFIER_CONTROL, NULL, "Mail", "Inbox", &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_CONSUME);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_callback_matches_cached_focused_window_title,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"modifiers\":[\"ctrl\"],\"cases\":["
      "{\"window\":{\"title_prefix\":\"Settings - \"},\"disposition\":\"consume_only\"},"
      "{\"disposition\":\"pass_through\"}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "window-title.jsonc", &model, &error), true);
    if (model) {
        hotkey_manager_install_config(&model->keyboard);
        TEST_OVERRIDE(hotkey_manager.front_pid, 123);
        hotkey_manager_update_focused_window_title(123, "Settings - Server");
        CGEventRef settings = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, true);
        CGEventRef settings_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, false);
        CGEventSetFlags(settings, kCGEventFlagMaskControl);
        CGEventSetFlags(settings_up, kCGEventFlagMaskControl);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, settings, NULL) == NULL, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, settings_up, NULL) == NULL, true);
        CFRelease(settings);
        CFRelease(settings_up);

        hotkey_manager_update_focused_window_title(123, "yabai - calm-reef");
        CGEventRef terminal = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, true);
        CGEventRef terminal_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, false);
        CGEventSetFlags(terminal, kCGEventFlagMaskControl);
        CGEventSetFlags(terminal_up, kCGEventFlagMaskControl);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, terminal, NULL) == terminal, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, terminal_up, NULL) == terminal_up, true);
        CFRelease(terminal);
        CFRelease(terminal_up);
        hotkey_manager_install_config(NULL);
        hotkey_manager_update_focused_window_title(0, NULL);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_matcher_distinguishes_sided_modifiers_and_accepts_fn,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\","
      "\"modifiers\":[\"left_cmd\",\"fn\"],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "sided.jsonc", &model, &error), true);
    if (model) {
        struct hotkey_match_result match;
        uint16_t left = HOTKEY_MODIFIER_COMMAND | HOTKEY_MODIFIER_LEFT_COMMAND | HOTKEY_MODIFIER_FN;
        uint16_t right = HOTKEY_MODIFIER_COMMAND | HOTKEY_MODIFIER_RIGHT_COMMAND | HOTKEY_MODIFIER_FN;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT,
                                     kVK_ANSI_H, left, NULL, NULL, NULL, &match), true);
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT,
                                     kVK_ANSI_H, right, NULL, NULL, NULL, &match), false);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_matcher_prefers_explicit_fn_then_normalizes_navigation_fallback,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":["
      "{\"key\":\"right\",\"modifiers\":[\"ctrl\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
      "{\"key\":\"right\",\"modifiers\":[\"ctrl\",\"fn\"],\"cases\":[{\"disposition\":\"pass_through\"}]},"
      "{\"key\":\"h\",\"modifiers\":[\"ctrl\"],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "implicit-fn.jsonc", &model, &error), true);
    if (model) {
        struct hotkey_match_result match;
        uint16_t ctrl_fn = HOTKEY_MODIFIER_CONTROL | HOTKEY_MODIFIER_FN;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT,
                                     kVK_RightArrow, ctrl_fn, NULL, NULL, NULL, &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_PASS_THROUGH);

        // Removing the explicit Fn binding exposes the ordinary navigation
        // binding through the implicit-Fn fallback.
        model->keyboard.binding_count = 1;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT,
                                     kVK_RightArrow, ctrl_fn, NULL, NULL, NULL, &match), true);
        TEST_CHECK(match.disposition, HOTKEY_DISPOSITION_CONSUME_ONLY);

        // Fn remains an exact modifier for non-navigation keys.
        model->keyboard.binding_count = 3;
        TEST_CHECK(hotkey_test_match(&model->keyboard, HOTKEY_TRANSITION_DEFAULT,
                                     kVK_ANSI_H, ctrl_fn, NULL, NULL, NULL, &match), false);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_callback_transitions_modes_consumes_unbound_and_ignores_synthetic_events,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"r\",\"modifiers\":[\"alt\",\"ctrl\"],"
      "\"cases\":[{\"disposition\":\"consume\",\"transition\":\"resize\"}]}],"
      "\"modes\":[{\"name\":\"resize\",\"capture_unbound\":true,\"bindings\":["
      "{\"key\":\"escape\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"default\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "modes.jsonc", &model, &error), true);
    if (model) {
        hotkey_manager_install_config(&model->keyboard);
        CGEventRef repeated_enter = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventSetFlags(repeated_enter, kCGEventFlagMaskAlternate | kCGEventFlagMaskControl);
        CGEventSetIntegerValueField(repeated_enter, kCGKeyboardEventAutorepeat, 1);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, repeated_enter, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        CFRelease(repeated_enter);

        CGEventRef enter = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventSetFlags(enter, kCGEventFlagMaskAlternate | kCGEventFlagMaskControl);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, enter, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        CFRelease(enter);

        hotkey_manager_install_config(&model->keyboard);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        enter = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventSetFlags(enter, kCGEventFlagMaskAlternate | kCGEventFlagMaskControl);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, enter, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        CFRelease(enter);

        CGEventRef unbound = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_Z, true);
        CGEventSetFlags(unbound, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, unbound, NULL) == NULL, true);
        CFRelease(unbound);

        CGEventRef synthetic = CGEventCreateKeyboardEvent(NULL, kVK_Escape, true);
        CGEventSetFlags(synthetic, 0);
        CGEventSetIntegerValueField(synthetic, kCGEventSourceUserData, (int64_t)HOTKEY_SYNTHETIC_EVENT_TAG);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, synthetic, NULL) == synthetic, true);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        CFRelease(synthetic);

        CGEventRef leave = CGEventCreateKeyboardEvent(NULL, kVK_Escape, true);
        CGEventSetFlags(leave, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, leave, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        CFRelease(leave);
        hotkey_manager_install_config(NULL);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_callback_preserves_key_delivery_across_mode_changes,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":["
      "{\"key\":\"a\",\"cases\":[{\"disposition\":\"pass_through\"}]},"
      "{\"key\":\"r\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"plain\"}]},"
      "{\"key\":\"c\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"capture\"}]}],"
      "\"modes\":["
      "{\"name\":\"plain\",\"bindings\":[{\"key\":\"escape\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"default\"}]}]},"
      "{\"name\":\"capture\",\"capture_unbound\":true,\"bindings\":[]} ]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "delivery.jsonc", &model, &error), true);
    if (model) {
        hotkey_manager_install_config(&model->keyboard);

        CGEventRef enter_down = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventRef enter_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, false);
        CGEventSetFlags(enter_down, 0);
        CGEventSetFlags(enter_up, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, enter_down, NULL) == NULL, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, enter_up, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        CFRelease(enter_down);
        CFRelease(enter_up);

        CGEventRef leave_down = CGEventCreateKeyboardEvent(NULL, kVK_Escape, true);
        CGEventRef leave_up = CGEventCreateKeyboardEvent(NULL, kVK_Escape, false);
        CGEventSetFlags(leave_down, 0);
        CGEventSetFlags(leave_up, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, leave_down, NULL) == NULL, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, leave_up, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        CFRelease(leave_down);
        CFRelease(leave_up);

        CGEventRef pass_down = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_A, true);
        CGEventRef pass_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_A, false);
        CGEventRef capture_down = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_C, true);
        CGEventRef capture_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_C, false);
        CGEventSetFlags(pass_down, 0);
        CGEventSetFlags(pass_up, 0);
        CGEventSetFlags(capture_down, 0);
        CGEventSetFlags(capture_up, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, pass_down, NULL) == pass_down, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, capture_down, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), 1);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, pass_up, NULL) == pass_up, true);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, capture_up, NULL) == NULL, true);
        CFRelease(pass_down);
        CFRelease(pass_up);
        CFRelease(capture_down);
        CFRelease(capture_up);

        hotkey_manager_install_config(NULL);
        declarative_config_destroy(model);
    }
})

static int hotkey_release_test_modifier_queries;

static bool hotkey_release_test_key_state(CGKeyCode keycode)
{
    (void) keycode;
    ++hotkey_release_test_modifier_queries;
    return false;
}

TEST_FUNC(hotkey_callback_reuses_tracked_key_delivery_without_modifier_queries,
{
    TEST_SAVE(hotkey_key_state);
    TEST_SAVE(hotkey_manager.delivery);
    hotkey_key_state = hotkey_release_test_key_state;
    struct hotkey_binding_case cases[] = {
        { .disposition = HOTKEY_DISPOSITION_CONSUME, .transition_mode = HOTKEY_TRANSITION_NONE },
        { .disposition = HOTKEY_DISPOSITION_PASS_THROUGH, .transition_mode = HOTKEY_TRANSITION_NONE }
    };
    struct hotkey_binding bindings[] = {
        { .keystroke = { kVK_ANSI_A, HOTKEY_MODIFIER_COMMAND }, .cases = &cases[0], .case_count = 1 },
        { .keystroke = { kVK_ANSI_S, HOTKEY_MODIFIER_COMMAND }, .cases = &cases[1], .case_count = 1 }
    };
    struct hotkey_config_model config = {
        .present = true, .enabled = true, .bindings = bindings, .binding_count = array_count(bindings)
    };

    for (size_t i = 0; i < array_count(bindings); ++i) {
        uint16_t keycode = bindings[i].keystroke.keycode;
        hotkey_manager.delivery[keycode] = HOTKEY_DELIVERY_UNTRACKED;
        hotkey_manager_install_config(&config);
        CGEventRef down = CGEventCreateKeyboardEvent(NULL, keycode, true);
        CGEventRef up = CGEventCreateKeyboardEvent(NULL, keycode, false);
        TEST_CHECK(down != NULL && up != NULL, true);
        if (!down || !up) {
            if (down) CFRelease(down);
            if (up) CFRelease(up);
            continue;
        }
        CGEventSetFlags(down, kCGEventFlagMaskCommand);
        CGEventSetFlags(up, kCGEventFlagMaskControl);
        CGEventRef expected_down = i == 0 ? NULL : down;
        CGEventRef expected_up = i == 0 ? NULL : up;
        hotkey_release_test_modifier_queries = 0;
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, down, NULL), expected_down);
        TEST_CHECK(hotkey_release_test_modifier_queries, 2);

        // Config and modifier changes cannot change an already tracked release.
        hotkey_manager_install_config(NULL);
        hotkey_release_test_modifier_queries = 0;
        CGEventRef synthetic_up = CGEventCreateKeyboardEvent(NULL, keycode, false);
        TEST_CHECK(synthetic_up != NULL, true);
        if (synthetic_up) {
            CGEventSetIntegerValueField(synthetic_up, kCGEventSourceUserData, (int64_t) HOTKEY_SYNTHETIC_EVENT_TAG);
            TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, synthetic_up, NULL), synthetic_up);
            TEST_CHECK(hotkey_manager.delivery[keycode] != HOTKEY_DELIVERY_UNTRACKED, true);
            CFRelease(synthetic_up);
        }
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, up, NULL), expected_up);
        TEST_CHECK(hotkey_release_test_modifier_queries, 0);
        TEST_CHECK(hotkey_manager.delivery[keycode], HOTKEY_DELIVERY_UNTRACKED);

        // An orphan release still uses the current binding, not the old decision.
        hotkey_release_test_modifier_queries = 0;
        hotkey_manager_install_config(&config);
        CGEventSetFlags(up, kCGEventFlagMaskCommand);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, up, NULL), expected_up);
        TEST_CHECK(hotkey_release_test_modifier_queries, 2);
        TEST_CHECK(hotkey_manager.delivery[keycode], HOTKEY_DELIVERY_UNTRACKED);
        CFRelease(down);
        CFRelease(up);
    }
    hotkey_manager_install_config(NULL);
});

static uint64_t hotkey_timeout_test_generations[4];
static uint32_t hotkey_timeout_test_durations[4];
static int hotkey_timeout_test_count;

static void hotkey_timeout_test_schedule(uint64_t generation, uint32_t timeout_ms)
{
    if (hotkey_timeout_test_count < (int)array_count(hotkey_timeout_test_generations)) {
        hotkey_timeout_test_generations[hotkey_timeout_test_count] = generation;
        hotkey_timeout_test_durations[hotkey_timeout_test_count] = timeout_ms;
        ++hotkey_timeout_test_count;
    }
}

TEST_FUNC(hotkey_input_mode_timeout_returns_to_default,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"r\",\"cases\":[{"
      "\"disposition\":\"consume\",\"transition\":\"resize\"}]}],"
      "\"modes\":[{\"name\":\"resize\",\"capture_unbound\":true,\"timeout_ms\":40,\"bindings\":[]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "timeout.jsonc", &model, &error), true);
    if (model) {
        memset(hotkey_timeout_test_generations, 0, sizeof(hotkey_timeout_test_generations));
        memset(hotkey_timeout_test_durations, 0, sizeof(hotkey_timeout_test_durations));
        hotkey_timeout_test_count = 0;
        hotkey_test_mode_timeout_scheduler = hotkey_timeout_test_schedule;
        hotkey_manager_install_config(&model->keyboard);
        CGEventRef enter = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, true);
        CGEventSetFlags(enter, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, enter, NULL) == NULL, true);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        CFRelease(enter);
        CGEventRef enter_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_R, false);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, enter_up, NULL) == NULL, true);
        CFRelease(enter_up);
        TEST_CHECK(hotkey_timeout_test_count, 1);
        TEST_CHECK(hotkey_timeout_test_durations[0], 40U);
        CGEventRef activity = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_Z, true);
        CGEventSetFlags(activity, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, activity, NULL) == NULL, true);
        CFRelease(activity);
        TEST_CHECK(hotkey_timeout_test_count, 2);
        TEST_CHECK(hotkey_timeout_test_durations[1], 40U);
        TEST_CHECK(hotkey_timeout_test_generations[1] > hotkey_timeout_test_generations[0], true);
        hotkey_manager_fire_mode_timeout(hotkey_timeout_test_generations[0]);
        TEST_CHECK(hotkey_test_active_mode(), 0);
        hotkey_manager_fire_mode_timeout(hotkey_timeout_test_generations[1]);
        TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
        CGEventRef activity_up = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_Z, false);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, activity_up, NULL) == NULL, true);
        CFRelease(activity_up);
        hotkey_test_mode_timeout_scheduler = NULL;
        hotkey_manager_install_config(NULL);
        declarative_config_destroy(model);
    }
})

static int hotkey_rejected_post_count;

static bool hotkey_test_reject_and_consume_action(void *context)
{
    ++hotkey_rejected_post_count;
    hotkey_action_job_destroy(context);
    return false;
}

TEST_FUNC(hotkey_callback_does_not_reclaim_a_rejected_consumed_job,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"j\",\"cases\":[{"
      "\"disposition\":\"consume\",\"action\":{\"type\":\"focus_window\",\"direction\":\"south\"}}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "post.jsonc", &model, &error), true);
    if (model) {
        hotkey_manager_install_config(&model->keyboard);
        hotkey_rejected_post_count = 0;
        hotkey_test_set_action_poster(hotkey_test_reject_and_consume_action);
        CGEventRef key = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_J, true);
        CGEventSetFlags(key, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL) == NULL, true);
        TEST_CHECK(hotkey_rejected_post_count, 1);
        CFRelease(key);
        hotkey_test_set_action_poster(NULL);
        hotkey_manager_install_config(NULL);
        declarative_config_destroy(model);
    }
})

static size_t hotkey_job_test_allocation_size;
static bool hotkey_job_test_fail_allocation;
static struct hotkey_action_job *hotkey_job_test_pending;

static void *hotkey_job_test_allocate(size_t size)
{
    hotkey_job_test_allocation_size = size;
    return hotkey_job_test_fail_allocation ? NULL : malloc(size);
}

static bool hotkey_job_test_capture_action(void *context)
{
    hotkey_job_test_pending = context;
    return true;
}

TEST_FUNC(hotkey_repeats_cannot_claim_a_key_already_delivered_to_the_application,
    TEST_OVERRIDE(hotkey_test_post_action, hotkey_job_test_capture_action);
    TEST_OVERRIDE(hotkey_job_test_pending, NULL);
    TEST_OVERRIDE(hotkey_key_state, hotkey_release_test_key_state);
    TEST_OVERRIDE(hotkey_manager.delivery[kVK_ANSI_H], HOTKEY_DELIVERY_UNTRACKED);
    struct hotkey_action action = { .type = HOTKEY_ACTION_BALANCE_SPACE };
    struct hotkey_binding_case consume = {
        .disposition = HOTKEY_DISPOSITION_CONSUME, .transition_mode = HOTKEY_TRANSITION_NONE,
        .actions = &action, .action_count = 1
    };
    struct hotkey_binding binding = {
        .keystroke = { kVK_ANSI_H, HOTKEY_MODIFIER_CONTROL }, .cases = &consume, .case_count = 1, .repeat = true
    };
    struct hotkey_config_model config = { .present = true, .enabled = true, .bindings = &binding, .binding_count = 1 };
    TEST_OVERRIDE(hotkey_manager.config, &config);
    TEST_OVERRIDE(hotkey_manager.active_mode, HOTKEY_TRANSITION_DEFAULT);
    CGEventRef key = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, true);
    if (!key) return false;
    CGEventSetFlags(key, 0);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), key);
    CGEventSetFlags(key, kCGEventFlagMaskControl);
    CGEventSetIntegerValueField(key, kCGKeyboardEventAutorepeat, 1);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), key);
    TEST_CHECK(hotkey_job_test_pending, NULL);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, key, NULL), key);

    CGEventSetIntegerValueField(key, kCGKeyboardEventAutorepeat, 0);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), NULL);
    TEST_CHECK(hotkey_job_test_pending != NULL, true);
    hotkey_action_job_destroy(hotkey_job_test_pending);
    hotkey_job_test_pending = NULL;
    CGEventSetIntegerValueField(key, kCGKeyboardEventAutorepeat, 1);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), NULL);
    TEST_CHECK(hotkey_job_test_pending != NULL, true);
    hotkey_action_job_destroy(hotkey_job_test_pending);
    hotkey_job_test_pending = NULL;
    binding.repeat = false;
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), NULL);
    TEST_CHECK(hotkey_job_test_pending, NULL);
    CGEventSetFlags(key, 0);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, key, NULL), NULL);
    TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyUp, key, NULL), NULL);
    CFRelease(key);
)

static int hotkey_inspector_test_layout(UniChar character)
{
    return character == 'h' ? kVK_ANSI_J : -1;
}

static NSDictionary *hotkey_inspector_test_explain(const char *chord)
{
    char *output = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&output, &length);
    if (!stream) return nil;
    enum hotkey_explain_result result = hotkey_manager_explain(stream, chord);
    NSDictionary *json = nil;
    if (fclose(stream) == 0 && result == HOTKEY_EXPLAIN_OK && length) {
        json = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:output length:length] options:0 error:NULL];
    }
    free(output);
    return json;
}

TEST_FUNC(hotkey_application_actions_are_inspected_and_jobs_survive_keymap_reload,
{
    const char json[] =
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":4,\"cases\":[{"
        "\"disposition\":\"consume\",\"action\":["
        "{\"type\":\"focus_or_launch\",\"bundle_id\":\"com.example.Launch\"},"
        "{\"type\":\"focus_or_hide\",\"bundle_id\":\"com.example.Hide\"},"
        "{\"type\":\"cycle\",\"bundle_id\":\"com.example.Cycle\"},"
        "{\"type\":\"summon\",\"bundle_id\":\"com.example.Summon\"},"
        "{\"type\":\"new_window\",\"bundle_id\":\"com.example.New\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "app-actions.jsonc", &model, &error), true);
    if (!model) return false;
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, false);
    TEST_OVERRIDE(hotkey_manager.delivery[kVK_ANSI_H], HOTKEY_DELIVERY_UNTRACKED);
    TEST_OVERRIDE(hotkey_test_post_action, hotkey_job_test_capture_action);
    TEST_OVERRIDE(hotkey_job_test_pending, NULL);
    hotkey_manager_install_config(&model->keyboard);
    NSDictionary *explain = hotkey_inspector_test_explain("0x04");
    NSDictionary *list = hotkey_inspector_copy_list(NULL);
    NSArray *listed = list[@"bindings"][0][@"cases"][0][@"actions"];
    NSArray *expected = @[
        @{@"type": @"focus_or_launch", @"bundle_id": @"com.example.Launch"},
        @{@"type": @"focus_or_hide", @"bundle_id": @"com.example.Hide"},
        @{@"type": @"cycle", @"bundle_id": @"com.example.Cycle"},
        @{@"type": @"summon", @"bundle_id": @"com.example.Summon"},
        @{@"type": @"new_window", @"bundle_id": @"com.example.New"}
    ];
    TEST_CHECK([listed isEqual:expected], true);
    TEST_CHECK([explain[@"actions"] isEqual:expected], true);
    for (NSDictionary *action in listed) {
        NSString *type = [action[@"type"] stringByReplacingOccurrencesOfString:@"_" withString:@" "];
        NSString *label = [NSString stringWithFormat:@"%@ %@", type, action[@"bundle_id"]];
        TEST_CHECK([hotkey_cheat_sheet_action(action, nil) isEqual:label], true);
    }
    [list release];

    CGEventRef down = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_H, true);
    TEST_CHECK(down != NULL, true);
    if (down) {
        CGEventSetFlags(down, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, down, NULL), NULL);
        CFRelease(down);
    }
    hotkey_manager_install_config(NULL);
    declarative_config_destroy(model);
    TEST_CHECK(hotkey_job_test_pending != NULL, true);
    if (hotkey_job_test_pending) {
        NSArray *queued = hotkey_inspector_actions(hotkey_job_test_pending->actions, hotkey_job_test_pending->count);
        TEST_CHECK([queued isEqual:expected], true);
        hotkey_action_job_destroy(hotkey_job_test_pending);
    }
})

TEST_FUNC(hotkey_inspector_matches_sided_layout_and_navigation_without_delivering_events,
{
    const char json[] =
        "{\"version\":3,\"keyboard\":{\"bindings\":["
        "{\"key\":\"h\",\"modifiers\":[\"left_ctrl\"],\"cases\":[{\"disposition\":\"consume\",\"transition\":\"resize\","
          "\"action\":{\"type\":\"balance_space\"}}]},"
        "{\"key\":\"right\",\"modifiers\":[\"ctrl\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
        "{\"key\":\"left\",\"modifiers\":[\"ctrl\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
        "{\"key\":\"left\",\"modifiers\":[\"ctrl\",\"fn\"],\"cases\":[{\"window\":{\"title\":\"Exact\"},"
          "\"disposition\":\"pass_through\"}]}],"
        "\"modes\":[{\"name\":\"resize\",\"capture_unbound\":true,\"timeout_ms\":50,\"bindings\":[]}]}}";
    TEST_OVERRIDE(hotkey_test_layout_keycode_for_character, hotkey_inspector_test_layout);
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "inspector-layout.jsonc", &model, &error), true);
    if (!model) return false;
    TEST_SAVE(hotkey_manager.front_window_title);
    TEST_OVERRIDE(hotkey_manager.delivery[kVK_ANSI_J], HOTKEY_DELIVERY_PASS);
    TEST_OVERRIDE(hotkey_job_test_pending, NULL);
    TEST_OVERRIDE(hotkey_test_post_action, hotkey_job_test_capture_action);
    TEST_OVERRIDE(hotkey_test_mode_timeout_scheduler, hotkey_timeout_test_schedule);
    TEST_OVERRIDE(hotkey_timeout_test_count, 0);
    hotkey_manager_install_config(&model->keyboard);
    hotkey_manager_update_focused_window_title(0, NULL);
    uint64_t generation = hotkey_manager.mode_generation;

    NSDictionary *explain = hotkey_inspector_test_explain("left_ctrl+h");
    TEST_CHECK([explain[@"keycode"] unsignedIntValue], kVK_ANSI_J);
    TEST_CHECK([explain[@"disposition"] isEqual:@"consume"], true);
    TEST_CHECK([explain[@"transition"] isEqual:@"resize"], true);
    TEST_CHECK([hotkey_inspector_test_explain("left_ctrl+0x26")[@"matched"] boolValue], true);
    TEST_CHECK([hotkey_inspector_test_explain("left_ctrl+right_ctrl+h")[@"matched"] boolValue], true);
    TEST_CHECK([hotkey_inspector_test_explain("right_ctrl+h")[@"outcome"] isEqual:@"unbound"], true);
    TEST_CHECK([hotkey_inspector_test_explain("ctrl+h")[@"outcome"] isEqual:@"unbound"], true);
    TEST_CHECK([hotkey_inspector_test_explain("left_ctrl+0x04")[@"outcome"] isEqual:@"unbound"], true);
    explain = hotkey_inspector_test_explain("ctrl+fn+right");
    TEST_CHECK([explain[@"disposition"] isEqual:@"consume_only"], true);
    TEST_CHECK([explain[@"implicit_fn_fallback"] boolValue], true);
    explain = hotkey_inspector_test_explain("ctrl+fn+left");
    TEST_CHECK([explain[@"outcome"] isEqual:@"no_matching_case"], true);
    TEST_CHECK([explain[@"binding_index"] unsignedIntValue], 3U);
    TEST_CHECK([explain[@"implicit_fn_fallback"] boolValue], false);
    TEST_CHECK([explain[@"case_reasons"] isEqual:@[@"window_title_unavailable"]], true);

    TEST_CHECK(hotkey_manager.delivery[kVK_ANSI_J], HOTKEY_DELIVERY_PASS);
    TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
    TEST_CHECK(hotkey_manager.mode_generation, generation);
    TEST_CHECK(hotkey_timeout_test_count, 0);
    TEST_CHECK(hotkey_job_test_pending, NULL);
    hotkey_action_job_destroy(hotkey_job_test_pending);
    hotkey_manager_install_config(NULL);
    declarative_config_destroy(model);
})

TEST_FUNC(hotkey_cheat_sheet_uses_detached_active_bindings_and_expires_on_stale_state,
{
    const char json[] =
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume_only\"}]}],"
        "\"modes\":[{\"name\":\"resize\",\"capture_unbound\":true,\"bindings\":["
        "{\"keycode\":4,\"modifiers\":[\"right_ctrl\"],\"cases\":["
        "{\"application\":{\"name\":\"Rex Beta\"},\"window\":{\"title_prefix\":\"Settings - \"},\"disposition\":\"consume\","
          "\"action\":{\"type\":\"adaptive_resize\",\"direction\":\"grow\"}},"
        "{\"disposition\":\"pass_through\"}]},"
        "{\"key\":\"escape\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"default\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "cheat-sheet.jsonc", &model, &error), true);
    if (!model) return false;
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, false);
    hotkey_manager_install_config(&model->keyboard);
    TEST_OVERRIDE(hotkey_manager.active_mode, 0);
    struct hotkey_keymap_stamp stamp;
    NSDictionary *bindings = hotkey_inspector_copy_list(&stamp);
    hotkey_manager.lifecycle_started = true;
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 19.5), true);
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 20.0), false);
    TEST_SAVE(hotkey_manager.mode_generation);
    ++hotkey_manager.mode_generation; // Rearming the input mode's idle timer is not a mode change.
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 19.5), true);
    TEST_SAVE(hotkey_manager.mode_transition_generation);
    pthread_mutex_lock(&hotkey_manager.lock);
    hotkey_manager_set_mode_locked(HOTKEY_TRANSITION_DEFAULT);
    pthread_mutex_unlock(&hotkey_manager.lock);
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 19.5), false);
    hotkey_manager.active_mode = 0;
    hotkey_manager.lifecycle_started = false;
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 19.5), false);
    hotkey_manager_install_config(NULL);
    declarative_config_destroy(model);
    hotkey_manager.active_mode = 0; // Same index does not make a reloaded keymap current.
    hotkey_manager.lifecycle_started = true;
    TEST_CHECK(hotkey_cheat_sheet_stays_open(stamp, 20.0, 19.5), false);

    NSString *(^key_label)(uint16_t) = ^NSString *(uint16_t code) {
        return hotkey_cheat_sheet_key_label(code, NULL, 0);
    };
    NSArray *rows = hotkey_cheat_sheet_rows(bindings, key_label);
    TEST_CHECK([hotkey_cheat_sheet_heading(bindings) isEqual:@"Mode: resize — unbound keys are consumed"], true);
    TEST_CHECK([rows isEqual:(@[
        @[@"right_ctrl+H (0x04)", @"Rex Beta · title starts with “Settings - ”: adaptive resize grow"],
        @[@"right_ctrl+H (0x04)", @"pass through"],
        @[@"Esc (0x35)", @"mode default"]
    ])], true);
    [bindings release];
})

static void hotkey_cheat_sheet_test_press(uint16_t keycode)
{
    CGEventRef event = CGEventCreateKeyboardEvent(NULL, keycode, true);
    if (!event) return;
    CGEventSetFlags(event, 0);
    (void)hotkey_event_callback(NULL, kCGEventKeyDown, event, NULL);
    (void)hotkey_event_callback(NULL, kCGEventKeyUp, event, NULL);
    CFRelease(event);
}

TEST_FUNC(hotkey_cheat_sheet_invalidates_mode_round_trips_but_not_idle_rearms,
{
    struct hotkey_binding_case to_a = { .disposition = HOTKEY_DISPOSITION_CONSUME, .transition_mode = 0 };
    struct hotkey_binding_case to_b = { .disposition = HOTKEY_DISPOSITION_CONSUME, .transition_mode = 1 };
    struct hotkey_binding a = { .keystroke.keycode = kVK_ANSI_A, .cases = &to_a, .case_count = 1 };
    struct hotkey_binding b = { .keystroke.keycode = kVK_ANSI_B, .cases = &to_b, .case_count = 1 };
    struct hotkey_input_mode modes[] = {
        { .name = "a", .capture_unbound = true, .timeout_ms = 500, .bindings = &b, .binding_count = 1 },
        { .name = "b", .bindings = &a, .binding_count = 1 }
    };
    struct hotkey_config_model config = { .present = true, .enabled = true, .bindings = &a, .binding_count = 1,
                                          .modes = modes, .mode_count = array_count(modes) };
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, false);
    TEST_SAVE(hotkey_manager.delivery);
    TEST_OVERRIDE(hotkey_test_mode_timeout_scheduler, hotkey_timeout_test_schedule);
    TEST_OVERRIDE(hotkey_timeout_test_count, 0);
    TEST_SAVE(hotkey_timeout_test_generations);
    TEST_SAVE(hotkey_timeout_test_durations);
    hotkey_manager_install_config(&config);
    hotkey_manager.lifecycle_started = true;
    hotkey_cheat_sheet_test_press(kVK_ANSI_A);
    TEST_CHECK(hotkey_test_active_mode(), 0);
    struct hotkey_keymap_stamp stamp;
    [hotkey_inspector_copy_list(&stamp) release];
    TEST_CHECK(hotkey_cheat_sheet_keymap_is_current(stamp), true);
    hotkey_cheat_sheet_test_press(kVK_ANSI_C);
    TEST_CHECK(hotkey_timeout_test_count, 2);
    TEST_CHECK(hotkey_cheat_sheet_keymap_is_current(stamp), true);
    hotkey_cheat_sheet_test_press(kVK_ANSI_B);
    hotkey_cheat_sheet_test_press(kVK_ANSI_A);
    TEST_CHECK(hotkey_test_active_mode(), 0);
    TEST_CHECK(hotkey_cheat_sheet_keymap_is_current(stamp), false);
    [hotkey_inspector_copy_list(&stamp) release];
    hotkey_manager_fire_mode_timeout(hotkey_manager.mode_generation);
    TEST_CHECK(hotkey_test_active_mode(), HOTKEY_TRANSITION_DEFAULT);
    hotkey_cheat_sheet_test_press(kVK_ANSI_A);
    TEST_CHECK(hotkey_test_active_mode(), 0);
    TEST_CHECK(hotkey_cheat_sheet_keymap_is_current(stamp), false);
    hotkey_manager.lifecycle_started = false;
    hotkey_manager_install_config(NULL);
})

static struct {
    NSScreen *current_screen;
    NSString *current_label;
    NSScreen *presented_screen;
    NSString *presented_chord;
    unsigned builds, presents, dismissals;
} hotkey_cheat_sheet_test;

@interface HotkeyTestCheatSheet : NSObject
@end

@implementation HotkeyTestCheatSheet
- (void)present { ++hotkey_cheat_sheet_test.presents; }
- (void)dismiss:(id)sender {
    ++hotkey_cheat_sheet_test.dismissals;
    hotkey_cheat_sheet_panel = nil;
    [self autorelease];
}
@end

static NSScreen *hotkey_cheat_sheet_test_screen(void) { return hotkey_cheat_sheet_test.current_screen; }

static NSArray *hotkey_cheat_sheet_test_rows(NSDictionary *model)
{
    return hotkey_cheat_sheet_rows(model, ^NSString *(uint16_t keycode) { return hotkey_cheat_sheet_test.current_label; });
}

static YBHotkeyCheatSheet *hotkey_cheat_sheet_test_new_panel(NSScreen *screen, NSArray *rows, NSString *heading,
                                                           struct hotkey_keymap_stamp stamp)
{
    ++hotkey_cheat_sheet_test.builds;
    hotkey_cheat_sheet_test.presented_screen = screen;
    [hotkey_cheat_sheet_test.presented_chord release];
    hotkey_cheat_sheet_test.presented_chord = [rows[0][0] copy];
    return (YBHotkeyCheatSheet *)[[HotkeyTestCheatSheet alloc] init];
}

static void hotkey_cheat_sheet_test_submit(dispatch_function_t callback) { callback(NULL); }

TEST_FUNC(hotkey_cheat_sheet_explicit_show_rebuilds_on_current_display_and_layout,
{
    TEST_SAVE(hotkey_cheat_sheet_test);
    memset(&hotkey_cheat_sheet_test, 0, sizeof(hotkey_cheat_sheet_test));
    TEST_OVERRIDE(hotkey_manager.lifecycle_started, false);
    TEST_OVERRIDE(hotkey_cheat_sheet_pending, false);
    TEST_OVERRIDE(hotkey_cheat_sheet_panel, nil);
    TEST_OVERRIDE(hotkey_cheat_sheet_submit, hotkey_cheat_sheet_test_submit);
    TEST_OVERRIDE(hotkey_cheat_sheet_target_screen, hotkey_cheat_sheet_test_screen);
    TEST_OVERRIDE(hotkey_cheat_sheet_layout_rows, hotkey_cheat_sheet_test_rows);
    TEST_OVERRIDE(hotkey_cheat_sheet_new_panel, hotkey_cheat_sheet_test_new_panel);

    struct hotkey_binding_case item = { .disposition = HOTKEY_DISPOSITION_CONSUME_ONLY, .transition_mode = HOTKEY_TRANSITION_NONE };
    struct hotkey_binding binding = { .keystroke.keycode = kVK_ANSI_H, .cases = &item, .case_count = 1 };
    struct hotkey_config_model config = { .present = true, .enabled = true, .bindings = &binding, .binding_count = 1 };
    hotkey_manager_install_config(&config);
    hotkey_manager.lifecycle_started = true;
    NSScreen *first = (NSScreen *)[[[NSObject alloc] init] autorelease];
    NSScreen *second = (NSScreen *)[[[NSObject alloc] init] autorelease];
    hotkey_cheat_sheet_test.current_screen = first;
    hotkey_cheat_sheet_test.current_label = @"H";
    TEST_CHECK(hotkey_manager_show(), true);
    TEST_CHECK(hotkey_cheat_sheet_test.presented_screen, first);
    TEST_CHECK([hotkey_cheat_sheet_test.presented_chord isEqual:@"H (0x04)"], true);
    hotkey_cheat_sheet_test.current_screen = second;
    hotkey_cheat_sheet_test.current_label = @"J";
    TEST_CHECK(hotkey_manager_show(), true);
    TEST_CHECK(hotkey_cheat_sheet_test.presented_screen, second);
    TEST_CHECK([hotkey_cheat_sheet_test.presented_chord isEqual:@"J (0x04)"], true);
    TEST_CHECK(hotkey_cheat_sheet_test.builds, 2U);
    TEST_CHECK(hotkey_cheat_sheet_test.presents, 2U);
    TEST_CHECK(hotkey_cheat_sheet_test.dismissals, 1U);

    [hotkey_cheat_sheet_panel dismiss:nil];
    [hotkey_cheat_sheet_test.presented_chord release];
    hotkey_manager.lifecycle_started = false;
    hotkey_manager_install_config(NULL);
})

struct hotkey_job_test_execution
{
    const struct hotkey_action *expected;
    size_t count;
    size_t executed;
    bool matched;
};

static bool hotkey_job_test_execute(const struct hotkey_action *action, void *context)
{
    struct hotkey_job_test_execution *execution = context;
    execution->matched = execution->matched && execution->executed < execution->count &&
        memcmp(action, &execution->expected[execution->executed], sizeof(*action)) == 0;
    ++execution->executed;
    return true;
}

TEST_FUNC(hotkey_callback_sizes_action_jobs_to_the_owned_sequence,
{
    TEST_SAVE(hotkey_action_job_allocate);
    TEST_SAVE(hotkey_test_post_action);
    TEST_SAVE(hotkey_test_action_executor);
    TEST_SAVE(hotkey_test_action_context);
    TEST_SAVE(hotkey_manager.delivery);
    hotkey_action_job_allocate = hotkey_job_test_allocate;
    hotkey_test_set_action_poster(hotkey_job_test_capture_action);
    struct hotkey_action expected[HOTKEY_MAX_ACTIONS] = {0};
    struct hotkey_action actions[HOTKEY_MAX_ACTIONS];
    for (size_t i = 0; i < array_count(expected); ++i) {
        expected[i].type = HOTKEY_ACTION_CHANGE_WINDOW_RATIO;
        expected[i].data.change_window_ratio.delta = (float) i + 1.0f;
    }
    struct hotkey_binding_case binding_case = {
        .disposition = HOTKEY_DISPOSITION_CONSUME, .transition_mode = HOTKEY_TRANSITION_NONE,
        .actions = actions
    };
    struct hotkey_binding binding = {
        .keystroke = { kVK_ANSI_J, 0 }, .cases = &binding_case, .case_count = 1
    };
    struct hotkey_config_model config = {
        .present = true, .enabled = true, .bindings = &binding, .binding_count = 1
    };
    const size_t counts[] = { 1, 2, HOTKEY_MAX_ACTIONS };
    for (size_t i = 0; i <= array_count(counts); ++i) {
        hotkey_job_test_fail_allocation = i == array_count(counts);
        size_t count = hotkey_job_test_fail_allocation ? 1 : counts[i];
        binding_case.action_count = count;
        memcpy(actions, expected, sizeof(actions));
        hotkey_manager_install_config(&config);
        hotkey_job_test_allocation_size = 0;
        hotkey_job_test_pending = NULL;
        CGEventRef down = CGEventCreateKeyboardEvent(NULL, kVK_ANSI_J, true);
        TEST_CHECK(down != NULL, true);
        if (!down) continue;
        CGEventSetFlags(down, 0);
        TEST_CHECK(hotkey_event_callback(NULL, kCGEventKeyDown, down, NULL) == NULL, true);
        TEST_CHECK(hotkey_job_test_allocation_size,
                   offsetof(struct hotkey_action_job, actions) + count * sizeof(*actions));
        TEST_CHECK(hotkey_job_test_pending != NULL, !hotkey_job_test_fail_allocation);

        // Queued actions must remain self-contained after the config is replaced.
        memset(actions, 0, sizeof(actions));
        hotkey_manager_install_config(NULL);
        if (hotkey_job_test_pending) {
            TEST_CHECK(hotkey_job_test_pending->count, count);
            TEST_CHECK(memcmp(hotkey_job_test_pending->actions, expected, count * sizeof(*actions)), 0);
            struct hotkey_job_test_execution execution = { .expected = expected, .count = count, .matched = true };
            hotkey_test_set_action_executor(hotkey_job_test_execute, &execution);
            EVENT_HANDLER_HOTKEY_ACTION(hotkey_job_test_pending, 0);
            hotkey_job_test_pending = NULL;
            hotkey_test_set_action_executor(NULL, NULL);
            TEST_CHECK(execution.executed, count);
            TEST_CHECK(execution.matched, true);
        }
        CFRelease(down);
    }
    hotkey_job_test_fail_allocation = false;
    hotkey_manager_install_config(NULL);
});

struct hotkey_lifecycle_serialization_test
{
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    const struct hotkey_config_model *config;
    bool first_reconcile_entered;
    bool release_first_reconcile;
    bool shutdown_state_published;
    bool observed[2];
    int observed_count;
};

static struct hotkey_lifecycle_serialization_test *hotkey_lifecycle_serialization_active;

static void hotkey_lifecycle_serialization_locked_hook(void)
{
    struct hotkey_lifecycle_serialization_test *test = hotkey_lifecycle_serialization_active;
    if (!test) return;
    pthread_mutex_lock(&test->mutex);
    if (!test->first_reconcile_entered) {
        test->first_reconcile_entered = true;
        pthread_cond_broadcast(&test->cond);
        while (!test->release_first_reconcile) pthread_cond_wait(&test->cond, &test->mutex);
    }
    pthread_mutex_unlock(&test->mutex);
}

static void hotkey_lifecycle_serialization_observer(bool enabled)
{
    struct hotkey_lifecycle_serialization_test *test = hotkey_lifecycle_serialization_active;
    if (test && test->observed_count < (int)array_count(test->observed)) {
        test->observed[test->observed_count++] = enabled;
    }
}

static void *hotkey_lifecycle_install_thread(void *context)
{
    struct hotkey_lifecycle_serialization_test *test = context;
    hotkey_manager_install_config(test->config);
    return NULL;
}

static void *hotkey_lifecycle_shutdown_thread(void *context)
{
    struct hotkey_lifecycle_serialization_test *test = context;
    pthread_mutex_lock(&hotkey_manager.lock);
    hotkey_manager.lifecycle_started = false;
    pthread_mutex_unlock(&hotkey_manager.lock);

    pthread_mutex_lock(&test->mutex);
    test->shutdown_state_published = true;
    pthread_cond_broadcast(&test->cond);
    pthread_mutex_unlock(&test->mutex);

    (void)hotkey_manager_reconcile_event_tap();
    return NULL;
}

TEST_FUNC(hotkey_lifecycle_reconcile_serializes_state_snapshot_with_resource_action,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume_only\"}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json),
                                               "lifecycle.jsonc", &model, &error), true);
    if (model) {
        struct hotkey_lifecycle_serialization_test test = {
            .mutex = PTHREAD_MUTEX_INITIALIZER,
            .cond = PTHREAD_COND_INITIALIZER,
            .config = &model->keyboard
        };
        pthread_mutex_lock(&hotkey_manager.lock);
        hotkey_manager.lifecycle_started = true;
        hotkey_manager.config = NULL;
        pthread_mutex_unlock(&hotkey_manager.lock);
        hotkey_lifecycle_serialization_active = &test;
        hotkey_test_reconcile_locked_hook = hotkey_lifecycle_serialization_locked_hook;
        hotkey_test_reconcile_observer = hotkey_lifecycle_serialization_observer;

        pthread_t install_thread;
        TEST_CHECK(pthread_create(&install_thread, NULL, hotkey_lifecycle_install_thread, &test), 0);
        pthread_mutex_lock(&test.mutex);
        while (!test.first_reconcile_entered) pthread_cond_wait(&test.cond, &test.mutex);
        pthread_mutex_unlock(&test.mutex);

        pthread_t shutdown_thread;
        TEST_CHECK(pthread_create(&shutdown_thread, NULL, hotkey_lifecycle_shutdown_thread, &test), 0);
        pthread_mutex_lock(&test.mutex);
        while (!test.shutdown_state_published) pthread_cond_wait(&test.cond, &test.mutex);
        test.release_first_reconcile = true;
        pthread_cond_broadcast(&test.cond);
        pthread_mutex_unlock(&test.mutex);

        pthread_join(install_thread, NULL);
        pthread_join(shutdown_thread, NULL);
        TEST_CHECK(test.observed_count, 2);
        TEST_CHECK(test.observed[0], true);
        TEST_CHECK(test.observed[1], false);

        hotkey_test_reconcile_locked_hook = NULL;
        hotkey_test_reconcile_observer = NULL;
        hotkey_lifecycle_serialization_active = NULL;
        pthread_mutex_lock(&hotkey_manager.lock);
        hotkey_manager.config = NULL;
        hotkey_manager.lifecycle_started = false;
        pthread_mutex_unlock(&hotkey_manager.lock);
        pthread_cond_destroy(&test.cond);
        pthread_mutex_destroy(&test.mutex);
        declarative_config_destroy(model);
    }
})

static struct window hotkey_test_front;
static struct window *hotkey_test_focused_window(struct window_manager *wm)
{
    return &hotkey_test_front;
}

TEST_FUNC(hotkey_close_other_windows_distinguishes_failed_and_empty_inventory,
    TEST_OVERRIDE(hotkey_focused_window, hotkey_test_focused_window);
    TEST_OVERRIDE(space_manager_test_active_space_id, 501);
    TEST_OVERRIDE(hotkey_test_front.id, 42);
    struct space_window_inventory_test_fixture fixture;
    space_window_inventory_test_begin(&fixture);
    struct hotkey_action actions[] = {
        {.type = HOTKEY_ACTION_CLOSE_OTHER_WINDOWS}, {.type = HOTKEY_ACTION_CLOSE_OTHER_WINDOWS}
    };
    TEST_CHECK(hotkey_action_execute_sequence(actions, 2), false);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 1);
    CFArrayRef empty = CFArrayCreate(NULL, NULL, 0, &kCFTypeArrayCallBacks);
    space_window_inventory_test.candidate_result = empty;
    TEST_CHECK(hotkey_action_execute_sequence(actions, 2), true);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 3);
    CFRelease(empty);
    space_window_inventory_test_end(&fixture);
)

static struct {
    struct window *observed;
    struct window *managed;
    struct window *raise_winner;
    struct window *delayed;
    bool delay_readback;
    bool activation_succeeds;
    int raises, activations;
    uint32_t last_raised;
} robust_test;

static struct window *robust_observe(struct window_manager *wm)
{
    struct window *snapshot = robust_test.observed;
    if (robust_test.delayed) {
        // AX changes focus during the initial read, before the worker waits.
        robust_test.observed = robust_test.delayed;
        robust_test.delayed = NULL;
        hotkey_note_window_focus(robust_test.observed->id);
    }
    return snapshot;
}
static struct window *robust_neighbor(struct window_manager *wm, struct window *origin, int direction)
{
    return robust_test.managed;
}
static CFArrayRef robust_no_topology(int cid) { return NULL; }
static void robust_raise(ProcessSerialNumber *psn, uint32_t wid, AXUIElementRef ref)
{
    ++robust_test.raises;
    robust_test.last_raised = wid;
    if (robust_test.raise_winner && robust_test.raise_winner->id == wid) {
        if (robust_test.delay_readback) robust_test.delayed = robust_test.raise_winner;
        else robust_test.observed = robust_test.raise_winner;
    }
}
static void robust_activate(struct window *target)
{
    ++robust_test.activations;
    if (robust_test.activation_succeeds) {
        if (robust_test.delay_readback) robust_test.delayed = target;
        else robust_test.observed = target;
    }
}

TEST_FUNC(hotkey_robust_focus_verifies_managed_geometric_and_activation_results,
    TEST_OVERRIDE(hotkey_focused_window, robust_observe);
    TEST_OVERRIDE(hotkey_managed_neighbor, robust_neighbor);
    TEST_OVERRIDE(hotkey_copy_topology, robust_no_topology);
    TEST_OVERRIDE(hotkey_raise, robust_raise);
    TEST_OVERRIDE(hotkey_activate, robust_activate);
    TEST_OVERRIDE(space_manager_test_active_space_id, 501);
    struct space_window_inventory_test_fixture fixture;
    space_window_inventory_test_begin(&fixture);
    struct application app = {0};
    struct window origin = { .id = 1, .application = &app };
    struct window managed = { .id = 2, .application = &app };
    struct window candidate = { .id = 3, .application = &app, .frame = CGRectMake(50, 0, 20, 20) };
    origin.id_ptr = &origin.id;
    managed.id_ptr = &managed.id;
    candidate.id_ptr = &candidate.id;
    table_add(&g_window_manager.window, &candidate.id, &candidate);
    struct window_server_window_record record = { .id = candidate.id, .valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE };
    space_window_inventory_set_snapshot(&record, 1);
    CFArrayRef candidates = space_window_inventory_candidates(&record, 1);
    space_window_inventory_test.candidate_result = candidates;
    TEST_SAVE(robust_test);
    memset(&robust_test, 0, sizeof(robust_test));
    robust_test.observed = &origin;
    robust_test.delay_readback = true;
    robust_test.managed = robust_test.raise_winner = &managed;
    const struct hotkey_focus_policy policy = { .robust = true };
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.activations, 0);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 0);
    robust_test.observed = &origin;
    robust_test.delay_readback = false;
    robust_test.raise_winner = &candidate;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.observed, &candidate);
    TEST_CHECK(robust_test.raises, 3);
    TEST_CHECK(robust_test.activations, 0);
    robust_test.observed = &origin;
    robust_test.managed = robust_test.raise_winner = NULL;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), false);
    TEST_CHECK(robust_test.activations, 1);
    robust_test.delay_readback = true;
    robust_test.activation_succeeds = true;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.observed, &candidate);
    TEST_CHECK(robust_test.activations, 2);
    robust_test.observed = &origin;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_WEST, policy), true);
    TEST_CHECK(robust_test.activations, 2);
    candidate.id_ptr = NULL;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.activations, 2);
    TEST_CHECK(hotkey_focus_pending, 0U);
    space_window_inventory_test.snapshot_available = false;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_WEST, policy), false);
    CFRelease(candidates);
    space_window_inventory_test_end(&fixture);
)

static uint32_t hotkey_focus_test_window_display(uint32_t wid)
{
    return wid == 3 || wid == 4 ? 12 : 11;
}

static uint32_t hotkey_focus_test_space_display(uint64_t sid)
{
    return sid == 501 ? 12 : sid == 502 ? 11 : 0;
}

static uint64_t hotkey_focus_test_visible_spaces[] = {502, 501};

static uint64_t hotkey_focus_test_display_space(uint32_t display)
{
    return display == 11 || display == 12 ? hotkey_focus_test_visible_spaces[display - 11] : 0;
}

static uint64_t *hotkey_focus_test_window_spaces(uint32_t wid, int *count, bool *available)
{
    static uint64_t spaces[] = {501};
    *count = wid == 1 ? 1 : 0;
    *available = true;
    return spaces;
}

static uint64_t *hotkey_focus_test_sticky_spaces(uint32_t wid, int *count, bool *available)
{
    static uint64_t spaces[] = {501, 502};
    *count = wid == 1 ? (int)array_count(spaces) : 0;
    *available = true;
    return spaces;
}

static uint32_t *hotkey_focus_test_active(int *count)
{
    static uint32_t ids[] = {11, 12};
    *count = 2;
    return ids;
}

static CFArrayRef hotkey_focus_test_omitted_display(int cid)
{
    return (CFArrayRef)[@[@{@"Current Space": @{@"id64": @501}}] retain];
}

static CFArrayRef hotkey_focus_test_topology(int cid)
{
    return (CFArrayRef)[@[@{@"Current Space": @{@"id64": @501}}, @{@"Current Space": @{@"id64": @502}}] retain];
}

static CFArrayRef hotkey_focus_test_install_windows(struct window *windows, struct window_server_window_record *records,
                                                    int count)
{
    for (int i = 0; i < count; ++i) {
        windows[i].id_ptr = &windows[i].id;
        table_add(&g_window_manager.window, &windows[i].id, &windows[i]);
        records[i] = (struct window_server_window_record) {
            .id = windows[i].id, .valid_fields = WINDOW_SERVER_WINDOW_FIELD_BASE
        };
    }
    space_window_inventory_set_snapshot(records, count);
    CFArrayRef candidates = space_window_inventory_candidates(records, count);
    space_window_inventory_test.candidate_result = candidates;
    return candidates;
}

TEST_FUNC(hotkey_focus_policy_scopes_inventory_and_filters_managed_windows,
    TEST_OVERRIDE(hotkey_focused_window, robust_observe);
    TEST_OVERRIDE(hotkey_managed_neighbor, robust_neighbor);
    TEST_OVERRIDE(hotkey_focus_active_displays, hotkey_focus_test_active);
    TEST_OVERRIDE(hotkey_copy_topology, hotkey_focus_test_topology);
    TEST_OVERRIDE(hotkey_focus_window_display, hotkey_focus_test_window_display);
    TEST_OVERRIDE(hotkey_focus_space_display, hotkey_focus_test_space_display);
    TEST_OVERRIDE(hotkey_focus_display_space, hotkey_focus_test_display_space);
    TEST_OVERRIDE(hotkey_focus_window_spaces, hotkey_focus_test_window_spaces);
    TEST_OVERRIDE(hotkey_raise, robust_raise);
    TEST_SAVE(robust_test);
    memset(&robust_test, 0, sizeof(robust_test));
    struct space_window_inventory_test_fixture fixture;
    space_window_inventory_test_begin(&fixture);
    TEST_SAVE(g_window_manager.managed_window);
    table_init(&g_window_manager.managed_window, 64, hash_wm, compare_wm);
    struct application app = {0};
    struct window windows[] = {
        {.id = 1, .application = &app, .frame = CGRectMake(100, 100, 20, 20)},
        {.id = 2, .application = &app, .frame = CGRectMake(150, 100, 20, 20), .flags = WINDOW_FLOAT},
        {.id = 3, .application = &app, .frame = CGRectMake(110, 100, 20, 20)},
        {.id = 4, .application = &app, .frame = CGRectMake(130, 100, 20, 20)},
        {.id = 5, .application = &app, .frame = CGRectMake(200, 100, 20, 20)},
    };
    struct view view = { .sid = 501 };
    table_add(&g_window_manager.managed_window, &windows[3].id, &view);
    table_add(&g_window_manager.managed_window, &windows[4].id, &view);
    struct window_server_window_record records[array_count(windows)];
    CFArrayRef candidates = hotkey_focus_test_install_windows(windows, records, (int)array_count(windows));
    robust_test.observed = &windows[4]; // An explicit CLI origin is independent of current focus.
    struct hotkey_focus_policy policy = {
        .boundary = HOTKEY_FOCUS_BOUNDARY_SPACE, .include_floating = HOTKEY_FOCUS_FLOATING_INCLUDE
    };
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(space_window_inventory_test.candidate_space_count, 1);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[0], 501U);
    TEST_CHECK(robust_test.last_raised, 3U);

    policy.boundary = HOTKEY_FOCUS_BOUNDARY_DISPLAY;
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[0], 502U);
    TEST_CHECK(robust_test.last_raised, 2U);
    policy.include_floating = HOTKEY_FOCUS_FLOATING_EXCLUDE;
    robust_test.managed = &windows[3]; // Even the native preference cannot escape the display.
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.last_raised, 5U);

    policy.boundary = HOTKEY_FOCUS_BOUNDARY_ALL_DISPLAYS;
    robust_test.managed = NULL;
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(space_window_inventory_test.candidate_space_count, 2);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[0], 501U);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[1], 502U);
    TEST_CHECK(robust_test.last_raised, 4U);
    policy.include_floating = HOTKEY_FOCUS_FLOATING_INCLUDE;
    robust_test.managed = &windows[4]; // The native preference wins over a closer floating or unmanaged window.
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.last_raised, 5U);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 5);

    const struct hotkey_focus_policy legacy = {0};
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, legacy), true);
    robust_test.managed = NULL;
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, legacy), false);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 5);
    hotkey_copy_topology = hotkey_focus_test_omitted_display;
    policy.on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_WRAP;
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), false);
    TEST_CHECK(robust_test.raises, 6);
    TEST_OVERRIDE(hotkey_copy_topology, robust_no_topology);
    policy.on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_STOP;
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), false);
    TEST_CHECK(robust_test.raises, 6);

    policy.boundary = HOTKEY_FOCUS_BOUNDARY_SPACE;
    TEST_OVERRIDE(hotkey_focus_test_visible_spaces[1], 503U);
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(space_window_inventory_test.candidate_calls, 5); // The origin's Space is hidden.
    TEST_CHECK(robust_test.raises, 6);
    TEST_OVERRIDE(hotkey_focus_window_spaces, hotkey_focus_test_sticky_spaces);
    TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[0], 502U);
    TEST_CHECK(robust_test.raises, 7);

    FILE *response = tmpfile();
    TEST_CHECK(response != NULL, true);
    if (response) {
        char enable[] = "focus_wrap\0on\0", disable[] = "focus_wrap\0off\0";
        handle_domain_config(response, message_test_token("config"), enable);
        TEST_CHECK(ftell(response), 0L);
        hotkey_copy_topology = hotkey_focus_test_topology;
        robust_test.last_raised = 0;
        TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_WEST, legacy), true);
        TEST_CHECK(robust_test.last_raised, 5U);
        robust_test.observed = &windows[0];
        robust_test.last_raised = 0;
        char west[] = "--focus\0west\0", stop[] = "--focus\0west\0--on-boundary\0stop\0";
        handle_domain_window(response, message_test_token("window"), stop);
        TEST_CHECK(robust_test.last_raised, 0U);
        handle_domain_window(response, message_test_token("window"), west);
        TEST_CHECK(robust_test.last_raised, 5U);
        TEST_CHECK(ftell(response), 0L);
        robust_test.last_raised = 0;
        char chain[] = "--focus-robust\0west\0--focus-robust\0west\0";
        handle_domain_window(response, message_test_token("window"), chain);
        TEST_CHECK(robust_test.last_raised, 0U);
        TEST_CHECK(ftell(response), 0L);
        char trailing[] = "--focus-robust\0west\0--focus\0west\0";
        handle_domain_window(response, message_test_token("window"), trailing);
        TEST_CHECK(robust_test.last_raised, 0U);
        handle_domain_config(response, message_test_token("config"), disable);
        TEST_CHECK(hotkey_focus_window_in_direction(&windows[0], HOTKEY_DIRECTION_WEST, legacy), false);
        fclose(response);
    }

    CFRelease(candidates);
    table_free(&g_window_manager.managed_window);
    space_window_inventory_test_end(&fixture);
)

TEST_FUNC(hotkey_focus_policy_wrap_stop_fail_and_incomplete_search,
    TEST_OVERRIDE(hotkey_focused_window, robust_observe);
    TEST_OVERRIDE(hotkey_managed_neighbor, robust_neighbor);
    TEST_OVERRIDE(hotkey_focus_active_displays, hotkey_focus_test_active);
    TEST_OVERRIDE(hotkey_copy_topology, hotkey_focus_test_topology);
    TEST_OVERRIDE(hotkey_focus_space_display, hotkey_focus_test_space_display);
    TEST_OVERRIDE(hotkey_focus_display_space, hotkey_focus_test_display_space);
    TEST_OVERRIDE(hotkey_focus_window_spaces, hotkey_focus_test_window_spaces);
    TEST_OVERRIDE(hotkey_raise, robust_raise);
    TEST_OVERRIDE(hotkey_activate, robust_activate);
    TEST_SAVE(robust_test);
    memset(&robust_test, 0, sizeof(robust_test));
    struct space_window_inventory_test_fixture fixture;
    space_window_inventory_test_begin(&fixture);
    struct application app = {0}, hidden = { .is_hidden = true };
    struct window windows[] = {
        {.id = 1, .application = &app, .frame = CGRectMake(100, 100, 20, 20)},
        {.id = 3, .application = &app, .frame = CGRectMake(0, 106, 20, 20)},
        {.id = 2, .application = &app, .frame = CGRectMake(0, 94, 20, 20)},
        {.id = 4, .application = &app, .frame = CGRectMake(70, 100, 20, 20)},
        {.id = 5, .application = &app, .frame = CGRectMake(0, 84, 20, 20)},
        {.id = 6, .application = &app, .frame = CGRectMake(-100, 100, 20, 20), .flags = WINDOW_ORDERED_OUT},
        {.id = 7, .application = &app, .frame = CGRectMake(150, 100, 20, 20), .flags = WINDOW_MINIMIZE},
        {.id = 8, .application = &hidden, .frame = CGRectMake(130, 100, 20, 20)},
    };
    struct window_server_window_record records[array_count(windows)];
    CFArrayRef candidates = hotkey_focus_test_install_windows(windows, records, (int)array_count(windows));
    robust_test.observed = &windows[0];
    struct hotkey_focus_policy policy = {
        .on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_WRAP, .include_floating = HOTKEY_FOCUS_FLOATING_INCLUDE
    };
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.last_raised, 2U); // Opposite extreme, then closest perpendicular distance, then lowest ID.
    TEST_CHECK(space_window_inventory_test.candidate_space_count, 1);
    TEST_CHECK(space_window_inventory_test.candidate_spaces[0], 501U);
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_WEST, policy), true);
    TEST_CHECK(robust_test.last_raised, 4U); // Forward beats wrap.
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_NORTH, policy), true);
    TEST_CHECK(robust_test.last_raised, 2U);
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_SOUTH, policy), true);
    TEST_CHECK(robust_test.last_raised, 3U);

    struct hotkey_action actions[] = {
        { .type = HOTKEY_ACTION_FOCUS_WINDOW, .data.focus_window = {
            .direction = HOTKEY_DIRECTION_EAST, .on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_FAIL,
            .include_floating = HOTKEY_FOCUS_FLOATING_INCLUDE } },
        { .type = HOTKEY_ACTION_FOCUS_WINDOW, .data.focus_window = {
            .direction = HOTKEY_DIRECTION_WEST, .include_floating = HOTKEY_FOCUS_FLOATING_INCLUDE } }
    };
    TEST_CHECK(hotkey_action_execute_sequence(actions, 2), false);
    TEST_CHECK(robust_test.raises, 4);
    actions[0].data.focus_window.on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_STOP;
    TEST_CHECK(hotkey_action_execute_sequence(actions, 2), true);
    TEST_CHECK(robust_test.raises, 5);
    TEST_CHECK(robust_test.last_raised, 4U);

    policy.robust = true;
    policy.include_floating = HOTKEY_FOCUS_FLOATING_DEFAULT;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_WEST, policy), false);
    TEST_CHECK(space_window_inventory_test.candidate_space_count, 2);
    TEST_CHECK(robust_test.raises, 6); // An unconfirmed focus must not trigger wrapping.
    TEST_CHECK(robust_test.activations, 1);
    robust_test.activation_succeeds = true;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.observed, &windows[2]);
    TEST_CHECK(robust_test.raises, 7);
    TEST_CHECK(robust_test.activations, 2);

    CFArrayRef only_origin = hotkey_focus_test_install_windows(windows, records, 1);
    robust_test.observed = &windows[0];
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), true);
    TEST_CHECK(robust_test.raises, 7);
    space_window_inventory_test.snapshot_available = false;
    TEST_CHECK(hotkey_focus_window_in_direction(NULL, HOTKEY_DIRECTION_EAST, policy), false);
    TEST_CHECK(robust_test.raises, 7);
    CFRelease(only_origin);
    CFRelease(candidates);
    space_window_inventory_test_end(&fixture);
)

static struct hotkey_app_test_state {
    struct window *focused;
    uint64_t active_space;
    uint64_t window_spaces[4];
    uint32_t recent, raised, moved;
    pid_t front;
    bool fail_focus, fail_move, unchanged_membership;
    unsigned activations, hides, unhides;
    unsigned launch_count;
    void (^launch_completion)(NSRunningApplication *, NSError *);
    OSStatus send_status, permission_status;
    SInt32 event_error;
    bool event_is_make_window, invalid_permission_check;
    unsigned event_count, permission_count;
} hotkey_app_test;

@interface HotkeyTestRunningApplication : NSObject
@property BOOL hidden;
@property (readonly) pid_t processIdentifier;
@end

@implementation HotkeyTestRunningApplication
- (pid_t)processIdentifier { return 7919; }
- (BOOL)isTerminated { return NO; }
- (BOOL)isFinishedLaunching { return YES; }
- (BOOL)isHidden { return self.hidden; }
- (NSString *)bundleIdentifier { return @"com.example.Target"; }
- (BOOL)hide {
    ++hotkey_app_test.hides;
    self.hidden = YES;
    return YES;
}
- (BOOL)unhide {
    ++hotkey_app_test.unhides;
    self.hidden = NO;
    return YES;
}
- (BOOL)activateWithOptions:(NSApplicationActivationOptions)options {
    ++hotkey_app_test.activations;
    hotkey_app_test.front = self.processIdentifier;
    return YES;
}
@end

static HotkeyTestRunningApplication *hotkey_app_test_running;

static NSArray *hotkey_app_test_running_apps(NSString *bundle_id)
{
    // Deliberately provide the same app for mixed-case and unrelated lookups.
    return hotkey_app_test_running ? @[hotkey_app_test_running] : @[];
}

static pid_t hotkey_app_test_front_pid(void) { return hotkey_app_test.front; }
static uint64_t hotkey_app_test_active_space(void) { return hotkey_app_test.active_space; }
static bool hotkey_app_test_space_visible(uint64_t sid) { return sid == 20 || sid == 40; }
static bool hotkey_app_test_space_user(uint64_t sid) { return sid != 40; }
static uint32_t hotkey_app_test_recent(struct application *application) { return hotkey_app_test.recent; }
static struct window *hotkey_app_test_focused(struct window_manager *wm) { return hotkey_app_test.focused; }

static uint64_t *hotkey_app_test_window_membership(uint32_t wid, int *count, bool *success)
{
    uint64_t *sid = wid < array_count(hotkey_app_test.window_spaces) ? &hotkey_app_test.window_spaces[wid] : NULL;
    *success = sid && *sid;
    *count = *success ? 1 : 0;
    return sid;
}

static void hotkey_app_test_raise(ProcessSerialNumber *psn, uint32_t wid, AXUIElementRef ref)
{
    hotkey_app_test.raised = wid;
    if (!hotkey_app_test.fail_focus) {
        hotkey_app_test.focused = window_manager_find_window(&g_window_manager, wid);
        hotkey_app_test.front = hotkey_app_test.focused->application->pid;
    }
}

static bool hotkey_app_test_move(struct space_manager *sm, struct window_manager *wm,
                                 struct window *window, uint64_t sid)
{
    hotkey_app_test.moved = window->id;
    if (hotkey_app_test.fail_move) return false;
    if (!hotkey_app_test.unchanged_membership) hotkey_app_test.window_spaces[window->id] = sid;
    return true;
}

static NSURL *hotkey_app_test_launch_url(NSString *bundle_id)
{
    return [bundle_id isEqualToString:@"com.example.Target"] ? [NSURL fileURLWithPath:@"/Nonexistent/Target.app"] : nil;
}

static void hotkey_app_test_open(NSURL *url, void (^completion)(NSRunningApplication *, NSError *))
{
    ++hotkey_app_test.launch_count;
    hotkey_app_test.launch_completion = [completion copy];
}

static OSStatus hotkey_app_test_check_automation(const AEAddressDesc *target, AEEventClass event_class,
                                                 AEEventID event_id, Boolean ask_user_if_needed)
{
    ++hotkey_app_test.permission_count;
    pid_t pid = 0;
    if (ask_user_if_needed || event_class != kAECoreSuite || event_id != kAECreateElement ||
        target->descriptorType != typeKernelProcessID || AEGetDescDataSize(target) != sizeof(pid) ||
        AEGetDescData(target, &pid, sizeof(pid)) != noErr || pid != hotkey_app_test_running.processIdentifier) {
        hotkey_app_test.invalid_permission_check = true;
        return paramErr;
    }
    return hotkey_app_test.permission_status;
}

static OSStatus hotkey_app_test_send(const AppleEvent *event, AppleEvent *reply, AESendMode mode, long timeout_ticks)
{
    ++hotkey_app_test.event_count;
    OSType object_class = 0;
    UInt32 event_class = 0, event_id = 0;
    pid_t pid = 0;
    hotkey_app_test.event_is_make_window =
        AEGetAttributePtr(event, keyAddressAttr, typeKernelProcessID, NULL, &pid, sizeof(pid), NULL) == noErr &&
        AEGetAttributePtr(event, keyEventClassAttr, typeType, NULL, &event_class, sizeof(event_class), NULL) == noErr &&
        AEGetAttributePtr(event, keyEventIDAttr, typeType, NULL, &event_id, sizeof(event_id), NULL) == noErr &&
        AEGetParamPtr(event, keyAEObjectClass, typeType, NULL, &object_class, sizeof(object_class), NULL) == noErr &&
        pid == hotkey_app_test_running.processIdentifier && event_class == kAECoreSuite && event_id == kAECreateElement &&
        object_class == cWindow && mode == (kAEWaitReply | kAEDoNotPromptForUserConsent) && timeout_ticks == 30;
    if (hotkey_app_test.send_status != noErr) return hotkey_app_test.send_status;
    AEAddressDesc address = {0};
    (void)AECreateDesc(typeKernelProcessID, &pid, sizeof(pid), &address);
    (void)AECreateAppleEvent(kCoreEventClass, kAEAnswer, &address, kAutoGenerateReturnID, kAnyTransactionID, reply);
    AEDisposeDesc(&address);
    if (hotkey_app_test.event_error) {
        (void)AEPutParamPtr(reply, keyErrorNumber, typeSInt32,
                            &hotkey_app_test.event_error, sizeof(hotkey_app_test.event_error));
    }
    return noErr;
}

static bool hotkey_app_test_execute(enum hotkey_application_action type, const char *bundle_id)
{
    struct hotkey_action action = { .type = HOTKEY_ACTION_APPLICATION, .data.application.action = type };
    snprintf(action.data.application.bundle_id, sizeof(action.data.application.bundle_id), "%s", bundle_id);
    return hotkey_action_execute_sequence(&action, 1);
}

TEST_FUNC(hotkey_application_focus_ranks_windows_and_requires_exact_readback,
{
    TEST_SAVE(hotkey_app_test);
    hotkey_app_test = (struct hotkey_app_test_state){ .active_space = 10, .window_spaces = {0, 20, 30, 10}, .recent = 2 };
    TEST_OVERRIDE(hotkey_app_test_running, [[[HotkeyTestRunningApplication alloc] init] autorelease]);
    TEST_OVERRIDE(hotkey_running_applications_for_bundle, hotkey_app_test_running_apps);
    TEST_OVERRIDE(hotkey_application_front_pid, hotkey_app_test_front_pid);
    TEST_OVERRIDE(hotkey_application_active_space, hotkey_app_test_active_space);
    TEST_OVERRIDE(hotkey_application_space_visible, hotkey_app_test_space_visible);
    TEST_OVERRIDE(hotkey_application_window_spaces, hotkey_app_test_window_membership);
    TEST_OVERRIDE(hotkey_application_recent_window, hotkey_app_test_recent);
    TEST_OVERRIDE(hotkey_focused_window, hotkey_app_test_focused);
    TEST_OVERRIDE(hotkey_raise, hotkey_app_test_raise);
    TEST_OVERRIDE(hotkey_application_launch_url, hotkey_app_test_launch_url);
    TEST_OVERRIDE(hotkey_application_open, hotkey_app_test_open);

    struct application app = { .pid = hotkey_app_test_running.processIdentifier };
    struct window windows[3] = {0};
    TEST_SAVE(g_window_manager.application);
    TEST_SAVE(g_window_manager.window);
    table_init(&g_window_manager.application, 2, hash_wm, compare_wm);
    table_init(&g_window_manager.window, 4, hash_wm, compare_wm);
    table_add(&g_window_manager.application, &app.pid, &app);
    for (size_t i = 0; i < array_count(windows); ++i) {
        struct window *window = &windows[i];
        window->id = (uint32_t)i + 1;
        window->id_ptr = &window->id;
        window->application = &app;
        window->ref = (AXUIElementRef)(uintptr_t)1;
        window->is_root = true;
        window->role = kAXWindowRole;
        window->subrole = kAXStandardWindowSubrole;
        table_add(&g_window_manager.window, &window->id, window);
    }

    const char *bundle = "com.example.Target";
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.raised, 3U);
    windows[2].flags = WINDOW_MINIMIZE;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.raised, 1U);
    hotkey_app_test.window_spaces[1] = 30;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.raised, 2U);

    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_CYCLE, bundle), true);
    TEST_CHECK(hotkey_app_test.raised, 1U);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_CYCLE, bundle), true);
    TEST_CHECK(hotkey_app_test.raised, 2U);
    hotkey_app_test.fail_focus = true;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_CYCLE, bundle), false);
    TEST_CHECK(hotkey_app_test.focused, &windows[1]);
    TEST_CHECK(hotkey_app_test.launch_count, 0U);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_HIDE, "com.example.target"), false);
    TEST_CHECK(hotkey_app_test.hides, 0U);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_HIDE, bundle), true);
    TEST_CHECK(hotkey_app_test.hides, 1U);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_CYCLE, bundle), false);
    hotkey_app_test.front = 0;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_HIDE, bundle), true);
    TEST_CHECK(hotkey_app_test.hides, 1U);
    TEST_CHECK(hotkey_app_test.unhides, 1U);
    TEST_CHECK(hotkey_app_test.front, app.pid);
    TEST_CHECK(hotkey_app_test.launch_count, 0U);

    table_free(&g_window_manager.window);
    table_free(&g_window_manager.application);
})

TEST_FUNC(hotkey_application_summon_requires_verified_desktop_membership,
{
    TEST_SAVE(hotkey_app_test);
    hotkey_app_test = (struct hotkey_app_test_state){ .active_space = 10, .window_spaces = {0, 20} };
    TEST_OVERRIDE(hotkey_app_test_running, [[[HotkeyTestRunningApplication alloc] init] autorelease]);
    TEST_OVERRIDE(hotkey_running_applications_for_bundle, hotkey_app_test_running_apps);
    TEST_OVERRIDE(hotkey_application_front_pid, hotkey_app_test_front_pid);
    TEST_OVERRIDE(hotkey_application_active_space, hotkey_app_test_active_space);
    TEST_OVERRIDE(hotkey_application_space_user, hotkey_app_test_space_user);
    TEST_OVERRIDE(hotkey_application_space_visible, hotkey_app_test_space_visible);
    TEST_OVERRIDE(hotkey_application_window_spaces, hotkey_app_test_window_membership);
    TEST_OVERRIDE(hotkey_application_recent_window, hotkey_app_test_recent);
    TEST_OVERRIDE(hotkey_application_summon_window, hotkey_app_test_move);
    TEST_OVERRIDE(declarative_installed.generation, 0);
    TEST_OVERRIDE(g_menu_bar_manager.initialized, false);
    TEST_OVERRIDE(hotkey_focused_window, hotkey_app_test_focused);
    TEST_OVERRIDE(hotkey_raise, hotkey_app_test_raise);

    struct application app = { .pid = hotkey_app_test_running.processIdentifier };
    struct window window = { .id = 1, .application = &app, .is_root = true, .ref = (AXUIElementRef)(uintptr_t)1,
                             .role = kAXWindowRole, .subrole = kAXStandardWindowSubrole };
    window.id_ptr = &window.id;
    TEST_SAVE(g_window_manager.application);
    TEST_SAVE(g_window_manager.window);
    table_init(&g_window_manager.application, 2, hash_wm, compare_wm);
    table_init(&g_window_manager.window, 2, hash_wm, compare_wm);
    table_add(&g_window_manager.application, &app.pid, &app);
    table_add(&g_window_manager.window, &window.id, &window);
    const char *bundle = "com.example.Target";
    window.flags = WINDOW_FULLSCREEN;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    window.flags = WINDOW_STICKY;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    window.flags = 0;
    hotkey_app_test.active_space = 40;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    hotkey_app_test.active_space = 10;
    hotkey_app_test.window_spaces[1] = 40;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    TEST_CHECK(hotkey_app_test.moved, 0U);
    hotkey_app_test.window_spaces[1] = 20;
    hotkey_app_test.fail_move = true;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    TEST_CHECK(hotkey_app_test.moved, 1U);
    hotkey_app_test.fail_move = false;
    hotkey_app_test.unchanged_membership = true;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), false);
    TEST_CHECK(hotkey_app_test.raised, 0U);
    hotkey_app_test.unchanged_membership = false;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), true);
    TEST_CHECK(hotkey_app_test.window_spaces[1], 10ULL);
    TEST_CHECK(hotkey_app_test.raised, 1U);
    hotkey_app_test.moved = 0;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, bundle), true);
    TEST_CHECK(hotkey_app_test.moved, 0U);
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.application);
})

enum hotkey_summon_membership_case
{
    HOTKEY_SUMMON_MEMBERSHIP_MISSING,
    HOTKEY_SUMMON_MEMBERSHIP_MULTIPLE,
    HOTKEY_SUMMON_MEMBERSHIP_DELAYED,
    HOTKEY_SUMMON_SCRIPTING_ADDITION_REJECTED,
    HOTKEY_SUMMON_LEGACY_MOVE
};

static struct hotkey_summon_move_fixture
{
    enum hotkey_summon_membership_case membership_case;
    int scripting_addition_calls, bridge_calls, post_transport_reads, display_fallback_reads, waits, front_updates;
} hotkey_summon_move_fixture;

static bool hotkey_summon_test_scripting_addition(uint64_t sid, uint32_t *windows, int count)
{
    ++hotkey_summon_move_fixture.scripting_addition_calls;
    if (count != 1 || windows[0] != 1 || sid != 10) return false;
    if (hotkey_summon_move_fixture.membership_case == HOTKEY_SUMMON_SCRIPTING_ADDITION_REJECTED) return false;
    hotkey_app_test.window_spaces[1] = hotkey_summon_move_fixture.membership_case == HOTKEY_SUMMON_MEMBERSHIP_MULTIPLE ? 10 : 0;
    return true;
}

static bool hotkey_summon_test_bridge(uint64_t sid, uint32_t *windows, int count)
{
    ++hotkey_summon_move_fixture.bridge_calls;
    if (count != 1 || windows[0] != 1 || sid != 10 || !hotkey_summon_move_fixture.scripting_addition_calls) return false;
    hotkey_app_test.window_spaces[1] = 10;
    return true;
}

static uint64_t hotkey_summon_test_space_with_display_fallback(uint32_t wid)
{
    if (wid != 1) return 0;
    if (!hotkey_summon_move_fixture.scripting_addition_calls) return 20;
    ++hotkey_summon_move_fixture.display_fallback_reads;
    if (hotkey_summon_move_fixture.membership_case == HOTKEY_SUMMON_LEGACY_MOVE &&
        !hotkey_summon_move_fixture.bridge_calls) return 20;
    return 10;
}

static CFArrayRef hotkey_summon_test_copy_membership(int cid, int mask, CFArrayRef windows)
{
    (void) cid;
    (void) mask;
    (void) windows;
    uint64_t spaces[] = {20, 10};
    if (!hotkey_summon_move_fixture.scripting_addition_calls) return cfarray_of_cfnumbers(spaces, sizeof(uint64_t), 1, kCFNumberSInt64Type);
    ++hotkey_summon_move_fixture.post_transport_reads;
    if (hotkey_summon_move_fixture.bridge_calls) return cfarray_of_cfnumbers(spaces + 1, sizeof(uint64_t), 1, kCFNumberSInt64Type);
    switch (hotkey_summon_move_fixture.membership_case) {
    case HOTKEY_SUMMON_MEMBERSHIP_MULTIPLE:
        return cfarray_of_cfnumbers(spaces, sizeof(uint64_t), 2, kCFNumberSInt64Type);
    case HOTKEY_SUMMON_MEMBERSHIP_DELAYED:
        if (hotkey_summon_move_fixture.post_transport_reads < 3) return NULL;
        hotkey_app_test.window_spaces[1] = 10;
        return cfarray_of_cfnumbers(spaces + 1, sizeof(uint64_t), 1, kCFNumberSInt64Type);
    default:
        return NULL;
    }
}

static int hotkey_summon_test_wait(useconds_t interval)
{
    (void) interval;
    ++hotkey_summon_move_fixture.waits;
    return 0;
}

static CGError hotkey_summon_test_set_front(int cid, uint64_t sid, ProcessSerialNumber psn)
{
    (void) cid;
    (void) sid;
    (void) psn;
    ++hotkey_summon_move_fixture.front_updates;
    return kCGErrorSuccess;
}

TEST_FUNC(hotkey_application_summon_real_move_defers_ownership_and_focus_until_membership_is_verified,
{
    TEST_SAVE(hotkey_app_test);
    TEST_SAVE(hotkey_summon_move_fixture);
    TEST_OVERRIDE(hotkey_app_test_running, [[[HotkeyTestRunningApplication alloc] init] autorelease]);
    TEST_OVERRIDE(hotkey_running_applications_for_bundle, hotkey_app_test_running_apps);
    TEST_OVERRIDE(hotkey_application_front_pid, hotkey_app_test_front_pid);
    TEST_OVERRIDE(hotkey_application_active_space, hotkey_app_test_active_space);
    TEST_OVERRIDE(hotkey_application_space_user, hotkey_app_test_space_user);
    TEST_OVERRIDE(hotkey_application_space_visible, hotkey_app_test_space_visible);
    TEST_OVERRIDE(hotkey_application_window_spaces, hotkey_app_test_window_membership);
    TEST_OVERRIDE(hotkey_application_recent_window, hotkey_app_test_recent);
    TEST_OVERRIDE(hotkey_focused_window, hotkey_app_test_focused);
    TEST_OVERRIDE(hotkey_raise, hotkey_app_test_raise);
    TEST_OVERRIDE(declarative_installed.generation, 0);
    TEST_OVERRIDE(g_menu_bar_manager.initialized, false);
    TEST_OVERRIDE(window_test_space_for_id, hotkey_summon_test_space_with_display_fallback);
    TEST_OVERRIDE(space_manager_test_window_space, hotkey_summon_test_space_with_display_fallback);
    TEST_OVERRIDE(window_test_membership_copy_spaces, hotkey_summon_test_copy_membership);
    TEST_OVERRIDE(space_manager_test_move_wait, hotkey_summon_test_wait);
    TEST_OVERRIDE(window_manager_set_space_front_psn, hotkey_summon_test_set_front);
    const struct space_manager_window_move_ops transports = {
        .scripting_addition = hotkey_summon_test_scripting_addition, .bridged = hotkey_summon_test_bridge
    };
    TEST_OVERRIDE(space_manager_test_window_move_ops, &transports);
    TEST_OVERRIDE(g_space_manager.split_overflow, SPLIT_OVERFLOW_SPLIT);
    TEST_OVERRIDE(g_window_manager.purify_mode, PURIFY_DISABLED);
    TEST_OVERRIDE(g_window_manager.focused_window_id, 0);
    TEST_OVERRIDE(view_test_platform_ops, ((struct view_test_platform_ops) {
        .space_is_visible = space_swap_test_space_is_visible, .update_windows = space_swap_test_update
    }));
    TEST_SAVE(g_space_manager.view);
    TEST_SAVE(g_window_manager.application);
    TEST_SAVE(g_window_manager.window);
    TEST_SAVE(g_window_manager.managed_window);
    table_init(&g_space_manager.view, 4, hash_view, compare_view);
    table_init(&g_window_manager.application, 2, hash_wm, compare_wm);
    table_init(&g_window_manager.window, 2, hash_wm, compare_wm);
    table_init(&g_window_manager.managed_window, 2, hash_wm, compare_wm);
    struct application app = { .pid = hotkey_app_test_running.processIdentifier };
    struct window window = { .id = 1, .application = &app, .is_root = true, .ref = (AXUIElementRef)(uintptr_t)1,
                             .role = kAXWindowRole, .subrole = kAXStandardWindowSubrole, .layer = LAYER_NORMAL };
    window.id_ptr = &window.id;
    struct window_node src_root, dst_root;
    struct view src = { .sid = 20, .layout = VIEW_BSP, .root = &src_root };
    struct view dst = { .sid = 10, .layout = VIEW_BSP, .root = &dst_root };
    table_add(&g_space_manager.view, &src.sid, &src);
    table_add(&g_space_manager.view, &dst.sid, &dst);
    table_add(&g_window_manager.application, &app.pid, &app);
    table_add(&g_window_manager.window, &window.id, &window);
    table_add(&g_window_manager.managed_window, &window.id, &src);

    for (int scenario = HOTKEY_SUMMON_MEMBERSHIP_MISSING; scenario <= HOTKEY_SUMMON_LEGACY_MOVE; ++scenario) {
        hotkey_summon_move_fixture = (struct hotkey_summon_move_fixture) { .membership_case = scenario };
        hotkey_app_test = (struct hotkey_app_test_state) { .active_space = 10, .window_spaces = {0, 20} };
        src.flags = dst.flags = VIEW_IS_VALID;
        src_root = (struct window_node) { .window_count = 1, .window_list = {1}, .window_order = {1} };
        dst_root = (struct window_node) {0};
        TEST_CHECK(table_replace(&g_window_manager.managed_window, &window.id, &src), true);

        bool legacy = scenario == HOTKEY_SUMMON_LEGACY_MOVE;
        bool rejected = scenario == HOTKEY_SUMMON_SCRIPTING_ADDITION_REJECTED;
        bool should_move = legacy || rejected || scenario == HOTKEY_SUMMON_MEMBERSHIP_DELAYED;
        bool moved = legacy
                   ? window_manager_send_window_to_space(&g_space_manager, &g_window_manager, &window, dst.sid, false)
                   : hotkey_app_test_execute(HOTKEY_APPLICATION_SUMMON, "com.example.Target");
        TEST_CHECK(moved, should_move);
        TEST_CHECK(hotkey_summon_move_fixture.scripting_addition_calls, 1);
        TEST_CHECK(hotkey_summon_move_fixture.bridge_calls, legacy || rejected ? 1 : 0);
        TEST_CHECK(hotkey_summon_move_fixture.display_fallback_reads, legacy ? WINDOW_SPACE_MOVE_WAIT_ATTEMPTS + 1 : 0);
        TEST_CHECK(hotkey_summon_move_fixture.front_updates, should_move ? 1 : 0);
        TEST_CHECK(hotkey_app_test.raised, should_move && !legacy ? 1U : 0U);
        TEST_CHECK(window_manager_find_managed_window(&g_window_manager, &window), should_move ? &dst : &src);
        TEST_CHECK(src_root.window_count, should_move ? 0 : 1);
        TEST_CHECK(dst_root.window_count, should_move ? 1 : 0);
        if (!should_move) {
            TEST_CHECK(hotkey_summon_move_fixture.post_transport_reads, WINDOW_SPACE_MOVE_WAIT_ATTEMPTS);
            TEST_CHECK(hotkey_summon_move_fixture.waits, WINDOW_SPACE_MOVE_WAIT_ATTEMPTS);
            TEST_CHECK(view_is_dirty(&src) || view_is_dirty(&dst), false);
        } else if (legacy) {
            TEST_CHECK(hotkey_summon_move_fixture.post_transport_reads, 0);
            TEST_CHECK(hotkey_summon_move_fixture.waits, WINDOW_SPACE_MOVE_WAIT_ATTEMPTS);
        } else {
            TEST_CHECK(hotkey_summon_move_fixture.post_transport_reads, rejected ? 1 : 3);
            TEST_CHECK(hotkey_summon_move_fixture.waits, rejected ? 0 : 2);
        }
    }
    table_free(&g_window_manager.managed_window);
    table_free(&g_window_manager.window);
    table_free(&g_window_manager.application);
    table_free(&g_space_manager.view);
});

TEST_FUNC(hotkey_application_launch_coalesces_until_native_completion_and_new_window_never_launches,
{
    TEST_SAVE(hotkey_app_test);
    memset(&hotkey_app_test, 0, sizeof(hotkey_app_test));
    TEST_OVERRIDE(hotkey_app_test_running, nil);
    TEST_OVERRIDE(hotkey_running_applications_for_bundle, hotkey_app_test_running_apps);
    TEST_OVERRIDE(hotkey_application_front_pid, hotkey_app_test_front_pid);
    TEST_OVERRIDE(hotkey_application_launch_url, hotkey_app_test_launch_url);
    TEST_OVERRIDE(hotkey_application_open, hotkey_app_test_open);
    TEST_OVERRIDE(hotkey_application_send_event, hotkey_app_test_send);
    TEST_OVERRIDE(hotkey_application_check_automation, hotkey_app_test_check_automation);
    TEST_OVERRIDE(hotkey_application_active_space, hotkey_app_test_active_space);
    TEST_OVERRIDE(g_window_manager.application, (struct table){0});
    const char *bundle = "com.example.Target";
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, "com.example.Unknown"), false);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, bundle), false);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_HIDE, bundle), false);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.launch_count, 1U);
    if (!hotkey_app_test.launch_completion) return false;
    hotkey_app_test.launch_completion(nil, [NSError errorWithDomain:NSCocoaErrorDomain code:1 userInfo:nil]);
    [hotkey_app_test.launch_completion release];
    hotkey_app_test.launch_completion = nil;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.launch_count, 2U);
    hotkey_app_test_running = [[[HotkeyTestRunningApplication alloc] init] autorelease];
    if (!hotkey_app_test.launch_completion) return false;
    hotkey_app_test.launch_completion((NSRunningApplication *)hotkey_app_test_running, nil);
    [hotkey_app_test.launch_completion release];
    hotkey_app_test.launch_completion = nil;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_FOCUS_OR_LAUNCH, bundle), true);
    TEST_CHECK(hotkey_app_test.activations, 1U);
    TEST_CHECK(hotkey_app_test.launch_count, 2U);

    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, "com.example.target"), false);
    TEST_CHECK(hotkey_app_test.permission_count, 0U);
    TEST_CHECK(hotkey_app_test.event_count, 0U);
    const OSStatus unavailable_permissions[] = { errAEEventWouldRequireUserConsent, errAEEventNotPermitted, procNotFound };
    for (size_t i = 0; i < array_count(unavailable_permissions); ++i) {
        hotkey_app_test.permission_status = unavailable_permissions[i];
        TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, bundle), false);
    }
    TEST_CHECK(hotkey_app_test.permission_count, 3U);
    TEST_CHECK(hotkey_app_test.event_count, 0U);

    hotkey_app_test.permission_status = noErr;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, bundle), true);
    TEST_CHECK(hotkey_app_test.event_is_make_window, true);
    hotkey_app_test.event_error = errAEEventNotHandled;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, bundle), false);
    hotkey_app_test.event_error = 0;
    hotkey_app_test.send_status = errAEEventWouldRequireUserConsent;
    TEST_CHECK(hotkey_app_test_execute(HOTKEY_APPLICATION_NEW_WINDOW, bundle), false);
    TEST_CHECK(hotkey_app_test.event_count, 3U);
    TEST_CHECK(hotkey_app_test.permission_count, 6U);
    TEST_CHECK(hotkey_app_test.invalid_permission_check, false);
    TEST_CHECK(hotkey_app_test.launch_count, 2U);
    TEST_CHECK(hotkey_app_test.activations, 1U);
})

TEST_FUNC(hotkey_occupied_space_selection_requires_a_real_target_and_wraps,
{
    uint64_t target = 0;
    struct hotkey_occupied_space occupied[] = {
        { .sid = 11, .index = 1 },
        { .sid = 33, .index = 3 },
        { .sid = 55, .index = 5 }
    };

    TEST_CHECK(hotkey_select_occupied_space(NULL, 0, 2,
                                            HOTKEY_OCCUPIED_SPACE_NEXT, &target), false);
    TEST_CHECK(hotkey_select_occupied_space(occupied, 3, 2,
                                            HOTKEY_OCCUPIED_SPACE_NEXT, &target), true);
    TEST_CHECK(target, 33ULL);
    TEST_CHECK(hotkey_select_occupied_space(occupied, 3, 4,
                                            HOTKEY_OCCUPIED_SPACE_PREVIOUS, &target), true);
    TEST_CHECK(target, 33ULL);
    TEST_CHECK(hotkey_select_occupied_space(occupied, 3, 5,
                                            HOTKEY_OCCUPIED_SPACE_NEXT, &target), true);
    TEST_CHECK(target, 11ULL);
    TEST_CHECK(hotkey_select_occupied_space(occupied, 3, 1,
                                            HOTKEY_OCCUPIED_SPACE_PREVIOUS, &target), true);
    TEST_CHECK(target, 55ULL);

    struct hotkey_occupied_space current_only[] = {{ .sid = 22, .index = 2 }};
    TEST_CHECK(hotkey_select_occupied_space(current_only, 1, 2,
                                            HOTKEY_OCCUPIED_SPACE_NEXT, &target), true);
    TEST_CHECK(target, 22ULL);
});

static bool hotkey_test_palette_spawn_valid;
static int hotkey_test_palette_spawn_status;
static unsigned hotkey_test_palette_spawn_count;
static bool hotkey_test_palette_running;

static bool hotkey_test_palette_is_running(pid_t pid, const char *resolved)
{
    (void) resolved;
    return hotkey_test_palette_running && pid == 123;
}

static int hotkey_test_palette_spawn(pid_t *pid, const char *path,
                                    const posix_spawn_file_actions_t *files, const posix_spawnattr_t *attributes,
                                    char *const argv[], char *const envp[])
{
    short flags = 0;
    sigset_t sigdef;
    sigemptyset(&sigdef);
    ++hotkey_test_palette_spawn_count;
    hotkey_test_palette_spawn_valid = path[0] == '/' && !strcmp(path, argv[0]) &&
        !strcmp(argv[1], "--palette") && !argv[2] && envp == environ && files &&
        posix_spawnattr_getflags(attributes, &flags) == 0 &&
        (flags & POSIX_SPAWN_CLOEXEC_DEFAULT) &&
        (flags & POSIX_SPAWN_SETSIGDEF) &&
        posix_spawnattr_getsigdefault(attributes, &sigdef) == 0 &&
        sigismember(&sigdef, SIGCHLD) == 1 &&
        sigismember(&sigdef, SIGPIPE) == 1;
    *pid = 123;
    return hotkey_test_palette_spawn_status;
}

TEST_FUNC(hotkey_palette_action_spawns_self_without_a_shell,
{
    TEST_OVERRIDE(hotkey_palette_spawn, hotkey_test_palette_spawn);
    TEST_OVERRIDE(hotkey_palette_is_running, hotkey_test_palette_is_running);
    TEST_OVERRIDE(hotkey_palette_child_pid, 0);
    TEST_OVERRIDE(hotkey_test_palette_spawn_valid, false);
    TEST_OVERRIDE(hotkey_test_palette_spawn_status, 0);
    TEST_OVERRIDE(hotkey_test_palette_spawn_count, 0U);
    TEST_OVERRIDE(hotkey_test_palette_running, false);
    struct hotkey_action action = { .type = HOTKEY_ACTION_OPEN_COMMAND_PALETTE };
    TEST_CHECK(hotkey_action_execute_sequence(&action, 1), true);
    TEST_CHECK(hotkey_test_palette_spawn_valid, true);
    TEST_CHECK(hotkey_test_palette_spawn_count, 1U);
    // Repeated invocations while the palette child is still alive must not spawn duplicates.
    hotkey_test_palette_running = true;
    TEST_CHECK(hotkey_action_execute_sequence(&action, 1), true);
    TEST_CHECK(hotkey_test_palette_spawn_count, 1U);
    hotkey_test_palette_running = false;
    hotkey_test_palette_spawn_status = ENOENT;
    TEST_CHECK(hotkey_action_execute_sequence(&action, 1), false);
    TEST_CHECK(hotkey_test_palette_spawn_count, 2U);

    // Real child-match guard rejects our own PID (ppid != getpid()) even with matching executable path.
    char self_exec[PATH_MAX], self_resolved[PATH_MAX];
    uint32_t self_size = sizeof(self_exec);
    TEST_CHECK(_NSGetExecutablePath(self_exec, &self_size) == 0 && realpath(self_exec, self_resolved) != NULL, true);
    TEST_CHECK(hotkey_palette_child_matches(getpid(), self_resolved, 0, 0), false);
})

TEST_FUNC(hotkey_yabai_command_executes_in_process_and_propagates_failure,
{
    struct hotkey_action action = {.type = HOTKEY_ACTION_YABAI_COMMAND};
    static const char success[] = "query\0--keyboard-mode\0";
    memcpy(action.data.yabai_command.bytes, success, sizeof(success));
    action.data.yabai_command.length = sizeof(success);
    TEST_CHECK(hotkey_execute_yabai_command(&action), true);

    static const char failure[] = "unknown\0";
    memset(action.data.yabai_command.bytes, 0, sizeof(action.data.yabai_command.bytes));
    memcpy(action.data.yabai_command.bytes, failure, sizeof(failure));
    action.data.yabai_command.length = sizeof(failure);
    TEST_CHECK(hotkey_execute_yabai_command(&action), false);
})

struct hotkey_sequence_test_context { int count; enum hotkey_action_type types[4]; int fail_at; };
static bool hotkey_sequence_test_execute(const struct hotkey_action *action, void *context)
{
    struct hotkey_sequence_test_context *test = context;
    test->types[test->count++] = action->type;
    return test->count != test->fail_at;
}

TEST_FUNC(hotkey_action_sequences_preserve_order_and_stop_after_failure,
{
    struct hotkey_action actions[] = {
        {.type = HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE},
        {.type = HOTKEY_ACTION_FOCUS_SPACE},
        {.type = HOTKEY_ACTION_BALANCE_SPACE}
    };
    struct hotkey_sequence_test_context context = {.fail_at = 2};
    hotkey_test_set_action_executor(hotkey_sequence_test_execute, &context);
    TEST_CHECK(hotkey_action_execute_sequence(actions, 3), false);
    TEST_CHECK(context.count, 2);
    TEST_CHECK(context.types[0], HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE);
    TEST_CHECK(context.types[1], HOTKEY_ACTION_FOCUS_SPACE);
    context = (struct hotkey_sequence_test_context){0};
    hotkey_test_set_action_executor(hotkey_sequence_test_execute, &context);
    TEST_CHECK(hotkey_action_execute_sequence(actions, 3), true);
    TEST_CHECK(context.count, 3);
    hotkey_test_set_action_executor(NULL, NULL);
})
