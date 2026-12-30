# Scrolling on native Spaces

Select `yabai -m space --layout scrolling`, use `set_space_layout` in a native shortcut, or copy [the JSONC example](../examples/scrolling.jsonc). Use ordinary east/west focus and swap commands. Each Space remembers its viewport while the view exists. Overflow columns park at the nearest edge **inside** the display, so they overlap rather than disappear offscreen. Raise the desired window by focusing it. This avoids sending AX frames onto a neighboring display. Test on a spare Space before using as a default.

The top-level `scrolling` object accepts `center` (`never`, `always`, `on_overflow`), `default_width` (fraction, default 0.5), and up to 16 `widths` for cycling. Widths are rounded to whole percentages from 1 to 100. With `on_overflow`, center when the previous and new focused tracks cannot fit together. `track_limit` stacks subsequent windows in the last column, as in `columns`. Track weights are not used.

Runtime controls on a scrolling Space:

```sh
yabai -m space --scroll center on_overflow
yabai -m space --scroll default 50
yabai -m space --scroll width 67
yabai -m space --scroll cycle
yabai -m space --scroll fit
```

Explicit widths and fit belong to the column position, not a window. Fit toggles full viewport width; setting width exits fit. Undo/redo and snapshots include the Space's runtime width and center settings. Templates restore window order, retaining the destination's settings. Viewport offset follows focus and is not serialized.

Two settings are daemon-wide until restart. `yabai -m space --scroll app com.apple.Safari 67` chooses a bundle default on the next layout pass (up to 64 bundles). `yabai -m space --scroll wheel on` reserves Control-Option scrolling globally, **including outside scrolling Spaces**. A vertical wheel or horizontal trackpad gesture steps focus at most once per 200 ms, ignoring momentum. `yabai -m space --scroll wheel off` releases the chord. Off by default.

Run `make test` and `clang tests/scroll_strip.c -o "$TMPDIR/strip-test" && "$TMPDIR/strip-test"`. Live checks: focus across different-width displays, resize and reconnect, switch Spaces, confirm edge stacking and focus order, and test both mouse and trackpad input.
