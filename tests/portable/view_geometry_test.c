#include "../../src/view_geometry.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(case_index, condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: case %u: %s\n", __FILE__, __LINE__, \
                (unsigned) (case_index), #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { PROPERTY_CASES = 20000 };

static uint32_t next_sample(uint32_t *state)
{
    *state = (uint32_t) (UINT64_C(1664525) * *state + UINT64_C(1013904223));
    return *state >> 8;
}

static struct area transpose(struct area area)
{
    return (struct area) { .x = area.y, .y = area.x, .w = area.h, .h = area.w };
}

static bool area_equal(struct area a, struct area b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void test_area_split_pair_examples(void)
{
    const struct area parent = { .x = 10, .y = 20, .w = 101, .h = 81 };
    struct area left, right;

    area_split_pair(SPLIT_Y, 7, 0.3f, &parent, &left, &right);
    CHECK(0, area_equal(left, (struct area) { .x = 10, .y = 20, .w = 28, .h = 81 }));
    CHECK(0, area_equal(right, (struct area) { .x = 45, .y = 20, .w = 65, .h = 81 }));

    area_split_pair(SPLIT_X, 7, 0.3f, &parent, &left, &right);
    CHECK(1, area_equal(left, (struct area) { .x = 10, .y = 20, .w = 101, .h = 22 }));
    CHECK(1, area_equal(right, (struct area) { .x = 10, .y = 49, .w = 101, .h = 51 }));

    area_split_pair(SPLIT_Y, INT_MAX, 0.5f, &parent, &left, &right);
    CHECK(2, left.w == 0 && right.w == 0 && right.x == 111);

    const struct area collapsed = { .w = -1, .h = 81 };
    area_split_pair(SPLIT_Y, INT_MAX, 0.5f, &collapsed, &left, &right);
    CHECK(3, left.w == 0 && right.w == 0 && right.x == 0);

    area_split_pair(SPLIT_Y, INT_MIN, 0.5f, &collapsed, &left, &right);
    CHECK(4, left.w == floorf(-(float) INT_MIN / 2) && right.w == left.w && right.x == -left.w);
}

static void test_area_split_pair_properties(void)
{
    uint32_t state = UINT32_C(0xb5f071e3);
    for (unsigned i = 0; i < PROPERTY_CASES; ++i) {
        struct area parent;
        parent.x = ((int) (next_sample(&state) % 8192) - 4096) / 4.0f;
        parent.y = ((int) (next_sample(&state) % 8192) - 4096) / 4.0f;
        parent.w = ((int) (next_sample(&state) % 20480) - 4096) / 4.0f;
        parent.h = (int) (next_sample(&state) % 16384) / 4.0f;
        int gap = (int) (next_sample(&state) % 8193) - 4096;
        /* Dyadic inputs keep allocations and pixel boundaries exact at these sizes. */
        float ratio = (26 + next_sample(&state) % 205) / 256.0f;

        const struct area transposed = transpose(parent);
        struct area left, right, top, bottom;
        area_split_pair(SPLIT_Y, gap, ratio, &parent, &left, &right);
        area_split_pair(SPLIT_X, gap, ratio, &transposed, &top, &bottom);
        CHECK(i, area_equal(left, transpose(top)) && area_equal(right, transpose(bottom)));
        CHECK(i, left.x == parent.x && left.y == parent.y && right.y == parent.y);
        CHECK(i, left.h == parent.h && right.h == parent.h);

        double extent = parent.w > 0 ? parent.w : 0;
        double effective_gap = gap > extent ? extent : gap;
        double available = extent - effective_gap;
        double left_loss = available * ratio - left.w;
        double right_loss = available * (1.0 - ratio) - right.w;
        CHECK(i, left.w >= 0 && right.w >= 0);
        CHECK(i, left_loss >= 0 && left_loss < 1 && right_loss >= 0 && right_loss < 1);
        CHECK(i, left.w == floorf(left.w) && right.w == floorf(right.w));

        double realised_gap = (double) right.x - left.x - left.w;
        CHECK(i, realised_gap == effective_gap + (left_loss >= 0.5));
    }
}

static void test_view_padding_sum(void)
{
    CHECK(0, view_padding_sum(INT_MAX, INT_MAX) == 2.0 * INT_MAX);
    CHECK(1, view_padding_sum(INT_MIN, INT_MIN) == 2.0 * INT_MIN);
    CHECK(2, view_padding_sum(INT_MIN, INT_MAX) == INT_MIN + INT_MAX);

    uint32_t state = UINT32_C(0x659bcc71);
    for (unsigned i = 0; i < PROPERTY_CASES; ++i) {
        int first = (int) ((int32_t) (next_sample(&state) % 65535) - 32767);
        int second = (int) ((int32_t) (next_sample(&state) % 65535) - 32767);
        CHECK(i, view_padding_sum(first, second) == (long) first + second);
    }
}

int main(void)
{
    test_area_split_pair_examples();
    test_area_split_pair_properties();
    test_view_padding_sum();
    printf("PASS view_geometry: 8 edge cases and %d generated cases per property group\n",
           PROPERTY_CASES);
    return EXIT_SUCCESS;
}
