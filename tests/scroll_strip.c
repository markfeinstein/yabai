#include <assert.h>
#include <stdio.h>
#include "../src/scroll_strip.h"
int main(void) {
    double start[32], width[32];
    unsigned pct[32] = {50,50,75,25};
    double offset = strip_project(4,0,0,STRIP_REVEAL,1000,0,0,pct,start,width);
    assert(offset == 0 && start[1] == 500 && width[2] == 750);
    offset = strip_project(4,2,0,STRIP_REVEAL,1000,0,offset,pct,start,width);
    assert(offset == 750 && start[2] == 250);
    offset = strip_project(4,2,1,STRIP_OVERFLOW,1000,0,offset,pct,start,width);
    assert(offset == 875 && start[2] == 125);
    offset = strip_project(4,3,2,STRIP_OVERFLOW,1000,0,offset,pct,start,width);
    assert(offset == 1000 && start[3] == 750);
    for (int n = 1; n <= 32; ++n) for (int i = 0; i < n; ++i) {
        offset = strip_project(n,i,0,STRIP_CENTER,853,17,offset,pct,start,width);
        for (int j = 0; j < n; ++j) assert(start[j] >= 0 && start[j]+width[j] <= 853 && width[j] > 0);
        assert(fabs(start[i]+width[i]/2-426.5) < 0.001);
    }
    struct strip_defaults defaults = {.count = 3, .presets = {50,50,67}};
    assert(strip_cycle(&defaults,50) == 67);
    assert(strip_cycle(&defaults,67) == 50);
    defaults = (struct strip_defaults){.count = 4, .presets = {50,67,50,80}};
    assert(strip_cycle(&defaults,50) == 67);
    assert(strip_cycle(&defaults,67) == 80);
    assert(strip_cycle(&defaults,80) == 50);
    puts("scroll strip tests passed");
}
