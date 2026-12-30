// Client-only UI: never block the daemon event loop waiting for input.
#import <Cocoa/Cocoa.h>

static NSString *picker_label(NSUInteger index, NSUInteger count)
{
    NSString *keys = @"asdfghjklqwertyuiopzxcvbnm";
    NSMutableString *label = [NSMutableString string];
    do {
        [label insertString:[keys substringWithRange:NSMakeRange(index % keys.length, 1)] atIndex:0];
        index /= keys.length;
        count = (count - 1) / keys.length + 1;
    } while (count > 1);
    return label;
}

static NSArray *picker_command(NSString *action, NSNumber *origin, NSNumber *target)
{
    if (!target.unsignedIntValue) return nil;
    if ([action isEqual:@"focus"]) return @[@"window", @"--focus", target.stringValue];
    if (!origin.unsignedIntValue || [origin isEqual:target]) return nil;
    if ([action isEqual:@"stack"]) return @[@"window", target.stringValue, @"--stack", origin.stringValue];
    if ([action isEqual:@"warp"] || [action isEqual:@"swap"])
        return @[@"window", origin.stringValue, [@"--" stringByAppendingString:action], target.stringValue];
    return nil;
}

static NSData *picker_request(NSArray *args)
{
    NSTask *task = [[[NSTask alloc] init] autorelease];
    task.executableURL = NSBundle.mainBundle.executableURL;
    task.arguments = [@[@"-m"] arrayByAddingObjectsFromArray:args];
    NSPipe *pipe = [NSPipe pipe];
    task.standardOutput = pipe;
    if (![task launchAndReturnError:nil]) return nil;
    NSData *data = [pipe.fileHandleForReading readDataToEndOfFile];
    [task waitUntilExit];
    return task.terminationStatus == 0 ? data : nil;
}

static NSArray *picker_query(NSString *section, NSString *fields)
{
    NSData *data = picker_request(@[@"query", section, fields]);
    id rows = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    return [rows isKindOfClass:NSArray.class] ? rows : nil;
}

static NSArray *picker_windows(void)
{
    return picker_query(@"--windows", @"id,pid,frame,space,display,is-visible,has-focus");
}

@interface YabaiPickerPanel : NSPanel
@end
@implementation YabaiPickerPanel
- (BOOL)canBecomeKeyWindow { return YES; }
@end

@interface YabaiHintView : NSView
@property(nonatomic, copy) NSString *label;
@end
@implementation YabaiHintView
- (void)dealloc { [_label release]; [super dealloc]; }
- (void)drawRect:(NSRect)dirty
{
    NSDictionary *attributes = @{
        NSFontAttributeName: [NSFont monospacedSystemFontOfSize:17 weight:NSFontWeightBold],
        NSForegroundColorAttributeName: NSColor.whiteColor
    };
    NSSize size = [self.label sizeWithAttributes:attributes];
    NSRect pill = NSInsetRect(self.bounds, MAX(0.5, floor((NSWidth(self.bounds)-size.width-30)/2)), 0.5);
    CGFloat radius = NSHeight(pill)/2;
    NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:pill xRadius:radius yRadius:radius];
    [[NSColor colorWithSRGBRed:0.03 green:0.19 blue:0.23 alpha:0.84] setFill];
    [path fill];
    [[NSColor colorWithSRGBRed:0.46 green:0.94 blue:0.85 alpha:0.85] setStroke];
    [path stroke];
    [self.label drawAtPoint:NSMakePoint(round(NSMidX(pill)-size.width/2), round(NSMidY(pill)-size.height/2))
             withAttributes:attributes];
}
@end

static NSRect picker_place(NSPoint center, NSRect bounds, NSArray *occupied)
{
    NSInteger columns = MAX(1, (NSInteger)(NSWidth(bounds)/68));
    NSInteger rows = MAX(1, (NSInteger)(NSHeight(bounds)/36));
    NSRect best = NSZeroRect;
    double distance = INFINITY;
    for (NSInteger x = 0; x < columns; ++x) for (NSInteger y = 0; y < rows; ++y) {
        NSRect rect = NSMakeRect(NSMinX(bounds)+x*68,NSMinY(bounds)+y*36,64,32);
        double score = hypot(NSMidX(rect)-center.x, NSMidY(rect)-center.y);
        if (score >= distance || [occupied containsObject:[NSValue valueWithRect:rect]]) continue;
        distance = score;
        best = rect;
    }
    return best;
}

static NSRect picker_place_on_screens(NSPoint center, NSRect preferred, NSArray *screens, NSArray *occupied)
{
    NSRect rect = picker_place(center, preferred, occupied);
    for (NSValue *screen in screens) {
        if (!NSIsEmptyRect(rect)) break;
        if (!NSEqualRects(screen.rectValue, preferred)) rect = picker_place(center, screen.rectValue, occupied);
    }
    return rect;
}

static int picker_run(NSString *action)
{
    if (![@[@"focus", @"swap", @"stack", @"warp"] containsObject:action]) return 1;
    NSArray *windows = picker_windows();
    NSNumber *origin = nil;
    NSMutableArray *choices = [NSMutableArray array];
    for (NSDictionary *row in windows) {
        if ([row[@"has-focus"] boolValue]) origin = row[@"id"];
        if ([row[@"is-visible"] boolValue] && (![row[@"has-focus"] boolValue] || [action isEqual:@"focus"]))
            [choices addObject:row];
    }
    if (!choices.count || (!origin && ![action isEqual:@"focus"])) return 1;
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    CGFloat top = NSMaxY([NSScreen.screens.firstObject frame]);
    NSMutableDictionary *targets = [NSMutableDictionary dictionary];
    NSMutableArray *panels = [NSMutableArray array];
    NSMutableArray *occupied = [NSMutableArray array];
    NSMutableArray *screens = [NSMutableArray array];
    for (NSScreen *display in NSScreen.screens) [screens addObject:[NSValue valueWithRect:display.visibleFrame]];
    for (NSUInteger i = 0; i < choices.count; ++i) {
        NSDictionary *row = choices[i], *f = row[@"frame"];
        NSString *label = picker_label(i, choices.count);
        targets[label] = row[@"id"];
        CGFloat x = [f[@"x"] doubleValue] + [f[@"w"] doubleValue]/2;
        CGFloat y = top - [f[@"y"] doubleValue] - [f[@"h"] doubleValue]/2;
        NSPoint center = NSMakePoint(x,y);
        NSScreen *screen = NSScreen.mainScreen;
        for (NSScreen *candidate in NSScreen.screens)
            if (NSPointInRect(center,candidate.frame)) { screen = candidate; break; }
        NSRect rect = picker_place_on_screens(center,screen.visibleFrame,screens,occupied);
        if (NSIsEmptyRect(rect)) return 1;
        [occupied addObject:[NSValue valueWithRect:rect]];
        NSPanel *panel = [[[YabaiPickerPanel alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO] autorelease];
        panel.level = NSStatusWindowLevel;
        panel.ignoresMouseEvents = YES;
        panel.opaque = NO;
        panel.backgroundColor = NSColor.clearColor;
        panel.hasShadow = YES;
        YabaiHintView *hint = [[[YabaiHintView alloc] initWithFrame:panel.contentView.bounds] autorelease];
        hint.label = label.uppercaseString;
        panel.contentView = hint;
        [panel orderFrontRegardless];
        [panels addObject:panel];
    }
    [panels.firstObject makeKeyWindow];
    NSMutableString *prefix = [NSMutableString string];
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:12];
    NSNumber *target = nil;
    while (!target && [panels.firstObject isKeyWindow]) {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:deadline inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!event) break;
        if (event.type != NSEventTypeKeyDown) { [NSApp sendEvent:event]; continue; }
        if (event.keyCode == 53 || (event.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagControl))) break;
        if (event.isARepeat) continue;
        [prefix appendString:event.charactersIgnoringModifiers.lowercaseString ?: @""];
        target = targets[prefix];
        BOOL found = NO;
        for (NSString *key in targets) if ([key hasPrefix:prefix]) { found = YES; break; }
        if (!found) break;
    }
    for (NSPanel *panel in panels) [panel orderOut:nil];
    if (!target) return 0;
    NSArray *command = picker_command(action, origin, target);
    if (!command || ![windows isEqual:picker_windows()]) return 1;
    return picker_request(command) ? 0 : 1;
}
