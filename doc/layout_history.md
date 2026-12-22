# Layout history and recovery

`yabai -m space --undo` and `yabai -m space --redo` use the active Space's history. Add a Space selector before the command to work on another Space, for example `yabai -m space 2 --undo`. These commands don't switch Spaces or focus windows.

History records successful changes to a tiled layout while its managed window membership stays the same: rotate, mirror, balance, equalize, split, insertion, ratio, managed resize, zoom-parent, zoom-fullscreen, and same-Space swap, warp, and stack. Changes between tiled modes through `space --layout` and native layout hotkeys are reversible when neither membership nor scaffold ownership changes. Moving windows between Spaces, floating or retiling windows, changing configuration, native fullscreen, and mouse drags are not undoable. A new recorded edit drops redo for that Space. History also refuses to cross a change in membership, identity, or an unrecorded change to the recorded arrangement.

## Recover a saved arrangement

```sh
yabai -m space --snapshot before-undocking
yabai -m space --restore before-undocking
```

Save a snapshot before disconnecting a display. After reconnecting, wait for the Space and its managed windows to reappear, then select that Space and run `--restore`. Restoration checks the live Space UUID even if the display or numeric Space ID changed. It requires the same live managed windows on that Space, tiled layout mode, and scaffold. It does not guess which windows or Spaces match, move windows between Spaces, launch apps, or apply anything automatically. If a matching Space or window inventory can't be verified, yabai refuses to restore. A restore that changes the arrangement is itself undoable.

Names are case-sensitive and scoped to the Space UUID. Use 1–63 ASCII letters, digits, periods, underscores, or hyphens, starting with a letter or digit. Saving the same name on the same Space replaces the snapshot. There are up to 32 named snapshots total. When full, you can reuse an existing name; a snapshot invalidated by a known window or Space retirement can also make room for a new name.

The journal holds up to 16 edits per Space and is bounded to 16 Spaces. Either kind of history requires a Space UUID and supports up to 128 managed windows and 127 tree nodes per arrangement. Journal entries and named snapshots live only in the current daemon process. They contain no window titles, saved frames, or OS handles and are never written to disk. Restarting yabai clears them: a process that stayed open can receive a recycled window ID while the daemon was down.

Restoration replaces the logical tree and its stack order as one operation without changing window ownership, then reapplies geometry using the current display and Space settings. It does not explicitly raise or reorder windows in WindowServer. macOS and applications still control whether individual frame requests can be honored. An invisible Space is marked for a later redraw.

## Native keyboard bindings

Use the ordinary in-process [`yabai_command`](native_hotkeys.md) action. For example, these are two action objects for separate bindings:

```json
{ "type": "yabai_command", "arguments": ["space", "--undo"] }
```

```json
{ "type": "yabai_command", "arguments": ["space", "--redo"] }
```

Native layout and window actions that perform a supported edit use the same history as the command line. No binding is installed by default.
