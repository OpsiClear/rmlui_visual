import copy, json, re, shutil, subprocess, unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import mock

import yaml

import contrast_roles
import generate_profile as gen
import token_values

IDS = ["foreground", "editor.background", "sideBar.background", "editorWidget.background",
       "list.inactiveSelectionBackground"]


def setting(text: str, color_id: str, value: str | None) -> str:
    """A theme's C++ entries with one colour changed, or removed when value is None."""
    entry = r'\{"' + re.escape(color_id) + r'", "#[0-9a-fA-F]+"\}'
    edited = re.sub(r"\s*" + entry + ",?", "", text) if value is None else \
        re.sub(entry, f'{{"{color_id}", "{value}"}}', text)
    if edited == text:
        raise AssertionError(f"{color_id} is not in the theme")
    return edited


def fixture_themes(folder: Path, *edits: tuple[str, str | None]) -> Path:
    """The generated registry and themes, with dark_2026 edited; the other themes are as shipped."""
    shutil.copy(gen.MODEL_SRC / "vscode_color_registry.cpp", folder)
    text = gen.THEMES.read_text(encoding="utf-8")
    start, end = text.index("ColorTheme& dark_2026()"), text.index("ColorTheme& light_2026()")
    dark = text[start:end]
    for color_id, value in edits:
        dark = setting(dark, color_id, value)
    (folder / gen.THEMES.name).write_text(text[:start] + dark + text[end:], encoding="utf-8")
    return folder

class ReadersTest(unittest.TestCase):
    def test_tokens_resolve_to_dp_numbers(self):
        tokens = token_values.read_tokens(gen.TOKENS)
        self.assertEqual(tokens["--size-row"], "28dp")
        self.assertEqual(token_values.token_dp(tokens, "--font-body"), 15)
        self.assertIs(type(token_values.token_dp(tokens, "--font-body")), int)
        for name in ("--no-such-token", "--space-description", "--opacity-disabled"):
            with self.assertRaisesRegex(ValueError, re.escape(name)):
                token_values.token_dp(tokens, name)
    def test_tokens_accept_every_dp_form_the_token_generator_accepts(self):
        forms = {"--a": ".5dp", "--b": "+2dp", "--c": "-1.5dp", "--d": "3.0dp", "--e": "5px", "--f": "1.dp"}
        self.assertEqual([token_values.token_dp(forms, n) for n in ("--a", "--b", "--c", "--d")], [0.5, 2, -1.5, 3])
        self.assertIs(type(token_values.token_dp(forms, "--b")), int)
        for name in ("--e", "--f"):   # tools/design_tokens/generate.py does not turn these into px either
            with self.assertRaisesRegex(ValueError, re.escape(name)):
                token_values.token_dp(forms, name)
    def test_font_metrics_of_every_shipped_face(self):
        plex = {"x_height": 0.516, "cap_height": 0.698, "ascent": 1.025, "descent": 0.275, "stem": 0.08}
        self.assertEqual(gen.font_metrics(gen.ROOT / "examples/notes/resources/IBMPlexSans-Regular.ttf"), plex)
        for file, stem in (("examples/notes/resources/IBMPlexSans-Semibold.ttf", 0.128),):
            self.assertEqual(gen.font_metrics(gen.ROOT / file)["stem"], stem, file)
    def test_theme_colors_by_id(self):
        dark, light = (gen.theme_colors(gen.THEMES, name) for name in ("dark_2026", "light_2026"))
        self.assertEqual([dark[i] for i in IDS], ["#bfbfbf", "#121314", "#191a1b", "#202122", "#2c2d2e"])
        self.assertEqual([light[i] for i in IDS], ["#202020", "#ffffff", "#fafafd", "#fafafd", "#dadada99"])
        with self.assertRaisesRegex(gen.ProfileError, "no_such_theme"):
            gen.theme_colors(gen.THEMES, "no_such_theme")
    def test_node_graph_constants(self):
        self.assertEqual(gen.node_graph_constants(gen.NODE_GRAPH), {
            "slots": [12, 15, 18, 22, 28, 36], "alt_slots": [12, 15, 18, 22, 28, 36],
            "z_order": {"grid": -10, "groups": 0, "guides": 10, "edge_lanes": 19, "edges": 20,
                        "edges_active": 25, "nodes": 30, "nodes_active": 35, "decorations": 40},
            "minimap_min_nodes": 6})
    def test_fractional_zoom_slot_is_kept(self):
        source = ('scene.set_layer("grid", -10);\n'
                  "if (opts.show_minimap && scene.nodes.size() >= 8u && view_size.x >= 440.0) {\n")
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "node_graph_renderer.cpp"
            path.write_text(source, encoding="utf-8")
            constants = gen.node_graph_constants(path)
            path.write_text(source.replace("scene.nodes.size() >= 8u", "scene.nodes.size() > 1u"), encoding="utf-8")
            with self.assertRaisesRegex(gen.ProfileError, "minimap"):
                gen.node_graph_constants(path)
        self.assertEqual(constants["slots"], [12, 15, 18, 22, 28, 36])
        self.assertEqual(constants["minimap_min_nodes"], 8)
    def test_layers_back_to_front(self):
        self.assertEqual(gen.back_to_front({"nodes": 30, "grid": -10, "edges": 20}), ["grid", "edges", "nodes"])
        with self.assertRaisesRegex(gen.ProfileError, "edges, nodes"):   # equal z leaves the order to the renderer
            gen.back_to_front({"grid": -10, "edges": 20, "nodes": 20})


class ProfileTest(unittest.TestCase):
    def setUp(self):
        self.inputs = yaml.safe_load(gen.INPUTS.read_text(encoding="utf-8"))
    def test_profile_reproduces_the_audited_values(self):
        p = gen.build_profile(self.inputs)
        self.assertEqual(list(p), ["name", "viewing", "display", "grid", "fonts", "type_roles", "spacing",
                                   "shape", "motion", "targets", "color", "depth", "card", "zoom", "graph",
                                   "shortcuts", "product"])
        self.assertEqual(p["fonts"]["sans"], {"x_height": 0.516, "cap_height": 0.698, "ascent": 1.025,
                                              "descent": 0.275, "stem": {400: 0.08, 600: 0.128}})
        # the rules' schema: one CSS px size per role, a named spacing scale, one slot scale, layers back to front
        self.assertEqual(p["type_roles"]["viewTitle"],
                         {"size": 12, "weight": 600, "case": "upper", "token": "--font-caption"})
        self.assertEqual([(k, v["size"]) for k, v in p["type_roles"].items()][1:], [
            ("micro", 12), ("small", 13), ("body", 15), ("heading", 18)])
        self.assertEqual(p["spacing"], {
            "scale": {"--space-2": 4, "--space-3": 8, "--space-4": 12, "--space-5": 16, "--space-6": 24},
            "outer_gap": [12, 16], "inner_pad": [8, 8]})
        self.assertEqual(p["shape"], {
            "radius": {"--radius-indicator": 1, "--radius-s": 2, "--radius-row": 3, "--radius": 4,
                       "--radius-hover": 5, "--radius-l": 6, "--radius-badge-s": 6, "--radius-xl": 8,
                       "--radius-badge": 8, "--radius-xxl": 12},
            "stroke": {"--border-width": 1, "--border-indicator": 2}})
        self.assertEqual(p["motion"], {
            "duration_ms": {"dialog_enter": 150, "spinner_cycle": 600, "connection_pulse": 1500},
            "easing": {"dialog_enter": "ease-out", "spinner_cycle": "linear", "connection_pulse": "ease-in-out"}})
        self.assertEqual(p["targets"], {"pointer_min": 24, "touch_min": 44})
        # border and focus are the colours the contrast roles resolve to; Obsidian & Paper are the defaults
        self.assertEqual(p["color"], {
            "dark": {"ink": "#e6eaf0", "border": "#6e788b", "focus": "#7dd3fc",
                     "surfaces": {"canvas": "#111216", "group": "#181a20", "card": "#1f232c", "selected": "#202736"}},
            "light": {"ink": "#1a1f29", "border": "#687489", "focus": "#003a75",
                      "surfaces": {"canvas": "#ffffff", "group": "#f3f5f9", "card": "#ffffff", "selected": "#e6eef8"}}})
        self.assertEqual(p["card"]["anatomy"], {"job_card": [8, 28, 4, 20, 4, 4, 8]})
        self.assertEqual(p["zoom"], {"slots": [12, 15, 18, 22, 28, 36]})
        self.assertEqual(p["depth"]["z_order"], ["grid", "groups", "guides", "edges", "nodes", "nodes_active", "decorations"])
        self.assertEqual(p["graph"], {"minimap_min_nodes": 6})
        self.assertEqual(p["product"]["pointer_targets"], self.inputs["targets"]["pointer"])
        self.assertEqual(p["product"]["bold_slots"], [12, 15, 18, 22, 28, 36])   # stepped by the gate; no place in the rules' schema
        self.assertEqual(p["product"]["faces"]["plex_semibold"], {
            "file": "examples/notes/resources/IBMPlexSans-Semibold.ttf", "stem": 0.128, "min_size": "--font-caption"})
    def test_border_and_focus_follow_the_contrast_resolver(self):
        # a readable input.border wins over descriptionForeground; a focusBorder unreadable even when solid gives way
        # to foreground: the inputs name the roles, so the profile follows the resolver's new choice
        with TemporaryDirectory() as tmp:
            source = fixture_themes(Path(tmp), ("input.border", "#999999"), ("focusBorder", "#1f1f1f"))
            inputs = copy.deepcopy(self.inputs)
            inputs["color"]["dark"]["function"] = "dark_2026"
            inputs["color"]["light"]["function"] = "light_2026"
            p = gen.build_profile(inputs, themes_dir=source)
        self.assertEqual(p["color"], {
            "dark": {"ink": "#bfbfbf", "border": "#999999", "focus": "#bfbfbf",
                     "surfaces": {"canvas": "#121314", "group": "#191a1b", "card": "#202122", "selected": "#2c2d2e"}},
            "light": {"ink": "#202020", "border": "#606060", "focus": "#0069cc",
                      "surfaces": {"canvas": "#ffffff", "group": "#fafafd", "card": "#fafafd", "selected": "#e7e7e8"}}})

    def test_a_role_the_profile_cannot_take_is_named(self):
        for edit, named in ((("input.border", "#ffffffcc"), "input.border #ffffffcc, which is translucent"),
                            # its registry default lightens list.hoverBackground, arithmetic not ported here
                            (("button.secondaryHoverBackground", None), "button.secondaryHoverBackground")):
            with self.subTest(edit=edit), TemporaryDirectory() as tmp:
                source = fixture_themes(Path(tmp), edit)
                inputs = copy.deepcopy(self.inputs)
                inputs["color"]["dark"]["function"] = "dark_2026"
                inputs["color"]["light"]["function"] = "light_2026"
                with self.assertRaisesRegex(ValueError, re.escape(named)):
                    gen.build_profile(inputs, themes_dir=source)

    def test_roles_read_the_given_tokens_and_root(self):
        with TemporaryDirectory() as tmp:
            tokens = Path(tmp) / "tokens.json"
            shutil.copy(gen.TOKENS, tokens)
            with mock.patch.object(contrast_roles, "pick", wraps=contrast_roles.pick) as pick:
                gen.build_profile(self.inputs, tokens_path=tokens)
        self.assertEqual(pick.call_count, 4)   # border and focus, in two themes
        for call in pick.call_args_list:
            self.assertEqual((call.kwargs["tokens"], call.kwargs["root"]), (tokens, gen.ROOT))

    def test_inputs_hold_no_derivable_value(self):
        self.assertIsNone(re.search(r"#[0-9a-fA-F]{6}|\d\s*dp\b", gen.INPUTS.read_text(encoding="utf-8")))
        self.assertNotIn("graph", self.inputs)   # the minimap threshold is read from node_graph_renderer.cpp
        # border and focus name the contrast role, never the theme colour it resolves to today
        self.assertEqual({(theme, key): spec[key] for theme, spec in self.inputs["color"].items() for key in ("border", "focus")},
                         {(theme, key): {"role": role} for theme in ("dark", "light")
                          for key, role in (("border", "input-border"), ("focus", "focus-ring"))})
    def test_bad_inputs_name_the_offender(self):
        for path, value, named in (
                (("type_roles", "body", "token"), "--font-huge", "--font-huge"),
                (("color", "dark", "ink"), "no.such.color", "no.such.color"),
                (("color", "light", "surfaces", "selected"), "list.inactiveSelectionBackground", "#dadada99"),
                (("color", "light", "surfaces", "selected"),
                 {"id": "list.inactiveSelectionBackground", "over": "list.activeSelectionBackground"}, "#00000025"),
                (("color", "dark", "focus"), {"role": "no-such-role"}, "no-such-role"),
                (("color", "dark", "focus"), {"id": "focusBorder", "solid": True}, "{role: <contrast role>}"),
                (("color", "dark", "border"), {"id": "no.such.color", "over": "editor.background"}, "no.such.color"),
                (("faces", "plex_regular", "file"), "missing.ttf", "missing.ttf"),
                (("faces", "plex_semibold", "min_size"), "--font-huge", "--font-huge"),
                (("fonts", "sans", "metrics_face"), "no_face", "no_face")):
            inputs = copy.deepcopy(self.inputs)
            inputs["color"]["light"]["function"] = "light_2026"
            node = inputs
            for key in path[:-1]:
                node = node[key]
            node[path[-1]] = value
            with self.subTest(path=path), self.assertRaisesRegex((ValueError, OSError), re.escape(named)):
                gen.build_profile(inputs)
        with TemporaryDirectory() as tmp:   # main reports the error and returns 1; it does not raise
            bad = Path(tmp) / "inputs.yaml"
            bad.write_text(gen.INPUTS.read_text(encoding="utf-8").replace("--font-body", "--font-huge"), encoding="utf-8")
            self.assertEqual(gen.main(["--check", "--inputs", str(bad)]), 1)
    def test_every_tracked_font_is_a_text_face_or_excluded(self):
        listed = subprocess.run(["git", "ls-files", "-z", "*.ttf", "*.woff2"], cwd=gen.ROOT,
                                capture_output=True, text=True, check=True).stdout.split("\0")
        excluded = self.inputs.get("not_text_faces", [])
        for entry in excluded:
            with self.subTest(entry=entry):
                self.assertEqual(set(entry), {"file", "reason"})
                self.assertTrue(all(isinstance(entry[k], str) and entry[k].strip() for k in ("file", "reason")))
        known = {face["file"] for face in self.inputs["faces"].values()} | {entry["file"] for entry in excluded}
        self.assertEqual([font for font in listed if font and font not in known], [])
    def test_shortcuts_follow_the_shared_shortcut_table(self):
        rows = {row["command"]: row for row in json.loads(
            (gen.ROOT / "tests/parity/shortcuts.json").read_text(encoding="utf-8"))["rows"]}
        for action, chord in self.inputs["shortcuts"].items():
            if action == "zoom":   # the canvas wheel gesture, not a row of the table
                continue
            with self.subTest(action=action):
                self.assertTrue(action in rows, f"{action}: no row in tests/parity/shortcuts.json")   # misspelt or made up
                self.assertNotEqual(rows[action]["frontends"], "none")   # an unbound action is left out
                self.assertEqual(chord, rows[action]["chords"]["default"][0])
    def test_checked_in_profile_is_current(self):
        self.assertEqual(gen.main(["--check"]), 0)
    def test_check_ignores_line_endings_and_reports_drift(self):
        with TemporaryDirectory() as tmp:
            out = Path(tmp) / "profile.yaml"
            self.assertEqual(gen.main(["--output", str(out)]), 0)
            self.assertNotIn(b"\r", out.read_bytes())
            out.write_bytes(out.read_bytes().replace(b"\n", b"\r\n"))
            self.assertEqual(gen.main(["--check", "--output", str(out)]), 0)
            out.write_bytes(out.read_bytes().replace(b"pointer_min: 24", b"pointer_min: 22"))
            self.assertEqual(gen.main(["--check", "--output", str(out)]), 1)
