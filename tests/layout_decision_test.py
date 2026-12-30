#!/usr/bin/env python3
"""Exercise capture and offline replay without a daemon or macOS frameworks."""

import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
CAPTURE_ENV = "YABAI_LAYOUT_DECISIONS"
SCRIPT = ROOT / "scripts" / "layout_decision.py"
FIXTURES = ROOT / "tests" / "portable" / "layout_decisions"


class LayoutDecisionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.build.cleanup)
        cls.driver = Path(cls.build.name) / "capture"
        subprocess.run(["cc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
                        "tests/portable/layout_decision_capture.c", "-lm", "-pthread", "-o", cls.driver],
                       cwd=ROOT, check=True)

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.trace = self.directory / "private-path.jsonl"

    def capture(self, path=None):
        env = os.environ.copy()
        env.pop(CAPTURE_ENV, None)
        if path is not None:
            env[CAPTURE_ENV] = str(path)
        result = subprocess.run([self.driver], cwd=self.directory, env=env, capture_output=True,
                                check=True, timeout=10)
        self.assertNotIn(b"private-path", result.stdout + result.stderr)
        return result

    def replay(self, *args, status=0):
        trap = self.directory / "should-not-record"
        result = subprocess.run([sys.executable, "-B", SCRIPT, *args], cwd=self.directory,
                                env={**os.environ, CAPTURE_ENV: str(trap)}, text=True,
                                capture_output=True, timeout=20)
        self.assertEqual(result.returncode, status, result.stderr)
        self.assertFalse(trap.exists())
        self.assertNotIn("private-path", result.stdout + result.stderr)
        return result

    def test_capture_requires_new_absolute_path(self):
        self.capture()
        self.capture("")
        self.capture(self.trace.name)
        self.assertEqual(list(self.directory.iterdir()), [])
        self.trace.write_text("unchanged")
        self.capture(self.trace)
        self.assertEqual(self.trace.read_text(), "unchanged")
        link = self.directory / "link"
        target = self.directory / "new"
        link.symlink_to(target)
        self.capture(link)
        self.assertFalse(target.exists())

    def test_capture_is_bounded_private_and_deterministic(self):
        self.capture(self.trace)
        self.assertEqual(stat.S_IMODE(self.trace.stat().st_mode), 0o600)
        data = self.trace.read_bytes()
        self.assertTrue(data.endswith(b"\n"))
        rows = [json.loads(line) for line in data.splitlines()]
        self.assertEqual(len(rows), 4096)
        self.assertEqual(rows[0], {
            "version": 1, "sequence": 1, "kind": "bsp-split", "split": "y", "gap": 7,
            "ratio": 0.300000012, "parent": [-10.25, 20, 101, 81],
            "left": [-10.25, 20, 28, 81], "right": [24.75, 20, 65, 81],
        })
        self.assertEqual(rows[1]["right"], [-10.25, 101, 101, 0])
        self.assertEqual(rows[2]["gap"], -(2**31))
        for i, row in enumerate(rows, 1):
            self.assertEqual(row.keys(), rows[0].keys())
            self.assertEqual(row["sequence"], i)
        other = self.directory / "other"
        self.capture(other)
        self.assertEqual(other.read_bytes(), data)

    def test_verify_and_promote_matching_decision(self):
        self.capture(self.trace)
        self.assertIn("verified 4096", self.replay("verify", self.trace).stdout)
        fixture = self.directory / "fixture.jsonl"
        self.replay("reduce", self.trace, fixture, status=2)
        self.replay("reduce", self.trace, fixture, "--sequence", "4097", status=2)
        self.assertFalse(fixture.exists())
        self.replay("reduce", self.trace, fixture, "--sequence", "3")
        self.assertEqual(stat.S_IMODE(fixture.stat().st_mode), 0o600)
        self.assertEqual(json.loads(fixture.read_text())["gap"], -(2**31))
        self.assertIn("verified 1", self.replay("verify", fixture).stdout)

    def test_replay_uses_recorded_inputs_and_rejects_overlong_stream(self):
        self.capture(self.trace)
        lines = self.trace.read_text().splitlines()
        row = json.loads(lines[0])
        self.trace.write_text(json.dumps({**row, "ratio": 0.5}) + "\n")
        mismatch = self.replay("verify", self.trace, status=1).stderr
        self.assertIn("left.w: expected 28, got 47", mismatch)
        lines.append(json.dumps({**row, "sequence": 4097}))
        self.trace.write_text("\n".join(lines) + "\n")
        self.assertIn("sequence 4097", self.replay("verify", self.trace, status=2).stderr)

    def test_reduction_preserves_first_failure_and_expected_geometry(self):
        self.capture(self.trace)
        rows = [json.loads(line) for line in self.trace.read_text().splitlines()[:4]]
        rows[1]["right"][1] += 1
        rows[2]["left"][3] += 128
        self.trace.write_text("".join(json.dumps(row) + "\n" for row in rows))
        mismatch = self.replay("verify", self.trace, status=1).stderr
        self.assertIn("sequence 2", mismatch)
        self.assertIn("right.y", mismatch)
        fixture = self.directory / "fixture.jsonl"
        self.replay("reduce", self.trace, fixture)
        self.assertEqual(json.loads(fixture.read_text()), {**rows[1], "sequence": 1})
        self.assertIn("sequence 1", self.replay("verify", fixture, status=1).stderr)
        other = self.directory / "other.jsonl"
        self.replay("reduce", fixture, other)
        self.assertEqual(fixture.read_bytes(), other.read_bytes())
        self.replay("reduce", self.trace, fixture, "--sequence", "1", status=2)
        self.assertEqual(fixture.read_bytes(), other.read_bytes())

    def test_rejects_invalid_traces_without_echo_or_partial_fixture(self):
        self.capture(self.trace)
        line = self.trace.read_text().splitlines()[0]
        row = json.loads(line)
        fixture = self.directory / "fixture.jsonl"
        malformed = ["", "\n", line, line + "\n" + line + "\n", "x" * 1024 + "\n",
                     line.replace('{', '{"gap":7,') + "\n", "{private-path}\n"]
        for key, value in [("title", "private-path"), ("sequence", True), ("version", 2),
                           ("kind", "private-path"), ("gap", 2**31), ("gap", 0.5),
                           ("ratio", 1.00000001), ("ratio", float("nan")), ("split", "auto"),
                           ("right", [0, 1, 2]), ("left", [0, 1, True, 4]),
                           ("parent", [1e50, 0, 0, 0]), ("parent", [0, 0, 1, "private-path"])]:
            malformed.append(json.dumps({**row, key: value}) + "\n")
        malformed.append(line + "\n{private-path}\n")
        for i, text in enumerate(malformed):
            with self.subTest(i=i):
                self.trace.write_text(text)
                self.replay("verify", self.trace, status=2)
                self.replay("reduce", self.trace, fixture, "--sequence", "1", status=2)
                self.assertFalse(fixture.exists())

    def test_checked_in_fixtures(self):
        fixtures = sorted(FIXTURES.glob("*.jsonl"))
        self.assertTrue(fixtures)
        for fixture in fixtures:
            with self.subTest(fixture=fixture.name):
                self.replay("verify", fixture)


if __name__ == "__main__":
    unittest.main()
