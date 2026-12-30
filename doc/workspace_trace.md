# Workspace diagnostics and offline replay

Use `scripts/workspace_trace.py` with Python 3 to capture a point-in-time
workspace bundle or record a sequence around a focus, layout, or docking
problem. Capture needs an already running yabai daemon. The script only calls
fixed, read-only query commands and `subscribe`; it does not start or reconfigure
the daemon, focus or move anything, or upload files. If needed, pass
`--yabai /path/to/yabai` to `bundle` or `record` to choose a trusted client.

```sh
python3 scripts/workspace_trace.py bundle workspace.json
python3 scripts/workspace_trace.py record workspace.jsonl
# Reproduce the issue, then press Ctrl-C in the recording terminal.
python3 scripts/workspace_trace.py replay workspace.jsonl > workspace-replay.jsonl
```

Both capture commands create a new file with owner-only permissions and refuse
to overwrite an existing path. Replay reads the named file and prints JSON
Lines to standard output; it never starts a client or connects to the daemon.

## Live state feed

Use the native read-only JSON Lines feed with a client and daemon that support
state subscriptions:

```sh
yabai -m subscribe --state windows,spaces,displays
yabai -m subscribe --state windows,spaces
```

Omit the comma-separated list (keep `--state`) for all three sections. Do not
mix this mode with event filters. The lightweight `subscribe` event protocol
is unchanged. For an older daemon, use
`python3 scripts/workspace_state.py --state windows,spaces,displays`. The
companion uses the same inventory fields and record shape, but subscribes for
notifications and re-queries the daemon as a separate client.

Start with `event: snapshot`, `revision: 0` and the requested arrays in `state`.
Index each array by native `id`, not by its position. Each `delta` advances the
revision by one. For each section in `changes`, delete IDs in `remove`, then
replace or insert each whole row in `upsert`. Omitted sections are unchanged.
On a gap, `resync` (companion), or unexpected EOF, discard the cache and restart
for a fresh snapshot. Parse 64-bit IDs losslessly.

Revisions describe observed changes, not daemon transactions. The native feed
batches refreshes over 100 ms and also samples after 30 quiet seconds. It
shares refresh queries across subscribers when possible. Inventories are not
atomic, transient states may be skipped, and tree-only edits are not tracked.
A failed inventory ends the affected stream rather than reporting removals
from incomplete state. The daemon caps records at 1 MiB and keeps at most one
partially sent record per subscriber; if it cannot finish sending that record
within five seconds, the reader is disconnected. A pending send can coalesce
subsequent changes into the next observed revision.

## Diagnostic bundle

`bundle` writes one JSON object with `version: 1` and sections `displays`,
`spaces`, `windows`, `space-explain`, `tree`, and `placement`. The first three use query
property lists, so the client does not ask for titles, app names, UUIDs, or
labels. Each result is projected again before writing, including nested frames,
Space membership, layout policy entries, and tree nodes. The bundle is not an
atomic snapshot: windows can move or displays can change between queries.

`space-explain` and `tree` consume the read-only `yabai -m space
--explain` and `yabai -m query --tree` responses for the current Space. The
former retains known layout settings with their effective value, source, and
numeric policy index when present. The latter retains the Space ID, layout,
insertion window ID, and a nullable root. Each tree node retains its frame,
split, ratio, window IDs and order, per-window areas, zoom flag, and children.
The placement section projects the focused window's `window --explain` history,
keeping known event types, ages, numeric indices, layouts and IDs, not rule labels.

Every section has `status`. Only `ok` has `data`. Other statuses are
`unavailable` (including an unsupported command or an unsuccessful client),
`timeout` (five seconds per query), and `invalid` (unrecognized JSON or shape).
Failure of any optional command does not prevent capture on older daemons.
Failure of a display, Space, or window query exits nonzero after writing the
bundle; check the section statuses before drawing conclusions.

## Recording and replay

Recording subscribes to window lifecycle, focus and geometry, Space lifecycle
and switches, display topology and switches, Mission Control, Dock and menu bar
notifications, and system wake. It omits application/PID, window-title, and
keyboard-mode events. The first line is the subscription snapshot (`sequence`
zero). Following lines keep the event name, sequence, and only the numeric IDs
that the event defines, including `previous` where the daemon provides it. To
stop automatically after a fixed number of post-snapshot events, use
`record workspace.jsonl --events 100` (`--events 0` keeps only the snapshot).
The recorder flushes each complete line. An unexpected end or invalid line
exits nonzero and leaves the complete prefix; it does not silently reconnect
or concatenate another sequence. Ctrl-C after the snapshot finishes the
recording normally.

Replay prints one row per recorded event, with the redacted `event`, the
last observed `focus` (`window`, `space`, and `display`), and `mission-control`
(`null` until observed). A minimized or destroyed focused window, destroyed
active Space, or removed active display clears the corresponding ID to `0`
(unknown). A display addition does not imply a focus change, and the stream
cannot tell which Space or window becomes active just from a display switch.
The three focus fields are independent observations, not an authoritative
snapshot. Dock restarts and wake events appear in order without inventing
state changes. Replay detects a missing snapshot, sequence gap, unrecognized
event, or malformed line and exits nonzero; any rows already printed are the
valid prefix. Replay does not restore or simulate a layout and does not use
wall-clock time or sleep between events.

## Before sharing

Titles, app names, PIDs, display/Space UUIDs and labels, identifiers, config
paths, raw errors, and unrecognized fields are not copied into artifacts. The
numeric macOS IDs, Mission Control indices, layout settings, pixel geometry,
and event order remain useful for correlation and can still describe your
setup and activity. Review the files before sharing; redaction is not
anonymization. In particular, a subscription uses native IDs, while several
query fields use Mission Control or display arrangement indices (for example,
a window query's `space` and `display` fields).

Run the CLI regression tests with `python3 -B tests/workspace_trace_test.py`.
They use a fake yabai client; no live desktop or daemon is needed.
