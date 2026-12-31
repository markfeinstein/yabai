// Ask the running Safari process for tab titles through its public Apple Events
// dictionary. Do not read URLs, page content, or browser files.
typedef NSAppleEventDescriptor *(^PaletteSafariSend)(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status);
typedef OSStatus (^PaletteSafariAuthorize)(NSAppleEventDescriptor *target, BOOL askUser);

static NSAppleEventDescriptor *palette_safari_specifier(DescType desired, NSAppleEventDescriptor *container,
                                                        OSType form, NSAppleEventDescriptor *selection)
{
    NSAppleEventDescriptor *record = [NSAppleEventDescriptor recordDescriptor];
    [record setDescriptor:[NSAppleEventDescriptor descriptorWithTypeCode:desired] forKeyword:keyAEDesiredClass];
    [record setDescriptor:container forKeyword:keyAEContainer];
    [record setDescriptor:[NSAppleEventDescriptor descriptorWithEnumCode:form] forKeyword:keyAEKeyForm];
    [record setDescriptor:selection forKeyword:keyAEKeyData];
    return [record coerceToDescriptorType:typeObjectSpecifier];
}

static NSAppleEventDescriptor *palette_safari_all(DescType desired, NSAppleEventDescriptor *container)
{
    const OSType all = kAEAll;
    NSAppleEventDescriptor *ordinal = [NSAppleEventDescriptor descriptorWithDescriptorType:typeAbsoluteOrdinal bytes:&all length:sizeof(all)];
    return palette_safari_specifier(desired, container, formAbsolutePosition, ordinal);
}

static NSAppleEventDescriptor *palette_safari_property(OSType property, NSAppleEventDescriptor *container)
{
    return palette_safari_specifier(typeProperty, container, formPropertyID, [NSAppleEventDescriptor descriptorWithTypeCode:property]);
}

static NSAppleEventDescriptor *palette_safari_window(int32_t wid)
{
    return palette_safari_specifier(cWindow, NSAppleEventDescriptor.nullDescriptor, formUniqueID,
                                   [NSAppleEventDescriptor descriptorWithInt32:wid]);
}

static NSAppleEventDescriptor *palette_safari_send(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status)
{
    NSError *error = nil;
    NSAppleEventDescriptor *reply = [event sendEventWithOptions:NSAppleEventSendWaitForReply | NSAppleEventSendNeverInteract | kAEDontReconnect
                                                        timeout:timeout error:&error];
    if (!reply) { *status = error ? error.code : errAEEventFailed; return nil; }
    *status = [reply paramDescriptorForKeyword:keyErrorNumber].int32Value;
    return *status ? nil : reply;
}

static NSAppleEventDescriptor *palette_safari_event(PaletteSafariSend send, NSAppleEventDescriptor *target,
    AEEventClass suite, AEEventID command, NSAppleEventDescriptor *object, NSAppleEventDescriptor *value,
    NSTimeInterval timeout, NSInteger *status)
{
    if ((command == kAEGetData || command == kAESetData) && !object) { *status = errAEEventFailed; return nil; }
    if (command == kAESetData && !value) { *status = errAEEventFailed; return nil; }
    NSAppleEventDescriptor *event = [NSAppleEventDescriptor appleEventWithEventClass:suite eventID:command
        targetDescriptor:target returnID:kAutoGenerateReturnID transactionID:kAnyTransactionID];
    if (!event) { *status = errAEEventFailed; return nil; }
    if (object) [event setParamDescriptor:object forKeyword:keyDirectObject];
    if (value) [event setParamDescriptor:value forKeyword:keyAEData];
    return send(event, timeout, status);
}

static NSAppleEventDescriptor *palette_safari_get(PaletteSafariSend send, NSAppleEventDescriptor *target,
    OSType property, NSAppleEventDescriptor *object, NSTimeInterval timeout, NSInteger *status)
{
    if (!object) { *status = errAEEventFailed; return nil; }
    NSAppleEventDescriptor *reply = palette_safari_event(send, target, kAECoreSuite, kAEGetData,
        palette_safari_property(property, object), nil, timeout, status);
    return [reply paramDescriptorForKeyword:keyDirectObject];
}

static NSString *palette_safari_error(NSInteger code)
{
    if (code == errAEEventNotPermitted || code == errAEEventWouldRequireUserConsent)
        return @"Allow Safari access for the requesting app in System Settings → Privacy & Security → Automation.";
    if (code == errAETimeout) return @"Safari didn’t respond in time. Reopen the palette to try again.";
    return @"Couldn’t read or select Safari tabs.";
}

static NSString *palette_safari_title(NSAppleEventDescriptor *descriptor)
{
    if (!descriptor || descriptor.descriptorType == typeNull || descriptor.descriptorType == typeType) return nil;
    NSString *title = descriptor.stringValue;
    return title.length && title.length <= 1024 ? title : nil;
}

static NSDictionary *palette_safari_tabs_for(pid_t pid, PaletteSafariSend send)
{
    NSAppleEventDescriptor *target = [NSAppleEventDescriptor descriptorWithProcessIdentifier:pid];
    NSMutableArray *tabs = [NSMutableArray array];
    NSInteger code = 0;
    NSTimeInterval deadline = NSProcessInfo.processInfo.systemUptime + 1.5;
    NSAppleEventDescriptor *windows = palette_safari_get(send, target, pID,
        palette_safari_all(cWindow, NSAppleEventDescriptor.nullDescriptor), 0.8, &code);
    if (windows.descriptorType != typeAEList) return @{@"tabNotice": palette_safari_error(code)};
    NSString *notice = nil;

    for (NSInteger w = 1; w <= windows.numberOfItems && tabs.count < 1500; ++w) {
        NSTimeInterval remaining = deadline - NSProcessInfo.processInfo.systemUptime;
        if (remaining <= 0) { notice = palette_safari_error(errAETimeout); break; }
        int32_t wid = [windows descriptorAtIndex:w].int32Value;
        if (wid <= 0) continue;
        // A list preserves the index of a missing title. Do not query the
        // current tab or Safari's document objects, which omit background tabs.
        NSAppleEventDescriptor *names = palette_safari_get(send, target, pName,
            palette_safari_all('bTab', palette_safari_window(wid)), MIN(remaining, 0.7), &code);
        if (names.descriptorType != typeAEList) {
            if (code == errAEEventNotPermitted || code == errAEEventWouldRequireUserConsent)
                return @{@"tabNotice": palette_safari_error(code)};
            // Non-document windows (Settings, Downloads, Web Inspector) do not expose tabs.
            if (code == errAENoSuchObject || code == errAEEventNotHandled || code == errAEBadKeyForm) continue;
            notice = palette_safari_error(code);
            continue;
        }
        for (NSInteger t = 1; t <= names.numberOfItems && t <= INT_MAX && tabs.count < 1500; ++t) {
            NSString *title = palette_safari_title([names descriptorAtIndex:t]);
            if (!title) continue;
            [tabs addObject:@{@"title": title, @"window-index": @(w), @"ref": @[@(pid), @(wid), @(t), title]}];
        }
    }
    if (notice) return tabs.count ? @{@"tabs": tabs, @"tabNotice": notice} : @{@"tabNotice": notice};
    return @{@"tabs": tabs};
}

static pid_t palette_safari_pid(void)
{
    for (NSRunningApplication *app in [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.Safari"])
        if (!app.terminated && app.processIdentifier > 0) return app.processIdentifier;
    return 0;
}

static NSDictionary *palette_safari_inventory_with_auth(pid_t pid, BOOL askUser, void (^willPrompt)(BOOL prompting),
                                                        PaletteSafariAuthorize authorize, PaletteSafariSend send)
{
    if (!pid) return @{};
    NSAppleEventDescriptor *target = [NSAppleEventDescriptor descriptorWithProcessIdentifier:pid];
    if (!target) return @{};
    OSStatus permission = authorize(target, NO);
    if (permission == procNotFound) return @{};
    if (permission == errAEEventWouldRequireUserConsent) {
        if (!askUser) return @{@"tabNotice": palette_safari_error(permission)};
        if (willPrompt) willPrompt(YES);
        permission = authorize(target, YES);
        if (willPrompt) willPrompt(NO);
    }
    if (permission == procNotFound) return @{};
    if (permission != noErr) return @{@"tabNotice": palette_safari_error(permission)};
    return palette_safari_tabs_for(pid, send);
}

static NSDictionary *palette_safari_inventory_with_options(BOOL askUser, void (^willPrompt)(BOOL prompting))
{
    pid_t pid = palette_safari_pid();
    return palette_safari_inventory_with_auth(pid, askUser, willPrompt,
        ^OSStatus(NSAppleEventDescriptor *target, BOOL prompt) {
            return AEDeterminePermissionToAutomateTarget(target.aeDesc, kAECoreSuite, kAEGetData, prompt);
        },
        ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
            return palette_safari_send(event, timeout, status);
        });
}

static NSString *palette_select_safari_tab_with_auth(NSArray *ref, pid_t currentPID,
                                                     PaletteSafariAuthorize authorize, PaletteSafariSend send)
{
    if (!palette_valid_tab_ref(ref))
        return @"Invalid Safari tab selection.";
    if ([ref[0] intValue] != currentPID) return @"Safari changed or quit. Search for the tab again.";
    NSAppleEventDescriptor *target = [NSAppleEventDescriptor descriptorWithProcessIdentifier:currentPID];
    if (!target) return @"Safari changed or quit. Search for the tab again.";
    if (authorize) {
        OSStatus permission = authorize(target, NO);
        if (permission == procNotFound) return @"Safari changed or quit. Search for the tab again.";
        if (permission != noErr) return palette_safari_error(permission);
    }
    NSAppleEventDescriptor *window = palette_safari_window([ref[1] intValue]);
    if (!window) return @"Couldn’t identify the Safari window.";
    NSAppleEventDescriptor *tab = palette_safari_specifier('bTab', window, formAbsolutePosition,
        [NSAppleEventDescriptor descriptorWithInt32:[ref[2] intValue]]);
    NSInteger code = 0;
    NSString *title = palette_safari_title(palette_safari_get(send, target, pName, tab, 1.0, &code));
    if (code == errAEEventNotPermitted || code == errAEEventWouldRequireUserConsent || code == errAETimeout)
        return palette_safari_error(code);
    if (![title isEqual:ref[3]]) return @"That Safari tab moved, closed, or changed title. Search again.";

    if (!palette_safari_event(send, target, kAECoreSuite, kAESetData, palette_safari_property('cTab', window), tab, 1.0, &code) ||
        !palette_safari_event(send, target, kAECoreSuite, kAESetData, palette_safari_property(pIndex, window),
                              [NSAppleEventDescriptor descriptorWithInt32:1], 1.0, &code) ||
        !palette_safari_event(send, target, kAEMiscStandards, kAEActivate, nil, nil, 1.0, &code)) return palette_safari_error(code);
    return nil;
}

static NSString *palette_activate_safari_tab(NSArray *ref)
{
    return palette_select_safari_tab_with_auth(ref, palette_safari_pid(),
        ^OSStatus(NSAppleEventDescriptor *target, BOOL prompt) {
            return AEDeterminePermissionToAutomateTarget(target.aeDesc, kAECoreSuite, kAEGetData, prompt);
        },
        ^NSAppleEventDescriptor *(NSAppleEventDescriptor *event, NSTimeInterval timeout, NSInteger *status) {
            return palette_safari_send(event, timeout, status);
        });
}
