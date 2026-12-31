"""Compare the editor schemas to the native --check-config entry point."""

import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from jsonschema import Draft7Validator
from referencing import Registry, Resource


ROOT = Path(__file__).resolve().parents[1]
SCHEMAS = ROOT / "schema"
YABAI = ROOT / "bin/debug/yabai"
VERSIONS = (1, 2, 3)


def read_jsonc(path):
    # Keep strings intact, including escaped quotes and literal comment markers.
    tokens = r'"(?:[^"\\]|\\.)*"|//[^\r\n]*|/\*[\s\S]*?\*/'
    return json.loads(re.sub(tokens, lambda m: " " if m[0].startswith("/") else m[0],
                             path.read_text(encoding="utf-8-sig")))


def binding(case, **fields):
    return {"version": 3, "keyboard": {"bindings": [{"cases": [case], **fields}]}}


def action(value, disposition="consume"):
    return binding({"disposition": disposition, "action": value}, keycode=0)


def rule(**effects):
    return {"match": {"app": {"pattern": "^Mail$"}}, "effects": effects}


class ConfigSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        schema = json.loads((SCHEMAS / "yabai.schema.json").read_text())
        Draft7Validator.check_schema(schema)
        cls.definitions = schema["definitions"]
        # Resolve all references from the checkout only, never the network.
        registry = Registry().with_resource("yabai.schema.json", Resource.from_contents(schema))
        cls.editor = Draft7Validator(schema, registry=registry)
        cls.pinned = {}
        for version in VERSIONS:
            pinned = json.loads((SCHEMAS / f"yabai-v{version}.schema.json").read_text())
            Draft7Validator.check_schema(pinned)
            cls.pinned[version] = Draft7Validator(pinned, registry=registry)

    def check(self, config, valid, path=None):
        with self.subTest(config=str(config)[:240]), tempfile.TemporaryDirectory() as tmp:
            if path is None:
                path = Path(tmp) / "yabai.jsonc"
                path.write_text(json.dumps(config))
            result = subprocess.run([YABAI, "--check-config", path], capture_output=True,
                                    text=True, timeout=10)
            self.assertEqual(result.returncode, 0 if valid else 1, result.stderr)
            if not valid:
                self.assertIn("configuration error:", result.stderr)
            self.assertEqual(self.editor.is_valid(config), valid, "automatic schema")
            for version, validator in self.pinned.items():
                self.assertEqual(validator.is_valid(config), valid and config.get("version") == version,
                                 f"pinned v{version}")

    def test_examples(self):
        for name in ("yabai.jsonc", "native-hotkeys.jsonc"):
            path = ROOT / "examples" / name
            self.check(read_jsonc(path), True, path)

    def test_manual_overview(self):
        manual = (ROOT / "doc/yabai.asciidoc").read_text()
        overview = manual.split("File and JSONC rules", 1)[1].split("Numbers and limits", 1)[0]
        fields = set()
        for version in VERSIONS:
            sentence = overview.split(f"Version {version} ", 1)[1].split(".", 1)[0]
            fields.update(re.findall(r"`(\w+)`", sentence))
            self.assertEqual(fields, set(self.definitions[f"v{version}"]["properties"]))
        example = json.loads(overview.split("[source,json]\n----\n", 1)[1].split("\n----", 1)[0])
        self.assertEqual(set(example), fields)
        self.check(example, True)

    def test_scrolling(self):
        for version in VERSIONS:
            config = {"version": version, "config": {"layout": "scrolling"}}
            self.check({**config, "scrolling": {"default_width": 0.5, "widths": [0.33, 0.5, 1], "center": "on_overflow"}}, True)
            for invalid in ({"widths": []}, {"widths": [True]}, {"default_width": 0}, {"center": "yes"}):
                self.check({**config, "scrolling": invalid}, False)

    def test_versions(self):
        for version in VERSIONS:
            self.check({"version": float(version)}, True)
            self.check({"version": version, "keyboard": {}}, version == 3)
            self.check({"version": version, "modes": []}, version >= 2)
            self.check({"version": version, "$schema": "yabai.schema.json"}, False)
            clear = {"match": {"slot": "last"}, "scaffold": []}
            self.check({"version": version, "spaces": [clear]}, version == 2)
            self.check({"version": version, "active_mode": "work", "modes": [
                {"name": "work", "spaces": [clear]}]}, version >= 2)
        for config in ({}, {"version": True}, {"version": 4}, {"version": 2.5},
                       {"version": 2, "active_mode": "missing"}, {"version": 1, "config": None}):
            self.check(config, False)

    def test_descriptor_coverage(self):
        header = (ROOT / "src/declarative_config.h").read_text()
        settings, rules = header.split("#define RULE_FIELD_LIST(X)")
        rows = re.findall(r'X\(\w+,\s*\w+,\s*"(\w+)",\s*\w+,\s*(GLOBAL|SPACE),', settings)
        self.assertEqual(set(self.definitions["config"]["properties"]), {k for k, _ in rows})
        self.assertEqual(set(self.definitions["settings"]["properties"]),
                         {k for k, scope in rows if scope == "SPACE"})
        fields = re.findall(r'X\(\w+,\s*\w+,\s*"(\w+)",[^\n]+,\s*(\w+)\)', rules)
        rule_fields = {k for k, kind in fields if kind in {"METADATA", "FLAG"}}
        self.assertEqual(set(self.definitions["rules"]["items"]["properties"]), rule_fields | {"match", "effects"})
        for name, kinds in (("ruleMatch", {"MATCHER"}), ("effects", {"EFFECT", "SELECTOR", "SHARED_FLAG"})):
            self.assertEqual(set(self.definitions[name]["properties"]), {k for k, kind in fields if kind in kinds})

    def test_settings(self):
        self.check({"version": 1, "config": {
            "track_weights": " 03, 2,1 ", "window_gap": -2147483648, "minimum_tile_height": 0,
            "active_window_highlight_color": 4294967295, "split_overflow": "stack",
            "direct_space_switch": True, "skip_window_focus_animation": False}}, True)
        for settings in ({"window_gap": 2147483648}, {"accordion_padding": -1}, {"split_ratio": 0.91},
                         {"active_window_opacity": 0}, {"insert_feedback_color": 0}, {"manage": 1},
                         {"track_weights": "3,0"}, {"layout": "tile"}, {"external_bar": {"mode": "all"}},
                         {"unknown": True}):
            self.check({"version": 2, "config": settings}, False)

    def test_policies(self):
        match = {"builtin": False, "main": True, "orientation": "portrait", "min_width": 800}
        settings = {"layout": "columns", "track_limit": 2, "track_weights": "3,2"}
        for version in VERSIONS:
            self.check({"version": version, "display_preferences": {"desk-1": [match, {"name": "Wide"}]},
                        "displays": [{"match": match, "settings": settings}],
                        "spaces": [{"match": {"slot": "last"}, "scaffold": [{"pattern": "^Mail$"}]}],
                        "rules": [rule(display={"preference": "desk-1"}, follow=True)]}, True)
        for prefs in ({"desk": []}, {"a.b": [match]}, {"x" * 64: [match]}, {"desk": [match] * 17},
                      {"desk": [{}]}, {"desk": [{"orientation": "square"}]}, {"desk": [{"min_width": 0}]}):
            self.check({"version": 3, "display_preferences": prefs}, False)
        for policy in ({"match": {}, "settings": settings}, {"match": match, "settings": {}},
                       {"match": match, "settings": {"split_overflow": "stack"}},
                       {"match": match, "settings": settings, "scaffold": []}):
            self.check({"version": 1, "displays": [policy]}, False)
        for policy in ({"match": {"index": 1}}, {"match": {"uuid": "x", "index": 1}, "settings": settings},
                       {"match": {"slot": "first"}, "settings": settings},
                       {"match": {"index": 1}, "settings": {"manage": True}}):
            self.check({"version": 1, "spaces": [policy]}, False)

    def test_rules(self):
        self.check({"version": 1, "rules": [rule(display={"index": 1}, space={"slot": "last"},
                                                grid=[2, 1, 0, 0, 1, 1], follow=False)]}, True)
        for item in ({"match": {}}, {"match": {"title": {"pattern": ""}}}, rule(follow=False),
                     rule(scratchpad="float"), rule(scratchpad="notes", manage=False), rule(unknown=True),
                     rule(grid=[1, 0, 0, 0, 1, 1]), rule(space={"index": 1, "slot": "last"}),
                     rule(display={"index": 1, "preference": "desk"})):
            self.check({"version": 2, "display_preferences": {"desk": [{"main": True}]}, "rules": [item]}, False)

    def test_named_keys(self):
        source = (ROOT / "src/hotkey_config.m").read_text()
        names = re.findall(r'\{@"(\w+)", kVK_', source)
        offered = [name for branch in self.definitions["key"]["anyOf"] for name in branch.get("enum", [])]
        self.assertCountEqual(offered, names)
        for name in names:
            self.check(binding({"disposition": "pass_through"}, key=name.upper()), True)

    def test_keyboard(self):
        consume = {"disposition": "consume", "transition": "default"}
        self.check(binding(consume, key="F20", modifiers=["left_ctrl", "fn"]), True)
        self.check(binding(consume, key="Keypad_Decimal", modifiers=["hyper", "fn"]), True)
        self.check(binding(consume, keycode=65535), True)
        self.check({"version": 3, "keyboard": {"modes": [{"name": "move", "timeout_ms": 3600000}]}}, True)
        for mode in ({"name": "default"}, {"name": "move", "timeout_ms": 0}, {"name": "move", "extra": 1}):
            self.check({"version": 3, "keyboard": {"modes": [mode]}}, False)
        for fields in ({}, {"key": "F21"}, {"keycode": 65536}, {"keycode": "0x10000"},
                       {"keycode": 2, "key": "h"}, {"key": "home", "modifiers": ["cmd", "cmd"]},
                       {"key": "home", "modifiers": ["hyper", "alt"]}, {"keycode": 2, "repeat": 1},
                       {"key": "home", "modifiers": ["left_cmd", "right_cmd"]},
                       {"key": "home", "modifiers": ["left_ctrl", "ctrl"]}):
            self.check(binding(consume, **fields), False)
        for case in ({"disposition": "consume"}, {"disposition": "remap"},
                     {"disposition": "pass_through", "transition": "default"},
                     {**consume, "application": {}}, {**consume, "window": {"title": "a", "title_prefix": "a"}}):
            self.check(binding(case, keycode=0), False)

    def test_focus_window_policy(self):
        focus = {"type": "focus_window", "direction": "east"}
        for overrides in ({"boundary": "space", "on_boundary": "stop", "include_floating": False},
                          {"boundary": "display", "on_boundary": "fail", "include_floating": True},
                          {"boundary": "all_displays", "on_boundary": "wrap", "robust": True},
                          {"on_boundary": "wrap"}, {"include_floating": False}):
            self.check(action({**focus, **overrides}), True)
        for key, values in (("boundary", ("desktop", "SPACE", None, True)),
                            ("on_boundary", ("cycle", "WRAP", None, True)),
                            ("include_floating", ("true", 1, None))):
            for value in values:
                self.check(action({**focus, key: value}), False)
        self.check(action({"type": "warp_window", "direction": "east", "boundary": "display"}), False)

    def test_actions(self):
        valid = [
            {"type": "focus_window", "direction": "west", "robust": True},
            {"type": "warp_window", "direction": "east"},
            {"type": "resize_window", "handle": "top_right", "dx": -10000, "dy": 0},
            {"type": "change_window_ratio", "delta": -0.1},
            {"type": "adaptive_resize", "direction": "grow"},
            {"type": "rotate_space", "degrees": 270},
            {"type": "set_space_layout", "layout": "rows"},
            {"type": "focus_space", "index": 1},
            {"type": "move_window_to_space", "index": 2, "follow": "if_visible"},
            {"type": "focus_occupied_space", "direction": "previous"},
            {"type": "restart_service", "label": "com.example.yabai"},
            {"type": "focus_display_preference", "preference": "desk"},
            {"type": "focus_mark", "mark": "dev-1"},
            {"type": "yabai_command", "arguments": ["keyboard", "--show"]},
            {"type": "synthesize_key", "keycode": "0xFFFF", "modifiers": ["hyper"]},
        ]
        valid += [{"type": name} for name in ("toggle_floating", "toggle_zoom_fullscreen", "balance_space",
                                              "focus_recent_space", "close_window", "close_other_windows",
                                              "cycle_space_layout", "reload_configuration", "open_command_palette")]
        valid += [{"type": name, "bundle_id": "com.example.Mail"} for name in
                  ("focus_or_launch", "focus_or_hide", "cycle", "summon", "new_window")]
        source = (ROOT / "src/hotkey_config.m").read_text()
        header = (ROOT / "src/hotkey.h").read_text()
        names = re.findall(r'\[type isEqualToString:@"(\w+)"\]', source)
        names += re.findall(r'case HOTKEY_APPLICATION_\w+: return "(\w+)";', header)
        self.assertCountEqual(set(names), [item["type"] for item in valid])
        offered = []
        for branch in self.definitions["action"]["oneOf"]:
            if "$ref" in branch:
                branch = self.definitions[branch["$ref"].split("/")[-1]]
            field = branch["properties"]["type"]
            offered.extend(field["enum"] if "enum" in field else [field["const"]])
        self.assertCountEqual(offered, set(names))
        for item in valid:
            self.check(action(item), True)
            self.check(action({**item, "extra": True}), False)
        synth = {"type": "synthesize_key", "key": "keypad_1"}
        self.check(action([synth], "remap"), True)
        self.check(action([synth, synth], "remap"), False)
        self.check(action({"type": "close_window"}, "remap"), False)
        self.check(action(synth, "consume_only"), False)
        for item in ([], [synth] * 17, {"type": "unknown"}, {"type": "focus_mark", "mark": "bad name"},
                     {"type": "focus_display_preference"}, {"type": "summon", "bundle_id": "---"},
                     {"type": "change_window_ratio", "delta": 0}, {"type": "rotate_space", "degrees": 45},
                     {"type": "focus_space", "index": 1, "follow": "always"},
                     {"type": "move_window_to_space", "index": 1, "follow": True},
                     {"type": "yabai_command", "arguments": [""]}, {**synth, "modifiers": ["left_cmd"]}):
            self.check(action(item), False)


if __name__ == "__main__":
    unittest.main()
