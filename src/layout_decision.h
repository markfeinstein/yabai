#ifndef LAYOUT_DECISION_H
#define LAYOUT_DECISION_H

#include "view_geometry.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* Only the node geometry path owns this sink. Keep speculative calls to
 * area_split_pair and offline replay independent of the daemon environment. */
static int layout_decision_fd = -1;
static bool layout_decision_enabled;

static void layout_decision_open(void)
{
    const char *path = getenv("YABAI_LAYOUT_DECISIONS");
    if (!path || !path[0]) return;
    if (path[0] == '/') {
        layout_decision_fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    }
    layout_decision_enabled = layout_decision_fd >= 0;
    if (!layout_decision_enabled) fprintf(stderr, "yabai: cannot create layout decision capture\n");
}

static bool layout_decision_finite(const struct area *area)
{
    return isfinite(area->x) && isfinite(area->y) && isfinite(area->w) && isfinite(area->h);
}

static void layout_decision_capture_split(enum window_node_split split, int gap, float ratio,
                                          const struct area *parent, const struct area *left,
                                          const struct area *right)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static unsigned sequence;
    int saved_errno = errno;
    pthread_once(&once, layout_decision_open);
    if (layout_decision_enabled && (split == SPLIT_Y || split == SPLIT_X) &&
        ratio >= 0 && ratio <= 1 && layout_decision_finite(parent) &&
        layout_decision_finite(left) && layout_decision_finite(right)) {
        pthread_mutex_lock(&lock);
        if (layout_decision_fd >= 0) {
            /* Nine significant decimal digits round-trip binary32 including
             * fractional origins and split ratios near pixel boundaries. */
            char line[512];
            int size = snprintf(line, sizeof(line),
                "{\"version\":1,\"sequence\":%u,\"kind\":\"bsp-split\",\"split\":\"%c\","
                "\"gap\":%d,\"ratio\":%.9g,\"parent\":[%.9g,%.9g,%.9g,%.9g],"
                "\"left\":[%.9g,%.9g,%.9g,%.9g],\"right\":[%.9g,%.9g,%.9g,%.9g]}\n",
                ++sequence, split == SPLIT_Y ? 'y' : 'x', gap, ratio,
                parent->x, parent->y, parent->w, parent->h,
                left->x, left->y, left->w, left->h, right->x, right->y, right->w, right->h);
            bool failed = size <= 0 || (size_t) size >= sizeof(line) ||
                          write(layout_decision_fd, line, (size_t) size) != size;
            if (failed || sequence == 4096) {
                close(layout_decision_fd);
                layout_decision_fd = -1;
                if (failed) fprintf(stderr, "yabai: layout decision capture write failed\n");
            }
        }
        pthread_mutex_unlock(&lock);
    }
    errno = saved_errno;
}

#endif
