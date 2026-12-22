#define HOTKEY_CHEAT_SHEET_SECONDS 20.0

static int hotkey_ansi_keycode_for_character(UniChar character);

static NSString *hotkey_cheat_sheet_key_label(uint16_t keycode, const UCKeyboardLayout *layout, UInt32 keyboard_type)
{
    static NSString *const labels[] = {
        [kVK_Space] = @"Space", [kVK_Return] = @"Return", [kVK_Tab] = @"Tab", [kVK_Escape] = @"Esc",
        [kVK_Delete] = @"Backspace", [kVK_ForwardDelete] = @"Delete",
        [kVK_LeftArrow] = @"←", [kVK_RightArrow] = @"→", [kVK_UpArrow] = @"↑", [kVK_DownArrow] = @"↓",
        [kVK_Home] = @"Home", [kVK_End] = @"End", [kVK_PageUp] = @"Page Up", [kVK_PageDown] = @"Page Down",
        [kVK_F1] = @"F1", [kVK_F2] = @"F2", [kVK_F3] = @"F3", [kVK_F4] = @"F4", [kVK_F5] = @"F5",
        [kVK_F6] = @"F6", [kVK_F7] = @"F7", [kVK_F8] = @"F8", [kVK_F9] = @"F9", [kVK_F10] = @"F10",
        [kVK_F11] = @"F11", [kVK_F12] = @"F12", [kVK_F13] = @"F13", [kVK_F14] = @"F14", [kVK_F15] = @"F15",
        [kVK_F16] = @"F16", [kVK_F17] = @"F17", [kVK_F18] = @"F18", [kVK_F19] = @"F19", [kVK_F20] = @"F20",
        [kVK_ANSI_Keypad0] = @"Keypad 0", [kVK_ANSI_Keypad1] = @"Keypad 1", [kVK_ANSI_Keypad2] = @"Keypad 2",
        [kVK_ANSI_Keypad3] = @"Keypad 3", [kVK_ANSI_Keypad4] = @"Keypad 4", [kVK_ANSI_Keypad5] = @"Keypad 5",
        [kVK_ANSI_Keypad6] = @"Keypad 6", [kVK_ANSI_Keypad7] = @"Keypad 7", [kVK_ANSI_Keypad8] = @"Keypad 8",
        [kVK_ANSI_Keypad9] = @"Keypad 9", [kVK_ANSI_KeypadDecimal] = @"Keypad .", [kVK_ANSI_KeypadPlus] = @"Keypad +",
        [kVK_ANSI_KeypadMinus] = @"Keypad −", [kVK_ANSI_KeypadMultiply] = @"Keypad ×", [kVK_ANSI_KeypadDivide] = @"Keypad ÷",
        [kVK_ANSI_KeypadEnter] = @"Keypad Enter", [kVK_ANSI_KeypadEquals] = @"Keypad =", [kVK_ANSI_KeypadClear] = @"Keypad Clear"
    };
    if (keycode < array_count(labels) && labels[keycode]) return labels[keycode];
    if (keycode >= 128) return nil;

    if (layout) {
        UInt32 dead_key_state = 0;
        UniChar output[4] = {0};
        UniCharCount count = 0;
        OSStatus status = UCKeyTranslate(layout, keycode, kUCKeyActionDown, 0, keyboard_type,
                                         kUCKeyTranslateNoDeadKeysBit, &dead_key_state,
                                         array_count(output), &count, output);
        if (status == noErr && count == 1 && ![[NSCharacterSet controlCharacterSet] characterIsMember:output[0]]) {
            return [[NSString stringWithCharacters:output length:1] uppercaseString];
        }
    } else {
        static const char ansi[] = "abcdefghijklmnopqrstuvwxyz0123456789-=[];'\\,./`";
        for (size_t i = 0; i < sizeof(ansi) - 1; ++i) {
            if (hotkey_ansi_keycode_for_character((UniChar)ansi[i]) == keycode) {
                return [NSString stringWithFormat:@"%c", toupper(ansi[i])];
            }
        }
    }
    return nil;
}

static NSString *hotkey_cheat_sheet_chord(NSDictionary *keystroke, NSString *(^key_label)(uint16_t))
{
    uint16_t keycode = [keystroke[@"keycode"] unsignedShortValue];
    NSString *label = key_label(keycode);
    NSString *physical = [NSString stringWithFormat:@"0x%02x", (unsigned int)keycode];
    NSArray *parts = [keystroke[@"modifiers"] arrayByAddingObject:label ?: physical];
    NSString *chord = [parts componentsJoinedByString:@"+"];
    return label ? [NSString stringWithFormat:@"%@ (%@)", chord, physical] : chord;
}

static NSString *hotkey_cheat_sheet_inline(NSString *text)
{
    return [[text componentsSeparatedByCharactersInSet:[NSCharacterSet controlCharacterSet]] componentsJoinedByString:@" "];
}

static NSString *hotkey_cheat_sheet_action(NSDictionary *action, NSString *(^key_label)(uint16_t))
{
    NSArray *arguments = action[@"arguments"];
    if (arguments) return [@"yabai " stringByAppendingString:[arguments componentsJoinedByString:@" "]];
    if (action[@"keycode"]) return [@"send " stringByAppendingString:hotkey_cheat_sheet_chord(action, key_label)];

    NSString *type = [action[@"type"] stringByReplacingOccurrencesOfString:@"_" withString:@" "];
    NSMutableArray *parts = [NSMutableArray arrayWithObject:type];
    for (NSString *parameter in @[@"direction", @"layout", @"index", @"handle", @"dx", @"dy", @"delta", @"degrees", @"label", @"bundle_id"]) {
        if (action[parameter]) [parts addObject:[action[parameter] description]];
    }
    if ([action[@"robust"] boolValue]) [parts addObject:@"(robust)"];
    return [parts componentsJoinedByString:@" "];
}

static NSString *hotkey_cheat_sheet_behavior(NSDictionary *item, NSString *(^key_label)(uint16_t))
{
    NSDictionary *app = item[@"application"], *window = item[@"window"];
    NSMutableArray *conditions = [NSMutableArray array];
    if (app[@"name"]) [conditions addObject:app[@"name"]];
    if (app[@"bundle_id"]) [conditions addObject:app[@"bundle_id"]];
    if (window[@"title"]) [conditions addObject:[NSString stringWithFormat:@"title is “%@”", window[@"title"]]];
    if (window[@"title_prefix"]) [conditions addObject:[NSString stringWithFormat:@"title starts with “%@”", window[@"title_prefix"]]];

    NSMutableArray *effects = [NSMutableArray array];
    for (NSDictionary *action in item[@"actions"]) [effects addObject:hotkey_cheat_sheet_action(action, key_label)];
    if (item[@"transition"] != [NSNull null]) {
        [effects addObject:[NSString stringWithFormat:@"mode %@", item[@"transition"]]];
    }
    if (![effects count] || [item[@"disposition"] isEqual:@"remap"]) {
        [effects insertObject:[item[@"disposition"] stringByReplacingOccurrencesOfString:@"_" withString:@" "] atIndex:0];
    }
    NSString *behavior = [effects componentsJoinedByString:@" → "];
    if ([conditions count]) {
        behavior = [NSString stringWithFormat:@"%@: %@", [conditions componentsJoinedByString:@" · "], behavior];
    }
    return hotkey_cheat_sheet_inline(behavior);
}

static NSArray *hotkey_cheat_sheet_rows(NSDictionary *model, NSString *(^key_label)(uint16_t))
{
    NSMutableArray *rows = [NSMutableArray array];
    for (NSDictionary *binding in model[@"bindings"]) {
        NSString *chord = hotkey_cheat_sheet_chord(binding, key_label);
        for (NSDictionary *item in binding[@"cases"]) {
            [rows addObject:@[chord, hotkey_cheat_sheet_behavior(item, key_label)]];
        }
    }
    if (![rows count]) [rows addObject:@[@"—", @"No shortcuts configured for this mode."]];
    return rows;
}

static NSString *hotkey_cheat_sheet_heading(NSDictionary *model)
{
    NSString *mode = hotkey_cheat_sheet_inline(model[@"mode"]);
    if (![model[@"enabled"] boolValue]) return [NSString stringWithFormat:@"Mode: %@ — keyboard shortcuts disabled", mode];
    if ([model[@"capture_unbound"] boolValue]) return [NSString stringWithFormat:@"Mode: %@ — unbound keys are consumed", mode];
    return [NSString stringWithFormat:@"Mode: %@", mode];
}

static bool hotkey_cheat_sheet_keymap_is_current(struct hotkey_keymap_stamp stamp)
{
    pthread_mutex_lock(&hotkey_manager.lock);
    bool current = hotkey_manager.lifecycle_started && hotkey_manager.config_generation == stamp.config_generation &&
                   hotkey_manager.mode_transition_generation == stamp.mode_transition_generation;
    pthread_mutex_unlock(&hotkey_manager.lock);
    return current;
}

static bool hotkey_cheat_sheet_stays_open(struct hotkey_keymap_stamp stamp, NSTimeInterval deadline, NSTimeInterval now)
{
    return now < deadline && hotkey_cheat_sheet_keymap_is_current(stamp);
}

@interface YBHotkeyCheatSheetCloseButton : NSButton
@end

@implementation YBHotkeyCheatSheetCloseButton
- (BOOL)acceptsFirstMouse:(NSEvent *)event { (void)event; return YES; }
@end

@interface YBHotkeyCheatSheet : NSPanel <NSTableViewDelegate, NSTableViewDataSource> {
    NSArray *_rows;
    NSTimer *_expiry;
    NSTimeInterval _deadline;
    struct hotkey_keymap_stamp _stamp;
}
- (instancetype)initOnScreen:(NSScreen *)screen rows:(NSArray *)rows heading:(NSString *)heading
                       stamp:(struct hotkey_keymap_stamp)stamp;
- (void)present;
- (void)dismiss:(id)sender;
@end

// AppKit objects are owned and used exclusively on the main thread.
static YBHotkeyCheatSheet *hotkey_cheat_sheet_panel;
static bool hotkey_cheat_sheet_pending;

@implementation YBHotkeyCheatSheet
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }

- (instancetype)initOnScreen:(NSScreen *)screen rows:(NSArray *)rows heading:(NSString *)heading
                       stamp:(struct hotkey_keymap_stamp)stamp
{
    NSRect visible = [screen visibleFrame];
    CGFloat width = MIN(760.0, NSWidth(visible) - 32.0);
    CGFloat height = MIN(520.0, NSHeight(visible) - 48.0);
    self = [super initWithContentRect:NSMakeRect(0, 0, MAX(1.0, width), MAX(1.0, height))
                           styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskNonactivatingPanel
                             backing:NSBackingStoreBuffered defer:NO];
    if (!self) return nil;
    [self setReleasedWhenClosed:NO];
    if (width < 300 || height < 160) { [self release]; return nil; }
    _rows = [rows copy];
    _stamp = stamp;
    [self setTitle:@"yabai Keyboard Shortcuts"];
    [self setFloatingPanel:YES];
    [self setLevel:NSFloatingWindowLevel];
    [self setHidesOnDeactivate:NO];
    [self setBecomesKeyOnlyIfNeeded:YES];
    [self setCollectionBehavior:NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorTransient |
                                NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle];
    NSRect frame = [self frame];
    [self setFrameOrigin:NSMakePoint(NSMidX(visible) - NSWidth(frame) / 2, NSMidY(visible) - NSHeight(frame) / 2)];

    NSView *content = [self contentView];
    NSTextField *title = [NSTextField labelWithString:heading];
    [title setFrame:NSMakeRect(16, height - 31, width - 120, 20)];
    [title setFont:[NSFont boldSystemFontOfSize:13]];
    [title setLineBreakMode:NSLineBreakByTruncatingTail];
    [content addSubview:title];

    NSButton *close = [[[YBHotkeyCheatSheetCloseButton alloc] initWithFrame:NSMakeRect(width - 88, height - 36, 76, 26)] autorelease];
    [close setTitle:@"Close"];
    [close setBezelStyle:NSBezelStyleRounded];
    [close setTarget:self];
    [close setAction:@selector(dismiss:)];
    [content addSubview:close];

    NSScrollView *scroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(12, 12, width - 24, height - 54)] autorelease];
    [scroll setHasVerticalScroller:YES];
    [scroll setAutohidesScrollers:YES];
    NSTableView *table = [[[NSTableView alloc] initWithFrame:[scroll bounds]] autorelease];
    [table setUsesAlternatingRowBackgroundColors:YES];
    [table setSelectionHighlightStyle:NSTableViewSelectionHighlightStyleNone];
    [table setRowHeight:22];
    [table setColumnAutoresizingStyle:NSTableViewLastColumnOnlyAutoresizingStyle];
    NSTableColumn *chord = [[[NSTableColumn alloc] initWithIdentifier:@"shortcut"] autorelease];
    [chord setTitle:@"Shortcut"];
    [chord setWidth:MIN(255.0, width * 0.36)];
    NSTableColumn *action = [[[NSTableColumn alloc] initWithIdentifier:@"behavior"] autorelease];
    [action setTitle:@"Behavior (first matching case wins)"];
    [action setWidth:width - [chord width] - 44.0];
    [table addTableColumn:chord];
    [table addTableColumn:action];
    [table setDelegate:self];
    [table setDataSource:self];
    [scroll setDocumentView:table];
    [content addSubview:scroll];
    return self;
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView
{
    (void)tableView;
    return (NSInteger)[_rows count];
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row
{
    NSUserInterfaceItemIdentifier identifier = [column identifier];
    NSTextField *cell = [tableView makeViewWithIdentifier:identifier owner:self];
    if (!cell) {
        cell = [NSTextField labelWithString:@""];
        [cell setFrame:NSMakeRect(0, 0, [column width], [tableView rowHeight])];
        [cell setIdentifier:identifier];
        [cell setLineBreakMode:NSLineBreakByTruncatingTail];
    }
    NSString *value = _rows[(NSUInteger)row][[identifier isEqualToString:@"shortcut"] ? 0 : 1];
    [cell setStringValue:value];
    [cell setToolTip:value];
    return cell;
}

- (BOOL)selectionShouldChangeInTableView:(NSTableView *)tableView { (void)tableView; return NO; }

- (void)present
{
    _deadline = [[NSProcessInfo processInfo] systemUptime] + HOTKEY_CHEAT_SHEET_SECONDS;
    if (!_expiry) {
        _expiry = [[NSTimer timerWithTimeInterval:0.25 target:self selector:@selector(checkExpiry:)
                                        userInfo:nil repeats:YES] retain];
        [[NSRunLoop mainRunLoop] addTimer:_expiry forMode:NSRunLoopCommonModes];
    }
    [self orderFrontRegardless];
}

- (void)checkExpiry:(NSTimer *)timer
{
    if (!hotkey_cheat_sheet_stays_open(_stamp, _deadline, [[NSProcessInfo processInfo] systemUptime])) {
        [self dismiss:timer];
    }
}

- (void)dismiss:(id)sender
{
    (void)sender;
    if (hotkey_cheat_sheet_panel != self) return;
    hotkey_cheat_sheet_panel = nil;
    [_expiry invalidate];
    [_expiry release];
    _expiry = nil;
    [self close];
    [self autorelease];
}

- (void)dealloc
{
    [_rows release];
    [super dealloc];
}
@end

static NSScreen *hotkey_cheat_sheet_screen(void)
{
    NSPoint pointer = [NSEvent mouseLocation];
    for (NSScreen *screen in [NSScreen screens]) {
        if (NSPointInRect(pointer, [screen frame])) return screen;
    }
    return [NSScreen mainScreen];
}

static NSArray *hotkey_cheat_sheet_build_layout_rows(NSDictionary *model)
{
    TISInputSourceRef source = TISCopyCurrentKeyboardLayoutInputSource();
    CFDataRef data = source ? TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData) : NULL;
    const UCKeyboardLayout *layout = cf_is_type(data, CFDataGetTypeID()) ? (const UCKeyboardLayout *)CFDataGetBytePtr(data) : NULL;
    UInt32 keyboard_type = LMGetKbdType();
    NSArray *rows = hotkey_cheat_sheet_rows(model, ^NSString *(uint16_t keycode) {
        return hotkey_cheat_sheet_key_label(keycode, layout, keyboard_type);
    });
    if (source) CFRelease(source);
    return rows;
}

static YBHotkeyCheatSheet *hotkey_cheat_sheet_create_panel(NSScreen *screen, NSArray *rows, NSString *heading,
                                                         struct hotkey_keymap_stamp stamp)
{
    return [[YBHotkeyCheatSheet alloc] initOnScreen:screen rows:rows heading:heading stamp:stamp];
}

#ifdef TESTS
static NSScreen *(*hotkey_cheat_sheet_target_screen)(void) = hotkey_cheat_sheet_screen;
static NSArray *(*hotkey_cheat_sheet_layout_rows)(NSDictionary *) = hotkey_cheat_sheet_build_layout_rows;
static YBHotkeyCheatSheet *(*hotkey_cheat_sheet_new_panel)(NSScreen *, NSArray *, NSString *, struct hotkey_keymap_stamp) =
    hotkey_cheat_sheet_create_panel;
#else
#define hotkey_cheat_sheet_target_screen hotkey_cheat_sheet_screen
#define hotkey_cheat_sheet_layout_rows hotkey_cheat_sheet_build_layout_rows
#define hotkey_cheat_sheet_new_panel hotkey_cheat_sheet_create_panel
#endif

static void hotkey_cheat_sheet_show_main(void *context)
{
    (void)context;
    __atomic_store_n(&hotkey_cheat_sheet_pending, false, __ATOMIC_RELEASE);
    @autoreleasepool {
        // Each explicit show uses the current pointer display and input source.
        [hotkey_cheat_sheet_panel dismiss:nil];
        struct hotkey_keymap_stamp stamp;
        NSDictionary *model = hotkey_inspector_copy_list(&stamp);
        if (hotkey_cheat_sheet_keymap_is_current(stamp)) {
            NSArray *rows = hotkey_cheat_sheet_layout_rows(model);
            NSScreen *screen = hotkey_cheat_sheet_target_screen();
            if (screen && hotkey_cheat_sheet_keymap_is_current(stamp)) {
                hotkey_cheat_sheet_panel = hotkey_cheat_sheet_new_panel(screen, rows, hotkey_cheat_sheet_heading(model), stamp);
                [hotkey_cheat_sheet_panel present];
            }
        }
        [model release];
    }
}

static void hotkey_cheat_sheet_submit_main(dispatch_function_t callback)
{
    dispatch_async_f(dispatch_get_main_queue(), NULL, callback);
}

#ifdef TESTS
static void (*hotkey_cheat_sheet_submit)(dispatch_function_t) = hotkey_cheat_sheet_submit_main;
#else
#define hotkey_cheat_sheet_submit hotkey_cheat_sheet_submit_main
#endif

bool hotkey_manager_show(void)
{
    pthread_mutex_lock(&hotkey_manager.lock);
    bool started = hotkey_manager.lifecycle_started;
    pthread_mutex_unlock(&hotkey_manager.lock);
    if (!started) return false;

    // Only one request needs to wait on the main queue: it snapshots on delivery.
    if (!__atomic_exchange_n(&hotkey_cheat_sheet_pending, true, __ATOMIC_ACQ_REL)) {
        hotkey_cheat_sheet_submit(hotkey_cheat_sheet_show_main);
    }
    return true;
}

static void hotkey_cheat_sheet_shutdown(void)
{
    if ([NSThread isMainThread]) [hotkey_cheat_sheet_panel dismiss:nil];
    else dispatch_async(dispatch_get_main_queue(), ^{ [hotkey_cheat_sheet_panel dismiss:nil]; });
}
