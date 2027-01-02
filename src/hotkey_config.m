// Included by declarative_config.m to share its validated model builder.
static bool hotkey_dictionary_has_only_keys(struct model_builder *b, NSDictionary *dictionary,
                                            const char *const *keys, size_t key_count, const char *path)
{
    for (NSString *key in dictionary) {
        bool known = false;
        for (size_t i = 0; i < key_count; ++i) {
            if ([key isEqualToString:@(keys[i])]) { known = true; break; }
        }
        if (!known) {
            char unknown[256];
            json_path_format(unknown, sizeof(unknown), "%s.<unknown>", path);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, unknown, "unknown keyboard field");
        }
    }
    return true;
}

static int hotkey_ansi_keycode_for_character(UniChar character)
{
    switch (character) {
    case 'a': return kVK_ANSI_A; case 'b': return kVK_ANSI_B; case 'c': return kVK_ANSI_C;
    case 'd': return kVK_ANSI_D; case 'e': return kVK_ANSI_E; case 'f': return kVK_ANSI_F;
    case 'g': return kVK_ANSI_G; case 'h': return kVK_ANSI_H; case 'i': return kVK_ANSI_I;
    case 'j': return kVK_ANSI_J; case 'k': return kVK_ANSI_K; case 'l': return kVK_ANSI_L;
    case 'm': return kVK_ANSI_M; case 'n': return kVK_ANSI_N; case 'o': return kVK_ANSI_O;
    case 'p': return kVK_ANSI_P; case 'q': return kVK_ANSI_Q; case 'r': return kVK_ANSI_R;
    case 's': return kVK_ANSI_S; case 't': return kVK_ANSI_T; case 'u': return kVK_ANSI_U;
    case 'v': return kVK_ANSI_V; case 'w': return kVK_ANSI_W; case 'x': return kVK_ANSI_X;
    case 'y': return kVK_ANSI_Y; case 'z': return kVK_ANSI_Z;
    case '0': return kVK_ANSI_0; case '1': return kVK_ANSI_1; case '2': return kVK_ANSI_2;
    case '3': return kVK_ANSI_3; case '4': return kVK_ANSI_4; case '5': return kVK_ANSI_5;
    case '6': return kVK_ANSI_6; case '7': return kVK_ANSI_7; case '8': return kVK_ANSI_8;
    case '9': return kVK_ANSI_9; case '-': return kVK_ANSI_Minus; case '=': return kVK_ANSI_Equal;
    case '[': return kVK_ANSI_LeftBracket; case ']': return kVK_ANSI_RightBracket;
    case ';': return kVK_ANSI_Semicolon; case '\'': return kVK_ANSI_Quote;
    case '\\': return kVK_ANSI_Backslash; case ',': return kVK_ANSI_Comma;
    case '.': return kVK_ANSI_Period; case '/': return kVK_ANSI_Slash;
    case '`': return kVK_ANSI_Grave;
    default: return -1;
    }
}

static bool hotkey_string_utf8_no_nul(id value, const char **out_text, size_t *out_length)
{
    if (![value isKindOfClass:[NSString class]]) return false;
    const char *text = [value UTF8String];
    size_t expected = [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    size_t length = text ? strlen(text) : 0;
    if (!text || length != expected) return false;
    if (out_text) *out_text = text;
    if (out_length) *out_length = length;
    return true;
}

#ifdef TESTS
static int (*hotkey_test_layout_keycode_for_character)(UniChar);
void hotkey_keyboard_layout_cache_initialize(void) {}
void hotkey_keyboard_layout_cache_shutdown(void) {}
#else
static pthread_mutex_t hotkey_layout_cache_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    uint8_t *bytes;
    size_t size;
    UInt32 keyboard_type;
    bool populated;
    bool observing;
} hotkey_layout_cache;

static void hotkey_keyboard_layout_cache_refresh_on_main(void)
{
    if (pthread_main_np() == 0) return;
    TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
    uint8_t *copy = NULL;
    size_t size = 0;
    UInt32 keyboard_type = (UInt32)LMGetKbdType();
    if (source) {
        CFDataRef data = TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData);
        if (data && CFGetTypeID(data) == CFDataGetTypeID()) {
            CFIndex length = CFDataGetLength(data);
            if (length >= (CFIndex)sizeof(UCKeyboardLayout)) {
                copy = malloc((size_t)length);
                if (copy) {
                    memcpy(copy, CFDataGetBytePtr(data), (size_t)length);
                    size = (size_t)length;
                }
            }
        }
        CFRelease(source);
    }
    pthread_mutex_lock(&hotkey_layout_cache_lock);
    free(hotkey_layout_cache.bytes);
    hotkey_layout_cache.bytes = copy;
    hotkey_layout_cache.size = size;
    hotkey_layout_cache.keyboard_type = keyboard_type;
    hotkey_layout_cache.populated = true;
    pthread_mutex_unlock(&hotkey_layout_cache_lock);
}

static void hotkey_keyboard_layout_changed_callback(CFNotificationCenterRef center, void *observer,
                                                    CFNotificationName name, const void *object,
                                                    CFDictionaryRef user_info)
{
    (void) center; (void) observer; (void) name; (void) object; (void) user_info;
    hotkey_keyboard_layout_cache_refresh_on_main();
}

void hotkey_keyboard_layout_cache_initialize(void)
{
    if (pthread_main_np() == 0) return;
    hotkey_keyboard_layout_cache_refresh_on_main();
    pthread_mutex_lock(&hotkey_layout_cache_lock);
    bool should_observe = !hotkey_layout_cache.observing;
    hotkey_layout_cache.observing = true;
    pthread_mutex_unlock(&hotkey_layout_cache_lock);
    if (should_observe) {
        CFNotificationCenterAddObserver(CFNotificationCenterGetDistributedCenter(),
                                        &hotkey_layout_cache,
                                        hotkey_keyboard_layout_changed_callback,
                                        kTISNotifySelectedKeyboardInputSourceChanged,
                                        NULL,
                                        CFNotificationSuspensionBehaviorDeliverImmediately);
    }
}

void hotkey_keyboard_layout_cache_shutdown(void)
{
    pthread_mutex_lock(&hotkey_layout_cache_lock);
    bool was_observing = hotkey_layout_cache.observing;
    hotkey_layout_cache.observing = false;
    free(hotkey_layout_cache.bytes);
    hotkey_layout_cache.bytes = NULL;
    hotkey_layout_cache.size = 0;
    hotkey_layout_cache.keyboard_type = 0;
    hotkey_layout_cache.populated = false;
    pthread_mutex_unlock(&hotkey_layout_cache_lock);
    if (was_observing) {
        CFNotificationCenterRemoveObserver(CFNotificationCenterGetDistributedCenter(),
                                           &hotkey_layout_cache,
                                           kTISNotifySelectedKeyboardInputSourceChanged,
                                           NULL);
    }
}
#endif

static int hotkey_layout_keycode_for_character(UniChar character)
{
#ifdef TESTS
    return hotkey_test_layout_keycode_for_character
         ? hotkey_test_layout_keycode_for_character(character) : -1;
#else
    pthread_mutex_lock(&hotkey_layout_cache_lock);
    bool needs_init = !hotkey_layout_cache.populated && pthread_main_np() != 0;
    pthread_mutex_unlock(&hotkey_layout_cache_lock);
    if (needs_init) hotkey_keyboard_layout_cache_refresh_on_main();

    int result = -1;
    pthread_mutex_lock(&hotkey_layout_cache_lock);
    if (hotkey_layout_cache.bytes && hotkey_layout_cache.size >= sizeof(UCKeyboardLayout)) {
        const UCKeyboardLayout *layout = (const UCKeyboardLayout *)hotkey_layout_cache.bytes;
        UInt32 keyboard_type = hotkey_layout_cache.keyboard_type;
        for (UInt16 keycode = 0; keycode < 128; ++keycode) {
            UInt32 dead_key_state = 0;
            UniChar output[4] = {0};
            UniCharCount output_count = 0;
            OSStatus status = UCKeyTranslate(layout, keycode, kUCKeyActionDown, 0,
                                             keyboard_type, kUCKeyTranslateNoDeadKeysBit,
                                             &dead_key_state, sizeof(output) / sizeof(*output),
                                             &output_count, output);
            if (status == noErr && output_count == 1 && output[0] == character) {
                result = keycode;
                break;
            }
        }
    }
    pthread_mutex_unlock(&hotkey_layout_cache_lock);
    return result;
#endif
}

static int hotkey_keycode_for_name(NSString *name)
{
    if (!hotkey_string_utf8_no_nul(name, NULL, NULL)) return -1;
    NSString *key = [name lowercaseString];
    static const struct { __unsafe_unretained NSString *name; int keycode; } named[] = {
        {@"space", kVK_Space}, {@"return", kVK_Return}, {@"enter", kVK_Return},
        {@"tab", kVK_Tab}, {@"escape", kVK_Escape}, {@"backspace", kVK_Delete},
        {@"delete", kVK_ForwardDelete}, {@"left", kVK_LeftArrow}, {@"right", kVK_RightArrow},
        {@"up", kVK_UpArrow}, {@"down", kVK_DownArrow}, {@"home", kVK_Home},
        {@"end", kVK_End}, {@"page_up", kVK_PageUp}, {@"page_down", kVK_PageDown},
        {@"f1", kVK_F1}, {@"f2", kVK_F2}, {@"f3", kVK_F3}, {@"f4", kVK_F4},
        {@"f5", kVK_F5}, {@"f6", kVK_F6}, {@"f7", kVK_F7}, {@"f8", kVK_F8},
        {@"f9", kVK_F9}, {@"f10", kVK_F10}, {@"f11", kVK_F11}, {@"f12", kVK_F12},
        {@"f13", kVK_F13}, {@"f14", kVK_F14}, {@"f15", kVK_F15}, {@"f16", kVK_F16},
        {@"f17", kVK_F17}, {@"f18", kVK_F18}, {@"f19", kVK_F19}, {@"f20", kVK_F20},
        {@"keypad_0", kVK_ANSI_Keypad0}, {@"keypad_1", kVK_ANSI_Keypad1},
        {@"keypad_2", kVK_ANSI_Keypad2}, {@"keypad_3", kVK_ANSI_Keypad3},
        {@"keypad_4", kVK_ANSI_Keypad4}, {@"keypad_5", kVK_ANSI_Keypad5},
        {@"keypad_6", kVK_ANSI_Keypad6}, {@"keypad_7", kVK_ANSI_Keypad7},
        {@"keypad_8", kVK_ANSI_Keypad8}, {@"keypad_9", kVK_ANSI_Keypad9},
        {@"keypad_decimal", kVK_ANSI_KeypadDecimal}, {@"keypad_multiply", kVK_ANSI_KeypadMultiply},
        {@"keypad_plus", kVK_ANSI_KeypadPlus}, {@"keypad_clear", kVK_ANSI_KeypadClear},
        {@"keypad_divide", kVK_ANSI_KeypadDivide}, {@"keypad_enter", kVK_ANSI_KeypadEnter},
        {@"keypad_minus", kVK_ANSI_KeypadMinus}, {@"keypad_equals", kVK_ANSI_KeypadEquals}
    };
    for (size_t i = 0; i < sizeof(named) / sizeof(*named); ++i) {
        if ([key isEqualToString:named[i].name]) return named[i].keycode;
    }
    if ([key length] != 1) return -1;
    UniChar character = [key characterAtIndex:0];
    int layout_keycode = hotkey_layout_keycode_for_character(character);
    return layout_keycode >= 0 ? layout_keycode : hotkey_ansi_keycode_for_character(character);
}

static bool convert_hotkey_keycode(struct model_builder *b, NSDictionary *dictionary, const char *path,
                                   struct hotkey_keystroke *out, bool allow_sided_modifiers)
{
    id key = dictionary[@"key"];
    id raw = dictionary[@"keycode"];
    if (!!key == !!raw) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path,
                                              "exactly one of key or keycode is required");
    int keycode = -1;
    char value_path[256];
    if (key) {
        json_path_format(value_path, sizeof(value_path), "%s.key", path);
        keycode = hotkey_keycode_for_name(key);
        if (keycode < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "unknown keyboard key");
    } else if ([raw isKindOfClass:[NSString class]]) {
        json_path_format(value_path, sizeof(value_path), "%s.keycode", path);
        const char *text = NULL;
        size_t text_len = 0;
        if (!hotkey_string_utf8_no_nul(raw, &text, &text_len) ||
            text_len < 3 || text[0] != '0' || (text[1] != 'x' && text[1] != 'X'))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "keycode must be an integer or 0x-prefixed string");
        int parsed = 0;
        for (size_t i = 2; i < text_len; ++i) {
            char ch = text[i];
            int digit;
            if (ch >= '0' && ch <= '9') digit = ch - '0';
            else if (ch >= 'a' && ch <= 'f') digit = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') digit = ch - 'A' + 10;
            else return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "invalid hardware keycode");
            parsed = parsed * 16 + digit;
            if (parsed > UINT16_MAX)
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "invalid hardware keycode");
        }
        keycode = parsed;
    } else {
        json_path_format(value_path, sizeof(value_path), "%s.keycode", path);
        if (!declarative_number_to_int(raw, 0, UINT16_MAX, &keycode))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "invalid hardware keycode");
    }
    out->keycode = (uint16_t)keycode;

    id modifiers = dictionary[@"modifiers"];
    if (!modifiers) return true;
    json_path_format(value_path, sizeof(value_path), "%s.modifiers", path);
    if (![modifiers isKindOfClass:[NSArray class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, value_path, "modifiers must be an array");
    for (size_t i = 0; i < [modifiers count]; ++i) {
        id modifier = modifiers[i];
        if (![modifier isKindOfClass:[NSString class]]) {
            char item[256]; json_path_format(item, sizeof(item), "%s[%zu]", value_path, i);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, item, "keyboard modifier must be a string");
        }
        uint16_t flag = 0;
        bool sided = false;
        if ([modifier isEqualToString:@"cmd"]) flag = HOTKEY_MODIFIER_COMMAND;
        else if ([modifier isEqualToString:@"ctrl"]) flag = HOTKEY_MODIFIER_CONTROL;
        else if ([modifier isEqualToString:@"alt"]) flag = HOTKEY_MODIFIER_OPTION;
        else if ([modifier isEqualToString:@"shift"]) flag = HOTKEY_MODIFIER_SHIFT;
        else if ([modifier isEqualToString:@"fn"]) flag = HOTKEY_MODIFIER_FN;
        else if ([modifier isEqualToString:@"hyper"]) flag = HOTKEY_MODIFIER_HYPER_MASK;
        else if ([modifier isEqualToString:@"left_cmd"]) {
            flag = HOTKEY_MODIFIER_COMMAND | HOTKEY_MODIFIER_LEFT_COMMAND; sided = true;
        } else if ([modifier isEqualToString:@"right_cmd"]) {
            flag = HOTKEY_MODIFIER_COMMAND | HOTKEY_MODIFIER_RIGHT_COMMAND; sided = true;
        } else if ([modifier isEqualToString:@"left_ctrl"]) {
            flag = HOTKEY_MODIFIER_CONTROL | HOTKEY_MODIFIER_LEFT_CONTROL; sided = true;
        } else if ([modifier isEqualToString:@"right_ctrl"]) {
            flag = HOTKEY_MODIFIER_CONTROL | HOTKEY_MODIFIER_RIGHT_CONTROL; sided = true;
        } else if ([modifier isEqualToString:@"left_alt"]) {
            flag = HOTKEY_MODIFIER_OPTION | HOTKEY_MODIFIER_LEFT_OPTION; sided = true;
        } else if ([modifier isEqualToString:@"right_alt"]) {
            flag = HOTKEY_MODIFIER_OPTION | HOTKEY_MODIFIER_RIGHT_OPTION; sided = true;
        } else if ([modifier isEqualToString:@"left_shift"]) {
            flag = HOTKEY_MODIFIER_SHIFT | HOTKEY_MODIFIER_LEFT_SHIFT; sided = true;
        } else if ([modifier isEqualToString:@"right_shift"]) {
            flag = HOTKEY_MODIFIER_SHIFT | HOTKEY_MODIFIER_RIGHT_SHIFT; sided = true;
        } else {
            char item[256]; json_path_format(item, sizeof(item), "%s[%zu]", value_path, i);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, item, "unknown keyboard modifier");
        }
        char item[256]; json_path_format(item, sizeof(item), "%s[%zu]", value_path, i);
        if (sided && !allow_sided_modifiers)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, item, "synthetic keys do not support sided modifiers");
        if (out->modifiers & flag)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, item, "duplicate or overlapping keyboard modifier");
        out->modifiers |= flag;
    }
    return true;
}

static int hotkey_direction_value(id value)
{
    static const char *values[] = {"west", "south", "north", "east"};
    return enum_value(value, values, sizeof(values) / sizeof(*values));
}

static bool hotkey_service_label_valid(NSString *label)
{
    const char *value = NULL;
    size_t length = 0;
    if (!hotkey_string_utf8_no_nul(label, &value, &length) ||
        !length || length > HOTKEY_MAX_SERVICE_LABEL_BYTES) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)value[i];
        if (!(isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
    }
    return true;
}

static bool hotkey_copy_action_bundle_id(id value, char out[HOTKEY_MAX_BUNDLE_ID_BYTES + 1])
{
    if (![value isKindOfClass:[NSString class]]) return false;
    const char *text = [value UTF8String];
    size_t length = text ? strlen(text) : 0;
    if (!length || length > HOTKEY_MAX_BUNDLE_ID_BYTES ||
        length != [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) return false;

    bool has_alphanumeric = false;
    for (size_t i = 0; i < length; ++i) {
        char c = text[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            has_alphanumeric = true;
        } else if (c != '.' && c != '-') {
            return false;
        }
    }
    if (!has_alphanumeric) return false;
    memcpy(out, text, length + 1);
    return true;
}

static bool convert_hotkey_action(struct model_builder *b, id object, struct hotkey_action *out, const char *base)
{
    if (![object isKindOfClass:[NSDictionary class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "action must be an object");
    NSDictionary *action = object;
    id type = action[@"type"];
    char path[256]; json_path_format(path, sizeof(path), "%s.type", base);
    if (![type isKindOfClass:[NSString class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "missing or invalid action type");

    const char *common_keys[] = {"type"};
    if ([type isEqualToString:@"focus_display_preference"]) {
        const char *keys[] = {"type", "preference"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        const char *pref_text = NULL;
        if (!hotkey_string_utf8_no_nul(action[@"preference"], &pref_text, NULL) || !window_mark_valid(pref_text))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "invalid display preference");
        out->type = HOTKEY_ACTION_FOCUS_DISPLAY_PREFERENCE;
        strcpy(out->data.preference, pref_text);
    } else if ([type isEqualToString:@"focus_mark"]) {
        const char *keys[] = {"type", "mark"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        const char *mark_text = NULL;
        if (!hotkey_string_utf8_no_nul(action[@"mark"], &mark_text, NULL) || !window_mark_valid(mark_text))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "invalid window mark");
        out->type = HOTKEY_ACTION_FOCUS_MARK;
        strcpy(out->data.mark, mark_text);
    } else if ([type isEqualToString:@"focus_window"]) {
        const char *keys[] = {"type", "direction", "robust", "boundary", "on_boundary", "include_floating"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, array_count(keys), base)) return false;
        json_path_format(path, sizeof(path), "%s.direction", base);
        int direction = hotkey_direction_value(action[@"direction"]);
        if (direction < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid focus direction");
        out->type = HOTKEY_ACTION_FOCUS_WINDOW;
        out->data.focus_window.direction = direction;
        id robust = action[@"robust"];
        if (robust && CFGetTypeID((CFTypeRef)robust) != CFBooleanGetTypeID()) {
            json_path_format(path, sizeof(path), "%s.robust", base);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "robust must be boolean");
        }
        out->data.focus_window.robust = robust ? [robust boolValue] : false;
        id boundary = action[@"boundary"];
        if (boundary) {
            for (enum hotkey_focus_boundary value = HOTKEY_FOCUS_BOUNDARY_SPACE;
                 value <= HOTKEY_FOCUS_BOUNDARY_ALL_DISPLAYS; ++value) {
                if ([boundary isEqual:@(hotkey_focus_boundary_name(value))]) out->data.focus_window.boundary = value;
            }
            if (!out->data.focus_window.boundary) {
                json_path_format(path, sizeof(path), "%s.boundary", base);
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "boundary must be space, display, or all_displays");
            }
        }
        id on_boundary = action[@"on_boundary"];
        if (on_boundary) {
            for (enum hotkey_focus_on_boundary value = HOTKEY_FOCUS_ON_BOUNDARY_STOP;
                 value <= HOTKEY_FOCUS_ON_BOUNDARY_WRAP; ++value) {
                if ([on_boundary isEqual:@(hotkey_focus_on_boundary_name(value))]) out->data.focus_window.on_boundary = value;
            }
            if (!out->data.focus_window.on_boundary) {
                json_path_format(path, sizeof(path), "%s.on_boundary", base);
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "on_boundary must be stop, fail, or wrap");
            }
        }
        id include_floating = action[@"include_floating"];
        if (include_floating) {
            if (CFGetTypeID((CFTypeRef)include_floating) != CFBooleanGetTypeID()) {
                json_path_format(path, sizeof(path), "%s.include_floating", base);
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "include_floating must be boolean");
            }
            out->data.focus_window.include_floating = [include_floating boolValue]
                ? HOTKEY_FOCUS_FLOATING_INCLUDE : HOTKEY_FOCUS_FLOATING_EXCLUDE;
        }
    } else if ([type isEqualToString:@"warp_window"]) {
        const char *keys[] = {"type", "direction"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        json_path_format(path, sizeof(path), "%s.direction", base);
        int direction = hotkey_direction_value(action[@"direction"]);
        if (direction < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid warp direction");
        out->type = HOTKEY_ACTION_WARP_WINDOW;
        out->data.warp_window.direction = direction;
    } else if ([type isEqualToString:@"resize_window"]) {
        const char *keys[] = {"type", "handle", "dx", "dy"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 4, base)) return false;
        static const struct enum_mapping handles[] = {
            {"top", HANDLE_TOP}, {"bottom", HANDLE_BOTTOM}, {"left", HANDLE_LEFT}, {"right", HANDLE_RIGHT},
            {"top_left", HANDLE_TOP | HANDLE_LEFT}, {"top_right", HANDLE_TOP | HANDLE_RIGHT},
            {"bottom_left", HANDLE_BOTTOM | HANDLE_LEFT}, {"bottom_right", HANDLE_BOTTOM | HANDLE_RIGHT}
        };
        json_path_format(path, sizeof(path), "%s.handle", base);
        int handle = enum_mapped_value(action[@"handle"], handles, sizeof(handles) / sizeof(*handles));
        if (handle < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid resize handle");
        float dx, dy;
        json_path_format(path, sizeof(path), "%s.dx", base);
        if (!declarative_number_to_float(action[@"dx"], true, &dx) || fabsf(dx) > 10000.0f)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid resize delta");
        json_path_format(path, sizeof(path), "%s.dy", base);
        if (!declarative_number_to_float(action[@"dy"], true, &dy) || fabsf(dy) > 10000.0f)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid resize delta");
        out->type = HOTKEY_ACTION_RESIZE_WINDOW;
        out->data.resize_window.handle = (uint8_t)handle;
        out->data.resize_window.dx = dx;
        out->data.resize_window.dy = dy;
    } else if ([type isEqualToString:@"change_window_ratio"]) {
        const char *keys[] = {"type", "delta"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        float delta;
        json_path_format(path, sizeof(path), "%s.delta", base);
        if (!declarative_number_to_float(action[@"delta"], false, &delta) || fabsf(delta) > 1.0f)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid ratio delta");
        out->type = HOTKEY_ACTION_CHANGE_WINDOW_RATIO;
        out->data.change_window_ratio.delta = delta;
    } else if ([type isEqualToString:@"adaptive_resize"]) {
        const char *keys[] = {"type", "direction"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        static const char *values[] = {"shrink", "grow", "west", "south", "north", "east"};
        json_path_format(path, sizeof(path), "%s.direction", base);
        int direction = enum_value(action[@"direction"], values, sizeof(values) / sizeof(*values));
        if (direction < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid adaptive resize direction");
        out->type = HOTKEY_ACTION_ADAPTIVE_RESIZE;
        out->data.adaptive_resize.direction = direction;
    } else if ([type isEqualToString:@"toggle_floating"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_TOGGLE_FLOATING;
    } else if ([type isEqualToString:@"toggle_zoom_fullscreen"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_TOGGLE_ZOOM_FULLSCREEN;
    } else if ([type isEqualToString:@"rotate_space"]) {
        const char *keys[] = {"type", "degrees"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        int degrees;
        json_path_format(path, sizeof(path), "%s.degrees", base);
        if (!declarative_number_to_int(action[@"degrees"], 90, 270, &degrees) || degrees % 90)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "degrees must be 90, 180, or 270");
        out->type = HOTKEY_ACTION_ROTATE_SPACE;
        out->data.rotate_space.degrees = degrees;
    } else if ([type isEqualToString:@"set_space_layout"]) {
        const char *keys[] = {"type", "layout"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        static const char *values[] = {"bsp", "stack", "float", "accordion_horizontal", "accordion_vertical", "columns", "rows", "scrolling"};
        json_path_format(path, sizeof(path), "%s.layout", base);
        int layout = enum_value(action[@"layout"], values, sizeof(values) / sizeof(*values));
        if (layout < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid Space layout");
        out->type = HOTKEY_ACTION_SET_SPACE_LAYOUT;
        out->data.set_space_layout.layout = layout;
    } else if ([type isEqualToString:@"balance_space"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_BALANCE_SPACE;
    } else if ([type isEqualToString:@"focus_recent_space"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_FOCUS_RECENT_SPACE;
    } else if ([type isEqualToString:@"focus_space"] || [type isEqualToString:@"move_window_to_space"]) {
        bool move = [type isEqualToString:@"move_window_to_space"];
        const char *keys[] = {"type", "index", "follow"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, move ? 3 : 2, base)) return false;
        static const char *policies[] = {"never", "always", "if_visible"};
        int follow = action[@"follow"] ? enum_value(action[@"follow"], policies, 3) : HOTKEY_FOLLOW_NEVER;
        json_path_format(path, sizeof(path), "%s.follow", base);
        if (follow < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid Space follow policy");
        out->data.space.follow = (enum hotkey_space_follow) follow;
        int index;
        json_path_format(path, sizeof(path), "%s.index", base);
        if (!declarative_number_to_int(action[@"index"], 1, INT_MAX, &index))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid Space index");
        out->type = [type isEqualToString:@"focus_space"] ? HOTKEY_ACTION_FOCUS_SPACE : HOTKEY_ACTION_MOVE_WINDOW_TO_SPACE;
        out->data.space.index = index;
    } else if ([type isEqualToString:@"focus_occupied_space"]) {
        const char *keys[] = {"type", "direction"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        static const char *values[] = {"previous", "next"};
        json_path_format(path, sizeof(path), "%s.direction", base);
        int direction = enum_value(action[@"direction"], values, 2);
        if (direction < 0) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid occupied-Space direction");
        out->type = HOTKEY_ACTION_FOCUS_OCCUPIED_SPACE;
        out->data.occupied_space.direction = direction;
    } else if ([type isEqualToString:@"close_window"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_CLOSE_WINDOW;
    } else if ([type isEqualToString:@"close_other_windows"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_CLOSE_OTHER_WINDOWS;
    } else if ([type isEqualToString:@"cycle_space_layout"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_CYCLE_SPACE_LAYOUT;
    } else if ([type isEqualToString:@"reload_configuration"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_RELOAD_CONFIGURATION;
    } else if ([type isEqualToString:@"open_command_palette"]) {
        if (!hotkey_dictionary_has_only_keys(b, action, common_keys, 1, base)) return false;
        out->type = HOTKEY_ACTION_OPEN_COMMAND_PALETTE;
    } else if ([type isEqualToString:@"restart_service"]) {
        const char *keys[] = {"type", "label"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        json_path_format(path, sizeof(path), "%s.label", base);
        if (!hotkey_service_label_valid(action[@"label"]))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid launchd service label");
        out->type = HOTKEY_ACTION_RESTART_SERVICE;
        snprintf(out->data.restart_service.label, sizeof(out->data.restart_service.label), "%s",
                 [action[@"label"] UTF8String]);
    } else if ([type isEqualToString:@"yabai_command"]) {
        const char *keys[] = {"type", "arguments"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
        id arguments = action[@"arguments"];
        json_path_format(path, sizeof(path), "%s.arguments", base);
        if (![arguments isKindOfClass:[NSArray class]] || ![arguments count] || [arguments count] > 64)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path,
                                 "arguments must contain 1 to 64 strings");
        size_t length = 1;
        for (size_t i = 0; i < [arguments count]; ++i) {
            id value = arguments[i];
            const char *text = NULL;
            size_t bytes = 0;
            if (!hotkey_string_utf8_no_nul(value, &text, &bytes) || !bytes) {
                char item[256]; json_path_format(item, sizeof(item), "%s[%zu]", path, i);
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, item,
                                     "command arguments must be nonempty strings without NUL bytes");
            }
            if (bytes >= HOTKEY_MAX_COMMAND_BYTES || length > HOTKEY_MAX_COMMAND_BYTES - bytes - 1)
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "command arguments exceed byte limit");
            memcpy(out->data.yabai_command.bytes + length - 1, text, bytes + 1);
            length += bytes + 1;
        }
        out->data.yabai_command.bytes[length - 1] = '\0';
        out->data.yabai_command.length = (uint16_t)length;
        out->type = HOTKEY_ACTION_YABAI_COMMAND;
    } else if ([type isEqualToString:@"synthesize_key"]) {
        const char *keys[] = {"type", "key", "keycode", "modifiers"};
        if (!hotkey_dictionary_has_only_keys(b, action, keys, 4, base)) return false;
        out->type = HOTKEY_ACTION_SYNTHESIZE_KEY;
        if (!convert_hotkey_keycode(b, action, base, &out->data.synthesize_key, false)) return false;
    } else {
        for (int i = 0; i < HOTKEY_APPLICATION_ACTION_COUNT; ++i) {
            if (![type isEqualToString:@(hotkey_application_action_name(i))]) continue;
            const char *keys[] = {"type", "bundle_id"};
            if (!hotkey_dictionary_has_only_keys(b, action, keys, 2, base)) return false;
            json_path_format(path, sizeof(path), "%s.bundle_id", base);
            if (!hotkey_copy_action_bundle_id(action[@"bundle_id"], out->data.application.bundle_id)) {
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "invalid application action bundle identifier");
            }
            out->type = HOTKEY_ACTION_APPLICATION;
            out->data.application.action = i;
            return true;
        }
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "unknown keyboard action");
    }
    return true;
}

static bool convert_hotkey_actions(struct model_builder *b, id object, struct hotkey_binding_case *out,
                                   const char *path)
{
    NSArray *actions = nil;
    if ([object isKindOfClass:[NSArray class]]) actions = object;
    else if ([object isKindOfClass:[NSDictionary class]]) actions = @[object];
    else return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "action must be an object or array");
    if (![actions count] || [actions count] > HOTKEY_MAX_ACTIONS)
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "action sequence must contain 1 to 16 actions");
    out->action_count = [actions count];
    out->actions = model_alloc(b, sizeof(*out->actions) * out->action_count);
    if (!out->actions) return false;
    for (size_t i = 0; i < out->action_count; ++i) {
        char item[256];
        if ([object isKindOfClass:[NSArray class]]) json_path_format(item, sizeof(item), "%s[%zu]", path, i);
        else json_path_format(item, sizeof(item), "%s", path);
        if (!convert_hotkey_action(b, actions[i], &out->actions[i], item)) return false;
    }
    return true;
}

static bool hotkey_optional_string_equal(const char *a, const char *b)
{
    return (!a && !b) || (a && b && !strcmp(a, b));
}

static bool hotkey_case_condition_equal(const struct hotkey_binding_case *a,
                                        const struct hotkey_binding_case *b)
{
    return hotkey_optional_string_equal(a->application.bundle_id, b->application.bundle_id) &&
           hotkey_optional_string_equal(a->application.name, b->application.name) &&
           hotkey_optional_string_equal(a->window.title, b->window.title) &&
           hotkey_optional_string_equal(a->window.title_prefix, b->window.title_prefix);
}

static bool convert_hotkey_cases(struct model_builder *b, id object, struct hotkey_binding *binding,
                                 const char *path)
{
    if (![object isKindOfClass:[NSArray class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "cases must be an array");
    NSArray *cases = object;
    if (![cases count] || [cases count] > HOTKEY_MAX_CASES)
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "binding must contain 1 to 16 cases");
    binding->case_count = [cases count];
    binding->cases = model_alloc(b, sizeof(*binding->cases) * binding->case_count);
    if (!binding->cases) return false;
    bool wildcard_seen = false;
    for (size_t i = 0; i < binding->case_count; ++i) {
        char base[256]; json_path_format(base, sizeof(base), "%s[%zu]", path, i);
        id element = cases[i];
        if (![element isKindOfClass:[NSDictionary class]])
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "binding case must be an object");
        NSDictionary *item = element;
        const char *keys[] = {"application", "window", "disposition", "action", "transition"};
        if (!hotkey_dictionary_has_only_keys(b, item, keys, 5, base)) return false;
        struct hotkey_binding_case *out = &binding->cases[i];
        out->transition_mode = HOTKEY_TRANSITION_NONE;
        id application = item[@"application"];
        if (application) {
            char app_path[256]; json_path_format(app_path, sizeof(app_path), "%s.application", base);
            if (![application isKindOfClass:[NSDictionary class]])
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, app_path, "application condition must be an object");
            const char *app_keys[] = {"bundle_id", "name"};
            if (!hotkey_dictionary_has_only_keys(b, application, app_keys, 2, app_path)) return false;
            if (!application[@"bundle_id"] && !application[@"name"])
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, app_path, "application condition must not be empty");
            if (application[@"bundle_id"]) {
                char member[256]; json_path_format(member, sizeof(member), "%s.bundle_id", app_path);
                out->application.bundle_id = model_string(b, application[@"bundle_id"],
                                                          DECLARATIVE_CONFIG_MAX_STRING_BYTES, true);
                if (!out->application.bundle_id)
                    return builder_error(b, DECLARATIVE_ERROR_SCHEMA, member, "invalid bundle identifier");
            }
            if (application[@"name"]) {
                char member[256]; json_path_format(member, sizeof(member), "%s.name", app_path);
                out->application.name = model_string(b, application[@"name"],
                                                     DECLARATIVE_CONFIG_MAX_STRING_BYTES, true);
                if (!out->application.name)
                    return builder_error(b, DECLARATIVE_ERROR_SCHEMA, member, "invalid application name");
            }
        }
        id window = item[@"window"];
        if (window) {
            char window_path[256]; json_path_format(window_path, sizeof(window_path), "%s.window", base);
            if (![window isKindOfClass:[NSDictionary class]])
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, window_path, "window condition must be an object");
            const char *window_keys[] = {"title", "title_prefix"};
            if (!hotkey_dictionary_has_only_keys(b, window, window_keys, 2, window_path)) return false;
            if ((!window[@"title"] && !window[@"title_prefix"]) ||
                (window[@"title"] && window[@"title_prefix"]))
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, window_path,
                                     "window condition requires exactly one title selector");
            if (window[@"title"]) {
                char member[256]; json_path_format(member, sizeof(member), "%s.title", window_path);
                out->window.title = model_string(b, window[@"title"], DECLARATIVE_CONFIG_MAX_STRING_BYTES, true);
                if (!out->window.title)
                    return builder_error(b, DECLARATIVE_ERROR_SCHEMA, member, "invalid window title");
            }
            if (window[@"title_prefix"]) {
                char member[256]; json_path_format(member, sizeof(member), "%s.title_prefix", window_path);
                out->window.title_prefix = model_string(b, window[@"title_prefix"],
                                                        DECLARATIVE_CONFIG_MAX_STRING_BYTES, true);
                if (!out->window.title_prefix)
                    return builder_error(b, DECLARATIVE_ERROR_SCHEMA, member, "invalid window title prefix");
            }
        }
        if (!application && !window) {
            if (wildcard_seen || i + 1 != binding->case_count)
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "default binding case must be unique and last");
            wildcard_seen = true;
        }
        for (size_t j = 0; j < i; ++j) {
            if (hotkey_case_condition_equal(&binding->cases[j], out))
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "duplicate binding case");
        }
        static const char *dispositions[] = {"consume", "consume_only", "pass_through", "remap"};
        char disposition_path[256]; json_path_format(disposition_path, sizeof(disposition_path), "%s.disposition", base);
        int disposition = enum_value(item[@"disposition"], dispositions, 4);
        if (disposition < 0)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, disposition_path, "invalid event disposition");
        out->disposition = disposition;
        if (item[@"action"]) {
            char action_path[256]; json_path_format(action_path, sizeof(action_path), "%s.action", base);
            if (!convert_hotkey_actions(b, item[@"action"], out, action_path)) return false;
        }
        if (item[@"transition"]) {
            char transition_path[256]; json_path_format(transition_path, sizeof(transition_path), "%s.transition", base);
            out->transition_name = model_string(b, item[@"transition"], DECLARATIVE_CONFIG_MAX_KEY_BYTES, true);
            if (!out->transition_name)
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, transition_path, "invalid input mode transition");
        }
        bool has_effect = out->action_count || out->transition_name;
        if (out->disposition == HOTKEY_DISPOSITION_CONSUME && !has_effect)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "consume disposition requires an action or transition");
        if ((out->disposition == HOTKEY_DISPOSITION_CONSUME_ONLY ||
             out->disposition == HOTKEY_DISPOSITION_PASS_THROUGH) && has_effect)
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "disposition does not allow an action or transition");
        if (out->disposition == HOTKEY_DISPOSITION_REMAP &&
            (out->action_count != 1 || out->actions[0].type != HOTKEY_ACTION_SYNTHESIZE_KEY || out->transition_name))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "remap requires exactly one synthesize_key action");
    }
    return true;
}

static bool hotkey_modifier_requirements_conflict(uint16_t a, uint16_t b)
{
    if ((a & HOTKEY_MODIFIER_PRIMARY_MASK) != (b & HOTKEY_MODIFIER_PRIMARY_MASK)) return false;
    uint16_t a_sided = a & HOTKEY_MODIFIER_SIDED_MASK;
    uint16_t b_sided = b & HOTKEY_MODIFIER_SIDED_MASK;
    return !a_sided || !b_sided || (a_sided & b_sided) != 0;
}

static bool convert_hotkey_bindings(struct model_builder *b, id object, struct hotkey_binding **out_bindings,
                                    size_t *out_count, size_t *total, const char *path)
{
    if (![object isKindOfClass:[NSArray class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "bindings must be an array");
    NSArray *bindings = object;
    if ([bindings count] > HOTKEY_MAX_BINDINGS || *total > HOTKEY_MAX_BINDINGS - [bindings count])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, path, "keyboard binding limit exceeded");
    *out_count = [bindings count];
    *total += *out_count;
    if (!*out_count) return true;
    *out_bindings = model_alloc(b, sizeof(**out_bindings) * *out_count);
    if (!*out_bindings) return false;
    for (size_t i = 0; i < *out_count; ++i) {
        char base[256]; json_path_format(base, sizeof(base), "%s[%zu]", path, i);
        id element = bindings[i];
        if (![element isKindOfClass:[NSDictionary class]])
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "binding must be an object");
        NSDictionary *item = element;
        const char *keys[] = {"key", "keycode", "modifiers", "repeat", "cases"};
        if (!hotkey_dictionary_has_only_keys(b, item, keys, 5, base)) return false;
        struct hotkey_binding *binding = &(*out_bindings)[i];
        if (!convert_hotkey_keycode(b, item, base, &binding->keystroke, true)) return false;
        id repeat = item[@"repeat"];
        if (repeat && CFGetTypeID((CFTypeRef)repeat) != CFBooleanGetTypeID()) {
            char repeat_path[256]; json_path_format(repeat_path, sizeof(repeat_path), "%s.repeat", base);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, repeat_path, "repeat must be boolean");
        }
        binding->repeat = repeat ? [repeat boolValue] : true;
        char cases_path[256]; json_path_format(cases_path, sizeof(cases_path), "%s.cases", base);
        if (!item[@"cases"]) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, cases_path, "missing binding cases");
        if (!convert_hotkey_cases(b, item[@"cases"], binding, cases_path)) return false;
        for (size_t j = 0; j < i; ++j) {
            struct hotkey_binding *previous = &(*out_bindings)[j];
            if (previous->keystroke.keycode == binding->keystroke.keycode &&
                hotkey_modifier_requirements_conflict(previous->keystroke.modifiers,
                                                      binding->keystroke.modifiers))
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "conflicting keyboard binding");
        }
    }
    return true;
}

static int hotkey_mode_index(const struct hotkey_config_model *keyboard, const char *name)
{
    if (!strcmp(name, "default")) return HOTKEY_TRANSITION_DEFAULT;
    for (size_t i = 0; i < keyboard->mode_count; ++i)
        if (!strcmp(keyboard->modes[i].name, name)) return (int)i;
    return HOTKEY_TRANSITION_NONE;
}

static bool resolve_hotkey_transitions(struct model_builder *b, struct hotkey_binding *bindings,
                                       size_t binding_count, const char *path)
{
    for (size_t i = 0; i < binding_count; ++i) {
        for (size_t j = 0; j < bindings[i].case_count; ++j) {
            struct hotkey_binding_case *item = &bindings[i].cases[j];
            if (!item->transition_name) continue;
            item->transition_mode = hotkey_mode_index(&b->model->keyboard, item->transition_name);
            if (item->transition_mode == HOTKEY_TRANSITION_NONE) {
                char transition_path[256];
                json_path_format(transition_path, sizeof(transition_path), "%s[%zu].cases[%zu].transition", path, i, j);
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, transition_path, "transition references an unknown input mode");
            }
        }
    }
    return true;
}

static bool convert_hotkey_config(struct model_builder *b, id object)
{
    const char *base = "$.keyboard";
    if (![object isKindOfClass:[NSDictionary class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, base, "keyboard must be an object");
    NSDictionary *keyboard = object;
    const char *keys[] = {"enabled", "bindings", "modes"};
    if (!hotkey_dictionary_has_only_keys(b, keyboard, keys, 3, base)) return false;
    b->model->keyboard.present = true;
    b->model->keyboard.enabled = true;
    id enabled = keyboard[@"enabled"];
    if (enabled) {
        if (CFGetTypeID((CFTypeRef)enabled) != CFBooleanGetTypeID())
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, "$.keyboard.enabled", "enabled must be boolean");
        b->model->keyboard.enabled = [enabled boolValue];
    }
    size_t total = 0;
    id bindings = keyboard[@"bindings"] ?: @[];
    if (!convert_hotkey_bindings(b, bindings, &b->model->keyboard.bindings,
                                 &b->model->keyboard.binding_count, &total, "$.keyboard.bindings")) return false;
    id modes_object = keyboard[@"modes"] ?: @[];
    if (![modes_object isKindOfClass:[NSArray class]])
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, "$.keyboard.modes", "modes must be an array");
    NSArray *modes = modes_object;
    if ([modes count] > HOTKEY_MAX_INPUT_MODES)
        return builder_error(b, DECLARATIVE_ERROR_SCHEMA, "$.keyboard.modes", "input mode limit exceeded");
    b->model->keyboard.mode_count = [modes count];
    if (b->model->keyboard.mode_count) {
        b->model->keyboard.modes = model_alloc(b, sizeof(*b->model->keyboard.modes) * b->model->keyboard.mode_count);
        if (!b->model->keyboard.modes) return false;
    }
    for (size_t i = 0; i < b->model->keyboard.mode_count; ++i) {
        char mode_path[256]; json_path_format(mode_path, sizeof(mode_path), "$.keyboard.modes[%zu]", i);
        id element = modes[i];
        if (![element isKindOfClass:[NSDictionary class]])
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, mode_path, "input mode must be an object");
        NSDictionary *mode = element;
        const char *mode_keys[] = {"name", "capture_unbound", "timeout_ms", "bindings"};
        if (!hotkey_dictionary_has_only_keys(b, mode, mode_keys, 4, mode_path)) return false;
        struct hotkey_input_mode *out = &b->model->keyboard.modes[i];
        char name_path[256]; json_path_format(name_path, sizeof(name_path), "%s.name", mode_path);
        out->name = model_string(b, mode[@"name"], DECLARATIVE_CONFIG_MAX_KEY_BYTES, true);
        if (!out->name) return builder_error(b, DECLARATIVE_ERROR_SCHEMA, name_path, "missing or invalid input mode name");
        if (!strcmp(out->name, "default"))
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, name_path, "default is a reserved input mode name");
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(b->model->keyboard.modes[j].name, out->name))
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, name_path, "input mode names must be unique");
        id capture = mode[@"capture_unbound"];
        if (capture && CFGetTypeID((CFTypeRef)capture) != CFBooleanGetTypeID()) {
            char capture_path[256]; json_path_format(capture_path, sizeof(capture_path), "%s.capture_unbound", mode_path);
            return builder_error(b, DECLARATIVE_ERROR_SCHEMA, capture_path, "capture_unbound must be boolean");
        }
        out->capture_unbound = capture ? [capture boolValue] : false;
        id timeout = mode[@"timeout_ms"];
        if (timeout) {
            int timeout_ms;
            char timeout_path[256]; json_path_format(timeout_path, sizeof(timeout_path), "%s.timeout_ms", mode_path);
            if (!declarative_number_to_int(timeout, 1, 3600000, &timeout_ms))
                return builder_error(b, DECLARATIVE_ERROR_SCHEMA, timeout_path,
                                     "timeout_ms must be an integer from 1 through 3600000");
            out->timeout_ms = (uint32_t)timeout_ms;
        }
        char bindings_path[256]; json_path_format(bindings_path, sizeof(bindings_path), "%s.bindings", mode_path);
        if (!convert_hotkey_bindings(b, mode[@"bindings"] ?: @[], &out->bindings,
                                     &out->binding_count, &total, bindings_path)) return false;
    }
    if (!resolve_hotkey_transitions(b, b->model->keyboard.bindings,
                                    b->model->keyboard.binding_count, "$.keyboard.bindings")) return false;
    for (size_t i = 0; i < b->model->keyboard.mode_count; ++i) {
        char path[256]; json_path_format(path, sizeof(path), "$.keyboard.modes[%zu].bindings", i);
        if (!resolve_hotkey_transitions(b, b->model->keyboard.modes[i].bindings,
                                        b->model->keyboard.modes[i].binding_count, path)) return false;
    }
    return true;
}
