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


class RunnerRecoveryTests(unittest.TestCase):
    # Jobs and annotations shaped like Actions attempt 3 of run 51081371743.
    def replay(self, stage="sign", attempt=1, patch=None, annotation=True, stale=False,
               first_build="cancelled", extra_job=None, ref=None):
        release = stage != "pin"
        workflow = "release.yml" if release else "pin-artifact.yml"
        primary = {"id": 157811817260, "status": "completed", "conclusion": "cancelled",
                   "name": {"build": "Build unsigned application", "sign": "Sign, notarize, and publish application",
                            "pin": "Pin " + TAG}[stage],
                   "labels": ["macos-26" if attempt == 2 else "xcode-27"],
                   "runner_id": 0, "runner_name": "", "steps": [],
                   "check_run_url": "https://api.github.com/repos/markfeinstein/yabai/check-runs/157811817260"}
        primary.update(patch or {})
        unassigned = {"annotation_level": "failure",
                      "message": "The job was not acquired by Runner of type hosted even after multiple attempts"}
        run = {"status": "completed", "run_attempt": attempt + int(stale), "conclusion": "failure"}
        jobs = [primary]
        if stage == "sign":
            jobs.append({"name": "Build unsigned application", "conclusion": "success"})
        if extra_job:
            jobs.append(extra_job)
        script = (WORKFLOW.parent / "runner-recovery.yml").read_text(encoding="utf-8")
        script = textwrap.dedent(script.split("        run: |\n", 1)[1])
        mock = r'''
            gh() {
                case "$*" in
                    "api repos/markfeinstein/yabai/actions/runs/42/attempts/$ATTEMPT/jobs?per_page=100")
                        printf '%s\n' "$JOBS" ;;
                    'api repos/markfeinstein/yabai/actions/runs/42/attempts/1/jobs?per_page=100')
                        printf '%s\n' "$FIRST" ;;
                    'api repos/markfeinstein/yabai/check-runs/157811817260/annotations')
                        printf '%s\n' "$ANNOTATIONS" ;;
                    'api repos/markfeinstein/yabai/actions/runs/42')
                        printf '%s\n' "$RUN" ;;
                    'api --method POST repos/markfeinstein/yabai/actions/jobs/157811817260/rerun')
                        echo retry >> "$CAPTURE" ;;
                    *) echo "unexpected request: $*" >&2; exit 1 ;;
                esac
            }
            sleep() { :; }
        '''
        with tempfile.TemporaryDirectory(prefix="runner-recovery-") as temp:
            capture = Path(temp) / "requests"
            result = subprocess.run(["bash", "-c", mock + script], timeout=5, text=True, capture_output=True,
                                    env=dict(PATH=os.environ["PATH"], GITHUB_REPOSITORY="markfeinstein/yabai",
                                             RUN_ID="42", ATTEMPT=str(attempt), RUN=json.dumps(run),
                                             WORKFLOW=".github/workflows/" + workflow,
                                             SOURCE_REF=ref or (TAG if release else "main"), DEFAULT_BRANCH="main",
                                             JOBS=json.dumps({"jobs": jobs}), CAPTURE=str(capture),
                                             FIRST=json.dumps({"jobs": [{"name": "Build unsigned application",
                                                                        "conclusion": first_build}]}),
                                             ANNOTATIONS=json.dumps([unassigned] if annotation else [])))
            self.assertEqual(result.returncode, 0, result.stderr)
            return capture.read_text().splitlines() if capture.exists() else []

    def test_retry_only_the_unassigned_job(self):
        for stage in ["build", "sign", "pin"]:
            with self.subTest(stage=stage):
                self.assertEqual(self.replay(stage), ["retry"])
        self.assertEqual(self.replay("sign", attempt=2), ["retry"])

    def test_refuse_replay_and_bound_attempts(self):
        for patch in ({"runner_id": 42}, {"runner_name": "hosted"}, {"steps": [{"name": "Sign"}]},
                      {"conclusion": "failure"}, {"name": "Another job"}, {"labels": ["self-hosted"]}):
            with self.subTest(patch=patch):
                self.assertEqual(self.replay(patch=patch), [])
        self.assertEqual(self.replay(annotation=False), [])
        self.assertEqual(self.replay(stale=True), [])
        self.assertEqual(self.replay("build", attempt=2), [])
        self.assertEqual(self.replay("pin", attempt=2), [])
        self.assertEqual(self.replay("sign", attempt=3), [])
        self.assertEqual(self.replay("sign", attempt=2, first_build="success"), [])
        self.assertEqual(self.replay(extra_job={"conclusion": "failure"}), [])
        self.assertEqual(self.replay(ref="main"), [])
        self.assertEqual(self.replay("pin", ref="feature"), [])

    def test_signing_rerun_checks_publication_before_touching_the_artifact(self):
        workflow = RELEASE_WORKFLOW.read_text(encoding="utf-8")
        signing = workflow.split("\n  sign:\n", 1)[1].split("      - name: Download unsigned application", 1)[0]
        self.assertIn("REQUIRE_UNPUBLISHED: 'true'", signing)
        self.assertIn("run: *check-release", signing)
        guard = textwrap.dedent(workflow.split("run: &check-release |\n", 1)[1].split("\n\n", 1)[0])
        mock = r'''
            gh() {
                printf 'HTTP/2.0 %s\n' "$STATUS"
                test "$STATUS" = 200
            }
        '''
        for status, expected in [(200, 1), (404, 0), (503, 1)]:
            with self.subTest(status=status):
                result = subprocess.run(["bash", "-c", mock + guard], timeout=5, capture_output=True,
                                        env=dict(PATH=os.environ["PATH"], REQUIRE_UNPUBLISHED="true",
                                                 STATUS=str(status), GITHUB_REPOSITORY="markfeinstein/yabai",
                                                 GITHUB_OUTPUT=os.devnull, GITHUB_STEP_SUMMARY=os.devnull,
                                                 RELEASE_TAG=TAG))
                self.assertEqual(result.returncode, expected, result.stderr)


class ReleaseAutomationTests(unittest.TestCase):
    def release_step(self, name):
        workflow = RELEASE_WORKFLOW.read_text(encoding="utf-8")
        return workflow.split(f"      - name: {name}\n", 1)[1].split("\n      - name:", 1)[0]

    def run_release_staging(self, root, *, legacy):
        assets = root / "assets"
        assets.mkdir()
        plist = plistlib.loads((ROOT / "assets/Info.plist").read_bytes())
        if legacy:
            del plist["NSAppleEventsUsageDescription"]
        else:
            (assets / "yabai.entitlements").write_bytes((ROOT / "assets/yabai.entitlements").read_bytes())
        (assets / "Info.plist").write_bytes(plistlib.dumps(plist))
        runner_temp = root / "runner"
        runner_temp.mkdir()

        # Run the workflow steps after version resolution, replacing the build
        # and the macOS-only staging tools with fixture-local effects.
        steps = re.findall(r"(?m)^      - name: (.+)$", RELEASE_WORKFLOW.read_text(encoding="utf-8"))
        start = steps.index("Resolve release version") + 1
        end = steps.index("Stage unsigned application") + 1
        scripts = ["""
            mock_plistbuddy() {
                if [ "$2" = 'Print :CFBundleIdentifier' ]; then
                    echo com.markfeinstein.yabai
                fi
            }
            mock_plutil() { :; }
            mock_ditto() { : > "$5"; }
        """]
        for name in steps[start:end]:
            if name == "Build and test":
                scripts.append('mkdir -p bin/release; touch bin/release/yabai "$RUNNER_TEMP/built"')
            else:
                body = re.search(r"(?m)^        run: \|\n((?:^          [^\n]*\n|^\n)+)", self.release_step(name))[1]
                scripts.append(textwrap.dedent(body)
                               .replace("/usr/libexec/PlistBuddy", "mock_plistbuddy")
                               .replace("/usr/bin/plutil", "mock_plutil")
                               .replace("/usr/bin/ditto", "mock_ditto"))
        result = subprocess.run(
            ["/bin/bash", "-euo", "pipefail", "-c", "\n".join(scripts)], cwd=root,
            env=dict(PATH="/usr/bin:/bin", RUNNER_TEMP=str(runner_temp), RELEASE_TAG="v0.0.1",
                     BASE_VERSION="0.0.1", BUNDLE_VERSION="0.0.1", GITHUB_EVENT_NAME="workflow_dispatch",
                     GITHUB_REF="refs/heads/main", GITHUB_REF_TYPE="branch"),
            capture_output=True, text=True, timeout=10,
        )
        return result, runner_temp

    def test_legacy_tag_retry_from_main_stops_before_build_with_trusted_tag_guidance(self):
        with tempfile.TemporaryDirectory(prefix="release-staging-test-") as temp:
            result, runner_temp = self.run_release_staging(Path(temp), legacy=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("--ref refs/tags/v0.0.1", result.stderr)
            self.assertIn("tag=v0.0.1", result.stderr)
            self.assertIn("trusted pre-Automation tag", result.stderr)
            self.assertIn("existing signing policy", result.stderr)
            self.assertFalse((runner_temp / "built").exists(), "legacy retry reached the build")

    def test_current_tag_retry_from_main_stages_the_tag_entitlements(self):
        with tempfile.TemporaryDirectory(prefix="release-staging-test-") as temp:
            result, runner_temp = self.run_release_staging(Path(temp), legacy=False)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue((runner_temp / "built").is_file())
            self.assertTrue((runner_temp / "unsigned-Yabai.zip").is_file())
            self.assertEqual(plistlib.loads((runner_temp / "yabai.entitlements").read_bytes()),
                             AUTOMATION_ENTITLEMENTS)

    def test_release_checks_out_and_resolves_an_explicit_tag_ref(self):
        self.assertIn("format('refs/tags/{0}', inputs.tag || github.ref_name)",
                      self.release_step("Checkout release tag"))
        self.assertIn('git rev-parse "refs/tags/$RELEASE_TAG^{commit}"',
                      self.release_step("Resolve release version"))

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
