// Coordinates from the daemon use the upper-left of the primary display.
static NSRect overview_project(NSRect screen, NSRect tile, NSRect card)
{
    if (NSIsEmptyRect(screen)) return NSZeroRect;
    NSRect clipped = NSIntersectionRect(screen, tile);
    if (NSIsEmptyRect(clipped)) return NSZeroRect;
    CGFloat sx = NSWidth(card)/NSWidth(screen), sy = NSHeight(card)/NSHeight(screen);
    return NSMakeRect(NSMinX(card)+(NSMinX(clipped)-NSMinX(screen))*sx,
                      NSMaxY(card)-(NSMaxY(clipped)-NSMinY(screen))*sy,
                      NSWidth(clipped)*sx, NSHeight(clipped)*sy);
}

static NSRect overview_frame(NSDictionary *frame)
{
    return NSMakeRect([frame[@"x"] doubleValue], [frame[@"y"] doubleValue],
                      [frame[@"w"] doubleValue], [frame[@"h"] doubleValue]);
}

static NSArray *overview_action(NSString *action, NSNumber *origin, NSNumber *target, NSNumber *sid)
{
    if (!target.unsignedIntValue) return nil;
    if ([action isEqual:@"move"]) return origin.unsignedIntValue && sid.unsignedLongLongValue ? @[@"window", origin.stringValue, @"--space", target.stringValue, @"--if-sid", sid.stringValue] : nil;
    if ([action isEqual:@"space"]) return @[@"space", @"--focus", target.stringValue];
    if ([action isEqual:@"policy"]) return @[@"space", target.stringValue, @"--explain"];
    return picker_command(action, origin, target);
}

static NSDictionary *overview_inventory_with_query(NSArray *(^query)(NSString *, NSString *))
{
    NSArray *displays = query(@"--displays", @"index,frame,id");
    NSArray *spaces = query(@"--spaces", @"id,index,label,type,display,is-visible");
    NSArray *windows = query(@"--windows", @"id,pid,app,frame,space,has-focus");
    if (!displays.count || !spaces.count || !windows) return nil;
    return @{@"displays": displays, @"spaces": spaces, @"windows": windows};
}

static NSDictionary *overview_inventory(void)
{
    return overview_inventory_with_query(^NSArray *(NSString *section, NSString *fields) { return picker_query(section, fields); });
}

static NSDictionary *overview_find(NSArray *rows, NSString *key, NSNumber *value)
{
    for (NSDictionary *row in rows) if ([row[key] isEqual:value]) return row;
    return nil;
}

static BOOL overview_same_window(NSDictionary *shown, NSDictionary *latest, NSNumber *wid)
{
    NSDictionary *before = overview_find(shown[@"windows"], @"id", wid);
    NSDictionary *after = overview_find(latest[@"windows"], @"id", wid);
    return [before[@"pid"] isEqual:after[@"pid"]] && [before[@"space"] isEqual:after[@"space"]];
}

static BOOL overview_selection_valid(NSDictionary *shown, NSDictionary *latest, NSString *action, NSNumber *origin, NSNumber *target)
{
    if (([action isEqual:@"move"] || [action isEqual:@"swap"] || [action isEqual:@"warp"]) &&
        !overview_same_window(shown, latest, origin)) return NO;
    if ([action isEqual:@"focus"] || [action isEqual:@"swap"] || [action isEqual:@"warp"])
        return overview_same_window(shown, latest, target);
    NSDictionary *before = overview_find(shown[@"spaces"], @"index", target);
    NSDictionary *after = overview_find(latest[@"spaces"], @"index", target);
    return [before[@"id"] isEqual:after[@"id"]];
}

@interface YabaiOverviewButton : NSButton
@end
@implementation YabaiOverviewButton
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)drawRect:(NSRect)dirty
{
    BOOL tile = [self.identifier isEqual:@"focus"];
    BOOL header = [self.identifier isEqual:@"space"];
    NSColor *color = tile ? NSColor.systemTealColor : header ? NSColor.labelColor : NSColor.controlAccentColor;
    CGFloat radius = MIN(10, MIN(NSWidth(self.bounds), NSHeight(self.bounds))/2);
    NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0.5,0.5) xRadius:radius yRadius:radius];
    [[color colorWithAlphaComponent:self.highlighted ? 0.42 : tile ? 0.20 : header ? 0.065 : 0.12] setFill];
    [path fill];
    [[color colorWithAlphaComponent:tile ? 0.5 : 0.12] setStroke];
    [path stroke];
    [super drawRect:dirty];
}
@end

@interface YabaiOverview : NSObject <NSWindowDelegate>
@property(nonatomic, retain) NSArray *command;
@property(nonatomic, copy) NSString *selection;
@property(nonatomic, retain) NSNumber *target;
@property(nonatomic, retain) NSNumber *origin;
@property(nonatomic, retain) NSMutableDictionary *spaceIDs;
@property(nonatomic, copy) NSString *templateName;
@end
@implementation YabaiOverview
- (void)dealloc { [_selection release]; [_target release]; [_spaceIDs release]; [_command release]; [_origin release]; [_templateName release]; [super dealloc]; }
- (void)choose:(NSButton *)sender
{
    NSNumber *target = @(sender.tag);
    NSString *action = sender.identifier;
    NSEventModifierFlags flags = NSApp.currentEvent.modifierFlags;
    if ([action isEqual:@"space"] && (flags & NSEventModifierFlagShift)) action = @"move";
    if ([action isEqual:@"focus"]) {
        if (flags & NSEventModifierFlagShift) action = @"swap";
        else if (flags & NSEventModifierFlagOption) action = @"warp";
    }
    if ([action isEqual:@"preview"]) self.command = @[@"space", target.stringValue, @"--preview-template", self.templateName];
    else self.command = overview_action(action, self.origin, target, self.spaceIDs[target]);
    if (!self.command) { NSBeep(); return; }
    self.selection = action;
    self.target = target;
    [NSApp stopModal];
}
- (void)add:(NSString *)title action:(NSString *)action value:(NSNumber *)value rect:(NSRect)rect in:(NSView *)view
{
    NSButton *button = [[[YabaiOverviewButton alloc] initWithFrame:rect] autorelease];
    button.title = title;
    button.target = self;
    button.action = @selector(choose:);
    button.bordered = NO;
    button.font = [NSFont systemFontOfSize:[action isEqual:@"space"] ? 13 : 12 weight:NSFontWeightSemibold];
    button.lineBreakMode = NSLineBreakByTruncatingTail;
    button.identifier = action;
    button.tag = value.integerValue;
    button.toolTip = title;
    [view addSubview:button];
}
- (void)windowDidResignKey:(NSNotification *)notification { (void) notification; [NSApp abortModal]; }
- (BOOL)windowShouldClose:(NSWindow *)window { (void) window; [NSApp abortModal]; return NO; }
- (void)populate:(NSScrollView *)scroll inventory:(NSDictionary *)state
{
    NSArray *spaces = state[@"spaces"];
    self.spaceIDs = [NSMutableDictionary dictionary];
    CGFloat width = MAX(1.0, scroll.contentSize.width - 16);
    NSUInteger cols = MAX(1U, (NSUInteger)(width / 340));
    CGFloat pitch = width / cols;
    CGFloat height = MAX(scroll.contentSize.height, ((spaces.count + cols - 1)/cols)*224.0);
    NSView *canvas = [[[NSView alloc] initWithFrame:NSMakeRect(0,0,width,height)] autorelease];
    for (NSDictionary *row in state[@"windows"]) if ([row[@"has-focus"] boolValue]) self.origin = row[@"id"];
    for (NSUInteger i = 0; i < spaces.count; ++i) {
        NSDictionary *space = spaces[i];
        NSNumber *index = space[@"index"];
        self.spaceIDs[index] = space[@"id"];
        NSRect card = NSMakeRect((i%cols)*pitch+6, height-(i/cols+1)*224+6, pitch-12, 178);
        NSRect screen = NSZeroRect;
        for (NSDictionary *display in state[@"displays"]) if ([display[@"index"] isEqual:space[@"display"]]) screen = overview_frame(display[@"frame"]);
        [self add:@"" action:@"space" value:index rect:card in:canvas];
        CGFloat x = NSMinX(card), y = NSMaxY(card)+6;
        NSString *title = [NSString stringWithFormat:@"%@Display %@  ·  %@ %@  ·  %@", [space[@"is-visible"] boolValue] ? @"● " : @"", space[@"display"], index, space[@"label"], space[@"type"]];
        CGFloat controls = self.templateName ? 134 : 64;
        [self add:title action:@"space" value:index rect:NSMakeRect(x,y,NSWidth(card)-controls-6,28) in:canvas];
        [self add:@"Policy" action:@"policy" value:index rect:NSMakeRect(NSMaxX(card)-controls,y,64,28) in:canvas];
        if (self.templateName) [self add:@"Preview" action:@"preview" value:index rect:NSMakeRect(NSMaxX(card)-70,y,70,28) in:canvas];
        NSMutableDictionary *groups = [NSMutableDictionary dictionary];
        for (NSDictionary *window in state[@"windows"]) {
            if (![window[@"space"] isEqual:index]) continue;
            NSRect tile = overview_project(screen, overview_frame(window[@"frame"]), card);
            if (NSIsEmptyRect(tile)) continue;
            NSValue *key = [NSValue valueWithRect:tile];
            if (!groups[key]) groups[key] = [NSMutableArray array];
            [groups[key] addObject:window];
        }
        for (NSValue *key in groups) {
            NSRect tile = key.rectValue;
            tile.size.height /= [groups[key] count];
            for (NSDictionary *window in groups[key]) {
                [self add:[NSString stringWithFormat:@"%@%@", [window[@"has-focus"] boolValue] ? @"● " : @"", window[@"app"]] action:@"focus" value:window[@"id"] rect:NSInsetRect(tile,MIN(2,NSWidth(tile)/5),MIN(2,NSHeight(tile)/5)) in:canvas];
                tile.origin.y += tile.size.height;
            }
        }
    }
    scroll.documentView = canvas;
    [canvas scrollPoint:NSMakePoint(0,height)];
}
@end

static int overview_run_with_inventory(NSString *name, NSDictionary *state)
{
    if (!state) return 1;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    NSScreen *screen = NSScreen.mainScreen;
    NSPoint pointer = NSEvent.mouseLocation;
    for (NSScreen *candidate in NSScreen.screens) if (NSPointInRect(pointer, candidate.frame)) { screen = candidate; break; }
    if (!screen) return 1;
    NSRect rect = screen.visibleFrame;
    rect = NSInsetRect(rect, NSWidth(rect)*0.09, NSHeight(rect)*0.12);
    if (NSWidth(rect) < 180 || NSHeight(rect) < 120) return 1;
    NSUInteger count = [state[@"spaces"] count];
    CGFloat width = MIN(NSWidth(rect), MIN(count, 3u)*380.0 + 32);
    NSUInteger columns = MAX(1U, (NSUInteger)(MAX(0.0, width - 32) / 340));
    CGFloat height = MIN(NSHeight(rect), ceil((double)count/columns)*224 + 16);
    rect = NSMakeRect(NSMidX(rect)-width/2, NSMidY(rect)-height/2, width, height);
    NSPanel *panel = [[[YabaiPickerPanel alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO] autorelease];
    panel.title = @"Click to focus · Shift-click: swap window or move to Space · Option-click: warp · Esc: close";
    panel.level = NSFloatingWindowLevel;
    panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorTransient |
                               NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
    panel.releasedWhenClosed = NO;
    panel.hidesOnDeactivate = NO;
    NSScrollView *scroll = [[[NSScrollView alloc] initWithFrame:panel.contentView.bounds] autorelease];
    scroll.drawsBackground = NO;
    scroll.hasVerticalScroller = YES;
    [panel.contentView addSubview:scroll];
    YabaiOverview *controller = [[[YabaiOverview alloc] init] autorelease];
    controller.templateName = name;
    panel.delegate = controller;
    [controller populate:scroll inventory:state];
    [panel makeKeyAndOrderFront:nil];
    __block NSDictionary *shown = [state retain];
    NSRunLoop *loop = NSRunLoop.currentRunLoop;
    __block BOOL refreshing = NO;
    NSTimer *timer = [NSTimer timerWithTimeInterval:2 repeats:YES block:^(NSTimer *tick) {
        if (refreshing) return;
        refreshing = YES;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            @autoreleasepool {
                NSDictionary *latest = overview_inventory();
                CFRunLoopPerformBlock(CFRunLoopGetMain(), (CFStringRef)NSModalPanelRunLoopMode, ^{
                    refreshing = NO;
                    if (!tick.valid || !latest || [shown isEqual:latest]) return;
                    [shown release];
                    shown = [latest retain];
                    NSPoint position = scroll.contentView.bounds.origin;
                    controller.origin = nil;
                    [controller populate:scroll inventory:shown];
                    [scroll.documentView scrollPoint:position];
                });
                CFRunLoopWakeUp(CFRunLoopGetMain());
            }
        });
    }];
    [loop addTimer:timer forMode:NSModalPanelRunLoopMode];
    id monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
        if (event.keyCode == 53) { [NSApp abortModal]; return nil; }
        return event;
    }];
    [NSApp runModalForWindow:panel];
    panel.delegate = nil;
    [timer invalidate];
    state = [shown autorelease];
    [NSEvent removeMonitor:monitor];
    [panel orderOut:nil];
    if (!controller.command) return 0;
    if (!overview_selection_valid(state, overview_inventory(), controller.selection, controller.origin, controller.target)) { fprintf(stderr, "Workspace changed; reopen overview.\n"); return 1; }
    NSData *result = picker_request(controller.command);
    if (result.length) fwrite(result.bytes,1,result.length,stdout);
    return result ? 0 : 1;
}

static int overview_run(NSString *name)
{
    return overview_run_with_inventory(name, overview_inventory());
}
