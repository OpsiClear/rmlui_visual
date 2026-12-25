"""The colour a workbench contrast role resolves to in a built-in theme.

A port of role_on in core/workbench/src/design_tokens.cpp (append_view_colors), the web twin being roleOn in
web/src/theme/colorResolver.ts, for the roles the design-rules profile reads. Colours resolve as color_theme.cpp
resolves them: the theme's own value, else the VS Code registry default. The registry and themes are read from the
generated C++ by tools/vscode_themes/generate.py. Registry defaults that need HSLA arithmetic (darken, lighten,
less_prominent) are not ported: meeting one is an error that names it, never a silent difference.
"""
import functools
import importlib.util
import json
import math
import sys
import types
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
READER = Path("tools/vscode_themes/generate.py")   # under a root: reads the generated C++, and its make_rgba
TOKENS = Path("tools/design_tokens/tokens.json")   # under a root: unset_colors, the IDs VS Code shows instead
CONTRAST_ROLES = Path("specs/contrast_roles.json") # canonical contrast role table shared with C++ and TS
TYPES = ("Dark", "Light", "HighContrastDark", "HighContrastLight")   # the order of a registry entry's defaults
TRANSPARENT = (0, 0, 0, 0.0)
WHITE, BLACK = (255, 255, 255, 1.0), (0, 0, 0, 1.0)


@dataclass(frozen=True)
class Role:
    candidates: tuple[str, ...]
    papers: tuple[tuple[str, ...], ...]   # each a background stack, top layer first
    minimum: float
    solid: bool = False                   # a translucent candidate may be retried opaque


def _load_roles(path: Path = ROOT / CONTRAST_ROLES) -> dict[str, Role]:
    data = json.loads(path.read_text(encoding="utf-8"))
    return {
        entry["name"]: Role(
            tuple(entry["candidates"]),
            tuple(tuple(stack) for stack in entry["papers"]),
            entry["minimum"],
            solid=entry.get("solid", False),
        )
        for entry in data["roles"]
        if entry["kind"] == "role_on"
    }


ROLES = _load_roles()


@dataclass(frozen=True)
class Pick:
    value: str                                # as the stylesheet writes it: var(--vscode-<id>) or #rrggbbaa
    rgba: tuple[int, int, int, float]
    color_id: str | None                      # None when no candidate cleared and white or black stands in


@functools.cache
def reader(root: Path = ROOT) -> types.ModuleType:
    """tools/vscode_themes/generate.py under root, imported as a module (never run as a script)."""
    spec = importlib.util.spec_from_file_location("vscode_themes_generate", root / READER)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module   # its dataclasses look their module up while the file runs
    spec.loader.exec_module(module)
    return module


@functools.cache
def _load(source: Path, root: Path) -> tuple[dict, dict]:
    generator = reader(root)
    try:
        registry, themes = generator.load_cpp(source)
    except generator.GenerateError as error:
        raise ValueError(str(error)) from error
    return registry, {theme.spec.function: theme for theme in themes}


@functools.cache
def _unset_colors(tokens: Path) -> dict[str, dict]:
    return {entry["id"]: entry for entry in json.loads(tokens.read_text(encoding="utf-8"))["unset_colors"]}


def _half_up(value: float, places: int = 0) -> float:
    """std::round and Math.round for the non-negative values compared here."""
    scale = 10 ** places
    return math.floor(value * scale + 0.5) / scale


class ThemeColors:
    """One theme's colours as append_view_colors reads them, resolved on demand."""

    def __init__(self, registry: dict, theme, unset: dict[str, dict], root: Path = ROOT):
        self.registry, self.theme, self.unset = registry, theme, unset
        self.make_rgba = reader(root).make_rgba   # the Rgba constructor: channels truncated, alpha to 3 places
        self.index = TYPES.index(theme.type)
        self.memo: dict[str, tuple | None] = {}
        self.active: set[str] = set()

    def resolved(self, color_id: str) -> tuple | None:
        """color_theme.cpp resolve_colors: the theme's value, else the registry default, else nothing."""
        if self._defines(color_id):
            return self.theme.colors[color_id][1:]
        if color_id in self.memo:
            return self.memo[color_id]
        if color_id not in self.registry or color_id in self.active:
            return None
        self.active.add(color_id)
        found = self._evaluate(self.registry[color_id][self.index], color_id)
        self.active.discard(color_id)
        self.memo[color_id] = found
        return found

    def _defines(self, color_id: str) -> bool:
        return self.theme.colors.get(color_id) is not None   # a value the reader could not parse is unset

    def _evaluate(self, value: tuple, color_id: str) -> tuple | None:
        make_rgba = self.make_rgba
        kind = value[0]
        if kind == "none":
            return None
        if kind == "literal":
            return value[1:]
        if kind == "reference":
            return self.resolved(value[1])
        if kind in ("transparent", "opacity"):
            found = self._evaluate(value[1], color_id)
            if found is None:
                return None
            return make_rgba(*found[:3], found[3] * value[2] if kind == "transparent" else value[2])[1:]
        if kind == "one_of":
            return next((c for c in (self._evaluate(v, color_id) for v in value[1]) if c is not None), None)
        if kind == "if_defined_then_else":
            return self._evaluate(value[2] if self._defines(value[1]) else value[3], color_id)
        if kind == "opaque":
            ink, paper = self._evaluate(value[1], color_id), self._evaluate(value[2], color_id)
            if ink is None or paper is None or ink[3] == 1 or paper[3] != 1:
                return ink
            return make_rgba(*(p - ink[3] * (p - c) for c, p in zip(ink[:3], paper[:3])), 1)[1:]
        if kind == "mix":
            ink = self._evaluate(value[1], color_id) or TRANSPARENT
            paper = self._evaluate(value[2], color_id) or TRANSPARENT
            t = min(max(0.5 if value[3] is None else value[3], 0), 1)
            return make_rgba(*(a + (b - a) * t for a, b in zip(ink, paper)))[1:]
        fn = self.theme.spec.function if hasattr(self.theme, "spec") else self.theme.function
        raise ValueError(f"{color_id}: its {fn} registry default uses {kind}, "
                         "which contrast_roles.py does not port")

    def shown(self, color_id: str) -> str | None:
        """design_tokens.cpp shown_color: the ID VS Code shows for one the theme leaves unset."""
        entry = self.unset.get(color_id)
        if entry is None:
            return None
        lists = ([entry["high_contrast"]] if self.theme.type.startswith("HighContrast") else []) + [entry["shows"]]
        for candidates in lists:
            for candidate in candidates:
                if self.resolved(candidate) is not None or self.shown(candidate):
                    return candidate
        return None

    def __getitem__(self, color_id: str) -> tuple:
        """append_view_colors' color(): an ID with nothing to show reads as transparent black."""
        found = self.resolved(color_id)
        if found is None and (shown := self.shown(color_id)):
            found = self.resolved(shown)
        if found is None and color_id == "dropdown.listBackground":   # native twin of WEB_COMPAT_COLOR_FALLBACKS
            found = self.resolved("dropdown.background")
        return TRANSPARENT if found is None else found


def over(ink: tuple, paper: tuple) -> tuple:
    """append_view_colors' over: ink composited on an opaque paper, channels truncated."""
    return (*(math.trunc(y - ink[3] * (y - x)) for x, y in zip(ink[:3], paper[:3])), 1.0)


def luminance(color: tuple) -> float:
    """relative_luminance of the integer channels, rounded to 4 places as append_view_colors rounds it."""
    def linear(channel: int) -> float:
        value = channel / 255
        return value / 12.92 if value <= 0.03928 else ((value + 0.055) / 1.055) ** 2.4
    return _half_up(0.2126 * linear(color[0]) + 0.7152 * linear(color[1]) + 0.0722 * linear(color[2]), 4)


def _ratio(ink: tuple, paper: tuple) -> tuple[float, float]:
    a, b = luminance(over(ink, paper)) + 0.05, luminance(paper) + 0.05
    return max(a, b), min(a, b)


def css_color(color: tuple) -> str:
    """color_theme.cpp css_color: #rrggbbaa."""
    return "#" + "".join(f"{min(max(int(_half_up(v)), 0), 255):02x}"
                         for v in (*color[:3], color[3] * 255))


def pick(source: Path, function: str, role_name: str, *, tokens: Path | None = None, root: Path = ROOT) -> Pick:
    """role_on: the first candidate that clears the role's minimum on every paper, else white or black.

    source holds the generated registry and themes; tokens (default: root's) gives unset_colors."""
    role = ROLES.get(role_name)
    if role is None:
        raise ValueError(f"{role_name}: not a contrast role this port knows ({', '.join(ROLES)})")
    registry, themes = _load(source, root)
    if function not in themes and function.endswith("_color_theme"):
        native_json = root / "web/src/theme/themes/native" / f"{function.removesuffix('_color_theme')}.json"
        if native_json.is_file():
            data = json.loads(native_json.read_text(encoding="utf-8"))
            gen = reader(root)
            theme_type = "Dark" if data.get("type") == "dark" else "Light"
            parsed = {cid: gen.parse_hex(hx) for cid, hx in data["colors"].items()}
            theme_obj = types.SimpleNamespace(function=function, label=data["name"], type=theme_type,
                                              colors={k: v for k, v in parsed.items() if v is not None})
            return choose(ThemeColors(registry, theme_obj, _unset_colors(tokens or root / TOKENS), root), role)
    if function not in themes:
        raise ValueError(f"{function}: no such built-in theme in {source}")
    return choose(ThemeColors(registry, themes[function], _unset_colors(tokens or root / TOKENS), root), role)


def paper(colors: ThemeColors, stack: tuple[str, ...]) -> tuple:
    """paper_of: a background stack, top layer first, over the editor over black."""
    surface = over(colors["editor.background"], BLACK)
    for layer in reversed(stack):
        surface = over(colors[layer], surface)
    return surface


def choose(colors: ThemeColors, role: Role) -> Pick:
    """role_on for one theme's colours."""
    surfaces = [paper(colors, stack) for stack in role.papers]

    def clears(ink: tuple) -> bool:
        return all(high >= role.minimum * low for high, low in (_ratio(ink, surface) for surface in surfaces))

    for color_id in role.candidates:
        ink = colors[color_id]
        if ink[3] == 0:
            continue
        if clears(ink):
            return Pick(f"var(--vscode-{color_id.replace('.', '-')})", ink, color_id)
        if role.solid and ink[3] < 1 and clears(opaque := (*ink[:3], 1.0)):
            return Pick(css_color(opaque), opaque, color_id)

    def worst(extreme: tuple) -> float:
        return min(high / low for high, low in (_ratio(extreme, surface) for surface in surfaces))
    extreme = WHITE if worst(WHITE) >= worst(BLACK) else BLACK
    return Pick(css_color(extreme), extreme, None)
