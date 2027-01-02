TEST_FUNC(hotkey_follow_requires_continuous_visibility_unless_always,
{
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_NEVER, true, true), false);
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_ALWAYS, false, false), true);
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_IF_VISIBLE, true, true), true);
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_IF_VISIBLE, false, true), false);
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_IF_VISIBLE, true, false), false);
    TEST_CHECK(hotkey_should_follow_move(HOTKEY_FOLLOW_IF_VISIBLE, false, false), false);
})

TEST_FUNC(hotkey_config_parses_app_cases_modes_sequences_and_raw_keycodes,
{
    const char json[] =
        "{\"version\":3,\"keyboard\":{\"enabled\":true,"
        "\"bindings\":["
          "{\"key\":\"h\",\"modifiers\":[\"cmd\"],\"cases\":["
            "{\"application\":{\"name\":\"Rex Beta\"},"
             "\"window\":{\"title_prefix\":\"Settings - \"},\"disposition\":\"remap\","
             "\"action\":{\"type\":\"synthesize_key\",\"key\":\"h\",\"modifiers\":[\"ctrl\",\"alt\",\"cmd\"]}},"
            "{\"disposition\":\"consume_only\"}]},"
          "{\"keycode\":\"0x12\",\"modifiers\":[\"ctrl\"],\"repeat\":false,\"cases\":["
            "{\"disposition\":\"consume\",\"action\":["
              "{\"type\":\"move_window_to_space\",\"index\":1,\"follow\":\"if_visible\"},"
              "{\"type\":\"focus_space\",\"index\":1},"
              "{\"type\":\"focus_recent_space\"}]}]},"
          "{\"key\":\"r\",\"modifiers\":[\"alt\",\"ctrl\"],\"cases\":["
            "{\"disposition\":\"consume\",\"transition\":\"resize\"}]}],"
        "\"modes\":[{\"name\":\"resize\",\"capture_unbound\":true,\"timeout_ms\":250,\"bindings\":["
          "{\"key\":\"escape\",\"cases\":[{\"disposition\":\"consume\",\"transition\":\"default\"}]},"
          "{\"key\":\"h\",\"cases\":[{\"disposition\":\"consume\","
            "\"action\":{\"type\":\"adaptive_resize\",\"direction\":\"west\"}}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "hotkeys.jsonc", &model, &error), true);
    TEST_CHECK(model != NULL, true);
    if (model) {
        TEST_CHECK(model->version, 3);
        TEST_CHECK(model->keyboard.present, true);
        TEST_CHECK(model->keyboard.enabled, true);
        TEST_CHECK(model->keyboard.binding_count, 3U);
        TEST_CHECK(model->keyboard.mode_count, 1U);
        TEST_CHECK(model->keyboard.bindings[0].keystroke.keycode, kVK_ANSI_H);
        TEST_CHECK(model->keyboard.bindings[0].cases[0].disposition, HOTKEY_DISPOSITION_REMAP);
        TEST_CHECK(strcmp(model->keyboard.bindings[0].cases[0].window.title_prefix, "Settings - "), 0);
        TEST_CHECK(model->keyboard.bindings[0].cases[0].actions[0].data.synthesize_key.modifiers,
                   HOTKEY_MODIFIER_CONTROL | HOTKEY_MODIFIER_OPTION | HOTKEY_MODIFIER_COMMAND);
        TEST_CHECK(model->keyboard.bindings[1].keystroke.keycode, 0x12);
        TEST_CHECK(model->keyboard.bindings[1].repeat, false);
        TEST_CHECK([hotkey_inspector_action(&model->keyboard.bindings[1].cases[0].actions[0])[@"follow"] isEqualToString:@"if_visible"], true);
        TEST_CHECK(model->keyboard.bindings[1].cases[0].actions[2].type, HOTKEY_ACTION_FOCUS_RECENT_SPACE);
        TEST_CHECK(model->keyboard.bindings[1].cases[0].action_count, 3U);
        TEST_CHECK(model->keyboard.bindings[1].cases[0].actions[0].type, HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE);
        TEST_CHECK(model->keyboard.bindings[2].cases[0].transition_mode, 0);
        TEST_CHECK(model->keyboard.modes[0].capture_unbound, true);
        TEST_CHECK(model->keyboard.modes[0].timeout_ms, 250U);
        TEST_CHECK(model->keyboard.modes[0].bindings[0].cases[0].transition_mode, HOTKEY_TRANSITION_DEFAULT);
        declarative_config_destroy(model);
    }
})

static int hotkey_config_test_layout_lookup(UniChar character)
{
    return character == 'h' ? 99 : -1;
}

TEST_FUNC(hotkey_config_supports_layout_keys_extended_names_and_modifiers,
{
    hotkey_test_layout_keycode_for_character = hotkey_config_test_layout_lookup;
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":["
      "{\"key\":\"h\",\"modifiers\":[\"hyper\",\"fn\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
      "{\"key\":\"f20\",\"modifiers\":[\"left_cmd\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
      "{\"key\":\"keypad_enter\",\"modifiers\":[\"right_shift\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
      "{\"key\":\"page_down\",\"cases\":[{\"disposition\":\"consume_only\"}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "extended.jsonc", &model, &error), true);
    if (model) {
        TEST_CHECK(model->keyboard.bindings[0].keystroke.keycode, 99);
        TEST_CHECK(model->keyboard.bindings[0].keystroke.modifiers,
                   HOTKEY_MODIFIER_HYPER_MASK | HOTKEY_MODIFIER_FN);
        TEST_CHECK(model->keyboard.bindings[1].keystroke.keycode, kVK_F20);
        TEST_CHECK(model->keyboard.bindings[1].keystroke.modifiers,
                   HOTKEY_MODIFIER_COMMAND | HOTKEY_MODIFIER_LEFT_COMMAND);
        TEST_CHECK(model->keyboard.bindings[2].keystroke.keycode, kVK_ANSI_KeypadEnter);
        TEST_CHECK(model->keyboard.bindings[2].keystroke.modifiers,
                   HOTKEY_MODIFIER_SHIFT | HOTKEY_MODIFIER_RIGHT_SHIFT);
        TEST_CHECK(model->keyboard.bindings[3].keystroke.keycode, kVK_PageDown);
        declarative_config_destroy(model);
    }
    hotkey_test_layout_keycode_for_character = NULL;
})

TEST_FUNC(hotkey_config_validates_exact_application_action_targets,
{
    const char *types[] = {"focus_or_launch", "focus_or_hide", "cycle", "summon", "new_window"};
    struct { const char *fields; const char *error_field; enum declarative_error_stage stage; } targets[] = {
        {",\"bundle_id\":\"com.example.App-2\"", NULL},
        {"", "bundle_id"},
        {",\"bundle_id\":42", "bundle_id"},
        {",\"bundle_id\":\"\"", "bundle_id"},
        {",\"bundle_id\":\"com.example.*\"", "bundle_id"},
        {",\"bundle_id\":\"com.example.App\\u0000.Other\"", "bundle_id", DECLARATIVE_ERROR_JSONC},
        {",\"bundle_id\":\"com.example.App \"", "bundle_id"},
        {",\"bundle_id\":\".-\"", "bundle_id"},
        {",\"bundle_id\":\"/Applications/Example.app\"", "bundle_id"},
        {",\"bundle_id\":\"com.example.App\",\"arguments\":[\"ignored\"]", "<unknown>"},
        {",\"bundle_id\":\"com.example.App\",\"name\":\"App\"", "<unknown>"}
    };
    for (size_t i = 0; i < array_count(types); ++i) {
        for (size_t j = 0; j < array_count(targets); ++j) {
            char json[512];
            snprintf(json, sizeof(json),
                     "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{"
                     "\"disposition\":\"consume\",\"action\":{\"type\":\"%s\"%s}}]}]}}", types[i], targets[j].fields);
            struct declarative_config_model *model = NULL;
            struct declarative_error error = {0};
            const char *field = targets[j].error_field;
            TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json),
                                                      "app-actions.jsonc", &model, &error), !field);
            if (field) {
                char path[128];
                snprintf(path, sizeof(path), "$.keyboard.bindings[0].cases[0].action.%s", field);
                TEST_CHECK(strcmp(error.json_path, path), 0);
                TEST_CHECK(error.stage, targets[j].stage ? targets[j].stage : DECLARATIVE_ERROR_SCHEMA);
                TEST_CHECK(model == NULL, true);
            }
            if (model) {
                const struct hotkey_action *action = model->keyboard.bindings[0].cases[0].actions;
                struct hotkey_action comparison = *action;
                TEST_CHECK(declarative_reload_action_equal(action, &comparison), true);
                comparison.data.application.bundle_id[0] = 'C';
                TEST_CHECK(declarative_reload_action_equal(action, &comparison), false);
                comparison = *action;
                comparison.data.application.action = (comparison.data.application.action + 1) % HOTKEY_APPLICATION_ACTION_COUNT;
                TEST_CHECK(declarative_reload_action_equal(action, &comparison), false);
                declarative_config_destroy(model);
            }
        }
    }
})

TEST_FUNC(hotkey_config_rejects_versions_conflicts_conditions_actions_and_modes,
{
    struct path_case { const char *json; const char *path; } cases[] = {
        {"{\"version\":2,\"keyboard\":{}}", "$.keyboard"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":["
         "{\"key\":\"h\",\"cases\":[{\"disposition\":\"consume_only\"}]},"
         "{\"keycode\":4,\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[1]"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"disposition\":\"consume_only\"},{\"application\":{\"name\":\"Rex Beta\"},"
         "\"disposition\":\"pass_through\"}]}]}}",
         "$.keyboard.bindings[0].cases[0]"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"window\":{},\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[0].cases[0].window"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"window\":{\"title\":\"Settings - Server\",\"title_prefix\":\"Settings - \"},"
         "\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[0].cases[0].window"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"disposition\":\"consume\",\"action\":{\"type\":\"unknown\"}}]}]}}",
         "$.keyboard.bindings[0].cases[0].action.type"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"disposition\":\"consume\",\"transition\":\"missing\"}]}]}}",
         "$.keyboard.bindings[0].cases[0].transition"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"not-a-key\",\"cases\":["
         "{\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[0].key"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":["
         "{\"disposition\":\"remap\",\"action\":{\"type\":\"focus_window\",\"direction\":\"west\"}}]}]}}",
         "$.keyboard.bindings[0].cases[0]"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"modifiers\":[\"hyper\",\"cmd\"],"
         "\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[0].modifiers[1]"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":[{\"disposition\":\"remap\","
         "\"action\":{\"type\":\"synthesize_key\",\"key\":\"j\",\"modifiers\":[\"left_cmd\"]}}]}]}}",
         "$.keyboard.bindings[0].cases[0].action.modifiers[0]"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"h\",\"cases\":[{\"disposition\":\"consume\","
         "\"action\":{\"type\":\"yabai_command\",\"arguments\":[]}}]}]}}",
         "$.keyboard.bindings[0].cases[0].action.arguments"},
        {"{\"version\":3,\"keyboard\":{\"modes\":[{\"name\":\"x\",\"timeout_ms\":0}]}}",
         "$.keyboard.modes[0].timeout_ms"},
        {"{\"version\":3,\"keyboard\":{\"bindings\":["
         "{\"key\":\"h\",\"modifiers\":[\"cmd\"],\"cases\":[{\"disposition\":\"consume_only\"}]},"
         "{\"key\":\"h\",\"modifiers\":[\"left_cmd\"],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
         "$.keyboard.bindings[1]"}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        struct declarative_config_model *model = NULL;
        struct declarative_error error = {0};
        TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)cases[i].json, strlen(cases[i].json),
                                                  "invalid-hotkeys.jsonc", &model, &error), false);
        TEST_CHECK(model == NULL, true);
        TEST_CHECK(error.stage, DECLARATIVE_ERROR_SCHEMA);
        TEST_CHECK(strcmp(error.json_path, cases[i].path), 0);
    }
})

TEST_FUNC(hotkey_config_and_inspector_round_trip_weighted_track_layouts,
{
    const char json[] = "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":15,\"cases\":["
        "{\"disposition\":\"consume\",\"action\":[{\"type\":\"set_space_layout\",\"layout\":\"columns\"},"
        "{\"type\":\"set_space_layout\",\"layout\":\"rows\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *) json, strlen(json), "tracks-actions.jsonc", &model, &error), true);
    if (model) {
        const struct hotkey_binding_case *binding_case = &model->keyboard.bindings[0].cases[0];
        TEST_CHECK(binding_case->action_count, 2U);
        TEST_CHECK(binding_case->actions[0].data.set_space_layout.layout, HOTKEY_SPACE_LAYOUT_COLUMNS);
        TEST_CHECK(binding_case->actions[1].data.set_space_layout.layout, HOTKEY_SPACE_LAYOUT_ROWS);
        TEST_CHECK([hotkey_inspector_action(&binding_case->actions[0])[@"layout"] isEqualToString:@"columns"], true);
        TEST_CHECK([hotkey_inspector_action(&binding_case->actions[1])[@"layout"] isEqualToString:@"rows"], true);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_focus_policy_config_and_inspector_preserve_optional_fields,
{
    const char json[] = "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":15,\"cases\":["
        "{\"disposition\":\"consume\",\"action\":["
        "{\"type\":\"focus_window\",\"direction\":\"west\",\"robust\":true,"
        "\"boundary\":\"space\",\"on_boundary\":\"wrap\",\"include_floating\":false},"
        "{\"type\":\"focus_window\",\"direction\":\"east\","
        "\"boundary\":\"display\",\"on_boundary\":\"stop\",\"include_floating\":true},"
        "{\"type\":\"focus_window\",\"direction\":\"north\","
        "\"boundary\":\"all_displays\",\"on_boundary\":\"fail\"},"
        "{\"type\":\"focus_window\",\"direction\":\"south\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "focus.jsonc", &model, &error), true);
    if (model) {
        const struct hotkey_action *actions = model->keyboard.bindings[0].cases[0].actions;
        NSDictionary *space = hotkey_inspector_action(&actions[0]);
        NSDictionary *display = hotkey_inspector_action(&actions[1]);
        NSDictionary *all = hotkey_inspector_action(&actions[2]);
        NSDictionary *legacy = hotkey_inspector_action(&actions[3]);
        TEST_CHECK([space[@"boundary"] isEqual:@"space"], true);
        TEST_CHECK([space[@"on_boundary"] isEqual:@"wrap"], true);
        TEST_CHECK([space[@"include_floating"] isEqual:@NO], true);
        TEST_CHECK([display[@"boundary"] isEqual:@"display"], true);
        TEST_CHECK([display[@"on_boundary"] isEqual:@"stop"], true);
        TEST_CHECK([display[@"include_floating"] isEqual:@YES], true);
        TEST_CHECK([all[@"boundary"] isEqual:@"all_displays"], true);
        TEST_CHECK([all[@"on_boundary"] isEqual:@"fail"], true);
        TEST_CHECK(all[@"include_floating"] == nil, true);
        TEST_CHECK(legacy[@"boundary"] == nil, true);
        TEST_CHECK(legacy[@"on_boundary"] == nil, true);
        TEST_CHECK(legacy[@"include_floating"] == nil, true);
        struct hotkey_action changed = actions[0];
        TEST_CHECK(declarative_reload_action_equal(&actions[0], &changed), true);
        changed.data.focus_window.boundary = HOTKEY_FOCUS_BOUNDARY_DISPLAY;
        TEST_CHECK(declarative_reload_action_equal(&actions[0], &changed), false);
        changed = actions[0];
        changed.data.focus_window.on_boundary = HOTKEY_FOCUS_ON_BOUNDARY_FAIL;
        TEST_CHECK(declarative_reload_action_equal(&actions[0], &changed), false);
        changed = actions[0];
        changed.data.focus_window.include_floating = HOTKEY_FOCUS_FLOATING_DEFAULT;
        TEST_CHECK(declarative_reload_action_equal(&actions[0], &changed), false);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_config_parses_and_inspects_palette_binding,
{
    const char json[] = "{\"version\":3,\"keyboard\":{\"enabled\":true,\"bindings\":[{"
        "\"key\":\"space\",\"modifiers\":[\"ctrl\",\"alt\"],\"repeat\":false,\"cases\":[{"
        "\"disposition\":\"consume\",\"action\":{\"type\":\"open_command_palette\"}}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "palette.jsonc", &model, &error), true);
    if (model) {
        const struct hotkey_binding *binding = &model->keyboard.bindings[0];
        const struct hotkey_action *action = &binding->cases[0].actions[0];
        TEST_CHECK(binding->repeat, false);
        TEST_CHECK(action->type, HOTKEY_ACTION_OPEN_COMMAND_PALETTE);
        TEST_CHECK([hotkey_inspector_action(action)[@"type"] isEqual:@"open_command_palette"], true);
        struct hotkey_action copy = *action;
        TEST_CHECK(declarative_reload_action_equal(action, &copy), true);
        declarative_config_destroy(model);
    }
})

TEST_FUNC(hotkey_config_rejects_nonstring_modifiers_embedded_nul_and_loose_hex,
{
    const char *schema_invalid[] = {
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"modifiers\":[1],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"modifiers\":[null],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"modifiers\":[{}],\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":\"0x+10\",\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":\"0x 10\",\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"keycode\":\"0x0x10\",\"cases\":[{\"disposition\":\"consume_only\"}]}]}}",
    };
    for (size_t i = 0; i < array_count(schema_invalid); ++i) {
        struct declarative_config_model *model = NULL;
        struct declarative_error error = {0};
        TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)schema_invalid[i], strlen(schema_invalid[i]),
                                                  "invalid.jsonc", &model, &error), false);
        TEST_CHECK(model == NULL, true);
        TEST_CHECK(error.stage, DECLARATIVE_ERROR_SCHEMA);
        declarative_config_destroy(model);
    }
    const char *nul_invalid[] = {
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume\",\"action\":{\"type\":\"yabai_command\",\"arguments\":[\"space\",\"\\u0000\",\"--balance\"]}}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume\",\"action\":{\"type\":\"restart_service\",\"label\":\"org.yabai\\u0000x\"}}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume\",\"action\":{\"type\":\"focus_mark\",\"mark\":\"work\\u0000x\"}}]}]}}",
        "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"a\",\"cases\":[{\"disposition\":\"consume\",\"action\":{\"type\":\"focus_display_preference\",\"preference\":\"main\\u0000x\"}}]}]}}",
    };
    for (size_t i = 0; i < array_count(nul_invalid); ++i) {
        struct declarative_config_model *model = NULL;
        struct declarative_error error = {0};
        TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)nul_invalid[i], strlen(nul_invalid[i]),
                                                  "nul.jsonc", &model, &error), false);
        TEST_CHECK(model == NULL, true);
        declarative_config_destroy(model);
    }
    // Direct NUL-byte defense inside hotkey_config.m helpers.
    const unichar embedded_nul_chars[] = {'a', 0, 'b'};
    NSString *embedded_nul = [NSString stringWithCharacters:embedded_nul_chars length:3];
    TEST_CHECK(hotkey_string_utf8_no_nul(embedded_nul, NULL, NULL), false);
    TEST_CHECK(hotkey_service_label_valid(embedded_nul), false);
    TEST_CHECK(hotkey_keycode_for_name(embedded_nul), -1);
})

TEST_FUNC(hotkey_config_parses_all_native_action_primitives,
{
    const char json[] =
      "{\"version\":3,\"keyboard\":{\"bindings\":[{\"key\":\"f\",\"cases\":[{"
      "\"disposition\":\"consume\",\"action\":["
      "{\"type\":\"focus_window\",\"direction\":\"west\",\"robust\":true},"
      "{\"type\":\"warp_window\",\"direction\":\"east\"},"
      "{\"type\":\"resize_window\",\"handle\":\"bottom_right\",\"dx\":50,\"dy\":50},"
      "{\"type\":\"change_window_ratio\",\"delta\":0.05},"
      "{\"type\":\"toggle_floating\"},"
      "{\"type\":\"toggle_zoom_fullscreen\"},"
      "{\"type\":\"rotate_space\",\"degrees\":90},"
      "{\"type\":\"set_space_layout\",\"layout\":\"bsp\"},"
      "{\"type\":\"balance_space\"},"
      "{\"type\":\"focus_occupied_space\",\"direction\":\"next\"},"
      "{\"type\":\"close_window\"},"
      "{\"type\":\"close_other_windows\"},"
      "{\"type\":\"cycle_space_layout\"},"
      "{\"type\":\"reload_configuration\"},"
      "{\"type\":\"yabai_command\",\"arguments\":[\"space\",\"--balance\"]},"
      "{\"type\":\"restart_service\",\"label\":\"org.nixos.yabai\"}]}]}]}}";
    struct declarative_config_model *model = NULL;
    struct declarative_error error = {0};
    TEST_CHECK(declarative_config_parse_bytes((const uint8_t *)json, strlen(json), "actions.jsonc", &model, &error), true);
    if (model) {
        TEST_CHECK(model->keyboard.bindings[0].cases[0].action_count, 16U);
        TEST_CHECK(model->keyboard.bindings[0].cases[0].actions[14].type, HOTKEY_ACTION_YABAI_COMMAND);
        TEST_CHECK(model->keyboard.bindings[0].cases[0].actions[14].data.yabai_command.length,
                   sizeof("space\0--balance\0"));
        TEST_CHECK(memcmp(model->keyboard.bindings[0].cases[0].actions[14].data.yabai_command.bytes,
                          "space\0--balance\0", sizeof("space\0--balance\0")), 0);
        TEST_CHECK(model->keyboard.bindings[0].cases[0].actions[15].type, HOTKEY_ACTION_RESTART_SERVICE);
        TEST_CHECK(strcmp(model->keyboard.bindings[0].cases[0].actions[15].data.restart_service.label,
                          "org.nixos.yabai"), 0);
        declarative_config_destroy(model);
    }
})
