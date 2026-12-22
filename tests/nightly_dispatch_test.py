#!/usr/bin/env python3

import json
import os
import plistlib
import re
import shlex
import subprocess
import tempfile
import textwrap
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = ROOT / ".github/workflows/nightly.yml"
RELEASE_WORKFLOW = ROOT / ".github/workflows/release.yml"
TAG = "nightly-20261207"
AUTOMATION_ENTITLEMENTS = {"com.apple.security.automation.apple-events": True}
AUTOMATION_PURPOSE = "Yabai asks a running app to open a new window when you use a new-window shortcut."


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


class ReleaseAutomationTests(unittest.TestCase):
    def release_step(self, name):
        workflow = RELEASE_WORKFLOW.read_text(encoding="utf-8")
        return workflow.split(f"      - name: {name}\n", 1)[1].split("\n      - name:", 1)[0]

    def test_bundle_and_embedded_purpose_match(self):
        plist = plistlib.loads((ROOT / "assets/Info.plist").read_bytes())
        self.assertEqual(plist.get("NSAppleEventsUsageDescription"), AUTOMATION_PURPOSE)
        bundle = (ROOT / "nix/packages/app-bundle.nix").read_text(encoding="utf-8")
        self.assertIn(f'NSAppleEventsUsageDescription = "{AUTOMATION_PURPOSE}";', bundle)

    def test_only_the_apple_events_entitlement_is_requested(self):
        path = ROOT / "assets/yabai.entitlements"
        self.assertTrue(path.is_file(), "the Apple Events signing plist is missing")
        self.assertEqual(plistlib.loads(path.read_bytes()), AUTOMATION_ENTITLEMENTS)
        stage = self.release_step("Stage unsigned application")
        self.assertIn('install -m 0644 assets/yabai.entitlements "$RUNNER_TEMP/yabai.entitlements"', stage)
        upload = self.release_step("Upload unsigned application")
        self.assertIn("${{ runner.temp }}/yabai.entitlements", upload)

    def test_workflow_signs_only_the_app_and_verifies_its_main_executable(self):
        signing = self.release_step("Sign application").replace("\\\n", " ")
        commands = [shlex.split(line) for line in signing.splitlines()
                    if line.lstrip().startswith("/usr/bin/codesign ")]
        self.assertEqual(commands, [[
            "/usr/bin/codesign", "--force", "--sign", "$SIGNING_IDENTITY",
            "--keychain", "$SIGNING_KEYCHAIN", "--identifier", "$SIGNING_IDENTIFIER",
            "--options", "runtime", "--timestamp", "--entitlements", "$entitlements", "$SIGNED_APP",
        ]])
        self.assertIn('/usr/bin/plutil -convert json -o - "$RUNNER_TEMP/download/yabai.entitlements"', signing)
        self.assertIn('entitlements="$RUNNER_TEMP/signing/yabai.entitlements"', signing)
        self.assertIn('/usr/bin/plutil -convert xml1 -o "$entitlements" -', signing)
        self.assertIn(json.dumps(AUTOMATION_ENTITLEMENTS, separators=(",", ":")), signing)
        verify = self.release_step("Verify signed application")
        self.assertIn('/usr/bin/codesign --display --entitlements - --xml "$executable"', verify)
        self.assertIn(json.dumps(AUTOMATION_ENTITLEMENTS, separators=(",", ":")), verify)
        self.assertRegex(verify, re.escape('-extract NSAppleEventsUsageDescription raw -expect string')
                         + r'.*\n\s*"\$SIGNED_APP/Contents/Info.plist"')

    def test_source_bundle_signs_and_checks_the_app_main_executable(self):
        bundle = (ROOT / "nix/packages/app-bundle.nix").read_text(encoding="utf-8")
        self.assertIn('--entitlements ${entitlements} "$app"', bundle)
        self.assertIn('entitlements = ../../assets/yabai.entitlements;', bundle)
        self.assertIn('/usr/bin/codesign --display --entitlements - --xml "$app/Contents/MacOS/yabai"', bundle)
        self.assertIn('/usr/bin/plutil -convert json -o - ${entitlements}', bundle)


if __name__ == "__main__":
    unittest.main()
