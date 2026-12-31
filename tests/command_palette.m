#import <Cocoa/Cocoa.h>
#include <assert.h>
#include "../src/command_palette.m"

static NSDictionary *key_case(NSArray *actions, NSDictionary *application, id transition)
{
    return @{@"actions": actions, @"application": application, @"window": @{},
             @"disposition": @"consume", @"transition": transition};
}

static NSDictionary *key_binding(NSNumber *code, NSArray *cases)
{
    return @{@"keycode": code, @"cases": cases};
}

static void test_shortcuts(void)
{
    NSDictionary *raw = @{@"type": @"yabai_command", @"arguments": @[@"window", @"--focus", @"east"]};
    NSDictionary *robust = @{@"type": @"focus_window", @"direction": @"east", @"robust": @YES};
    NSDictionary *restricted = @{@"type": @"focus_window", @"direction": @"east", @"boundary": @"display"};
    NSDictionary *warp = @{@"type": @"warp_window", @"direction": @"west"};
    NSDictionary *snapshot = @{@"enabled": @YES, @"bindings": @[
        key_binding(@1, @[key_case(@[raw], @{}, NSNull.null)]),
        key_binding(@2, @[key_case(@[], @{@"bundle_id": @"test.app"}, NSNull.null), key_case(@[robust], @{}, NSNull.null)]),
        key_binding(@3, @[key_case(@[warp], @{}, NSNull.null)]),
        key_binding(@4, @[key_case(@[raw, warp], @{}, NSNull.null)]),
        key_binding(@5, @[key_case(@[raw], @{}, @"other-mode")]),
        key_binding(@6, @[key_case(@[], @{}, NSNull.null), key_case(@[raw], @{}, NSNull.null)]),
        key_binding(@7, @[key_case(@[restricted], @{}, NSNull.null)]),
        key_binding(@2, @[key_case(@[raw], @{}, NSNull.null)]),
    ]};
    NSString *(^format)(NSDictionary *) = ^NSString *(NSDictionary *binding) {
        return [NSString stringWithFormat:@"⌃%@", binding[@"keycode"]];
    };
    PaletteShortcutHints *hints = palette_shortcut_hints(snapshot, format);
    assert(hints.count == 2);
    assert([hints[@"focus-right"][@"label"] isEqual:@"⌃1 · ⌃2"]);
    assert([hints[@"focus-right"][@"tooltip"] containsString:@"⌃2 — Robust focus"]);
    assert([hints[@"focus-right"][@"tooltip"] containsString:@"depends on the focused app or window"]);
    assert([hints[@"warp-left"][@"label"] isEqual:@"⌃3"]);
    assert(palette_shortcut_hints(@{@"enabled": @NO, @"bindings": snapshot[@"bindings"]}, format).count == 0);
    assert([palette_chord(@[@"ctrl", @"alt"], @"L") isEqual:@"⌃⌥L"]);
    assert([palette_chord(@[@"right_cmd"], @"Backspace") isEqual:@"R⌘⌫"]);
    assert([palette_chord(@[], @"0x91") isEqual:@"0x91"]);
    assert([palette_chord(@[@"shift"], @"Keypad +") isEqual:@"⇧Keypad +"]);

    NSDictionary *response = [NSJSONSerialization JSONObjectWithData:palette_alfred_json(@"focus east", nil, hints) options:0 error:NULL];
    assert([response[@"items"][0][@"subtitle"] hasSuffix:hints[@"focus-right"][@"label"]]);
    assert(![response[@"items"][0][@"subtitle"] containsString:@"Robust"]);
}

static void test_action(NSString *token, NSArray<NSArray *> *steps, NSString *expectedError)
{
    __block NSUInteger index = 0;
    PaletteRequest request = ^NSData *(NSArray<NSString *> *args, uint32_t timeout, NSString **error) {
        assert(index < steps.count && [args isEqual:steps[index][0]] && timeout == palette_action_timeout);
        id reply = steps[index++][1];
        if ([reply isKindOfClass:NSString.class]) {
            if (error) *error = reply;
            return nil;
        }
        if (reply == NSNull.null) return [NSData data];
        return [NSJSONSerialization dataWithJSONObject:reply options:0 error:NULL];
    };
    NSString *error = palette_execute(token, request);
    assert(index == steps.count);
    assert(expectedError ? [error containsString:expectedError] : error == nil);
}

static void test_unified_results_and_actions(void)
{
    NSDictionary *window = @{@"id": @42, @"pid": @99, @"identifier": @"inbox-window", @"app": @"Mail", @"title": @"Inbox", @"space": @2};
    NSDictionary *space = @{@"id": @55, @"index": @5, @"uuid": @"office-uuid", @"label": @"Office", @"display": @1};
    NSDictionary *inventory = @{@"windows": @[window], @"spaces": @[space], @"focused": palette_window_ref(window)};
    assert(palette_results(@"", inventory, nil).count == sizeof(palette_commands)/sizeof(*palette_commands));
    NSDictionary *windowRow = palette_results(@"inbx", inventory, nil).firstObject;
    NSDictionary *spaceRow = palette_results(@"office", inventory, nil).firstObject;
    assert([windowRow[@"title"] isEqual:@"Inbox"] && [spaceRow[@"title"] isEqual:@"Office"]);
    assert([windowRow[@"subtitle"] isEqual:@"Mail · Space 2"]);
    NSDictionary *alfred = [NSJSONSerialization JSONObjectWithData:palette_alfred_json(@"office", inventory, nil) options:0 error:NULL];
    assert([alfred[@"items"][0][@"mods"][@"shift"][@"arg"] isEqual:spaceRow[@"alt"]]);
    assert(![palette_results(@"office", @{@"spaces": @[space]}, nil).firstObject[@"alt"] length]);

    NSArray *windowQuery = @[@"query", @"--windows", palette_window_action_identity, @"--window", @"42"];
    NSArray *spaceQuery = @[@"query", @"--spaces", palette_space_identity, @"--space", @"5"];
    NSArray *focus = @[@"window", @"42", @"--focus"];
    NSArray *move = @[@"window", @"42", @"--space", @"5", @"--if-sid", @"55"];
    NSArray *membership = @[@"query", @"--spaces", @"id", @"--window", @"42"];
    NSArray *liveFocus = @[@"query", @"--windows", palette_window_action_identity, @"--window"];
    NSArray *active = @[@"query", @"--spaces", palette_space_identity, @"--space"];
    test_action(windowRow[@"arg"], @[@[windowQuery, window], @[focus, NSNull.null]], nil);
    test_action(windowRow[@"arg"], @[@[windowQuery, @{@"id": @42, @"pid": @100}]], @"no longer available");
    test_action(spaceRow[@"arg"], @[@[spaceQuery, space], @[@[@"space", @"--focus", @"5"], NSNull.null]], nil);
    NSMutableDictionary *focusedSpace = [[space mutableCopy] autorelease];
    focusedSpace[@"has-focus"] = @YES;
    // Focusing the already-focused Space succeeds as a no-op without sending space --focus.
    test_action(spaceRow[@"arg"], @[@[spaceQuery, focusedSpace]], nil);
    test_action(spaceRow[@"arg"], @[@[spaceQuery, @{@"id": @56, @"index": @5, @"uuid": @"other"}]], @"Space changed");
    test_action(spaceRow[@"alt"], @[@[spaceQuery, space], @[liveFocus, @{@"id": @41, @"pid": @99}]], @"focused window changed");
    NSMutableDictionary *stickyWindow = [[window mutableCopy] autorelease];
    stickyWindow[@"is-sticky"] = @YES;
    test_action(spaceRow[@"alt"], @[@[spaceQuery, space], @[liveFocus, stickyWindow]], @"fullscreen or sticky");
    test_action(spaceRow[@"alt"], @[@[spaceQuery, space], @[liveFocus, window], @[membership, @[@{@"id": @1}]],
                                     @[move, NSNull.null], @[membership, @[@{@"id": @55}]]], nil);
    assert(!palette_positive_integer(@YES, UINT32_MAX) && !palette_positive_integer(@NO, UINT32_MAX));
    assert([palette_positive_integer(@1, UINT32_MAX) isEqual:@1]);
    test_action(windowRow[@"alt"], @[@[windowQuery, window], @[active, space], @[membership, @[]]], @"determine the window’s current Space");
    test_action(windowRow[@"alt"], @[@[windowQuery, window], @[active, space], @[membership, @[@{@"id": @1}]],
                                      @[move, @"scripting addition required"]], @"scripting addition required");
    test_action(windowRow[@"alt"], @[@[windowQuery, window], @[active, space], @[membership, @[@{@"id": @1}]],
                                      @[move, NSNull.null], @[membership, @[@{@"id": @1}]]], @"couldn’t verify the move");
    test_action(windowRow[@"alt"], @[@[windowQuery, window], @[active, space], @[membership, @[@{@"id": @1}]],
                                      @[move, NSNull.null], @[membership, @[@{@"id": @55}]],
                                      @[@[@"query", @"--spaces", @"id", @"--space"], @{@"id": @55}],
                                      @[windowQuery, window], @[focus, NSNull.null]], nil);
    test_action(@"reload", @[@[@[@"config", @"reload"], NSNull.null]], nil);
    test_action(@"balance", @[@[@[@"space", @"--balance"], @"not a BSP Space"]], @"not a BSP Space");
    test_action(@"pick:broken", @[], @"Invalid palette selection");
}

static NSString *palette_select_safari_tab(NSArray *ref, pid_t currentPID, PaletteSafariSend send)
{
    return palette_select_safari_tab_with_auth(ref, currentPID, nil, send);
}

static NSAppleEventDescriptor *safari_reply(NSAppleEventDescriptor *value)
{
    NSAppleEventDescriptor *reply = [NSAppleEventDescriptor recordDescriptor];
    if (value) [reply setDescriptor:value forKeyword:keyDirectObject];
    return reply;
}

static void test_safari_tabs(void)
{
    __block unsigned call = 0;
    NSDictionary *inventory = palette_safari_tabs_for(501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        assert(event.eventClass == kAECoreSuite && event.eventID == kAEGetData && timeout > 0);
        NSAppleEventDescriptor *property = [event paramDescriptorForKeyword:keyDirectObject];
        assert(property.descriptorType == typeObjectSpecifier);
        NSAppleEventDescriptor *objects = [property descriptorForKeyword:keyAEContainer];
        assert([objects descriptorForKeyword:keyAEKeyData].descriptorType == typeAbsoluteOrdinal);
        *status = 0;
        NSAppleEventDescriptor *list = [NSAppleEventDescriptor listDescriptor];
        if (call++ == 0) {
            assert([property descriptorForKeyword:keyAEKeyData].typeCodeValue == pID);
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithInt32:22] atIndex:1];
        } else {
            assert([property descriptorForKeyword:keyAEKeyData].typeCodeValue == pName);
            assert([objects descriptorForKeyword:keyAEDesiredClass].typeCodeValue == 'bTab');
            [list insertDescriptor:NSAppleEventDescriptor.nullDescriptor atIndex:1];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithString:@"Background Orchard"] atIndex:2];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithString:@"Another Tab"] atIndex:3];
        }
        return safari_reply(list);
    });
    assert(call == 2 && [inventory[@"tabs"] count] == 2);
    NSArray *ref = inventory[@"tabs"][0][@"ref"];
    assert([ref[2] isEqual:@2]); // A missing title never shifts the original index.
    assert(palette_results(@"", inventory, nil).count == sizeof(palette_commands)/sizeof(*palette_commands));
    NSDictionary *row = palette_results(@"orchrd", inventory, nil).firstObject;
    assert([row[@"title"] isEqual:@"Background Orchard"] && [row[@"subtitle"] hasPrefix:@"Safari Tab"]);
    assert([row[@"arg"] hasPrefix:@"pick:"] && !row[@"alt"]);

    call = 0;
    NSString *failure = palette_select_safari_tab(ref, 501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        assert(timeout > 0);
        *status = 0;
        switch (call++) {
        case 0:
            assert(event.eventID == kAEGetData);
            return safari_reply([NSAppleEventDescriptor descriptorWithString:@"Background Orchard"]);
        case 1: {
            assert(event.eventID == kAESetData);
            NSAppleEventDescriptor *property = [event paramDescriptorForKeyword:keyDirectObject];
            assert([property descriptorForKeyword:keyAEKeyData].typeCodeValue == 'cTab');
            NSAppleEventDescriptor *tab = [event paramDescriptorForKeyword:keyAEData];
            assert([tab descriptorForKeyword:keyAEKeyData].int32Value == 2);
            break;
        }
        case 2: {
            assert(event.eventID == kAESetData);
            NSAppleEventDescriptor *property = [event paramDescriptorForKeyword:keyDirectObject];
            assert([property descriptorForKeyword:keyAEKeyData].typeCodeValue == pIndex);
            break;
        }
        default: assert(event.eventID == kAEActivate); break;
        }
        return safari_reply(nil);
    });
    assert(!failure && call == 4);
    call = 0;
    failure = palette_select_safari_tab(ref, 501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)timeout;
        assert(event.eventID == kAEGetData && call++ == 0);
        *status = 0;
        return safari_reply([NSAppleEventDescriptor descriptorWithString:@"Moved or renamed tab"]);
    });
    assert(call == 1 && [failure containsString:@"Search again"]);

    // Tab activation preflights Automation TCC without prompting or timing out on send.
    __block unsigned authSendCalls = 0;
    failure = palette_select_safari_tab_with_auth(ref, 501,
        ^OSStatus(NSAppleEventDescriptor *target, BOOL ask) {
            (void)target;
            assert(!ask);
            return errAEEventWouldRequireUserConsent;
        },
        ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
            (void)event; (void)timeout; (void)status;
            ++authSendCalls;
            return nil;
        });
    assert(authSendCalls == 0 && [failure containsString:@"Automation"]);

    failure = palette_select_safari_tab_with_auth(ref, 501,
        ^OSStatus(NSAppleEventDescriptor *target, BOOL ask) {
            (void)target; (void)ask;
            return procNotFound;
        },
        ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
            (void)event; (void)timeout; (void)status;
            ++authSendCalls;
            return nil;
        });
    assert(authSendCalls == 0 && [failure containsString:@"Safari changed or quit"]);

    NSDictionary *denied = palette_safari_tabs_for(501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)event; (void)timeout;
        *status = errAEEventNotPermitted;
        return nil;
    });
    assert([denied[@"tabNotice"] containsString:@"Automation"] && !denied[@"tabs"]);
    assert([palette_results(@"balance", denied, nil).firstObject[@"arg"] isEqual:@"balance"]);

    // Non-document Safari windows (e.g. Settings/Downloads) return errAENoSuchObject and must not raise a false error.
    call = 0;
    NSDictionary *settingsOnly = palette_safari_tabs_for(501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)event; (void)timeout;
        if (call++ == 0) {
            *status = 0;
            NSAppleEventDescriptor *list = [NSAppleEventDescriptor listDescriptor];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithInt32:99] atIndex:1];
            return safari_reply(list);
        }
        *status = errAENoSuchObject;
        return nil;
    });
    assert([settingsOnly[@"tabs"] count] == 0 && !settingsOnly[@"tabNotice"]);

    // Partial failure (one window succeeds, second times out) must preserve both tabs and tabNotice.
    call = 0;
    NSDictionary *partial = palette_safari_tabs_for(501, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)event; (void)timeout;
        if (call == 0) {
            ++call; *status = 0;
            NSAppleEventDescriptor *list = [NSAppleEventDescriptor listDescriptor];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithInt32:10] atIndex:1];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithInt32:11] atIndex:2];
            return safari_reply(list);
        }
        if (call++ == 1) {
            *status = 0;
            NSAppleEventDescriptor *list = [NSAppleEventDescriptor listDescriptor];
            [list insertDescriptor:[NSAppleEventDescriptor descriptorWithString:@"First Window Tab"] atIndex:1];
            return safari_reply(list);
        }
        *status = errAETimeout;
        return nil;
    });
    assert([partial[@"tabs"] count] == 1 && [partial[@"tabNotice"] containsString:@"didn’t respond"]);

    // Authorization gating: askUser=NO must never trigger a prompt; askUser=YES notifies around the prompt.
    __block unsigned promptCalls = 0, promptBegins = 0, promptEnds = 0, sendCalls = 0;
    NSDictionary *noPrompt = palette_safari_inventory_with_auth(501, NO, ^(BOOL prompting) {
        (void)prompting; ++promptCalls;
    }, ^OSStatus(NSAppleEventDescriptor *target, BOOL ask) {
        (void)target;
        assert(!ask);
        return errAEEventWouldRequireUserConsent;
    }, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)event; (void)timeout; (void)status;
        ++sendCalls;
        return nil;
    });
    assert([noPrompt[@"tabNotice"] containsString:@"Automation"] && promptCalls == 0 && sendCalls == 0);

    NSDictionary *prompted = palette_safari_inventory_with_auth(501, YES, ^(BOOL prompting) {
        if (prompting) ++promptBegins; else ++promptEnds;
    }, ^OSStatus(NSAppleEventDescriptor *target, BOOL ask) {
        (void)target;
        return ask ? noErr : errAEEventWouldRequireUserConsent;
    }, ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
        (void)event; (void)timeout;
        ++sendCalls; *status = 0;
        return safari_reply([NSAppleEventDescriptor listDescriptor]);
    });
    assert(promptBegins == 1 && promptEnds == 1 && sendCalls == 1 && [prompted[@"tabs"] count] == 0 && !prompted[@"tabNotice"]);

    // Worst-case 1024-char Safari tab title with multi-byte/escaped characters must remain decodable.
    NSMutableString *longTitle = [NSMutableString string];
    for (int i = 0; i < 512; ++i) [longTitle appendString:@"\"語"];
    assert(longTitle.length == 1024);
    NSString *longToken = palette_selection_token(@"tab", @[@501, @22, @2, longTitle], nil);
    NSArray *decodedLong = palette_decode_selection(longToken);
    assert(decodedLong.count == 2 && [decodedLong[1][3] isEqual:longTitle]);
}

static void test_recent_filters_and_marks(void)
{
    NSDictionary *marked = @{@"id": @1, @"pid": @22, @"app": @"Notes", @"title": @"A changed title", @"mark": @"review", @"space": @2};
    NSDictionary *other = @{@"id": @2, @"pid": @22, @"app": @"Notes", @"title": @"Review", @"space": @2};
    NSDictionary *tab = @{@"title": @"Review", @"ref": @[@50, @3, @2, @"Review"]};
    NSDictionary *space = @{@"id": @4, @"index": @2, @"uuid": @"space-uuid", @"label": @"Review"};
    NSArray *windowEntry = palette_recent_entry(palette_selection_token(@"summon", palette_window_ref(marked), nil));
    NSArray *spaceEntry = palette_recent_entry(palette_selection_token(@"space", palette_space_ref(space), nil));
    NSArray *tabEntry = palette_recent_entry(palette_selection_token(@"tab", tab[@"ref"], nil));
    NSArray *movedSpace = palette_recent_entry(palette_selection_token(@"space", @[@4, @6, @"space-uuid"], nil));
    assert([movedSpace isEqual:spaceEntry] && [tabEntry[1] length] == 64 && palette_has_recent_tab(@[tabEntry]));
    assert(!palette_recent_entry(@"balance"));
    NSDictionary *inventory = @{@"windows": @[marked, other], @"spaces": @[space], @"tabs": @[tab],
                                 @"templates": @[@"desk"], @"layout": @"float", @"recents": @[tabEntry, windowEntry, spaceEntry]};
    NSArray *blank = palette_results(@"", inventory, nil);
    assert([blank[0][@"subtitle"] hasPrefix:@"Safari Tab"] && [blank[1][@"title"] isEqual:@"A changed title"]);
    assert([blank[2][@"title"] isEqual:@"Review"] && [blank[3][@"arg"] isEqual:@"focus-left"]);
    assert([palette_results(@"window:review", inventory, nil).firstObject[@"title"] isEqual:@"A changed title"]);
    assert(palette_results(@"TAB:", inventory, nil).count == 1);
    assert(palette_results(@"space:review", inventory, nil).count == 1);
    assert([palette_results(@"template:desk", inventory, nil).firstObject[@"arg"] isEqual:@"template:desk"]);
    assert(!palette_wants_tabs(@"cmd:balance", inventory[@"recents"]) && palette_wants_tabs(@"", inventory[@"recents"]));
    NSDictionary *balance = palette_results(@"cmd:balance", inventory, nil).firstObject;
    assert([balance[@"unavailable"] boolValue] && [balance[@"hint"][@"label"] isEqual:@"Requires a BSP Space"]);
    assert(!palette_unavailable(@"balance", @"bsp") && !palette_unavailable(@"toggle-float", @"float"));
    assert(palette_name_valid(@"note-1", NO) && !palette_name_valid(@"note.1", NO));
    assert(palette_name_valid(@"snapshot.1", YES) && !palette_name_valid(@"../snapshot", YES));

    // Pruning stale Safari tab recents removes dead/closed tabs while preserving live tabs and non-tab entries.
    NSArray *deadTabEntry = palette_recent_entry(palette_selection_token(@"tab", @[@999, @1, @1, @"Old Tab"], nil));
    NSArray *pruned = palette_filter_stale_tab_recents(@[deadTabEntry, tabEntry, windowEntry, spaceEntry], @[tab]);
    assert(pruned.count == 3 && ![pruned containsObject:deadTabEntry] && [pruned containsObject:tabEntry]);
    NSArray *allDead = palette_filter_stale_tab_recents(@[deadTabEntry, windowEntry], @[]);
    assert(allDead.count == 1 && [allDead[0] isEqual:windowEntry] && !palette_has_recent_tab(allDead));
}

static void test_template_preview(void)
{
    __block NSDictionary *space = @{@"id": @88, @"index": @3, @"uuid": @"workspace"};
    __block NSDictionary *plan = @{@"applicable": @YES, @"layout": @"bsp", @"windows": @[@42],
                                   @"slots": @[@{@"window": @42, @"status": @"matched"}]};
    __block NSData *file = [@"original template bytes" dataUsingEncoding:NSUTF8StringEncoding];
    __block unsigned applied = 0;
    PaletteTemplateRead readTemplate = ^NSData *(NSString *name) { assert([name isEqual:@"desk"]); return file; };
    PaletteRequest request = ^NSData *(NSArray<NSString *> *args, uint32_t timeout, NSString **error) {
        (void)timeout; (void)error;
        id reply;
        if ([args[0] isEqual:@"query"]) {
            reply = [args[1] isEqual:@"--spaces"] ? space : @[@{@"id": @42, @"title": @"Inbox"}];
        } else if ([args[2] isEqual:@"--preview-template"]) {
            assert(([args isEqual:@[@"space", @"3", @"--preview-template", @"desk"]]));
            reply = plan;
        } else {
            assert(([args isEqual:@[@"space", @"3", @"--apply-template", @"desk", @"--if-sid", @"88"]]));
            ++applied;
            reply = @{@"changed": @YES};
        }
        return [NSJSONSerialization dataWithJSONObject:reply options:0 error:NULL];
    };
    NSString *error = nil;
    NSDictionary *preview = palette_template_preview_with_reader(request, @"desk", &error, readTemplate);
    assert(preview && !error && !applied && [palette_template_description(preview) containsString:@"Inbox"]);
    assert(!palette_template_apply_with_reader(request, preview, readTemplate) && applied == 1);
    plan = @{@"applicable": @YES, @"layout": @"bsp", @"windows": @[@43]};
    assert([palette_template_apply_with_reader(request, preview, readTemplate) containsString:@"preview changed"] && applied == 1);
    file = [@"edited template bytes" dataUsingEncoding:NSUTF8StringEncoding];
    assert([palette_template_apply_with_reader(request, preview, readTemplate) containsString:@"template or active Space changed"] && applied == 1);
}

static void test_source_labels_and_failures(void)
{
    PaletteRequest request = ^NSData *(NSArray<NSString *> *args, uint32_t timeout, NSString **error) {
        (void)timeout;
        if ([args[1] isEqual:@"--windows"]) {
            if (error) *error = @"Yabai could not retrieve windows.";
            return nil;
        }
        return [NSJSONSerialization dataWithJSONObject:@[@{@"id": @7, @"index": @2, @"label": @"Work"}] options:0 error:NULL];
    };
    NSMutableDictionary *inventory = [NSMutableDictionary dictionaryWithDictionary:palette_inventory(request)];
    inventory[@"tabNotice"] = @"Allow Safari Automation.";
    assert(inventory[@"windowNotice"] && !inventory[@"spaceNotice"]);
    NSDictionary *response = [NSJSONSerialization JSONObjectWithData:palette_alfred_json(@"work", inventory, nil) options:0 error:NULL];
    NSArray *items = response[@"items"];
    assert([items[0][@"title"] isEqual:@"Work"] && [items[0][@"subtitle"] hasPrefix:@"Space 2"]);
    assert([items[items.count-2][@"title"] isEqual:@"Windows unavailable"] && ![items[items.count-2][@"valid"] boolValue]);
    assert([items.lastObject[@"title"] isEqual:@"Safari tabs unavailable"] && ![items.lastObject[@"valid"] boolValue]);
    assert(palette_source_issues(@"space:work", inventory).count == 0);
    assert(palette_source_issues(@"window:", inventory).count == 1);
    assert([palette_labeled_detail(@"Window", @"Mail · Space 2") isEqual:@"Window · Mail · Space 2"]);
    assert([palette_labeled_detail(@"Safari Tab", @"Safari Tab · Window 1") isEqual:@"Safari Tab · Window 1"]);
}

// Opt in on a Mac with a WindowServer session. No window is shown.
static void test_row_layout(void)
{
    [NSApplication sharedApplication];
    YabaiCommandPalette *controller = [[[YabaiCommandPalette alloc] init] autorelease];
    controller.shortcuts = @{@"focus-right": @{@"label": @"⌃L · ⌥L", @"tooltip": @"Shortcut details"}};
    controller.results = palette_results(@"focus east", nil, controller.shortcuts);
    NSScrollView *scroll = palette_results_view(NSMakeRect(0, 0, 516, 298), controller);
    NSTableView *table = controller.table;
    [table reloadData];
    assert(table.numberOfColumns == 1 && table.rowHeight == 30);
    NSRect frame = [table frameOfCellAtColumn:0 row:0];
    assert(NSWidth(frame) > 0 && NSMaxX(frame) <= NSWidth(scroll.contentView.bounds));
    NSTableCellView *cell = (NSTableCellView *)[controller tableView:table viewForTableColumn:table.tableColumns[0] row:0];
    cell.frame = frame;
    [cell layoutSubtreeIfNeeded];
    NSTextField *title = cell.textField;
    NSTextField *keys = (NSTextField *)cell.subviews[1];
    assert(NSContainsRect(cell.bounds, title.frame) && NSContainsRect(cell.bounds, keys.frame));
    assert(fabs(NSMinX(keys.frame) - NSMaxX(title.frame) - 20) < 1);
    assert(fabs(NSWidth(title.frame) - NSWidth(keys.frame)) <= 1);
    assert(fabs(NSMidY(title.frame) - NSMidY(keys.frame)) < 1);
    assert(NSWidth(keys.frame) >= keys.intrinsicContentSize.width - 1);
    assert(keys.alignment == NSTextAlignmentRight && [keys.toolTip isEqual:@"Shortcut details"]);
    assert(title.font.pointSize == 16 && keys.font.pointSize == 14);

    NSTableCellView *shortTitle = palette_result_cell(@"Balance Space", @"yabai -m space --balance", @{@"label": @"⌃B"});
    shortTitle.frame = frame;
    [shortTitle layoutSubtreeIfNeeded];
    assert(fabs(NSMinX(shortTitle.subviews[1].frame) - NSMinX(keys.frame)) < 1);

    NSString *longChords = @"⌃⌥⇧⌘L · R⌘⇥ · L⌃⌫ · ⇧Keypad + · ⌥L";
    cell = palette_result_cell(@"Focus Window Right", nil, @{@"label": longChords, @"tooltip": longChords});
    cell.frame = NSMakeRect(0, 0, 156, 25);
    [cell layoutSubtreeIfNeeded];
    title = cell.textField;
    keys = (NSTextField *)cell.subviews[1];
    if (!NSContainsRect(cell.bounds, title.frame) || !NSContainsRect(cell.bounds, keys.frame))
        NSLog(@"Narrow palette row: cell %@, title %@, keys %@", NSStringFromRect(cell.bounds), NSStringFromRect(title.frame), NSStringFromRect(keys.frame));
    assert(NSContainsRect(cell.bounds, title.frame) && NSContainsRect(cell.bounds, keys.frame));
    assert(NSMaxX(title.frame) < NSMinX(keys.frame));
    assert(NSWidth(keys.frame) < keys.intrinsicContentSize.width);
    assert(keys.lineBreakMode == NSLineBreakByTruncatingTail && [keys.toolTip isEqual:longChords]);

    controller.emptyState = [NSTextField labelWithString:@"No matching yabai commands"];
    [controller refilter:@"no such command"];
    assert(controller.results.count == 0 && !controller.emptyState.hidden);
    [controller refilter:@"focus east"];
    assert(controller.results.count == 1 && controller.emptyState.hidden);
    controller.scroll = scroll;
    controller.resultsFrame = scroll.frame;
    controller.notice = [NSTextField labelWithString:@""];
    [controller displayNotice:@"Could not run the command.\nTry another layout."];
    assert(!controller.notice.hidden && [controller.notice.stringValue isEqual:@"Could not run the command. Try another layout."]);
    assert(NSHeight(scroll.frame) == NSHeight(controller.resultsFrame) - 24 && controller.results.count == 1);
    [controller refilter:@"focus east"];
    assert(controller.notice.hidden && NSEqualRects(scroll.frame, controller.resultsFrame));

    NSDictionary *late = @{@"windows": @[@{@"id": @24, @"pid": @9, @"title": @"Balance", @"app": @"Notes"}]};
    [controller refilter:@"balance"];
    assert([controller.results[0][@"arg"] isEqual:@"balance"] && !controller.pickedIdentifier);
    [controller moveSelectionBy:-1]; // Intent is explicit even if Up cannot move row zero.
    assert([controller.pickedIdentifier isEqual:@"balance"]);
    controller.inventory = late;
    [controller refreshResults];
    assert(table.selectedRow > 0 && [controller.results[(NSUInteger)table.selectedRow][@"arg"] isEqual:@"balance"]);
    [controller refilter:@"balance"];
    assert(table.selectedRow == 0 && !controller.pickedIdentifier && [controller.results[0][@"arg"] hasPrefix:@"pick:"]);
    [controller rememberTablePick:nil]; // A click on the already-selected first row.
    NSString *pick = [[controller.pickedIdentifier copy] autorelease];
    controller.inventory = @{@"windowNotice": @"The daemon could not list windows."};
    [controller refreshResults];
    assert(table.selectedRow == -1 && [controller.pickedIdentifier isEqual:pick]);
    assert([controller.notice.stringValue isEqual:@"Windows unavailable"] && controller.results.count != 0);
    [controller choose:nil];
    assert([controller.notice.stringValue containsString:@"no longer available"] && !controller.busy);
    controller.inventory = late;
    [controller refreshResults];
    assert(table.selectedRow == 0 && [controller.results[0][@"arg"] isEqual:pick]);

    // Action errors invalidate both base and Safari inventory so "Search again" reloads Safari tabs.
    NSTextField *searchField = [[[NSTextField alloc] initWithFrame:NSZeroRect] autorelease];
    NSTextView *editorView = [[[NSTextView alloc] initWithFrame:NSZeroRect] autorelease];
    NSWindow *dummyWindow = [[[NSWindow alloc] initWithContentRect:NSZeroRect styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:YES] autorelease];
    controller.search = searchField;
    controller.safariInventory = @{@"tabs": @[@{@"title": @"Stale Tab", @"ref": @[@1, @2, @3, @"Stale Tab"]}]};
    controller.busy = YES;
    searchField.editable = NO;
    assert([controller control:searchField textView:editorView doCommandBySelector:@selector(cancelOperation:)]);
    assert([controller control:searchField textView:editorView doCommandBySelector:@selector(insertNewline:)]);
    assert(![controller windowShouldClose:dummyWindow]);
    [controller finishAction:@"pick:x" error:@"That Safari tab moved, closed, or changed title. Search again." overview:nil];
    assert(!controller.busy && searchField.editable && !controller.inventory && !controller.safariInventory);
    assert([controller.notice.stringValue containsString:@"Search again"]);
}

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        CFDictionaryRef guiSession = CGSessionCopyCurrentDictionary();
        BOOL hasGUI = guiSession != NULL;
        if (guiSession) CFRelease(guiSession);
        if ((argc == 2 && !strcmp(argv[1], "--layout")) || hasGUI) test_row_layout();
        // Compile the AppKit picker without opening a window in the test suite.
        (void) palette_pick;
        const struct palette_command *focus = palette_find("focus-right");
        assert(focus && palette_argc(focus) == 4 && !strcmp(focus->argv[3], "east"));
        assert([palette_subtitle(focus) isEqualToString:@"yabai -m window --focus east"]);
        assert(!palette_find("focus-right; echo no"));
        assert(!palette_find("--focus"));
        NSArray *east = palette_results(@"\n East FOCUS\t", nil, nil);
        assert(east.count == 1 && [east[0][@"arg"] isEqual:@"focus-right"]);
        assert(palette_results(@"send next desktop", nil, nil).count == 1);
        assert(palette_results(@"; echo no", nil, nil).count == 0);
        assert([palette_results(@"fcs rght", nil, nil).firstObject[@"arg"] isEqual:@"focus-right"]);
        assert([palette_results(@"fwrit", nil, nil).firstObject[@"arg"] isEqual:@"focus-right"]);
        assert([palette_results(@"SCROLNG", nil, nil).firstObject[@"arg"] isEqual:@"layout-scrolling"]);
        assert([palette_results(@"floát", nil, nil).firstObject[@"arg"] isEqual:palette_results(@"float", nil, nil).firstObject[@"arg"]]);
        assert([palette_results(@"reload", nil, nil).firstObject[@"arg"] isEqual:@"reload"]);
        assert([palette_results(@"overview", nil, nil).firstObject[@"arg"] isEqual:@"overview"]);
        assert(palette_term_score(@"col", @"columns") > palette_term_score(@"col", @"scrolling"));
        assert(palette_term_score(@"clm", @"columns") > 0);
        // Unicode scalars: single emoji must not split surrogate pairs to match unrelated emojis;
        // NFD Hangul (macOS filenames) must match NFC IME queries identically.
        assert(palette_term_score(@"🔥", @"😀 test") == 0);
        assert(palette_term_score(@"🔥", @"😀 🔥 test") > 0);
        NSString *nfcHangul = @"한글문서";
        NSString *nfdHangul = [nfcHangul decomposedStringWithCanonicalMapping];
        assert(![nfcHangul isEqualToString:nfdHangul]);
        assert(palette_match_score(palette_terms(nfcHangul), @[nfdHangul]) >= 1200);
        assert(palette_match_score(palette_terms(nfdHangul), @[nfcHangul]) >= 1200);
        // Query length and term count are bounded.
        NSMutableString *manyTerms = [NSMutableString string];
        for (int i = 0; i < 40; ++i) [manyTerms appendString:@"a "];
        assert(palette_terms(manyTerms).count == 16);
        NSString *hugeQuery = [@"" stringByPaddingToLength:500 withString:@"x" startingAtIndex:0];
        assert([palette_terms(hugeQuery).firstObject length] == 256);
        // Malformed tab refs must be rejected by palette_recent_entry_for.
        assert(!palette_recent_entry_for(@"tab", @[@0, @1, @1, @"Bad PID"]));
        assert(!palette_recent_entry_for(@"tab", @[@1, @1, @1, @""]));
        assert(!palette_recent_entry_for(@"tab", @[@1, @1, @1, NSNull.null]));
        assert(!palette_recent_entry_for(@"tab", @[@1, @1, @1, [[[NSObject alloc] init] autorelease]]));
        assert(palette_recent_entry_for(@"tab", @[@1, @2, @3, @"Valid Tab"]) != nil);
        // Null error / nil request guards and symlinked templates directory rejection.
        assert(!palette_template_preview_with_reader(nil, @"demo", NULL, ^NSData *(NSString *n) { (void)n; return nil; }));
        assert(!palette_template_plan(nil, @[@1, @1, @""], @"demo", NULL));
        char tmpRoot[] = "/tmp/yabai-tpl-sym-XXXXXX";
        assert(mkdtemp(tmpRoot) != NULL);
        NSString *rootStr = @(tmpRoot);
        NSString *targetDir = [rootStr stringByAppendingPathComponent:@"real-templates"];
        NSString *yabaiDir = [rootStr stringByAppendingPathComponent:@"Library/Application Support/yabai"];
        NSFileManager *fm = [NSFileManager defaultManager];
        assert([fm createDirectoryAtPath:targetDir withIntermediateDirectories:YES attributes:nil error:NULL]);
        assert([fm createDirectoryAtPath:yabaiDir withIntermediateDirectories:YES attributes:nil error:NULL]);
        assert([@"{\"version\":1}" writeToFile:[targetDir stringByAppendingPathComponent:@"work.json"] atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
        assert([fm createSymbolicLinkAtPath:[yabaiDir stringByAppendingPathComponent:@"templates"] withDestinationPath:targetDir error:NULL]);
        assert(palette_template_names_under(tmpRoot).count == 0);
        assert(palette_template_bytes_under(tmpRoot, @"work") == nil);
        [fm removeItemAtPath:rootStr error:NULL];
        // Repetitive 1024-char titles must score deterministically without quadratic stalls.
        NSString *longField = [[@"" stringByPaddingToLength:1023 withString:@"a" startingAtIndex:0] stringByAppendingString:@"z"];
        assert(palette_term_score(@"az", longField) > 0);
        assert(palette_term_score(@"aq", longField) == 0);
        test_shortcuts();
        test_unified_results_and_actions();
        test_safari_tabs();
        test_recent_filters_and_marks();
        test_template_preview();
        test_source_labels_and_failures();
        // Verify controller error invalidation, stale-generation rejection, busy-state deferral,
        // and resign-suppression / automation-prompt counter guards.
        YabaiCommandPalette *controller = [[[YabaiCommandPalette alloc] init] autorelease];
        NSUInteger staleGen = controller.inventoryGeneration;
        controller.inventory = @{@"windows": @[]};
        controller.safariInventory = @{@"tabs": @[@{@"title": @"Stale", @"ref": @[@1, @2, @3, @"Stale"]}]};
        controller.loading = YES;
        controller.loadingTabs = YES;
        controller.busy = YES;
        // applyInventory while busy must not start loadTabsIfNeeded.
        controller.query = @"tab:docs";
        controller.request = ^NSData *(NSArray<NSString *> *a, uint32_t t, NSString **e) { (void)a; (void)t; (void)e; return nil; };
        controller.safariInventory = nil;
        controller.loadingTabs = NO;
        [controller applyInventory:@{@"windows": @[]} tabs:NO generation:staleGen];
        assert(!controller.loadingTabs);
        controller.suppressingResign = YES;
        controller.busy = NO;
        [controller windowDidResignKey:[NSNotification notificationWithName:NSWindowDidResignKeyNotification object:nil]]; // Must not abortModal while suppressingResign is active.
        assert(controller.suppressingResign);
        [controller endResignSuppressionForToken:controller.resignSuppressToken];
        assert(!controller.suppressingResign);
        controller.busy = YES;
        controller.safariInventory = @{@"tabs": @[@{@"title": @"Stale", @"ref": @[@1, @2, @3, @"Stale"]}]};
        [controller finishAction:@"pick:x" error:@"Search again." overview:nil];
        assert(!controller.busy && !controller.loadingTabs &&
               !controller.inventory && !controller.safariInventory &&
               controller.inventoryGeneration == staleGen + 1 &&
               [controller.actionNotice isEqual:@"Search again."]);
        // Pre-error in-flight loads must be discarded rather than repopulating stale state.
        controller.request = nil;
        [controller applyInventory:@{@"windows": @[]} tabs:NO generation:staleGen];
        [controller applyInventory:@{@"tabs": @[]} tabs:YES generation:staleGen];
        assert(!controller.inventory && !controller.safariInventory);
        [controller applyInventory:@{@"windows": @[]} tabs:NO generation:controller.inventoryGeneration];
        assert(controller.inventory != nil);

        NSDictionary *response = [NSJSONSerialization JSONObjectWithData:palette_alfred_json(@"", nil, nil) options:0 error:NULL];
        assert([response[@"skipknowledge"] boolValue]);
        NSArray *items = response[@"items"];
        assert(items.count == sizeof(palette_commands)/sizeof(*palette_commands));
        NSMutableSet *ids = [NSMutableSet set];
        for (NSDictionary *item in items) {
            NSString *identifier = item[@"arg"];
            const struct palette_command *command = palette_find(identifier.UTF8String);
            assert(command && [item[@"uid"] isEqual:identifier] && ![ids containsObject:identifier]);
            assert([item[@"subtitle"] isEqual:palette_labeled_detail(@"Command", palette_subtitle(command))]);
            assert(!strcmp(command->argv[0], "-m"));
            [ids addObject:identifier];
        }
        response = [NSJSONSerialization JSONObjectWithData:palette_alfred_json(@"no such command", nil, nil) options:0 error:NULL];
        assert([response[@"items"] count] == 1 && !response[@"items"][0][@"arg"]);
        assert(![response[@"items"][0][@"valid"] boolValue]);
    }
    puts("command palette tests passed");
}
