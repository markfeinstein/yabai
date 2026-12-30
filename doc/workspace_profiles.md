# Docking and pending templates

This optional Python 3 client runs in the foreground. It never starts yabai or installs a service. First [save a template](workspace_tools.md) and give its Space a stable label. Put profiles in a separate **JSON** file, not the native JSONC config:

```json
[
  {"displays": 1, "space": "dev", "template": "travel"},
  {"displays": 2, "space": "dev", "template": "desk", "settle_ms": 1500}
]
```

`displays` counts all active displays, including a built-in display if active. Use one profile per count (1–32); this does not distinguish two docks with the same number of displays. Use simple Space labels beginning with an ASCII letter and containing letters, digits, underscores or hyphens, not relative selectors. The settling interval is 250–30000 ms (default 1500).

```sh
python3 scripts/workspace_profiles.py profiles.json
python3 scripts/workspace_profiles.py profiles.json --watch
```

Both commands only preview. The first checks the current setup; the second waits for **future** changes to display IDs or frames. Add `--apply` to either command to permit one strict, undoable restore per settled change. A watcher does not immediately reassert a layout after a manual edit or a duplicate notification. Stop with Ctrl-C. Only `applied` records an edit: use `yabai -m space dev --undo` if it is still the latest eligible edit. Do not undo an `unchanged` result; that could reverse an earlier edit.

Add `--pending 120` to wait up to 120 seconds for missing slots (maximum 600). Window creation or deminimization triggers another preview. The template reserves logical slots only: nothing is moved until every slot matches. No launching, guessing, partial changes or cross-Space moves. Reassign marks before starting if needed; changes to marks alone don't signal arrival. Pending recovery intentionally replaces the arrangement when ready, so cancel before editing it manually.

The client compares two display inventories, resolves the label, previews, then rechecks the topology and Space before a guarded apply. The daemon checks the target Space ID and live layout identities. This isn't a transaction across separate commands: the template and display setup can still change. Don't edit templates during a restore. The daemon rejects unsafe live changes including active drags and Mission Control. A lost stream, unavailable preview, unsettled topology, interrupted wait or unconfirmed apply stops the client with status 1; inspect the workspace before restarting. One-shot mismatches exit 2. No failed mutation is retried. Use `--yabai /path/to/yabai` to select a trusted client.
