// The config loader uses this same layout-aware resolver.
static int hotkey_keycode_for_name(NSString *name);

static const struct hotkey_modifier_name
{
    const char *name;
    uint16_t generic;
    uint16_t side;
} hotkey_modifier_names[] = {
    { "cmd", HOTKEY_MODIFIER_COMMAND, 0 },
    { "left_cmd", HOTKEY_MODIFIER_COMMAND, HOTKEY_MODIFIER_LEFT_COMMAND },
    { "right_cmd", HOTKEY_MODIFIER_COMMAND, HOTKEY_MODIFIER_RIGHT_COMMAND },
    { "ctrl", HOTKEY_MODIFIER_CONTROL, 0 },
    { "left_ctrl", HOTKEY_MODIFIER_CONTROL, HOTKEY_MODIFIER_LEFT_CONTROL },
    { "right_ctrl", HOTKEY_MODIFIER_CONTROL, HOTKEY_MODIFIER_RIGHT_CONTROL },
    { "alt", HOTKEY_MODIFIER_OPTION, 0 },
    { "left_alt", HOTKEY_MODIFIER_OPTION, HOTKEY_MODIFIER_LEFT_OPTION },
    { "right_alt", HOTKEY_MODIFIER_OPTION, HOTKEY_MODIFIER_RIGHT_OPTION },
    { "shift", HOTKEY_MODIFIER_SHIFT, 0 },
    { "left_shift", HOTKEY_MODIFIER_SHIFT, HOTKEY_MODIFIER_LEFT_SHIFT },
    { "right_shift", HOTKEY_MODIFIER_SHIFT, HOTKEY_MODIFIER_RIGHT_SHIFT },
    { "fn", HOTKEY_MODIFIER_FN, 0 },
    { "hyper", HOTKEY_MODIFIER_HYPER_MASK, 0 }
};

static bool hotkey_parse_chord(const char *chord, struct hotkey_keystroke *keystroke)
{
    uint16_t unsided = 0, sided = 0, sides = 0;
    const char *separator;
    while ((separator = strchr(chord, '+'))) {
        size_t length = (size_t)(separator - chord);
        const struct hotkey_modifier_name *modifier = NULL;
        for (size_t i = 0; i < array_count(hotkey_modifier_names); ++i) {
            const struct hotkey_modifier_name *candidate = &hotkey_modifier_names[i];
            if (length == strlen(candidate->name) && !memcmp(chord, candidate->name, length)) {
                modifier = candidate;
                break;
            }
        }
        if (!modifier) return false;
        if (modifier->side) {
            if ((unsided & modifier->generic) || (sides & modifier->side)) return false;
            sided |= modifier->generic;
            sides |= modifier->side;
        } else {
            if ((unsided | sided) & modifier->generic) return false;
            unsided |= modifier->generic;
        }
        chord = separator + 1;
    }
    if (!*chord) return false;
    int keycode;
    if (chord[0] == '0' && (chord[1] == 'x' || chord[1] == 'X')) {
        const char *digit = chord + 2;
        if (!*digit) return false;
        keycode = 0;
        for (; *digit; ++digit) {
            int value;
            if (*digit >= '0' && *digit <= '9') value = *digit - '0';
            else if (*digit >= 'a' && *digit <= 'f') value = *digit - 'a' + 10;
            else if (*digit >= 'A' && *digit <= 'F') value = *digit - 'A' + 10;
            else return false;
            keycode = keycode * 16 + value;
            if (keycode > UINT16_MAX) return false;
        }
    } else {
        if (strpbrk(chord, " \t\r\n\f\v")) return false;
        keycode = hotkey_keycode_for_name([NSString stringWithUTF8String:chord]);
        if (keycode < 0) return false;
    }
    *keystroke = (struct hotkey_keystroke) { (uint16_t)keycode, unsided | sided | sides };
    return true;
}

static NSArray *hotkey_inspector_modifiers(uint16_t modifiers)
{
    uint16_t unsided = modifiers;
    for (size_t i = 0; i < array_count(hotkey_modifier_names); ++i) {
        const struct hotkey_modifier_name *modifier = &hotkey_modifier_names[i];
        if (modifier->side & modifiers) unsided &= ~modifier->generic;
    }
    NSMutableArray *names = [NSMutableArray array];
    for (size_t i = 0; i < array_count(hotkey_modifier_names); ++i) {
        const struct hotkey_modifier_name *modifier = &hotkey_modifier_names[i];
        if (modifier->generic == HOTKEY_MODIFIER_HYPER_MASK) continue;
        if (modifier->side ? (modifier->side & modifiers) : (modifier->generic & unsided)) {
            [names addObject:@(modifier->name)];
        }
    }
    return names;
}

static NSString *hotkey_inspector_disposition(enum hotkey_disposition disposition)
{
    static NSString *const names[] = {
        [HOTKEY_DISPOSITION_CONSUME] = @"consume",
        [HOTKEY_DISPOSITION_CONSUME_ONLY] = @"consume_only",
        [HOTKEY_DISPOSITION_PASS_THROUGH] = @"pass_through",
        [HOTKEY_DISPOSITION_REMAP] = @"remap"
    };
    return names[disposition];
}

static id hotkey_inspector_transition(const struct hotkey_config_model *config, int index)
{
    if (index == HOTKEY_TRANSITION_DEFAULT) return @"default";
    const struct hotkey_input_mode *mode = hotkey_mode_at(config, index);
    return mode ? @(mode->name) : [NSNull null];
}

static NSDictionary *hotkey_inspector_action(const struct hotkey_action *action)
{
    static NSString *const directions[] = {
        [HOTKEY_DIRECTION_WEST] = @"west", [HOTKEY_DIRECTION_SOUTH] = @"south",
        [HOTKEY_DIRECTION_NORTH] = @"north", [HOTKEY_DIRECTION_EAST] = @"east"
    };
    static NSString *const adaptive_directions[] = {
        [HOTKEY_ADAPTIVE_RESIZE_SHRINK] = @"shrink", [HOTKEY_ADAPTIVE_RESIZE_GROW] = @"grow",
        [HOTKEY_ADAPTIVE_RESIZE_WEST] = @"west", [HOTKEY_ADAPTIVE_RESIZE_SOUTH] = @"south",
        [HOTKEY_ADAPTIVE_RESIZE_NORTH] = @"north", [HOTKEY_ADAPTIVE_RESIZE_EAST] = @"east"
    };
    static NSString *const handles[] = {
        [HANDLE_TOP] = @"top", [HANDLE_BOTTOM] = @"bottom", [HANDLE_LEFT] = @"left", [HANDLE_RIGHT] = @"right",
        [HANDLE_TOP | HANDLE_LEFT] = @"top_left", [HANDLE_TOP | HANDLE_RIGHT] = @"top_right",
        [HANDLE_BOTTOM | HANDLE_LEFT] = @"bottom_left", [HANDLE_BOTTOM | HANDLE_RIGHT] = @"bottom_right"
    };
    static NSString *const layouts[] = {
        [HOTKEY_SPACE_LAYOUT_BSP] = @"bsp", [HOTKEY_SPACE_LAYOUT_STACK] = @"stack",
        [HOTKEY_SPACE_LAYOUT_FLOAT] = @"float", [HOTKEY_SPACE_LAYOUT_ACCORDION_HORIZONTAL] = @"accordion_horizontal",
        [HOTKEY_SPACE_LAYOUT_ACCORDION_VERTICAL] = @"accordion_vertical",
        [HOTKEY_SPACE_LAYOUT_COLUMNS] = @"columns", [HOTKEY_SPACE_LAYOUT_ROWS] = @"rows",
        [HOTKEY_SPACE_LAYOUT_SCROLLING] = @"scrolling"
    };
    switch (action->type) {
    case HOTKEY_ACTION_FOCUS_DISPLAY_PREFERENCE: {
        return @{@"type": @"focus_display_preference", @"preference": @(action->data.preference)};
    }
    case HOTKEY_ACTION_FOCUS_MARK:
        return @{@"type": @"focus_mark", @"mark": @(action->data.mark)};
    case HOTKEY_ACTION_FOCUS_WINDOW: {
        NSMutableDictionary *result = [@{@"type": @"focus_window",
            @"direction": directions[action->data.focus_window.direction],
            @"robust": @(action->data.focus_window.robust)} mutableCopy];
        const char *boundary = hotkey_focus_boundary_name(action->data.focus_window.boundary);
        const char *on_boundary = hotkey_focus_on_boundary_name(action->data.focus_window.on_boundary);
        if (boundary) result[@"boundary"] = @(boundary);
        if (on_boundary) result[@"on_boundary"] = @(on_boundary);
        if (action->data.focus_window.include_floating != HOTKEY_FOCUS_FLOATING_DEFAULT) {
            result[@"include_floating"] = @((BOOL)(action->data.focus_window.include_floating == HOTKEY_FOCUS_FLOATING_INCLUDE));
        }
        return [result autorelease];
    }
    case HOTKEY_ACTION_WARP_WINDOW:
        return @{@"type": @"warp_window", @"direction": directions[action->data.warp_window.direction]};
    case HOTKEY_ACTION_RESIZE_WINDOW:
        return @{@"type": @"resize_window", @"handle": handles[action->data.resize_window.handle],
                 @"dx": @(action->data.resize_window.dx), @"dy": @(action->data.resize_window.dy)};
    case HOTKEY_ACTION_CHANGE_WINDOW_RATIO:
        return @{@"type": @"change_window_ratio", @"delta": @(action->data.change_window_ratio.delta)};
    case HOTKEY_ACTION_ADAPTIVE_RESIZE:
        return @{@"type": @"adaptive_resize", @"direction": adaptive_directions[action->data.adaptive_resize.direction]};
    case HOTKEY_ACTION_TOGGLE_FLOATING: return @{@"type": @"toggle_floating"};
    case HOTKEY_ACTION_TOGGLE_ZOOM_FULLSCREEN: return @{@"type": @"toggle_zoom_fullscreen"};
    case HOTKEY_ACTION_ROTATE_SPACE:
        return @{@"type": @"rotate_space", @"degrees": @(action->data.rotate_space.degrees)};
    case HOTKEY_ACTION_SET_SPACE_LAYOUT:
        return @{@"type": @"set_space_layout", @"layout": layouts[action->data.set_space_layout.layout]};
    case HOTKEY_ACTION_BALANCE_SPACE: return @{@"type": @"balance_space"};
    case HOTKEY_ACTION_FOCUS_RECENT_SPACE:
        return @{@"type": @"focus_recent_space"};
    case HOTKEY_ACTION_FOCUS_SPACE:
        return @{@"type": @"focus_space", @"index": @(action->data.space.index)};
    case HOTKEY_ACTION_FOCUS_OCCUPIED_SPACE:
        return @{@"type": @"focus_occupied_space", @"direction":
                 action->data.occupied_space.direction == HOTKEY_OCCUPIED_SPACE_PREVIOUS ? @"previous" : @"next"};
    case HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE:
        return @{@"type": @"move_window_to_space", @"index": @(action->data.space.index),
                 @"follow": action->data.space.follow == HOTKEY_FOLLOW_ALWAYS ? @"always" :
                            action->data.space.follow == HOTKEY_FOLLOW_IF_VISIBLE ? @"if_visible" : @"never"};
    case HOTKEY_ACTION_CLOSE_WINDOW: return @{@"type": @"close_window"};
    case HOTKEY_ACTION_CLOSE_OTHER_WINDOWS: return @{@"type": @"close_other_windows"};
    case HOTKEY_ACTION_CYCLE_SPACE_LAYOUT: return @{@"type": @"cycle_space_layout"};
    case HOTKEY_ACTION_RELOAD_CONFIGURATION: return @{@"type": @"reload_configuration"};
    case HOTKEY_ACTION_OPEN_COMMAND_PALETTE: return @{@"type": @"open_command_palette"};
    case HOTKEY_ACTION_RESTART_SERVICE:
        return @{@"type": @"restart_service", @"label": @(action->data.restart_service.label)};
    case HOTKEY_ACTION_YABAI_COMMAND: {
        NSMutableArray *arguments = [NSMutableArray array];
        const char *argument = action->data.yabai_command.bytes;
        const char *end = argument + action->data.yabai_command.length;
        while (argument < end && *argument) {
            [arguments addObject:@(argument)];
            argument += strlen(argument) + 1;
        }
        return @{@"type": @"yabai_command", @"arguments": arguments};
    }
    case HOTKEY_ACTION_SYNTHESIZE_KEY:
        return @{@"type": @"synthesize_key", @"keycode": @(action->data.synthesize_key.keycode),
                 @"modifiers": hotkey_inspector_modifiers(action->data.synthesize_key.modifiers)};
    case HOTKEY_ACTION_APPLICATION: {
        const char *type = hotkey_application_action_name(action->data.application.action);
        if (type) return @{@"type": @(type), @"bundle_id": @(action->data.application.bundle_id)};
        break;
    }
    }
    return @{@"type": @"unknown"};
}

static NSArray *hotkey_inspector_actions(const struct hotkey_action *actions, size_t count)
{
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:count];
    for (size_t i = 0; i < count; ++i) [items addObject:hotkey_inspector_action(&actions[i])];
    return items;
}

static NSArray *hotkey_inspector_cases(const struct hotkey_config_model *config,
                                       const struct hotkey_binding *binding)
{
    NSMutableArray *cases = [NSMutableArray arrayWithCapacity:binding->case_count];
    for (size_t i = 0; i < binding->case_count; ++i) {
        const struct hotkey_binding_case *item = &binding->cases[i];
        NSMutableDictionary *application = [NSMutableDictionary dictionary];
        if (item->application.bundle_id) application[@"bundle_id"] = @(item->application.bundle_id);
        if (item->application.name) application[@"name"] = @(item->application.name);
        NSMutableDictionary *window = [NSMutableDictionary dictionary];
        if (item->window.title) window[@"title"] = @(item->window.title);
        if (item->window.title_prefix) window[@"title_prefix"] = @(item->window.title_prefix);
        [cases addObject:@{@"application": application, @"window": window,
                           @"disposition": hotkey_inspector_disposition(item->disposition),
                           @"actions": hotkey_inspector_actions(item->actions, item->action_count),
                           @"transition": hotkey_inspector_transition(config, item->transition_mode)}];
    }
    return cases;
}

static NSMutableDictionary *hotkey_inspector_mode(const struct hotkey_config_model *config,
                                                  const struct hotkey_input_mode *mode)
{
    return [@{@"enabled": @(hotkey_config_enabled(config)), @"mode": mode ? @(mode->name) : @"default",
              @"capture_unbound": @(mode && mode->capture_unbound),
              @"timeout_ms": @(mode ? mode->timeout_ms : 0)} mutableCopy];
}

struct hotkey_keymap_stamp
{
    uint64_t config_generation;
    uint64_t mode_transition_generation;
};

// Build a detached model before publication can retire the inspected keymap.
static NSDictionary *hotkey_inspector_copy_list(struct hotkey_keymap_stamp *stamp)
{
    pthread_mutex_lock(&hotkey_manager.inspection_lock);
    pthread_mutex_lock(&hotkey_manager.lock);
    const struct hotkey_config_model *config = hotkey_manager.config;
    const struct hotkey_input_mode *mode = hotkey_mode_at(config, hotkey_manager.active_mode);
    if (stamp) {
        *stamp = (struct hotkey_keymap_stamp) { hotkey_manager.config_generation, hotkey_manager.mode_transition_generation };
    }
    pthread_mutex_unlock(&hotkey_manager.lock);

    NSMutableDictionary *model = hotkey_inspector_mode(config, mode);
    const struct hotkey_binding *bindings = mode ? mode->bindings : config ? config->bindings : NULL;
    size_t count = mode ? mode->binding_count : config ? config->binding_count : 0;
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:count];
    for (size_t i = 0; i < count; ++i) {
        const struct hotkey_binding *binding = &bindings[i];
        [items addObject:@{@"keycode": @(binding->keystroke.keycode),
                           @"modifiers": hotkey_inspector_modifiers(binding->keystroke.modifiers),
                           @"repeat": @(binding->repeat), @"cases": hotkey_inspector_cases(config, binding)}];
    }
    model[@"bindings"] = items;
    pthread_mutex_unlock(&hotkey_manager.inspection_lock);
    return model;
}

static NSDictionary *hotkey_inspector_copy_explanation(struct hotkey_keystroke keystroke)
{
    static NSString *const reasons[] = {
        [HOTKEY_CASE_NOT_REACHED] = @"not_reached",
        [HOTKEY_CASE_MATCHED] = @"matched",
        [HOTKEY_CASE_BUNDLE_ID_MISMATCH] = @"bundle_id_mismatch",
        [HOTKEY_CASE_APPLICATION_NAME_MISMATCH] = @"application_name_mismatch",
        [HOTKEY_CASE_WINDOW_TITLE_UNAVAILABLE] = @"window_title_unavailable",
        [HOTKEY_CASE_TITLE_MISMATCH] = @"title_mismatch",
        [HOTKEY_CASE_TITLE_PREFIX_MISMATCH] = @"title_prefix_mismatch"
    };
    struct hotkey_match_result match;
    struct hotkey_match_trace trace;
    char bundle_id[sizeof(hotkey_manager.front_bundle_id)];
    char name[sizeof(hotkey_manager.front_name)];
    char title[sizeof(hotkey_manager.front_window_title)];
    pthread_mutex_lock(&hotkey_manager.inspection_lock);
    pthread_mutex_lock(&hotkey_manager.lock);
    const struct hotkey_config_model *config = hotkey_manager.config;
    int index = hotkey_manager.active_mode;
    memcpy(bundle_id, hotkey_manager.front_bundle_id, sizeof(bundle_id));
    memcpy(name, hotkey_manager.front_name, sizeof(name));
    memcpy(title, hotkey_manager.front_window_title, sizeof(title));
    pthread_mutex_unlock(&hotkey_manager.lock);

    const struct hotkey_input_mode *mode = hotkey_mode_at(config, index);
    bool matched = hotkey_match(config, index, keystroke.keycode, keystroke.modifiers,
                                bundle_id[0] ? bundle_id : NULL, name[0] ? name : NULL,
                                title[0] ? title : NULL, &match, &trace);
    NSMutableDictionary *model = hotkey_inspector_mode(config, mode);
    NSMutableArray *case_reasons = [NSMutableArray array];
    if (trace.binding) {
        for (size_t i = 0; i < trace.binding->case_count; ++i) {
            [case_reasons addObject:reasons[trace.case_reasons[i]]];
        }
    }
    model[@"keycode"] = @(keystroke.keycode);
    model[@"modifiers"] = hotkey_inspector_modifiers(keystroke.modifiers);
    model[@"matched"] = @(matched);
    model[@"outcome"] = !hotkey_config_enabled(config) ? @"disabled" : matched ? @"matched"
                      : trace.binding ? @"no_matching_case" : @"unbound";
    model[@"binding_index"] = trace.binding ? @(trace.binding_index) : [NSNull null];
    model[@"case_index"] = matched ? @(trace.case_index) : [NSNull null];
    model[@"case_reasons"] = case_reasons;
    model[@"implicit_fn_fallback"] = @(trace.implicit_fn_fallback);
    model[@"disposition"] = matched ? (id)hotkey_inspector_disposition(match.disposition) : [NSNull null];
    model[@"delivery"] = hotkey_match_passes_event(&match) ? @"passed_through" : @"consumed";
    model[@"repeat"] = trace.binding ? @(trace.binding->repeat) : [NSNull null];
    model[@"actions"] = hotkey_inspector_actions(match.actions, match.action_count);
    model[@"transition"] = hotkey_inspector_transition(config, match.transition_mode);
    pthread_mutex_unlock(&hotkey_manager.inspection_lock);
    return model;
}

static bool hotkey_inspector_write_json(FILE *response, NSDictionary *model)
{
    NSData *json = [NSJSONSerialization dataWithJSONObject:model options:NSJSONWritingSortedKeys error:NULL];
    size_t length = [json length];
    return length && length < DAEMON_RESPONSE_MAX_BYTES &&
           fwrite([json bytes], 1, length, response) == length && fputc('\n', response) != EOF;
}

bool hotkey_manager_list(FILE *response)
{
    @autoreleasepool {
        NSDictionary *model = hotkey_inspector_copy_list(NULL);
        bool result = hotkey_inspector_write_json(response, model);
        [model release];
        return result;
    }
}

enum hotkey_explain_result hotkey_manager_explain(FILE *response, const char *chord)
{
    @autoreleasepool {
        struct hotkey_keystroke keystroke;
        if (!hotkey_parse_chord(chord, &keystroke)) return HOTKEY_EXPLAIN_INVALID_CHORD;
        NSDictionary *model = hotkey_inspector_copy_explanation(keystroke);
        bool result = hotkey_inspector_write_json(response, model);
        [model release];
        return result ? HOTKEY_EXPLAIN_OK : HOTKEY_EXPLAIN_OUTPUT_ERROR;
    }
}
