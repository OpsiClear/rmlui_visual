#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/canvas_diagnostics.hpp>
#include <rmlui_visual/gpu_device.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

// The tolerance of the comparison. RmlUi's GL3 renderer draws into a 2-sample framebuffer and DawnBackend into a
// single-sample one, so the pixels that a feathered edge crosses may differ; nothing else may. Over the canvas the
// mean absolute difference of the RGB channels is at most max_mean and at most max_share of the pixels differ by more
// than share_threshold in a channel. Every Text item's rectangle and every pixel more than feather_reach device pixels
// from a feathered edge (a RoundedRect's outline, a Marker, the Bezier) is identical. Within a feathered item's
// reach, the mean signed difference of each channel stays within max_ink, so the two renderers cover the item alike.
inline constexpr double max_mean = 0.5;
inline constexpr double max_share = 0.01;
inline constexpr int share_threshold = 8;
inline constexpr double feather_reach = 2; // device pixels
inline constexpr double max_ink = 1.5;

inline constexpr int frame_width = 900, frame_height = 600;

GpuDevice& gpu() {
    static GpuDevice device;
    return device;
}

enum class Renderer { OpenGl, Dawn };

// A rectangle in framebuffer pixels; a pixel belongs to it when its centre does.
struct Box {
    double left = 0, top = 0, right = 0, bottom = 0;

    bool holds(int x, int y) const {
        return x + 0.5 >= left && x + 0.5 < right && y + 0.5 >= top && y + 0.5 < bottom;
    }
    Box grown(double by) const { return {left - by, top - by, right + by, bottom + by}; }
};

// What one renderer drew of the diagnostics, with the regions the comparison treats apart.
struct Picture {
    std::vector<std::uint8_t> pixels;
    std::vector<Box> text, clips, feathered;
    double corner = 0;
    std::vector<std::string> log, device_errors;
    std::size_t text_sizes = 0;
};

// Changes the scene or the renderer's theme before the frames, as a fault the comparison must see.
using Setup = std::function<void(CanvasHarness&, Canvas&)>;

std::optional<Box> pixel_box(const Canvas& canvas, const std::string& id, float ratio) {
    const auto box = canvas.item_bounds(id);
    if (!box) return {};
    const Box out{box->x * ratio, box->y * ratio, (box->x + box->width) * ratio, (box->y + box->height) * ratio};
    if (out.right <= 0 || out.bottom <= 0 || out.left >= frame_width || out.top >= frame_height) return {};
    return out;
}

// The diagnostics with 1,000 clips at 4 dp per frame, two clips selected, filling the frame, drawn three times.
Picture draw(Renderer renderer, float ratio, const Setup& setup = {}) {
    auto h = renderer == Renderer::OpenGl ? std::make_unique<CanvasHarness>(ratio, frame_width, frame_height)
        : std::make_unique<CanvasHarness>(ratio, frame_width, frame_height, gpu());
    Picture out;
    {
        auto& body = h->body();
        body.SetProperty("display", "block");
        body.SetProperty("width", "100%");
        body.SetProperty("height", "100%");
        body.SetProperty("background-color", "var(--vscode-editor-background)");
        Canvas canvas(body, "diagnostics");
        canvas.element()->SetProperty("width", "100%");
        canvas.element()->SetProperty("height", "100%");
        show_canvas_diagnostics(canvas);
        canvas.set_view({{0, 0}, 4, 1});
        // Both selected fills and the playhead are translucent in Dark 2026.
        canvas.set_selection({"clip.41", "clip.85"});
        if (setup) setup(*h, canvas);
        for (int k = 0; k < 3; ++k) {
            h->frame();
            if (renderer != Renderer::Dawn) continue;
            for (auto& error : gpu().take_errors()) out.device_errors.push_back(std::move(error));
        }
        out.pixels = h->pixels();
        out.text_sizes = canvas.stats().text_sizes;
        out.corner = 4.0 * ratio;
        for (std::size_t n = 0; n < 1000; ++n) {
            const auto name = std::to_string(n);
            if (const auto box = pixel_box(canvas, "label." + name, ratio)) out.text.push_back(*box);
            if (const auto box = pixel_box(canvas, "clip." + name, ratio)) out.clips.push_back(*box);
            for (const auto* key : {".0", ".1"})
                if (const auto box = pixel_box(canvas, "key." + name + key, ratio)) out.feathered.push_back(*box);
        }
        for (int c = 0; c < 40; ++c)
            if (const auto box = pixel_box(canvas, "ruler.label." + std::to_string(c), ratio)) out.text.push_back(*box);
        if (const auto box = pixel_box(canvas, "link", ratio)) out.feathered.push_back(*box);
    }
    h->close();
    out.log = h->log;
    return out;
}

// Calls visit(x, y, index) for each frame pixel the box holds, index counting pixels from the top-left.
template <typename Visit>
void each_pixel(const Box& box, Visit visit) {
    const int x0 = std::max(0, static_cast<int>(std::floor(box.left)));
    const int y0 = std::max(0, static_cast<int>(std::floor(box.top)));
    const int x1 = std::min(frame_width, static_cast<int>(std::ceil(box.right)));
    const int y1 = std::min(frame_height, static_cast<int>(std::ceil(box.bottom)));
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (box.holds(x, y)) visit(x, y, static_cast<std::size_t>(y) * frame_width + x);
}

// Whether a pixel lies within feather_reach of a feathered edge of the picture.
std::vector<bool> feather_mask(const Picture& picture) {
    std::vector<bool> mask(static_cast<std::size_t>(frame_width) * frame_height);
    for (const auto& box : picture.feathered)
        each_pixel(box.grown(feather_reach), [&](int, int, std::size_t p) { mask[p] = true; });
    // A clip's outline: its edges and its rounded corners.
    for (const auto& clip : picture.clips) {
        const auto inner = clip.grown(-feather_reach);
        const double reach = picture.corner + feather_reach;
        each_pixel(clip.grown(feather_reach), [&](int x, int y, std::size_t p) {
            const double cx = x + 0.5, cy = y + 0.5;
            const bool corner = (cx < inner.left + reach || cx >= inner.right - reach) &&
                (cy < inner.top + reach || cy >= inner.bottom - reach);
            if (!inner.holds(x, y) || corner) mask[p] = true;
        });
    }
    return mask;
}

struct Comparison {
    double mean = 0, share = 0, worst_ink = 0;
    std::size_t text_differences = 0, sharp_differences = 0;
    // The first rule broken, empty when the pictures are the same within the tolerance.
    std::string failure;
};

// Compares the pictures over the regions of the first, the reference.
Comparison compare(const Picture& gl, const Picture& dawn) {
    Comparison out;
    const auto mask = feather_mask(gl);
    const std::size_t count = static_cast<std::size_t>(frame_width) * frame_height;
    const auto difference = [&](std::size_t pixel, int channel) {
        const auto at = pixel * 4 + static_cast<std::size_t>(channel);
        return int(gl.pixels[at]) - int(dawn.pixels[at]);
    };
    double total = 0;
    std::size_t over = 0;
    for (std::size_t p = 0; p < count; ++p) {
        int worst = 0;
        for (int c = 0; c < 3; ++c) {
            total += std::abs(difference(p, c));
            worst = std::max(worst, std::abs(difference(p, c)));
        }
        if (worst > share_threshold) ++over;
        if (worst > 0 && !mask[p]) ++out.sharp_differences;
    }
    out.mean = total / (3.0 * count);
    out.share = static_cast<double>(over) / count;
    for (const auto& box : gl.text)
        each_pixel(box, [&](int, int, std::size_t p) {
            if (difference(p, 0) || difference(p, 1) || difference(p, 2) || difference(p, 3)) ++out.text_differences;
        });
    for (const auto& item : gl.feathered) {
        std::array<double, 3> sum{};
        double pixels = 0;
        each_pixel(item.grown(feather_reach), [&](int, int, std::size_t p) {
            for (int c = 0; c < 3; ++c) sum[c] += difference(p, c);
            ++pixels;
        });
        for (const double channel : sum)
            out.worst_ink = std::max(out.worst_ink, std::abs(channel) / std::max(pixels, 1.0));
    }
    if (out.text_differences > 0) out.failure = "a Text item's rectangle differs";
    else if (out.sharp_differences > 0) out.failure = "a pixel away from every feathered edge differs";
    else if (out.worst_ink > max_ink) out.failure = "a feathered item's coverage differs";
    else if (out.mean > max_mean) out.failure = "the mean channel difference is over the limit";
    else if (out.share > max_share) out.failure = "too many pixels differ by more than the threshold";
    return out;
}

void print(const char* what, const Comparison& result) {
    std::printf("canvas_backends: %s: mean %.4f, share over %d %.5f, worst ink %.4f, sharp %zu, text %zu%s%s\n", what,
        result.mean, share_threshold, result.share, result.worst_ink, result.sharp_differences, result.text_differences,
        result.failure.empty() ? "" : ": ", result.failure.c_str());
}

bool same_boxes(const std::vector<Box>& a, const std::vector<Box>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Box& x, const Box& y) {
        return x.left == y.left && x.top == y.top && x.right == y.right && x.bottom == y.bottom;
    });
}

void check_clean(const Picture& picture, const char* renderer) {
    if (!picture.log.empty())
        throw std::runtime_error(std::string(renderer) + " logged a message: " + picture.log.front());
    if (!picture.device_errors.empty()) throw std::runtime_error("Device error: " + picture.device_errors.front());
}

void same_picture_on_both_renderers() {
    for (const float ratio : {1.f, 2.f}) {
        const auto gl = draw(Renderer::OpenGl, ratio);
        const auto dawn = draw(Renderer::Dawn, ratio);
        check_clean(gl, "OpenGL");
        check_clean(dawn, "Dawn");
        check(gl.text_sizes == 1 && dawn.text_sizes == 1, "the scene did not draw its one text size");
        check(gl.text.size() > 20 && gl.clips.size() > 30 && gl.feathered.size() > 60,
            "the view does not show the scene's labels, clips and keys");
        check(same_boxes(gl.text, dawn.text) && same_boxes(gl.clips, dawn.clips) &&
            same_boxes(gl.feathered, dawn.feathered), "the renderers laid the scene out differently");
        const auto result = compare(gl, dawn);
        print(ratio == 1 ? "ratio 1" : "ratio 2", result);
        check(result.failure.empty(), "OpenGL and Dawn drew different pictures");
    }
}

// Each fault, on Dawn alone, must break a rule of the comparison, which reads the regions from the OpenGL picture.
void comparison_catches_real_differences() {
    const auto gl = draw(Renderer::OpenGl, 1);
    const auto expect_failure = [&](const char* what, const Picture& dawn) {
        const auto result = compare(gl, dawn);
        print(what, result);
        if (result.failure.empty()) throw std::runtime_error(std::string("The comparison missed ") + what);
    };
    const auto shifted = [](std::string_view id, int dr) {
        return [id = std::string(id), dr](CanvasHarness& h, Canvas&) {
            auto color = *h.workbench().theme_color(id);
            color.r = std::min(255.0, color.r + dr);
            h.workbench().set_color_customizations({{id, color}});
        };
    };
    expect_failure("a wrong color on one renderer", draw(Renderer::Dawn, 1, shifted("charts.blue", 2)));

    // A tile drawn one pixel to the right: the canvas's first tile, 512 px square, moved within the frame.
    auto offset = draw(Renderer::Dawn, 1);
    const auto tile = static_cast<int>(canvas_tile_px);
    for (int y = 0; y < tile; ++y)
        for (int x = tile - 1; x > 0; --x)
            for (int c = 0; c < 4; ++c)
                offset.pixels[(static_cast<std::size_t>(y) * frame_width + x) * 4 + c] =
                    offset.pixels[(static_cast<std::size_t>(y) * frame_width + x - 1) * 4 + c];
    expect_failure("a tile offset by one pixel", offset);

    for (const auto* layer : {"ruler", "clips", "keys", "links", "playhead"})
        expect_failure((std::string("a missing layer: ") + layer).c_str(), draw(Renderer::Dawn, 1,
            [layer](CanvasHarness&, Canvas& canvas) { canvas.remove_layer(layer); }));

    // A renderer that premultiplies a premultiplied color again draws a translucent fill c with alpha a as c * a * a:
    // what the correct pipeline draws for the color c * a at alpha a.
    expect_failure("premultiplication applied twice", draw(Renderer::Dawn, 1, [](CanvasHarness& h, Canvas&) {
        ColorCustomizations twice;
        for (const auto* id : {"focusBorder", "list.activeSelectionBackground"}) {
            auto color = *h.workbench().theme_color(id);
            check(color.a < 1, "a color the fault needs is not translucent");
            color.r *= color.a;
            color.g *= color.a;
            color.b *= color.a;
            twice[id] = color;
        }
        h.workbench().set_color_customizations(std::move(twice));
    }));
}

std::size_t vertex_warnings(const std::vector<std::string>& log) {
    return static_cast<std::size_t>(std::count_if(log.begin(), log.end(), [](const std::string& message) {
        return message.find("Canvas tile exceeds the vertex limit") != std::string::npos;
    }));
}

// Layers dense enough to pass the vertex cap draw what fits on Dawn, count the rest, warn once each and never reach
// the device's buffer limit.
void dense_layers_on_dawn() {
    CanvasHarness h(1, 640, 400, gpu());
    {
        Canvas canvas(h.body(), "dense");
        canvas.element()->SetProperty("width", "640px");
        canvas.element()->SetProperty("height", "400px");
        const auto frame = [&](const char* step) {
            h.frame();
            const auto errors = gpu().take_errors();
            if (!errors.empty()) throw std::runtime_error(std::string(step) + ": device error: " + errors.front());
        };
        std::vector<CanvasItem> shapes, text;
        for (int i = 0; i < 20000; ++i) {
            CanvasItem shape;
            shape.id = "r" + std::to_string(i);
            shape.shape = CanvasShape::RoundedRect;
            shape.points = {{20, 20}, {120, 80}};
            shape.style.fill = "charts.blue";
            shape.radius_dp = 12;
            shapes.push_back(std::move(shape));
            CanvasItem run;
            run.id = "t" + std::to_string(i);
            run.shape = CanvasShape::Text;
            run.points = {{20, 120}, {320, 140}};
            run.style.fill = "editor.foreground";
            run.text = "WWWWWWWWWWWWWWWW";
            run.size_dp = 12;
            text.push_back(std::move(run));
        }
        canvas.set_layer("shapes", 0, std::make_shared<const std::vector<CanvasItem>>(std::move(shapes)));
        frame("the dense shape layer");
        auto stats = canvas.stats();
        check(stats.dropped_items > 0 && stats.vertices_built <= canvas_max_mesh_vertices,
            "the dense shape layer did not stop at the vertex cap");
        check(h.log.size() == 1 && vertex_warnings(h.log) == 1, "the dense shape layer did not warn exactly once");
        check(h.pixel(70, 50)[2] == h.theme_color("charts.blue")[2], "the dense shape layer drew nothing on Dawn");
        canvas.set_layer("text", 1, std::make_shared<const std::vector<CanvasItem>>(std::move(text)));
        frame("the dense text layer");
        stats = canvas.stats();
        check(stats.dropped_items > 0 && h.log.size() == 2 && vertex_warnings(h.log) == 2,
            "the dense text layer did not stop at the vertex cap with its one warning");
        frame("a retained frame");
        check(canvas.stats().tiles_built == 0 && h.log.size() == 2, "a retained dense frame rebuilt or warned again");
    }
    h.close();
    check(h.log.size() == 2, "RmlUi logged a message past the vertex warnings");
}

}

int main() {
    try {
        gpu();
    } catch (const GpuUnavailable& error) {
        std::cout << "canvas_backends_test: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << "canvas_backends_test: " << error.what() << '\n';
        return 1;
    }
    return run_cases("canvas_backends_test.cpp", {
        {"same_picture_on_both_renderers", same_picture_on_both_renderers},
        {"comparison_catches_real_differences", comparison_catches_real_differences},
        {"dense_layers_on_dawn", dense_layers_on_dawn},
    });
}
