# BSP layout decision capture

Capture is off by default. To opt in, give the **daemon process** an absolute
`YABAI_LAYOUT_DECISIONS` path in a trusted local directory. For example, when
starting a development daemon in the foreground (not alongside another daemon):

```sh
env YABAI_LAYOUT_DECISIONS="$HOME/splits.jsonl" ./bin/debug/yabai
```

The path is checked once at the first BSP node split. The file must not exist;
yabai creates it with mode 0600 and never appends to a previous run. Setting
the variable on a message client does not enable capture. Omit it on the next
daemon start to disable capture. An open or write failure stops recording,
not layout. Each record is written synchronously, so use a local file. Capture
stops after 4096 records; a trace is a prefix, not a session-completion marker.

Each JSON line is one independent `bsp-split` decision, version 1, with a
consecutive `sequence` starting at 1. `split` is the resolved split line (`y`
divides width; `x` divides height), `gap` is signed, and `ratio` is the
resolved first-child share. `parent`, `left` and `right` are `[x,y,w,h]` in
layout coordinates. Floats carry nine significant digits at most. Unresolved
axes, nonfinite geometry and ratios outside [0,1] are skipped.

The hook observes node geometry computed by `area_make_pair_for_node`,
including projected trees. It does not record standalone fit probes, policy
selection, window assignments, or whether frames reached the screen. No
window, app, Space or display identifiers, titles, paths, labels, commands,
timestamps or raw events enter the record. Geometry and decision order can
still describe your setup; inspect before sharing. This is separate from
[workspace event replay](workspace_trace.md).

## Verify and reduce offline

Use Python 3.8+ and a C11 `cc` on a POSIX host. Run from a trusted checkout:
the tool builds a temporary helper from `scripts/layout_decision_replay.c`
and `src/view_geometry.h`. It uses the current production `area_split_pair`,
not a second implementation. Neither command starts a daemon, reads live
state, or needs a network connection.

```sh
python3 -B scripts/layout_decision.py verify "$HOME/splits.jsonl"
python3 -B scripts/layout_decision.py reduce "$HOME/splits.jsonl" regression.jsonl
python3 -B scripts/layout_decision.py verify regression.jsonl
```

`verify` checks the entire input schema and sequence, then compares all eight
child coordinates and dimensions as binary32 values without tolerance. Exit
0 means a match; 1 reports the first differing sequence, field, expected and
observed values; 2 means malformed input or a tool error. A missing final
newline, empty trace, duplicate or unknown field, nonfinite value, sequence
gap, line longer than 512 bytes, or record beyond the capture limit is an
error. A complete prefix cannot reveal that later records are missing.

`reduce` validates the whole trace before creating a new mode-0600 file.
Since decisions have no inter-row dependencies, the first mismatch alone is
a minimal reproducer. The fixture starts at sequence 1 and retains the
recorded expectation, **not** the replay result. Verify it on both revisions:
it should still fail on the regression and pass after the fix. When there is
no mismatch, select a known-good example explicitly with `--sequence N`.
Review the expectation and privacy before adding the resulting `.jsonl` to
`tests/portable/layout_decisions/`. A recorded result is not proof that the
original behavior was correct.

Run `python3 -B tests/layout_decision_test.py` to exercise capture, replay,
reduction and all checked-in fixtures without a daemon or Apple frameworks.
To exercise the actual node hook on macOS using synthetic trees, choose a
fresh output path and run:

```sh
make -C tests core-build
env YABAI_LAYOUT_SEED=17 YABAI_LAYOUT_DECISIONS="$HOME/seed17.jsonl" \
    ./tests/bin/ordinary/tests --filter layout_properties_
python3 -B scripts/layout_decision.py verify "$HOME/seed17.jsonl"
python3 -B scripts/layout_decision.py reduce "$HOME/seed17.jsonl" example.jsonl --sequence 1
```
