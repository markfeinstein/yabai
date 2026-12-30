# Workspace tools

## Layout templates

Run `yabai -m space --save-template desk`, then after restarting applications use `yabai -m space --preview-template desk` and `yabai -m space --apply-template desk`. Apply is undoable. Templates store split ratios, tree structure and stack order, not zoom, insertion hints or policy. The current layout type must match. Use tiled Spaces without scaffolds. Preview reports all slots missing on an empty Space; save and apply require windows.

A slot uses the window mark if present (reassign it after restarting), otherwise the app bundle ID and available AX identifier. Append `--titles` to save cached titles for unmarked windows, as literal text. This opts into saving potentially sensitive titles. By default, ambiguous, missing or extra windows block apply. No applications launch and no windows move across Spaces.

Preview returns JSON even when matching fails. Check `applicable` rather than the exit status: it describes this match, not live window availability at apply time. `reason` is null for an applicable plan, otherwise `missing`, `ambiguous`, `extra` or `capacity`. `layout`, `match` and `partial` describe the plan; `windows` lists resolved IDs in destination tree order. `missing` and `ambiguous` contain one-based slot numbers, and `extra` contains unassigned window IDs (including ambiguous candidates). Each entry in `slots` has `slot`, `status` (`matched`, `missing` or `ambiguous`), `window` (ID or null), `candidates` (IDs), `selector` (`mark` or `bundle`) and `identifier` and `title` presence flags. Preview never prints saved selector values. Invalid files and incompatible Spaces still fail.

Preview and apply accept `--match strict|recent|nearest|smart` after the name. `strict` (default) requires exact selectors, including the literal title if saved. `recent` and `nearest` ignore application and selector identity and assign each managed window at most once, in saved slot order:

- `recent` uses the focused window, then the previously focused window, then each leaf's most-recent-first stack order in tree order. This is not a global focus history.
- `nearest` chooses the remaining window closest to each slot's normalized logical center, breaking ties by current tree order. It uses BSP ratios without zoom or gaps, and current track or accordion settings for flat layouts. This is a greedy assignment, not a global minimum.

Use `yabai -m space --preview-template desk --match smart` to match by identity before proximity. Smart matching requires the exact mark for a marked slot and reserves windows with those marks. An ordinary slot requires the same app bundle ID. Yabai minimizes cost across the entire assignment, in this priority: fill as many slots as possible, favor exact AX identifiers, favor matching titles, minimize squared distance between normalized logical centers (rounded to increments of 0.0001), then favor similar positions in saved and current stack order and more recently focused windows. Stale AX identifiers or changed titles do not prevent a same-bundle match.

To match changing titles in smart mode, save with `--titles` and manually replace a slot's `title` with `title_pattern`, for example `{"bundle":"com.example.editor","title_pattern":"^Project: "}`. Keep `"titles":true` at the document root. Patterns are case-sensitive POSIX extended regular expressions; they are limited to 256 UTF-8 bytes, cannot use backreferences, and are checked for compilation complexity. Cached titles over 4096 UTF-8 bytes do not match patterns. A template containing patterns requires `--match smart`.

If optimal smart assignments disagree on a slot, preview marks that slot `ambiguous` and leaves its `window` null. Its `candidates` lists only IDs that can fill it in an optimal assignment, and `can_be_missing` says whether an optimal assignment can leave it empty. This field is present for every smart slot. Apply never chooses among equally good assignments.

Add `--partial` to preview or apply to skip missing slots and collapse empty branches. For example, run `yabai -m space --preview-template desk --match smart --partial` before `yabai -m space --apply-template desk --match smart --partial`. Unassigned windows remain managed: yabai appends them to the last surviving leaf in the order shown by `extra`, after the matched windows. Partial apply refuses ambiguous matches, missing marks in smart mode, zero matches, and plans that would exceed the 32-window leaf limit. It still checks every live window and records a changed layout as one undoable edit.

Guarded applies return JSON with `changed: true` for a recorded edit or `changed: false` for a verified no-op. Template undo and redo restore saved stack order, including overflow order on tracks.

For automation, append `--if-sid 987654` to `--apply-template desk` to require that the selected Space still has that native Space ID (a positive decimal integer, not its Mission Control index). The guard must be last. A mismatch fails before applying the template.

Saving atomically replaces the named JSON file under `~/Library/Application Support/yabai/templates/` (256 KiB maximum). Use snapshot-style names. Delete the file to forget the template.

## Display and window targeting

Define up to 64 ordered display preferences in JSONC, e.g. `"display_preferences":{"desk":[{"name":"Wide"},{"builtin":false,"min_width":2560},{"builtin":true}]}`. Names follow mark syntax. Each list contains 1–16 display matchers. Use `yabai -m window --display pref:desk`, rule effect `"display":{"preference":"desk"}`, or keyboard action `{"type":"focus_display_preference","preference":"desk"}`. Resolution uses the first matching display in topology order for the first matching choice. Missing preferences or failed topology capture never redirect to an arbitrary display. Explicit Space targets still win. Reconnection does not replay rules.

`yabai -m window --mark editor` gives the window a unique name (1–63 ASCII letters, digits, underscores or hyphens) until reassignment, `--unmark` or destruction. Use `mark:editor` wherever a window selector is accepted, for example `yabai -m window --swap mark:editor`. Query the `mark` window property or bind `{"type":"focus_mark","mark":"editor"}` in native keyboard actions. Marks do not float windows.

`yabai -m config --preview-reload` prepares the selected JSONC and layout forest without publishing. Compare changed configuration sections, unmatched display policy indices (one-based), native rule counts, cleared Space overrides and before/after Space settings. This is a point-in-time projection, not a guarantee of a subsequent commit or a diff of global-only options.

- `yabai -m space [selector] --explain` reports committed values. Source is builtin, global, display, space (including modes), runtime-global or runtime-space. Layer and one-based policy index identify the underlying native winner, even under runtime overrides; zero means no indexed policy. Mode indices refer to the active mode. Track weights are arrays, auto_balance is the axis mask.
- `yabai -m query --tree [--space selector]` reports the managed tree without reading application contents. Nodes have a frame, split, ratio, zoom flag, membership (windows), stack order (order), optional per-window geometry (areas), and children. An empty root may be null. Coordinates are logical points.
