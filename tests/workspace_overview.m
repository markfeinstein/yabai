#import <Cocoa/Cocoa.h>
#include "../src/window_picker.m"
#include "../src/workspace_overview.m"
int main(void) {
    @autoreleasepool {
        NSRect screen = NSMakeRect(-1600, -400, 1600, 900);
        NSRect tile = NSMakeRect(-800, -400, 800, 450);
        NSRect card = NSMakeRect(10, 20, 320, 180);
        assert(NSEqualRects(overview_project(screen, tile, card), NSMakeRect(170,110,160,90)));
        assert(NSIsEmptyRect(overview_project(NSZeroRect, tile, card)));
        assert(NSIsEmptyRect(overview_project(screen, NSMakeRect(500,0,20,20), card)));
        assert([overview_action(@"move", @12, @3, @987) isEqual:(@[@"window",@"12",@"--space",@"3",@"--if-sid",@"987"])]);
        assert(!overview_action(@"move", nil, @3, @987));
        assert(!overview_action(@"move", @12, @3, nil));
        NSDictionary *window = @{@"id":@42, @"pid":@7, @"space":@1, @"has-focus":@YES};
        NSDictionary *space = @{@"index":@1, @"id":@99};
        NSDictionary *shown = @{@"spaces":@[space], @"windows":@[window]};
        NSDictionary *latest = @{@"spaces":@[space], @"windows":@[@{@"id":@42, @"pid":@7, @"space":@1}]};
        assert(overview_selection_valid(shown, latest, @"focus", nil, @42));
        assert(overview_selection_valid(shown, latest, @"space", nil, @1));
        assert(!overview_selection_valid(shown, latest, @"swap", @12, @42));
        assert(!overview_selection_valid(shown, @{@"spaces":@[@{@"index":@1, @"id":@100}]}, @"space", nil, @1));
        assert(!overview_selection_valid(shown, @{@"windows":@[@{@"id":@42, @"pid":@8, @"space":@1}]}, @"focus", nil, @42));
        puts("overview tests passed");
    }
}
