#include <rmlui_visual/canvas_diagnostics.hpp>

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

inline constexpr std::size_t clips_per_row = 40;
inline constexpr double row_top = 32, row_pitch = 34; // dp
// A width so thin that any scale draws it as one device pixel, the narrowest a snapped Rect draws.
inline constexpr double hairline = canvas_min_scale;
inline constexpr double playhead_bottom = 1e6; // dp

CanvasItem item(std::string id, CanvasShape shape, std::vector<CanvasPoint> points, std::string fill) {
    CanvasItem out;
    out.id = std::move(id);
    out.shape = shape;
    out.points = std::move(points);
    out.style.fill = std::move(fill);
    return out;
}

CanvasItem text(std::string id, CanvasPoint a, CanvasPoint b, std::string value, float size_dp) {
    auto out = item(std::move(id), CanvasShape::Text, {a, b}, "editor.foreground");
    out.text = std::move(value);
    out.size_dp = size_dp;
    out.hit_testable = false;
    return out;
}

CanvasItem tick(std::string id, double x, double top, double bottom) {
    auto out = item(std::move(id), CanvasShape::Rect, {{x, top}, {x + hairline, bottom}}, "editorRuler.foreground");
    out.hit_testable = false;
    return out;
}

CanvasLayer layer_of(std::vector<CanvasItem> items) {
    return std::make_shared<const std::vector<CanvasItem>>(std::move(items));
}

}

void show_canvas_diagnostics(Canvas& canvas, const CanvasDiagnostics& diagnostics) {
    const double f = diagnostics.frames_per_clip;
    if (!std::isfinite(f) || !(f > 0)) throw std::invalid_argument("Invalid frames per clip");
    std::vector<CanvasItem> ruler;
    for (std::size_t c = 0; c < clips_per_row; ++c) {
        const auto slot = std::to_string(c);
        const double x = static_cast<double>(c) * f;
        ruler.push_back(tick("ruler.major." + slot, x, 14, 24));
        for (int k = 1; k < 4; ++k)
            ruler.push_back(tick("ruler.minor." + slot + "." + std::to_string(k), x + k * f / 4, 19, 24));
        ruler.push_back(text("ruler.label." + slot, {x + 1, 0}, {x + f / 2, 14},
            std::to_string(static_cast<long long>(std::llround(x))), 11));
    }
    std::vector<CanvasItem> clips, keys, links;
    clips.reserve(2 * diagnostics.clips + 1);
    keys.reserve(2 * diagnostics.clips);
    for (std::size_t n = 0; n < diagnostics.clips; ++n) {
        const auto name = std::to_string(n);
        const double x = static_cast<double>(n % clips_per_row) * f;
        const double top = row_top + row_pitch * static_cast<double>(n / clips_per_row);
        auto clip = item("clip." + name, CanvasShape::RoundedRect, {{x + 1, top}, {x + f - 1, top + 28}},
            "charts.blue");
        clip.radius_dp = 4;
        clip.style.selected_fill = "list.activeSelectionBackground";
        clip.accessible_name = "Clip " + name;
        clips.push_back(std::move(clip));
        clips.push_back(text("label." + name, {x + 2, top + 12}, {x + f - 1, top + 26}, "Clip " + name, 11));
        if (n == 0) {
            auto widget = item("widget", CanvasShape::Rect, {{x + 3 * f / 8, top + 2}, {x + 5 * f / 8, top + 10}}, {});
            widget.widget = true;
            widget.hit_testable = false;
            clips.push_back(std::move(widget));
        }
        for (int k = 0; k < 2; ++k) {
            auto key = item("key." + name + "." + std::to_string(k), CanvasShape::Marker,
                {{x + (k ? 3 * f / 4 : f / 4), top + 6}}, "charts.green");
            key.size_dp = 8;
            keys.push_back(std::move(key));
        }
    }
    if (diagnostics.clips >= 2) {
        const double bottom = row_top + 28;
        auto link = item("link", CanvasShape::Bezier, {{f - 1, bottom}, {f - 0.5, bottom + 4}, {f + 0.5, bottom + 4},
            {f + 1, bottom}}, {});
        link.style.stroke = "charts.purple";
        link.style.stroke_dp = 1.5f;
        links.push_back(std::move(link));
    }
    canvas.set_layer("ruler", 0, layer_of(std::move(ruler)));
    canvas.set_layer("clips", 1, layer_of(std::move(clips)));
    canvas.set_layer("keys", 2, layer_of(std::move(keys)));
    canvas.set_layer("links", 3, layer_of(std::move(links)));
    set_diagnostic_playhead(canvas, 2.5 * f);
}

void set_diagnostic_playhead(Canvas& canvas, double frame) {
    if (!std::isfinite(frame)) throw std::invalid_argument("Invalid playhead frame");
    auto playhead = item("playhead", CanvasShape::Rect, {{frame, 0}, {frame + hairline, playhead_bottom}},
        "focusBorder");
    playhead.hit_testable = false;
    canvas.set_layer("playhead", 4, layer_of({std::move(playhead)}));
}

}
