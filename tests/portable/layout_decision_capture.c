#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include "../../src/layout_decision.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>

static void split_pair(enum window_node_split split, int gap, float ratio, struct area parent)
{
    struct area left, right;
    area_split_pair(split, gap, ratio, &parent, &left, &right);
    errno = EDOM;
    layout_decision_capture_split(split, gap, ratio, &parent, &left, &right);
    if (errno != EDOM) exit(EXIT_FAILURE);
}

int main(void)
{
    struct area parent = { -10.25f, 20, 101, 81 };
    split_pair(SPLIT_Y, 7, 0.3f, parent);
    split_pair(SPLIT_X, INT_MAX, 0.5f, parent);
    split_pair(SPLIT_NONE, 1, 0.5f, parent);
    split_pair(SPLIT_Y, 1, NAN, parent);
    split_pair(SPLIT_X, 1, 0.5f, (struct area) { INFINITY, 10, 20, 30 });
    split_pair(SPLIT_X, INT_MIN, 0.5f, parent);
    for (int i = 0; i < 4100; ++i) split_pair(SPLIT_Y, -3, 0.75f, parent);
    return EXIT_SUCCESS;
}
