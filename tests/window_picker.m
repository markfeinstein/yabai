#import <Cocoa/Cocoa.h>
#include "../src/window_picker.m"
int main(void) {
    @autoreleasepool {
        for (NSUInteger n = 1; n <= 1024; n *= 2) {
            NSMutableSet *seen = [NSMutableSet set];
            for (NSUInteger i = 0; i < n; ++i) {
                NSString *key = picker_label(i,n);
                assert(key.length == picker_label(0,n).length);
                [seen addObject:key];
            }
            assert(seen.count == n);
        }
        assert([picker_command(@"stack", @12, @23) isEqual:(@[@"window", @"23", @"--stack", @"12"])]);
        assert([picker_command(@"warp", @12, @23) isEqual:(@[@"window", @"12", @"--warp", @"23"])]);
        assert(!picker_command(@"swap", @12, @12));
        assert(!picker_command(@"bogus", @12, @23));
        NSMutableArray *labels = [NSMutableArray array];
        NSRect bounds = NSMakeRect(-400,50,400,400);
        for (int i = 0; i < 32; ++i) {
            NSRect label = picker_place(NSMakePoint(-1,50),bounds,labels);
            assert(NSContainsRect(bounds,label));
            for (NSValue *prior in labels) assert(!NSIntersectsRect(prior.rectValue,label));
            [labels addObject:[NSValue valueWithRect:label]];
        }
        NSRect one = NSMakeRect(0,0,82,38), two = NSMakeRect(82,0,82,38);
        NSArray *screens = @[[NSValue valueWithRect:one], [NSValue valueWithRect:two]];
        NSPoint point = NSMakePoint(20,20);
        NSRect first = picker_place_on_screens(point,one,screens,@[]);
        NSRect second = picker_place_on_screens(point,one,screens,@[[NSValue valueWithRect:first]]);
        assert(NSWidth(first) <= 64 && NSHeight(first) <= 32);
        assert(NSContainsRect(one,first) && NSContainsRect(two,second));
        puts("window picker tests passed");
    }
}
