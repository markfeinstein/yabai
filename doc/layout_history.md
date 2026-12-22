# Layout history and recovery

```sh
yabai -m space --undo
yabai -m space --redo
yabai -m space 2 --undo
```

Undo and redo take no arguments. They use the active Space unless you add a Space selector before the command. None of the history commands switch Spaces or focus windows.

History records eligible layout edits while the same windows remain managed on that Space: BSP rotate, mirror, balance, equalize, split, insertion, ratio, managed resize and zoom; supported same-Space swap, warp and stack; and mouse-driven slot swaps in `columns` or `rows`. To swap slots, use `mouse_modifier` with a button configured for `move` to drag one managed window onto another in the same Space. An ordinary title-bar drag does not swap slots.

Changes between tiled modes through `space --layout` and native layout hotkeys are reversible when neither membership nor scaffold ownership changes. Undoing such a change also restores the prior per-Space layout override or returns the Space to its inherited layout.

Adding or removing a managed window clears that Space's journal, even if the same set of windows later returns. Undo and redo don't reverse cross-Space moves, floating or retiling, native fullscreen, configuration edits, or mouse resize drags. History also refuses to cross an identity change, a conflicting layout policy change, or an unrecorded change to the arrangement. A new recorded edit drops redo on that Space.

## Recover a saved arrangement

```sh
yabai -m space --snapshot before-undocking
yabai -m space --restore before-undocking
```

Both commands require one name and take the same optional Space selector as `--undo`. Save a snapshot before disconnecting a display. After reconnecting, wait for the Space and its managed windows to reappear, then select that Space and run `--restore`.

Recovery checks the live Space UUID even if the display or numeric Space ID changed. It requires the same live managed windows on that Space, the same tiled layout mode, and the same scaffold. Yabai refuses recovery if it can't verify the Space or windows, including while Mission Control or a drag is active. It doesn't guess which windows or Spaces match, move windows between Spaces, launch apps, or apply anything automatically. A restore that changes the arrangement is itself undoable and does not change the current layout policy.

Names are case-sensitive and scoped to the Space UUID. Use 1–63 ASCII letters, digits, periods, underscores, or hyphens, starting with a letter or digit. Saving the same name on the same Space replaces the snapshot. There are up to 32 named snapshots total. When full, you can reuse an existing name; a snapshot invalidated by a known window or Space retirement can also make room for a new name.

The journal holds up to 16 edits per Space and is bounded to 16 Spaces. Either kind of history requires a Space UUID and supports up to 128 managed windows and 127 tree nodes per arrangement, subject to the layout's own limits. Journal entries and named snapshots live only in the current daemon process. They contain no window titles, saved frames, or OS handles and are never written to disk. Restarting yabai clears them: a process that stayed open can receive a recycled window ID while the daemon was down.

Undo, redo, and restore replace the logical tree and its stack order without changing which Space owns any window, then reapply geometry using the current display and Space settings. In `columns` and `rows`, that means the saved window order is laid out with the current `track_limit` and `track_weights`, not the track sizes or overflow grouping from when the arrangement was recorded. These commands do not explicitly raise or reorder windows in WindowServer. macOS and applications still control whether individual frame requests can be honored. An invisible Space is marked for a later redraw.

## Native keyboard bindings

Use the ordinary in-process [`yabai_command`](native_hotkeys.md) action. For example, these are two action objects for separate bindings:

```json
{ "type": "yabai_command", "arguments": ["space", "--undo"] }
```

```json
{ "type": "yabai_command", "arguments": ["space", "--redo"] }
```

Native layout and window actions that perform a supported edit use the same history as the command line. No binding is installed by default.
