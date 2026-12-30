#!/usr/bin/env python3

import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "workspace_trace.py"
DISPLAY_QUERY = ["-m", "query", "--displays",
                 "id,index,frame,visible-frame,spaces,has-focus"]
SPACE_QUERY = ["-m", "query", "--spaces",
               "id,index,type,display,windows,first-window,last-window,has-focus,is-visible,is-native-fullscreen"]
WINDOW_QUERY = ["-m", "query", "--windows",
                "id,frame,display,space,stack-index,has-focus,is-native-fullscreen,is-visible,is-minimized,is-hidden,is-floating,is-sticky"]
EXPLAIN = ["-m", "space", "--explain"]
TREE = ["-m", "query", "--tree"]
PLACEMENT = ["-m", "window", "--explain"]
SNAPSHOT = {"event": "snapshot", "sequence": 0, "window": 11, "space": 91, "display": 4}
SENSITIVE = "PRIVATE /Users/example/Documents/nonpublic"


def json_lines(text):
    return [json.loads(line) for line in text.splitlines()]


class WorkspaceTraceTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)
        self.fake = self.directory / "yabai"
        self.fake.write_text(f"#!{sys.executable}\n" + """
import json
from pathlib import Path
import signal
import sys

folder = Path(__file__).parent
args = sys.argv[1:]
with (folder / 'calls.jsonl').open('a') as log:
    print(json.dumps(args), file=log)
fixture = json.loads((folder / 'fixture.json').read_text())
if args[:2] == ['-m', 'subscribe']:
    if fixture.get('idle'):
        def stop(signum, frame):
            (folder / 'subscription-stopped').touch()
            sys.exit(0)
        signal.signal(signal.SIGTERM, stop)
        signal.alarm(5)
    for entry in fixture['events']:
        print(entry if isinstance(entry, str) else json.dumps(entry), flush=True)
    if fixture.get('idle'):
        signal.pause()
    sys.exit(1)
reply = fixture['queries'][' '.join(args)]
print(reply['stderr'], file=sys.stderr)
print(reply['stdout'])
sys.exit(reply['status'])
""", encoding="utf-8")
        self.fake.chmod(0o700)
        self.fixture = {"queries": {}, "events": []}

    def reply(self, argv, data=None, *, status=0, stdout=None):
        self.fixture["queries"][" ".join(argv)] = {
            "status": status, "stdout": json.dumps(data) if stdout is None else stdout,
            "stderr": SENSITIVE,
        }

    def run_trace(self, *args):
        (self.directory / "fixture.json").write_text(json.dumps(self.fixture), encoding="utf-8")
        return subprocess.run(
            [sys.executable, str(SCRIPT), *map(str, args)], cwd=self.directory,
            env={**os.environ, "PATH": str(self.directory)},
            text=True, capture_output=True, timeout=10,
        )

    def calls(self):
        path = self.directory / "calls.jsonl"
        return json_lines(path.read_text(encoding="utf-8")) if path.exists() else []

    def assert_report(self, result, status=0):
        self.assertEqual(result.returncode, status, result.stderr)
        self.assertNotIn(SENSITIVE, result.stdout + result.stderr)

    def test_bundle_projects_known_values_without_retaining_private_fields(self):
        self.reply(DISPLAY_QUERY, [{
            "id": 4, "index": 1, "has-focus": True, "uuid": SENSITIVE, "label": SENSITIVE,
            "frame": {"x": -1440, "y": 0, "w": 1440, "h": 900, "name": SENSITIVE},
        }])
        self.reply(SPACE_QUERY, [{
            "id": 91, "index": 2, "type": "bsp", "display": 1, "windows": [11],
            "uuid": SENSITIVE, "label": SENSITIVE,
        }])
        self.reply(WINDOW_QUERY, [{
            "id": 11, "pid": 123, "app": SENSITIVE, "title": SENSITIVE,
            "display": 1, "space": 2, "has-focus": True, "identifier": SENSITIVE,
        }])
        self.reply(PLACEMENT, {"window": 11, "managed": 1, "history": [
            {"event": "rule_apply", "index": 2, "label": SENSITIVE},
            {"event": "tiled", "space": 91, "label": SENSITIVE}, {"event": SENSITIVE}
        ]})
        self.reply(EXPLAIN, {
            "auto_balance": {"value": 3, "source": "space", "layer": "mode"},
            "layout": {"value": "bsp", "source": "global", "policy": 0, "path": SENSITIVE},
            "window_gap": {"value": 4, "source": "space", "policy": 1},
            "left_padding": {"value": SENSITIVE, "source": "space", "policy": 1},
            "right_padding": {"value": 7, "source": SENSITIVE, "policy": 1},
            SENSITIVE: {"value": 12, "source": "space", "policy": 1},
        })
        leaf = {
            "frame": {"x": 0, "y": 0, "w": 100, "h": 100}, "split": "none", "ratio": 0.5,
            "windows": [11], "order": [11], "zoom": False, "children": [],
        }
        root = {**leaf, "split": "vertical", "windows": [], "order": [], "children": [leaf, leaf]}
        self.reply(TREE, {
            "sid": 91, "layout": "bsp", "insertion": 11, "root": {
                **root, "children": [{**leaf, "title": SENSITIVE, SENSITIVE: "not retained"}, leaf],
            }, "config": SENSITIVE,
        })
        bundle = self.directory / "bundle.json"
        result = self.run_trace("bundle", bundle)
        self.assert_report(result)
        text = bundle.read_text(encoding="utf-8")
        self.assertNotIn(SENSITIVE, text)
        self.assertEqual(json.loads(text), {
            "version": 1,
            "displays": {"status": "ok", "data": [{
                "id": 4, "index": 1, "has-focus": True,
                "frame": {"x": -1440, "y": 0, "w": 1440, "h": 900},
            }]},
            "spaces": {"status": "ok", "data": [{
                "id": 91, "index": 2, "type": "bsp", "display": 1, "windows": [11],
            }]},
            "windows": {"status": "ok", "data": [{
                "id": 11, "display": 1, "space": 2, "has-focus": True,
            }]},
            "space-explain": {"status": "ok", "data": {
                "auto_balance": {"value": 3, "source": "space", "layer": "mode"},
                "layout": {"value": "bsp", "source": "global", "policy": 0},
                "window_gap": {"value": 4, "source": "space", "policy": 1},
            }},
            "placement": {"status": "ok", "data": {"window": 11, "managed": True,
                "history": [{"event": "rule_apply", "index": 2}, {"event": "tiled", "space": 91}]}},
            "tree": {"status": "ok", "data": {"sid": 91, "layout": "bsp", "insertion": 11, "root": root}},
        })
        self.assertIs(json.loads(text)["placement"]["data"]["managed"], True)
        self.assertEqual(self.calls(), [DISPLAY_QUERY, SPACE_QUERY, WINDOW_QUERY, EXPLAIN, TREE, PLACEMENT])
        self.assertEqual(stat.S_IMODE(bundle.stat().st_mode), 0o600)

    def test_bundle_handles_unavailable_proposed_commands_and_invalid_required_query(self):
        self.reply(DISPLAY_QUERY, [{"id": 4, "frame": {"x": float("inf"), "y": SENSITIVE}}])
        self.reply(SPACE_QUERY, [{"id": True}])
        self.reply(WINDOW_QUERY, [])
        self.reply(PLACEMENT, status=1)
        self.reply(EXPLAIN, status=1, stdout=SENSITIVE)
        self.reply(TREE, {"sid": 91, "layout": SENSITIVE, "insertion": 0, "root": None})
        bundle = self.directory / "partial.json"
        self.assert_report(self.run_trace("bundle", bundle), 1)
        text = bundle.read_text(encoding="utf-8")
        self.assertNotIn(SENSITIVE, text)
        self.assertEqual(json.loads(text), {
            "version": 1, "displays": {"status": "ok", "data": [{"id": 4}]},
            "spaces": {"status": "invalid"}, "windows": {"status": "ok", "data": []},
            "placement": {"status": "unavailable"},
            "space-explain": {"status": "unavailable"}, "tree": {"status": "invalid"},
        })

    def test_bundle_succeeds_on_current_daemon_without_proposed_commands(self):
        for argv in (DISPLAY_QUERY, SPACE_QUERY, WINDOW_QUERY):
            self.reply(argv, [])
        for argv in (EXPLAIN, TREE, PLACEMENT):
            self.reply(argv, status=1)
        bundle = self.directory / "baseline.json"
        self.assert_report(self.run_trace("bundle", bundle))
        self.assertEqual(json.loads(bundle.read_text(encoding="utf-8"))["tree"], {"status": "unavailable"})
        self.reply(TREE, {"sid": 91, "layout": "float", "insertion": 0, "root": None})
        bundle = self.directory / "floating.json"
        self.assert_report(self.run_trace("bundle", bundle))
        self.assertIsNone(json.loads(bundle.read_text(encoding="utf-8"))["tree"]["data"]["root"])

    def test_record_projects_events_stops_at_count_and_refuses_overwrite(self):
        event = {"event": "window_focused", "sequence": 1, "window": 12}
        self.fixture["events"] = [{**SNAPSHOT, "title": SENSITIVE},
                                  {**event, "pid": 123, "title": SENSITIVE}, SENSITIVE]
        trace = self.directory / "trace.jsonl"
        self.assert_report(self.run_trace("record", trace, "--events", 1))
        self.assertEqual(json_lines(trace.read_text(encoding="utf-8")), [SNAPSHOT, event])
        self.assertEqual(stat.S_IMODE(trace.stat().st_mode), 0o600)
        calls = self.calls()
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0][:2], ["-m", "subscribe"])
        self.assertIn("window_focused", calls[0][2:])
        self.assertIn("display_removed", calls[0][2:])
        self.assertNotIn("window_title_changed", calls[0][2:])
        self.assertFalse(any(arg.startswith("application_") for arg in calls[0][2:]))
        self.assert_report(self.run_trace("record", trace), 1)
        self.assertEqual(self.calls(), calls)
        self.assertEqual(json_lines(trace.read_text(encoding="utf-8")), [SNAPSHOT, event])

    def test_record_snapshot_limit_stops_an_idle_subscription(self):
        self.fixture["events"] = [SNAPSHOT]
        self.fixture["idle"] = True
        trace = self.directory / "snapshot.jsonl"
        self.assert_report(self.run_trace("record", trace, "--events", 0))
        self.assertTrue((self.directory / "subscription-stopped").exists())
        self.assertEqual(json_lines(trace.read_text(encoding="utf-8")), [SNAPSHOT])

    def test_record_preserves_valid_prefix_on_disconnect(self):
        self.fixture["events"] = [SNAPSHOT]
        trace = self.directory / "disconnected.jsonl"
        result = self.run_trace("record", trace, "--events", 1)
        self.assert_report(result, 1)
        self.assertIn("subscription ended", result.stderr)
        self.assertEqual(json_lines(trace.read_text(encoding="utf-8")), [SNAPSHOT])

    def test_record_rejects_unexpected_frame_and_keeps_only_redacted_prefix(self):
        self.fixture["events"] = [{**SNAPSHOT, "label": SENSITIVE},
                                  {"event": "space_changed", "sequence": 1, "space": 92, "previous": SENSITIVE}]
        trace = self.directory / "invalid-recording.jsonl"
        result = self.run_trace("record", trace)
        self.assert_report(result, 1)
        self.assertIn("missing or invalid event ID at line 2", result.stderr)
        self.assertEqual(json_lines(trace.read_text(encoding="utf-8")), [SNAPSHOT])

    def test_replay_tracks_focus_docking_space_changes_and_mission_control_offline(self):
        raw = [SNAPSHOT,
               {"event": "window_focused", "window": 12, "command": SENSITIVE},
               {"event": "window_minimized", "window": 12},
               {"event": "window_deminimized", "window": 12},
               {"event": "display_removed", "display": 4},
               {"event": "display_added", "display": 7},
               {"event": "display_changed", "display": 7, "previous": 4},
               {"event": "space_destroyed", "space": 91},
               {"event": "space_changed", "space": 92, "previous": 91},
               {"event": "dock_did_restart"}, {"event": "system_woke"},
               {"event": "mission_control_enter"}, {"event": "mission_control_exit"},
               {"event": "window_focused", "window": 13},
               {"event": "window_destroyed", "window": 12},
               {"event": "window_destroyed", "window": 13}]
        trace = self.directory / "replay.jsonl"
        trace.write_text("".join(json.dumps({**event, "sequence": seq}) + "\n"
                                 for seq, event in enumerate(raw)), encoding="utf-8")
        result = self.run_trace("replay", trace)
        self.assert_report(result)
        self.assertEqual(self.calls(), [])
        self.assertEqual(self.run_trace("replay", trace).stdout, result.stdout)
        rows = json_lines(result.stdout)
        self.assertEqual([row["event"]["event"] for row in rows], [event["event"] for event in raw])
        self.assertEqual(rows[0]["focus"], {"window": 11, "space": 91, "display": 4})
        self.assertEqual([row["focus"]["window"] for row in rows],
                         [11, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 13, 13, 0])
        self.assertEqual([row["focus"]["display"] for row in rows[:7]], [4, 4, 4, 4, 0, 0, 7])
        self.assertEqual(rows[7]["focus"]["space"], 0)
        self.assertEqual(rows[8]["focus"]["space"], 92)
        self.assertEqual(rows[6]["event"]["previous"], 4)
        self.assertEqual([rows[i]["mission-control"] for i in (0, 11, 12)], [None, True, False])

    def test_replay_rejects_invalid_streams_without_echoing_input(self):
        valid = json.dumps(SNAPSHOT) + "\n"
        for label, text in {
            "empty": "", "truncated": valid.rstrip(),
            "missing snapshot": '{"event":"system_woke","sequence":0}\n',
            "duplicate snapshot": valid + json.dumps({**SNAPSHOT, "sequence": 1}) + "\n",
            "sequence gap": valid + '{"event":"system_woke","sequence":2}\n',
            "invalid id": valid + '{"event":"window_focused","sequence":1,"window":true}\n',
            "unknown event": valid + json.dumps({"event": SENSITIVE, "sequence": 1}) + "\n",
            "invalid JSON": valid + SENSITIVE + "\n",
        }.items():
            with self.subTest(label=label):
                trace = self.directory / "invalid.jsonl"
                trace.write_text(text, encoding="utf-8")
                self.assert_report(self.run_trace("replay", trace), 1)
                self.assertEqual(self.calls(), [])


if __name__ == "__main__":
    unittest.main()
