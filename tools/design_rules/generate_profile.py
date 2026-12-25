# /// script
# requires-python = ">=3.10"
# dependencies = ["pyyaml==6.0.5", "fonttools==4.69.1", "brotli==1.2.1"]
# ///
"""Read the numbers the design-rules gate needs from the repo's sources of truth.

pyyaml is pinned because --check compares emitted text.
"""
import argparse
import math
import re
import sys
from collections.abc import Callable
from pathlib import Path

import yaml
from fontTools.pens.boundsPen import BoundsPen
from fontTools.ttLib import TTFont

import contrast_roles
import token_values

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
TOKENS = ROOT / "tools/design_tokens/tokens.json"
MODEL_SRC = ROOT / "core/model/src"   # the generated VS Code registry and built-in themes
THEMES = MODEL_SRC / "vscode_builtin_themes.cpp"
NODE_GRAPH = ROOT / "core/node_graph/src/node_graph_renderer.cpp"
INPUTS = HERE / "profile_inputs.yaml"
OUTPUT = HERE / "rmlui_visual.yaml"

DOTLESS_I = 0x0131


class ProfileError(ValueError):
    pass


def font_metrics(path: Path) -> dict[str, float]:
    with TTFont(path) as font:
        upem = font["head"].unitsPerEm
        glyph = font.getBestCmap().get(DOTLESS_I)
        if glyph is None:
            raise ProfileError(f"{path.name}: U+0131 is not mapped, cannot measure stem")
        pen = BoundsPen(font.getGlyphSet())
        font.getGlyphSet()[glyph].draw(pen)
        x_min, _, x_max, _ = pen.bounds
        os2, hhea = font["OS/2"], font["hhea"]
        raw = {"x_height": os2.sxHeight, "cap_height": os2.sCapHeight,
               "ascent": hhea.ascent, "descent": -hhea.descent, "stem": x_max - x_min}
        return {key: round(value / upem, 3) for key, value in raw.items()}


def theme_colors(path: Path, function: str) -> dict[str, str]:
    text = path.read_text(encoding="utf-8")
    if function.endswith("_color_theme"):
        native_path = path.with_name("native_builtin_themes.cpp")
        if native_path.is_file():
            text = native_path.read_text(encoding="utf-8")
    start = re.search(rf"ColorTheme[&]?\s+{re.escape(function)}\(\) \{{", text)
    if not start:
        raise ProfileError(f"{function}: no such theme function in {path.name}")
    end = text.find("});", start.end())
    span = text[start.end():end if end >= 0 else len(text)]
    return dict(re.findall(r'\{"([^"]+)",\s*"(#[0-9a-fA-F]+)"\}', span))


def _design_scale_slots(root: Path) -> list[int | float]:
    header = (root / "core/model/include/rmlui_visual/design_scale.hpp").read_text(encoding="utf-8")
    found = re.search(r"slots\s*=\s*\{([^}]*)\}", header)
    if not found:
        raise ProfileError("slots = {...} not found in design_scale.hpp")
    numbers = [float(v.strip().rstrip("f")) for v in found.group(1).split(",") if v.strip()]
    return [int(n) if n.is_integer() else n for n in numbers]


def node_graph_constants(path: Path, root: Path = ROOT) -> dict:
    text = path.read_text(encoding="utf-8")
    z_order = {name: int(z) for name, z in re.findall(r'set_layer\(\s*"(\w+)"\s*,\s*(-?\d+)', text)}
    if not z_order:
        raise ProfileError(f"set_layer calls not found in {path.name}")
    minimap = re.search(r"show_minimap\s*&&\s*scene\.nodes\.size\(\)\s*>=\s*(\d+)u?\b", text)
    if not minimap:
        raise ProfileError(f"the minimap threshold (show_minimap && scene.nodes.size() >= N) not found in {path.name}")
    slots = _design_scale_slots(root)
    return {"slots": slots,
            "alt_slots": slots,
            "z_order": z_order, "minimap_min_nodes": int(minimap.group(1))}


_CANONICAL_LAYERS = ("grid", "groups", "guides", "edges", "nodes", "nodes_active", "decorations")


def back_to_front(z_order: dict[str, int]) -> list[str]:
    layers = sorted(z_order, key=z_order.get)
    tied = [name for name in layers if list(z_order.values()).count(z_order[name]) > 1]
    if tied:
        raise ProfileError(f"layers {', '.join(tied)} share a z value, so their order is not defined")
    # Sub-layers introduced for lane routing and active edge emphasis must sit strictly within the edges band.
    if "edge_lanes" in z_order and not (z_order["guides"] < z_order["edge_lanes"] < z_order["edges"]):
        raise ProfileError("edge_lanes must sit between guides and edges")
    if "edges_active" in z_order and not (z_order["edges"] < z_order["edges_active"] < z_order["nodes"]):
        raise ProfileError("edges_active must sit between edges and nodes")
    return [name for name in layers if name in _CANONICAL_LAYERS]


_HEX = re.compile(r"#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?")


def _theme_value(colors: dict[str, str], color_id: str) -> str:
    value = colors.get(color_id)
    if value is None:
        raise ProfileError(f"{color_id}: no such theme colour")
    if not _HEX.fullmatch(value):
        raise ProfileError(f"{color_id}: {value} is not a #rrggbb or #rrggbbaa colour")
    return value.lower()


def _opaque(colors: dict[str, str], color_id: str) -> str:
    value = _theme_value(colors, color_id)
    if len(value) != 7:
        raise ProfileError(f"{color_id}: {value} is not an opaque #rrggbb colour")
    return value


def _role(source: Path, function: str, name: str, tokens: Path, root: Path) -> str:
    chosen = contrast_roles.pick(source, function, name, tokens=tokens, root=root)
    if chosen.rgba[3] != 1:
        raise ProfileError(f"{function}: {name} resolves to {chosen.color_id} "
                           f"{contrast_roles.css_color(chosen.rgba)}, which is translucent; "
                           "the profile takes one opaque colour")
    return contrast_roles.css_color(chosen.rgba)[:7]


def _color(colors: dict[str, str], spec: str | dict, role: Callable[[str], str]) -> str:
    """A theme colour ID, a translucent one composited over a surface as painted, or what a contrast role picks."""
    if isinstance(spec, str):
        return _opaque(colors, spec)
    if isinstance(spec, dict) and set(spec) == {"id", "over"}:
        ink, paper = _theme_value(colors, spec["id"]), _opaque(colors, spec["over"])
        alpha = int(ink[7:] or "ff", 16) / 255
        channels = (math.floor(alpha * int(ink[i:i + 2], 16) + (1 - alpha) * int(paper[i:i + 2], 16) + 0.5)
                    for i in (1, 3, 5))
        return "#" + "".join(f"{c:02x}" for c in channels)
    if isinstance(spec, dict) and set(spec) == {"role"}:
        return role(spec["role"])
    raise ProfileError(f"{spec}: a colour is a theme colour ID, {{id, over: <ID>}} or {{role: <contrast role>}}")


def _theme(spec: dict, source: Path, tokens: Path, root: Path) -> dict:
    function = spec["function"]
    colors = theme_colors(source / THEMES.name, function)
    role = lambda name: _role(source, function, name, tokens, root)
    return {**{key: _color(colors, spec[key], role) for key in ("ink", "border", "focus")},
            "surfaces": {name: _color(colors, value, role) for name, value in spec["surfaces"].items()}}


def _face(inputs: dict, name: str, root: Path) -> dict:
    face = inputs["faces"].get(name)
    if face is None:
        raise ProfileError(f"{name}: face is not listed under faces")
    return font_metrics(root / face["file"])


def build_profile(inputs: dict, root: Path = ROOT, tokens_path: Path | None = None,
                  themes_dir: Path | None = None) -> dict:
    tokens_path = tokens_path or root / TOKENS.relative_to(ROOT)
    tokens = token_values.read_tokens(tokens_path)
    dp = lambda name: token_values.token_dp(tokens, name)
    sans = inputs["fonts"]["sans"]
    metrics = _face(inputs, sans["metrics_face"], root)
    graph = node_graph_constants(root / NODE_GRAPH.relative_to(ROOT), root)
    roles = {}
    for role, spec in inputs["type_roles"].items():
        entry = {"size": dp(spec["token"]), "weight": spec["weight"]}
        if "case" in spec:
            entry["case"] = spec["case"]
        roles[role] = {**entry, "token": spec["token"]}
    source = themes_dir or root / MODEL_SRC.relative_to(ROOT)
    themes = {name: _theme(spec, source, tokens_path, root) for name, spec in inputs["color"].items()}
    pointer = inputs["targets"]["pointer"]
    for face in inputs["faces"].values():
        dp(face["min_size"])   # the profile keeps the name; the gate resolves it and must not meet an unknown token
    return {
        "name": inputs["name"], "viewing": inputs["viewing"], "display": inputs["display"], "grid": inputs["grid"],
        "fonts": {"sans": {**{k: metrics[k] for k in ("x_height", "cap_height", "ascent", "descent")},
                           "stem": {weight: _face(inputs, face, root)["stem"]
                                    for weight, face in sans["stem_faces"].items()}},
                  "mono": inputs["fonts"]["mono"]},
        "type_roles": roles,
        "spacing": {"scale": {t: dp(t) for t in inputs["spacing"]["scale"]},
                    **{key: [dp(t) for t in inputs["spacing"][key]] for key in ("outer_gap", "inner_pad")}},
        "shape": {key: {t: dp(t) for t in inputs["shape"][key]} for key in ("radius", "stroke")},
        "motion": inputs["motion"],
        "targets": {"pointer_min": min(dp(t) for t in pointer), "touch_min": dp(inputs["targets"]["touch"])},
        "color": themes,
        "depth": {"z_order": back_to_front(graph["z_order"])},
        "card": {"anatomy": {card: [dp(t) for t in parts] for card, parts in inputs["card"]["anatomy"].items()}},
        # the rules take one slot scale; the bold scale goes under product, where check.py steps it
        "zoom": {"slots": graph["slots"]},
        "graph": {"minimap_min_nodes": graph["minimap_min_nodes"]}, "shortcuts": inputs["shortcuts"],
        "product": {"pointer_targets": list(pointer),
                    "faces": {name: {"file": face["file"], "stem": _face(inputs, name, root)["stem"],
                                     "min_size": face["min_size"]}
                              for name, face in inputs["faces"].items()},
                    "bold_slots": graph["alt_slots"]},
    }


HEADER = ("# Generated by tools/design_rules/generate_profile.py from profile_inputs.yaml, tokens.json,\n"
          "# vscode_builtin_themes.cpp, vscode_color_registry.cpp, node_graph_renderer.cpp and the shipped font files.\n"
          "# Do not hand-edit.\n")


def render(profile: dict) -> str:
    return HEADER + yaml.safe_dump(profile, sort_keys=False, default_flow_style=None, allow_unicode=True, width=100)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fail when the checked-in profile is stale")
    parser.add_argument("--inputs", type=Path, default=INPUTS)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--tokens", type=Path, default=TOKENS)
    args = parser.parse_args(argv)
    try:
        inputs = yaml.safe_load(args.inputs.read_text(encoding="utf-8"))
        text = render(build_profile(inputs, tokens_path=args.tokens))
        if not args.check:
            args.output.write_text(text, encoding="utf-8", newline="\n")
            return 0
        if text != args.output.read_text(encoding="utf-8"):
            print(f"Generated design-rules profile drifted: {args.output}", file=sys.stderr)
            return 1
        return 0
    except (ValueError, OSError) as error:
        print(f"generate_profile.py: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
