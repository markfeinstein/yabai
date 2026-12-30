/* Private binary pipe for layout_decision.py, not the on-disk trace format. */
#include "../src/view_geometry.h"

#include <stdint.h>
#include <stdio.h>

struct replay_input
{
    int32_t split_y;
    int32_t gap;
    float ratio;
    struct area parent;
};

_Static_assert(sizeof(struct replay_input) == 28 && sizeof(struct area) == 16,
               "replay needs packed binary32 geometry");

int main(void)
{
    struct replay_input input;
    while (fread(&input, sizeof(input), 1, stdin) == 1) {
        struct area children[2];
        area_split_pair(input.split_y ? SPLIT_Y : SPLIT_X, input.gap, input.ratio,
                        &input.parent, &children[0], &children[1]);
        if (fwrite(children, sizeof(children), 1, stdout) != 1) return 1;
    }
    return ferror(stdin) || fflush(stdout) != 0;
}
