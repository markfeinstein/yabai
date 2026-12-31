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

Two settings are daemon-wide until restart. `yabai -m space --scroll app com.apple.Safari 67` chooses a bundle default on the next layout pass (up to 64 bundles). The wheel setting is off by default:

- `yabai -m space --scroll wheel on`: Control–Option wheel or trackpad scroll steps focus at most once per 200 ms, ignoring momentum.
- `yabai -m space --scroll wheel snap`: on **one active display**, start a horizontal two-finger scroll while holding Control–Option on a scrolling Space with overflowing columns while a managed window is focused. The viewport moves without changing keyboard focus. Lifting your fingers focuses the nearest column, using the Space's normal centering policy. A cancelled scroll or a 1-second pause without input restores the previous viewport. Overflow still parks inside the display (so in `center never` mode, continuing to pan past the clamped strip edge still advances the target column on release), and momentum does not move the strip after release.
- `yabai -m space --scroll wheel off`: release the chord.
- `yabai -m space --scroll wheel`: print the active wheel mode (`off`, `on`, or `snap`).

Both enabled modes reserve their scroll events globally, **including outside scrolling Spaces**. Snap mode leaves ordinary unphased mouse wheel events alone; it does not pan when multiple displays are connected.

Run `make test` (which includes `tests/scroll_strip.c`). For a live snap check, open three or more half-width columns on one display. Pan in both directions, reverse near an edge, lift before and after crossing a column midpoint, and verify focus stays put until release. Switch Spaces or connect a second display mid-gesture and check that no delayed focus change occurs. Also verify ordinary wheel input and `wheel on` still work as documented.
