# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Generate unified built-in color themes (19 VS Code + 2 native: Obsidian, Paper).

Usage:
  python tools/themes/generate.py           # regenerate theme outputs
  python tools/themes/generate.py --check   # verify outputs without writing

Offline, zero-hand-edit generator reading:
  - tools/vscode_themes/builtins.json (19 VS Code built-in theme definitions)
  - specs/native_themes.json (Obsidian, Paper definitions and native aliases)
  - web/src/theme/themes/native/*.json (Obsidian, Paper color palettes)
  - core/model/src/vscode_builtin_themes.cpp (pinned VS Code theme color data via
    tools/vscode_themes/generate.py's CppReader, preserving all 19 themes verbatim)

Emits:
  - core/model/src/vscode_builtin_themes.cpp (all 21 built-ins, ordinals 0..20)
  - core/model/src/native_builtin_themes.cpp (Obsidian & Paper color tables)
  - web/src/theme/generated/vscodeBuiltinThemes.generated.ts (19 VS Code built-ins,
    preserving VSCODE_BUILTIN_THEMES SDK export and byte-compatibility with
    tools/vscode_themes/generate.py --from-cpp --web-output --check)
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import importlib.util
import json
from pathlib import Path
import re
import sys


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MODEL_SRC = ROOT / "core/model/src"
COLOR_THEME_HPP = ROOT / "core/model/include/rmlui_visual/color_theme.hpp"
BUILTINS_JSON = ROOT / "tools/vscode_themes/builtins.json"
NATIVE_THEMES_JSON = ROOT / "specs/native_themes.json"
VSCODE_THEMES_GEN = ROOT / "tools/vscode_themes/generate.py"
VSCODE_THEMES_CPP = MODEL_SRC / "vscode_builtin_themes.cpp"
NATIVE_THEMES_CPP = MODEL_SRC / "native_builtin_themes.cpp"
WEB_THEMES_TS = ROOT / "web/src/theme/generated/vscodeBuiltinThemes.generated.ts"

HEX_COLOR_RE = re.compile(r"^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{4}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$")
COLOR_TYPE_ENUM = {
    "dark": "ColorThemeType::Dark",
    "light": "ColorThemeType::Light",
    "hc": "ColorThemeType::HighContrastDark",
    "hcLight": "ColorThemeType::HighContrastLight",
}


class ThemeGenerateError(ValueError):
    """An invalid input, ordinal mismatch, or duplicate identifier."""


def _load_vscode_generator():
    spec = importlib.util.spec_from_file_location("rmlui_vscode_themes_generate", VSCODE_THEMES_GEN)
    if spec is None or spec.loader is None:
        raise ThemeGenerateError(f"Cannot load {VSCODE_THEMES_GEN}")
    module = importlib.util.module_from_spec(spec)
    # Register in sys.modules so Python 3.10+ dataclasses can resolve annotations.
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


@dataclass(frozen=True)
class NativeTheme:
    builtin: str
    preset: str
    label: str
    type: str
    file: str
    colors: dict[str, str]
    native: str | None = None
    id: str | None = None

    @property
    def function(self) -> str:
        return self.preset.replace("-", "_") + "_color_theme"


def read_native_themes(path: Path = NATIVE_THEMES_JSON, root: Path = ROOT) -> list[NativeTheme]:
    raw = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(raw, list) or not raw:
        raise ThemeGenerateError(f"{path}: expected a non-empty JSON array")
    themes: list[NativeTheme] = []
    for entry in raw:
        if not isinstance(entry, dict):
            raise ThemeGenerateError(f"{path}: expected object entries")
        if entry.get("type") not in COLOR_TYPE_ENUM:
            raise ThemeGenerateError(f"{path}: invalid theme type {entry.get('type')!r} for {entry.get('builtin')}")
        file_rel = entry["file"]
        data = json.loads((root / file_rel).read_text(encoding="utf-8"))
        if data.get("name") != entry["label"]:
            raise ThemeGenerateError(
                f"{file_rel}: name {data.get('name')!r} disagrees with label {entry['label']!r}"
            )
        if data.get("type") != entry["type"]:
            raise ThemeGenerateError(
                f"{file_rel}: type {data.get('type')!r} disagrees with spec type {entry['type']!r}"
            )
        colors = data.get("colors")
        if not isinstance(colors, dict) or not colors:
            raise ThemeGenerateError(f"{file_rel}: expected non-empty colors object")
        for color_id, value in colors.items():
            if not isinstance(value, str) or not HEX_COLOR_RE.match(value):
                raise ThemeGenerateError(f"{file_rel}: invalid hex color {value!r} for {color_id}")
        themes.append(NativeTheme(
            builtin=entry["builtin"],
            preset=entry["preset"],
            label=entry["label"],
            type=entry["type"],
            file=file_rel,
            colors=colors,
            native=entry.get("native"),
            id=entry.get("id"),
        ))
    return themes


def read_enum_ordinals(header: Path = COLOR_THEME_HPP) -> list[str]:
    text = header.read_text(encoding="utf-8")
    match = re.search(r"enum\s+class\s+BuiltinTheme\s*\{([^}]*)\}", text)
    if not match:
        raise ThemeGenerateError(f"{header}: BuiltinTheme enum not found")
    return [name.strip() for name in match.group(1).split(",") if name.strip()]


def validate_themes(vs_themes: list, native_themes: list[NativeTheme], enum_order: list[str]) -> None:
    builtins = [t.spec.builtin for t in vs_themes] + [t.builtin for t in native_themes]
    if builtins != enum_order:
        raise ThemeGenerateError(
            f"Theme order {builtins} does not match BuiltinTheme enum {enum_order}"
        )
    presets = [t.spec.preset for t in vs_themes] + [t.preset for t in native_themes]
    aliases = [
        alias
        for entry in (
            [(t.spec.native, t.spec.id, t.spec.preset) for t in vs_themes]
            + [(t.native, t.id, t.preset) for t in native_themes]
        )
        for alias in dict.fromkeys(a for a in entry if a)
    ]
    for label, values in (("builtin", builtins), ("preset", presets), ("alias", aliases)):
        if len(values) != len(set(values)):
            raise ThemeGenerateError(f"Duplicate {label} identifier in built-in themes")


def render_native_themes_cpp(native_themes: list[NativeTheme]) -> str:
    lines = [
        "// Generated by tools/themes/generate.py from specs/native_themes.json and",
        "// web/src/theme/themes/native/*.json. Do not edit this file: change the generator or its inputs and run it again.",
        "",
        "#include <rmlui_visual/color_theme.hpp>",
        "",
        "#include <initializer_list>",
        "#include <utility>",
        "",
        "namespace rmlui_visual::detail {",
        "",
        "namespace {",
        "",
        "ColorTheme make_native_theme(const char* label, ColorThemeType type,",
        "        std::initializer_list<std::pair<const char*, const char*>> colors) {",
        "    ColorTheme theme;",
        "    theme.label = label;",
        "    theme.type = type;",
        "    for (const auto& [id, color] : colors) theme.colors.emplace(id, *parse_theme_color(color));",
        "    return theme;",
        "}",
        "",
        "}",
        "",
    ]
    for entry in native_themes:
        lines.append(f"const ColorTheme& {entry.function}() {{")
        lines.append(
            f"    static const ColorTheme theme = make_native_theme({json.dumps(entry.label)}, "
            f"{COLOR_TYPE_ENUM[entry.type]}, {{"
        )
        for color_id, value in entry.colors.items():
            lines.append(f"        {{{json.dumps(color_id)}, {json.dumps(value)}}},")
        lines.append("    });")
        lines.append("    return theme;")
        lines.append("}")
        lines.append("")
    lines.append("}")
    return "\n".join(lines) + "\n"


def render_builtin_themes_cpp(vs_gen, vs_themes: list, native_themes: list[NativeTheme]) -> str:
    functions = []
    for theme in vs_themes:
        entries = []
        for color_id in sorted(theme.colors):
            text = vs_gen.hex_text(theme.colors[color_id])
            if text is None:
                raise ThemeGenerateError(f"{theme.label}: {color_id} has no exact hexadecimal form")
            entries.append(f'        {{"{color_id}", "{text}"}},')
        functions.append(
            f"const ColorTheme& {theme.spec.function}() {{\n"
            f"    static const ColorTheme theme = make_theme({json.dumps(theme.label)}, "
            f"ColorThemeType::{theme.type}, {{\n"
            + "\n".join(entries)
            + "\n    });\n    return theme;\n}"
        )

    native_decls = "\n".join(f"const ColorTheme& {t.function}();" for t in native_themes)
    catalog_lines = [
        f'        {{BuiltinTheme::{t.spec.builtin}, "{t.spec.preset}", {json.dumps(t.label)}}},'
        for t in vs_themes
    ] + [
        f'        {{BuiltinTheme::{t.builtin}, "{t.preset}", {json.dumps(t.label)}}},'
        for t in native_themes
    ]
    # Emit native theme aliases first (dark/light -> Obsidian/Paper), then VS Code aliases (hc-dark/hc-black/hc-light).
    alias_pairs = [
        (alias, t.builtin)
        for t in native_themes
        for alias in dict.fromkeys((t.native, t.id))
        if alias
    ] + [
        (alias, t.spec.builtin)
        for t in vs_themes
        for alias in dict.fromkeys((t.spec.native, t.spec.id))
        if alias
    ]
    alias_lines = [f'    if (id == "{alias}") return BuiltinTheme::{builtin};' for alias, builtin in alias_pairs]
    case_lines = [
        f"    case BuiltinTheme::{t.spec.builtin}: return {t.spec.function}();"
        for t in vs_themes
    ] + [
        f"    case BuiltinTheme::{t.builtin}: return detail::{t.function}();"
        for t in native_themes
    ]

    header = (
        f"// Generated by tools/themes/generate.py from VS Code {vs_gen.TAG} (commit\n"
        f"// {vs_gen.COMMIT}), tools/vscode_themes/builtins.json,\n"
        "// and specs/native_themes.json. Do not edit this file: change the generator or its inputs and run it again.\n"
        "// The color data is VS Code's, under the MIT license in third_party/vscode/LICENSE.txt.\n"
    )
    return f"""{header}
#include <rmlui_visual/color_theme.hpp>

#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {{

namespace {{

ColorTheme make_theme(const char* label, ColorThemeType type,
        std::initializer_list<std::pair<const char*, const char*>> colors) {{
    ColorTheme theme;
    theme.label = label;
    theme.type = type;
    for (const auto& [id, color] : colors) theme.colors.emplace(id, *parse_theme_color(color));
    return theme;
}}

{(chr(10) * 2).join(functions)}

}}

namespace detail {{
{native_decls}
}}

const std::vector<BuiltinThemeInfo>& builtin_color_themes() {{
    static const std::vector<BuiltinThemeInfo> themes = {{
{chr(10).join(catalog_lines)}
    }};
    return themes;
}}

std::optional<BuiltinTheme> find_builtin_color_theme(std::string_view id) {{
{chr(10).join(alias_lines)}
    for (const auto& info : builtin_color_themes())
        if (info.id == id) return info.theme;
    return std::nullopt;
}}

const ColorTheme& builtin_color_theme(BuiltinTheme theme) {{
    switch (theme) {{
{chr(10).join(case_lines)}
    }}
    throw std::invalid_argument("Unknown built-in theme");
}}

}}
"""


def outputs(model_src: Path = MODEL_SRC, root: Path = ROOT) -> dict[Path, str]:
    vs_gen = _load_vscode_generator()
    registry, vs_themes = vs_gen.load_cpp(model_src)
    native_themes = read_native_themes(root / "specs/native_themes.json", root)
    enum_order = read_enum_ordinals(root / "core/model/include/rmlui_visual/color_theme.hpp")
    validate_themes(vs_themes, native_themes, enum_order)
    web_ts = vs_gen.web_sources(registry, vs_themes)["vscodeBuiltinThemes.generated.ts"]
    return {
        model_src / "vscode_builtin_themes.cpp": render_builtin_themes_cpp(vs_gen, vs_themes, native_themes),
        model_src / "native_builtin_themes.cpp": render_native_themes_cpp(native_themes),
        root / "web/src/theme/generated/vscodeBuiltinThemes.generated.ts": web_ts,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify generated theme files without writing.")
    args = parser.parse_args(argv)
    try:
        rendered = outputs()
    except (ThemeGenerateError, OSError, ValueError) as error:
        print(f"tools/themes/generate.py: {error}", file=sys.stderr)
        return 1

    if args.check:
        stale = []
        for path, expected in rendered.items():
            actual = path.read_text(encoding="utf-8") if path.exists() else None
            if actual != expected:
                stale.append(str(path.relative_to(ROOT)))
        if stale:
            print(f"Stale generated theme files: {', '.join(stale)}. Run tools/themes/generate.py again.",
                  file=sys.stderr)
            return 1
        return 0

    for path, content in rendered.items():
        if path.exists() and path.read_text(encoding="utf-8") == content:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
