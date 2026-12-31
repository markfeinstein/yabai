#!/usr/bin/env python3
import json
import os
from pathlib import Path
import plistlib
import subprocess
import sys
import tempfile
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "examples/alfred"
PACKAGE = SOURCE / "Yabai Commands.alfredworkflow"


def main():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        package = folder / "test.alfredworkflow"
        subprocess.run([sys.executable, ROOT / "scripts/build-alfred-workflow.py", package], check=True)
        assert package.read_bytes() == PACKAGE.read_bytes(), "rebuild the shipped workflow"
        with ZipFile(package) as archive:
            assert archive.namelist() == ["info.plist", "palette.sh"]
            assert archive.testzip() is None
            workflow = plistlib.loads(archive.read("info.plist"))
            archive.extractall(folder)
        inputs, action = workflow["objects"]
        assert inputs["type"] == "alfred.workflow.input.scriptfilter"
        assert action["type"] == "alfred.workflow.action.script"
        assert workflow["connections"][inputs["uid"]][0]["destinationuid"] == action["uid"]
        assert inputs["config"]["keyword"] == "yabai"
        assert inputs["config"]["argumenttype"] == 1
        assert all(obj["config"]["scriptargtype"] == 1 for obj in (inputs, action))

        fake = folder / "fake yabai"
        fake.write_text("#!/bin/sh\nprintf '<%s>\\n' \"$#\" \"$@\"\n", encoding="utf-8")
        fake.chmod(0o755)

        def invoke(obj, query=None, binary=fake):
            argv = ["/bin/sh", "-c", obj["config"]["script"], "alfred"]
            if query is not None:
                argv.append(query)
            return subprocess.run(argv, env={**os.environ, "YABAI_BIN": str(binary)}, cwd=folder,
                                  capture_output=True, text=True)

        query = 'text with spaces " $(touch unexpected)'
        result = invoke(inputs, query)
        assert result.returncode == 0 and result.stdout.splitlines() == ["<3>", "<--palette>", "<--alfred>", f"<{query}>"]
        assert not (folder / "unexpected").exists()
        result = invoke(inputs)
        assert result.returncode == 0 and result.stdout.splitlines() == ["<3>", "<--palette>", "<--alfred>", "<>"]
        result = invoke(action, "focus-right")
        assert result.returncode == 0 and result.stdout.splitlines() == ["<3>", "<--palette>", "<--run>", "<focus-right>"]
        missing = folder / "missing"
        result = invoke(inputs, "focus", binary=missing)
        assert result.returncode == 0 and json.loads(result.stdout)["items"][0]["valid"] is False
        result = invoke(action, "focus-right", binary=missing)
        assert result.returncode != 0 and "YABAI_BIN" in result.stderr
        palette_sh = (folder / "palette.sh").read_text(encoding="utf-8")
        assert palette_sh.index("/Applications/Yabai.app/Contents/MacOS/yabai") < palette_sh.index("/opt/homebrew/bin/yabai")
    print("Alfred workflow tests passed")


if __name__ == "__main__":
    main()
