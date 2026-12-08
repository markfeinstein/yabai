#!/usr/bin/env python3

import json
import os
import subprocess
import tempfile
import textwrap
import unittest
from pathlib import Path


WORKFLOW = Path(__file__).resolve().parents[1] / ".github/workflows/nightly.yml"
TAG = "nightly-20261207"


def dispatch_script():
    workflow = WORKFLOW.read_text(encoding="utf-8")
    step = workflow.split("      - name: Dispatch protected release workflow\n", 1)[1]
    return textwrap.dedent(step.split("        run: |\n", 1)[1])


class NightlyDispatchTests(unittest.TestCase):
    def run_dispatch(self, *, published=False, active=False):
        with tempfile.TemporaryDirectory(prefix="nightly-dispatch-test-") as temp:
            root = Path(temp)
            gh = root / "gh"
            gh.write_text(
                "#!/usr/bin/env python3\n"
                "import json, os, sys\n"
                "args = sys.argv[1:]\n"
                "if args[:2] == ['release', 'view']:\n"
                "    sys.exit(0 if os.environ['PUBLISHED'] == '1' else 1)\n"
                "if args[:2] == ['run', 'list']:\n"
                "    runs = [{'displayTitle': 'signed-release ' + os.environ['NIGHTLY_TAG'], "
                "'status': 'in_progress', 'url': 'https://example.com/run'}] "
                "if os.environ['ACTIVE'] == '1' else []\n"
                "    print(json.dumps(runs))\n"
                "elif args[:2] == ['workflow', 'run']:\n"
                "    with open(os.environ['CAPTURE'], 'w', encoding='utf-8') as f:\n"
                "        json.dump(args, f)\n"
                "else:\n"
                "    sys.exit('unexpected gh invocation: ' + repr(args))\n",
                encoding="utf-8",
            )
            gh.chmod(0o755)
            capture = root / "dispatch.json"
            env = dict(os.environ, PATH=f"{root}{os.pathsep}{os.environ['PATH']}",
                       GITHUB_REPOSITORY="markfeinstein/yabai", DEFAULT_BRANCH="main",
                       NIGHTLY_TAG=TAG, GITHUB_STEP_SUMMARY=str(root / "summary"),
                       CAPTURE=str(capture), PUBLISHED=str(int(published)), ACTIVE=str(int(active)))
            result = subprocess.run(["bash", "-c", dispatch_script()], env=env,
                                    capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stderr)
            return json.loads(capture.read_text(encoding="utf-8")) if capture.exists() else None

    def test_dispatches_existing_tag_as_workflow_ref(self):
        self.assertEqual(
            self.run_dispatch(),
            ["workflow", "run", "release.yml", "--repo", "markfeinstein/yabai",
             "--ref", f"refs/tags/{TAG}", "--field", f"tag={TAG}"],
        )

    def test_published_release_is_not_dispatched(self):
        self.assertIsNone(self.run_dispatch(published=True))

    def test_active_release_is_not_dispatched_again(self):
        self.assertIsNone(self.run_dispatch(active=True))


if __name__ == "__main__":
    unittest.main()
