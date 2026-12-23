"""Vector outlines for the workbench's small, pixel-aligned controls."""
import json
import math
from pathlib import Path

from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont

ROOT = Path(__file__).resolve().parents[2]
# Keep the subset's artwork for controls that don't need a small-size master.
SYMBOLS = (
    "brush", "check_circle", "chevron_left", "chevron_right", "content_copy", "content_paste", "crop_square",
    "deployed_code", "description", "deselect", "dock_to_bottom", "dock_to_left", "dock_to_right", "download", "error",
    "expand_less",
    "expand_more", "filter_list", "folder_open", "history", "info", "layers", "link", "lock", "minimize", "note_add",
    "notifications", "palette", "pause", "play_arrow", "radio_button_unchecked", "repeat", "school", "select_all",
    "settings", "skip_next", "skip_previous", "splitscreen", "stop", "straighten", "tune", "upload", "view_in_ar",
    "visibility", "visibility_off", "warning",
)


class OutlinePen(BasePen):
    def __init__(self, glyphs):
        super().__init__(glyphs)
        self.contours = []

    def _moveTo(self, point):
        self.contours.append([point])

    def _lineTo(self, point):
        self.contours[-1].append(point)

    def _qCurveToOne(self, control, end):
        start = self.contours[-1][-1]
        # Subdivide until a chord misses the outline by at most one font unit.
        bend = math.hypot(*(a - 2 * b + c for a, b, c in zip(start, control, end)))
        steps = max(1, math.ceil(math.sqrt(bend / 4)))
        for i in range(1, steps + 1):
            t = i / steps
            self._lineTo(tuple((1 - t)**2 * a + 2 * t * (1 - t) * b + t**2 * c
                               for a, b, c in zip(start, control, end)))


# Two units on the 32-unit grid give a full pixel at 16px. Offset the
# whole polyline so diagonals and their joins have the same weight as stems.
def stroke(points, closed=False, width=2):
    normals = []
    for (x, y), (u, v) in zip(points, points[1:] + (points[:1] if closed else [])):
        length = math.hypot(u - x, v - y)
        normals.append(((y - v) / length, (u - x) / length))
    if not closed:
        normals.append(normals[-1])
    left, right = [], []
    for i, (x, y) in enumerate(points):
        a, b = normals[i - 1] if closed or i else normals[0]
        c, d = normals[i]
        distance = width / 2 / (1 + a * c + b * d)
        dx, dy = (a + c) * distance, (b + d) * distance
        left.append((x + dx, y + dy))
        right.append((x - dx, y - dy))
    left.reverse()
    return [right, left] if closed else [right + left]


def arc(x, y, rx, ry, start=0, end=math.tau):
    # Keep the chord error below one unit on the output grid. Full circles
    # include all four extrema, even the small dots on a polyline.
    steps = 4 * math.ceil((end - start) * math.sqrt(max(rx, ry)) / 2)
    return [(x + rx * math.cos(t), y + ry * math.sin(t))
            for i in range(steps + 1) for t in (start + i * (end - start) / steps,)]


def ring(rx, ry, x=16, y=16):
    return [arc(x, y, rx + 1, ry + 1), arc(x, y, rx - 1, ry - 1)[::-1]]


def box(x, y, w, h):
    return [(x - w, y - h), (x + w, y - h), (x + w, y + h), (x - w, y + h)]


def frame(x, y, w, h):
    return [box(x, y, w, h), box(x, y, w - 2, h - 2)[::-1]]


def drawing_paths():
    line = [(5, 24), (11.5, 11.5), (19.5, 18.5), (27, 7)]
    return {
        "draw_select": stroke([(8, 5), (8, 24), (13.4, 18.9), (18, 27.5), (22.6, 25.2),
                               (17.8, 16.8), (25.1, 16.8)], closed=True),
        "draw_rect": frame(16, 16, 12, 8),
        "draw_ellipse": ring(11.5, 8),
        "draw_polygon": stroke([(16, 5), (27, 13), (23, 26), (9, 26), (5, 13)], closed=True),
        "draw_polyline": stroke(line) + [arc(x, y, 2.25, 2.25) for x, y in line],
        "draw_points": [box(x, y, w, h) for x, y in [(9, 9), (23, 13), (13, 23)]
                        for w, h in [(4, 1), (1, 4)]],
        "draw_vertices": frame(16, 16, 10, 10) + [box(x, y, 2.5, 2.5) for x, y in box(16, 16, 9, 9)],
        "draw_hole": ring(11, 11) + ring(5, 5),
    }


def control_paths():
    up = stroke([(7.5, 16), (16, 7.5), (24.5, 16)], width=2.25) + [box(16, 17, 1.125, 9)]
    # Run the arc's tangent into the corner, leaving both arms of the
    # arrowhead open and a clear gap above the tail even at 16px.
    turn = arc(15.5, 16, 10.75, 10.75, math.radians(24), math.radians(320)) + [(27, 13)]
    refresh = stroke(turn, width=2.25) + stroke([(27, 5), (27, 13), (19, 13)], width=2.25)
    undo = (stroke([(11.5, 5.5), (5.5, 11.5), (11.5, 17.5)]) +
            stroke([(6, 11.5)] + arc(20, 18, 6.5, 6.5, -math.pi / 2, math.pi / 2) + [(9, 24.5)]))
    corners = []
    for i in (-1, 1):
        for j in (-1, 1):
            corners += stroke([(16 + i * 11, 16 + j * 4), (16 + i * 11, 16 + j * 9),
                               (16 + i * 5, 16 + j * 9)])
    # The 28-unit tool tile has four-unit corners. Both renderers sample the
    # same silhouette instead of rounding a native border and a CSS box.
    radius = 32 * 4 / 28
    tile = [point for i, (x, y) in enumerate(box(16, 16, 16 - radius, 16 - radius))
            for point in arc(x, y, radius, radius, (i + 2) * math.pi / 2, (i + 3) * math.pi / 2)]
    return {
        "account_tree": (frame(8, 9, 4, 5) + frame(24, 9, 4, 5) + frame(24, 23, 4, 5) +
                         [box(16, 9, 5, 1), box(15, 16, 1, 7), box(18, 23, 3, 1)]),
        "add": [box(16, 16, 9, 1.125), box(16, 16, 1.125, 9)],
        "arrow_back": [[(y, x) for x, y in contour] for contour in up],
        "arrow_downward": [[(x, 32 - y) for x, y in contour] for contour in up],
        "arrow_forward": [[(32 - y, x) for x, y in contour] for contour in up],
        "arrow_upward": up,
        "check": stroke([(5, 16), (12, 23), (27, 8)], width=2.25),
        "close": stroke([(8, 8), (24, 24)], width=2.125) + stroke([(8, 24), (24, 8)], width=2.125),
        "delete": (stroke([(9, 9), (9, 25.5), (10.5, 27), (21.5, 27), (23, 25.5), (23, 9)]) +
                   stroke([(13, 9), (13, 5), (19, 5), (19, 9)]) +
                   [box(16, 9, 11, 1), box(13, 18, 1, 5), box(19, 18, 1, 5)]),
        "diamond": stroke([(16, 6), (26, 16), (16, 26), (6, 16)], closed=True, width=2.75),
        "edit": (stroke([(6, 22), (22, 6), (26, 10), (10, 26), (5, 27)], closed=True) +
                 stroke([(18, 10), (22, 14)])),
        "filter_none": frame(19, 13, 9, 9) + stroke([(5, 10), (5, 27), (22, 27)]),
        "fit_screen": corners + frame(16, 16, 8, 5),
        "folder_copy": (stroke([(9, 5), (15, 5), (18, 8), (27, 8), (27, 21), (9, 21)], closed=True) +
                        stroke([(5, 10), (5, 26), (24, 26)])),
        "image": frame(16, 16, 12, 12) + [arc(11, 11, 2, 2), [(8, 23), (13, 17), (16, 20), (21, 13), (24, 23)]],
        "menu": [box(16, y, 11, 1) for y in (9, 16, 23)],
        "more_horiz": [arc(x, 16, 2, 2) for x in (8, 16, 24)],
        "more_vert": [arc(16, y, 2, 2) for y in (8, 16, 24)],
        "polyline": (frame(8, 17, 4, 4) + frame(19, 8, 4, 4) + frame(24, 24, 4, 4) +
                     stroke([(11, 15), (16, 10)]) + stroke([(11, 18), (21, 23)])),
        "redo": [[(32 - x, y) for x, y in contour] for contour in undo],
        "refresh": refresh,
        "remove": [box(16, 16, 9, 1.125)],
        "restart_alt": [[(32 - x, y) for x, y in contour] for contour in refresh],
        "save": (stroke([(7, 7), (20, 7), (25, 12), (25, 25), (7, 25)], closed=True) +
                 stroke([(11, 7), (11, 13), (17, 13), (17, 7)]) +
                 stroke([(11, 25), (11, 19), (21, 19), (21, 25)])),
        "search": ring(7, 7, 13, 13) + stroke([(18, 18), (27.25, 27.25)], width=2.125),
        "shape_line": (ring(4, 4, 9, 9) + frame(23, 23, 5, 5) + stroke([(9, 23), (23, 9)]) +
                       [arc(9, 23, 3, 3), arc(23, 9, 3, 3)]),
        "toolbar_selection": [tile],
        "undo": undo,
        "view_sidebar": frame(16, 16, 12, 10) + [box(21, 16, 1, 9), box(24, 13, 3, 1), box(24, 19, 3, 1)],
    }


def quantize(contours, scale):
    result = []
    for contour in contours:
        points = [(round(x * scale), round(y * scale)) for x, y in contour]
        # The static subset retains collapsed contours from the variable font.
        if not sum(x * points[i-1][1] - y * points[i-1][0] for i, (x, y) in enumerate(points)):
            continue
        result.append([v for i, p in enumerate(points) if p != points[i-1] for v in p])
    return result


def generate_paths(font_path, codepoints, check):
    # Both backends scan the same integer contours on a 1024-unit em square.
    paths = {name: quantize(contours, 32) for name, contours in (drawing_paths() | control_paths()).items()}
    with TTFont(font_path, recalcTimestamp=False) as font:
        glyphs = font.getGlyphSet()
        cmap = font.getBestCmap()
        em = font["head"].unitsPerEm
        for name in SYMBOLS:
            pen = OutlinePen(glyphs)
            glyphs[cmap[codepoints[name]]].draw(pen)
            paths[name] = quantize(([(x, em - y) for x, y in contour] for contour in pen.contours), 1024 / em)
    cpp = ["// Generated by tools/material_symbols/subset.py. Do not edit.",
           "// Material Symbols: third_party/material-symbols/LICENSE (Apache-2.0)."]
    web = []
    for name, contours in sorted(paths.items()):
        data = json.dumps(contours, separators=(",", ":"))
        cpp.append(f'    {{"{name}", ' + data.replace("[", "{").replace("]", "}") + "},")
        web.append(f'  "{name}": {data}')
    for target, source in [(ROOT / "core/workbench/src/symbol_paths.inc", "\n".join(cpp) + "\n"),
                           (ROOT / "web/src/icons/symbolPaths.generated.json", "{\n" + ",\n".join(web) + "\n}\n")]:
        data = source.encode()
        if target.exists() and target.read_bytes() == data:
            continue
        if check:
            raise SystemExit(f"{target}: stale or missing; run subset.py --web-only")
        target.write_bytes(data)
