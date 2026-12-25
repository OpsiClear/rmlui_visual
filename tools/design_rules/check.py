# /// script
# requires-python = ">=3.12"
# dependencies = ["pyyaml==6.0.5", "fonttools==4.69.1", "brotli==1.2.1"]
# ///
"""Check the product against the external design rules and report new disagreements.

The rules folder is read-only: this gate only imports its checker and never calls its main().
"""
import argparse
import hashlib
import re
import sys
from collections.abc import Mapping
from pathlib import Path

import yaml

import generate_profile
import rules_adapter
import token_values

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PROFILE = HERE / "rmlui_visual.yaml"
BASELINE = HERE / "baseline.yaml"
MEASURED = HERE / "measured.yaml"
DECISIONS = ("undecided", "fix-planned", "waived")
ENTRY_KEYS = {"rule", "match", "decision", "reason"}
TOKENS = ROOT / "tools/design_tokens/tokens.json"
SKIP = 77
# The rules' result vocabulary (catalog.STATUSES / legacy build.STATUSES) and what each means here; a status not listed is a graph error
DISAGREE, UNMEASURED, TO_REVIEW, AGREE = STATUSES = ("FAIL", "UNKNOWN", "REVIEW", "PASS")
POINTER_TARGET_MIN_PX = 24
GRID_PREFIXES = ("--space-", "--size-", "--line-")
GRAPH_FILES = (("elements", "element"), ("principles", "principle"), ("evidence", "evidence"),
               ("checks", "check"), ("rules", "rule"))


def rules_dir(environ: Mapping[str, str]) -> Path:
    override = environ.get("DESIGN_RULES_DIR")
    return Path(override) if override else ROOT.parent / "design_rules"


def rules_digest(rules: Path) -> str:
    """Short SHA-256 over the rules' graph and tools, read only, so a run names the rules it used."""
    digest = hashlib.sha256()
    files = sorted([*rules.glob("graph/*.yaml"), *rules.glob("tools/*.py")],
                   key=lambda p: p.relative_to(rules).as_posix())
    for path in files:
        digest.update(path.relative_to(rules).as_posix().encode() + b"\0")
        digest.update(path.read_bytes().replace(b"\r\n", b"\n") + b"\0")   # a CRLF checkout is the same rules
    return digest.hexdigest()[:12]


def grid_tokens(tokens: dict[str, str]) -> tuple[dict[str, int | float], list[str]]:
    """Return the dp values of the spacing, size and line tokens, and the names of those that are not dp values."""
    values: dict[str, int | float] = {}
    skipped: list[str] = []
    for name in tokens:
        if name.startswith(GRID_PREFIXES):
            try:
                values[name] = token_values.token_dp(tokens, name)
            except ValueError:
                skipped.append(name)
    return values, skipped


def product_results(profile: dict, tokens: dict[str, str], limits: Mapping[str, float]) -> list[tuple[str, str, str]]:
    results: list[tuple[str, str, str]] = []
    unit = profile["grid"]["unit"]
    on_grid = 0
    for name, value in grid_tokens(tokens)[0].items():
        if value % unit:
            results.append((DISAGREE, "space-grid", f"{name} is {value} dp, off the {unit} dp grid"))
        else:
            on_grid += 1
    if not results:
        results.append((AGREE, "space-grid", f"{on_grid} spacing, size and line tokens sit on the {unit} dp grid"))

    targets = profile["product"]["pointer_targets"]
    small = [(DISAGREE, "state-target-size",
              f"{name} is {value} dp, below the {POINTER_TARGET_MIN_PX} px pointer minimum")
             for name in targets if (value := token_values.token_dp(tokens, name)) < POINTER_TARGET_MIN_PX]
    results += small or [(AGREE, "state-target-size",
                          f"all {len(targets)} pointer target tokens are at least {POINTER_TARGET_MIN_PX} px")]

    faces = profile["product"]["faces"]
    dpr = profile["display"]["dpr_min"]
    thin = []
    for face, spec in faces.items():
        px = token_values.token_dp(tokens, spec["min_size"])
        device = px * spec["stem"] * dpr
        if device < 1:
            thin.append((DISAGREE, "type-stem-floor",
                         f"{face} at {px} px ({spec['min_size']}): stem is {device:.2f} device px at {dpr}x"))
    results += thin or [(AGREE, "type-stem-floor",
                         f"all {len(faces)} shipped faces have stems of at least 1 device px at {dpr}x")]

    # the rules' schema takes one slot scale (zoom.slots); the bold one is stepped here, as their zoom_slots does
    slots = profile["product"]["bold_slots"]
    steps = [b / a for a, b in zip(slots, slots[1:])]
    lower, upper = limits["zoom_min"], limits["zoom_max"]
    results.append((AGREE if lower <= min(steps) and max(steps) <= upper else DISAGREE, "type-zoom-slots",
                    f"bold slots {slots}: steps {min(steps):.3f}x to {max(steps):.3f}x (target {lower:g}–{upper:g})"))
    return results


def read_list(path: Path) -> object:
    """A YAML list file as written; absent, or holding only comments, it reads as empty."""
    if not path.is_file():
        return []
    loaded = yaml.safe_load(path.read_text(encoding="utf-8"))
    return [] if loaded is None else loaded


def validate_baseline(baseline: object) -> list[str]:
    if not isinstance(baseline, list):
        return ["malformed baseline entry 0: the file must be a list"]
    problems = []
    for index, entry in enumerate(baseline):
        if not isinstance(entry, dict) or set(entry) != ENTRY_KEYS:
            why = "needs exactly the keys rule, match, decision, reason"
        elif entry["decision"] not in DECISIONS:
            why = f"decision must be one of {', '.join(DECISIONS)}"
        elif not all(isinstance(entry[k], str) and entry[k].strip() for k in ("match", "reason")):
            why = "match and reason must be non-empty strings"
        else:
            continue
        problems.append(f"malformed baseline entry {index}: {why}")
    return problems


def validate_measured(record: object, name: str) -> list[str]:
    if not isinstance(record, list):
        return [f"malformed {name} entry 0: the file must be a list"]
    problems, seen = [], set()
    for index, rule in enumerate(record):
        if not isinstance(rule, str):
            why = "must be a rule id"
        elif rule in seen:
            why = f"{rule} is listed twice"
        else:
            seen.add(rule)
            continue
        problems.append(f"malformed {name} entry {index}: {why}")
    return problems


def undefined_rules(entries: list[str], rule_ids: set[str], name: str) -> list[str]:
    return [f"{name} entry {index}: the rules no longer define {rule} (renamed or retired?)"
            for index, rule in enumerate(entries) if rule not in rule_ids]


def lost_measurements(rules_results: list[tuple[str, str, str]], record: list[str]) -> list[tuple[str, str]]:
    """Return (rule, why) for each recorded rule the rules' own checks returned UNKNOWN, or no result, for.

    Only the rules' results count: the gate's product checks do not stand in for them."""
    lost = []
    for rule in record:
        unknown = [detail for status, r, detail in rules_results if r == rule and status == UNMEASURED]
        if unknown:
            lost += [(rule, f"is UNKNOWN ({detail})") for detail in unknown]
        elif not any(r == rule for _, r, _ in rules_results):
            lost.append((rule, "has no result from the rules"))
    return lost


def reconcile(results: list[tuple[str, str, str]], baseline: list[dict]
              ) -> tuple[list[tuple[str, str]], list[dict], list[dict]]:
    """Return (new, stale, ambiguous): uncovered disagreements, entries covering none, entries sharing or covering several."""
    failures = [(rule, detail) for status, rule, detail in results if status == DISAGREE]
    # whole details only: the rules append new findings to an aggregate detail, which a prefix would still cover
    covers = [[i for i, f in enumerate(failures) if f == (e["rule"], e["match"])] for e in baseline]
    claimed = [sum(i in c for c in covers) for i in range(len(failures))]
    new = [f for f, n in zip(failures, claimed) if n == 0]
    stale = [e for e, c in zip(baseline, covers) if not c]
    ambiguous = [e for e, c in zip(baseline, covers) if len(c) > 1 or any(claimed[i] > 1 for i in c)]
    return new, stale, ambiguous


def main(argv: list[str] | None = None, environ: Mapping[str, str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", type=Path, help="a profile of your own, used as is "
                        "(default: the generated profile, checked for drift first)")
    parser.add_argument("--tokens", type=Path, default=TOKENS)
    parser.add_argument("--require-rules", action="store_true")
    parser.add_argument("--baseline", type=Path, default=BASELINE)
    parser.add_argument("--measured", type=Path, default=MEASURED,
                        help="rules that must keep a result other than UNKNOWN (default: %(default)s)")
    parser.add_argument("--print-baseline", action="store_true")
    args = parser.parse_args(argv)
    if environ is None:
        import os
        environ = os.environ

    rules = rules_dir(environ)
    if not rules_adapter.has_rules(rules):
        print(f"design rules: skipped, no rules folder at {rules} (set DESIGN_RULES_DIR)")
        return 1 if args.require_rules else SKIP

    # the rules' own checks see tokens, fonts and themes only through the profile, so a stale one hides their changes
    if args.profile is None and generate_profile.main(
            ["--check", "--output", str(PROFILE), "--tokens", str(args.tokens)]):
        print("design rules: FAIL (stale profile); run `uv run tools/design_rules/generate_profile.py`, "
              "then this gate again")
        return 1

    print(f"rules: {rules} (sha256 {rules_digest(rules)})")
    backend = rules_adapter.load_rules(rules)
    profile = yaml.safe_load((args.profile or PROFILE).read_text(encoding="utf-8"))
    tokens = token_values.read_tokens(args.tokens)
    errors: list[str] = []
    graph = {}
    for name, what in GRAPH_FILES:
        items = yaml.safe_load((rules / "graph" / f"{name}.yaml").read_text(encoding="utf-8"))
        graph[name] = (items, backend.index(items, what, errors))
    # as the rules' own catalog does: graph parameters resolve against their template, and one the product
    # leaves out comes back from check_profile as that rule's UNKNOWN rather than as a graph error
    template = rules / "profiles/default.yaml"
    if not template.is_file():
        errors.append("the rules have no profiles/default.yaml to resolve graph parameters against")
    template_profile = yaml.safe_load(template.read_text(encoding="utf-8")) if template.is_file() else {}
    errors += backend.validate_graph(
        graph["rules"][1], graph["elements"][1], graph["principles"][1],
        graph["evidence"][1], graph["checks"][1], template_profile,
    )

    rule_items, rule_index = graph["rules"]
    # the number lives in the rules; this is how a change there reaches this repo
    pointer_match = re.search(r"at least (\d+) (?:x|by) (\d+) CSS px", str(rule_index.get("state-target-size", {}).get("rule", "")))
    if not pointer_match or pointer_match.groups() != (str(POINTER_TARGET_MIN_PX),) * 2:
        errors.append(f"state-target-size no longer states {POINTER_TARGET_MIN_PX} x {POINTER_TARGET_MIN_PX} CSS px")

    declared = backend.statuses
    if set(declared) != set(STATUSES):
        errors.append(f"the rules' statuses are {', '.join(declared) or 'not declared'}; "
                      f"this gate defines {', '.join(STATUSES)}")
    # scoped as build.main scopes it: adopted rules only, a missing parameter UNKNOWN, a non-auto PASS a REVIEW
    limits = backend.limits
    missing_limits = [key for key in ("zoom_min", "zoom_max") if key not in limits]
    if missing_limits:
        errors.append(f"the rules no longer state {' and '.join(missing_limits)}")
    rules_results = backend.check_profile(profile, rule_index)
    results = rules_results + ([] if missing_limits else product_results(profile, tokens, limits))
    errors += [f"result names unknown rule {rule}" for rule in dict.fromkeys(r[1] for r in results)
               if rule not in rule_index]
    errors += [f"result for {rule} has unknown status {status}"
               for status, rule in dict.fromkeys(r[:2] for r in results) if status not in STATUSES]
    if errors:
        for error in errors:
            print(f"graph error: {error}")
        return 1

    evaluated = {rule for _, rule, _ in results}
    auto = [r["id"] for r in rule_items if r.get("check") == "auto" and r.get("status") != "proposed"]
    print(f"auto rules: {len(auto)}; evaluated here: {sum(rule in evaluated for rule in auto)}")
    print("not evaluated here: " + ", ".join(rule for rule in auto if rule not in evaluated))
    print("grid check skipped, not dp values: " + (", ".join(grid_tokens(tokens)[1]) or "none"))
    by_status = {status: [r for r in results if r[0] == status] for status in STATUSES}
    print("results: " + ", ".join(f"{status} {len(rows)}" for status, rows in by_status.items()))
    for status, label in ((UNMEASURED, "unknown"), (TO_REVIEW, "review")):   # listed, never a failure
        print(f"{label}, reported only ({len(by_status[status])}):")
        for _, rule, detail in by_status[status]:
            print(f"  {rule}: {detail}")

    baseline, record = read_list(args.baseline), read_list(args.measured)
    problems = validate_baseline(baseline) + validate_measured(record, args.measured.name)
    if problems:
        print("\n".join(problems))
        return 1
    # an entry for a rule the rules dropped is stale or lost below, so the summary and its hint still print
    for line in (undefined_rules([e["rule"] for e in baseline], set(rule_index), args.baseline.name)
                 + undefined_rules(record, set(rule_index), args.measured.name)):
        print(line)
    unknown_rules = {rule for _, rule, _ in by_status[UNMEASURED]}
    # a REVIEW is a measurement too: its inputs were valid, and they can break
    measured = {rule for status in (DISAGREE, TO_REVIEW, AGREE) for _, rule, _ in by_status[status]} - unknown_rules
    print("measured, not recorded: " + (", ".join(sorted(measured - set(record))) or "none"))
    # unlike the rules' strict build, an UNKNOWN fails this gate only for a recorded rule
    unmeasured = sorted(unknown_rules - set(record))
    print("unmeasured, not recorded: " + (", ".join(unmeasured) or "none"))

    new, stale, ambiguous = reconcile(results, baseline)
    lost = lost_measurements(rules_results, record)
    for decision in DECISIONS:
        entries = [e for e in baseline if e["decision"] == decision]
        print(f"{decision} ({len(entries)}):")
        for e in entries:
            print(f"  {e['rule']}: {e['match']} [{e['reason']}]")
    for rule, detail in new:
        print(f"new disagreement: {rule}: {detail}")
    for e in stale:
        print(f"stale baseline entry: {e['rule']}: {e['match']}")
    for e in ambiguous:
        print(f"ambiguous baseline entry: {e['rule']}: {e['match']}")
    for rule, why in lost:
        print(f"lost measurement: {rule} {why}; {args.measured.name} records it as measured")
    code = 1 if new or stale or ambiguous or lost else 0
    if code:
        print(f"design rules: FAIL ({len(new)} new, {len(stale)} stale, {len(ambiguous)} ambiguous, "
              f"{len({rule for rule, _ in lost})} lost); "
              "if tokens, fonts or themes changed, run generate_profile.py first; "
              "if the design rules changed, re-triage the affected entries")
    else:
        print(f"design rules: PASS ({len(baseline)} known disagreements, {len(by_status[TO_REVIEW])} to review, "
              f"{len(unmeasured)} unmeasured, not recorded)")
    if args.print_baseline:
        print("# baseline entries")
        print(yaml.safe_dump([{"rule": rule, "match": detail, "decision": "undecided", "reason": "not yet triaged"}
                              for rule, detail in new], sort_keys=False, width=1000), end="")
    return code


if __name__ == "__main__":
    sys.exit(main())
