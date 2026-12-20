# Design-Rules Gate Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Run the external design rules against this product on every build, from a generated profile, with a baseline that lets known disagreements only shrink.

**Architecture:** `tools/design_rules/generate_profile.py` builds the product profile from a small hand-written input file plus the sources of truth (`tokens.json`, the shipped font files, the built-in theme source, node-graph constants) and checks the result in. `tools/design_rules/check.py` loads the rules' own `build.py` from `DESIGN_RULES_DIR`, runs its `validate` and `check_profile` on that profile, adds three product checks (grid, pointer targets, stems per face), and reconciles every disagreement one-to-one against `baseline.yaml`. CTest runs the gate beside the existing static gates and reports it skipped when the rules folder is absent.

**Tech Stack:** Python >= 3.10 as PEP 723 `uv run` scripts (pyyaml, fonttools 4.69.1, brotli 1.2.1), `unittest`, CMake/CTest, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I1 Design-rules gate".

**Open decision (owner, spec section 6, D8):** how CI obtains the rules folder: a vendored copy, a git submodule, or a checkout step. The rules folder is not under git today, which the last two need first. Tasks 1-5 work without the answer. Only Task 5 Step 7 depends on it, and all three options mount the rules at `third_party/design_rules`.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan changes no C++ or web source.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits. The generator reads files that are untracked today (`examples/notes/resources/IBMPlexSans-Semibold.ttf`, `web/src/theme/generated/WorkbenchScreen-*.woff2`); CI needs them committed, which is not this plan's job.
- The rules folder is read-only. Never call the rules' `build.main()` or any `view_*` function (they rewrite `views/`), and set `sys.dont_write_bytecode = True` before importing `build.py` so no `__pycache__` appears there.
- This plan fixes no disagreement: no token, sheet, font or theme value changes. A later plan that fixes one deletes its baseline entry in the same change; the gate fails otherwise.
- Every derivable number is read from its source of truth. `profile_inputs.yaml` names tokens and theme colour IDs, never their values.
- Python tools follow the repo convention: one PEP 723 script per tool, run with `uv run`, tests in `test_*.py` beside the tool, `unittest` (as `tools/typography/test_generate.py` and `tools/contracts/test_ui_ownership.py`), not pytest.
- **TEST** in the steps below means, from the repo root: `uv run --with pyyaml==6.0.5 --with fonttools==4.69.1 --with brotli==1.2.1 python -m unittest discover -s tools/design_rules -p "test_*.py"`. Pass is a final `OK`; fail is `FAILED (...)`.

## Review Focus

1. The rules folder is absent (fresh clone, CI before D8). Expected: exit 77 and the word "skipped", never 0; exit 1 with `--require-rules`. Pinned in Task 3.
2. Running the gate changes the rules folder (views rewritten, `__pycache__` written). Expected: the folder is byte-identical afterwards. Pinned in Task 3.
3. A Windows checkout with `core.autocrlf=true` (this machine; the theme source is CRLF in the worktree). Expected: `--check` does not call the profile stale because of line endings. Pinned in Task 2.
4. A baseline `match` short enough to cover two disagreements, or two entries covering one. Expected: exit 1 as ambiguous, so one entry cannot swallow a new disagreement. Pinned in Task 4.
5. An input names a token, colour ID, face or file that no longer exists, or a colour with alpha (Light 2026 `list.inactiveSelectionBackground` is `#dadada99`; the rules' `luminance` reads six digits). Expected: exit 1 naming the offender, no traceback, no silently wrong contrast. Pinned in Task 2.

---

### Task 1: Source readers

**Files:**
- Create: `tools/design_rules/token_values.py` (read `tokens.json`; resolve a token name to a dp number; shared by the generator and the gate), `tools/design_rules/generate_profile.py`
- Test: `tools/design_rules/test_generate_profile.py`

**Interfaces:**
- Produces, in `token_values.py` (no dependencies): `read_tokens(path: Path) -> dict[str, str]` (each `metrics` entry of `tokens.json`, name -> raw value such as `"22dp"`); `token_dp(tokens: dict[str, str], name: str) -> int | float` (an `int` when integral; `ValueError(f"{name}: not a dp token in tokens.json")` when missing or not `<number>dp`).
- Produces, in `generate_profile.py` (header `dependencies = ["pyyaml==6.0.5", "fonttools==4.69.1", "brotli==1.2.1"]`; pyyaml is pinned because `--check` compares emitted text): `HERE`, `ROOT`, `TOKENS = ROOT / "tools/design_tokens/tokens.json"`, `THEMES = ROOT / "core/model/src/vscode_builtin_themes.cpp"`, `NODE_GRAPH = ROOT / "core/node_graph/src/node_graph_renderer.cpp"`, `class ProfileError(ValueError)`, and:
  - `font_metrics(path: Path) -> dict[str, float]` with keys `x_height`, `cap_height`, `ascent`, `descent`, `stem`, each a fraction of one em rounded to 3 decimals.
  - `theme_colors(path: Path, function: str) -> dict[str, str]`: colour ID -> hex text for one `ColorTheme <function>()` block.
  - `node_graph_constants(path: Path) -> dict` with keys `slots`, `alt_slots`, `z_order`.

- [ ] **Step 1: Write the failing tests** (import style of `tools/typography/test_generate.py`; discovery puts the folder on `sys.path`)

```python
import re, unittest
import generate_profile as gen
import token_values

IDS = ["foreground", "editor.background", "sideBar.background", "editorWidget.background",
       "list.inactiveSelectionBackground"]

class ReadersTest(unittest.TestCase):
    def test_tokens_resolve_to_dp_numbers(self):
        tokens = token_values.read_tokens(gen.TOKENS)
        self.assertEqual(tokens["--size-row"], "22dp")
        self.assertEqual(token_values.token_dp(tokens, "--font-body"), 13)
        self.assertIs(type(token_values.token_dp(tokens, "--font-body")), int)
        for name in ("--no-such-token", "--space-description", "--opacity-disabled"):
            with self.assertRaisesRegex(ValueError, re.escape(name)):
                token_values.token_dp(tokens, name)
    def test_font_metrics_of_every_shipped_face(self):
        plex = {"x_height": 0.516, "cap_height": 0.698, "ascent": 1.025, "descent": 0.275, "stem": 0.08}
        self.assertEqual(gen.font_metrics(gen.ROOT / "examples/notes/resources/IBMPlexSans-Regular.ttf"), plex)
        for file, stem in (("examples/notes/resources/IBMPlexSans-Semibold.ttf", 0.128),
                           ("web/src/theme/generated/WorkbenchScreen-Chrome.woff2", 0.066),
                           ("web/src/theme/generated/WorkbenchScreen-Regular.woff2", 0.04),
                           ("web/src/theme/generated/WorkbenchScreen-Semibold.woff2", 0.083)):
            self.assertEqual(gen.font_metrics(gen.ROOT / file)["stem"], stem, file)
    def test_theme_colors_by_id(self):
        dark, light = (gen.theme_colors(gen.THEMES, name) for name in ("dark_2026", "light_2026"))
        self.assertEqual([dark[i] for i in IDS], ["#bfbfbf", "#121314", "#191a1b", "#202122", "#2c2d2e"])
        self.assertEqual([light[i] for i in IDS], ["#202020", "#ffffff", "#fafafd", "#fafafd", "#dadada99"])
        with self.assertRaisesRegex(gen.ProfileError, "no_such_theme"):
            gen.theme_colors(gen.THEMES, "no_such_theme")
    def test_node_graph_constants(self):
        self.assertEqual(gen.node_graph_constants(gen.NODE_GRAPH), {
            "slots": [7, 9, 11, 14, 18], "alt_slots": [10, 13, 17],
            "z_order": {"grid": -10, "groups": 0, "guides": 10, "edges": 20, "nodes": 30,
                        "nodes_active": 35, "decorations": 40}})
```

- [ ] **Step 2: Run TEST.** Expected: `FAILED (errors=1)` with `ModuleNotFoundError: No module named 'generate_profile'`.

- [ ] **Step 3: Implement the readers**
  - `font_metrics`: `x_height = OS/2.sxHeight`, `cap_height = OS/2.sCapHeight`, `ascent = hhea.ascent`, `descent = -hhea.descent`, `stem` = bounding-box width of the glyph mapped from U+0131 (dotless i), drawn with `fontTools.pens.boundsPen.BoundsPen` over `font.getGlyphSet()` at the default location; all divided by `head.unitsPerEm`. `ProfileError` naming the file when U+0131 is unmapped.
  - `theme_colors`: read as text; take the span from `ColorTheme <function>() {` to the next `});`; collect `{"<id>", "<#hex>"}` pairs. `ProfileError(f"{function}: no such theme function in {path.name}")` when the span is missing.
  - `node_graph_constants`: `slots` is the first `slots[] = {...}` after `float quantized_font_dp(` (`node_graph_renderer.cpp:28-33`), `alt_slots` the first after `float quantized_bold_font_dp(` (`:36-41`), `z_order` every `set_layer("<name>", <int>` (`:1491-2272`; the `nodes_active` call wraps onto a second line). Emit `int` for integral values, because the rules' checker prints the lists verbatim. `ProfileError` naming what was not found.

- [ ] **Step 4: Run TEST.** Expected: `OK` (4 tests).
- [ ] **Step 5: Commit** (only if the user asked for commits): `git add tools/design_rules/token_values.py tools/design_rules/generate_profile.py tools/design_rules/test_generate_profile.py` then `git commit -m "Add source readers for the design-rules product profile"`.

### Task 2: Inputs, profile assembly and `--check`

**Files:**
- Create: `tools/design_rules/profile_inputs.yaml` (the only file a person edits to change the profile), `tools/design_rules/rmlui_visual.yaml` (generated, checked in)
- Modify: `tools/design_rules/generate_profile.py`
- Test: `tools/design_rules/test_generate_profile.py`

**Interfaces:**
- Consumes: Task 1's readers and `token_values`.
- Produces: `INPUTS = HERE / "profile_inputs.yaml"`, `OUTPUT = HERE / "rmlui_visual.yaml"`, `build_profile(inputs: dict, root: Path = ROOT) -> dict`, `render(profile: dict) -> str`, `main(argv: list[str] | None = None) -> int` with flags `--check`, `--inputs PATH`, `--output PATH`.
- Produces the profile shape Task 3 reads: the rules' keys plus `product: {pointer_targets: [<token>...], faces: {<face>: {file, stem, min_size}}}`.

- [ ] **Step 1: Write `profile_inputs.yaml`** exactly:

```yaml
# Hand-written inputs for the design-rules product profile: only what no source file states.
# Sizes and colours are named by token or theme colour ID; generate_profile.py reads their values.
name: rmlui_visual
viewing: {distance_cm: 55, css_px_per_inch: 96}   # chosen: desktop monitor
display: {scale_factors: [1.0, 1.25, 1.5, 1.75, 2.0], dpr_min: 1.0, refresh_hz: 60}
grid: {unit: 4}                                    # chosen
faces:   # every shipped text face and the smallest font token it is applied at (nominal: inset panes rescale it)
  plex_regular:    {file: examples/notes/resources/IBMPlexSans-Regular.ttf, min_size: --font-micro}
  plex_semibold:   {file: examples/notes/resources/IBMPlexSans-Semibold.ttf, min_size: --font-caption}
  screen_chrome:   {file: web/src/theme/generated/WorkbenchScreen-Chrome.woff2, min_size: --font-micro}
  screen_regular:  {file: web/src/theme/generated/WorkbenchScreen-Regular.woff2, min_size: --font-caption}
  screen_semibold: {file: web/src/theme/generated/WorkbenchScreen-Semibold.woff2, min_size: --font-body}
fonts:
  sans: {metrics_face: plex_regular, stem_faces: {400: plex_regular, 600: plex_semibold}}
  mono: {x_height: 0.55}                           # chosen: placeholder, no monospace ships
type_roles:
  viewTitle: {token: --font-caption, weight: 400, case: upper}
  micro:     {token: --font-micro, weight: 400}
  caption:   {token: --font-caption, weight: 400}
  small:     {token: --font-small, weight: 400}
  body:      {token: --font-body, weight: 400}
  strong:    {token: --font-body, weight: 600}
spacing:
  outer_gap: [--space-3, --space-3]                # .wb-jobs gap
  inner_pad: [--space-3, --space-3]                # .wb-job padding
targets:
  pointer: [--size-row, --size-control, --size-input, --size-tab-close, --size-menu-item]
  touch: --size-input                              # --titlebar-touch-height; no larger touch path exists
color:
  dark:
    function: dark_2026
    ink: foreground
    surfaces: {canvas: editor.background, group: sideBar.background, card: editorWidget.background, selected: list.inactiveSelectionBackground}
  light:
    function: light_2026
    ink: foreground
    surfaces: {canvas: editor.background, group: sideBar.background}
card:
  anatomy:
    job_card: [--space-3, --size-row, --space-2, --line-tight, --space-2, --space-2, --space-3]   # .wb-job, top to bottom
graph: {minimap_min_nodes: 6, cards_per_row: 6}
shortcuts: {undo: Ctrl+Z, redo: Ctrl+Shift+Z, command_palette: Ctrl+P, fit_selection: none, group: none, select_all: none, delete: Delete, cancel: Esc, zoom: Wheel}
```

- [ ] **Step 2: Add the failing tests** to `test_generate_profile.py` (new imports: `copy`, `yaml`, `Path`, `TemporaryDirectory`)

```python
class ProfileTest(unittest.TestCase):
    def setUp(self):
        self.inputs = yaml.safe_load(gen.INPUTS.read_text(encoding="utf-8"))
    def test_profile_reproduces_the_audited_values(self):
        p = gen.build_profile(self.inputs)
        self.assertEqual(list(p), ["name", "viewing", "display", "grid", "fonts", "type_roles", "spacing",
                                   "targets", "color", "depth", "card", "zoom", "graph", "shortcuts", "product"])
        self.assertEqual(p["fonts"]["sans"], {"x_height": 0.516, "cap_height": 0.698, "ascent": 1.025,
                                              "descent": 0.275, "stem": {400: 0.08, 600: 0.128}})
        self.assertEqual(p["type_roles"]["viewTitle"],
                         {"size": [11, 11], "weight": 400, "case": "upper", "token": "--font-caption"})
        self.assertEqual([(k, v["size"]) for k, v in p["type_roles"].items()][1:], [
            ("micro", [9, 9]), ("caption", [11, 11]), ("small", [12, 12]), ("body", [13, 13]), ("strong", [13, 13])])
        self.assertEqual(p["spacing"], {"outer_gap": [8, 8], "inner_pad": [8, 8]})
        self.assertEqual(p["targets"], {"pointer_min": 22, "touch_min": 28})
        self.assertEqual(p["color"], {
            "dark": {"ink": "#bfbfbf", "surfaces": {"canvas": "#121314", "group": "#191a1b", "card": "#202122", "selected": "#2c2d2e"}},
            "light": {"ink": "#202020", "surfaces": {"canvas": "#ffffff", "group": "#fafafd"}}})
        self.assertEqual(p["card"]["anatomy"], {"job_card": [8, 22, 4, 16, 4, 4, 8]})
        self.assertEqual((p["zoom"]["alt_slots"], p["depth"]["z_order"]["nodes_active"]), ([10, 13, 17], 35))
        self.assertEqual(p["product"]["pointer_targets"], self.inputs["targets"]["pointer"])
        self.assertEqual(p["product"]["faces"]["screen_chrome"], {
            "file": "web/src/theme/generated/WorkbenchScreen-Chrome.woff2", "stem": 0.066, "min_size": "--font-micro"})
    def test_inputs_hold_no_derivable_value(self):
        self.assertIsNone(re.search(r"#[0-9a-fA-F]{6}|\d\s*dp\b", gen.INPUTS.read_text(encoding="utf-8")))
    def test_bad_inputs_name_the_offender(self):
        for path, value, named in (
                (("type_roles", "body", "token"), "--font-huge", "--font-huge"),
                (("color", "dark", "ink"), "no.such.color", "no.such.color"),
                (("color", "light", "surfaces", "selected"), "list.inactiveSelectionBackground", "#dadada99"),
                (("faces", "plex_regular", "file"), "missing.ttf", "missing.ttf"),
                (("fonts", "sans", "metrics_face"), "no_face", "no_face")):
            inputs = copy.deepcopy(self.inputs)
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
    def test_checked_in_profile_is_current(self):
        self.assertEqual(gen.main(["--check"]), 0)
    def test_check_ignores_line_endings_and_reports_drift(self):
        with TemporaryDirectory() as tmp:
            out = Path(tmp) / "profile.yaml"
            self.assertEqual(gen.main(["--output", str(out)]), 0)
            self.assertNotIn(b"\r", out.read_bytes())
            out.write_bytes(out.read_bytes().replace(b"\n", b"\r\n"))
            self.assertEqual(gen.main(["--check", "--output", str(out)]), 0)
            out.write_bytes(out.read_bytes().replace(b"pointer_min: 22", b"pointer_min: 24"))
            self.assertEqual(gen.main(["--check", "--output", str(out)]), 1)
```

- [ ] **Step 3: Run TEST.** Expected: `FAILED (errors=5)` with `AttributeError: module 'generate_profile' has no attribute 'INPUTS'`.

- [ ] **Step 4: Implement `build_profile`, `render`, `main`**

| Profile key (in this order) | Value |
| --- | --- |
| `name`, `viewing`, `display`, `grid` | copied from inputs |
| `fonts.sans.{x_height, cap_height, ascent, descent}` | `font_metrics` of the face named by `fonts.sans.metrics_face` |
| `fonts.sans.stem[weight]` | `font_metrics(...)["stem"]` of the face named by `fonts.sans.stem_faces[weight]` |
| `fonts.mono` | copied |
| `type_roles.<role>` | `{size: [dp, dp], weight, case (only if given), token}` with `dp = token_dp(token)` |
| `spacing.outer_gap`, `spacing.inner_pad` | `token_dp` of each listed token |
| `targets.pointer_min`, `targets.touch_min` | `min(token_dp)` over `targets.pointer`; `token_dp(targets.touch)` |
| `color.<theme>.ink`, `.surfaces.<name>` | `theme_colors(THEMES, function)[id]`; `ProfileError` naming the ID when absent, and naming the value when it is not exactly `#` plus six hex digits |
| `depth.z_order`, `zoom.slots`, `zoom.alt_slots` | `node_graph_constants(NODE_GRAPH)` |
| `card.anatomy.<card>` | `token_dp` of each listed token |
| `graph`, `shortcuts` | copied |
| `product.pointer_targets` | the token names of `targets.pointer` |
| `product.faces.<face>` | `{file, stem, min_size}`; `ProfileError` naming a face that `fonts.sans` references but `faces` lacks |

  `pointer_preferred` is not emitted: no rule parameter names it and nothing here derives it. `render` returns a three-line `#` header (generator name, the five sources, "Do not hand-edit.") followed by `yaml.safe_dump(profile, sort_keys=False, default_flow_style=None, allow_unicode=True, width=100)`. `main` writes with `newline="\n"`; `--check` compares `render(...)` with `output.read_text(encoding="utf-8")` (universal newlines, so a CRLF checkout is not drift) and on mismatch prints `Generated design-rules profile drifted: <path>` to stderr and returns 1. `main` catches `ValueError` and `OSError`, prints `generate_profile.py: <message>` to stderr and returns 1.

- [ ] **Step 5: Generate.** Run `uv run tools/design_rules/generate_profile.py`. Expected: exit 0 and a new `tools/design_rules/rmlui_visual.yaml`.
- [ ] **Step 6: Run TEST**, then `uv run tools/design_rules/generate_profile.py --check`. Expected: `OK` (9 tests); exit 0 with no output.
- [ ] **Step 7: Commit** (only if asked): stage `tools/design_rules/{profile_inputs.yaml,generate_profile.py,rmlui_visual.yaml,test_generate_profile.py}`; message `Generate the design-rules product profile from its sources`.

### Task 3: Gate core: locate the rules, run them, add the product checks

**Files:**
- Create: `tools/design_rules/check.py` (the gate)
- Test: `tools/design_rules/test_check.py`

**Interfaces:**
- Consumes: `token_values.read_tokens`, `token_values.token_dp`; the profile shape of Task 2; from the rules' `tools/build.py` only `index(items, what, errors)`, `validate(rules, elements, principles, evidence, checks, profile) -> list[str]` and `check_profile(profile) -> list[tuple[status, rule_id, detail]]`.
- Produces (header `dependencies = ["pyyaml>=6"]`): `ROOT`, `PROFILE = HERE / "rmlui_visual.yaml"`, `TOKENS = ROOT / "tools/design_tokens/tokens.json"`, `SKIP = 77`, `POINTER_TARGET_MIN_PX = 24`, `rules_dir(environ: Mapping[str, str]) -> Path`, `load_build(rules: Path) -> types.ModuleType`, `product_results(profile: dict, tokens: dict[str, str]) -> list[tuple[str, str, str]]`, `main(argv: list[str] | None = None, environ: Mapping[str, str] | None = None) -> int` with flags `--profile PATH`, `--tokens PATH`, `--require-rules`.

- [ ] **Step 1: Write the failing tests.** Fixture, in the style of `tools/contracts/test_ui_ownership.py` (`TemporaryDirectory`, a `put(root, name, text)` helper, `import check as gate`): `setUp` builds a fake rules folder `self.rules` under `self.tmp` with `graph/{elements,principles,evidence,checks}.yaml` (each `[]`), `graph/rules.yaml` (`RULES` below), `views/rules.md`, `results.json` and `errors.json` (each `[]`), `tools/measure.py` (`MEASURES = {}`) and this stub `tools/build.py`:

```python
import json
from pathlib import Path
import measure  # the real build.py imports its sibling; the loader must make that resolve
ROOT = Path(__file__).resolve().parent.parent
def index(items, what, errors): return {item["id"]: item for item in items}
def validate(rules, elements, principles, evidence, checks, profile): return json.loads((ROOT / "errors.json").read_text())
def check_profile(profile): return [tuple(r) for r in json.loads((ROOT / "results.json").read_text())]
def main(): (ROOT / "views" / "MAIN_CALLED").write_text("x")
```

  A helper `self.gate(*argv, results=(), errors=(), rules=None) -> tuple[int, str]` writes `results.json` and `errors.json` into the fake folder, writes `PROFILE` and `TOKENS` (as `{"metrics": [{"name", "value"}...]}`) to temp files outside it, and returns `gate.main([*argv, "--profile", ..., "--tokens", ...], {"DESIGN_RULES_DIR": str(rules or self.rules)})` with stdout captured by `contextlib.redirect_stdout`.

```python
RULES = [{"id": "space-grid", "check": "auto"}, {"id": "type-stem-floor", "check": "auto"},
         {"id": "type-body-size", "check": "auto"}, {"id": "state-keyboard", "check": "auto"},
         {"id": "state-target-size", "check": "auto",
          "rule": "Pointer targets are at least 24 x 24 CSS px (28-32 preferred)."}]
PROFILE = {"grid": {"unit": 4}, "display": {"dpr_min": 1.0}, "product": {
    "pointer_targets": ["--size-row", "--size-input"],
    "faces": {"thin": {"stem": 0.066, "min_size": "--font-micro"}, "bold": {"stem": 0.128, "min_size": "--font-caption"}}}}
TOKENS = {"--size-row": "22dp", "--size-rail": "46dp", "--size-input": "28dp", "--space-2": "4dp",
          "--space-description": "0.5em", "--font-micro": "9dp", "--font-caption": "11dp", "--radius-row": "3dp"}
PRODUCT_WARNS = [("space-grid", "--size-row is 22 dp, off the 4 dp grid"),
                 ("space-grid", "--size-rail is 46 dp, off the 4 dp grid"),
                 ("state-target-size", "--size-row is 22 dp, below the 24 px pointer minimum"),
                 ("type-stem-floor", "thin at 9 px (--font-micro): stem is 0.59 device px at 1.0x")]

    def test_product_checks_report_each_token_and_face(self):
        results = gate.product_results(PROFILE, TOKENS)
        self.assertEqual([(rule, detail) for status, rule, detail in results if status == "WARN"], PRODUCT_WARNS)
        clean = gate.product_results(
            PROFILE | {"product": {"pointer_targets": ["--size-input"], "faces": {"bold": PROFILE["product"]["faces"]["bold"]}}},
            {name: value for name, value in TOKENS.items() if name not in ("--size-row", "--size-rail")})
        self.assertEqual([(status, rule) for status, rule, _ in clean],
                         [("PASS", "space-grid"), ("PASS", "state-target-size"), ("PASS", "type-stem-floor")])
    def test_missing_rules_folder_is_skipped_not_passed(self):
        code, out = self.gate(rules=self.tmp / "absent")
        self.assertEqual((code, "skipped" in out), (77, True))
        self.assertEqual(self.gate("--require-rules", rules=self.tmp / "absent")[0], 1)
        self.assertEqual(gate.rules_dir({}), gate.ROOT.parent / "design_rules")
        self.assertEqual(gate.rules_dir({"DESIGN_RULES_DIR": "x"}), Path("x"))
    def test_gate_leaves_the_rules_folder_byte_identical(self):
        def snapshot():
            return {p.relative_to(self.rules).as_posix(): p.read_bytes() for p in sorted(self.rules.rglob("*")) if p.is_file()}
        before = snapshot()
        self.gate()
        self.assertEqual(snapshot(), before)   # no views/MAIN_CALLED, no __pycache__
    def test_graph_errors_fail(self):
        code, out = self.gate(errors=["type-x: unknown element y"])
        self.assertEqual((code, "graph error: type-x: unknown element y" in out), (1, True))
        code, out = self.gate(results=[["WARN", "no-such-rule", "x"]])
        self.assertEqual((code, "no-such-rule" in out), (1, True))
        put(self.rules, "graph/rules.yaml", yaml.safe_dump(RULES).replace("24 x 24", "28 x 28"))
        code, out = self.gate()   # the pointer minimum must still be what the rule text states
        self.assertEqual((code, "graph error: state-target-size" in out), (1, True))
    def test_reports_the_auto_rules_it_does_not_evaluate(self):
        self.assertIn("not evaluated here: type-body-size, state-keyboard", self.gate()[1])
```

- [ ] **Step 2: Run TEST.** Expected: `FAILED (errors=1)` with `No module named 'check'`.

- [ ] **Step 3: Implement `check.py`**

  `load_build`, in this order (the order is the point):

```python
sys.dont_write_bytecode = True               # before the import: the rules folder must stay byte-identical
sys.modules.pop("measure", None)             # a second rules folder in one process gets its own module
sys.path.insert(0, str(rules / "tools"))     # build.py does `import measure`
spec = importlib.util.spec_from_file_location("design_rules_build", rules / "tools" / "build.py")
```

  then `module_from_spec`, `exec_module`, and remove the path entry in a `finally`.

  `product_results` emits, in this order, with these exact details:
  - `space-grid`: for each token whose name starts with `--space-`, `--size-` or `--line-` and whose value is `<number>dp` (others are skipped), in `tokens.json` order, when `value % profile["grid"]["unit"]` is non-zero: `("WARN", "space-grid", f"{name} is {value} dp, off the {unit} dp grid")`. If none: one PASS, `f"{n} spacing, size and line tokens sit on the {unit} dp grid"`.
  - `state-target-size`: for each name in `product.pointer_targets` below `POINTER_TARGET_MIN_PX`: WARN, `f"{name} is {value} dp, below the {POINTER_TARGET_MIN_PX} px pointer minimum"`. If none: one PASS, `f"all {n} pointer target tokens are at least {POINTER_TARGET_MIN_PX} px"`.
  - `type-stem-floor`: for each face, `px = token_dp(min_size)` and `device = px * stem * dpr` with `dpr = profile["display"]["dpr_min"]` (the graded web faces load under `max-resolution: 2dppx`, which includes 1x); when `device < 1`: WARN, `f"{face} at {px} px ({min_size}): stem is {device:.2f} device px at {dpr}x"`. If none: one PASS, `f"all {n} shipped faces have stems of at least 1 device px at {dpr}x"`.

  `main`:
  1. `rules = rules_dir(environ)` (`DESIGN_RULES_DIR`, else `ROOT.parent / "design_rules"`). When `rules/tools/build.py` or `rules/graph/rules.yaml` is missing: print `design rules: skipped, no rules folder at <rules> (set DESIGN_RULES_DIR)` and return 1 with `--require-rules`, else `SKIP`.
  2. Read the profile with `yaml.safe_load` and the tokens with `read_tokens`. Load the five graph files with `yaml.safe_load`, index each with `build.index` (`what` = `element`, `principle`, `evidence`, `check`, `rule`), then `errors += build.validate(...)`.
  3. Add the error `state-target-size no longer states 24 x 24 CSS px` unless `f"at least {POINTER_TARGET_MIN_PX} x {POINTER_TARGET_MIN_PX} CSS px"` is in that rule's text: the number lives in the rules, and this is how a change there reaches this repo.
  4. `results = build.check_profile(profile) + product_results(profile, tokens)`; add the error `result names unknown rule <id>` for any rule ID not in the graph.
  5. With errors: print each as `graph error: <text>` and return 1.
  6. Print `auto rules: <n>; evaluated here: <k>` and `not evaluated here: <ids in graph order, comma-separated>`, where the auto rules are those with `check: auto` and no `status: proposed`, and "evaluated" means the ID appears in `results`.
  7. Print each WARN as `new disagreement: <rule>: <detail>`; return 1 if there is any, else 0. Task 4 replaces this step.

- [ ] **Step 4: Run TEST.** Expected: `OK` (14 tests).
- [ ] **Step 5: Run against the real rules.** `uv run tools/design_rules/check.py` (the rules sit beside the repo on this machine). Expected: exit 1; `auto rules: 35; evaluated here: 13`; 48 `new disagreement:` lines (listed in Task 4 Step 4). Then confirm nothing changed in `C:\Users\HEQ\Projects\design_rules` (no `tools\__pycache__`, `views\*.md` timestamps unchanged).
- [ ] **Step 6: Commit** (only if asked): stage `tools/design_rules/check.py tools/design_rules/test_check.py`; message `Add the design-rules gate with grid, target and stem checks`.

### Task 4: Baseline ratchet

**Files:**
- Create: `tools/design_rules/baseline.yaml` (the known disagreements, each with a decision)
- Modify: `tools/design_rules/check.py`
- Test: `tools/design_rules/test_check.py`

**Interfaces:**
- Consumes: Task 3's `main` flow and results.
- Produces: `BASELINE = HERE / "baseline.yaml"`, `DECISIONS = ("undecided", "fix-planned", "waived")`, `reconcile(results: list[tuple[str, str, str]], baseline: list[dict]) -> tuple[list[tuple[str, str]], list[dict], list[dict]]` returning `(new, stale, ambiguous)`, and the flags `--baseline PATH`, `--print-baseline`.
- Baseline file: a YAML list of `{rule, match, decision, reason}`. An entry covers a disagreement when `rule` is equal and `match` is a substring of the detail.

- [ ] **Step 1: Add the failing tests** (extend `self.gate` with `baseline=None`: a list is written to a temp file and passed as `--baseline`; `None` passes a path that does not exist, which reads as an empty list)

```python
KNOWN = [{"rule": rule, "match": detail, "decision": "undecided", "reason": "not yet triaged"} for rule, detail in PRODUCT_WARNS]

    def test_known_disagreements_pass_and_are_listed_by_decision(self):
        code, out = self.gate(baseline=KNOWN[:3] + [KNOWN[3] | {"decision": "waived", "reason": "owner decision D6"}])
        self.assertEqual(code, 0)
        self.assertLess(out.index("undecided (3):"), out.index("waived (1):"))
        self.assertIn("owner decision D6", out)
    def test_new_disagreement_fails(self):
        code, out = self.gate(baseline=KNOWN, results=[["WARN", "type-body-size", "floor is 14.1 px"]])
        self.assertEqual((code, "new disagreement: type-body-size: floor is 14.1 px" in out), (1, True))
    def test_fixed_disagreement_makes_its_entry_stale(self):
        gone = {"rule": "type-body-size", "match": "floor is 14.1 px", "decision": "fix-planned", "reason": "plan X"}
        code, out = self.gate(baseline=KNOWN + [gone])
        self.assertEqual((code, "stale baseline entry: type-body-size: floor is 14.1 px" in out), (1, True))
    def test_one_entry_cannot_cover_two_disagreements(self):
        code, out = self.gate(baseline=[KNOWN[0] | {"match": "--size-r"}] + KNOWN[2:])
        self.assertEqual((code, "ambiguous baseline entry: space-grid: --size-r" in out), (1, True))
        self.assertEqual(self.gate(baseline=KNOWN + [KNOWN[0]])[0], 1)   # two entries, one disagreement
    def test_malformed_baseline_fails(self):
        for bad in ({"decision": "later"}, {"reason": ""}, {"rule": "no-such-rule"}, {"match": ""}, {"extra": 1}):
            with self.subTest(bad=bad):
                self.assertEqual(self.gate(baseline=[KNOWN[0] | bad] + KNOWN[1:])[0], 1)
    def test_print_baseline_emits_entries_that_then_pass(self):
        code, out = self.gate("--print-baseline", baseline=[])
        self.assertEqual(code, 1)
        entries = yaml.safe_load(out.split("# baseline entries\n", 1)[1])
        self.assertEqual(self.gate(baseline=entries)[0], 0)
```

- [ ] **Step 2: Run TEST.** Expected: `FAILED`; every test that goes through `self.gate` errors on the unknown `--baseline` argument (argparse exits 2).

- [ ] **Step 3: Implement the ratchet in `check.py`**
  - Baseline validation, before reconciling: the file is a list; each entry has exactly the keys `rule`, `match`, `decision`, `reason`; `rule` is in the graph; `decision` is in `DECISIONS`; `match` and `reason` are non-empty strings. Each violation prints `malformed baseline entry <index>: <why>` and the run returns 1.
  - `reconcile`: the disagreements are the WARN results. An entry with no covered disagreement is stale. An entry covering more than one, or sharing its one disagreement with another entry, is ambiguous. A disagreement covered by no entry is new.
  - `main` step 7 becomes: print, for each decision in `DECISIONS` order, `<decision> (<n>):` and one line per entry `  <rule>: <match> [<reason>]`; then `new disagreement: <rule>: <detail>`, `stale baseline entry: <rule>: <match>`, `ambiguous baseline entry: <rule>: <match>`; then `design rules: PASS (<n> known disagreements)` and return 0, or `design rules: FAIL (<new> new, <stale> stale, <ambiguous> ambiguous); if tokens, fonts or themes changed, run generate_profile.py first` and return 1.
  - `--print-baseline` prints, last, the line `# baseline entries` and a YAML list with one entry per new disagreement: `match` is the full detail (so any change in a number resurfaces), `decision: undecided`, `reason: not yet triaged`. It never writes a file; editing `baseline.yaml` stays a deliberate act.

- [ ] **Step 4: Seed `baseline.yaml`.** Run `uv run tools/design_rules/check.py --print-baseline` and copy the printed list into `tools/design_rules/baseline.yaml` under a two-line comment (what the file is; entries are removed when fixed, never regenerated). Expected today, 48 entries; if a sibling plan has already landed, every difference must trace to it:
  - 12 from the rules' own check: `type-body-size` (floor 14.1 px, body 13 px); `type-scale-step` x2 (caption 11 to small 12 is 1.09x; small 12 to body 13 is 1.08x); `type-stem-floor` x4 (viewTitle 11 px 0.88, micro 9 px 0.72, caption 11 px 0.88, small 12 px 0.96); `space-card-height` (job_card total 66 px, off grid `[22]`); `space-proximity-ratio` (1.00x); `state-target-size` (pointer 22 px, touch 28 px); `color-polarity` (dark ink `#bfbfbf`, luminance 0.52); `type-zoom-slots` (alt_slots steps 1.30x to 1.31x).
  - 31 `space-grid`: `--space-1` 2, `--space-tab` 10, `--space-status` 5, `--space-status-margin` 3, `--space-chip-y` 3, `--space-chip-x` 5, `--space-icon` 6, `--space-tab-inset` 9, `--space-menubar` 7, `--size-row` 22, `--size-control` 22, `--size-header` 35, `--line-header` 33, `--line-view-header` 30, `--line-editor-tab` 33, `--line-rail` 46, `--line-badge` 14, `--line-badge-s` 10, `--size-scrollbar` 10, `--size-popup-max` 450, `--line-menu-item` 22, `--size-menu-separator` 11, `--space-menu-separator` 5, `--line-quick-pick-separator` 29, `--line-detail` 22, `--size-quick-pick-separator` 30, `--size-window-control` 46, `--size-menubar-more` 38, `--size-icon-search` 14, `--size-icon-toast` 18, `--line-body` 18.
  - 2 `state-target-size`: `--size-row` 22, `--size-control` 22.
  - 3 `type-stem-floor`: `plex_regular` at 9 px 0.72, `screen_chrome` at 9 px 0.59, `screen_regular` at 11 px 0.44.

  Then set decisions and reasons (spec section 6.1 records the owner's decisions):

| Entries | decision | reason |
| --- | --- | --- |
| `type-stem-floor` `screen_chrome`, `screen_regular` | `fix-planned` | `docs/superpowers/plans/2026-12-19-type-weights-and-stem-floor.md (D5 decided: gate at the floor)` |
| `type-body-size` | `waived` | `owner decision D1: 13 px body kept for VS Code parity` |
| `type-scale-step` x2 | `waived` | `owner decision D2: accepted for now; retiring --font-small is in the backlog` |
| `state-target-size` x3, `space-card-height`, `space-grid` `--size-row` and `--size-control` | `waived` | `owner decision D3: 22 px rows and controls kept for VS Code parity` |
| `color-polarity` | `waived` | `owner decision D4: contrast is 10.1:1` |
| `type-stem-floor` viewTitle, micro, caption, small, `plex_regular` | `waived` | `owner decision D6: no regular-weight UI sans meets the formula below 12.5 px at 1x` |
| the remaining 31 | `undecided` | `not yet triaged` |

  Before finishing, list `docs/superpowers/plans/` and set `fix-planned` with the plan's path on any further entry a sibling plan states it removes.

- [ ] **Step 5: Run TEST**, then `uv run tools/design_rules/check.py`. Expected: `OK` (20 tests); exit 0 ending `design rules: PASS (48 known disagreements)` with `undecided (31):`, `fix-planned (2):` and `waived (15):`.
- [ ] **Step 6: Commit** (only if asked): stage `tools/design_rules/check.py tools/design_rules/test_check.py tools/design_rules/baseline.yaml`; message `Ratchet design-rule disagreements against a decided baseline`.

### Task 5: CTest, CI and documentation

**Files:**
- Modify: `CMakeLists.txt:71-78` (inside `rmlui_visual_add_tests()`), `.github/workflows/ci.yml:16-26` and `:166-167`, `README.md:3953-3966`, `CLAUDE.md` ("Build, test, and automated gates")

**Interfaces:**
- Consumes: `uv run tools/design_rules/check.py` exit codes 0, 1 and 77; `uv run tools/design_rules/generate_profile.py --check`.
- Produces: CTest test `design_rules`. No `deno task check:rules`: no task in `web/deno.json` shells out to another tool.

- [ ] **Step 1: See the test missing.** `cmake -S . -B _b -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON -DRMLUI_VISUAL_BUILD_TESTS=ON`, then `ctest --test-dir _b -C Release -R "^design_rules$" --no-tests=error`. Expected: `No tests were found!!!` and a non-zero exit.

- [ ] **Step 2: Register the test** in `CMakeLists.txt`, inside `if(PROJECT_IS_TOP_LEVEL)` after the `ui_ownership` block. CMake runs the dependency-free `ui_ownership` script with `Python3_EXECUTABLE`; this one needs PyYAML, so it runs through uv as CI does, found the way `tests/CMakeLists.txt:76` finds deno:

```cmake
    # The rules' own checker imports PyYAML, so uv runs this script as CI does.
    find_program(RMLUI_VISUAL_UV_EXECUTABLE uv)
    if(RMLUI_VISUAL_UV_EXECUTABLE)
      add_test(NAME design_rules
        COMMAND "${RMLUI_VISUAL_UV_EXECUTABLE}" run "${PROJECT_SOURCE_DIR}/tools/design_rules/check.py")
      set_tests_properties(design_rules PROPERTIES
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" SKIP_RETURN_CODE 77)
    else()
      message(STATUS "design_rules gate not registered: uv not found")
    endif()
```

- [ ] **Step 3: See it pass and skip.** Re-run the configure command, then `ctest --test-dir _b -C Release -R "^design_rules$" --output-on-failure`. Expected: `100% tests passed, 0 tests failed out of 1`. Then run the same ctest command with `DESIGN_RULES_DIR` set to `_b/no-rules` (bash: prefix `DESIGN_RULES_DIR="$PWD/_b/no-rules"`; PowerShell: set `$env:DESIGN_RULES_DIR` first and remove it after). Expected: `***Skipped`, and `design_rules (Skipped)` under "The following tests did not run".

- [ ] **Step 4: CI.** In `.github/workflows/ci.yml`:
  - `generators` job, step "Check single-source generators": append `uv run tools/design_rules/generate_profile.py --check` and the TEST command. Neither needs the rules folder.
  - `cpp-and-e2e` job, step "Run CTest": add `env:` with `DESIGN_RULES_DIR: ${{ github.workspace }}/third_party/design_rules`. Until D8 is decided the folder is absent and CTest reports `design_rules` as skipped.

- [ ] **Step 5: Documentation.** `README.md:3958-3966`: add the two commands of Step 4 to the code block, and after it one paragraph: `uv run tools/design_rules/check.py` checks the generated profile against the design rules in `DESIGN_RULES_DIR` (default `../design_rules`), exits 77 when that folder is absent, and fails on a disagreement missing from `tools/design_rules/baseline.yaml` or a baseline entry that no longer occurs. `CLAUDE.md`, "Build, test, and automated gates": add one bullet with the same three commands and the rule that fixing a disagreement removes its baseline entry.

- [ ] **Step 6: Verify.** `uv run --with pyyaml python -c "import yaml; yaml.safe_load(open('.github/workflows/ci.yml', encoding='utf-8'))"` prints nothing; `uv run tools/design_rules/generate_profile.py --check` exits 0; TEST prints `OK`.
- [ ] **Step 7: After the owner decides D8** (skip until then; the plan is complete without it). Make the rules available at `third_party/design_rules` in the `generators` and `cpp-and-e2e` jobs. Vendored copy: commit the folder there, no workflow change. Submodule: add it at that path and set `with: submodules: true` on both jobs' `actions/checkout@v4`. Checkout step: add a second `actions/checkout@v4` with `repository: <owner>/design_rules` and `path: third_party/design_rules` to both jobs. Then add to the `generators` job a step "Check design rules" running `uv run tools/design_rules/check.py --require-rules` with the same `DESIGN_RULES_DIR`, so a missing folder fails CI from then on.
- [ ] **Step 8: Commit** (only if asked): stage `CMakeLists.txt .github/workflows/ci.yml README.md CLAUDE.md`; message `Run the design-rules gate in CTest and CI`.
