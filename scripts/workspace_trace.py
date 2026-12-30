#!/usr/bin/env python3
"""Collect redacted yabai diagnostics and replay a saved subscription offline."""

import argparse
import json
import math
import os
import subprocess
import sys


QUERY_TIMEOUT = 5  # seconds, per query
MAX_EVENT_BYTES = 4096  # the subscription publisher's body buffer is 512 bytes


def uint32(value):
    return value if type(value) is int and 0 <= value < 2**32 else None


def uint64(value):
    return value if type(value) is int and 0 <= value < 2**64 else None


def integer(value):
    return value if type(value) is int and -2**31 <= value < 2**31 else None


def number(value):
    if type(value) is int:
        return integer(value)
    return value if type(value) is float and math.isfinite(value) else None


def boolean(value):
    return value if type(value) is bool else None


def one_of(*values):
    return lambda value: value if type(value) is str and value in values else None


def array_of(convert):
    def convert_array(value):
        if not isinstance(value, list):
            return None
        items = []
        for item in value:
            item = convert(item)
            if item is None:
                return None
            items.append(item)
        return items
    return convert_array


def project(value, fields):
    """Rebuild an object from typed fields; never forward source keys or values unchecked."""
    result = {}
    if isinstance(value, dict):
        for field, convert in fields.items():
            item = convert(value.get(field))
            if item is not None:
                result[field] = item
    return result


def frame(value):
    result = project(value, dict.fromkeys(("x", "y", "w", "h"), number))
    return result if len(result) == 4 else None


LAYOUT = one_of("default", "bsp", "stack", "float", "accordion_horizontal", "accordion_vertical", "columns", "rows", "scrolling")
SPLIT = one_of("none", "vertical", "horizontal", "auto")
SOURCE = one_of("builtin", "global", "display", "space", "runtime-global", "runtime-space")
DISPLAY_FIELDS = {
    "id": uint32, "index": integer, "frame": frame, "visible-frame": frame,
    "spaces": array_of(integer), "has-focus": boolean,
}
SPACE_FIELDS = {
    "id": uint64, "index": integer, "type": LAYOUT, "display": integer,
    "windows": array_of(uint32), "first-window": uint32, "last-window": uint32,
    "has-focus": boolean, "is-visible": boolean, "is-native-fullscreen": boolean,
}
WINDOW_FIELDS = {
    "id": uint32, "frame": frame, "display": integer, "space": integer, "stack-index": integer,
    "has-focus": boolean, "is-native-fullscreen": boolean, "is-visible": boolean,
    "is-minimized": boolean, "is-hidden": boolean, "is-floating": boolean, "is-sticky": boolean,
}
EXPLAIN_FIELDS = {
    "layout": LAYOUT, "top_padding": integer, "bottom_padding": integer,
    "left_padding": integer, "right_padding": integer, "window_gap": integer,
    "accordion_padding": integer, "single_window_max_width": integer,
    "single_window_min_width": integer, "single_window_width_ratio": number,
    "split_ratio": number, "split_type": SPLIT,
    "auto_balance": uint32,
    "track_limit": integer, "track_weights": array_of(uint32),
}
TREE_FIELDS = {"sid": uint64, "layout": LAYOUT, "insertion": uint32}
NODE_FIELDS = {
    "frame": frame, "split": SPLIT, "ratio": number, "windows": array_of(uint32),
    "order": array_of(uint32), "zoom": boolean,
}


def space_explain(value):
    result = {}
    if isinstance(value, dict):
        for field, convert in EXPLAIN_FIELDS.items():
            entry = project(value.get(field), {
                "value": convert, "source": SOURCE, "policy": integer,
                "layer": one_of("builtin", "global", "display", "space", "mode"),
            })
            if "value" in entry and "source" in entry:
                result[field] = entry
    return result or None


def tree_node(value, depth=0):
    result = project(value, NODE_FIELDS)
    if len(result) != len(NODE_FIELDS) or depth >= 128:
        return None
    children = array_of(lambda child: tree_node(child, depth + 1))(value.get("children"))
    if children is None:
        return None
    result["children"] = children
    areas = array_of(frame)(value.get("areas"))
    if areas is not None:
        result["areas"] = areas
    return result


def tree(value):
    result = project(value, TREE_FIELDS)
    if len(result) != len(TREE_FIELDS) or "root" not in value:
        return None
    root = value["root"]
    result["root"] = tree_node(root) if root is not None else None
    return None if root is not None and result["root"] is None else result


def query(yabai, args, convert):
    try:
        process = subprocess.run([yabai, "-m", *args], stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                 timeout=QUERY_TIMEOUT, check=False)
    except subprocess.TimeoutExpired:
        return {"status": "timeout"}
    except OSError:
        return {"status": "unavailable"}
    if process.returncode:
        return {"status": "unavailable"}
    try:
        data = convert(json.loads(process.stdout))
    except (ValueError, RecursionError):
        data = None
    return {"status": "ok", "data": data} if data is not None else {"status": "invalid"}


def inventory(fields):
    def project_row(value):
        row = project(value, fields)
        return row if "id" in row else None
    return array_of(project_row)


def managed_flag(value):
    # The daemon boxes a C comparison as an NSNumber, not always a JSON bool.
    if type(value) is int and value in (0, 1):
        return bool(value)
    return boolean(value)


def placement(value):
    result = project(value, {"window": uint32, "eligible": boolean, "managed": managed_flag, "managed_space": uint64})
    if "window" not in result or not isinstance(value.get("history"), list):
        return None
    event = one_of("tracked", "element_replaced", "tiled", "untiled", "admission_failed", "reassigned",
                   "manage_on", "manage_off", "manage_match", "effects_match", "rule_apply", "rule_target", "move_accepted",
                   "move_failed", "stale_target", "fullscreen_skip", "fullscreen_slot_restored")
    fields = {"event": event, "age_ms": uint64, "space": uint64, "display": uint32, "layout": LAYOUT, "index": uint32}
    entries = (project(item, fields) for item in value["history"])
    result["history"] = [item for item in entries if "event" in item]
    return result


def bundle(yabai, output):
    result = {"version": 1}
    for name, fields in (("displays", DISPLAY_FIELDS), ("spaces", SPACE_FIELDS), ("windows", WINDOW_FIELDS)):
        result[name] = query(yabai, ("query", "--" + name, ",".join(fields)), inventory(fields))
    result["space-explain"] = query(yabai, ("space", "--explain"), space_explain)
    result["tree"] = query(yabai, ("query", "--tree"), tree)
    result["placement"] = query(yabai, ("window", "--explain"), placement)
    output.write(json.dumps(result, indent=2, allow_nan=False) + "\n")
    if any(result[name]["status"] != "ok" for name in ("displays", "spaces", "windows")):
        raise TraceError("one or more workspace inventory queries failed; see bundle statuses")


EVENT_ID_FIELDS = {"window": uint32, "space": uint64, "display": uint32}
EVENT_FIELDS = {
    "snapshot": ("window", "space", "display"),
    "window_created": ("window",), "window_destroyed": ("window",),
    "window_focused": ("window",), "window_moved": ("window",), "window_resized": ("window",),
    "window_minimized": ("window",), "window_deminimized": ("window",),
    "space_created": ("space",), "space_destroyed": ("space",), "space_changed": ("space", "previous"),
    "display_added": ("display",), "display_removed": ("display",), "display_moved": ("display",),
    "display_resized": ("display",), "display_changed": ("display", "previous"),
    "mission_control_enter": (), "mission_control_exit": (), "dock_did_change_pref": (),
    "dock_did_restart": (), "menu_bar_hidden_changed": (), "system_woke": (),
}


class TraceError(Exception):
    pass


def events(stream):
    for sequence, line in enumerate(iter(lambda: stream.readline(MAX_EVENT_BYTES + 1), b"")):
        if len(line) > MAX_EVENT_BYTES or not line.endswith(b"\n"):
            raise TraceError(f"oversized or incomplete event at line {sequence + 1}")
        try:
            raw = json.loads(line)
        except (ValueError, RecursionError):
            raise TraceError(f"invalid JSON at event line {sequence + 1}") from None
        name = raw.get("event") if isinstance(raw, dict) else None
        if type(name) is not str or name not in EVENT_FIELDS:
            raise TraceError(f"unrecognized event at line {sequence + 1}")
        if uint64(raw.get("sequence")) != sequence or (name == "snapshot") != (sequence == 0):
            raise TraceError(f"expected one initial snapshot and contiguous sequence at line {sequence + 1}")
        fields = EVENT_FIELDS[name]
        ids = project(raw, {key: EVENT_ID_FIELDS[fields[0] if key == "previous" else key] for key in fields})
        if len(ids) != len(fields):
            raise TraceError(f"missing or invalid event ID at line {sequence + 1}")
        yield {"event": name, "sequence": sequence, **ids}


def write_event(output, event):
    output.write(json.dumps(event, separators=(",", ":"), allow_nan=False) + "\n")


def stop_subscription(process):
    if process.poll() is None:
        process.terminate()
    try:
        process.wait(timeout=2)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


def record(yabai, output, limit):
    filters = [name for name in EVENT_FIELDS if name != "snapshot"]
    with subprocess.Popen([yabai, "-m", "subscribe", *filters], stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, start_new_session=True) as process:
        captured_snapshot = False
        try:
            for event in events(process.stdout):
                write_event(output, event)
                output.flush()
                captured_snapshot = True
                if event["sequence"] == limit:
                    return
        except KeyboardInterrupt:
            if captured_snapshot:
                return
            raise TraceError("recording interrupted before the subscription snapshot") from None
        finally:
            stop_subscription(process)
    raise TraceError("subscription ended; any complete recorded prefix was kept")


def replay(stream, output):
    focus = None
    mission_control = None
    for event in events(stream):
        name = event["event"]
        if name == "snapshot":
            focus = {key: event[key] for key in EVENT_ID_FIELDS}
        elif name in ("window_focused", "space_changed", "display_changed"):
            key = EVENT_FIELDS[name][0]
            focus[key] = event[key]
        elif name in ("window_destroyed", "window_minimized", "space_destroyed", "display_removed"):
            key = EVENT_FIELDS[name][0]
            if focus[key] == event[key]:
                focus[key] = 0
        elif name in ("mission_control_enter", "mission_control_exit"):
            mission_control = name == "mission_control_enter"
        write_event(output, {"event": event, "focus": focus, "mission-control": mission_control})
    if focus is None:
        raise TraceError("missing subscription snapshot")


def event_limit(text):
    try:
        limit = uint64(int(text))
    except ValueError:
        limit = None
    if limit is None:
        raise argparse.ArgumentTypeError("expected a nonnegative event count")
    return limit


def private_output(path):
    return open(path, "x", encoding="utf-8", opener=lambda name, flags: os.open(name, flags, 0o600))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    capture = commands.add_parser("bundle", help="capture a redacted workspace snapshot")
    record_parser = commands.add_parser("record", help="record the workspace event stream")
    for command in (capture, record_parser):
        command.add_argument("output", help="new file to write (will not overwrite)")
        command.add_argument("--yabai", default="yabai", help="trusted yabai executable (default: on PATH)")
    record_parser.add_argument("--events", type=event_limit, help="stop after N events, not counting the snapshot")
    playback = commands.add_parser("replay", help="read a saved trace without starting yabai")
    playback.add_argument("trace", help="recorded JSON Lines file")
    args = parser.parse_args(argv)
    try:
        if args.command == "replay":
            with open(args.trace, "rb") as stream:
                replay(stream, sys.stdout)
        else:
            with private_output(args.output) as output:
                if args.command == "bundle":
                    bundle(args.yabai, output)
                else:
                    record(args.yabai, output, args.events)
    except TraceError as error:
        print(f"workspace_trace: {error}", file=sys.stderr)
        return 1
    except FileExistsError:
        print("workspace_trace: output already exists", file=sys.stderr)
        return 1
    except OSError:
        print("workspace_trace: could not open or read/write a file or start the subscription", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("workspace_trace: interrupted", file=sys.stderr)
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
