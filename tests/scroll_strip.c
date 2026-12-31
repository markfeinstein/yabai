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
    const double mixed[] = {400, 700, 250};
    strip_track_starts(3, 10, mixed, start);
    assert(start[0] == 0 && start[1] == 410 && start[2] == 1120);
    double travel = 0;
    assert(strip_pan_step(3, 0, start, mixed, 280, &travel) == 0); // midpoint tie
    assert(strip_pan_step(3, 0, start, mixed, 1, &travel) == 1);
    assert(strip_pan_step(3, 0, start, mixed, 9999, &travel) == 2 && travel == 1045);
    assert(strip_pan_step(3, 0, start, mixed, -300, &travel) == 1); // reverse immediately at the edge
    assert(strip_pan_step(3, 2, start, mixed, -9999, &(double){0}) == 0);
    for (int i = 0; i < 3; ++i) {
        double x = strip_park_track(800, travel, start[i], mixed[i]);
        assert(x >= 0 && x + mixed[i] <= 800);
    }
    const double halves[] = {500, 500, 500};
    strip_track_starts(3, 0, halves, start);
    travel = 0;
    assert(strip_pan_step(3, 0, start, halves, 1000, &travel) == 2 && travel == 1000);
    double pan = strip_pan_offset(3, STRIP_REVEAL, 1000, 0, travel, start, halves);
    assert(pan == 500);
    assert(strip_focus_offset(3, 2, 0, STRIP_REVEAL, 1000, pan, start, halves) == 500);
    assert(strip_focus_offset(3, 2, 0, STRIP_REVEAL, 1000, 1000, start, halves) == 500);
    travel = 0;
    assert(strip_pan_step(3, 1, start, halves, -500, &travel) == 0 && travel == -500);
    pan = strip_pan_offset(3, STRIP_OVERFLOW, 1000, 0, travel, start, halves);
    assert(pan == 0);
    assert(strip_focus_offset(3, 0, 1, STRIP_OVERFLOW, 1000, -500, start, halves) == 0);
    assert(strip_focus_offset(3, 2, 0, STRIP_CENTER, 1000, 750, start, halves) == 750);
    // STRIP_OVERFLOW must preserve a previously centered end column on same-focus view updates.
    const double thirds[] = {400, 400, 400};
    strip_track_starts(3, 0, thirds, start);
    assert(strip_focus_offset(3, 2, 0, STRIP_OVERFLOW, 1000, 0, start, thirds) == 500);
    assert(strip_focus_offset(3, 2, 2, STRIP_OVERFLOW, 1000, 500, start, thirds) == 500);
    assert(strip_focus_offset(3, 0, 2, STRIP_OVERFLOW, 1000, 500, start, thirds) == -300);
    assert(strip_focus_offset(3, 0, 0, STRIP_OVERFLOW, 1000, -300, start, thirds) == -300);
    assert(strip_focus_offset(3, 0, 0, STRIP_OVERFLOW, 1000, 0, start, thirds) == 0);
    assert(strip_focus_offset(3, 0, 0, STRIP_OVERFLOW, 1000, -999, start, thirds) == -300);
    assert(strip_focus_offset(3, 2, 2, STRIP_OVERFLOW, 1000, 999, start, thirds) == 500);
    // Zero/invalid count and single-column guards must not index out of bounds.
    strip_track_starts(0, 10, NULL, NULL);
    travel = 0;
    assert(strip_pan_step(0, 0, NULL, NULL, 10, &travel) == 0 && travel == 0);
    assert(strip_pan_step(3, -1, start, thirds, 10, &travel) == 0 && travel == 0);
    assert(strip_pan_step(3, 3, start, thirds, 10, &travel) == 0 && travel == 0);
    const double solo[] = {1200};
    strip_track_starts(1, 16, solo, start);
    assert(start[0] == 0);
    assert(strip_pan_step(1, 0, start, solo, 500, &travel) == 0 && travel == 0);
    assert(strip_pan_offset(1, STRIP_REVEAL, 1000, 0, 100, start, solo) == 100);
    struct strip_defaults defaults = {.count = 3, .presets = {50,50,67}};
    assert(strip_cycle(&defaults,50) == 67);
    assert(strip_cycle(&defaults,67) == 50);
    defaults = (struct strip_defaults){.count = 4, .presets = {50,67,50,80}};
    assert(strip_cycle(&defaults,50) == 67);
    assert(strip_cycle(&defaults,67) == 80);
    assert(strip_cycle(&defaults,80) == 50);
    puts("scroll strip tests passed");
}
