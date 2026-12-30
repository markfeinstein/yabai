#import <Cocoa/Cocoa.h>
#include "../src/drop_zones.m"
int main(void) {
    @autoreleasepool {
        struct zone_set zones = {0};
        assert(zone_decode("[{\"rect\":[0,0,25,100],\"track\":1},{\"rect\":[25,0,75,100],\"stack\":\"editor\"}]", &zones));
        CGRect frame = CGRectMake(-800,50,800,600);
        assert(zone_at(&zones, frame, CGPointMake(-601,51)) == 0);
        assert(zone_at(&zones, frame, CGPointMake(-600,51)) == 1);
        assert(zone_at(&zones, frame, CGPointMake(0,51)) == -1);
        for (NSString *bad in @[@"{}", @"[{}]", @"[{\"rect\":[0,0,101,1],\"float\":true}]", @"[{\"rect\":[0,0,1,1],\"track\":true}]", @"[{\"rect\":[0,0,1,1],\"track\":0}]"]) {
            assert(!zone_decode(bad.UTF8String,&zones));
            assert(zones.count == 2);
        }
        assert(zone_decode("[]", &zones) && !zones.count);
        assert(!zone_can_transfer(1,2,true));
        assert(!zone_can_transfer(1,1,false));
        assert(zone_can_transfer(1,2,false));
        assert(zone_can_swap(3,3,true));
        assert(!zone_can_swap(3,1,false));
        assert(!zone_can_swap(1,2,false));
        assert(zone_can_swap(1,1,false));
        puts("drop zone tests passed");
    }
}
