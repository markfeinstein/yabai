#ifndef VIEW_GEOMETRY_H
#define VIEW_GEOMETRY_H

#include <math.h>

struct area
{
    float x;
    float y;
    float w;
    float h;
};

enum window_node_split
{
    SPLIT_NONE,
    SPLIT_Y,
    SPLIT_X,
    SPLIT_AUTO
};

static inline void area_split_pair(enum window_node_split split, int gap, float ratio,
                                   const struct area *parent_area,
                                   struct area *left_area, struct area *right_area)
{
    *left_area = *parent_area;
    *right_area = *parent_area;

    float parent_extent = fmaxf(0.0f, split == SPLIT_Y ? parent_area->w : parent_area->h);
    float effective_gap = gap > 0 ? fminf((float) gap, parent_extent) : (float) gap;
    float available_extent = fmaxf(0.0f, parent_extent - effective_gap);
    float left_extent = available_extent * ratio;
    float right_extent = available_extent * (1.0f - ratio);
    float right_offset = truncf(left_extent + 0.5f) + effective_gap;

    if (split == SPLIT_Y) {
        left_area->w = truncf(left_extent);
        right_area->w = truncf(right_extent);
        right_area->x += right_offset;
    } else {
        left_area->h = truncf(left_extent);
        right_area->h = truncf(right_extent);
        right_area->y += right_offset;
    }
}

static inline double view_padding_sum(int first, int second)
{
    return (double) first + (double) second;
}

#endif
