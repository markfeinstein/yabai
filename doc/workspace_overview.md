# Workspace overview

Run `yabai -m space --overview [template-name]` in a terminal. The client maps window frames to schematic Space cards, without capturing screen content. Each header identifies a display and Mission Control index. Dots indicate visible Spaces. Equal frames share a tile; floating windows can overlap. Off-display frames are clipped.

- Click a window or header to focus it. Escape closes without acting.
- Shift-click a window to swap with the focused window; Option-click to warp beside it.
- Shift-click a header to send the focused window to that Space.
- Click Policy to print the Space's policy explanation in the terminal. Supply a template name to enable Preview, which prints the daemon's matching report without applying it.

The panel refreshes every two seconds and rechecks the inventory before acting. Reopen after a stale selection. The underlying commands retain their ordinary permissions and layout restrictions. This is a CLI feature, not a daemon socket command.

Headless projection and command tests: `clang -framework Cocoa tests/workspace_overview.m -o "$TMPDIR/overview-test" && "$TMPDIR/overview-test"`.
