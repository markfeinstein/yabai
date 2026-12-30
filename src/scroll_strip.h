#ifndef YABAI_SCROLL_STRIP_H
#define YABAI_SCROLL_STRIP_H
#include <math.h>
#include <stdint.h>
#include "view_track_settings.h"

enum strip_mode { STRIP_INHERIT, STRIP_REVEAL, STRIP_CENTER, STRIP_OVERFLOW };
struct strip_defaults {
    enum strip_mode mode;
    unsigned width, presets[16], count;
};
static inline unsigned strip_cycle(const struct strip_defaults *defaults, unsigned current)
{
    if (!defaults->count) return current < 33 ? 33 : current < 50 ? 50 : current < 67 ? 67 : current < 100 ? 100 : 33;
    // Distinct ratios may round to the same percent. Only visit each
    // rounded preset once, preserving first-occurrence order.
    unsigned found = 0;
    for (unsigned i = 0; i < defaults->count; ++i) {
        unsigned value = defaults->presets[i];
        unsigned j = 0;
        while (j < i && defaults->presets[j] != value) ++j;
        if (j != i) continue;
        if (found) return value;
        found = value == current;
    }
    return defaults->presets[0];
}

struct strip_settings {
    enum strip_mode mode;
    unsigned widths[NODE_MAX_WINDOW_COUNT];
    unsigned default_width;
    int fit; // one-based, zero disables fit
};

// Model an unbounded strip, but park overflow at the nearest edge. Sending
// off-display AX frames can move a window to another macOS Space/display.
static inline double strip_project(int count, int focus, int previous, enum strip_mode mode,
                                   double span, double gap, double offset, const unsigned *pct,
                                   double *start, double *width)
{
    double next = 0;
    for (int i = 0; i < count; ++i) {
        start[i] = next;
        width[i] = fmin(span, fmax(1, round(span * (pct[i] ? pct[i] : 50) / 100)));
        next += width[i] + gap;
    }
    int first = previous < focus ? previous : focus;
    int last = previous > focus ? previous : focus;
    if (mode == STRIP_CENTER || (mode == STRIP_OVERFLOW && start[last]+width[last]-start[first] > span))
        offset = start[focus] - (span-width[focus])/2;
    else
        offset = fmin(start[focus], fmax(start[focus]+width[focus]-span, offset));
    for (int i = 0; i < count; ++i) start[i] = fmax(0, fmin(span-width[i], start[i]-offset));
    return offset;
}
#endif
