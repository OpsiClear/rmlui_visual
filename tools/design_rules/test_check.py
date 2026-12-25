import contextlib
import io
import json
import os
import re
import shutil
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest import mock

import yaml

import check as gate
import generate_profile
import rules_adapter

RULES = [{"id": "space-grid", "check": "auto"}, {"id": "type-stem-floor", "check": "auto"},
         {"id": "type-body-size", "check": "auto"}, {"id": "state-keyboard", "check": "auto"},
         {"id": "state-target-size", "check": "auto",
          "rule": "Pointer targets are at least 24 x 24 CSS px (28-32 preferred)."},
         {"id": "type-zoom-slots", "check": "auto"}]
PROFILE = {"grid": {"unit": 4}, "display": {"dpr_min": 1.0}, "product": {
    "pointer_targets": ["--size-row", "--size-input"],
    "faces": {"thin": {"stem": 0.066, "min_size": "--font-micro"}, "bold": {"stem": 0.128, "min_size": "--font-caption"}},
    "bold_slots": [10, 13, 17]}}
LIMITS = {"zoom_min": 1.2, "zoom_max": 1.3}
TOKENS = {"--size-row": "22dp", "--size-rail": "46dp", "--size-input": "28dp", "--space-2": "4dp",
          "--space-description": "0.5em", "--font-micro": "9dp", "--font-caption": "11dp", "--radius-row": "3dp"}
PRODUCT_FAILS = [("space-grid", "--size-row is 22 dp, off the 4 dp grid"),
                 ("space-grid", "--size-rail is 46 dp, off the 4 dp grid"),
                 ("state-target-size", "--size-row is 22 dp, below the 24 px pointer minimum"),
                 ("type-stem-floor", "thin at 9 px (--font-micro): stem is 0.59 device px at 1.0x"),
                 # the rules' schema takes one slot scale; the bold one is stepped here so it stays in view
                 ("type-zoom-slots", "bold slots [10, 13, 17]: steps 1.300x to 1.308x (target 1.2–1.3)")]
KNOWN = [{"rule": rule, "match": detail, "decision": "undecided", "reason": "not yet triaged"} for rule, detail in PRODUCT_FAILS]

STUB_BUILD = '''import json
from pathlib import Path
import measure  # the real build.py imports its siblings; the loader must make them resolve, each folder its own
import policy
ROOT = Path(__file__).resolve().parent.parent
STATUSES = tuple(json.loads((ROOT / "statuses.json").read_text()))
LIMITS = policy.LIMITS
def index(items, what, errors): return {item["id"]: item for item in items}
def validate(rules, elements, principles, evidence, checks, profile):  # params.json: parameters the graph names
    return json.loads((ROOT / "errors.json").read_text()) + [
        f"unknown profile parameter {ref}" for ref in json.loads((ROOT / "params.json").read_text()) if ref not in profile]
def check_profile(p, rules): return [tuple(r) for r in json.loads((ROOT / "results.json").read_text())]  # scoped, as build.main calls it
def main(): (ROOT / "views" / "MAIN_CALLED").write_text("x")
'''
OWNER_STATUSES = ["FAIL", "UNKNOWN", "REVIEW", "PASS"]


def put(root: Path, name: str, text: str) -> Path:
    path = root / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


class GateTest(unittest.TestCase):
    def setUp(self):
        holder = TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.tmp = Path(holder.name)
        self.rules = self.tmp / "design_rules"
        for name in ("elements", "principles", "evidence", "checks"):
            put(self.rules, f"graph/{name}.yaml", "[]")
        put(self.rules, "graph/rules.yaml", yaml.safe_dump(RULES))
        put(self.rules, "views/rules.md", "# rules")
        put(self.rules, "results.json", "[]")
        put(self.rules, "errors.json", "[]")
        put(self.rules, "statuses.json", json.dumps(OWNER_STATUSES))
        put(self.rules, "params.json", "[]")
        put(self.rules, "profiles/default.yaml", "name: default\n")
        put(self.rules, "tools/measure.py", "MEASURES = {}\n")
        put(self.rules, "tools/policy.py", "LIMITS = {'zoom_min': 1.2, 'zoom_max': 1.3}\n")
        put(self.rules, "tools/build.py", STUB_BUILD)

    def gate(self, *argv, results=(), errors=(), rules=None, baseline=None, own_profile=True, statuses=OWNER_STATUSES,
             measured=None):
        """baseline and measured: a list to write as YAML, or a str written as is."""
        put(self.rules, "results.json", json.dumps(list(results)))
        put(self.rules, "errors.json", json.dumps(list(errors)))
        put(self.rules, "statuses.json", json.dumps(list(statuses)))
        if own_profile:
            profile = put(self.tmp, "profile.yaml", yaml.safe_dump(PROFILE))
            tokens = put(self.tmp, "tokens.json", json.dumps(
                {"metrics": [{"name": n, "value": v} for n, v in TOKENS.items()]}))
            argv = (*argv, "--profile", str(profile), "--tokens", str(tokens))
        def text(value):
            return value if isinstance(value, str) else yaml.safe_dump(value)
        # never the committed record: its rules are the real graph's, not the stub's
        argv = (*argv, "--measured", str(put(self.tmp, "measured.yaml", text([] if measured is None else measured))))
        base = put(self.tmp, "baseline.yaml", text(baseline)) if baseline is not None else self.tmp / "absent.yaml"
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = gate.main([*argv, "--baseline", str(base)], {"DESIGN_RULES_DIR": str(rules or self.rules)})
        return code, out.getvalue()

    def fresh_profile(self) -> Path:
        """Generate the real profile into a temporary file, so no test depends on or touches the checked-in one."""
        fresh = self.tmp / "fresh.yaml"
        self.assertEqual(generate_profile.main(["--output", str(fresh)]), 0)
        return fresh

    def real_gate(self, edit) -> tuple[int, str]:
        """The gate on an edited fresh profile against a scratch copy of the owner's rules, with the committed
        baseline and record; skipped where the rules are absent (CI)."""
        real = gate.rules_dir(os.environ)
        if not rules_adapter.has_rules(real):
            self.skipTest(f"no rules folder at {real}")
        rules = self.tmp / "real_rules"
        for part in ("graph", "tools", "profiles"):
            if not (rules / part).is_dir():   # one copy per test; the gate never writes to it
                shutil.copytree(real / part, rules / part, ignore=shutil.ignore_patterns("__pycache__"))
        for proof in real.glob("*.lean"):   # the rules index their formal model's theorems from its source
            shutil.copy(proof, rules)
        profile = yaml.safe_load(self.fresh_profile().read_text(encoding="utf-8"))
        edit(profile)
        path = put(self.tmp, "edited.yaml", yaml.safe_dump(profile, sort_keys=False))
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = gate.main(["--profile", str(path)], {"DESIGN_RULES_DIR": str(rules)})
        return code, out.getvalue()

    def test_product_checks_report_each_token_and_face(self):
        results = gate.product_results(PROFILE, TOKENS, LIMITS)   # a disagreement here is a FAIL, as in the rules' checks
        self.assertEqual([(rule, detail) for status, rule, detail in results if status == "FAIL"], PRODUCT_FAILS)
        clean = gate.product_results(
            PROFILE | {"product": {"pointer_targets": ["--size-input"], "faces": {"bold": PROFILE["product"]["faces"]["bold"]},
                                   "bold_slots": [10, 12, 15]}},
            {name: value for name, value in TOKENS.items() if name not in ("--size-row", "--size-rail")}, LIMITS)
        self.assertEqual([(status, rule) for status, rule, _ in clean],
                         [("PASS", "space-grid"), ("PASS", "state-target-size"), ("PASS", "type-stem-floor"),
                          ("PASS", "type-zoom-slots")])
        self.assertEqual(clean[-1][2], "bold slots [10, 12, 15]: steps 1.200x to 1.250x (target 1.2–1.3)")

    def test_missing_rules_folder_is_skipped_not_passed(self):
        code, out = self.gate(rules=self.tmp / "absent")
        self.assertEqual((code, "skipped" in out), (77, True))
        self.assertEqual(self.gate("--require-rules", rules=self.tmp / "absent")[0], 1)
        self.assertEqual(gate.rules_dir({}), gate.ROOT.parent / "design_rules")
        self.assertEqual(gate.rules_dir({"DESIGN_RULES_DIR": "x"}), Path("x"))

    def test_stale_default_profile_fails_before_anything_reads_it(self):
        fresh = self.fresh_profile()
        tokens = json.loads(gate.TOKENS.read_text(encoding="utf-8"))
        next(t for t in tokens["metrics"] if t["name"] == "--font-small")["value"] = "10dp"
        small_10 = put(self.tmp, "small-10.json", json.dumps(tokens))   # a type role changed, profile not regenerated
        edited = put(self.tmp, "edited.yaml", fresh.read_text(encoding="utf-8").replace("pointer_min: 24", "pointer_min: 22"))
        self.assertNotEqual(edited.read_text(encoding="utf-8"), fresh.read_text(encoding="utf-8"))
        for profile, argv in ((fresh, ("--tokens", str(small_10))), (edited, ())):
            with self.subTest(profile=profile.name), mock.patch.object(gate, "PROFILE", profile):
                code, out = self.gate(*argv, own_profile=False)
                self.assertEqual(code, 1)
                self.assertIn(f"Generated design-rules profile drifted: {profile}", out)
                self.assertIn("run `uv run tools/design_rules/generate_profile.py`", out)
                self.assertNotIn("auto rules:", out)

    def test_current_default_profile_passes(self):
        with mock.patch.object(gate, "PROFILE", self.fresh_profile()):
            code, out = self.gate("--print-baseline", baseline=[], own_profile=False)
            entries = [] if code == 0 else yaml.safe_load(out.split("# baseline entries\n", 1)[1])
            code, out = self.gate(baseline=entries, own_profile=False)
        self.assertEqual((code, out.splitlines()[-1]), (0, f"design rules: PASS ({len(entries)} known disagreements, "
                                                           "0 to review, 0 unmeasured, not recorded)"))

    def test_gate_leaves_the_rules_folder_byte_identical(self):
        def snapshot():
            return {p.relative_to(self.rules).as_posix(): p.read_bytes() for p in sorted(self.rules.rglob("*")) if p.is_file()}
        before = snapshot()
        self.gate()
        self.assertEqual(snapshot(), before)   # no views/MAIN_CALLED, no __pycache__

    def test_graph_errors_fail(self):
        code, out = self.gate(errors=["type-x: unknown element y"])
        self.assertEqual((code, "graph error: type-x: unknown element y" in out), (1, True))
        code, out = self.gate(results=[["FAIL", "no-such-rule", "x"]])
        self.assertEqual((code, "no-such-rule" in out), (1, True))
        put(self.rules, "graph/rules.yaml", yaml.safe_dump(RULES).replace("24 x 24", "28 x 28"))
        code, out = self.gate()   # the pointer minimum must still be what the rule text states
        self.assertEqual((code, "graph error: state-target-size" in out), (1, True))
        put(self.rules, "graph/rules.yaml", yaml.safe_dump(RULES).replace("24 x 24", "28 by 28"))
        code, out = self.gate()
        self.assertEqual((code, "graph error: state-target-size" in out), (1, True))

    def test_the_bold_slot_check_needs_the_rules_zoom_limits(self):
        put(self.rules, "tools/policy.py", "LIMITS = {'zoom_min': 1.2}\n")
        code, out = self.gate(baseline=KNOWN)
        self.assertEqual((code, "graph error: the rules no longer state zoom_max\n" in out), (1, True))

    def test_target_size_guard_accepts_the_by_wording(self):
        put(self.rules, "graph/rules.yaml", yaml.safe_dump(RULES).replace("24 x 24", "24 by 24"))
        code, out = self.gate()
        self.assertNotIn("graph error", out)   # other disagreements in the fixture may still fail the run

    def test_unknown_result_status_is_a_graph_error(self):
        for retired in ("WARN", "INFO", "fail"):   # the rules' earlier vocabulary, and a casing change
            with self.subTest(status=retired):
                code, out = self.gate(results=[["PASS", "type-body-size", "x"], [retired, "type-body-size", "y"]])
                self.assertEqual((code, f"graph error: result for type-body-size has unknown status {retired}\n" in out),
                                 (1, True))

    def test_a_change_in_the_rules_status_vocabulary_is_a_graph_error(self):
        code, out = self.gate(baseline=KNOWN, statuses=[*OWNER_STATUSES, "WARN"])   # before any result uses it
        self.assertEqual(code, 1)
        self.assertIn("graph error: the rules' statuses are FAIL, UNKNOWN, REVIEW, PASS, WARN; "
                      "this gate defines FAIL, UNKNOWN, REVIEW, PASS\n", out)

    def test_each_status_has_one_meaning(self):
        results = [["PASS", "type-body-size", "fine"], ["FAIL", "type-body-size", "floor is 14.1 px"],
                   ["UNKNOWN", "state-keyboard", "missing or invalid shortcuts"],
                   ["REVIEW", "state-target-size", "check hit areas by hand"]]
        known = KNOWN + [{"rule": "type-body-size", "match": "floor is 14.1 px", "decision": "waived", "reason": "D1"}]
        code, out = self.gate(baseline=known, results=results)
        self.assertEqual(code, 0)   # a known FAIL, an UNKNOWN and a REVIEW do not fail the gate
        self.assertIn("results: FAIL 6, UNKNOWN 1, REVIEW 1, PASS 1\n", out)   # with the 5 product FAILs
        self.assertIn("unknown, reported only (1):\n  state-keyboard: missing or invalid shortcuts\n", out)
        self.assertIn("review, reported only (1):\n  state-target-size: check hit areas by hand\n", out)
        # unlike the rules' strict build, an UNKNOWN fails here only for a recorded rule; the rest are named
        self.assertIn("unmeasured, not recorded: state-keyboard\n", out)
        self.assertEqual(out.splitlines()[-1],
                         "design rules: PASS (6 known disagreements, 1 to review, 1 unmeasured, not recorded)")
        code, out = self.gate(baseline=KNOWN, results=results)   # only a FAIL is a disagreement
        self.assertEqual(code, 1)
        self.assertIn("new disagreement: type-body-size: floor is 14.1 px\n", out)
        self.assertNotIn("new disagreement: state-", out)

    def test_a_baseline_entry_covers_only_a_fail(self):
        for status in ("UNKNOWN", "REVIEW", "PASS"):
            with self.subTest(status=status):
                entry = {"rule": "state-keyboard", "match": "no shortcuts", "decision": "undecided", "reason": "x"}
                code, out = self.gate(baseline=KNOWN + [entry], results=[[status, "state-keyboard", "no shortcuts"]])
                self.assertEqual((code, "stale baseline entry: state-keyboard: no shortcuts\n" in out), (1, True))

    def test_a_recorded_rule_turning_unknown_fails(self):
        cases = (("type-body-size", [["UNKNOWN", "type-body-size", "missing parameter type_roles.body"]]),
                 # the product's own FAIL for space-grid does not stand in for the rules' lost measurement
                 ("space-grid", [["UNKNOWN", "space-grid", "missing parameter grid.unit"]]))
        for rule, results in cases:
            with self.subTest(rule=rule):   # beside a recorded rule that keeps its result
                code, out = self.gate(baseline=KNOWN, results=[*results, ["REVIEW", "state-keyboard", "by hand"]],
                                      measured=["state-keyboard", rule])
                self.assertEqual(code, 1)
                self.assertIn(f"lost measurement: {rule} is UNKNOWN ({results[0][2]}); "
                              f"measured.yaml records it as measured\n", out)
                self.assertEqual(out.splitlines()[-1], "design rules: FAIL (0 new, 0 stale, 0 ambiguous, 1 lost); "
                                 "if tokens, fonts or themes changed, run generate_profile.py first; "
                                 "if the design rules changed, re-triage the affected entries")

    def test_a_recorded_review_rule_turning_unknown_fails(self):
        code, out = self.gate(baseline=KNOWN, measured=["state-keyboard"],
                              results=[["UNKNOWN", "state-keyboard", "shortcuts needs nonempty action names"]])
        self.assertEqual(code, 1)
        self.assertIn("lost measurement: state-keyboard is UNKNOWN (shortcuts needs nonempty action names)", out)

    def test_a_review_result_is_a_measurement(self):
        code, out = self.gate(baseline=KNOWN, results=[["REVIEW", "state-keyboard", "check shortcuts by hand"]])
        self.assertEqual(code, 0)
        self.assertIn("measured, not recorded: space-grid, state-keyboard, state-target-size, type-stem-floor, type-zoom-slots\n", out)

    def test_the_real_rules_measure_every_recorded_rule(self):
        code, out = self.real_gate(lambda profile: None)
        self.assertEqual(code, 0, out)   # the control for the scenarios below
        self.assertIn("measured, not recorded: none\n", out)

    def test_a_review_rule_losing_its_input_fails_against_the_real_rules(self):
        for edit, rule in ((lambda p: p["graph"].update(cards_per_row=6), "state-reversible-canvas"),
                           (lambda p: p["shortcuts"].update(zoom=""), "state-platform-conventions")):
            with self.subTest(rule=rule):
                code, out = self.real_gate(edit)
                self.assertEqual(code, 1, out)
                self.assertIn(f"lost measurement: {rule} is UNKNOWN (", out)

    def test_a_recorded_rule_with_no_result_fails(self):
        # e.g. the rules stopped adopting it; space-grid's product check does not stand in for the rules' result
        for rule in ("type-body-size", "space-grid"):
            with self.subTest(rule=rule):
                code, out = self.gate(baseline=KNOWN, measured=[rule])
                self.assertEqual(code, 1)
                self.assertIn(f"lost measurement: {rule} has no result from the rules; "
                              "measured.yaml records it as measured\n", out)

    def test_a_rule_the_rules_no_longer_define(self):
        retired = {"rule": "type-retired", "match": "x", "decision": "waived", "reason": "D9"}
        code, out = self.gate(baseline=KNOWN + [retired], measured=["type-body-size", "type-retired"],
                              results=[["PASS", "type-body-size", "fine"]])
        self.assertEqual(code, 1)
        self.assertIn(f"baseline.yaml entry {len(KNOWN)}: the rules no longer define type-retired (renamed or retired?)\n",
                      out)
        self.assertIn("measured.yaml entry 1: the rules no longer define type-retired (renamed or retired?)\n", out)
        self.assertNotIn("malformed", out)
        self.assertRegex(out.splitlines()[-1], r"^design rules: FAIL \(.*re-triage the affected entries$")

    def test_a_comments_only_list_reads_as_empty(self):
        code, out = self.gate(baseline=KNOWN, measured="# nothing recorded yet\n")
        self.assertEqual((code, "malformed" in out), (0, False))
        code, out = self.gate(baseline="# no known disagreements yet\n")
        self.assertEqual((code, "malformed" in out, "new disagreement: space-grid" in out), (1, False, True))

    def test_graph_parameters_resolve_against_the_rules_template(self):
        # as the rules' own catalog does: a parameter the product leaves out is its UNKNOWN, not a graph error
        put(self.rules, "params.json", json.dumps(["template_only"]))
        put(self.rules, "profiles/default.yaml", "name: default\ntemplate_only: 1\n")
        code, out = self.gate(baseline=KNOWN)
        self.assertEqual((code, "graph error" in out), (0, False))
        (self.rules / "profiles/default.yaml").unlink()
        code, out = self.gate(baseline=KNOWN)
        self.assertEqual((code, "graph error: the rules have no profiles/default.yaml" in out), (1, True))

    def make_modern_rules(self, root: Path, *, with_formal: bool = True, poisoned_build: bool = False,
                          zoom_min: float = 1.2, zoom_max: float = 1.3) -> Path:
        for name in ("elements", "principles", "evidence", "checks"):
            put(root, f"graph/{name}.yaml", "[]")
        put(root, "graph/rules.yaml", yaml.safe_dump(RULES))
        put(root, "results.json", "[]")
        put(root, "errors.json", "[]")
        put(root, "statuses.json", json.dumps(OWNER_STATUSES))
        put(root, "profiles/default.yaml", "name: default\n")
        put(root, "tools/policy.py", f"LIMITS = {{'zoom_min': {zoom_min}, 'zoom_max': {zoom_max}}}\n")
        if with_formal:
            put(root, "tools/model_checks.py",
                "BOUND = []\n"
                "def bind_models(rules):\n"
                "    for rid, rule in rules.items():\n"
                "        rule['bound'] = True\n"
                "    BOUND.append(sorted(rules))\n")
            put(root, "tools/formal.py",
                "def theorem_lines():\n"
                "    return {'demo_theorem': 1}\n")
            validate_src = (
                "def validate(rules, elements, principles, evidence, checks, profile, proof_lines):\n"
                "    errs = json.loads((ROOT / 'errors.json').read_text())\n"
                "    if not all(r.get('bound') for r in rules.values()):\n"
                "        errs.append('models were not bound')\n"
                "    if proof_lines != {'demo_theorem': 1}:\n"
                "        errs.append(f'unexpected proof_lines: {proof_lines}')\n"
                "    return errs\n"
            )
        else:
            validate_src = (
                "def validate(rules, elements, principles, evidence, checks, profile):\n"
                "    return json.loads((ROOT / 'errors.json').read_text())\n"
            )
        put(root, "tools/catalog.py",
            "import json\n"
            "from pathlib import Path\n"
            "ROOT = Path(__file__).resolve().parent.parent\n"
            "STATUSES = tuple(json.loads((ROOT / 'statuses.json').read_text()))\n"
            "def index(items, what, errors): return {item['id']: item for item in items}\n"
            + validate_src)
        put(root, "tools/profile_checks.py",
            "import json\n"
            "from pathlib import Path\n"
            "ROOT = Path(__file__).resolve().parent.parent\n"
            "def check_profile(p, rules):\n"
            "    return [tuple(r) for r in json.loads((ROOT / 'results.json').read_text())]\n")
        if poisoned_build:
            put(root, "tools/build.py", "raise RuntimeError('legacy build.py must not be imported')\n")
        return root

    def test_each_rules_folder_loads_its_own_modules(self):
        other = self.tmp / "other_rules"
        shutil.copytree(self.rules, other)
        put(other, "tools/policy.py", "LIMITS = {'zoom_min': 1.1, 'zoom_max': 1.4}\n")
        first, second = rules_adapter.load_rules(self.rules), rules_adapter.load_rules(other)
        self.assertEqual((first.source, second.source), ("legacy_build", "legacy_build"))
        self.assertEqual((first.limits["zoom_min"], second.limits["zoom_min"]), (1.2, 1.1))

    def test_modern_module_layout_is_supported_without_build_py(self):
        modern = self.make_modern_rules(self.tmp / "modern_rules", with_formal=True, poisoned_build=False)
        self.assertTrue(rules_adapter.has_rules(modern))
        backend = rules_adapter.load_rules(modern)
        self.assertIsInstance(backend, rules_adapter.RulesBackend)
        self.assertEqual(backend.source, "modules")
        self.assertTrue(backend.wants_proof_lines())
        code, out = self.gate(rules=modern, baseline=KNOWN)
        self.assertEqual(code, 0, out)
        self.assertNotIn("graph error", out)

    def test_modern_module_layout_is_preferred_over_build_py(self):
        modern = self.make_modern_rules(self.tmp / "modern_preferred", with_formal=True, poisoned_build=True)
        backend = rules_adapter.load_rules(modern)
        self.assertEqual(backend.source, "modules")
        code, out = self.gate(rules=modern, baseline=KNOWN)
        self.assertEqual(code, 0, out)

    def test_modern_layout_isolates_sibling_modules_and_subpackages(self):
        first_dir = self.make_modern_rules(self.tmp / "modern_a", with_formal=False, zoom_min=1.2)
        second_dir = self.make_modern_rules(self.tmp / "modern_b", with_formal=False, zoom_min=1.15)
        put(first_dir, "tools/verification/__init__.py", "TAG = 'a'\n")
        put(second_dir, "tools/verification/__init__.py", "TAG = 'b'\n")
        put(first_dir, "tools/catalog.py",
            (first_dir / "tools/catalog.py").read_text(encoding="utf-8") + "\nimport verification\nTAG = verification.TAG\n")
        put(second_dir, "tools/catalog.py",
            (second_dir / "tools/catalog.py").read_text(encoding="utf-8") + "\nimport verification\nTAG = verification.TAG\n")
        first = rules_adapter.load_rules(first_dir)
        first_tag = sys.modules["catalog"].TAG
        second = rules_adapter.load_rules(second_dir)
        second_tag = sys.modules["catalog"].TAG
        self.assertEqual((first_tag, second_tag), ("a", "b"))
        self.assertEqual((first.limits["zoom_min"], second.limits["zoom_min"]), (1.2, 1.15))

    def test_legacy_build_fallback_resolves_missing_exports_from_siblings(self):
        legacy = self.tmp / "legacy_partial"
        shutil.copytree(self.rules, legacy)
        put(legacy, "tools/model_checks.py",
            "def bind_models(rules):\n"
            "    for rule in rules.values(): rule['bound'] = True\n")
        put(legacy, "tools/formal.py",
            "def theorem_lines(): return {'legacy_thm': 1}\n")
        put(legacy, "tools/build.py",
            "import json\n"
            "from pathlib import Path\n"
            "ROOT = Path(__file__).resolve().parent.parent\n"
            "STATUSES = tuple(json.loads((ROOT / 'statuses.json').read_text()))\n"
            "def index(items, what, errors): return {item['id']: item for item in items}\n"
            "def validate(rules, elements, principles, evidence, checks, profile, proof_lines):\n"
            "    errs = []\n"
            "    if not all(r.get('bound') for r in rules.values()): errs.append('unbound')\n"
            "    if proof_lines != {'legacy_thm': 1}: errs.append('bad proofs')\n"
            "    return errs\n"
            "def check_profile(p, rules): return []\n")
        backend = rules_adapter.load_rules(legacy)
        self.assertEqual(backend.source, "legacy_build")
        self.assertEqual(backend.limits, LIMITS)
        code, out = self.gate(rules=legacy, baseline=KNOWN)
        self.assertEqual(code, 0, out)
        self.assertNotIn("graph error", out)

    def test_has_rules_and_missing_formal_helpers(self):
        empty = self.tmp / "empty_rules"
        put(empty, "graph/rules.yaml", "[]")
        self.assertFalse(rules_adapter.has_rules(empty))
        no_graph = self.make_modern_rules(self.tmp / "no_graph", with_formal=False)
        (no_graph / "graph/rules.yaml").unlink()
        self.assertFalse(rules_adapter.has_rules(no_graph))
        incomplete = self.make_modern_rules(self.tmp / "incomplete_formal", with_formal=True)
        (incomplete / "tools/formal.py").unlink()
        backend = rules_adapter.load_rules(incomplete)
        with self.assertRaisesRegex(RuntimeError, "proof_lines"):
            backend.validate_graph({}, {}, {}, {}, {}, {})

    def test_real_rules_load_via_modern_modules(self):
        real = gate.rules_dir(os.environ)
        if not rules_adapter.has_rules(real):
            self.skipTest(f"no rules folder at {real}")
        backend = rules_adapter.load_rules(real)
        self.assertEqual(backend.source, "modules")

    def test_a_missing_profile_input_is_a_lost_measurement_against_the_real_rules(self):
        code, out = self.real_gate(lambda profile: profile.pop("graph"))
        self.assertEqual(code, 1, out)
        self.assertNotIn("graph error", out)
        self.assertIn("lost measurement: state-reversible-canvas is UNKNOWN (missing or null: graph.minimap_min_nodes)",
                      out)

    def test_a_new_unknown_rule_does_not_fail(self):
        results = [["PASS", "type-body-size", "fine"], ["UNKNOWN", "state-keyboard", "missing shortcuts"]]
        code, out = self.gate(baseline=KNOWN, results=results, measured=["type-body-size"])
        self.assertEqual(code, 0)
        self.assertIn("unknown, reported only (1):\n  state-keyboard: missing shortcuts\n", out)
        self.assertIn("unmeasured, not recorded: state-keyboard\n", out)
        self.assertNotIn("lost measurement", out)
        # a rule measured but not recorded is named, so the record can grow; it is not a failure
        self.assertIn("measured, not recorded: space-grid, state-target-size, type-stem-floor, type-zoom-slots\n", out)

    def test_malformed_measured_record_fails(self):
        for bad, why in ((["type-body-size", "type-body-size"], "entry 1: type-body-size is listed twice"),
                         (["type-body-size", {"rule": "space-grid"}], "entry 1: must be a rule id"),
                         ({"type-body-size": True}, "entry 0: the file must be a list")):
            with self.subTest(bad=bad):
                code, out = self.gate(baseline=KNOWN, results=[["PASS", "type-body-size", "fine"]], measured=bad)
                self.assertEqual((code, f"malformed measured.yaml {why}\n" in out), (1, True))

    def test_committed_record_names_rules_once(self):
        recorded = yaml.safe_load(gate.MEASURED.read_text(encoding="utf-8"))
        self.assertIsInstance(recorded, list)
        self.assertTrue(recorded)
        self.assertEqual(len(recorded), len(set(recorded)))
        self.assertEqual(recorded, sorted(recorded))   # so a removal shows as one deleted line

    def test_reports_the_auto_rules_it_does_not_evaluate(self):
        self.assertIn("not evaluated here: type-body-size, state-keyboard", self.gate()[1])

    def test_names_the_rules_it_ran_against(self):
        def rules_line():
            return next(line for line in self.gate()[1].splitlines() if line.startswith("rules: "))
        first = rules_line()
        self.assertRegex(first, rf"^rules: {re.escape(str(self.rules))} \(sha256 [0-9a-f]{{12}}\)$")
        put(self.rules, "views/rules.md", "# regenerated view")   # views are output, not rules
        self.assertEqual(rules_line(), first)
        put(self.rules, "graph/checks.yaml", "[]\n# a rules change")
        self.assertNotEqual(rules_line(), first)

    def test_grid_check_reads_every_dp_form_and_names_what_it_skips(self):
        tokens = TOKENS | {"--space-half": ".5dp", "--size-odd": "5px"}
        fails = [detail for status, rule, detail in gate.product_results(PROFILE, tokens, LIMITS)
                 if (status, rule) == ("FAIL", "space-grid")]
        self.assertIn("--space-half is 0.5 dp, off the 4 dp grid", fails)
        self.assertEqual(gate.grid_tokens(tokens)[1], ["--space-description", "--size-odd"])
        self.assertIn("grid check skipped, not dp values: --space-description\n", self.gate()[1])

    def test_known_disagreements_pass_and_are_listed_by_decision(self):
        code, out = self.gate(baseline=KNOWN[:3] + [KNOWN[3] | {"decision": "waived", "reason": "owner decision D6"}] + KNOWN[4:])
        self.assertEqual(code, 0)
        self.assertLess(out.index("undecided (4):"), out.index("waived (1):"))
        self.assertIn("owner decision D6", out)

    def test_new_disagreement_fails(self):
        code, out = self.gate(baseline=KNOWN, results=[["FAIL", "type-body-size", "floor is 14.1 px"]])
        self.assertEqual((code, "new disagreement: type-body-size: floor is 14.1 px" in out), (1, True))
        self.assertEqual(out.splitlines()[-1], "design rules: FAIL (1 new, 0 stale, 0 ambiguous, 0 lost); "
                         "if tokens, fonts or themes changed, run generate_profile.py first; "
                         "if the design rules changed, re-triage the affected entries")

    def test_fixed_disagreement_makes_its_entry_stale(self):
        gone = {"rule": "type-body-size", "match": "floor is 14.1 px", "decision": "fix-planned", "reason": "plan X"}
        code, out = self.gate(baseline=KNOWN + [gone])
        self.assertEqual((code, "stale baseline entry: type-body-size: floor is 14.1 px" in out), (1, True))

    def test_one_entry_cannot_cover_two_disagreements(self):
        twice = [["FAIL", "type-body-size", "floor is 14.1 px"]] * 2   # the same detail from two results
        entry = {"rule": "type-body-size", "match": "floor is 14.1 px", "decision": "waived", "reason": "D1"}
        code, out = self.gate(baseline=KNOWN + [entry], results=twice)
        self.assertEqual((code, "ambiguous baseline entry: type-body-size: floor is 14.1 px" in out), (1, True))
        self.assertEqual(self.gate(baseline=KNOWN + [KNOWN[0]])[0], 1)   # two entries, one disagreement

    def test_an_entry_covers_only_its_whole_detail(self):
        # the rules append each new finding to an aggregate detail; the old detail must not cover the longer one
        stem = "smallest estimated stem at 1.0x: 0.720 device px (minimum 1); micro at 9 px, weight 400: 0.720 device px"
        card = "4 px grid; job_card: 66 px, off-grid parts: [22]"
        for rule, known, now in (("type-stem-floor", stem, stem + "; tiny at 10 px, weight 400: 0.800 device px"),
                                 ("space-grid", card, card + "; toast_card: 34 px, off-grid parts: [6, 22, 6]"),
                                 ("space-grid", card, card[:-5])):   # nor a shorter one
            with self.subTest(now=now):
                entry = {"rule": rule, "match": known, "decision": "waived", "reason": "D6"}
                code, out = self.gate(baseline=KNOWN + [entry], results=[["FAIL", rule, now]])
                self.assertEqual(code, 1)
                self.assertIn(f"new disagreement: {rule}: {now}\n", out)
                self.assertIn(f"stale baseline entry: {rule}: {known}\n", out)

    def test_malformed_baseline_fails(self):
        for bad, why in (({"decision": "later"}, "decision must be one of undecided, fix-planned, waived"),
                         ({"reason": ""}, "match and reason must be non-empty strings"),
                         ({"match": ""}, "match and reason must be non-empty strings"),
                         ({"extra": 1}, "needs exactly the keys rule, match, decision, reason")):
            with self.subTest(bad=bad):
                code, out = self.gate(baseline=[KNOWN[0] | bad] + KNOWN[1:])
                self.assertEqual((code, f"malformed baseline entry 0: {why}\n" in out), (1, True))

    def test_print_baseline_emits_entries_that_then_pass(self):
        code, out = self.gate("--print-baseline", baseline=[])
        self.assertEqual(code, 1)
        entries = yaml.safe_load(out.split("# baseline entries\n", 1)[1])
        self.assertEqual(self.gate(baseline=entries)[0], 0)


if __name__ == "__main__":
    unittest.main()
