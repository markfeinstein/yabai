#!/usr/bin/env python3
"""Verify or reduce independent BSP split decisions, entirely offline."""

import argparse
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


FIELDS = {"version", "sequence", "kind", "split", "gap", "ratio", "parent", "left", "right"}
COMPONENTS = ("left.x", "left.y", "left.w", "left.h", "right.x", "right.y", "right.w", "right.h")
# Host-local pipe to layout_decision_replay.c. Only inputs reach the production helper.
INPUT = struct.Struct("=ii5f")
OUTPUT = struct.Struct("=8f")


def unique_fields(pairs):
    row = dict(pairs)
    if len(row) != len(pairs):
        raise ValueError
    return row


def float32(value):
    if type(value) not in (int, float):
        raise ValueError
    result, = struct.unpack("=f", struct.pack("=f", value))
    if not math.isfinite(result) or (value and not result):
        raise ValueError
    return result


def parse_row(line, sequence):
    row = json.loads(line.decode("ascii"), object_pairs_hook=unique_fields)
    if (not isinstance(row, dict) or row.keys() != FIELDS or
            type(row["version"]) is not int or row["version"] != 1 or
            type(row["sequence"]) is not int or row["sequence"] != sequence or
            row["kind"] != "bsp-split" or row["split"] not in ("x", "y") or
            type(row["gap"]) is not int or not -(2**31) <= row["gap"] < 2**31):
        raise ValueError
    ratio = float32(row["ratio"])
    if not 0 <= row["ratio"] <= 1:
        raise ValueError
    row["ratio"] = ratio
    for key in ("parent", "left", "right"):
        if not isinstance(row[key], list) or len(row[key]) != 4:
            raise ValueError
        row[key] = [float32(number) for number in row[key]]
    return row


def load_trace(path):
    rows = []
    with open(path, "rb") as trace:
        while line := trace.readline(513):
            sequence = len(rows) + 1
            try:
                if sequence > 4096 or len(line) > 512 or not line.endswith(b"\n"):
                    raise ValueError
                rows.append(parse_row(line, sequence))
            except (ValueError, OverflowError, struct.error) as error:
                raise ValueError(f"invalid decision at sequence {sequence}") from error
    if not rows:
        raise ValueError("empty decision trace")
    return rows


def replay(rows):
    inputs = b"".join(INPUT.pack(row["split"] == "y", row["gap"], row["ratio"], *row["parent"])
                      for row in rows)
    source = Path(__file__).resolve().with_name("layout_decision_replay.c")
    with tempfile.TemporaryDirectory() as directory:
        helper = Path(directory) / "replay"
        # Preserve the separate float multiplication and pixel rounding in area_split_pair.
        subprocess.run(["cc", "-std=c11", "-O2", "-ffp-contract=off", source, "-lm", "-o", helper],
                       check=True, capture_output=True, timeout=30)
        result = subprocess.run([helper], input=inputs, check=True, capture_output=True, timeout=10)
    if len(result.stdout) != OUTPUT.size * len(rows):
        raise ValueError("incomplete geometry replay")
    for row, actual in zip(rows, OUTPUT.iter_unpack(result.stdout)):
        for field, expected, observed in zip(COMPONENTS, row["left"] + row["right"], actual):
            if expected != observed:
                return row["sequence"], f"{field}: expected {expected:.9g}, got {observed:.9g}"
    return None


def reduce_trace(rows, mismatch, sequence, output):
    if sequence is None:
        if not mismatch:
            raise ValueError("no mismatch; use --sequence to select a matching decision")
        sequence = mismatch[0]
    if not 1 <= sequence <= len(rows):
        raise ValueError("sequence outside trace")
    # Each row is self-contained: one row is the smallest reproducer. Never
    # replace its recorded expectations with the replay's observed geometry.
    fixture = {**rows[sequence - 1], "sequence": 1}
    data = json.dumps(fixture, sort_keys=True, separators=(",", ":"), allow_nan=False)
    fd = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w", encoding="ascii") as stream:
        stream.write(data + "\n")
    print(f"reduced sequence {sequence} to 1 decision")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    verify = commands.add_parser("verify", help="compare recorded and recomputed geometry")
    verify.add_argument("trace")
    reduce = commands.add_parser("reduce", help="save the first mismatch as a one-row fixture")
    reduce.add_argument("trace")
    reduce.add_argument("output")
    reduce.add_argument("--sequence", type=int, help="select this decision even if it matches")
    args = parser.parse_args()
    try:
        action = "read decision trace"
        rows = load_trace(args.trace)
        action = "build or run the C replay helper"
        mismatch = replay(rows)
        if args.command == "reduce":
            action = "write new fixture"
            reduce_trace(rows, mismatch, args.sequence, args.output)
        elif mismatch:
            print(f"mismatch at sequence {mismatch[0]}: {mismatch[1]}", file=sys.stderr)
            return 1
        else:
            print(f"verified {len(rows)} BSP split decisions")
        return 0
    except ValueError as error:
        print(error, file=sys.stderr)
    except (OSError, subprocess.SubprocessError):
        print(f"cannot {action}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
