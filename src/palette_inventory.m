// Client-side inventory and guarded actions for unified palette results.
typedef NSData *(^PaletteRequest)(NSArray<NSString *> *arguments, uint32_t timeoutMS, NSString **error);
static NSString *palette_activate_safari_tab(NSArray *ref);

static const uint32_t palette_query_timeout = 180;
static const uint32_t palette_action_timeout = 3000;
static NSString *const palette_window_identity = @"id,pid,identifier";
static NSString *const palette_window_action_identity = @"id,pid,identifier,is-native-fullscreen,is-sticky";
static NSString *const palette_space_identity = @"id,index,uuid,is-native-fullscreen,has-focus";

static id palette_query_with_timeout(PaletteRequest request, NSArray<NSString *> *arguments, uint32_t timeoutMS, NSString **failure)
{
    if (!request) return nil;
    NSData *data = request([@[@"query"] arrayByAddingObjectsFromArray:arguments], timeoutMS, failure);
    return data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
}

static id palette_query_with_error(PaletteRequest request, NSArray<NSString *> *arguments, NSString **failure)
{
    return palette_query_with_timeout(request, arguments, palette_query_timeout, failure);
}

static id palette_query(PaletteRequest request, NSArray<NSString *> *arguments)
{
    return palette_query_with_error(request, arguments, NULL);
}

static id palette_action_query(PaletteRequest request, NSArray<NSString *> *arguments)
{
    return palette_query_with_timeout(request, arguments, palette_action_timeout, NULL);
}

static NSNumber *palette_positive_integer(id value, uint64_t max)
{
    if (![value isKindOfClass:NSNumber.class] || CFGetTypeID((CFTypeRef)value) == CFBooleanGetTypeID()) return nil;
    uint64_t n = [value unsignedLongLongValue];
    return n && n <= max && [value isEqual:@(n)] ? value : nil;
}

static NSString *palette_string(id value)
{
    return [value isKindOfClass:NSString.class] ? value : nil;
}

static NSString *palette_single_line(NSString *text)
{
    return [[[text componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "]
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
}

static NSArray *palette_window_ref(NSDictionary *window)
{
    NSNumber *wid = palette_positive_integer(window[@"id"], UINT32_MAX);
    NSNumber *pid = palette_positive_integer(window[@"pid"], INT_MAX);
    NSString *identifier = palette_string(window[@"identifier"]) ?: @"";
    // A very long identifier cannot be carried safely as a script argument.
    return wid && pid && identifier.length <= 512 ? @[wid, pid, identifier] : nil;
}

static NSArray *palette_space_ref(NSDictionary *space)
{
    NSNumber *sid = palette_positive_integer(space[@"id"], UINT64_MAX);
    NSNumber *index = palette_positive_integer(space[@"index"], INT_MAX);
    NSString *uuid = palette_string(space[@"uuid"]) ?: @"";
    return sid && index && uuid.length <= 128 ? @[sid, index, uuid] : nil;
}

static NSDictionary *palette_inventory(PaletteRequest request)
{
    NSString *windowError = nil, *spaceError = nil;
    NSArray *windows = palette_array(palette_query_with_error(request, @[@"--windows", @"id,pid,identifier,app,title,mark,space,has-focus"], &windowError));
    NSArray *spaces = palette_array(palette_query_with_error(request, @[@"--spaces", @"id,index,uuid,label,display,type,has-focus,is-native-fullscreen"], &spaceError));
    NSDictionary *focused = spaces.count ? palette_dictionary(palette_query(request, @[@"--windows", palette_window_identity, @"--window"])) : nil;
    NSString *layout = @"";
    for (id value in spaces) {
        NSDictionary *space = palette_dictionary(value);
        if ([space[@"has-focus"] boolValue]) { layout = palette_string(space[@"type"]) ?: @""; break; }
    }
    NSMutableDictionary *inventory = [@{@"windows": windows ?: @[], @"spaces": spaces ?: @[],
        @"focused": palette_window_ref(focused) ?: @[], @"layout": layout} mutableCopy];
    if (!windows) inventory[@"windowNotice"] = windowError.length ? windowError : @"Yabai did not return its window list.";
    if (!spaces) inventory[@"spaceNotice"] = spaceError.length ? spaceError : @"Yabai did not return its Space list.";
    return [inventory autorelease];
}

static NSString *palette_selection_token(NSString *action, NSArray *ref, NSArray *origin)
{
    NSArray *payload = origin ? @[action, ref, origin] : @[action, ref];
    NSData *json = [NSJSONSerialization dataWithJSONObject:payload options:0 error:NULL];
    return json ? [@"pick:" stringByAppendingString:[json base64EncodedStringWithOptions:0]] : nil;
}

static BOOL palette_valid_ref(NSArray *ref, BOOL window)
{
    return ref.count == 3 && palette_positive_integer(ref[0], window ? UINT32_MAX : UINT64_MAX) &&
        palette_positive_integer(ref[1], INT_MAX) && palette_string(ref[2]) && [ref[2] length] <= (window ? 512 : 128);
}

static BOOL palette_valid_tab_ref(NSArray *ref)
{
    return ref.count == 4 && palette_positive_integer(ref[0], INT_MAX) &&
        palette_positive_integer(ref[1], INT_MAX) && palette_positive_integer(ref[2], INT_MAX) &&
        palette_string(ref[3]).length > 0 && palette_string(ref[3]).length <= 1024;
}

static NSString *palette_request_action(PaletteRequest request, NSArray<NSString *> *arguments)
{
    if (!request) return @"The yabai daemon is unavailable.";
    NSString *error = nil;
    if (request(arguments, palette_action_timeout, &error)) return nil;
    return error.length ? error : @"Yabai could not complete the command.";
}

static NSString *palette_ref_string(NSArray *ref, NSUInteger index)
{
    if (index >= ref.count || ![ref[index] isKindOfClass:NSNumber.class]) return nil;
    return [(NSNumber *)ref[index] stringValue];
}

static NSDictionary *palette_find_window(PaletteRequest request, NSArray *ref)
{
    NSString *wid = palette_ref_string(ref, 0);
    if (!wid) return nil;
    NSDictionary *window = palette_dictionary(palette_action_query(request, @[@"--windows", palette_window_action_identity, @"--window", wid]));
    return [palette_window_ref(window) isEqual:ref] ? window : nil;
}

enum palette_membership { PALETTE_MEMBERSHIP_UNKNOWN, PALETTE_MEMBERSHIP_OTHER, PALETTE_MEMBERSHIP_TARGET };

static enum palette_membership palette_window_membership(PaletteRequest request, NSArray *window, NSNumber *sid)
{
    NSString *wid = palette_ref_string(window, 0);
    if (!wid) return PALETTE_MEMBERSHIP_UNKNOWN;
    NSArray *spaces = palette_array(palette_action_query(request, @[@"--spaces", @"id", @"--window", wid]));
    NSNumber *actual = spaces.count == 1 ? palette_positive_integer(palette_dictionary(spaces[0])[@"id"], UINT64_MAX) : nil;
    return !actual ? PALETTE_MEMBERSHIP_UNKNOWN : [actual isEqual:sid] ? PALETTE_MEMBERSHIP_TARGET : PALETTE_MEMBERSHIP_OTHER;
}

static NSString *palette_move_window(PaletteRequest request, NSArray *window, NSArray *space)
{
    NSString *wid = palette_ref_string(window, 0);
    NSString *index = palette_ref_string(space, 1);
    NSString *sid = palette_ref_string(space, 0);
    if (!wid || !index || !sid) return @"Invalid palette selection.";
    return palette_request_action(request, @[@"window", wid, @"--space", index, @"--if-sid", sid]);
}

static NSArray *palette_decode_selection(NSString *token)
{
    if (![token hasPrefix:@"pick:"] || token.length > 12288) return nil;
    NSData *data = [[[NSData alloc] initWithBase64EncodedString:[token substringFromIndex:5] options:0] autorelease];
    return data ? palette_array([NSJSONSerialization JSONObjectWithData:data options:0 error:NULL]) : nil;
}

static NSString *palette_execute_selection(NSString *token, PaletteRequest request)
{
    NSArray *payload = palette_decode_selection(token);
    if (payload.count != 2 && payload.count != 3) return @"Invalid palette selection.";
    NSString *action = palette_string(payload[0]);
    if ([action isEqual:@"tab"] && payload.count == 2) return palette_activate_safari_tab(palette_array(payload[1]));
    BOOL jump = [action isEqual:@"window"], summon = [action isEqual:@"summon"];
    BOOL focusSpace = [action isEqual:@"space"], send = [action isEqual:@"send"];
    if (!(jump || summon || focusSpace || send) || payload.count != (send ? 3U : 2U)) return @"Invalid palette selection.";
    NSArray *ref = palette_array(payload[1]);
    if (!palette_valid_ref(ref, jump || summon)) return @"Invalid palette selection.";

    if (jump || summon) {
        NSDictionary *window = palette_find_window(request, ref);
        if (!window) return @"That window is no longer available. Search again.";
        if (summon) {
            if ([window[@"is-native-fullscreen"] boolValue] || [window[@"is-sticky"] boolValue])
                return @"That window can’t be summoned while fullscreen or sticky.";
            NSDictionary *active = palette_dictionary(palette_action_query(request, @[@"--spaces", palette_space_identity, @"--space"]));
            NSArray *destination = palette_space_ref(active);
            if (!destination || [active[@"is-native-fullscreen"] boolValue]) return @"No active Desktop Space to summon the window to.";
            enum palette_membership membership = palette_window_membership(request, ref, destination[0]);
            if (membership == PALETTE_MEMBERSHIP_UNKNOWN) return @"Yabai couldn’t determine the window’s current Space.";
            if (membership == PALETTE_MEMBERSHIP_OTHER) {
                NSString *error = palette_move_window(request, ref, destination);
                if (error) return error;
                if (palette_window_membership(request, ref, destination[0]) != PALETTE_MEMBERSHIP_TARGET)
                    return @"Yabai couldn’t verify the move to this Space.";
            }
            NSDictionary *now = palette_dictionary(palette_action_query(request, @[@"--spaces", @"id", @"--space"]));
            if (![now[@"id"] isEqual:destination[0]] || !palette_find_window(request, ref))
                return @"The active Space or the window changed before it could be focused.";
        }
        NSString *wid = palette_ref_string(ref, 0);
        if (!wid) return @"Invalid palette selection.";
        return palette_request_action(request, @[@"window", wid, @"--focus"]);
    }

    NSString *index = palette_ref_string(ref, 1);
    if (!index) return @"Invalid palette selection.";
    NSDictionary *space = palette_dictionary(palette_action_query(request, @[@"--spaces", palette_space_identity, @"--space", index]));
    if (![palette_space_ref(space) isEqual:ref]) return @"That Space changed. Search again.";
    if (focusSpace) {
        if ([space[@"has-focus"] boolValue]) return nil;
        return palette_request_action(request, @[@"space", @"--focus", index]);
    }
    if ([space[@"is-native-fullscreen"] boolValue]) return @"Windows can only be sent to a Desktop Space.";
    NSArray *origin = palette_array(payload[2]);
    if (!palette_valid_ref(origin, YES)) return @"Invalid palette selection.";
    NSDictionary *focused = palette_dictionary(palette_action_query(request, @[@"--windows", palette_window_action_identity, @"--window"]));
    if (![palette_window_ref(focused) isEqual:origin]) return @"The focused window changed. Search again.";
    if ([focused[@"is-native-fullscreen"] boolValue] || [focused[@"is-sticky"] boolValue])
        return @"That window can’t be sent while fullscreen or sticky.";
    enum palette_membership membership = palette_window_membership(request, origin, ref[0]);
    if (membership == PALETTE_MEMBERSHIP_TARGET) return nil;
    if (membership == PALETTE_MEMBERSHIP_UNKNOWN) return @"Yabai couldn’t determine the window’s current Space.";
    NSString *error = palette_move_window(request, origin, ref);
    if (error) return error;
    return palette_window_membership(request, origin, ref[0]) == PALETTE_MEMBERSHIP_TARGET ? nil : @"Yabai couldn’t verify the move to that Space.";
}
