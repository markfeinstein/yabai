# Native macOS tabs: layout contract and evidence required

Native AppKit tabs are not yabai stacks. Opening, selecting, or closing a tab while its native group survives should leave that group in the same tile: the same BSP leaf and split ratio, zoom target, yabai stack membership and order, insertion point, and declarative scaffold slot. Detaching exposes a separate tile; merging removes the absorbed tile and keeps the surviving group. Unrelated windows must remain independent even if they belong to the same process and look identical.

**Production status: not enabled.** The [recorder report](../scripts/native_tab_event_recorder.md#current-controlled-negative-evidence) documents five-repeat close, minimize/restore, and hide/unhide controls on macOS 27.0.1. No real positive traces or reviewed macOS 27.2-family batches were available in this checkout. The dormant identity transaction from local history (`9d7257b`) was removed as unreachable (`029bd68`); it is not an existing implementation to switch on.

## What offline replay establishes

- [Layout replay](../tests/src/window_ordered.c) checks the tile contract against synthetic before/after trees. The fixture supplies the outgoing and incoming representatives; the oracle does not infer that they are tabs. It rejects split, zoom, stack-order, scaffold, and unrelated-member changes. A second test uses the real tiling and order-out primitives on fake IDs: a separate window adds a tile, taking it out removes only that tile, and independent order-out/insert can move the returning representative to the other side and lose its zoom.
- [Recorder replay](../tests/src/native_tab_event_recorder.c) covers both SLS notification orders, absent notifications, same-ID returns, one-sided inventory changes, ambiguous endpoints, lifecycle events, and readback conflicts. A synthetic tab switch and the disappearance/appearance of two independent lookalikes produce the same comparison and callback signature without an acknowledged close. Both are observational candidates, not identity decisions. A real close marker distinguishes the *controlled action* in a fixture; yabai cannot assume it receives that marker or even a close callback in production.
- The [five-repeat gate](../scripts/native_tab_evidence_gate.py) checks compatibility and repeatability, including that a comparison describes the two distinct ordinals in the resolution and does not contradict the required owner/Space/root/level/lifecycle facts. Five compatible, identical observations are still not proof of native group membership. The recorder surveys on-screen inventory for one PID; same owner, Space, root status, role/title, near-identical frame, adjacency, and 815/816 order are not sufficient as a matcher.

Run without the daemon or real applications:

```sh
make -C tests core-build
./tests/bin/ordinary/tests --filter native_tab
./tests/bin/ordinary/tests --filter window_ordered
./tests/bin/ordinary/tests --filter missed_order_out
make native-tab-evidence-gate
```

## Ghostty acceptance check

Run `python3 tests/integration/ghostty_tabs.py --self-test` for offline controls.
For a separately authorized live check, use an isolated BSP Desktop with two
visible tiles: Ghostty with two native tabs A and B, and another app. Start
`python3 tests/integration/ghostty_tabs.py` in A. At 5 seconds select B, at
15 seconds return to A, and leave focus there until the result. Use a timer;
the script samples at 0, 10 and 20 seconds without changing focus or querying
titles. It requires distinct window IDs and compares both tiles' settled frames,
split positions, stack indices and zoom. A same-ID switch is inconclusive.
This checks observable layout only, not transient movement or group identity;
it does not replace the capture matrix below.

## Missing real evidence: capture plan for an authorized operator

Use the [existing recorder and private-file procedure](../scripts/native_tab_event_recorder.md), only in a separately authorized session with an already-running controlled fixture. Do not change system permissions just to collect traces. Record the exact OS build, architecture, fixture/version token, and existing AX availability. Start on the macOS 27.2-family build being considered; keep OS/build/architecture sets separate and do not generalize them to untested configurations. For a production claim across applications, repeat on each supported native-tab fixture rather than treating one process as representative.

Pre-register one batch per fixture, build, action, and direction. Plan repeats **1–5** before recording; retain failures, missing notifications, and ambiguous attempts instead of replacing them. Before each trace, reset the fixture to the same starting state outside the trace. Allow at least 600 ms of unchanged complete inventory before the action and at least 600 ms of quiet complete inventory after the terminal change; allow extra time for the 100 ms polls. Keep one action per trace, except the deliberately separated reversible control pairs below. Preserve the existing readback, dropped-record, lifecycle, and separation exclusions.

| Action family | Directions or controls to capture |
| --- | --- |
| Open tab | Open a selected new tab; also open without selecting it if supported. |
| Switch tab | Select A → B and B → A in separate batches. |
| Close tab | Close the selected tab with a surviving sibling; separately close an unselected tab with a surviving sibling. |
| Detach and merge | Detach one member to a new window; separately merge a detached or independent window into a known surviving group, recording which side survives. |
| Ordinary close | `--expectation negative-control --direction close`; append `close` only after completion. |
| Minimize and restore | `--expectation negative-control --direction minimize`; append `minimize` and `restore` after their respective completions and leave quiet time between them. |
| Hide and unhide | `--expectation negative-control --direction hide`; append `hide` and `unhide` after their respective completions and leave quiet time between them. |
| Space transition | `--expectation negative-control --direction space-change`; append `space-change` only after completion. |
| Independent lookalikes | Capture two independent same-app windows with closely matching frame, role, title and order, including ordinary close/open or order-out/in handoffs. Also capture unrelated windows changing around a native switch; retain any collisions or extra episodes. |

In addition to the trace, record ground truth independently of visibility: known native group membership and its selected member before and after each action, whether any group survived, whether a tab became a separate window, and whether any affected window was independent. For example, an instrumented AppKit fixture can read its own native tab-group membership. Use fixture-local labels, verify any join to recorder ordinals, and retain only redacted evidence for review; the current v2 recorder does not provide an explicit native group identifier. Do not tag a tab close as an ordinary close control or treat an intended action label as proof of a completed action.

Run the gate on every planned five-trace singleton hypothesis and each lifecycle control. Keep one-sided and same-ID captures for manual review as such: v2 has no separate passing gate class for these topologies, and a blocked candidate batch must not be relabeled or have exclusions removed. For the independent-window controls, compare with the positive signatures without using operator labels or control markers as runtime proof. If an unrelated trace and a tab trace are indistinguishable on signals yabai can actually receive, the matcher must not perform a handoff on those signals.

## Review before production

First review the full capture matrix, not just batches that pass. A passing batch permits a matcher proposal only. Require a corroborated way to identify native group membership that excludes independent lookalikes on the exact supported build; if the current recorder cannot show it, collect the missing observation separately before proposing identity mutation. An inventory absence, a single matched pair, and an 815/816 sequence remain insufficient even in combination.

Only after that review, design and test event-loop admission before the ordinary destructive untile/retile path, including missed notifications and uncertain inventory. Verify that the managed map and tree agree; focus, AX observation, highlight, insertion point, and scaffold refer to the committed representative; stale events cannot migrate a retired or reused ID; and lifecycle, invalid Space, and ambiguous cases continue through ordinary reconciliation. Finally, exercise the real supported tab actions and negative controls in an authorized isolated environment. Offline replay is not runtime confirmation.
