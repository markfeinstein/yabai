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

static inline void strip_track_starts(int count, double gap, const double *width, double *start)
{
    if (count <= 0) return;
    start[0] = 0;
    for (int i = 1; i < count; ++i) start[i] = start[i-1] + width[i-1] + gap;
}

static inline double strip_clamp_offset(int count, double span, const double *start, const double *width, double offset)
{
    double max_offset = count > 0 ? fmax(0, start[count-1] + width[count-1] - span) : 0;
    return fmax(0, fmin(max_offset, offset));
}

static inline double strip_focus_offset(int count, int focus, int previous, enum strip_mode mode,
                                        double span, double offset, const double *start, const double *width)
{
    int first = previous < focus ? previous : focus;
    int last = previous > focus ? previous : focus;
    if (mode == STRIP_CENTER || (mode == STRIP_OVERFLOW && start[last]+width[last]-start[first] > span))
        return start[focus] - (span-width[focus])/2;
    if (mode == STRIP_OVERFLOW && focus == previous) {
        double centered = start[focus] - (span - width[focus]) / 2;
        double max_offset = count > 0 ? fmax(0, start[count-1] + width[count-1] - span) : 0;
        offset = fmax(fmin(0, centered), fmin(fmax(max_offset, centered), offset));
    } else {
        offset = strip_clamp_offset(count, span, start, width, offset);
    }
    return fmin(start[focus], fmax(start[focus]+width[focus]-span, offset));
}

static inline double strip_pan_offset(int count, enum strip_mode mode, double span,
                                      double base_offset, double travel,
                                      const double *start, const double *width)
{
    double offset = base_offset + travel;
    if (mode == STRIP_CENTER) return offset;
    double max_offset = count > 0 ? fmax(0, start[count-1] + width[count-1] - span) : 0;
    double lo = mode == STRIP_OVERFLOW ? fmin(0, base_offset) : 0;
    double hi = mode == STRIP_OVERFLOW ? fmax(max_offset, base_offset) : max_offset;
    return fmax(lo, fmin(hi, offset));
}

// Park overflow inside the display even while the viewport is being dragged.
static inline double strip_park_track(double span, double offset, double start, double width)
{
    return fmax(0, fmin(span-width, start-offset));
}

static inline double strip_project(int count, int focus, int previous, enum strip_mode mode,
                                   double span, double gap, double offset, const unsigned *pct,
                                   double *start, double *width)
{
    for (int i = 0; i < count; ++i)
        width[i] = fmin(span, fmax(1, round(span * (pct[i] ? pct[i] : 50) / 100)));
    strip_track_starts(count, gap, width, start);
    offset = strip_focus_offset(count, focus, previous, mode, span, offset, start, width);
    for (int i = 0; i < count; ++i) start[i] = strip_park_track(span, offset, start[i], width[i]);
    return offset;
}

// Measure travel from the column where the gesture started, not the viewport
// center: the normal reveal policy can leave the focused column at either edge.
static inline int strip_pan_step(int count, int origin, const double *start, const double *width,
                                 double delta, double *travel)
{
    if (count <= 0 || origin < 0 || origin >= count) return 0;
    double center = start[origin] + width[origin]/2;
    *travel = fmin(start[count-1] + width[count-1]/2 - center,
                   fmax(width[0]/2 - center, *travel + delta));
    int nearest = origin;
    double distance = fabs(*travel);
    for (int i = 0; i < count; ++i) {
        double d = fabs(start[i] + width[i]/2 - center - *travel);
        if (d < distance) {
            nearest = i;
            distance = d;
        }
    }
    return nearest;
}
#endif
