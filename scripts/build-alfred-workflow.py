#!/usr/bin/env python3
"""Build a reproducible, importable Yabai Commands workflow."""

import argparse
from pathlib import Path
import stat
from zipfile import ZipFile, ZipInfo

SOURCE = Path(__file__).resolve().parents[1] / "examples" / "alfred"


def build(output):
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "w") as archive:
        for name in ("info.plist", "palette.sh"):
            entry = ZipInfo(name)  # ZIP epoch; no input mtimes or machine paths.
            entry.create_system = 3  # Unix
            entry.external_attr = (stat.S_IFREG | 0o644) << 16
            archive.writestr(entry, (SOURCE / name).read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", nargs="?", type=Path,
                        default=SOURCE / "Yabai Commands.alfredworkflow")
    args = parser.parse_args()
    build(args.output)


if __name__ == "__main__":
    main()
