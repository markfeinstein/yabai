# Portable layout geometry tests

From the repository root in a POSIX shell, build and run with a C11 compiler and the C math library:

```sh
out=$(mktemp -d)
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
    tests/portable/view_geometry_test.c -lm -o "$out/view_geometry_test" &&
    "$out/view_geometry_test"
```

The test includes `src/view_geometry.h` directly. It exercises the same `area_split_pair` and `view_padding_sum` implementations used by yabai, without macOS headers, frameworks, or a running daemon.

Fixed inputs check legacy pixel rounding, clamping a positive gap, overlap with an extreme negative gap, and sums at the integer limits. Fixed-seed cases exercise both split axes and check their symmetry, preserved coordinates and orthogonal extents, split allocation and gap rounding, and widened padding sums. A failure reports the check and case index; rerun the same binary to reproduce it.

These tests cover the geometry helpers, not layout tree operations, display bounds, or window placement. Those still need the macOS test suite.

Run `python3 -B tests/layout_decision_test.py` to check opt-in BSP decision capture, replay and reduction, including every fixture in `tests/portable/layout_decisions/`. See [layout decisions](../../doc/layout_decisions.md) for the capture format and how to add a regression fixture.
