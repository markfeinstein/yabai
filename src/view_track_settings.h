#ifndef VIEW_TRACK_SETTINGS_H
#define VIEW_TRACK_SETTINGS_H

#include <stdint.h>

#define NODE_MAX_WINDOW_COUNT 32

struct view_track_weights
{
    uint32_t values[NODE_MAX_WINDOW_COUNT]; /* zero suffix: unspecified weights */
};

struct view_track_settings
{
    int limit;
    struct view_track_weights weights;
};

#endif
