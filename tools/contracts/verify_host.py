# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Self-contained downstream host contract verifier for rmlui_visual.

Runs solely from contract_manifest.json (installed alongside this script in
${rmlui_visual_RESOURCE_DIR}), without requiring the rmlui_visual source tree.
"""

from __future__ import annotations

import argparse
from collections import Counter
import json
import os
from pathlib import Path
import posixpath
import re
import subprocess
import sys

UNITS = {".c", ".cc", ".cpp", ".cxx", ".ixx", ".mm"}
NATIVE = UNITS | {".h", ".hh", ".hpp", ".hxx", ".inc", ".ipp", ".inl", ".tpp"}
SCRIPT = {".ts", ".tsx", ".js", ".jsx", ".mjs", ".mts", ".cjs", ".cts"}
STYLE = {".css", ".rcss", ".scss", ".sass", ".less"}
MARKUP = {".rml", ".html", ".htm", ".svg", ".xml"}
EXCLUDED_DIRS = {
    ".git", ".venv", ".pytest_cache", ".mypy_cache", "__pycache__",
    "build", "dist", "docs", "generated", "node_modules", "third_party", "third-party", "thirdparty",
    "tests", "__tests__", "fixtures",
}

QUOTED = r'''"[^"\\\n]*(?:\\.[^"\\\n]*)*"|'[^'\\\n]*(?:\\.[^'\\\n]*)*'|`[^`\\]*(?:\\.[^`\\]*)*`'''
RAW = r'R"(?P<delimiter>[^\s()\\]{0,16})\((?P<body>.*?)\)(?P=delimiter)"'
COMMENTS = re.compile(RAW + "|" + QUOTED + r"|(?P<comment>//[^\n]*|/\*.*?\*/)", re.S)
MARKUP_COMMENTS = re.compile(QUOTED + r"|(?P<comment><!--.*?-->|/\*.*?\*/)", re.S)
INCLUDE_RE = re.compile(r'^[ \t]*#\s*(?:include(?:_next)?|import)\b\s*[<"]([^>"\n]+)[>"]', re.M)
PRIVATE_PATH_RE = re.compile(
    r"(?:^|/)(?:detail|internal|private|(?:core|modules)/[^/]+/src|web/src)(?:/|$)", re.I,
)
LOCAL_COPY_RE = re.compile(
    r"\b(?:class|interface|struct)\s+(?:rmlui_visual\s*::\s*)?"
    r"(?:Workbench|WorkbenchStore|UiConfig|UiWorkbenchConfig|UiViewBinding|SettingDefinition)\s*(?:final\s*)?\{"
    r"|\brmlui_visual\s*::\s*(?:detail|internal)\s*::"
    r"|#\s*define\s+(?:private|protected)\s+public\b"
)
WEB_PRIVATE_RE = re.compile(
    r"(?:^|[/:])(?:@rmlui/(?!visual$)|rmlui[_-]visual(?:-web)?/src|web/(?:src|sdk\.mjs))(?:/|$)|@rmlui/visual/",
    re.I,
)
TS_SHIM_RE = re.compile(
    r'''["']@rmlui/visual(?:/[^"']*)?["']\s*:\s*\[|[/\\"']web[/\\]src\b''', re.I,
)
WEB_IMPORT_BINDINGS = re.compile(
    QUOTED + r'''|(?<![\w$.])(import|export)\s*\{([^{}]*)\}\s*from\s*["']([^"'\n]+)["']'''
)
WEB_IMPORT_PATH = re.compile(
    r'''(?:\b(?:from|import)\s*|\brequire(?:\.resolve)?\s*\(\s*)["'`]([^"'`\n]+)["'`]'''
)
TAB_SELECTOR_RE = re.compile(
    r"""(?:\.|\[\s*class\s*[~*^$]?=\s*["']?)(?:"""
    r"workbench-(?:(?:(?:editor|panel|sidebar)-)?tabs?(?:-[\w-]+)?|editor-(?:caption|modified))"
    r"|editor-tabs?|document-tabs|separate-pins|rvis-theme-tabs|(?:view|panel|icon|active)-tab"
    r"|view-close|tab-(?:indicator|title|pin|modified)|(?:close|pin|dirty)-slot)(?![\w-])"
)
NAV_CUE_RE = re.compile(
    r"\.workbench-activity-(?:indicator|item)(?![\w-])"
    r"|\.activity(?:-views|-utilities)?(?![\w-])[^,;{}]*?\.(?:active-indicator|focus-ring)(?![\w-])"
)
TOOL_CUE_RE = re.compile(
    r"\.workbench-editor-tools(?![\w-])[^,;{}]*?(?:\.(?:selected|checked)\b|\[(?:data-tool-role|aria-pressed)\b)"
    r"|\.toolbar-(?:choice|toggle)(?![\w-])"
)
RULE_START_RE = re.compile(r"""(?!["'`]\s*[),])[^;{}]*\{""")
TAB_ROLE = (
    r"(?:focusBorder|foreground|descriptionForeground|toolbar{sep}hoverBackground"
    r"|(?:tab|panelTitle|editorGroupHeader){sep}[\w.-]+)"
)
TAB_TOKEN_RE = re.compile(
    r"(?<![\w-])--(?:(?:size|line|space)-(?:editor-)?tab(?:-[\w-]+)?|tab-surface|(?:size|line)-header"
    rf"|font-body|(?:border|radius)-indicator|vscode-{TAB_ROLE.format(sep='-')})\s*:"
)
THEME_KEY = r'"\s*' + TAB_ROLE.format(sep=r"\.") + r'\s*"'
THEME_WRITE_RE = re.compile(
    r"(?:(?<![\w.>])colors|\b\w*[Tt]heme\w*\s*(?:\.|->)\s*colors)\s*"
    rf"(?:\[\s*{THEME_KEY}\s*\]\s*=(?!=)|\.\s*(?:insert_or_assign|emplace|try_emplace)\s*\(\s*{THEME_KEY}\s*,)"
)
RCSS_HEX_RE = re.compile(r"#[0-9a-fA-F]{3}(?:[0-9a-fA-F]{1,5})?(?![0-9a-zA-Z_-])")
RCSS_RGB_RE = re.compile(r"\brgba?\(")
RCSS_DP_RE = re.compile(r"\b\d+(?:\.\d+)?dp(?![0-9a-zA-Z_-])")
RCSS_PX_RE = re.compile(r"\b\d+(?:\.\d+)?px(?![0-9a-zA-Z_-])")
RCSS_LIGHT_RE = re.compile(r"(?:^|[\n,{}])[ \t]*\.light(?![0-9a-zA-Z_-])")
RCSS_ROLE_VAR_RE = re.compile(r"var\(--color-[0-9a-zA-Z_-]*")
RAW_RCSS_RE = re.compile(r'R"rcss\((.*?)\)rcss"', re.S)
ICON_TOKEN_RE = re.compile(r"(?<!\\)\$\(([^)\s]+)\)")
CONTEXT_PREFIX_RE = re.compile(r"[a-z][a-z0-9-]*\|(?=\S)")
FIELD_RE = re.compile(r"\{\w+\}|\$\(\w+\)")
STRING_LITERAL_RE = re.compile(r'"([^"\\\n]*(?:\\.[^"\\\n]*)*)"|\'([^\'\\\n]*(?:\\.[^\'\\\n]*)*)\'')
VALID_STORY_HOSTS = ("desktop", "web")
VALID_STORY_TRIGGERS = frozenset({"click", "shortcut", "menu", "palette", "gesture", "agent", "program"})
WEB_BANNER = "/*! @rmlui/visual "


def _extract_string_literals(code: str) -> set[str]:
    literals: set[str] = set()
    for match in STRING_LITERAL_RE.finditer(code):
        val = match.group(1) if match.group(1) is not None else match.group(2)
        if "\\" in val:
            val = val.replace(r'\"', '"').replace(r"\'", "'").replace(r"\\", "\\")
        literals.add(val)
    return literals


def _uncomment(match: re.Match) -> str:
    if match.lastgroup == "comment":
        return " " + "\n" * match[0].count("\n")
    if match.lastgroup == "body":
        return '"' + MARKUP_COMMENTS.sub(_uncomment, match["body"]) + '"'
    return match[0]


def _strip_comments(text: str, suffix: str) -> str:
    if suffix in STYLE or suffix in MARKUP:
        return MARKUP_COMMENTS.sub(_uncomment, text)
    if suffix in NATIVE:
        text = text.replace("\\\n", "")
    return COMMENTS.sub(_uncomment, text)


def _unique_object(pairs: list[tuple[str, object]]) -> dict:
    result: dict = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate JSON key {key!r}")
        result[key] = value
    return result


def default_contract_path() -> Path:
    here = Path(__file__).resolve()
    installed = here.parent.parent / "contract_manifest.json"
    if installed.is_file():
        return installed
    return here.parents[2] / "specs/contract_manifest.json"


def _load_contract(path: Path) -> dict:
    if not path.is_file():
        raise ValueError(f"missing contract manifest: {path}")
    data = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=_unique_object)
    if not isinstance(data, dict) or "publicHeaders" not in data or "features" not in data:
        raise ValueError(f"invalid contract manifest: {path}")
    return data


def _collect_files(host: Path, sources: list[str] | None) -> list[Path]:
    roots = [
        Path(s) if Path(s).is_absolute() else host / s
        for s in sources
    ] if sources else [host]
    result: list[Path] = []
    for candidate in roots:
        if candidate.is_file():
            result.append(candidate.resolve())
        elif candidate.is_dir():
            for dirpath, dirnames, filenames in os.walk(candidate):
                dirnames[:] = sorted(
                    d for d in dirnames
                    if d.lower() not in EXCLUDED_DIRS and not d.startswith(("build-", "cmake-build-"))
                )
                for name in sorted(filenames):
                    result.append((Path(dirpath) / name).resolve())
    return sorted(set(result))


def _check_rcss_block(label: str, block: str, errors: list[str]) -> None:
    cleaned = MARKUP_COMMENTS.sub(_uncomment, block)
    for pattern, reason in (
        (RCSS_HEX_RE, "hardcoded hex color in RCSS; use --vscode-* token"),
        (RCSS_RGB_RE, "hardcoded rgb()/rgba() color in RCSS; use --vscode-* token"),
        (RCSS_DP_RE, "hardcoded dp length in RCSS; use --size-*/--space-*/--radius-* token"),
        (RCSS_PX_RE, "hardcoded px length in RCSS; use --size-*/--space-*/--radius-* token"),
        (RCSS_LIGHT_RE, "forbidden .light override in RCSS; use theme classes/tokens"),
        (RCSS_ROLE_VAR_RE, "forbidden --color-* role token in RCSS; use --vscode-* token"),
    ):
        if match := pattern.search(cleaned):
            errors.append(f"{label}: {reason}: {match.group(0).strip()}")


def _check_icon_tokens(label: str, text: str, valid_icons: set[str], errors: list[str]) -> None:
    for match in ICON_TOKEN_RE.finditer(text):
        icon = match.group(1)
        if icon not in valid_icons:
            errors.append(f"{label}: unknown Material Symbol icon $({icon})")


def _warn_unknown(obj: dict, path: str, allowed: list[str], errors: list[str]) -> None:
    allowed_set = set(allowed)
    for key in obj:
        if key not in allowed_set:
            errors.append(f"{path}.{key}: unknown key")


def _validate_ui_config(
    label: str,
    ui: dict,
    contract: dict,
    errors: list[str],
) -> set[str]:
    allowed = contract["allowedKeys"]
    enums = contract["enums"]
    limits = contract["limits"]
    valid_icons = set(contract["validIcons"])
    reserved_ids = set(contract["reservedSettingIds"])
    reserved_prefixes = tuple(contract["reservedSettingPrefixes"])
    action_ids: set[str] = set()

    _warn_unknown(ui, f"{label}", allowed["uiConfig"], errors)
    if ui.get("schemaVersion") != contract["uiConfigSchemaVersion"]:
        errors.append(f"{label}.schemaVersion: expected integer {contract['uiConfigSchemaVersion']}")
    if "mode" in ui and ui["mode"] not in enums["deploymentModes"]:
        errors.append(f"{label}.mode: unknown mode {ui['mode']!r}")

    theme = ui.get("theme")
    if isinstance(theme, dict):
        _warn_unknown(theme, f"{label}.theme", allowed["theme"], errors)
        if "builtin" in theme and theme["builtin"] not in enums["builtinThemes"]:
            errors.append(f"{label}.theme.builtin: unknown theme {theme['builtin']!r}")
        if "type" in theme and theme["type"] not in enums["themeTypes"]:
            errors.append(f"{label}.theme.type: unknown type {theme['type']!r}")

    wb = ui.get("workbench")
    if isinstance(wb, dict):
        _warn_unknown(wb, f"{label}.workbench", allowed["workbench"], errors)
        tb = wb.get("titleBar")
        if isinstance(tb, dict):
            _warn_unknown(tb, f"{label}.workbench.titleBar", allowed["titleBar"], errors)
            if isinstance(tb.get("appIcon"), str):
                _check_icon_tokens(f"{label}.workbench.titleBar.appIcon", tb["appIcon"], valid_icons, errors)
        for key, min_key in (("titleBarHeightDp", "titleBarMinHeightDp"), ("statusBarHeightDp", "statusBarMinHeightDp")):
            if key in wb:
                val = wb[key]
                lo = limits[min_key]
                hi = limits["workbenchBarMaxHeightDp"]
                if not isinstance(val, (int, float)) or (val != 0 and not (lo <= val <= hi)):
                    errors.append(f"{label}.workbench.{key}: must be 0 or between {lo} and {hi}")
        if "settings" in wb and isinstance(wb["settings"], list):
            opt_set = set(contract["optionalFrameworkSettings"])
            for sid in wb["settings"]:
                if sid not in opt_set:
                    errors.append(f"{label}.workbench.settings: unknown optional framework setting {sid!r}")

    contribs = ui.get("contributions")
    assigned_views: set[str] = set()
    if isinstance(contribs, dict):
        _warn_unknown(contribs, f"{label}.contributions", allowed["contributions"], errors)
        for item in contribs.get("containers") or []:
            if not isinstance(item, dict):
                errors.append(f"{label}.contributions.containers: expected object")
                continue
            cid = item.get("id", "?")
            _warn_unknown(item, f"{label}.contributions.containers[{cid}]", allowed["container"], errors)
            if item.get("defaultArea") not in enums["viewAreas"]:
                errors.append(f"{label}.contributions.containers[{cid}].defaultArea: invalid area {item.get('defaultArea')!r}")
            icon = item.get("activityIcon", "")
            if isinstance(icon, str) and icon:
                if icon.startswith("$(") and icon.endswith(")"):
                    errors.append(
                        f"{label}.contributions.containers[{cid}].activityIcon: use bare icon name "
                        f'"{icon[2:-1]}", not "{icon}"'
                    )
                elif icon not in valid_icons:
                    errors.append(f"{label}.contributions.containers[{cid}].activityIcon: unknown icon {icon!r}")
            policy = item.get("policy")
            if isinstance(policy, dict):
                _warn_unknown(policy, f"{label}.contributions.containers[{cid}].policy", allowed["containerPolicy"], errors)
            for member in item.get("views") or []:
                assigned_views.add(member)

        for item in contribs.get("views") or []:
            if not isinstance(item, dict):
                errors.append(f"{label}.contributions.views: expected object")
                continue
            vid = item.get("id", "?")
            _warn_unknown(item, f"{label}.contributions.views[{vid}]", allowed["view"], errors)
            if item.get("defaultArea") not in enums["viewAreas"]:
                errors.append(f"{label}.contributions.views[{vid}].defaultArea: invalid area {item.get('defaultArea')!r}")
            if item.get("defaultArea") == "Editor" and (item.get("container") or vid in assigned_views):
                errors.append(f"{label}.contributions.views[{vid}]: Editor views must not belong to a container")

        for item in contribs.get("actions") or []:
            if not isinstance(item, dict):
                errors.append(f"{label}.contributions.actions: expected object")
                continue
            aid = item.get("id", "?")
            if isinstance(aid, str):
                action_ids.add(aid)
            _warn_unknown(item, f"{label}.contributions.actions[{aid}]", allowed["action"], errors)
            for placement in item.get("placements") or []:
                if isinstance(placement, dict):
                    _warn_unknown(placement, f"{label}.contributions.actions[{aid}].placements[]", allowed["placement"], errors)
            toolbar = item.get("toolbar")
            if isinstance(toolbar, dict):
                _warn_unknown(toolbar, f"{label}.contributions.actions[{aid}].toolbar", allowed["toolbar"], errors)
                if toolbar.get("role") not in enums["toolbarRoles"]:
                    errors.append(f"{label}.contributions.actions[{aid}].toolbar.role: invalid role {toolbar.get('role')!r}")

        for item in contribs.get("statusBar") or []:
            if not isinstance(item, dict):
                continue
            sid = item.get("id", "?")
            _warn_unknown(item, f"{label}.contributions.statusBar[{sid}]", allowed["statusBar"], errors)
            if isinstance(item.get("text"), str):
                _check_icon_tokens(f"{label}.contributions.statusBar[{sid}].text", item["text"], valid_icons, errors)

        for item in contribs.get("settings") or []:
            if not isinstance(item, dict):
                continue
            sid = item.get("id", "")
            if sid in reserved_ids or sid.startswith(reserved_prefixes):
                errors.append(f"{label}.contributions.settings[{sid}]: uses reserved framework setting prefix/ID")

    views_map = ui.get("views")
    if isinstance(views_map, dict):
        for vid, binding in views_map.items():
            if isinstance(binding, dict):
                _warn_unknown(binding, f"{label}.views.{vid}", allowed["viewBinding"], errors)
                if binding.get("kind") not in enums["viewKinds"]:
                    errors.append(f"{label}.views.{vid}.kind: invalid view kind {binding.get('kind')!r}")
    return action_ids


def _validate_manifest(path: Path, host: Path, contract: dict, errors: list[str]) -> set[str]:
    label = path.relative_to(host).as_posix() if path.is_relative_to(host) else str(path)
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=_unique_object)
    except (OSError, ValueError) as error:
        errors.append(f"{label}: invalid JSON: {error}")
        return set()
    if not isinstance(data, dict):
        errors.append(f"{label}: expected JSON object")
        return set()
    if "ui" in data:
        if not isinstance(data["ui"], dict):
            errors.append(f"{label}.ui: expected object")
            return set()
        actions = _validate_ui_config(f"{label}.ui", data["ui"], contract, errors)
        allowed = contract["allowedKeys"]
        enums = contract["enums"]
        if "layout" in data:
            if not isinstance(data["layout"], dict):
                errors.append(f"{label}.layout: expected object")
            else:
                _warn_unknown(data["layout"], f"{label}.layout", allowed["layout"], errors)
                if "horizontalActivityBar" in data["layout"] and data["layout"]["horizontalActivityBar"] not in enums["horizontalActivityBarModes"]:
                    errors.append(f"{label}.layout.horizontalActivityBar: invalid mode")
        if "policy" in data:
            if not isinstance(data["policy"], list):
                errors.append(f"{label}.policy: expected array")
            else:
                for idx, entry in enumerate(data["policy"]):
                    if not isinstance(entry, dict):
                        errors.append(f"{label}.policy[{idx}]: expected object")
                        continue
                    _warn_unknown(entry, f"{label}.policy[{idx}]", allowed["policy"], errors)
                    pid = entry.get("id")
                    if isinstance(pid, str) and pid.strip():
                        actions.add(pid)
                    if entry.get("operation") not in enums["policyOperations"]:
                        errors.append(f"{label}.policy[{idx}].operation: invalid operation {entry.get('operation')!r}")
        return actions
    return _validate_ui_config(label, data, contract, errors)


def _validate_string_list(
    raw: object,
    where: str,
    errors: list[str],
    *,
    allowed: set[str] | frozenset[str] | tuple[str, ...] | None = None,
    noun: str = "entry",
) -> list[str]:
    if not isinstance(raw, list) or not raw:
        errors.append(f"{where}: expected nonempty array")
        return []
    result: list[str] = []
    seen: set[str] = set()
    for item in raw:
        if allowed is not None:
            if not isinstance(item, str) or item not in allowed:
                errors.append(f"{where}: unknown {noun} {item!r}")
                continue
        elif not _is_nonempty_text(item):
            errors.append(f"{where}: entries must be nonempty text")
            continue
        if item in seen:
            errors.append(f"{where}: duplicate {noun} {item!r}")
        else:
            seen.add(item)
            result.append(item)
    return result


def _parse_hosts(raw: object, where: str, errors: list[str]) -> tuple[str, ...]:
    if raw is None:
        return VALID_STORY_HOSTS
    return tuple(_validate_string_list(raw, f"{where}.hosts", errors, allowed=VALID_STORY_HOSTS, noun="host"))


def _is_nonempty_text(value: object) -> bool:
    return isinstance(value, str) and bool(value.strip())


def _validate_stories(
    path: Path,
    host: Path,
    known_actions: set[str],
    errors: list[str],
    *,
    builtin_actions: set[str] | None = None,
    native_literals: set[str] | None = None,
    web_literals: set[str] | None = None,
) -> None:
    label = path.relative_to(host).as_posix() if path.is_relative_to(host) else str(path)
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=_unique_object)
    except (OSError, ValueError) as error:
        errors.append(f"{label}: invalid JSON: {error}")
        return
    if not isinstance(data, dict):
        errors.append(f"{label}: expected object")
        return
    _warn_unknown(data, label, ["$schema", "interactions", "stories"], errors)
    base_actions = known_actions | (builtin_actions or set())
    interaction_ids: set[str] = set()
    interactions_by_host: dict[str, set[str]] = {"desktop": set(), "web": set()}
    for idx, item in enumerate(data.get("interactions") or []):
        if not isinstance(item, dict) or not _is_nonempty_text(item.get("id")):
            errors.append(f"{label}.interactions[{idx}]: entry requires nonempty id")
            continue
        iid = item["id"]
        if iid in interaction_ids:
            errors.append(f"{label}.interactions[{iid}]: duplicate id")
        interaction_ids.add(iid)
        _warn_unknown(item, f"{label}.interactions[{iid}]", ["id", "title", "hosts"], errors)
        if not _is_nonempty_text(item.get("title")):
            errors.append(f"{label}.interactions[{iid}].title: must be nonempty text")
        if known_actions and iid in base_actions:
            errors.append(f"{label}.interactions[{iid}]: reuses a manifest/builtin command ID")
        for h in _parse_hosts(item.get("hosts"), f"{label}.interactions[{iid}]", errors):
            interactions_by_host[h].add(iid)
    stories = data.get("stories")
    if not isinstance(stories, list) or not stories:
        errors.append(f"{label}.stories: expected nonempty array")
        return
    available_by_host = {
        "desktop": base_actions | interactions_by_host["desktop"] | (native_literals or set()),
        "web": base_actions | interactions_by_host["web"] | (web_literals or set()),
    }
    seen_ids: set[str] = set()
    for idx, story in enumerate(stories):
        if not isinstance(story, dict):
            errors.append(f"{label}.stories[{idx}]: expected object")
            continue
        sid = story.get("id") if _is_nonempty_text(story.get("id")) else f"#{idx}"
        if not _is_nonempty_text(story.get("id")):
            errors.append(f"{label}.stories[{idx}].id: must be nonempty text")
        elif sid in seen_ids:
            errors.append(f"{label}.stories[{sid}]: duplicate id")
        seen_ids.add(sid)
        _warn_unknown(
            story, f"{label}.stories[{sid}]",
            ["id", "group", "role", "want", "benefit", "given", "when", "keywords", "hosts", "steps"],
            errors,
        )
        for req_field in ("role", "want", "benefit"):
            if not _is_nonempty_text(story.get(req_field)):
                errors.append(f"{label}.stories[{sid}].{req_field}: must be nonempty text")
        story_hosts = _parse_hosts(story.get("hosts"), f"{label}.stories[{sid}]", errors)
        if "when" in story and "given" not in story:
            errors.append(f"{label}.stories[{sid}]: when requires given")
        steps = story.get("steps")
        if not isinstance(steps, list) or not steps:
            errors.append(f"{label}.stories[{sid}].steps: expected nonempty array")
            continue
        all_optional = True
        for sidx, step in enumerate(steps):
            if not isinstance(step, dict):
                errors.append(f"{label}.stories[{sid}].steps[{sidx}]: expected object")
                all_optional = False
                continue
            step_where = f"{label}.stories[{sid}].steps[{sidx}]"
            _warn_unknown(
                step, step_where,
                ["title", "actions", "triggers", "result", "expect", "changes", "optional"],
                errors,
            )
            if not _is_nonempty_text(step.get("result")):
                errors.append(f"{step_where}.result: must be nonempty text")
            if "expect" not in step and "changes" not in step:
                errors.append(f"{step_where}: requires expect or changes")
            if step.get("optional") is not True:
                all_optional = False
            valid_step_actions = _validate_string_list(step.get("actions"), f"{step_where}.actions", errors)
            if "triggers" in step:
                _validate_string_list(
                    step["triggers"],
                    f"{step_where}.triggers",
                    errors,
                    allowed=VALID_STORY_TRIGGERS,
                    noun="trigger",
                )
            if known_actions and valid_step_actions:
                if native_literals is None and web_literals is None:
                    checked_hosts = list(story_hosts)
                else:
                    checked_hosts = [
                        h for h in story_hosts
                        if (h == "desktop" and native_literals is not None)
                        or (h == "web" and web_literals is not None)
                    ]
                for action in valid_step_actions:
                    missing_hosts = [h for h in checked_hosts if action not in available_by_host[h]]
                    if missing_hosts:
                        if len(missing_hosts) == len(checked_hosts):
                            errors.append(f"{step_where}: unknown action {action!r}")
                        else:
                            for h in missing_hosts:
                                errors.append(f"{step_where}: unknown action {action!r} on {h}")
        if all_optional:
            errors.append(f"{label}.stories[{sid}]: needs at least one non-optional step")


def _validate_messages(path: Path, host: Path, contract: dict, errors: list[str]) -> None:
    label = path.relative_to(host).as_posix() if path.is_relative_to(host) else str(path)
    try:
        data = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=_unique_object)
    except (OSError, ValueError) as error:
        errors.append(f"{label}: invalid JSON: {error}")
        return
    if not isinstance(data, dict):
        errors.append(f"{label}: expected object")
        return
    languages = data.get("languages")
    messages = data.get("messages")
    if not isinstance(languages, list) or not all(isinstance(x, str) and x for x in languages) or len(set(languages)) != len(languages):
        errors.append(f"{label}.languages: expected distinct nonempty language tags")
        return
    if not isinstance(messages, dict):
        errors.append(f"{label}.messages: expected object")
        return
    keys = list(messages.keys())
    if keys != sorted(keys):
        errors.append(f"{label}.messages: keys must be sorted")
    for source, row in messages.items():
        if not isinstance(row, list) or len(row) != len(languages) or not all(x is None or isinstance(x, str) for x in row):
            errors.append(f"{label}.messages[{source!r}]: expected one string or null per language")
            continue
        match = CONTEXT_PREFIX_RE.match(source)
        ctx, english = (match.group(0), source[match.end():]) if match else ("", source)
        fields = Counter(FIELD_RE.findall(english))
        for lang, text in zip(languages, row):
            if text is None or not text.strip():
                errors.append(f"{label}: missing translation of {source!r} for {lang}")
            elif Counter(FIELD_RE.findall(text)) != fields:
                errors.append(f"{label}: placeholder mismatch in {lang} translation of {source!r}")
            elif ctx and text.startswith(ctx):
                errors.append(f"{label}: {lang} translation of {source!r} must not repeat context prefix {ctx!r}")


def _verify_bundle(bundle_dir: Path, adapter: Path, sdk_builder: Path | None, errors: list[str]) -> None:
    js_path = bundle_dir / "workbench.js"
    css_path = bundle_dir / "workbench.css"
    if not js_path.is_file() or not css_path.is_file():
        errors.append(f"{bundle_dir}: missing workbench.js or workbench.css")
        return
    js_head = js_path.read_text(encoding="utf-8").splitlines()[0] + "\n"
    css_head = css_path.read_text(encoding="utf-8").splitlines()[0] + "\n"
    if js_head != css_head or not js_head.startswith(WEB_BANNER) or not js_head.endswith(" */\n"):
        errors.append(f"{bundle_dir}: missing or mismatched @rmlui/visual bundle headers")
        return
    try:
        meta = json.loads(js_head[len(WEB_BANNER):-4], object_pairs_hook=_unique_object)
    except ValueError as error:
        errors.append(f"{bundle_dir}: invalid bundle provenance header: {error}")
        return
    name = meta.get("name")
    if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_$][\w$]*", name):
        errors.append(f"{bundle_dir}: invalid bundle global name {name!r}")
        return
    if sdk_builder and sdk_builder.is_file():
        command = """
            import {pathToFileURL} from "node:url";
            const [builder, entry, outDir, name] = process.argv.slice(1);
            const {buildWorkbench} = await import(pathToFileURL(builder));
            await buildWorkbench({entry, outDir, name, check: true});
        """
        result = subprocess.run(
            ["node", "--input-type=module", "--eval", command, "--",
             str(sdk_builder.resolve()), str(adapter.resolve()), str(bundle_dir.resolve()), name],
            capture_output=True, encoding="utf-8", errors="replace",
        )
        if result.returncode:
            errors.append(f"{bundle_dir}: bundle check failed: {result.stderr.strip()}")


def verify_host(
    host: Path,
    contract: dict,
    *,
    sources: list[str] | None = None,
    manifests: list[Path] | None = None,
    stories: Path | None = None,
    messages: Path | None = None,
    web_adapter: Path | None = None,
    web_bundle: Path | None = None,
    sdk_builder: Path | None = None,
    features: list[str] | None = None,
    strict_features: bool = False,
    check_rcss_tokens: bool = True,
) -> list[str]:
    errors: list[str] = []
    host = host.resolve()
    public_headers = set(contract["publicHeaders"])
    private_basenames = set(contract["privateHeaderBasenames"])
    reserved_ids = set(contract["reservedSettingIds"])
    public_web = set(contract["publicWebExports"])

    files = _collect_files(host, sources)
    web_adapter_resolved = web_adapter.resolve() if web_adapter else None
    if web_adapter_resolved is not None:
        if not web_adapter_resolved.is_file():
            adapter_label = (
                web_adapter_resolved.relative_to(host).as_posix()
                if web_adapter_resolved.is_relative_to(host)
                else str(web_adapter)
            )
            errors.append(f"{adapter_label}: missing web adapter")
        elif web_adapter_resolved not in files:
            files = sorted(set(files) | {web_adapter_resolved})
    bundle_outputs = (
        {(web_bundle / "workbench.js").resolve(), (web_bundle / "workbench.css").resolve()}
        if web_bundle
        else set()
    )
    has_native_unit = False
    uses_public_sdk = False
    valid_features: list[str] = []
    selected_features = features or []
    feature_defs = contract["features"]
    for feat in selected_features:
        if feat not in feature_defs:
            errors.append(f"unknown feature {feat!r} (valid: {', '.join(sorted(feature_defs))})")
        else:
            valid_features.append(feat)

    combined_native_text: list[str] = []
    included_public_headers: set[str] = set()
    native_literals: set[str] | None = None
    web_literals: set[str] | None = None
    for path in files:
        if path in bundle_outputs:
            continue
        suffix = path.suffix.lower()
        label = path.relative_to(host).as_posix() if path.is_relative_to(host) else str(path)
        if suffix not in (NATIVE | SCRIPT | STYLE | MARKUP | {".json", ".jsonc"}):
            continue
        try:
            text = path.read_text(encoding="utf-8-sig")
        except (OSError, UnicodeDecodeError):
            continue

        if suffix in (SCRIPT | STYLE) and text.startswith(WEB_BANNER):
            errors.append(f"{label}: undeclared @rmlui/visual bundle output; verify the pair with --web-bundle")
            continue

        if suffix in {".json", ".jsonc"} and path.name.lower() in {"tsconfig.json", "tsconfig.jsonc", "deno.json", "deno.jsonc"}:
            if match := TS_SHIM_RE.search(text):
                errors.append(f"{label}: private @rmlui/visual alias/shim; use package dependency instead: {match.group(0)}")
            continue

        if suffix == ".rcss" and check_rcss_tokens:
            _check_rcss_block(label, text, errors)

        code = _strip_comments(text, suffix)

        if suffix in NATIVE:
            if suffix in UNITS:
                has_native_unit = True
            combined_native_text.append(code)
            if native_literals is None:
                native_literals = set()
            native_literals.update(_extract_string_literals(code))
            if check_rcss_tokens:
                for idx, match in enumerate(RAW_RCSS_RE.finditer(text)):
                    _check_rcss_block(f"{label} (rcss#{idx + 1})", match.group(1), errors)
            for match in INCLUDE_RE.finditer(code):
                inc = match.group(1).replace("\\", "/")
                if inc in public_headers:
                    uses_public_sdk = True
                    included_public_headers.add(inc)
                    continue
                if PRIVATE_PATH_RE.search(inc) or (inc.startswith("rmlui_visual/") and inc not in public_headers):
                    errors.append(f"{label}: forbidden private SDK include <{inc}>")
                elif posixpath.normpath(inc) in private_basenames:
                    local = path.parent / inc
                    top_inc = (host / label.split("/")[0] / "include" / inc) if "/" in label else None
                    if not local.is_file() and not (top_inc and top_inc.is_file()):
                        errors.append(f'{label}: suspicious private SDK include "{inc}"')
            if match := LOCAL_COPY_RE.search(code):
                errors.append(f"{label}: forbidden local copy/fork of framework type: {match.group(0)}")
            if "colors" in code and (match := THEME_WRITE_RE.search(code)):
                errors.append(f"{label}: forbidden override of framework-owned tab theme color role: {match.group(0)}")

        if suffix in SCRIPT:
            if web_literals is None:
                web_literals = set()
            web_literals.update(_extract_string_literals(code))
            is_web_builder = bool(
                web_adapter_resolved and path == (web_adapter_resolved.parent / "build.mjs").resolve()
            )
            if match := LOCAL_COPY_RE.search(code):
                errors.append(f"{label}: forbidden local copy/fork of framework type: {match.group(0)}")
            for match in WEB_IMPORT_BINDINGS.finditer(code):
                if match.group(1) and match.group(3) == "@rmlui/visual":
                    for item in match.group(2).split(","):
                        parts = item.strip().split()
                        if not parts:
                            continue
                        symbol = parts[0]
                        if symbol != "type" and symbol not in public_web:
                            errors.append(f"{label}: unregistered @rmlui/visual export {symbol!r}")
            for match in WEB_IMPORT_PATH.finditer(code):
                spec = match.group(1).replace("\\", "/")
                if is_web_builder and spec.endswith("/web/sdk.mjs"):
                    continue
                if WEB_PRIVATE_RE.search(spec):
                    errors.append(f"{label}: forbidden private web SDK import {spec!r}")
            if web_adapter_resolved and path == web_adapter_resolved:
                if "@rmlui/visual" not in code:
                    errors.append(f"{label}: web adapter must import from @rmlui/visual")

        if suffix in (STYLE | MARKUP | NATIVE | SCRIPT):
            for pat, reason in (
                (TAB_SELECTOR_RE, "framework-owned tab selector override"),
                (NAV_CUE_RE, "framework-owned navigation cue override"),
                (TOOL_CUE_RE, "framework-owned tool state override"),
            ):
                for match in pat.finditer(code):
                    if suffix == ".sass" or RULE_START_RE.match(code, match.end()):
                        errors.append(f"{label}: {reason}: {match.group(0).strip()}")
                        break
            if "--" in code and (match := TAB_TOKEN_RE.search(code)):
                errors.append(f"{label}: framework-owned tab token override: {match.group(0).strip()}")

        if suffix in (NATIVE | SCRIPT):
            for rid in reserved_ids:
                if re.search(rf'''(?:SettingDefinition\s*[({{]\s*["'`]{re.escape(rid)}["'`])''', code):
                    errors.append(f"{label}: redefines reserved framework setting {rid}")

    if has_native_unit and not uses_public_sdk:
        errors.append("native sources present but no public rmlui_visual/*.hpp header is included")

    if valid_features:
        joined = "\n".join(combined_native_text)
        for feat in valid_features:
            definition = feature_defs[feat]
            reqs = definition.get("requires", [])
            if strict_features:
                missing = [sym for sym in reqs if not re.search(rf"\b{re.escape(sym.removesuffix('()'))}\b", joined)]
                if len(missing) == len(reqs) and reqs:
                    errors.append(f"feature {feat}: no required SDK symbol used ({', '.join(reqs)})")
                else:
                    for sym in missing:
                        errors.append(f"feature {feat}: missing required SDK symbol {sym}")
                continue
            owned_headers = {
                path.split("include/", 1)[1]
                for path in definition.get("sdk", {})
                if "include/" in path
            }
            owned_symbols = set(reqs)
            for syms in definition.get("sdk", {}).values():
                owned_symbols.update(syms)
            registration = definition.get("registration", {})
            for group in ("loaders", "sdk"):
                owned_symbols.update(registration.get(group, []))
            used_header = bool(owned_headers & included_public_headers)
            used_symbol = any(
                re.search(rf"\b{re.escape(sym.removesuffix('()'))}\b", joined)
                for sym in owned_symbols
            )
            if not (used_header or used_symbol):
                errors.append(f"feature {feat}: no public SDK header or symbol used")

    known_actions: set[str] = set()
    for manifest_path in manifests or []:
        known_actions |= _validate_manifest(manifest_path, host, contract, errors)

    if stories:
        _validate_stories(
            stories,
            host,
            known_actions,
            errors,
            builtin_actions=set(contract.get("builtinWorkbenchActions", ())),
            native_literals=native_literals,
            web_literals=web_literals,
        )

    if messages:
        _validate_messages(messages, host, contract, errors)

    if web_bundle:
        if not web_adapter:
            errors.append("--web-bundle requires --web-adapter")
        else:
            _verify_bundle(web_bundle, web_adapter, sdk_builder, errors)

    return sorted(set(errors))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True, help="Host project root directory")
    parser.add_argument("--contract", type=Path, default=None, help="Path to contract_manifest.json")
    parser.add_argument("--source", action="append", default=None, help="Host source file or directory (repeatable)")
    parser.add_argument("--manifest", action="append", type=Path, default=None, help="WorkbenchManifest or UiConfig JSON (repeatable)")
    parser.add_argument("--stories", type=Path, default=None, help="Action stories JSON file")
    parser.add_argument("--messages", type=Path, default=None, help="Host messages.json localization table")
    parser.add_argument("--web-adapter", type=Path, default=None, help="Host @rmlui/visual entry file")
    parser.add_argument("--web-bundle", type=Path, default=None, help="Output directory with workbench.js/css pair")
    parser.add_argument("--sdk-builder", type=Path, default=None, help="Optional path to web/sdk.mjs")
    parser.add_argument("--features", default="", help="Comma-separated feature IDs to verify")
    parser.add_argument("--strict-features", action="store_true", help="Require every symbol in each feature's requires list")
    parser.add_argument("--no-rcss-tokens", action="store_true", help="Skip literal color/length checks in host RCSS")
    args = parser.parse_args(argv)

    try:
        contract_path = args.contract or default_contract_path()
        contract = _load_contract(contract_path)
    except (OSError, ValueError) as error:
        parser.exit(2, f"Cannot load contract manifest: {error}\n")

    def resolve_opt(p: Path | None) -> Path | None:
        if p is None:
            return None
        return p if p.is_absolute() else (args.host / p)

    sdk_builder = args.sdk_builder
    if sdk_builder is None:
        here = Path(__file__).resolve()
        for candidate in (here.parent.parent / "web/sdk.mjs", here.parents[2] / "web/sdk.mjs"):
            if candidate.is_file():
                sdk_builder = candidate
                break

    features = [f.strip() for f in args.features.split(",") if f.strip()] if args.features else None
    errors = verify_host(
        args.host,
        contract,
        sources=args.source,
        manifests=[resolve_opt(m) for m in args.manifest] if args.manifest else None,
        stories=resolve_opt(args.stories),
        messages=resolve_opt(args.messages),
        web_adapter=resolve_opt(args.web_adapter),
        web_bundle=resolve_opt(args.web_bundle),
        sdk_builder=sdk_builder,
        features=features,
        strict_features=args.strict_features,
        check_rcss_tokens=not args.no_rcss_tokens,
    )
    if errors:
        print("\n".join(errors), file=sys.stderr)
        print(
            f"Host contract check failed with {len(errors)} issue(s). "
            "See NATIVE_UI_INTEGRATION.md, USING_THE_UI_FRAMEWORK.md, and schemas/.",
            file=sys.stderr,
        )
        return 1
    print("Host contract passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
