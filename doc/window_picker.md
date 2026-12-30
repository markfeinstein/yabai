# Window hints

Run `yabai -m window --hints` from a shell or external shortcut. Type the yellow label on a visible window to focus it. Append `swap`, `warp` or `stack` to move the initially focused window relative to the target instead. Labels have equal length across displays. Escape, invalid input, loss of keyboard focus or 12 seconds without completing a choice cancel the picker.

The CLI owns the temporary panels. Use the executable, not a direct socket command or a `yabai_command` action. The client rechecks the window inventory before dispatching a command and fails closed if it changed. Existing restrictions on window operations still apply. No screen images are captured.

Headless test: `clang -framework Cocoa tests/window_picker.m -o "$TMPDIR/picker-test" && "$TMPDIR/picker-test"`. On a test desktop, check multiple displays, overlapping windows, Escape and closing a candidate before selection.
