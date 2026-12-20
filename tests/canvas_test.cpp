#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/canvas_diagnostics.hpp>
#include <rmlui_visual/canvas_navigation.hpp>

#include "canvas_harness.hpp"
#include "canvas_scene.hpp"
#include "canvas_text.hpp"
#include "canvas_theme.hpp"
#include "check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-9 * std::max(1.0, std::abs(a)); }

bool same(const CanvasView& a, const CanvasView& b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.scale_x == b.scale_x && a.scale_y == b.scale_y;
}

void view_round_trips() {
    CanvasView view{{100, -20}, 2.5, 40};
    for (const CanvasPoint p : {CanvasPoint{0, 0}, CanvasPoint{1e7, 3}, CanvasPoint{-12.25, 0.5}}) {
        const auto back = view.to_content(view.to_view(p));
        check(near(back.x, p.x) && near(back.y, p.y), "to_content did not invert to_view");
    }
}

void zoom_keeps_the_anchor_and_y() {
    CanvasView view{{10, 5}, 1, 30};
    const auto anchor = view.to_content({300, 0});
    view.zoom_x_at(300, 1.7);
    check(near(view.to_content({300, 0}).x, anchor.x), "zoom_x_at moved the content under the pointer");
    check(view.scale_y == 30 && view.origin.y == 5, "zoom_x_at changed the y axis");
    view.zoom_x_at(300, 1e30);
    check(view.scale_x == canvas_max_scale, "zoom_x_at did not clamp");
}

// The x origin differs from the y origin, so a y zoom computed from the x axis moves the anchor.
void zoom_y_keeps_the_anchor_and_x() {
    CanvasView view{{10, 5}, 30, 1};
    const auto anchor = view.to_content({0, 200});
    view.zoom_y_at(200, 1.7);
    check(near(view.to_content({0, 200}).y, anchor.y), "zoom_y_at moved the content under the pointer");
    check(view.scale_x == 30 && view.origin.x == 10, "zoom_y_at changed the x axis");
    view.zoom_y_at(200, 1e-30);
    check(view.scale_y == canvas_min_scale, "zoom_y_at did not clamp to the minimum");
    view.zoom_y_at(200, 1e30);
    check(view.scale_y == canvas_max_scale, "zoom_y_at did not clamp to the maximum");
}

void zoom_clamps_to_the_minimum() {
    CanvasView view{{10, 5}, 1, 30};
    const auto anchor = view.to_content({300, 0});
    view.zoom_x_at(300, 1e-30);
    check(view.scale_x == canvas_min_scale, "zoom_x_at did not clamp to the minimum");
    check(near(view.to_content({300, 0}).x, anchor.x), "a clamped zoom moved the content under the pointer");
}

// Positive view_dx moves the content right, as a drag does.
void pan_moves_the_content_with_the_drag() {
    CanvasView view{{10, 5}, 2, 4};
    const CanvasPoint p{50, 20};
    const auto before = view.to_view(p);
    view.pan(6, -8);
    const auto after = view.to_view(p);
    check(near(after.x, before.x + 6) && near(after.y, before.y - 8), "pan did not move the content with the drag");
    check(view.origin.x == 7 && view.origin.y == 7, "pan did not divide by the scale");
    check(view.scale_x == 2 && view.scale_y == 4, "pan changed the scale");
}

void zoom_ignores_invalid_input() {
    const CanvasView start{{10, 5}, 2, 4};
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (const double factor : {0.0, -0.0, -2.0, nan, inf, -inf}) {
        CanvasView view = start;
        view.zoom_x_at(100, factor);
        view.zoom_y_at(100, factor);
        check(same(view, start), "zoom accepted a factor that is not positive and finite");
    }
    for (const double at : {nan, inf, -inf}) {
        CanvasView view = start;
        view.zoom_x_at(at, 2);
        view.zoom_y_at(at, 2);
        check(same(view, start), "zoom accepted a non-finite view coordinate");
    }
    // A finite positive factor whose product underflows to 0 or overflows to infinity clamps. The scales start away
    // from the limits, so a zoom that is ignored instead of clamped fails.
    CanvasView small = start;
    small.scale_x = small.scale_y = 0.25;
    small.zoom_x_at(100, std::numeric_limits<double>::denorm_min());
    small.zoom_y_at(100, std::numeric_limits<double>::denorm_min());
    check(small.scale_x == canvas_min_scale && small.scale_y == canvas_min_scale && std::isfinite(small.origin.x) &&
        std::isfinite(small.origin.y), "an underflowing zoom did not clamp to the minimum");
    CanvasView large = start;
    large.scale_x = large.scale_y = 2;
    large.zoom_x_at(100, 1e308);
    large.zoom_y_at(100, 1e308);
    check(large.scale_x == canvas_max_scale && large.scale_y == canvas_max_scale && std::isfinite(large.origin.x) &&
        std::isfinite(large.origin.y), "an overflowing zoom did not clamp to the maximum");
    // A finite view coordinate whose anchor overflows (1e303 / 1e-6 is infinite) changes nothing.
    CanvasView tiny{{10, 5}, canvas_min_scale, canvas_min_scale};
    const auto kept = tiny;
    tiny.zoom_x_at(1e303, 2);
    tiny.zoom_y_at(-1e303, 0.5);
    check(same(tiny, kept), "zoom stored a non-finite origin for a huge view coordinate");
    // Here the anchor is finite and the new origin (1e303 / 1e-6 again) is not.
    CanvasView unit{{10, 5}, 1, 1};
    unit.zoom_x_at(1e303, 1e-6);
    check(same(unit, CanvasView{{10, 5}, 1, 1}), "zoom stored a non-finite origin after zooming out");
}

void element_follows_its_box_and_ratio() {
    CanvasHarness h(1, 640, 400);
    {
        Canvas canvas(h.body(), "c");
        check(canvas.attached(), "a new canvas is not attached");
        canvas.element()->SetProperty("width", "300px");
        canvas.element()->SetProperty("height", "200px");
        h.frame();
        check(canvas.view_size().x == 300 && canvas.view_size().y == 200, "view_size is not the content box");
        h.set_dp_ratio(2);
        h.frame();
        check(canvas.view_size().x == 150, "view_size is not in dp at ratio 2");
    }
    check(h.body().GetNumChildren() == 0, "the destructor left the element");
    check(h.log.empty(), "RmlUi logged a message");
    h.close();
    check(h.log.empty(), "RmlUi logged a message during teardown");
}

void view_size_is_the_content_box() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    auto& element = *canvas.element();
    element.SetProperty("box-sizing", "border-box");
    element.SetProperty("width", "300px");
    element.SetProperty("height", "200px");
    element.SetProperty("padding", "10px");
    element.SetProperty("border-width", "3px");
    h.frame();
    check(canvas.view_size().x == 274 && canvas.view_size().y == 174, "view_size is not the content box");
    h.set_dp_ratio(2);
    h.frame();
    check(canvas.view_size().x == 137 && canvas.view_size().y == 87, "view_size is not the content box in dp");
    check(h.log.empty(), "RmlUi logged a message");
}

bool refused(Canvas& canvas, const CanvasView& view) {
    try {
        canvas.set_view(view);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void invalid_views_are_refused() {
    CanvasHarness h(1, 640, 400);
    {
        Canvas canvas(h.body(), "c");
        const CanvasView kept{{4, 8}, 2, 3};
        canvas.set_view(kept);
        CanvasView nan_origin = kept;
        nan_origin.origin.x = std::numeric_limits<double>::quiet_NaN();
        check(refused(canvas, nan_origin) && same(canvas.view(), kept), "set_view accepted a NaN origin");
        CanvasView zero_scale = kept;
        zero_scale.scale_y = 0;
        check(refused(canvas, zero_scale) && same(canvas.view(), kept), "set_view accepted a scale of 0");
        CanvasView huge_scale = kept;
        huge_scale.scale_x = 1e9;
        check(refused(canvas, huge_scale) && same(canvas.view(), kept), "set_view accepted a scale of 1e9");
    }
    bool empty_refused = false;
    try {
        Canvas canvas(h.body(), "");
    } catch (const std::invalid_argument&) {
        empty_refused = true;
    }
    check(empty_refused, "Canvas accepted an empty ID");
    check(h.body().GetNumChildren() == 0, "a refused canvas left an element");
    check(h.log.empty(), "RmlUi logged a message");
}

void a_parent_outside_a_document_is_refused() {
    CanvasHarness h(1, 640, 400);
    auto loose = Rml::Factory::InstanceElement(nullptr, "*", "div", {});
    check(loose && !loose->GetOwnerDocument(), "the fixture element is in a document");
    std::string message;
    try {
        Canvas canvas(*loose, "loose");
    } catch (const std::invalid_argument& error) {
        message = error.what();
    }
    check(message == "Canvas parent outside a document: loose", "a parent outside a document was not refused by ID");
    check(loose->GetNumChildren() == 0, "a refused canvas left an element");
    check(h.log.empty(), "RmlUi logged a message");
}

// Every member is safe once RmlUi destroyed the element; the view transform keeps working on the stored view.
void use_detached(Canvas& canvas) {
    check(!canvas.attached() && !canvas.element(), "a destroyed element left the canvas attached");
    const auto size = canvas.view_size();
    check(size.x == 0 && size.y == 0, "a detached canvas has a size");
    const CanvasView view{{1, 2}, 3, 4};
    canvas.set_view(view);
    check(same(canvas.view(), view), "a detached canvas did not keep its view");
    check(refused(canvas, CanvasView{{1, 2}, 0, 4}) && same(canvas.view(), view),
        "a detached canvas accepted an invalid view");
    check(canvas.stats().draws == 0 && canvas.stats().visible_tiles == 0, "a detached canvas reported drawing");
    check(!canvas.hit({1, 1}) && canvas.hit_rect({0, 0, 1000, 1000}).empty(), "a detached canvas hit an item");
    check(canvas.take_events().empty(), "a detached canvas drained events");
}

void canvas_outlives_its_parent() {
    CanvasHarness h(1, 640, 400);
    auto* pane = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    {
        Canvas canvas(*pane, "c");
        h.frame();
        check(canvas.attached() && canvas.element(), "a new canvas is not attached");
        h.body().RemoveChild(pane);
        use_detached(canvas);
        h.frame();
    }
    check(h.log.empty(), "RmlUi logged a message");
    h.close();
    check(h.log.empty(), "RmlUi logged a message during teardown");
}

void canvas_outlives_its_context() {
    std::unique_ptr<Canvas> canvas;
    CanvasHarness h(1, 640, 400);
    canvas = std::make_unique<Canvas>(h.body(), "c");
    h.frame();
    h.close();
    use_detached(*canvas);
    canvas.reset();
    check(h.log.empty(), "RmlUi logged a message");
}

// Only a Canvas makes a canvas element: markup with its tag is a plain element. The element keeps working after RmlUi
// restarts, which each harness's workbench does.
void markup_cannot_make_a_canvas() {
    for (int run = 0; run < 2; ++run) {
        CanvasHarness h(1, 640, 400);
        Canvas canvas(h.body(), "c");
        check(canvas.element()->GetLocalProperty("drag"), "the canvas element lost its inline properties");
        auto* markup = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
        markup->SetInnerRML("<rvis-canvas/>");
        check(markup->GetNumChildren() == 1 && !markup->GetChild(0)->GetLocalProperty("drag"),
            "markup instantiated a canvas element");
        h.frame();
        check(h.log.empty(), "RmlUi logged a message");
    }
}

// An element kept alive outside the tree has no context, so no dp ratio and no size.
void view_size_needs_a_context() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    h.frame();
    check(canvas.view_size().x == 300, "the fixture canvas has no size");
    auto loose = h.body().RemoveChild(canvas.element());
    check(loose && !loose->GetContext() && canvas.attached(), "the fixture element is still in the context");
    const auto size = canvas.view_size();
    check(size.x == 0 && size.y == 0, "view_size reported a size without a context");
    h.frame();
    check(h.log.empty(), "RmlUi logged a message");
}

using Rgba = std::array<std::uint8_t, 4>;

bool same_rgb(const Rgba& a, const Rgba& b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2]; }

Rgba pixel_at(const std::vector<std::uint8_t>& pixels, int width, int x, int y) {
    const auto at = (static_cast<std::size_t>(y) * width + x) * 4;
    return {pixels[at], pixels[at + 1], pixels[at + 2], pixels[at + 3]};
}

CanvasLayer layer_of(std::vector<CanvasItem> items) {
    return std::make_shared<const std::vector<CanvasItem>>(std::move(items));
}

CanvasItem shape(std::string id, CanvasShape kind, std::vector<CanvasPoint> points, std::string fill,
        std::string stroke = {}, float stroke_dp = 1) {
    CanvasItem item;
    item.id = std::move(id);
    item.shape = kind;
    item.points = std::move(points);
    item.style.fill = std::move(fill);
    item.style.stroke = std::move(stroke);
    item.style.stroke_dp = stroke_dp;
    return item;
}

CanvasItem rect(std::string id, double x0, double y0, double x1, double y1, std::string fill) {
    return shape(std::move(id), CanvasShape::Rect, {{x0, y0}, {x1, y1}}, std::move(fill));
}

// The body fills the frame with the editor background.
void fill_body(CanvasHarness& h) {
    h.body().SetProperty("display", "block");
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    h.body().SetProperty("background-color", "var(--vscode-editor-background)");
}

// The canvas fills the frame, over a body filled with the editor background.
void fill_frame(CanvasHarness& h, Canvas& canvas) {
    fill_body(h);
    canvas.element()->SetProperty("width", "100%");
    canvas.element()->SetProperty("height", "100%");
}

std::string refusal(Canvas& canvas, std::string_view layer, std::vector<CanvasItem> items) {
    try {
        canvas.set_layer(layer, 0, layer_of(std::move(items)));
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return {};
}

void bad_layers_are_refused() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("x", 10, 10, 110, 50, "charts.blue")}));
    h.frame();
    const auto blue = h.theme_color("charts.blue");
    check(same_rgb(h.pixel(60, 30), blue), "the first layer did not draw");
    check(refusal(canvas, "", {rect("y", 0, 0, 1, 1, "charts.red")}) == "Empty canvas layer name",
        "an empty layer name was not refused");
    check(refusal(canvas, "a", {rect("", 0, 0, 1, 1, "charts.red")}) == "Empty canvas item ID in layer: a",
        "an empty item ID was not refused");
    check(refusal(canvas, "b", {rect("x", 0, 0, 1, 1, "charts.red")}) == "Duplicate canvas item ID: x",
        "an ID used by another layer was not refused");
    check(refusal(canvas, "a", {rect("y", 0, 0, 1, 1, "charts.red"), rect("y", 0, 0, 1, 1, "charts.red")}) ==
        "Duplicate canvas item ID: y", "an ID used twice in a layer was not refused");
    check(refusal(canvas, "a", {shape("one", CanvasShape::Rect, {{0, 0}}, "charts.red")}) ==
        "Wrong point count for canvas item: one", "a Rect with one point was not refused");
    check(refusal(canvas, "a", {shape("curve", CanvasShape::Bezier, {{0, 0}, {1, 1}, {2, 2}}, {}, "charts.red")}) ==
        "Wrong point count for canvas item: curve", "a Bezier with three points was not refused");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    check(refusal(canvas, "a", {rect("nan", 0, nan, 1, 1, "charts.red")}) == "Non-finite value in canvas item: nan",
        "a NaN point was not refused");
    auto wide = shape("wide", CanvasShape::Polyline, {{0, 0}, {1, 1}}, {}, "charts.red");
    wide.style.stroke_dp = std::numeric_limits<float>::infinity();
    check(refusal(canvas, "a", {wide}) == "Non-finite value in canvas item: wide", "an infinite size was not refused");
    auto label = shape("label", CanvasShape::Text, {{0, 0}, {50, 20}}, "editor.foreground");
    label.text_inset_dp = -1;
    check(refusal(canvas, "a", {label}) == "Negative size in canvas item: label", "a negative inset was not refused");
    label.text_inset_dp = std::numeric_limits<float>::quiet_NaN();
    check(refusal(canvas, "a", {label}) == "Non-finite value in canvas item: label", "a NaN inset was not refused");
    check(refusal(canvas, "a", {rect("odd", 0, 0, 1, 1, "no.such.color")}) == "Unknown color ID: no.such.color",
        "an unknown color ID was not refused");
    check(canvas.remove_layer("b") == false, "remove_layer removed a layer that does not exist");
    h.frame();
    check(same_rgb(h.pixel(60, 30), blue), "a refused layer replaced the previous one");
    check(canvas.remove_layer("a"), "remove_layer did not remove the layer");
    h.frame();
    check(same_rgb(h.pixel(60, 30), h.theme_color("editor.background")), "a removed layer still draws");
    check(h.log.empty(), "RmlUi logged a message");
}

void rect_pixels_take_the_theme_color() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("r", 10, 10, 110, 50, "charts.blue")}));
    h.frame();
    const auto pixels = h.pixels();
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    check(blue[3] == 255 && !same_rgb(blue, background), "the fixture colors do not differ");
    for (int y = 9; y <= 50; ++y)
        for (int x = 9; x <= 110; ++x) {
            const bool inside = x >= 10 && x < 110 && y >= 10 && y < 50;
            check(same_rgb(pixel_at(pixels, 640, x, y), inside ? blue : background),
                inside ? "a pixel inside the Rect is not the theme color" : "a pixel next to the Rect is drawn");
        }
    check(h.log.empty(), "RmlUi logged a message");
}

// The canvas has padding and a border; nothing draws outside its content box (finding 6).
void drawing_stays_inside_the_canvas() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    auto& element = *canvas.element();
    for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"}, {"left", "100px"},
            {"top", "120px"}, {"width", "300px"}, {"height", "200px"}, {"box-sizing", "border-box"},
            {"padding", "10px"}, {"border-width", "3px"}, {"border-color", "var(--vscode-focusBorder)"}})
        element.SetProperty(name, value);
    h.frame();
    const auto before = h.pixels();
    const double w = canvas.view_size().x, hh = canvas.view_size().y;
    check(w == 274 && hh == 174, "the fixture canvas has the wrong content box");
    canvas.set_layer("fill", 0, layer_of({shape("back", CanvasShape::Rect, {{-500, -500}, {w + 500, hh + 500}},
        "charts.blue", "charts.red", 4)}));
    auto round = shape("round", CanvasShape::RoundedRect, {{-500, -500}, {w + 500, hh + 500}}, "charts.green",
        "charts.yellow", 3);
    round.radius_dp = 20;
    auto marker = shape("marker", CanvasShape::Marker, {{0, 0}}, "charts.purple");
    marker.size_dp = 60;
    canvas.set_layer("shapes", 1, layer_of({round,
        shape("line", CanvasShape::Polyline, {{-500, -400}, {w + 500, hh + 500}, {-500, hh + 500}}, {},
            "charts.yellow", 3),
        shape("curve", CanvasShape::Bezier, {{-500, hh + 500}, {200, -900}, {300, 900}, {w + 500, -500}}, {},
            "charts.orange", 2),
        marker}));
    h.frame();
    const auto after = h.pixels();
    const int left = 113, top = 133, right = 387, bottom = 307;
    bool drawn = false;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 640; ++x) {
            const bool inside = x >= left && x < right && y >= top && y < bottom;
            const auto old = pixel_at(before, 640, x, y), now = pixel_at(after, 640, x, y);
            if (inside) drawn = drawn || !same_rgb(old, now);
            else check(same_rgb(old, now), x >= 100 && x < 400 && y >= 120 && y < 320 ?
                "the canvas drew into its padding or border" : "the canvas drew outside its box");
        }
    check(drawn, "the canvas drew nothing inside its content box");
    for (const auto& [x, y] : {std::pair<int, int>{left, top}, {right - 1, top}, {left, bottom - 1},
            {right - 1, bottom - 1}})
        check(!same_rgb(pixel_at(before, 640, x, y), pixel_at(after, 640, x, y)), "a content box corner is empty");
    check(h.log.empty(), "RmlUi logged a message");
}

// A translucent RoundedRect across the tile boundary at x = 512 px has no gap and no double blend there.
void items_cross_tile_edges_without_seams() {
    CanvasHarness h(1, 640, 400);
    h.workbench().set_color_customizations({{"charts.green", ThemeColor{134, 207, 134, 0.5}}});
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto round = shape("round", CanvasShape::RoundedRect, {{400, 100}, {700, 200}}, "charts.green");
    round.radius_dp = 8;
    canvas.set_layer("a", 0, layer_of({round}));
    const auto background = h.theme_color("editor.background");
    for (const double origin : {0.0, 0.3, 0.5}) {
        canvas.set_view({{origin, 0}, 1, 1});
        h.frame();
        const auto pixels = h.pixels();
        for (const int y : {110, 150, 190}) {
            const auto seam = pixel_at(pixels, 640, 512, y);
            check(!same_rgb(seam, background), "the RoundedRect left a gap at the tile boundary");
            for (const int x : {508, 510, 511, 513, 514, 516})
                check(same_rgb(pixel_at(pixels, 640, x, y), seam), "the tile boundary differs from its neighbors");
        }
    }
    check(h.log.empty(), "RmlUi logged a message");
}

void feathered_edges_have_coverage_levels() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    const double angle = 30 * 3.14159265358979 / 180;
    canvas.set_layer("a", 0, layer_of({
        shape("line", CanvasShape::Polyline, {{100, 300}, {100 + 300 * std::cos(angle), 300 - 300 * std::sin(angle)}},
            {}, "charts.blue", 1.5f),
        rect("box", 420.3, 40.6, 520.7, 90.2, "charts.blue")}));
    h.frame();
    const auto pixels = h.pixels();
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    std::set<Rgba> partial;
    for (int y = 160; y < 300; ++y)
        for (int x = 120; x < 360; ++x) {
            const auto p = pixel_at(pixels, 640, x, y);
            if (!same_rgb(p, blue) && !same_rgb(p, background)) partial.insert({p[0], p[1], p[2], 0});
        }
    check(partial.size() >= 8, "the sloped Polyline has fewer than 8 coverage levels");
    for (int y = 30; y < 100; ++y)
        for (int x = 410; x < 530; ++x) {
            const auto p = pixel_at(pixels, 640, x, y);
            check(same_rgb(p, blue) || same_rgb(p, background), "the snapped Rect has a partial pixel");
        }
    check(h.log.empty(), "RmlUi logged a message");
}

// Rects of 16 dp on a 32 dp pitch, so none crosses a tile boundary at ratio 1.
CanvasLayer grid_layer(const std::string& prefix, int columns, int rows) {
    std::vector<CanvasItem> items;
    items.reserve(static_cast<std::size_t>(columns) * rows);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c)
            items.push_back(rect(prefix + std::to_string(r) + "." + std::to_string(c), 32.0 * c + 8, 32.0 * r + 8,
                32.0 * c + 24, 32.0 * r + 24, "charts.blue"));
    return layer_of(std::move(items));
}

void pan_translates_retained_tiles() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, grid_layer("a", 40, 20));
    canvas.set_layer("b", 1, grid_layer("b", 40, 20));
    h.frame();
    const auto visible = canvas.stats().visible_tiles;
    check(visible > 0 && canvas.stats().tiles_built == 2 * visible, "the first frame did not build every tile");
    canvas.set_view({{0.3, 0.2}, 1, 1});
    h.frame();
    check(canvas.stats().tiles_built == 0 && canvas.stats().vertices_built == 0 && canvas.stats().draws > 0,
        "a pan rebuilt tiles");
    canvas.set_view({{0.3, 0.2}, 1.5, 1});
    h.frame();
    check(canvas.stats().tiles_built == 2 * canvas.stats().visible_tiles, "a zoom did not rebuild the visible tiles");
    check(h.log.empty(), "RmlUi logged a message");
}

std::size_t items_built_for(CanvasHarness& h, int rows) {
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, grid_layer("a", 200, rows));
    h.frame();
    return canvas.stats().items_built;
}

void culling_builds_only_visible_items() {
    CanvasHarness h(1, 640, 400);
    // The visible tiles: the 640 x 400 content box grown by the margin, rounded out to whole tiles.
    const double margin = canvas_cull_margin, tile = canvas_tile_px;
    const double right = (std::floor((640 + margin) / tile) + 1) * tile;
    const double bottom = (std::floor((400 + margin) / tile) + 1) * tile;
    std::size_t expected = 0;
    for (int r = 0; r < 100; ++r)
        for (int c = 0; c < 200; ++c)
            if (32.0 * c + 8 < right && 32.0 * r + 8 < bottom) ++expected;
    const auto small = items_built_for(h, 100);
    check(small > 0 && small <= expected, "culling built items outside the visible tiles");
    check(items_built_for(h, 200) == small, "a larger layer of the same density built more items");
    check(h.log.empty(), "RmlUi logged a message");
}

std::size_t vertex_warnings(const CanvasHarness& h) {
    return static_cast<std::size_t>(std::count_if(h.log.begin(), h.log.end(), [](const std::string& message) {
        return message.find("Canvas tile exceeds the vertex limit") != std::string::npos;
    }));
}

void dense_tile_stops_at_the_vertex_cap() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "dense");
    fill_frame(h, canvas);
    const auto dense_layer = [] {
        std::vector<CanvasItem> items;
        for (int i = 0; i < 20000; ++i) {
            auto item = shape("r" + std::to_string(i), CanvasShape::RoundedRect, {{20, 20}, {120, 80}}, "charts.blue");
            item.radius_dp = 12;
            items.push_back(std::move(item));
        }
        return layer_of(std::move(items));
    };
    canvas.set_layer("a", 0, dense_layer());
    h.frame();
    const auto stats = canvas.stats();
    check(stats.vertices_built <= canvas_max_mesh_vertices, "a tile passed the vertex cap");
    check(stats.vertices_built > 65535, "the dense mesh did not pass 65,535 vertices");
    check(stats.dropped_items > 0 && stats.items_built + stats.dropped_items == 20000,
        "the items past the cap were not counted");
    check(same_rgb(h.pixel(70, 50), h.theme_color("charts.blue")), "the dense tile did not draw what fits");
    check(h.log.size() == 1 && vertex_warnings(h) == 1, "the cap did not log exactly one warning");
    h.frame();
    check(canvas.stats().tiles_built == 0 && canvas.stats().dropped_items == stats.dropped_items,
        "a retained dense tile did not report its dropped items");
    canvas.set_view({{0, 0}, 1.01, 1});
    h.frame();
    check(canvas.stats().dropped_items > 0, "a rebuilt dense tile did not count dropped items");
    check(h.log.size() == 1, "the cap logged again without a new layer");
    canvas.set_layer("a", 0, dense_layer());
    h.frame();
    check(h.log.size() == 2 && vertex_warnings(h) == 2, "a new layer did not warn again");
}

// Selecting an item rebuilds only the tiles it meets, which draw it in its selected colors.
void selection_rebuilds_its_tiles() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto first = rect("near", 10, 10, 110, 50, "charts.blue"), second = rect("far", 540, 10, 600, 50, "charts.blue");
    first.style.selected_fill = second.style.selected_fill = "charts.red";
    canvas.set_layer("a", 0, layer_of({first, second}));
    h.frame();
    const auto blue = h.theme_color("charts.blue"), red = h.theme_color("charts.red");
    check(same_rgb(h.pixel(60, 30), blue) && same_rgb(h.pixel(570, 30), blue), "the items did not draw");
    canvas.set_selection({"near", "missing"});
    h.frame();
    check(canvas.stats().tiles_built == 1, "a selection did not rebuild exactly the tile its item meets");
    check(same_rgb(h.pixel(60, 30), red) && same_rgb(h.pixel(570, 30), blue), "the selection did not draw");
    canvas.set_selection({"far", "missing"});
    h.frame();
    check(canvas.stats().tiles_built == 2, "a changed selection did not rebuild both items' tiles");
    check(same_rgb(h.pixel(60, 30), blue) && same_rgb(h.pixel(570, 30), red), "the new selection did not draw");
    canvas.set_selection({"missing", "far"});
    h.frame();
    check(canvas.stats().tiles_built == 0, "the same selection rebuilt tiles");
    check(h.log.empty(), "RmlUi logged a message");
}

// The selection again, in the sorted order the canvas keeps, costs a comparison: nothing is sorted, no tile is dropped
// and no item is built.
void unchanged_selection_costs_a_comparison() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, grid_layer("a", 100, 100));
    std::vector<std::string> ids;
    for (int r = 0; r < 100; ++r)
        for (int c = 0; c < 100; ++c) ids.push_back("a" + std::to_string(r) + "." + std::to_string(c));
    std::sort(ids.begin(), ids.end());
    canvas.set_selection(ids);
    h.frame();
    check(canvas.stats().tiles_built > 0, "the first selection rebuilt no tiles");
    canvas_selection_sorted = 0;
    canvas.set_selection(ids);
    h.frame();
    check(canvas_selection_sorted == 0, "an unchanged selection of 10,000 IDs was sorted again");
    check(canvas.stats().tiles_built == 0 && canvas.stats().items_built == 0,
        "an unchanged selection of 10,000 IDs rebuilt tiles");
    // The same set in another order is sorted, and still drops no tile.
    std::reverse(ids.begin(), ids.end());
    canvas.set_selection(ids);
    h.frame();
    check(canvas_selection_sorted == ids.size() && canvas.stats().tiles_built == 0,
        "the same selection in another order rebuilt tiles");
    check(h.log.empty(), "RmlUi logged a message");
}

// A RoundedRect thinner than a pixel and a Marker under the feather's size draw like a Rect: one pixel at the color's
// alpha, nothing beyond.
void thin_shapes_draw_one_pixel_at_the_alpha() {
    CanvasHarness h(1, 640, 400);
    h.workbench().set_color_customizations({{"charts.green", ThemeColor{134, 207, 134, 0.5}}});
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto thin = shape("thin", CanvasShape::RoundedRect, {{100.3, 50}, {100.7, 70}}, "charts.green");
    thin.radius_dp = 4;
    auto dot = shape("dot", CanvasShape::Marker, {{200.5, 60.5}}, "charts.green");
    dot.size_dp = 1;
    // Just under the threshold and centred on a pixel corner, it still covers one pixel.
    auto corner = shape("corner", CanvasShape::Marker, {{220, 60}}, "charts.green");
    corner.size_dp = 1.4f;
    canvas.set_layer("a", 0, layer_of({thin, dot, corner, rect("reference", 300, 50, 301, 70, "charts.green")}));
    h.frame();
    const auto pixels = h.pixels();
    const auto reference = pixel_at(pixels, 640, 300, 60), background = h.theme_color("editor.background");
    check(!same_rgb(reference, background), "the reference Rect did not draw");
    for (int y = 40; y < 80; ++y)
        for (int x = 90; x < 110; ++x) {
            const bool inside = x == 100 && y >= 50 && y < 70;
            check(same_rgb(pixel_at(pixels, 640, x, y), inside ? reference : background),
                inside ? "the thin RoundedRect is not one pixel at the alpha" : "the thin RoundedRect drew outside");
        }
    for (int y = 50; y < 70; ++y)
        for (int x = 190; x < 230; ++x) {
            const bool inside = (x == 200 || x == 220) && y == 60;
            check(same_rgb(pixel_at(pixels, 640, x, y), inside ? reference : background),
                inside ? "the small Marker is not one pixel at the alpha" : "the small Marker drew outside");
        }
    check(h.log.empty(), "RmlUi logged a message");
}

void hairlines_keep_their_content_extent() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_view({{1, -100}, 1084.0 / 250, 1});
    // The reversed x edges project to the same double. The y edges straddle the snap to the first row of a tile.
    auto row = shape("row", CanvasShape::RoundedRect, {{10, -0.5}, {20, std::nextafter(-0.5, 0.0)}}, "charts.blue");
    row.radius_dp = 4;
    canvas.set_layer("a", 0, layer_of({rect("column", std::nextafter(15.0, 16.0), 20, 15, 10, "charts.blue"), row,
        rect("empty", 20, 10, 20, 20, "charts.blue"), rect("flat", 10, -10, 20, -10, "charts.blue")}));
    h.frame();
    const auto column = canvas.item_bounds("column"), line = canvas.item_bounds("row");
    check(column && column->x == 61 && column->width == 1 && line && line->y == 100 && line->height == 1,
        "a hairline lost its pixel in item_bounds");
    const auto pixels = h.pixels();
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    for (int x = 60; x <= 83; ++x) {
        check(same_rgb(pixel_at(pixels, 640, x, 115), x == 61 ? blue : background),
            "the vertical hairline or zero-width rectangle drew the wrong column");
        check(canvas.hit({x + 0.5, 115.5}).value_or("") == (x == 61 ? "column" : ""),
            "the column hit differs from its pixels");
    }
    for (int y = 90; y <= 101; ++y) {
        check(same_rgb(pixel_at(pixels, 640, 60, y), y == 100 ? blue : background),
            "the tile-edge hairline or zero-height rectangle drew the wrong row");
        check(canvas.hit({60.5, y + 0.5}).value_or("") == (y == 100 ? "row" : ""),
            "the row hit differs from its pixels");
    }
    check(canvas.hit_rect({61.25f, 115, 0.5f, 1}) == std::vector<std::string>{"column"} &&
        canvas.hit_rect({60, 100.25f, 1, 0.5f}) == std::vector<std::string>{"row"},
        "a rectangle query missed the interior of a hairline");
    check(h.log.empty(), "RmlUi logged a message");
}

// The coverage of the region, in pixels of the full color, read from the channel where it differs most from the
// background.
double coverage(const std::vector<std::uint8_t>& pixels, int x0, int y0, int x1, int y1, const Rgba& full,
        const Rgba& background) {
    int channel = 0;
    for (int k = 1; k < 3; ++k)
        if (std::abs(full[k] - background[k]) > std::abs(full[channel] - background[channel])) channel = k;
    const double range = full[channel] - background[channel];
    double sum = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) sum += (pixel_at(pixels, 640, x, y)[channel] - background[channel]) / range;
    return sum;
}

// Growing a RoundedRect or a Marker through the size where it switches from the snapped to the feathered path never
// loses more coverage than its rounded ends cost (a quarter of a pixel) against the largest coverage so far, so a slow
// decline over many steps fails too. A fine sweep from 1.0 to 1.1 px covers the polygonal cap's threshold: with its
// radius clamped to half its width, a RoundedRect narrower than 1 / cos(pi / 8) px (two segments per corner) would
// invert its feathered core, so it draws as the snapped column.
void coverage_grows_with_size() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    std::vector<double> sizes;
    for (int step = 0; step <= 58; ++step) sizes.push_back(0.1 + 0.05 * step);
    for (int step = 0; step <= 50; ++step) sizes.push_back(1.0 + 0.002 * step);
    std::sort(sizes.begin(), sizes.end());
    double round_max = 0, marker_max = 0;
    for (const double size : sizes) {
        auto round = shape("round", CanvasShape::RoundedRect, {{100.3, 50}, {100.3 + size, 70}}, "charts.blue");
        round.radius_dp = 4;
        auto marker = shape("marker", CanvasShape::Marker, {{200.3, 60.3}}, "charts.blue");
        marker.size_dp = static_cast<float>(size);
        canvas.set_layer("a", 0, layer_of({round, marker}));
        h.frame();
        const auto pixels = h.pixels();
        const double round_now = coverage(pixels, 90, 40, 115, 80, blue, background);
        const double marker_now = coverage(pixels, 190, 50, 210, 70, blue, background);
        check(round_now >= round_max - 0.25, "a wider RoundedRect covers less");
        check(marker_now >= marker_max - 0.25, "a larger Marker covers less");
        check(round_now >= 19 && marker_now >= 0.9, "a thin shape lost its minimum pixel");
        if (size < 1 / std::cos(3.14159265358979 / 8))
            for (int y = 40; y < 80; ++y)
                for (int x = 90; x < 115; ++x) {
                    const bool inside = x == 100 && y >= 50 && y < 70;
                    check(same_rgb(pixel_at(pixels, 640, x, y), inside ? blue : background),
                        "a RoundedRect under the cap's bound is not the snapped column");
                }
        round_max = std::max(round_max, round_now);
        marker_max = std::max(marker_max, marker_now);
    }
    check(h.log.empty(), "RmlUi logged a message");
}

// Layers draw in ascending order, then by name, whatever their names; a new order with the same snapshot applies.
void layers_draw_by_order_then_name() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    const auto red = h.theme_color("charts.red"), blue = h.theme_color("charts.blue");
    const auto top = layer_of({rect("top", 10, 10, 60, 60, "charts.red")});
    canvas.set_layer("a", 1, top);
    canvas.set_layer("b", 0, layer_of({rect("under", 10, 10, 60, 60, "charts.blue")}));
    h.frame();
    check(same_rgb(h.pixel(30, 30), red), "a layer with a higher order did not draw on top");
    canvas.set_layer("a", 0, top);
    h.frame();
    check(canvas.stats().tiles_built == 0, "a new order for the same snapshot rebuilt tiles");
    check(same_rgb(h.pixel(30, 30), blue), "layers of the same order did not draw by name");
    canvas.set_layer("a", 2, top);
    h.frame();
    check(same_rgb(h.pixel(30, 30), red), "a new order for the same snapshot did not apply");
    check(h.log.empty(), "RmlUi logged a message");
}

// A tall canvas in a scrolled container builds only the tiles its clip shows.
void clipped_parent_limits_visible_tiles() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* pane = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    for (const auto& [name, value] : {std::pair<const char*, const char*>{"display", "block"}, {"width", "640px"},
            {"height", "100px"}, {"overflow", "hidden"}})
        pane->SetProperty(name, value);
    Canvas canvas(*pane, "c");
    canvas.element()->SetProperty("width", "640px");
    canvas.element()->SetProperty("height", "3000px");
    canvas.set_layer("a", 0, layer_of({rect("first", 10, 10, 60, 40, "charts.blue"),
        rect("second", 10, 1050, 60, 1080, "charts.red")}));
    h.frame();
    // The 640 x 100 clip grown by the margin meets tile columns -1 to 1 and rows -1 to 0.
    check(canvas.stats().visible_tiles == 6 && canvas.stats().tiles_built == 6,
        "the canvas built tiles its parent's clip hides");
    check(same_rgb(h.pixel(30, 20), h.theme_color("charts.blue")), "the first Rect did not draw");
    pane->SetScrollTop(1000);
    h.frame();
    check(canvas.stats().visible_tiles == 6 && canvas.stats().tiles_built == 6,
        "the scrolled canvas built tiles its parent's clip hides");
    check(same_rgb(h.pixel(30, 65), h.theme_color("charts.red")), "the second Rect did not draw after the scroll");
    check(h.log.empty(), "RmlUi logged a message");
}

// Content x = 1e7 at scale 1e6 and ratio 2 is about 2e13 device pixels from 0, past 32-bit tile indices.
void draws_far_from_the_origin() {
    CanvasHarness h(2, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("far", 1e7, 10, 1e7 + 50e-6, 50, "charts.blue")}));
    canvas.set_view({{1e7 - 10e-6, 0}, 1e6, 1});
    h.frame();
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    check(canvas.stats().visible_tiles > 0 && canvas.stats().draws > 0, "nothing was drawn far from the origin");
    check(same_rgb(h.pixel(21, 22), blue) && same_rgb(h.pixel(119, 98), blue), "the far Rect is not in place");
    check(same_rgb(h.pixel(19, 60), background) && same_rgb(h.pixel(120, 60), background) &&
        same_rgb(h.pixel(60, 19), background) && same_rgb(h.pixel(60, 100), background),
        "the far Rect is not in place");
    canvas.set_view({{1e7 - 10.5e-6, 0}, 1e6, 1});
    h.frame();
    check(canvas.stats().tiles_built == 0 && same_rgb(h.pixel(21, 60), blue) && same_rgb(h.pixel(20, 60), background),
        "a pan far from the origin did not translate the tiles");
    check(h.log.empty(), "RmlUi logged a message");
}

// U+2026, and U+00E9 U+00DF, in UTF-8, spelled as bytes because the test does not build with /utf-8.
const std::string ellipsis_text{char(0xE2), char(0x80), char(0xA6)};
const std::string latin_text{char(0xC3), char(0xA9), char(0xC3), char(0x9F)};

CanvasItem text_item(std::string id, double x0, double y0, double x1, double y1, std::string text, float size_dp,
        std::string fill = "editor.foreground") {
    auto item = shape(std::move(id), CanvasShape::Text, {{x0, y0}, {x1, y1}}, std::move(fill));
    item.text = std::move(text);
    item.size_dp = size_dp;
    return item;
}

// The pixels of a region that differ from the background.
struct Ink {
    int left = std::numeric_limits<int>::max(), top = std::numeric_limits<int>::max(), right = -1, bottom = -1;
    std::size_t count = 0;
};

Ink ink(const std::vector<std::uint8_t>& pixels, int x0, int y0, int x1, int y1, const Rgba& background) {
    Ink out;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            if (same_rgb(pixel_at(pixels, 640, x, y), background)) continue;
            out.left = std::min(out.left, x);
            out.top = std::min(out.top, y);
            out.right = std::max(out.right, x);
            out.bottom = std::max(out.bottom, y);
            ++out.count;
        }
    return out;
}

// The face the canvas uses for a pixel size: the body's family, normal style and weight.
Rml::FontFaceHandle face_at(CanvasHarness& h, int px) {
    return Rml::GetFontEngineInterface()->GetFontFaceHandle(h.body().GetComputedValues().font_family(),
        Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal, px);
}

void missing_italic_slants_only_until_registered() {
    CanvasHarness h(1, 640, 400);
    h.frame();
    auto* engine = Rml::GetFontEngineInterface();
    const auto& family = h.body().GetComputedValues().font_family();
    constexpr auto style = Rml::Style::FontStyle::Italic;
    constexpr auto weight = Rml::Style::FontWeight::Normal;
    const auto italic = [&] { return engine->GetFontFaceHandle(family, style, weight, 24); };
    const auto normal = face_at(h, 24);
    const Rml::String language, text = "g";
    const Rml::TextShapingContext context{language};
    const int width = engine->GetStringWidth(normal, text, context);
    const auto draw = [&](Rml::FontFaceHandle face) {
        check(face && engine->GetStringWidth(face, text, context) == width, "missing face or changed glyph advance");
        Rml::TexturedMeshList meshes;
        const int advance = engine->GenerateString(h.context().GetRenderManager(), face, 0, text, {20, 40},
            Rml::ColourbPremultiplied(255, 255), 1, context, meshes);
        check(advance == width && meshes.size() == 1 && meshes.front().mesh.vertices.size() == 4,
            "expected one glyph at the measured advance");
        return std::move(meshes.front());
    };
    const auto upright = draw(normal);
    const auto slanted = draw(italic());
    const auto& before = upright.mesh.vertices;
    const auto& after = slanted.mesh.vertices;
    check(slanted.texture == upright.texture && after.front().position.x > before.front().position.x &&
        after.back().position.x < before.back().position.x, "italic did not shear the glyph about its baseline");

    // Register the same outlines as italic so a second, unwanted slant is visible in the geometry.
    check(engine->LoadFontFace(RMLUI_VISUAL_TEST_FONT, 0, family, style, weight, false), "cannot register italic");
    const auto registered = draw(italic());
    check(registered.mesh.vertices.front().position == before.front().position &&
        registered.mesh.vertices.back().position == before.back().position, "registered italic was still synthesized");
}

void text_draws_in_the_document_font() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.frame();
    const auto before = h.pixels();
    canvas.set_layer("a", 0, layer_of({text_item("t", 20, 20, 140, 40, "Clip 12", 12)}));
    h.frame();
    const auto background = h.theme_color("editor.background");
    const auto pixels = h.pixels();
    const auto inside = ink(pixels, 20, 20, 140, 40, background);
    check(inside.count > 20, "the Text item drew no glyphs");
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 640; ++x)
            if (x < 20 || x >= 140 || y < 20 || y >= 40)
                check(same_rgb(pixel_at(pixels, 640, x, y), pixel_at(before, 640, x, y)),
                    "the Text item drew outside its rectangle");
    check(canvas.stats().strings_generated == 1 && canvas.stats().text_sizes == 1,
        "the Text item did not generate one string at one size");
    h.frame();
    check(canvas.stats().strings_generated == 0 && canvas.stats().text_sizes == 1, "a retained tile regenerated text");
    // A ratio change clears the sizes: 12 px is no longer kept beside 24 px.
    h.set_dp_ratio(2);
    h.frame();
    check(canvas.stats().strings_generated == 1 && canvas.stats().text_sizes == 1,
        "a dp ratio change did not clear the text sizes");
    check(ink(h.pixels(), 40, 40, 280, 80, background).count > inside.count, "the text did not grow with the ratio");
    check(h.log.empty(), "RmlUi logged a message");
}

// Draws one string through the font engine at a pixel size and a baseline position, as a reference for the canvas.
class ReferenceText final : public Rml::Element {
protected:
    void OnRender() override {
        auto* engine = Rml::GetFontEngineInterface();
        const auto face = engine->GetFontFaceHandle(family, Rml::Style::FontStyle::Normal,
            Rml::Style::FontWeight::Normal, px);
        if (!face) return;
        const Rml::String language;
        Rml::TexturedMeshList meshes;
        engine->GenerateString(*GetRenderManager(), face, engine->PrepareFontEffects(face, {}), text, origin, color, 1,
            Rml::TextShapingContext{language}, meshes);
        for (auto& mesh : meshes) GetRenderManager()->MakeGeometry(std::move(mesh.mesh)).Render({}, mesh.texture);
    }

public:
    using Rml::Element::Element;
    Rml::String family, text;
    int px = 0;
    Rml::Vector2f origin;
    Rml::ColourbPremultiplied color;
};

void text_is_generated_at_its_pixel_size() {
    CanvasHarness h(2, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({text_item("t", 20, 20, 140, 40, "Clip 12", 12)}));
    h.frame();
    const auto drawn = h.pixels();
    check(ink(drawn, 40, 40, 280, 80, h.theme_color("editor.background")).count > 20, "the Text item drew nothing");
    canvas.remove_layer("a");
    static Rml::ElementInstancerGeneric<ReferenceText> instancer;
    auto element = instancer.InstanceElement(&h.body(), "reference-text", {});
    element->SetInstancer(&instancer);
    auto& reference = static_cast<ReferenceText&>(*h.body().AppendChild(std::move(element)));
    reference.family = h.body().GetComputedValues().font_family();
    reference.text = "Clip 12";
    reference.px = 24;
    const auto& metrics = Rml::GetFontEngineInterface()->GetFontMetrics(face_at(h, 24));
    // The rectangle is 40 to 280 px across and 40 to 80 px down at ratio 2.
    reference.origin = {40, std::round(40 + (40 - (metrics.ascent + metrics.descent)) / 2 + metrics.ascent)};
    const auto foreground = h.theme_color("editor.foreground");
    reference.color = Rml::Colourb(foreground[0], foreground[1], foreground[2], foreground[3]).ToPremultiplied();
    h.frame();
    check(h.pixels() == drawn, "the canvas text differs from the font engine's string at 24 px");
    check(h.log.empty(), "RmlUi logged a message");
}

void long_text_is_elided() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.frame();
    const Rml::String language;
    const auto ellipsis = Rml::GetFontEngineInterface()->GetStringWidth(face_at(h, 12), ellipsis_text,
        Rml::TextShapingContext{language});
    check(ellipsis > 4, "the fixture ellipsis is narrower than the narrow rectangle");
    const std::string title = "A fairly long clip title that will not fit";
    canvas.set_layer("a", 0, layer_of({text_item("long", 20, 20, 80, 40, title, 12),
        text_item("narrow", 20, 60, 24, 80, title, 12),
        text_item("ellipsis", 20, 100, 20 + ellipsis, 120, title, 12),
        text_item("fits", 20, 140, 400, 160, title, 12)}));
    h.frame();
    const auto pixels = h.pixels();
    const auto background = h.theme_color("editor.background");
    const auto long_ink = ink(pixels, 0, 10, 640, 50, background);
    check(long_ink.count > 0 && long_ink.left >= 20, "the elided text drew nothing");
    check(long_ink.right < 80, "the elided text reaches past its rectangle");
    check(long_ink.right >= 80 - 2 * ellipsis, "the elided text left a gap of more than one glyph");
    check(ink(pixels, 0, 50, 640, 90, background).count == 0, "a rectangle narrower than the ellipsis drew text");
    const auto alone = ink(pixels, 0, 90, 640, 130, background);
    check(alone.count > 0 && alone.left >= 20 && alone.right < 20 + ellipsis,
        "a rectangle as wide as the ellipsis did not draw it alone");
    const auto whole = ink(pixels, 0, 130, 640, 170, background);
    check(whole.right > 160 && whole.right < 400, "text that fits was elided");
    check(canvas.stats().strings_generated == 3, "the narrow rectangle generated a string");
    check(h.log.empty(), "RmlUi logged a message");
}

void text_sizes_stay_bounded() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (int k = 0; k < 12; ++k)
        items.push_back(text_item("t" + std::to_string(k), 10, 10 + 30.0 * k, 300, 34 + 30.0 * k, "Clip", 8.f + k));
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    const auto& stats = canvas.stats();
    check(stats.text_sizes == 8 && stats.text_size_fallbacks == 4,
        "twelve text sizes were not bounded to eight with four fallbacks");
    check(stats.strings_generated == 12, "every item did not generate its string");
    h.frame();
    check(canvas.stats().strings_generated == 0 && canvas.stats().text_sizes == 8 &&
        canvas.stats().text_size_fallbacks == 4, "a retained frame generated strings or changed the size counts");
    check(h.log.empty(), "RmlUi logged a message");
}

using Crop = std::vector<std::uint8_t>;

Crop crop(const std::vector<std::uint8_t>& pixels, int x0, int y0, int width, int height) {
    Crop out;
    for (int y = y0; y < y0 + height; ++y)
        for (int x = x0; x < x0 + width; ++x) {
            const auto p = pixel_at(pixels, 640, x, y);
            out.insert(out.end(), p.begin(), p.end());
        }
    return out;
}

void text_insets_stay_fixed_under_zoom() {
    CanvasHarness h(2, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.frame();
    const Rml::String language;
    const auto ellipsis = Rml::GetFontEngineInterface()->GetStringWidth(face_at(h, 24), ellipsis_text,
        Rml::TextShapingContext{language});
    // At double zoom the box fits just the ellipsis between two 9 px insets (4.25 dp at ratio 2).
    const double right = 20 + (ellipsis + 18) / 4.0;
    auto label = text_item("label", 20, 20, right, 40, "A long clip title", 12);
    label.text_inset_dp = 4.25f;
    label.pixel_snap = true;
    canvas.set_view({{}, 2, 1});
    canvas.set_layer("a", 0, layer_of({label, text_item("reference", 22.25, 60, 100, 80, ellipsis_text, 12)}));
    h.frame();
    const auto pixels = h.pixels();
    check(ink(pixels, 80, 40, 240, 80, h.theme_color("editor.background")).count > 0 &&
        crop(pixels, 80, 40, 160, 40) == crop(pixels, 80, 120, 160, 40),
        "the inset label did not draw just the ellipsis at the padded edge");
    const auto bounds = canvas.item_bounds("label");
    check(bounds && bounds->x == 40 && bounds->width == (ellipsis + 18) / 2.0 &&
        canvas.hit({41, 30}).value_or("") == "label", "text padding shrank the item's bounds or hit area");

    label.pixel_snap = false;
    label.points[1].x -= 0.25;
    canvas.set_layer("a", 0, layer_of({label}));
    h.frame();
    check(canvas.stats().strings_generated == 0, "a label one pixel short of the padded ellipsis drew text");
    canvas.set_view({{}, 0.25, 1});
    h.frame();
    check(canvas.stats().strings_generated == 0 && canvas.hit({5.5, 30}).value_or("") == "label",
        "overlapping insets drew text or hid the item from picking");
    check(h.log.empty(), "RmlUi logged a message");
}

// Every frame moves the text by the whole-pixel translation the canvas uses, round(offset - S(origin)), so its pixels
// are an exact copy of the first frame's.
void fractional_pan_moves_text_by_whole_pixels() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({text_item("t", 100, 100, 220, 120, "Clip 12", 12)}));
    h.frame();
    const int x0 = 96, y0 = 98;
    const auto first = crop(h.pixels(), x0, y0, 64, 24);
    check(ink(h.pixels(), x0, y0, x0 + 64, y0 + 24, h.theme_color("editor.background")).count > 20,
        "the label is not in the crop");
    for (int k = 1; k <= 10; ++k) {
        const double origin = 0.3 * k;
        canvas.set_view({{origin, origin}, 1, 1});
        h.frame();
        check(canvas.stats().tiles_built == 0, "a pan rebuilt the text's tile");
        const int shift = static_cast<int>(std::round(-origin));
        check(crop(h.pixels(), x0 + shift, y0 + shift, 64, 24) == first,
            "a fractional pan changed the text's pixels");
    }
    check(h.log.empty(), "RmlUi logged a message");
}

// A tile showing "abc" is built; another tile then adds glyphs to the same face, which regenerates its atlas. The
// first tile is rebuilt in that frame and draws as a fresh canvas does.
void new_glyphs_refresh_built_tiles() {
    CanvasHarness h(1, 640, 400);
    const auto first = layer_of({text_item("abc", 20, 20, 140, 40, "abc", 12)});
    const auto second = layer_of({text_item("new", 540, 20, 620, 40, latin_text, 12)});
    std::vector<std::uint8_t> refreshed;
    {
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, first);
        h.frame();
        const auto version = Rml::GetFontEngineInterface()->GetVersion(face_at(h, 12));
        canvas.set_layer("b", 1, second);
        h.frame();
        check(Rml::GetFontEngineInterface()->GetVersion(face_at(h, 12)) != version,
            "the new glyphs did not change the face's version");
        check(canvas.stats().tiles_built == canvas.stats().visible_tiles + 1,
            "the tile built against the old atlas was not rebuilt");
        refreshed = h.pixels();
        check(ink(refreshed, 20, 20, 140, 40, h.theme_color("editor.background")).count > 10,
            "the rebuilt tile drew no glyphs");
    }
    Canvas fresh(h.body(), "fresh");
    fill_frame(h, fresh);
    fresh.set_layer("a", 0, first);
    fresh.set_layer("b", 1, second);
    h.frame();
    check(h.pixels() == refreshed, "the rebuilt tile differs from a fresh canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

// A translucent label across the tile boundary at x = 512 px draws as the same label inside one tile: its glyphs are
// not blended twice where the tiles meet.
void text_crosses_tile_edges_without_seams() {
    CanvasHarness h(1, 640, 400);
    h.workbench().set_color_customizations({{"charts.green", ThemeColor{134, 207, 134, 0.5}}});
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({text_item("t", 490, 20, 620, 40, "Clip 12 WWW", 12, "charts.green")}));
    h.frame();
    const auto crossing = crop(h.pixels(), 480, 10, 150, 40);
    check(ink(h.pixels(), 505, 10, 520, 50, h.theme_color("editor.background")).count > 5,
        "the label does not cross the tile boundary");
    canvas.set_layer("a", 0, layer_of({text_item("t", 100, 20, 230, 40, "Clip 12 WWW", 12, "charts.green")}));
    canvas.set_view({{-390, 0}, 1, 1});
    h.frame();
    check(crop(h.pixels(), 480, 10, 150, 40) == crossing, "the label differs where it crosses the tile boundary");
    check(h.log.empty(), "RmlUi logged a message");
}

// Glyph meshes obey the same vertex cap as shapes: 20,000 runs of 16 glyphs need 1,280,000 vertices.
void dense_text_stops_at_the_vertex_cap() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "dense");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (int i = 0; i < 20000; ++i)
        items.push_back(text_item("t" + std::to_string(i), 20, 20, 320, 40, "WWWWWWWWWWWWWWWW", 12));
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    const auto& stats = canvas.stats();
    check(stats.vertices_built <= canvas_max_mesh_vertices && stats.vertices_built > 65535,
        "the dense text mesh is not within the vertex cap");
    check(stats.dropped_items > 0 && stats.items_built + stats.dropped_items == 20000,
        "the text items past the cap were not counted");
    check(ink(h.pixels(), 20, 20, 320, 40, h.theme_color("editor.background")).count > 20,
        "the dense tile did not draw the text that fits");
    check(h.log.size() == 1 && vertex_warnings(h) == 1, "the text cap did not log exactly one warning");
}

std::size_t font_warnings(const CanvasHarness& h) {
    return static_cast<std::size_t>(std::count_if(h.log.begin(), h.log.end(), [](const std::string& message) {
        return message.find("Canvas text has no font face") != std::string::npos;
    }));
}

// A family without a face draws no text and warns once; the document's family draws again.
void text_without_a_font_face_draws_nothing() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.element()->SetProperty("font-family", "No Such Family");
    h.frame();
    const auto before = h.pixels();
    canvas.set_layer("a", 0, layer_of({text_item("t", 20, 20, 140, 40, "Clip 12", 12)}));
    h.frame();
    h.frame();
    const auto background = h.theme_color("editor.background");
    check(h.pixels() == before, "text without a font face drew");
    check(canvas.stats().text_sizes == 0, "a family without a face kept a size");
    check(h.log.size() == 1 && font_warnings(h) == 1, "a family without a face did not warn exactly once");
    canvas.element()->RemoveProperty("font-family");
    h.frame();
    check(ink(h.pixels(), 20, 20, 140, 40, background).count > 20, "the document's family did not draw the text");
    check(h.log.size() == 1, "the document's family logged a message");
}

bool valid_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        const std::size_t length = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 : (lead & 0xF0) == 0xE0 ? 3 :
            (lead & 0xF8) == 0xF0 ? 4 : 0;
        if (length == 0 || i + length > text.size()) return false;
        for (std::size_t k = 1; k < length; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        i += length;
    }
    return true;
}

std::size_t occurrences(std::string_view text, std::string_view part) {
    std::size_t count = 0;
    for (auto at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) ++count;
    return count;
}

// Elision cuts between code points and keeps a combining mark with its base, at every width from the ellipsis's to
// the whole title's; the drawn runs stay inside their rectangles, and empty text generates nothing.
void elision_keeps_code_points_and_marks() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.frame();
    const auto before = h.pixels();
    CanvasText text;
    text.use(*canvas.element(), 1);
    CanvasStats lookups;
    const auto* size = text.size(12, 1, lookups);
    check(size != nullptr, "the document's family has no 12 px face");
    // U+00E9 as one code point, and e followed by U+0301 COMBINING ACUTE ACCENT.
    const std::string acute{char(0xCC), char(0x81)};
    std::string accents, marked;
    for (int k = 0; k < 12; ++k) {
        accents += {char(0xC3), char(0xA9)};
        marked += "e" + acute;
    }
    for (const auto& title : {accents, marked}) {
        const auto whole = text.width(*size, title);
        std::size_t elided = 0;
        for (float width = text.width(*size, ellipsis_text); width < whole; width += 1) {
            const auto line = text.elide(*size, title, width);
            check(valid_utf8(line), "elision cut a UTF-8 sequence");
            check(line.size() >= ellipsis_text.size() &&
                line.compare(line.size() - ellipsis_text.size(), ellipsis_text.size(), ellipsis_text) == 0,
                "a title wider than its box was not elided");
            check(text.width(*size, line) <= width, "the elided line is wider than its box");
            check(occurrences(line, "e") == occurrences(line, acute), "elision separated a mark from its base");
            ++elided;
        }
        check(elided > 20 && text.elide(*size, title, whole) == title, "the sweep did not cover the title");
    }
    canvas.set_layer("a", 0, layer_of({text_item("accents", 20, 20, 70, 40, accents, 12),
        text_item("marked", 20, 60, 70, 80, marked, 12), text_item("empty", 20, 100, 140, 120, "", 12)}));
    h.frame();
    const auto pixels = h.pixels();
    const auto background = h.theme_color("editor.background");
    for (const int top : {20, 60}) {
        const auto run = ink(pixels, 0, top - 10, 640, top + 30, background);
        check(run.count > 20 && run.left >= 20 && run.right < 70, "an elided multi-byte run left its rectangle");
    }
    check(canvas.stats().strings_generated == 2, "empty text generated a string");
    for (int y = 90; y < 130; ++y)
        for (int x = 0; x < 640; ++x)
            check(same_rgb(pixel_at(pixels, 640, x, y), pixel_at(before, 640, x, y)), "empty text drew");
    check(h.log.empty(), "RmlUi logged a message");
}

std::string utf8(char32_t c) {
    if (c < 0x80) return std::string(1, static_cast<char>(c));
    if (c < 0x800) return {static_cast<char>(0xC0 | (c >> 6)), static_cast<char>(0x80 | (c & 0x3F))};
    if (c < 0x10000)
        return {static_cast<char>(0xE0 | (c >> 12)), static_cast<char>(0x80 | ((c >> 6) & 0x3F)),
            static_cast<char>(0x80 | (c & 0x3F))};
    return {static_cast<char>(0xF0 | (c >> 18)), static_cast<char>(0x80 | ((c >> 12) & 0x3F)),
        static_cast<char>(0x80 | ((c >> 6) & 0x3F)), static_cast<char>(0x80 | (c & 0x3F))};
}

// Every elision cut starts a code point, and none separates U+0301 COMBINING ACUTE ACCENT, U+FE0F VARIATION
// SELECTOR-16 or U+200D ZERO WIDTH JOINER from the code point before it; every other code point start is a cut.
void elision_cuts_keep_attached_code_points() {
    const std::vector<char32_t> code_points{U'a', 0x0301, U'b', 0x2764, 0xFE0F, U' ', 0x1F469, 0x200D, 0x1F4BB, 0xE9,
        U'e', 0x0301, 0x0301, U'z', 0x200D, 0xFE0F, U'!'};
    std::string text;
    std::vector<std::size_t> starts;
    std::set<std::size_t> attached;
    for (const auto c : code_points) {
        if (c == 0x0301 || c == 0xFE0F || c == 0x200D) attached.insert(text.size());
        starts.push_back(text.size());
        text += utf8(c);
    }
    const auto cuts = elision_cuts(text);
    check(std::is_sorted(cuts.begin(), cuts.end()) && !cuts.empty() && cuts.front() == 0, "the cuts do not start at 0");
    for (const auto cut : cuts) {
        check(std::find(starts.begin(), starts.end(), cut) != starts.end(),
            "a cut is not at the start of a code point");
        check(!attached.count(cut), "a cut sits before U+0301, U+FE0F or U+200D");
    }
    for (const auto start : starts)
        check(attached.count(start) || std::find(cuts.begin(), cuts.end(), start) != cuts.end(),
            "a code point that attaches to nothing is not a cut");
    check(elision_cuts("").size() == 1 && elision_cuts("ab").size() == 2, "plain text cuts are wrong");
}

// Once eight sizes from 40 px up are kept, an item asking for 8 dp draws at 40 px. Its glyphs then reach across the
// tile boundary at content y = 512 further than its own size would, and must draw as the same item inside one tile.
void fallback_text_reaches_across_tile_edges() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> big;
    for (int k = 0; k < 8; ++k) big.push_back(text_item("big" + std::to_string(k), 400, 330, 620, 370, "A", 40.f + k));
    canvas.set_layer("big", 0, layer_of(std::move(big)));
    canvas.set_layer("small", 1, layer_of({text_item("small", 20, 495, 240, 495, "Clip gyp", 8)}));
    canvas.set_view({{0, 300}, 1, 1});
    h.frame();
    check(canvas.stats().text_sizes == 8 && canvas.stats().text_size_fallbacks > 0, "the small item did not fall back");
    const auto background = h.theme_color("editor.background");
    check(ink(h.pixels(), 10, 213, 250, 240, background).count > 0, "the fallback text does not cross the boundary");
    const auto crossing = crop(h.pixels(), 10, 150, 240, 90);
    canvas.set_layer("small", 1, layer_of({text_item("small", 20, 295, 240, 295, "Clip gyp", 8)}));
    canvas.set_view({{0, 100}, 1, 1});
    h.frame();
    check(crop(h.pixels(), 10, 150, 240, 90) == crossing, "the fallback text was cut at the tile boundary");
    check(h.log.empty(), "RmlUi logged a message");
}

std::size_t items_built_beside_text(CanvasHarness& h, float size_dp) {
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto items = *grid_layer("r", 100, 50);
    items.push_back(text_item("t", 10, 10, 200, 40, "Clip", size_dp));
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    return canvas.stats().items_built;
}

// A huge size_dp draws at canvas_max_text_px, so it widens its layer's tile queries no more than 96 px does.
void huge_text_keeps_tile_queries_small() {
    CanvasHarness h(1, 640, 400);
    const auto clamped = items_built_beside_text(h, 96);
    check(clamped > 0 && items_built_beside_text(h, 1e5f) == clamped, "a huge text size widened the tile queries");
    check(h.log.empty(), "RmlUi logged a message");
}

// Limits the scene's build passes for one test.
struct BuildPasses {
    int saved = canvas_build_passes;
    explicit BuildPasses(int passes) { canvas_build_passes = passes; }
    ~BuildPasses() { canvas_build_passes = saved; }
    BuildPasses(const BuildPasses&) = delete;
    BuildPasses& operator=(const BuildPasses&) = delete;
};

// With one build pass, the tile whose atlas changed during the frame is left for the next frame, which the canvas asks
// its context for; that frame draws it as a fresh canvas does.
void stale_tiles_ask_for_another_frame() {
    CanvasHarness h(1, 640, 400);
    const BuildPasses passes(1);
    const auto first = layer_of({text_item("abc", 20, 20, 140, 40, "abc", 12)});
    const auto second = layer_of({text_item("new", 540, 20, 620, 40, latin_text, 12)});
    std::vector<std::uint8_t> settled;
    {
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, first);
        h.frame();
        check(canvas.stats().deferred_tiles == 0 && h.context().GetNextUpdateDelay() > 0,
            "a settled frame asked for another");
        canvas.set_layer("b", 1, second);
        h.frame();
        check(canvas.stats().deferred_tiles == 1, "the stale tile was not left for the next frame");
        check(h.context().GetNextUpdateDelay() == 0, "the canvas did not ask for another frame");
        h.frame();
        check(canvas.stats().deferred_tiles == 0 && canvas.stats().tiles_built == 1,
            "the next frame did not build the deferred tile");
        settled = h.pixels();
    }
    Canvas fresh(h.body(), "fresh");
    fill_frame(h, fresh);
    fresh.set_layer("a", 0, first);
    fresh.set_layer("b", 1, second);
    h.frame();
    h.frame();
    check(h.pixels() == settled, "the deferred tile differs from a fresh canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

// Glyphs added to the face from outside the canvas, between frames, regenerate its atlas; the next frame rebuilds the
// tile and draws as a fresh canvas does.
void outside_glyphs_refresh_built_tiles() {
    CanvasHarness h(1, 640, 400);
    const auto layer = layer_of({text_item("abc", 20, 20, 140, 40, "abc", 12)});
    std::vector<std::uint8_t> refreshed;
    {
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, layer);
        h.frame();
        auto* engine = Rml::GetFontEngineInterface();
        const auto face = face_at(h, 12);
        const auto version = engine->GetVersion(face);
        const Rml::String language;
        engine->GetStringWidth(face, latin_text, Rml::TextShapingContext{language});
        Rml::TexturedMeshList meshes;
        engine->GenerateString(h.context().GetRenderManager(), face, engine->PrepareFontEffects(face, {}), latin_text,
            {0, 0}, Rml::ColourbPremultiplied(255, 255), 1, Rml::TextShapingContext{language}, meshes);
        check(engine->GetVersion(face) != version, "the outside glyphs did not change the face's version");
        h.frame();
        check(canvas.stats().tiles_built == 1, "the tile built against the old atlas was not rebuilt");
        refreshed = h.pixels();
        check(ink(refreshed, 20, 20, 140, 40, h.theme_color("editor.background")).count > 10,
            "the rebuilt tile drew no glyphs");
    }
    Canvas fresh(h.body(), "fresh");
    fill_frame(h, fresh);
    fresh.set_layer("a", 0, layer);
    h.frame();
    check(h.pixels() == refreshed, "the rebuilt tile differs from a fresh canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

// The source color drawn over the background, as the premultiplied blend gives it.
Rgba over(const Rgba& source, const Rgba& background) {
    Rgba out{};
    for (int c = 0; c < 3; ++c)
        out[c] = static_cast<std::uint8_t>(std::lround(source[c] * (source[3] / 255.0) +
            background[c] * (1 - source[3] / 255.0)));
    out[3] = 255;
    return out;
}

bool close_rgb(const Rgba& a, const Rgba& b, int tolerance = 1) {
    for (int c = 0; c < 3; ++c)
        if (std::abs(int(a[c]) - int(b[c])) > tolerance) return false;
    return true;
}

// A Rect in a tile that was built, then left the view but stayed retained, takes the new theme's color in the first
// frame that shows it again; the swap rebuilds every visible tile once and nothing on the frames after it.
void theme_change_reaches_offscreen_tiles() {
    CanvasHarness h(1, 1600, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.set_theme(BuiltinTheme::Dark2026);
    // The far Rect lies in tile 5 alone, which stays retained while the view at origin 0 shows tiles -1 to 3.
    canvas.set_layer("a", 0, layer_of({rect("near", 10, 10, 110, 50, "charts.blue"),
        rect("far", 3010, 10, 3060, 50, "charts.blue")}));
    h.frame();
    const auto dark = h.theme_color("charts.blue");
    check(same_rgb(h.pixel(60, 30), dark), "the near Rect did not draw");
    CanvasView there;
    there.origin.x = 2500;
    canvas.set_view(there);
    h.frame();
    check(same_rgb(h.pixel(535, 30), dark), "the far Rect did not draw");
    canvas.set_view({});
    h.frame();
    h.frame();
    check(canvas.stats().tiles_built == 0, "a frame without a change rebuilt tiles");
    h.set_theme(BuiltinTheme::Light2026);
    const auto light = h.theme_color("charts.blue");
    check(!same_rgb(light, dark), "the fixture themes share charts.blue");
    h.frame();
    const auto near = h.pixel(60, 30);
    const auto swap = canvas.stats();
    h.frame();
    const auto idle = canvas.stats();
    canvas.set_view(there);
    h.frame();
    check(same_rgb(h.pixel(535, 30), light), "the off-screen tile kept the previous theme's color");
    check(same_rgb(near, light), "the visible Rect kept the previous theme's color");
    check(swap.tiles_built == swap.visible_tiles && swap.colors_resolved == 3,
        "the theme change did not rebuild each visible tile once");
    check(idle.tiles_built == 0 && idle.colors_resolved == 3, "a frame after the theme change rebuilt tiles");
    check(h.log.empty(), "RmlUi logged a message");
}

// A filled item draws a 1 dp contrastBorder outline inside its edge, and a selected one contrastActiveBorder, only when
// the theme gives those colors, which no built-in theme without high contrast does.
void high_contrast_outlines_items() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto rounded = shape("round", CanvasShape::RoundedRect, {{410, 10}, {510, 50}}, "charts.blue");
    rounded.radius_dp = 6;
    canvas.set_layer("a", 0, layer_of({rect("plain", 10, 10, 110, 50, "charts.blue"),
        rect("chosen", 210, 10, 310, 50, "charts.blue"), rounded}));
    canvas.set_selection({"chosen"});
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::Light2026}) {
        h.set_theme(theme);
        check(h.theme_color("contrastBorder")[3] == 0 && h.theme_color("contrastActiveBorder")[3] == 0,
            "a theme without high contrast sets a contrast border");
        h.frame();
        const auto blue = h.theme_color("charts.blue");
        for (const auto& [x, y] : {std::pair<int, int>{10, 30}, {109, 30}, {60, 10}, {60, 49}, {210, 30}, {309, 30},
                 {260, 10}, {11, 30}, {411, 30}})
            check(same_rgb(h.pixel(x, y), blue), "an item without high contrast is outlined");
    }
    h.set_theme(BuiltinTheme::HighContrastDark);
    h.frame();
    const auto blue = h.theme_color("charts.blue"), border = h.theme_color("contrastBorder");
    const auto active = h.theme_color("contrastActiveBorder");
    check(border[3] == 255 && active[3] == 255 && !same_rgb(border, blue) && !same_rgb(active, blue) &&
        !same_rgb(border, active), "the high contrast fixture colors do not differ");
    for (const auto& [x, y] : {std::pair<int, int>{10, 30}, {109, 30}, {60, 10}, {60, 49}})
        check(same_rgb(h.pixel(x, y), border), "a filled Rect has no contrastBorder outline");
    for (const auto& [x, y] : {std::pair<int, int>{210, 30}, {309, 30}, {260, 10}, {260, 49}})
        check(same_rgb(h.pixel(x, y), active), "a selected Rect has no contrastActiveBorder outline");
    check(same_rgb(h.pixel(11, 30), blue) && same_rgb(h.pixel(60, 11), blue) && same_rgb(h.pixel(211, 30), blue),
        "the outline is wider than 1 dp");
    check(close_rgb(h.pixel(410, 30), border, 8) && same_rgb(h.pixel(412, 30), blue),
        "a filled RoundedRect has no contrastBorder outline");
    check(h.log.empty(), "RmlUi logged a message");
}

// A selected Rect draws in its selected fill in the next frame, and only its tile rebuilds.
void selection_uses_selected_colors() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.set_theme(BuiltinTheme::Dark2026);
    auto chosen = rect("r", 10, 10, 110, 50, "charts.blue");
    chosen.style.selected_fill = "list.activeSelectionBackground";
    canvas.set_layer("a", 0, layer_of({chosen, rect("other", 540, 10, 600, 50, "charts.blue")}));
    h.frame();
    const auto blue = h.theme_color("charts.blue"), background = h.theme_color("editor.background");
    const auto selected = over(h.theme_color("list.activeSelectionBackground"), background);
    check(same_rgb(h.pixel(60, 30), blue) && !close_rgb(selected, blue, 8), "the fixture colors do not differ");
    canvas.set_selection({"r"});
    h.frame();
    check(close_rgb(h.pixel(60, 30), selected), "the selected Rect did not take its selected fill");
    check(same_rgb(h.pixel(570, 30), blue), "the other Rect changed");
    check(canvas.stats().tiles_built == 1, "the selection did not rebuild exactly its tile");
    check(h.log.empty(), "RmlUi logged a message");
}

void literal_canvas_colors() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.set_theme(BuiltinTheme::Dark2026);
    auto item = rect("literal", 10, 10, 120, 90, "charts.blue");
    item.style.fill_rgba = Color{200, 80, 40, 128};
    item.style.stroke_rgba = Color{15, 25, 35, 255};
    item.style.stroke_dp = 4;
    item.style.selected_fill = "charts.red";
    item.style.selected_stroke = "charts.yellow";
    item.style.selected_stroke_rgba = Color{35, 25, 15, 255};
    canvas.set_layer("items", 0, layer_of({item}));
    h.frame();
    const auto background = h.theme_color("editor.background");
    check(close_rgb(h.pixel(60, 40), over({200, 80, 40, 128}, background)), "literal fill was not premultiplied");
    check(same_rgb(h.pixel(11, 40), {15, 25, 35, 255}), "literal stroke did not draw");
    canvas.set_selection({"literal"});
    h.frame();
    check(same_rgb(h.pixel(60, 40), h.theme_color("charts.red")), "selected fill did not fall back to the theme");
    check(same_rgb(h.pixel(11, 40), {35, 25, 15, 255}), "selected literal stroke did not win");
    item.style.selected_fill_rgba = Color{36, 48, 60, 255};
    canvas.set_layer("items", 0, layer_of({item}));
    h.set_theme(BuiltinTheme::HighContrastDark);
    h.frame();
    check(same_rgb(h.pixel(60, 40), {36, 48, 60, 255}), "selected literal fill did not win");
    check(same_rgb(h.pixel(10, 40), h.theme_color("contrastActiveBorder")), "literal fill lost contrast outline");
}

void concave_canvas_polygon_with_holes() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto area = shape("area", CanvasShape::Polygon,
        {{450, 20}, {600, 20}, {600, 100}, {540, 100}, {540, 220}, {450, 220}}, {}, {}, 4);
    area.holes = {{{490, 40}, {530, 40}, {530, 80}, {490, 80}}};
    area.style.fill_rgba = Color{24, 180, 52, 255};
    area.style.stroke_rgba = Color{200, 45, 25, 255};
    canvas.set_layer("items", 0, layer_of({area}));
    h.frame();
    const auto background = h.theme_color("editor.background");
    check(same_rgb(h.pixel(474, 60), {24, 180, 52, 255}), "left tile is missing polygon fill");
    check(same_rgb(h.pixel(554, 60), {24, 180, 52, 255}), "right tile is missing polygon fill");
    check(same_rgb(h.pixel(510, 60), background), "polygon drew through its hole");
    check(same_rgb(h.pixel(550, 150), background), "polygon drew through its concave corner");
    check(same_rgb(h.pixel(510, 40), {200, 45, 25, 255}), "hole outline did not draw");
    check(same_rgb(h.pixel(450, 60), {200, 45, 25, 255}), "outer outline did not draw");
    check(canvas.hit({554, 60}) == std::optional<std::string>("area"), "polygon interior did not hit");
    check(!canvas.hit({510, 60}) && !canvas.hit({490, 60}) && !canvas.hit({550, 150}),
        "hit test accepted a hole or concave corner");
    check(canvas.item_bounds("area")->x <= 450 && canvas.item_bounds("area")->width >= 150,
        "polygon bounds do not cover the outer ring");
}

void canvas_fills_polygon_with_collinear_hole_bridges() {
    CanvasHarness h(1, 160, 160);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto area = shape("area", CanvasShape::Polygon,
        {{0, 0}, {100, 0}, {100, 100}, {0, 100}}, {}, {}, 0);
    area.holes = {{{50, 35}, {57, 35}, {57, 39}, {50, 39}},
        {{61, 39}, {67, 39}, {67, 44}, {61, 44}}};
    const Color fill{24, 180, 52, 255};
    area.style.fill_rgba = fill;
    canvas.set_layer("items", 0, layer_of({area}));
    h.frame();
    const auto background = h.theme_color("editor.background");
    check(same_rgb(h.pixel(59, 39), fill) && same_rgb(h.pixel(89, 89), fill), "polygon remains filled");
    check(same_rgb(h.pixel(53, 36), background) && same_rgb(h.pixel(64, 41), background), "both holes remain clear");
    check(canvas.hit({59, 39}) == std::optional<std::string>("area") &&
        !canvas.hit({53, 36}) && !canvas.hit({64, 41}), "hit testing agrees with the fill");
}

std::vector<CanvasItem> ratio_scene() {
    auto rounded = shape("round", CanvasShape::RoundedRect, {{150, 20}, {260, 60}}, "charts.green", "charts.red", 2);
    rounded.radius_dp = 8;
    auto marker = shape("key", CanvasShape::Marker, {{300, 40}}, "charts.yellow");
    marker.size_dp = 14;
    return {rect("box", 20.25, 20.5, 120.75, 60, "charts.blue"), rounded, marker,
        shape("line", CanvasShape::Polyline, {{20, 100}, {200, 130}, {300, 90}}, {}, "charts.orange", 1.5f),
        text_item("label", 20, 150, 300, 180, "Clip 12", 12)};
}

// A canvas drawn at ratio 1 and then switched to 2 draws what a canvas created at 2 draws, and keeps only the sizes
// the new ratio uses.
void dp_change_matches_a_fresh_canvas() {
    const auto draw = [](bool switched) {
        CanvasHarness h(switched ? 1.f : 2.f, 640, 400);
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, layer_of(ratio_scene()));
        h.frame();
        if (switched) {
            check(canvas.stats().text_sizes == 1, "the first ratio did not draw the text");
            h.set_dp_ratio(2);
            h.frame();
        }
        check(canvas.stats().text_sizes == 1, "the new ratio kept the previous ratio's text sizes");
        check(canvas.stats().strings_generated == 1, "the text was not generated at the new ratio");
        auto pixels = h.pixels();
        check(h.log.empty(), "RmlUi logged a message");
        return pixels;
    };
    const auto switched = draw(true);
    const auto fresh = draw(false);
    check(switched == fresh, "a ratio change differs from a canvas created at the new ratio");
}

// Zooming x through 100 scales never creates a text size, and each frame builds at most twice the items its visible
// tiles show: an item counts once in every visible tile whose own rectangle it meets, and the tiles' queries, grown by
// the text's size, may add the items next to them. The items start 20 dp right of and below content 0, beyond the
// reach of the tiles left of and above them.
void zooming_creates_no_text_sizes() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (int row = 0; row < 10; ++row)
        for (int column = 0; column < 50; ++column) {
            const auto id = std::to_string(row) + "-" + std::to_string(column);
            const double x0 = 20 + 40.0 * column, y0 = 20 + 36.0 * row;
            auto clip = shape("clip" + id, CanvasShape::RoundedRect, {{x0, y0}, {x0 + 30, y0 + 30}}, "charts.blue");
            clip.radius_dp = 4;
            items.push_back(std::move(clip));
            items.push_back(text_item("label" + id, x0 + 2, y0, x0 + 30, y0 + 30, "Clip " + id, 11));
        }
    const auto layer = layer_of(items);
    canvas.set_layer("a", 0, layer);
    CanvasView view;
    const double tile = canvas_tile_px, margin = canvas_cull_margin;
    for (int frame = 0; frame <= 100; ++frame) {
        if (frame > 0) view.zoom_x_at(20, 1.05);
        canvas.set_view(view);
        h.frame();
        const auto& stats = canvas.stats();
        check(stats.text_sizes == 1 && stats.text_size_fallbacks == 0, "zooming created a text size");
        // The visible tiles as the canvas finds them at ratio 1, with its content box at the frame's origin.
        const double base_x = std::round(-view.origin.x * view.scale_x);
        const double base_y = std::round(-view.origin.y * view.scale_y);
        const auto i0 = std::floor((-base_x - margin) / tile), i1 = std::floor((640 - base_x + margin) / tile);
        const auto j0 = std::floor((-base_y - margin) / tile), j1 = std::floor((400 - base_y + margin) / tile);
        check(stats.visible_tiles == static_cast<std::size_t>((i1 - i0 + 1) * (j1 - j0 + 1)),
            "the fixture does not find the canvas's visible tiles");
        std::size_t shown = 0;
        for (auto i = i0; i <= i1; ++i)
            for (auto j = j0; j <= j1; ++j) {
                const ContentRect cell{i * tile / view.scale_x, j * tile / view.scale_y, (i + 1) * tile / view.scale_x,
                    (j + 1) * tile / view.scale_y};
                for (const auto& item : *layer)
                    if (item.points[0].x < cell.right && item.points[1].x > cell.left &&
                            item.points[0].y < cell.bottom && item.points[1].y > cell.top)
                        ++shown;
            }
        check(shown > 0 && stats.items_built <= 2 * shown, "a zoom frame built more than twice the items it shows");
        check(stats.items_built < layer->size(), "a zoom frame built every item");
    }
    check(h.log.empty(), "RmlUi logged a message");
}

// The string a variable holds on the body, as written.
std::string variable_text(CanvasHarness& h, const std::string& id) {
    std::string name = "--vscode-";
    for (const char c : id) name += c == '.' ? '-' : c;
    const auto* property = h.body().GetProperty(name);
    return property ? property->ToString() : std::string();
}

// An ID the theme leaves unset, a variable whose value is not a color and a document without the theme's variables
// draw nothing and log nothing; a host's own value for a variable draws in the frame that sets it.
void theme_colors_fall_back_to_transparent() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.set_theme(BuiltinTheme::Dark2026);
    h.frame();
    std::string unset;
    for (const auto& id : vscode_color_registry().ids())
        if (variable_text(h, id) == "#00000000") {
            unset = id;
            break;
        }
    check(!unset.empty(), "the theme sets every color");
    canvas.set_layer("a", 0, layer_of({rect("unset", 10, 10, 110, 50, unset), rect("odd", 210, 10, 310, 50,
        "charts.red")}));
    h.body().SetProperty("--vscode-charts-red", "12px");
    h.frame();
    const auto background = h.theme_color("editor.background");
    check(same_rgb(h.pixel(60, 30), background), "an unset color drew");
    check(same_rgb(h.pixel(260, 30), background), "a value that is not a color drew");
    check(canvas.stats().vertices_built == 0, "transparent items built vertices");
    check(canvas.stats().colors_resolved == 4, "the frame did not read each color in use once");
    h.body().SetProperty("--vscode-charts-red", "rgb(10, 200, 30)");
    h.frame();
    check(same_rgb(h.pixel(260, 30), Rgba{10, 200, 30, 255}), "the host's value for a variable did not draw");
    h.body().RemoveProperty("--vscode-charts-red");
    h.frame();
    check(same_rgb(h.pixel(260, 30), h.theme_color("charts.red")), "removing the host's value kept it");
    auto* bare = h.context().LoadDocumentFromMemory("<rml><body></body></rml>");
    check(bare != nullptr, "the bare document did not load");
    bare->Show();
    {
        Canvas outside(*bare, "bare");
        outside.element()->SetProperty("width", "200px");
        outside.element()->SetProperty("height", "100px");
        outside.set_layer("a", 0, layer_of({rect("r", 10, 10, 110, 50, "charts.blue")}));
        h.frame();
        check(outside.stats().tiles_built > 0 && outside.stats().vertices_built == 0,
            "a document without the theme's variables drew a color");
        check(outside.stats().colors_resolved == 3, "the bare canvas did not read each color in use once");
    }
    bare->Close();
    h.frame();
    check(h.log.empty(), "RmlUi logged a message");
}

// A theme sheet swap that changes no color in use rebuilds nothing; one that changes a used color rebuilds every
// visible tile once, shapes and text alike, in the frame of the swap.
void theme_swaps_rebuild_only_for_used_colors() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.set_theme(BuiltinTheme::Dark2026);
    canvas.set_layer("a", 0, layer_of({rect("r", 10, 10, 110, 50, "charts.blue"),
        text_item("t", 10, 60, 300, 90, "Clip", 14, "charts.blue")}));
    h.frame();
    const auto before = h.pixels();
    h.workbench().set_color_customizations({{"charts.purple", ThemeColor{10, 20, 30, 1}}});
    h.frame();
    check(canvas.stats().tiles_built == 0 && canvas.stats().strings_generated == 0,
        "a swap that changes no used color rebuilt tiles");
    check(canvas.stats().colors_resolved == 3, "the frame did not read each color in use once");
    check(h.pixels() == before, "a swap that changes no used color changed the canvas");
    h.workbench().set_color_customizations({{"charts.blue", ThemeColor{200, 40, 60, 1}}});
    h.frame();
    const auto& stats = canvas.stats();
    check(stats.tiles_built == stats.visible_tiles && stats.strings_generated == 1,
        "a swap that changes a used color did not rebuild every visible tile once");
    const auto pixels = h.pixels();
    check(same_rgb(pixel_at(pixels, 640, 60, 30), Rgba{200, 40, 60, 255}), "the Rect kept the previous color");
    // The glyphs' edges blend with the background, so every pixel of the run clearly off the background is red where
    // it was blue.
    const auto background = h.theme_color("editor.background");
    std::size_t inked = 0, recolored = 0;
    for (int y = 60; y < 90; ++y)
        for (int x = 10; x < 300; ++x) {
            const auto p = pixel_at(pixels, 640, x, y);
            if (close_rgb(p, background, 8)) continue;
            ++inked;
            if (p[0] > p[1] && p[0] > p[2]) ++recolored;
        }
    check(inked > 20 && recolored == inked, "the text kept the previous color");
    h.frame();
    check(canvas.stats().tiles_built == 0, "a frame after the swap rebuilt tiles");
    // A color that comes into use with a new layer is read without counting as a change, so the other layer keeps its
    // tiles; one that leaves use with its layer is no longer read.
    canvas.set_layer("playhead", 1, layer_of({rect("p", 200, 0, 202, 400, "charts.orange")}));
    h.frame();
    check(canvas.stats().tiles_built == canvas.stats().visible_tiles && canvas.stats().colors_resolved == 4,
        "a new layer's color rebuilt the other layer's tiles");
    check(canvas.remove_layer("playhead"), "the playhead layer was not removed");
    h.frame();
    check(canvas.stats().tiles_built == 0 && canvas.stats().colors_resolved == 3,
        "a removed layer's color is still read");
    check(h.log.empty(), "RmlUi logged a message");
}

std::size_t substitution_errors(const CanvasHarness& h) {
    return static_cast<std::size_t>(std::count_if(h.log.begin(), h.log.end(), [](const std::string& message) {
        return message.find("Invalid substitution") != std::string::npos;
    }));
}

// The theme sheet followed by a host's own rules, as one new style sheet container.
void use_host_sheet(CanvasHarness& h, const std::string& rules) {
    auto styles = Rml::Factory::InstanceStyleSheetString(h.workbench().theme_stylesheet() + rules);
    check(styles != nullptr, "the host sheet did not load");
    h.body().GetOwnerDocument()->SetStyleSheetContainer(std::move(styles));
}

// A host variable that cannot be resolved draws transparent and logs RmlUi's substitution error once per sheet, not
// once per frame; a sheet that fixes it recolors the next frame.
void broken_variables_log_once_per_sheet() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("r", 10, 10, 110, 50, "charts.blue")}));
    h.frame();
    const auto background = h.theme_color("editor.background");
    use_host_sheet(h, "body { --vscode-charts-blue: var(--undefined); }");
    for (int k = 0; k < 10; ++k) h.frame();
    check(substitution_errors(h) == 1, "a broken variable logged more than once for one sheet");
    check(same_rgb(h.pixel(60, 30), background), "a broken variable drew a color");
    check(canvas.stats().colors_resolved == 2, "the frame read the broken variable again");
    use_host_sheet(h, "body { --vscode-charts-blue: rgb(10, 200, 30); }");
    h.frame();
    check(same_rgb(h.pixel(60, 30), Rgba{10, 200, 30, 255}), "the fixed sheet did not recolor the next frame");
    use_host_sheet(h, "body { --vscode-charts-blue: var(--undefined); }");
    for (int k = 0; k < 10; ++k) h.frame();
    check(substitution_errors(h) == 2, "a second broken sheet did not log once");
    check(same_rgb(h.pixel(60, 30), background), "a broken variable kept the previous color");
    check(substitution_errors(h) == h.log.size(), "RmlUi logged another message");
}

// ids() dedupes in one step per ID it examines, not one per distinct ID already found.
void color_ids_dedupe_in_linear_steps() {
    const auto& all = vscode_color_registry().ids();
    check(all.size() > 100, "the registry is smaller than the fixture assumes");
    std::vector<CanvasItem> items;
    for (std::size_t k = 0; k < 2000; ++k) {
        auto item = rect("r" + std::to_string(k), 0, 0, 1, 1, all[k % 100]);
        item.style.stroke = all[(k + 1) % 100];
        items.push_back(std::move(item));
    }
    canvas_color_id_steps = 0;
    const auto ids = CanvasTheme::ids(items);
    check(ids.size() == 100 && std::is_sorted(ids.begin(), ids.end()), "ids() did not return the distinct IDs sorted");
    check(canvas_color_id_steps == 4000, "ids() took more than one step per ID");
}

using Events = std::vector<CanvasEvent>;

bool close(double a, double b) { return std::abs(a - b) < 1e-3; }

bool same_point(CanvasPoint a, CanvasPoint b) { return a.x == b.x && a.y == b.y; }

std::vector<CanvasEventType> types(const Events& events) {
    std::vector<CanvasEventType> out;
    for (const auto& event : events) out.push_back(event.type);
    return out;
}

CanvasItem marker(std::string id, double x, double y, float size_dp, std::string fill = "charts.blue") {
    auto item = shape(std::move(id), CanvasShape::Marker, {{x, y}}, std::move(fill));
    item.size_dp = size_dp;
    return item;
}

CanvasItem widget_item(std::string id, double x0, double y0, double x1, double y1) {
    auto item = rect(std::move(id), x0, y0, x1, y1, "charts.blue");
    item.widget = true;
    return item;
}

// Moves the pointer to a framebuffer pixel, as GlfwInput does.
void move_to(CanvasHarness& h, double x, double y) {
    h.context().ProcessMouseMove(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)), 0);
}

void click(CanvasHarness& h, int button = 0, int modifiers = 0) {
    h.context().ProcessMouseButtonDown(button, modifiers);
    h.context().ProcessMouseButtonUp(button, modifiers);
}

using Type = CanvasEventType;

// The queued events without Move and Focus, for the cases about presses, wheels and keys.
Events presses(Canvas& canvas) {
    auto events = canvas.take_events();
    events.erase(std::remove_if(events.begin(), events.end(), [](const CanvasEvent& event) {
        return event.type == Type::Move || event.type == Type::Focus;
    }), events.end());
    return events;
}

void pixel_snapping_aligns_shapes_and_text() {
    CanvasHarness h(2, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    h.frame();
    const Rml::String language;
    const auto ellipsis = Rml::GetFontEngineInterface()->GetStringWidth(face_at(h, 24), ellipsis_text,
        Rml::TextShapingContext{language});
    // Half-pixel edges, a diamond centred just before a tile boundary and a label just short of its ellipsis.
    auto clip = shape("clip", CanvasShape::RoundedRect, {{239.75, 20.25}, {271.75, 39.75}}, "charts.blue");
    clip.radius_dp = 3;
    auto key = marker("key", 255.75, 59.75, 8);
    auto label = text_item("label", 240, 80, 240 + (ellipsis - 0.25) / 2, 100, "A long label", 12);
    const auto draw = [&] {
        canvas.set_layer("a", 0, layer_of({clip, key, label}));
        h.frame();
        return h.pixels();
    };
    const auto background = h.theme_color("editor.background");
    check(ink(draw(), 470, 150, 560, 210, background).count == 0 && canvas.item_bounds("clip")->x == 239.75 &&
        canvas.item_bounds("key")->x == 251.75, "an unaligned item lost its fractional placement");
    clip.pixel_snap = key.pixel_snap = label.pixel_snap = true;
    const auto pixels = draw();
    const auto box = canvas.item_bounds("clip"), diamond = canvas.item_bounds("key");
    check(box && box->x == 240 && box->y == 20.5 && box->width == 32 && box->height == 19.5 &&
        diamond && diamond->x == 252 && diamond->y == 56, "pixel snapping did not align the shape bounds");
    check(!canvas.hit({239.875, 30}) && canvas.hit({271.875, 30}).value_or("") == "clip" &&
        !canvas.hit({240.125, 20.625}) && canvas.hit({262.875, 60}).value_or("") == "key",
        "picking did not follow the snapped rounded corners and diamond");
    check(ink(pixels, 470, 150, 560, 210, background).count > 0, "the aligned label did not fit its ellipsis");
    label.pixel_snap = false;
    clip.points = {{240, 20.5}, {272, 40}};
    key.points = {{256, 60}};
    label.points[1].x = 240 + ellipsis / 2.0;
    check(crop(pixels, 470, 30, 90, 180) == crop(draw(), 470, 30, 90, 180),
        "snapping differs from aligning the shapes and text to whole pixels");
    check(h.log.empty(), "RmlUi logged a message");
}

void snapped_ink_follows_the_shape_across_tiles() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    const Rgba black{0, 0, 0, 255}, blue{0, 0, 255, 255}, fill{255, 0, 0, 128}, stroke{0, 255, 0, 128};
    for (const bool outlined : {false, true}) {
        std::vector<CanvasItem> items;
        const auto pair = [&](int x, int y, const Rgba& back) {
            const auto id = std::to_string(x);
            auto paper = rect("back" + id, x - 12, y - 2, x + 34, y + 40, {});
            paper.style.fill_rgba = back;
            auto box = shape("box" + id, CanvasShape::RoundedRect, {{double(x), double(y)}, {x + 32.0, y + 16.0}}, {});
            box.radius_dp = 2;
            auto key = marker("key" + id, x - 3, y + 32, 9);
            for (auto* item : {&box, &key}) {
                item->pixel_snap = true;
                item->style.fill_rgba = fill;
                if (outlined) item->style.stroke_rgba = stroke;
            }
            items.push_back(std::move(paper));
            items.push_back(std::move(box));
            items.push_back(std::move(key));
        };
        pair(100, 40, black);
        pair(511, 139, black); // The tile boundary cuts the corner and the diamond's right tip.
        pair(260, 240, blue);
        canvas.set_layer("a", 0, layer_of(std::move(items)));
        h.frame();
        const auto pixels = h.pixels();
        check(crop(pixels, 88, 38, 46, 42) == crop(pixels, 499, 137, 46, 42),
            "translating a snapped shape across a tile changed its pixels");
        const auto at = [&](int x, int y) { return pixel_at(pixels, 640, x, y); };
        const auto body = over(fill, black), rim = outlined ? over(stroke, body) : body;
        check(close_rgb(at(110, 48), body) && close_rgb(at(97, 72), body) && close_rgb(at(110, 40), rim),
            "the snapped fill or inside stroke lost its alpha");
        const int c = outlined ? 1 : 0;
        check(at(100, 40)[c] > 0 && at(100, 40)[c] < at(101, 40)[c] && at(101, 40)[c] < rim[c] &&
            at(101, 40) == at(100, 41) && at(100, 40) == at(131, 55), "a rounded corner lost its feather");
        const auto tip = at(101, 72), edge = at(100, 72);
        const auto rgba = [](const Rgba& p) {
            return std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," +
                std::to_string(p[3]);
        };
        const std::string kind = outlined ? "outlined diamond" : "filled diamond";
        if (!(tip[c] > 0 && tip[c] < edge[c] && edge[c] < rim[c]))
            throw std::runtime_error(kind + " lost its feather: tip " + rgba(tip) + ", edge " + rgba(edge) +
                ", full " + rgba(rim));
        for (int y = -6; y < 6; ++y)
            for (int x = -6; x < 6; ++x) {
                const int d = (std::abs(2 * x + 1) + std::abs(2 * y + 1)) / 2;
                const auto expected = d > 5 ? black : at(96 + d, 72);
                const auto actual = at(97 + x, 72 + y);
                if (actual != expected)
                    throw std::runtime_error(kind + " at (" + std::to_string(97 + x) + "," + std::to_string(72 + y) +
                        ") has " + rgba(actual) + ", expected " + rgba(expected) + " at distance " + std::to_string(d));
            }
        check(at(261, 240)[2] > at(270, 240)[2] && at(261, 272)[2] > at(260, 272)[2] &&
            close_rgb(at(257, 272), over(fill, blue)), "a snapped shape hid the underlying item");
    }
    check(h.log.empty(), "RmlUi logged a message");
}

void snapped_outlines_keep_one_device_pixel() {
    constexpr float ratio = 0.9f;
    CanvasHarness h(ratio, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto box = shape("box", CanvasShape::RoundedRect, {{100, 20}, {150, 60}}, {}, "charts.blue");
    box.radius_dp = 3;
    auto key = marker("key", 200, 40, 10, {});
    key.style.stroke = "charts.blue";
    box.pixel_snap = key.pixel_snap = true;
    const auto draw = [&](float width) {
        box.style.stroke_dp = key.style.stroke_dp = width;
        canvas.set_layer("a", 0, layer_of({box, key}));
        h.frame();
        return h.pixels();
    };
    const auto background = h.theme_color("editor.background");
    const auto nominal = draw(1);
    check(ink(nominal, 85, 15, 140, 60, background).count && ink(nominal, 170, 25, 190, 45, background).count,
        "the rounded or diamond outline was missing");
    check(crop(nominal, 85, 15, 105, 45) == crop(draw(1 / ratio), 85, 15, 105, 45),
        "a one-dp outline thinned below a device pixel at 90% density");
    check(ink(draw(0), 85, 15, 190, 60, background).count == 0, "pixel snapping painted a zero-width outline");
    check(h.log.empty(), "RmlUi logged a message");
}

void hit_picks_the_topmost_item() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto ghost = rect("n", 20, 20, 40, 40, "charts.red");
    ghost.hit_testable = false;
    canvas.set_layer("high", 1, layer_of({rect("b", 50, 30, 150, 80, "charts.red"), ghost}));
    canvas.set_layer("low", 0, layer_of({rect("a", 10, 10, 110, 60, "charts.blue"),
        rect("c", 80, 10, 100, 20, "charts.green")}));
    canvas.set_layer("marks", 2, layer_of({marker("m", 300, 50, 6),
        shape("l", CanvasShape::Polyline, {{200, 150}, {400, 150}}, "", "charts.orange", 1),
        shape("z", CanvasShape::Bezier, {{400, 250}, {450, 200}, {500, 300}, {550, 250}}, "", "charts.orange", 1)}));
    h.frame();
    const auto at = [&](double x, double y) { return canvas.hit({x, y}).value_or(""); };
    check(at(60, 40) == "b", "the higher layer's Rect did not win");
    check(at(20, 50) == "a", "the lower layer's Rect was not hit");
    check(at(90, 15) == "c", "the later item of a layer did not win");
    check(at(30, 30) == "a", "an item that is not hit-testable was hit");
    check(at(300, 300).empty(), "an empty point hit an item");
    // The diamond is 6 dp wide: its vertices lie 3 dp from the centre, and its edge's midpoint at (1.5, 1.5).
    check(at(305, 50) == "m" && at(300, 45) == "m", "a point 2 dp outside a vertex missed the marker");
    check(at(307, 50).empty() && at(300, 43).empty(), "a point 4 dp outside a vertex hit the marker");
    const double out2 = 2 / std::sqrt(2.0), out4 = 4 / std::sqrt(2.0);
    check(at(301.5 + out2, 51.5 + out2) == "m", "a point 2 dp outside an edge missed the marker");
    check(at(301.5 + out4, 51.5 + out4).empty(), "a point 4 dp outside an edge hit the marker");
    check(at(300, 152.5) == "l" && at(250, 147.5) == "l", "a point 2.5 dp from a 1 dp polyline missed it");
    check(at(300, 154.5).empty(), "a point 4.5 dp from a 1 dp polyline hit it");
    // The curve passes through (475, 250) at its middle.
    check(at(475, 252.5) == "z" && at(475, 254.5).empty(), "the curve was not hit within the slop of its middle");
    check((canvas.hit_rect({0, 0, 200, 100}) == std::vector<std::string>{"a", "c", "b"}),
        "hit_rect did not return the items in drawing order");
    const auto diamond = canvas.item_bounds("m");
    check(diamond && close(diamond->x, 297) && close(diamond->y, 47) && close(diamond->width, 6) &&
        close(diamond->height, 6), "the marker's bounds are not its diamond");
    const auto box = canvas.item_bounds("a");
    check(box && close(box->x, 10) && close(box->width, 100) && close(box->height, 50), "the Rect's bounds are wrong");
    check(!canvas.item_bounds("missing") && !canvas.hit({-1, 10}), "an unknown ID or a point outside had a result");
    canvas.element()->SetProperty("visibility", "hidden");
    h.frame();
    check(!canvas.hit({60, 40}), "a hidden canvas hit an item");
    check(h.log.empty(), "RmlUi logged a message");
}

// With a fractional pan and zoom at dp ratio 2, a thin Rect and a clip of a few pixels are hit on the first and last
// pixel column they draw and missed one pixel outside, through hit() and through the pointer.
void hit_matches_drawn_pixels() {
    CanvasHarness h(2, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("thin", 100.2, 20, 100.35, 60, "charts.green"),
        rect("clip", 140.37, 20, 143.1, 60, "charts.green")}));
    canvas.set_view({{3.37, 1.1}, 1.37, 1});
    h.frame();
    const auto pixels = h.pixels();
    const auto green = h.theme_color("charts.green");
    const int y = 78;
    for (const auto& [id, x0, x1] : {std::tuple<std::string, int, int>{"thin", 200, 330}, {"clip", 330, 450}}) {
        int first = -1, last = -1;
        for (int x = x0; x < x1; ++x)
            if (same_rgb(pixel_at(pixels, 640, x, y), green)) {
                if (first < 0) first = x;
                last = x;
            }
        check(first >= 0, "the fixture item drew nothing");
        // A pixel column x covers view x / 2 to (x + 1) / 2.
        const auto at = [&](double x) { return canvas.hit({(x + 0.5) / 2, (y + 0.5) / 2}).value_or(""); };
        check(at(first) == id && at(last) == id, "a drawn pixel column of the item was not hit");
        check(at(first - 1).empty() && at(last + 1).empty(), "a pixel column beside the item hit it");
        for (const int x : {first, last, first - 1, last + 1}) {
            move_to(h, x, y);
            click(h);
            const auto events = presses(canvas);
            const bool inside = x == first || x == last;
            check(events.size() == 3 && events[0].type == Type::Down && (events[0].item == id) == inside,
                "the pointer did not hit the item exactly where it drew");
        }
    }
    check(h.log.empty(), "RmlUi logged a message");
}

// A point outside the canvas's clip box hits nothing. A press where another element covers the canvas never reaches
// it, because RmlUi sends it to the covering element; hit() itself knows only the canvas.
void hit_respects_clipping_and_cover() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* document = h.body().GetOwnerDocument();
    auto* pane = h.body().AppendChild(document->CreateElement("div"));
    pane->SetProperty("display", "block");
    pane->SetProperty("width", "200px");
    pane->SetProperty("height", "100px");
    pane->SetProperty("overflow", "hidden");
    Canvas canvas(*pane, "c");
    canvas.element()->SetProperty("width", "400px");
    canvas.element()->SetProperty("height", "300px");
    canvas.set_layer("a", 0, layer_of({rect("r", 0, 0, 400, 300, "charts.blue")}));
    auto* cover = h.body().AppendChild(document->CreateElement("div"));
    cover->SetProperty("position", "absolute");
    cover->SetProperty("left", "50px");
    cover->SetProperty("top", "20px");
    cover->SetProperty("width", "30px");
    cover->SetProperty("height", "30px");
    h.frame();
    check(canvas.hit({150, 50}) == std::optional<std::string>("r") && canvas.hit({60, 30}), "the canvas was not hit");
    check(!canvas.hit({250, 50}) && !canvas.hit({150, 150}), "a point outside the clip box hit an item");
    check(canvas.hit_rect({0, 0, 400, 300}).size() == 1, "hit_rect missed the clipped item");
    check(canvas.hit_rect({210, 0, 100, 300}).empty(), "hit_rect found an item outside the clip box");
    for (const auto& [x, y] : {std::pair<int, int>{250, 50}, {150, 150}, {60, 30}}) {
        move_to(h, x, y);
        click(h);
        check(presses(canvas).empty(), "a press outside the clip box or on a covering element reached the canvas");
    }
    move_to(h, 150, 50);
    click(h);
    check(types(presses(canvas)).size() == 3, "a press on the visible canvas was not reported");
    check(h.log.empty(), "RmlUi logged a message");
}

// A hit test and a rectangle query visit the items near the point or in the rectangle, not the layer.
void hit_costs_follow_nearby_items() {
    CanvasHarness h(1, 640, 400);
    for (const int rows : {100, 200}) {
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, grid_layer("a", 200, rows));
        h.frame();
        canvas_index_visits = 0;
        check(canvas.hit({32 * 3 + 12, 32 * 2 + 12}) == std::optional<std::string>("a2.3"), "the grid item was missed");
        check(canvas_index_visits <= 64, "a hit test visited more than the items near the point");
        canvas_index_visits = 0;
        check(canvas.hit_rect({0, 0, 100, 100}).size() == 9, "hit_rect did not find the nine items");
        check(canvas_index_visits <= 100, "a rectangle query visited more than the items near the rectangle");
    }
    check(h.log.empty(), "RmlUi logged a message");
}

void pointer_events_report_content_points() {
    for (const float ratio : {1.f, 2.f}) {
        CanvasHarness h(ratio, 640, 400);
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_view({{5, 3}, 2, 1.5});
        canvas.set_layer("a", 0, layer_of({rect("r", 20, 10, 40, 20, "charts.blue")}));
        h.frame();
        const auto content = [&](CanvasPoint view) { return canvas.view().to_content(view); };
        move_to(h, 50 * ratio, 20 * ratio);
        h.context().ProcessMouseButtonDown(0, Rml::Input::KM_CTRL);
        move_to(h, 51 * ratio, 20 * ratio);
        auto events = presses(canvas);
        check(events.size() == 1 && events[0].type == Type::Down && events[0].item == "r" && events[0].ctrl &&
            !events[0].shift && events[0].button == 0, "the press did not give one Down on the item");
        check(same_point(events[0].view, {50, 20}) && same_point(events[0].content, content({50, 20})),
            "the Down is not at the pointer's view and content point");
        move_to(h, 55 * ratio, 20 * ratio);
        events = presses(canvas);
        check(events.size() == 1 && events[0].type == Type::Drag && events[0].item == "r",
            "a move past the slop did not give one Drag");
        check(same_point(events[0].view, {55, 20}) && same_point(events[0].start, {50, 20}) &&
            same_point(events[0].content, content({55, 20})), "the Drag is not at the pointer");
        h.context().ProcessMouseButtonUp(0, 0);
        events = presses(canvas);
        check((types(events) == std::vector<Type>{Type::Up}) && events[0].item == "r" &&
            same_point(events[0].start, {50, 20}), "the release after a drag did not give one Up");
        click(h);
        events = presses(canvas);
        check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Click}) && events[2].item == "r",
            "a press and release without movement did not click");
        // Another button during a primary press is ignored; alone, it is a press of its own.
        h.context().ProcessMouseButtonDown(0, 0);
        click(h, 1);
        h.context().ProcessMouseButtonUp(0, 0);
        events = presses(canvas);
        check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Click}) && events[0].button == 0 &&
            events[2].button == 0, "a second button during a press was reported");
        for (const int button : {1, 2}) {
            click(h, button);
            events = presses(canvas);
            check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Click}) &&
                events[0].button == button && events[2].button == button, "another button did not press alone");
        }
        h.frame();
        check(h.log.empty(), "RmlUi logged a message");
    }
}

struct Destroyer final : Rml::EventListener {
    std::unique_ptr<Canvas>* canvas = nullptr;
    void ProcessEvent(Rml::Event&) override { canvas->reset(); }
};

// The primary press holds the pointer until its release, even outside the canvas, and ends with Up and no Click when
// focus leaves, the canvas hides or leaves its parent; destroying the canvas mid-drag or mid-dispatch is safe.
void capture_ends_with_the_gesture() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* document = h.body().GetOwnerDocument();
    auto* pane = h.body().AppendChild(document->CreateElement("div"));
    pane->SetProperty("display", "block");
    pane->SetProperty("width", "300px");
    pane->SetProperty("height", "200px");
    auto* other = h.body().AppendChild(document->CreateElement("div"));
    other->SetProperty("display", "block");
    other->SetProperty("tab-index", "auto");
    other->SetProperty("height", "20px");
    auto canvas = std::make_unique<Canvas>(*pane, "c");
    const auto fill = [&] {
        canvas->element()->SetProperty("width", "100%");
        canvas->element()->SetProperty("height", "100%");
        canvas->set_layer("a", 0, layer_of({rect("r", 0, 0, 300, 200, "charts.blue")}));
    };
    fill();
    h.frame();
    const auto drag_out = [&] {
        move_to(h, 100, 100);
        h.context().ProcessMouseButtonDown(0, 0);
        move_to(h, 110, 100);
        move_to(h, 500, 300);
    };
    const std::vector<Type> ended{Type::Down, Type::Drag, Type::Drag, Type::Up};
    const auto cancelled_end = [&](const Events& events) { return types(events) == ended && events[3].cancelled; };
    drag_out();
    h.context().ProcessMouseButtonUp(0, 0);
    auto events = presses(*canvas);
    check(types(events) == ended && same_point(events[3].view, {500, 300}) && !events[3].cancelled,
        "the drag did not go on outside the canvas until the release");
    drag_out();
    other->Focus();
    move_to(h, 520, 300);
    h.context().ProcessMouseButtonUp(0, 0);
    check(cancelled_end(presses(*canvas)), "losing focus did not end the press cancelled");
    // Without focus on the canvas, hiding it or removing it blurs nothing, so that alone ends the press.
    canvas->element()->SetProperty("focus", "none");
    h.frame();
    drag_out();
    check(h.context().GetFocusElement() != canvas->element(), "the canvas took focus");
    canvas->element()->SetProperty("visibility", "hidden");
    h.frame();
    move_to(h, 520, 300);
    h.context().ProcessMouseButtonUp(0, 0);
    check(cancelled_end(presses(*canvas)), "hiding the canvas did not end the press cancelled");
    canvas->element()->RemoveProperty("visibility");
    h.frame();
    drag_out();
    auto kept = pane->RemoveChild(canvas->element());
    move_to(h, 520, 300);
    h.context().ProcessMouseButtonUp(0, 0);
    check(cancelled_end(presses(*canvas)) && canvas->attached(), "leaving the parent did not end the press cancelled");
    pane->AppendChild(std::move(kept));
    canvas->element()->RemoveProperty("focus");
    h.frame();
    move_to(h, 100, 100);
    click(h);
    check((types(presses(*canvas)) == std::vector<Type>{Type::Down, Type::Up, Type::Click}),
        "a press after the others did not click");
    // A press whose release RmlUi sent to another element ends, cancelled, at the next press.
    move_to(h, 100, 100);
    h.context().ProcessMouseButtonDown(1, 0);
    move_to(h, 500, 300);
    h.context().ProcessMouseButtonUp(1, 0);
    move_to(h, 100, 100);
    click(h);
    events = presses(*canvas);
    check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Down, Type::Up, Type::Click}) &&
        events[1].cancelled && events[1].button == 1 && !events[3].cancelled,
        "a press whose release went elsewhere did not end cancelled at the next press");
    drag_out();
    canvas.reset();
    move_to(h, 520, 320);
    h.context().ProcessMouseButtonUp(0, 0);
    h.frame();
    check(pane->GetNumChildren() == 0, "the destroyed canvas left its element");
    canvas = std::make_unique<Canvas>(*pane, "c");
    fill();
    h.frame();
    Destroyer destroyer;
    destroyer.canvas = &canvas;
    pane->AddEventListener("mousedown", &destroyer, true);
    move_to(h, 100, 100);
    h.context().ProcessMouseButtonDown(0, 0);
    move_to(h, 110, 100);
    h.context().ProcessMouseButtonUp(0, 0);
    pane->RemoveEventListener("mousedown", &destroyer, true);
    h.frame();
    check(!canvas && pane->GetNumChildren() == 0, "the listener did not destroy the canvas");
    // A canvas whose element RmlUi destroyed mid-drag ends the press cancelled, and then queues nothing.
    canvas = std::make_unique<Canvas>(*pane, "c");
    fill();
    h.frame();
    drag_out();
    h.body().RemoveChild(pane);
    h.context().ProcessMouseButtonUp(0, 0);
    h.frame();
    check(!canvas->attached() && cancelled_end(presses(*canvas)), "destroying the element did not end the press");
    move_to(h, 100, 100);
    click(h);
    check(canvas->take_events().empty(), "a detached canvas queued events");
    check(h.log.empty(), "RmlUi logged a message");
}

// RmlUi sends the release of a button other than the primary one to the element under the pointer, so that press ends
// cancelled where the pointer leaves the canvas, and moves over the canvas report Move again.
void secondary_press_ends_where_the_pointer_leaves() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    canvas.set_layer("a", 0, layer_of({rect("r", 0, 0, 300, 200, "charts.blue")}));
    h.frame();
    const auto without_focus = [&] {
        auto events = canvas.take_events();
        events.erase(std::remove_if(events.begin(), events.end(), [](const CanvasEvent& event) {
            return event.type == Type::Focus;
        }), events.end());
        return events;
    };
    move_to(h, 100, 100);
    without_focus();
    h.context().ProcessMouseButtonDown(1, 0);
    move_to(h, 500, 300);
    h.context().ProcessMouseButtonUp(1, 0);
    auto events = without_focus();
    check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Move}) && events[1].cancelled &&
        events[1].button == 1 && events[2].left, "leaving the canvas did not end a secondary press cancelled");
    move_to(h, 120, 100);
    events = without_focus();
    check((types(events) == std::vector<Type>{Type::Move}) && events[0].item == "r" && !events[0].left,
        "a move over the canvas after a secondary press was not reported");
    // A secondary press released over the canvas still clicks.
    click(h, 1);
    events = without_focus();
    check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Click}) && !events[1].cancelled,
        "a secondary press released over the canvas did not click");
    check(h.log.empty(), "RmlUi logged a message");
}

// Unloading the document of a canvas with keyboard focus ends the press with a cancelled Up and reports the focus loss,
// with the pointer under the canvas, where the pointer's leave reports it, and without, where the element's
// destruction does; the canvas queues nothing afterwards.
void destroyed_focused_canvas_reports_the_loss() {
    for (const bool pressed : {true, false}) {
        CanvasHarness h(1, 640, 400);
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, layer_of({rect("r", 0, 0, 300, 200, "charts.blue")}));
        h.frame();
        if (pressed) {
            move_to(h, 100, 100);
            h.context().ProcessMouseButtonDown(0, 0);
        } else {
            canvas.element()->Focus();
        }
        check(h.context().GetFocusElement() == canvas.element() &&
            types(presses(canvas)) == (pressed ? std::vector<Type>{Type::Down} : std::vector<Type>{}),
            "the press or Focus() did not focus the canvas");
        h.context().UnloadDocument(h.body().GetOwnerDocument());
        h.context().Update();
        auto events = canvas.take_events();
        events.erase(std::remove_if(events.begin(), events.end(), [](const CanvasEvent& event) {
            return event.type == Type::Move && event.left;
        }), events.end());
        const std::vector<Type> ended = pressed ? std::vector<Type>{Type::Up, Type::Focus} :
            std::vector<Type>{Type::Focus};
        check(!canvas.attached() && types(events) == ended && (!pressed || events[0].cancelled) && events.back().left,
            "unloading the focused canvas did not end with the cancelled Up and the focus loss");
        h.context().ProcessMouseButtonUp(0, 0);
        check(canvas.take_events().empty(), "a detached canvas queued events");
        check(h.log.empty(), "RmlUi logged a message");
    }
}

void wheel_is_reported_and_stopped() {
    CanvasHarness h(1, 640, 400);
    h.context().SetDefaultScrollBehavior(Rml::ScrollBehavior::Instant, 1);
    fill_body(h);
    h.body().SetProperty("overflow-y", "auto");
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    canvas.set_layer("a", 0, layer_of({rect("r", 0, 0, 300, 200, "charts.blue")}));
    auto* spacer = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    spacer->SetProperty("display", "block");
    spacer->SetProperty("height", "2000px");
    h.frame();
    h.frame();
    const auto view = canvas.view();
    move_to(h, 100, 100);
    const bool passed = h.context().ProcessMouseWheel(Rml::Vector2f{0, 2}, Rml::Input::KM_CTRL);
    for (int k = 0; k < 5; ++k) h.frame();
    const auto events = presses(canvas);
    check(events.size() == 1 && events[0].type == Type::Wheel && events[0].ctrl && events[0].wheel_y == 2 &&
        events[0].wheel_x == 0 && same_point(events[0].view, {100, 100}), "Ctrl+wheel did not give one Wheel");
    check(!passed && h.body().GetScrollTop() == 0, "the wheel over the canvas scrolled the document");
    check(same(canvas.view(), view), "the canvas changed its own view");
    move_to(h, 100, 300);
    h.context().ProcessMouseWheel(Rml::Vector2f{0, 2}, 0);
    for (int k = 0; k < 5; ++k) h.frame();
    check(h.body().GetScrollTop() > 0 && presses(canvas).empty(), "the fixture document did not scroll");
    check(h.log.empty(), "RmlUi logged a message");
}

// The Menu key and F10, which hosts read for a context menu (Shift+F10), are reported as their own keys.
void menu_keys_are_reported() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto item = marker("a", 100, 100, 10);
    item.accessible_name = "Key a";
    canvas.set_layer("a", 0, layer_of({item}));
    h.frame();
    check(canvas.focus_item("a"), "the item did not take focus");
    canvas.element()->Focus();
    h.context().ProcessKeyDown(Rml::Input::KI_APPS, 0);
    h.context().ProcessKeyDown(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
    const auto events = presses(canvas);
    check(events.size() == 2 && events[0].type == CanvasEventType::Key && events[0].key == CanvasKey::Menu &&
        !events[0].shift && events[1].type == CanvasEventType::Key && events[1].key == CanvasKey::F10 &&
        events[1].shift && events[0].item == "a" && events[1].item == "a", "Menu and Shift+F10 were not reported");
    check(h.log.empty(), "RmlUi logged a message");
}

void keys_are_reported_and_enter_activates() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (const auto& [id, x, y] : {std::tuple<std::string, double, double>{"a", 100, 100}, {"b", 200, 100},
             {"c", 300, 100}, {"d", 200, 200}, {"x", 250, 100}}) {
        auto item = marker(id, x, y, 10);
        if (id != "x") item.accessible_name = "Key " + id;
        items.push_back(std::move(item));
    }
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    const auto next = [&](std::string_view from, CanvasKey key) { return canvas.neighbor(from, key).value_or(""); };
    check(next("b", CanvasKey::Right) == "c" && next("b", CanvasKey::Left) == "a", "Left and Right did not step");
    check(next("c", CanvasKey::Right).empty() && next("a", CanvasKey::Left).empty(), "an end had a neighbor");
    check(next("b", CanvasKey::Down) == "d" && next("d", CanvasKey::Up) == "b", "Up and Down did not pick the nearest");
    check(next("c", CanvasKey::Home) == "a" && next("a", CanvasKey::End) == "d", "Home and End did not take the ends");
    check(next("b", CanvasKey::Space).empty() && next("x", CanvasKey::Right).empty(), "a neighbor for no direction");
    check(!canvas.focus_item("x") && !canvas.focus_item("missing") && canvas.focused_item().empty(),
        "an item without an accessible name took focus");
    check(canvas.focus_item("b") && canvas.focused_item() == "b", "focus_item did not focus the item");
    canvas.clear_item_focus();
    check(canvas.focused_item().empty() && presses(canvas).empty(), "clear_item_focus kept the item or queued");
    check(canvas.focus_item("b") && canvas.focused_item() == "b", "focus_item after clear_item_focus");
    canvas.element()->Focus();
    h.context().ProcessKeyDown(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    h.context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
    h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    h.context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    const auto events = presses(canvas);
    check((types(events) == std::vector<Type>{Type::Key, Type::Key, Type::Activate, Type::Key}),
        "the keys did not give Key, Key, Activate and Key");
    check(events[0].key == CanvasKey::Right && events[0].shift && events[1].key == CanvasKey::Space &&
        events[3].key == CanvasKey::Delete, "the keys were not reported as pressed");
    for (const auto& event : events)
        check(event.item == "b" && same_point(event.view, {200, 100}) && same_point(event.content, {200, 100}),
            "a key event is not at the focused item");
    check(canvas.focused_item() == "b", "a key moved item focus");
    canvas.set_layer("a", 0, layer_of({}));
    check(canvas.focused_item().empty(), "a removed item kept focus");
    check(h.log.empty(), "RmlUi logged a message");
}

// A Rect given bottom-right first, with its left edge at 511.5 px, one half pixel before the tile border at 512: its
// bounds, its rectangle query and its widget all take the pixels it draws, which start at 512.
void item_boxes_match_drawn_half_pixels() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto item = widget_item("w", 520.5, 60, 511.5, 20);
    item.style.fill = "charts.green";
    canvas.set_layer("a", 0, layer_of({item}));
    canvas.set_widget_builder([](const CanvasItem&, Rml::Element&) {});
    h.frame();
    h.frame();
    const auto green = h.theme_color("charts.green");
    check(!same_rgb(h.pixel(511, 40), green) && same_rgb(h.pixel(512, 40), green) &&
        same_rgb(h.pixel(520, 40), green) && !same_rgb(h.pixel(521, 40), green),
        "the fixture Rect did not draw from 512 to 520");
    const auto bounds = canvas.item_bounds("w");
    check(bounds && close(bounds->x, 512) && close(bounds->width, 9), "the bounds are not the drawn pixels");
    check(canvas.hit_rect({511, 30, 0.5f, 1}).empty() && canvas.hit_rect({520.5f, 30, 0.25f, 1}).size() == 1,
        "the rectangle query does not meet the drawn pixels");
    auto* container = canvas.element()->GetChild(0);
    check(container && close(container->GetBox().GetSize(Rml::BoxArea::Border).x, 9) &&
        close(container->GetAbsoluteOffset(Rml::BoxArea::Border).x, 512),
        "the widget is not on the drawn pixels");
    check(h.log.empty(), "RmlUi logged a message");
}

std::size_t builder_failures(const CanvasHarness& h, std::string_view message) {
    return static_cast<std::size_t>(std::count_if(h.log.begin(), h.log.end(), [&](const std::string& entry) {
        return entry.find(message) != std::string::npos;
    }));
}

// The widget builder may not change the canvas: the guard's exception, escaping the builder, is logged like any other
// builder failure, leaves no container and no guard behind, and does not leave the frame.
void widget_builder_cannot_change_the_canvas() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({widget_item("w", 100, 50, 200, 80)}));
    h.frame();
    for (int change = 0; change < 3; ++change) {
        canvas.set_widget_builder([&canvas, change](const CanvasItem&, Rml::Element&) {
            if (change == 0) canvas.set_layer("b", 0, layer_of({}));
            else if (change == 1) canvas.remove_layer("a");
            else canvas.set_widget_builder({});
        });
        bool thrown = false;
        try {
            h.frame();
        } catch (...) {
            thrown = true;
        }
        check(!thrown, "the guard's exception left the frame");
        check(h.log.size() == static_cast<std::size_t>(change) + 1 &&
            builder_failures(h, "Canvas widget builder failed: w: Canvas changed from its widget builder") ==
                static_cast<std::size_t>(change) + 1, "the builder's change was not logged once");
        check(canvas.element()->GetNumChildren() == 0, "a failed build left its container");
        h.frame();
        check(h.log.size() == static_cast<std::size_t>(change) + 1, "the failure was logged again");
    }
    std::size_t runs = 0;
    canvas.set_widget_builder([&runs](const CanvasItem&, Rml::Element&) { ++runs; });
    canvas.set_layer("b", 1, layer_of({}));
    h.frame();
    check(runs == 1 && canvas.element()->GetNumChildren() == 1 && canvas.stats().widgets == 1,
        "the canvas did not recover after a builder threw");
    check(h.log.size() == 3, "RmlUi logged another message");
}

// A builder that throws for one item is logged once for that item, the other widgets are placed, and the item is
// built again only when its layer or the builder changes.
void throwing_widget_builder_is_logged_once() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    const auto items = [] {
        return layer_of({widget_item("w1", 10, 10, 50, 30), widget_item("w2", 100, 10, 150, 30),
            widget_item("w3", 200, 10, 250, 30)});
    };
    canvas.set_layer("a", 0, items());
    std::vector<std::string> built;
    canvas.set_widget_builder([&built](const CanvasItem& item, Rml::Element&) {
        built.push_back(item.id);
        if (item.id == "w2") throw std::runtime_error("builder failed");
    });
    bool thrown = false;
    try {
        h.frame();
        h.frame();
    } catch (...) {
        thrown = true;
    }
    check(!thrown, "the builder's exception left the frame");
    check(h.log.size() == 1 && builder_failures(h, "Canvas widget builder failed: w2: builder failed") == 1,
        "the failure was not logged once with the item and the message");
    check(canvas.element()->GetNumChildren() == 2 && canvas.stats().widgets == 2,
        "the other widgets were not placed");
    for (int k = 0; k < 3; ++k) h.frame();
    check(h.log.size() == 1 && (built == std::vector<std::string>{"w1", "w2", "w3"}),
        "the failing item was built or logged again without a change");
    canvas.set_layer("a", 0, items());
    h.frame();
    check(h.log.size() == 2 && built.size() == 4 && built.back() == "w2",
        "a new layer did not build the failed item again");
    canvas.set_widget_builder([&built](const CanvasItem& item, Rml::Element&) { built.push_back(item.id); });
    h.frame();
    check(h.log.size() == 2 && built.back() == "w2" && canvas.element()->GetNumChildren() == 3,
        "a new builder did not build the failed item");
    canvas.set_widget_builder([](const CanvasItem&, Rml::Element&) { throw 7; });
    canvas.set_layer("a", 0, items());
    h.frame();
    check(h.log.size() == 2, "a replaced layer built its kept containers again");
    canvas.set_layer("a", 0, layer_of({widget_item("w4", 300, 10, 350, 30)}));
    h.frame();
    check(h.log.size() == 3 && builder_failures(h, "Canvas widget builder failed: w4: unknown exception") == 1,
        "an exception of another type was not logged");
}

// Finding the widgets costs the widget items, not the visible items.
void widget_scan_follows_the_widgets() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("grid", 0, grid_layer("g", 200, 100));
    canvas.set_layer("w", 1, layer_of({widget_item("w1", 10, 10, 50, 30), widget_item("w2", 100, 10, 150, 30),
        widget_item("far", 5000, 10, 5050, 30)}));
    canvas.set_widget_builder([](const CanvasItem&, Rml::Element&) {});
    h.frame();
    h.frame();
    canvas_widget_visits = 0;
    h.context().Update();
    check(canvas.stats().widgets == 2 && canvas_widget_visits == 3, "an update visited more than the widget items");
    check(h.log.empty(), "RmlUi logged a message");
}

// A neighbor step costs the row or the adjacent row, not every accessible item.
void neighbor_steps_cost_the_row() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (int row = 0; row < 100; ++row)
        for (int column = 0; column < 100; ++column) {
            auto item = marker("k" + std::to_string(row) + "." + std::to_string(column), 20.0 * column,
                30.0 * row, 8);
            item.accessible_name = "Key";
            items.push_back(std::move(item));
        }
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    check(canvas.neighbor("k50.50", CanvasKey::Right) == std::optional<std::string>("k50.51"), "Right did not step");
    for (const auto key : {CanvasKey::Left, CanvasKey::Right, CanvasKey::Up, CanvasKey::Down}) {
        canvas_neighbor_visits = 0;
        check(canvas.neighbor("k50.50", key).has_value(), "the step found no neighbor");
        check(canvas_neighbor_visits <= 100, "a step visited more than a row");
    }
    check(canvas.neighbor("k50.50", CanvasKey::Up) == std::optional<std::string>("k49.50") &&
        canvas.neighbor("k50.50", CanvasKey::Home) == std::optional<std::string>("k0.0") &&
        canvas.neighbor("k50.50", CanvasKey::End) == std::optional<std::string>("k99.99"), "a step went wrong");
    // A layer change rebuilds the order.
    auto extra = marker("extra", 1010, 1500, 8);
    extra.accessible_name = "Extra";
    canvas.set_layer("b", 1, layer_of({extra}));
    check(canvas.neighbor("k50.50", CanvasKey::Right) == std::optional<std::string>("extra"),
        "a new layer was missed");
    canvas.remove_layer("b");
    check(canvas.neighbor("k50.50", CanvasKey::Right) == std::optional<std::string>("k50.51"),
        "a removed layer was still stepped to");
    check(h.log.empty(), "RmlUi logged a message");
}

std::vector<int> click_counts(const Events& events) {
    std::vector<int> counts;
    for (const auto& event : events)
        if (event.type == Type::Click) counts.push_back(event.clicks);
    return counts;
}

// RmlUi's dblclick on the second press makes its Click a double on the same item; on another item it stays single.
void double_clicks_count_on_one_item() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({rect("a", 10, 10, 50, 40, "charts.blue"), rect("b", 50, 10, 90, 40,
        "charts.red")}));
    h.frame();
    move_to(h, 30, 20);
    click(h);
    click(h);
    click(h);
    auto events = presses(canvas);
    check((click_counts(events) == std::vector<int>{1, 2, 1}), "a double click on one item did not count two");
    for (const auto& event : events)
        check(event.type == Type::Click || event.clicks == 0, "an event other than Click counted clicks");
    h.frame();
    // One pixel apart, within RmlUi's double-click distance, across the edge between a and b.
    move_to(h, 70, 20);
    h.frame();
    move_to(h, 49, 20);
    click(h);
    move_to(h, 50, 20);
    click(h);
    events = presses(canvas);
    check((click_counts(events) == std::vector<int>{1, 1}) && events[2].item == "a" && events[5].item == "b",
        "two clicks on different items counted as a double");
    // A right click is never a double.
    click(h, 1);
    click(h, 1);
    check((click_counts(presses(canvas)) == std::vector<int>{1, 1}), "a right click counted as a double");
    check(h.log.empty(), "RmlUi logged a message");
}

// Moves without a button report the item under the pointer, coalesced to one queued Move, and one leave.
void moves_report_hover_and_leave() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    canvas.set_layer("a", 0, layer_of({rect("a", 10, 10, 50, 40, "charts.blue"), rect("b", 60, 10, 100, 40,
        "charts.red")}));
    h.frame();
    move_to(h, 200, 150);
    move_to(h, 20, 20);
    h.context().ProcessMouseMove(30, 25, Rml::Input::KM_SHIFT);
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Move && events[0].item == "a" && events[0].shift &&
        !events[0].left && same_point(events[0].view, {30, 25}) && same_point(events[0].content, {30, 25}),
        "moves were not coalesced into one Move on the item");
    // The item changes at the pixel where the hit test changes: a's last column is 49.
    for (int x = 47; x <= 52; ++x) {
        move_to(h, x, 20);
        events = canvas.take_events();
        const auto expected = canvas.hit({x + 0.5, 20.5}).value_or("");
        check(events.size() == 1 && events[0].item == expected && expected == (x < 50 ? "a" : ""),
            "a Move did not report the item the hit test finds");
    }
    // Pressing stops the Moves; Drag covers the press, which focuses the canvas first.
    move_to(h, 80, 20);
    canvas.take_events();
    h.context().ProcessMouseButtonDown(0, 0);
    move_to(h, 90, 20);
    move_to(h, 100, 30);
    h.context().ProcessMouseButtonUp(0, 0);
    events = canvas.take_events();
    check((types(events) == std::vector<Type>{Type::Focus, Type::Down, Type::Drag, Type::Drag, Type::Up}),
        "a press reported Moves");
    move_to(h, 400, 300);
    move_to(h, 420, 320);
    events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Move && events[0].left && events[0].item.empty(),
        "leaving the canvas did not report one leave");
    // A press released outside reports its Up and then the leave, after the Move queued before the press.
    move_to(h, 80, 20);
    h.context().ProcessMouseButtonDown(0, 0);
    move_to(h, 400, 300);
    h.context().ProcessMouseButtonUp(0, 0);
    events = canvas.take_events();
    check((types(events) == std::vector<Type>{Type::Move, Type::Down, Type::Drag, Type::Up, Type::Move}) &&
        !events[0].left && events[4].left, "a press released outside did not end with a leave");
    // A Move costs the items near the pointer.
    canvas.set_layer("a", 0, grid_layer("g", 200, 100));
    h.frame();
    canvas_index_visits = 0;
    move_to(h, 32 * 3 + 12, 32 * 2 + 12);
    events = canvas.take_events();
    check(events.size() == 1 && events[0].item == "g2.3" && canvas_index_visits <= 64,
        "a Move visited more than the items near the pointer");
    check(h.log.empty(), "RmlUi logged a message");
}

// A Move replaces only a Move that is the last queued event and not a leave, so the queue keeps the order of what
// happened.
void moves_keep_their_order() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    canvas.set_layer("a", 0, layer_of({rect("a", 10, 10, 50, 40, "charts.blue"), rect("b", 60, 10, 100, 40,
        "charts.red")}));
    h.frame();
    canvas.element()->Focus();
    move_to(h, 20, 20);
    canvas.take_events();
    move_to(h, 25, 20);
    click(h);
    move_to(h, 70, 20);
    auto events = canvas.take_events();
    check((types(events) == std::vector<Type>{Type::Move, Type::Down, Type::Up, Type::Click, Type::Move}) &&
        events[0].item == "a" && events[4].item == "b", "a Move after a click replaced the Move before it");
    move_to(h, 400, 300);
    move_to(h, 70, 25);
    move_to(h, 75, 25);
    events = canvas.take_events();
    check((types(events) == std::vector<Type>{Type::Move, Type::Move}) && events[0].left && !events[1].left &&
        events[1].item == "b" && same_point(events[1].view, {75, 25}),
        "a re-entry replaced the leave before it");
    move_to(h, 20, 20);
    move_to(h, 400, 300);
    events = canvas.take_events();
    check(events.size() == 1 && events[0].left, "a leave did not replace the Move before it");
    check(h.log.empty(), "RmlUi logged a message");
}

// Hiding the canvas under the pointer queues its leave in the frame of the hide, once.
void hiding_queues_one_leave() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* pane = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    pane->SetProperty("display", "block");
    Canvas canvas(*pane, "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    canvas.set_layer("a", 0, layer_of({rect("a", 10, 10, 50, 40, "charts.blue")}));
    h.frame();
    move_to(h, 20, 20);
    canvas.take_events();
    canvas.element()->SetProperty("visibility", "hidden");
    h.frame();
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Move && events[0].left && events[0].item.empty() &&
        same_point(events[0].view, {20, 20}), "hiding the canvas did not queue the leave in its frame");
    move_to(h, 30, 30);
    move_to(h, 400, 300);
    h.frame();
    check(canvas.take_events().empty(), "the pointer leaving a hidden canvas queued a second leave");
    canvas.element()->RemoveProperty("visibility");
    h.frame();
    move_to(h, 20, 20);
    canvas.take_events();
    pane->SetProperty("display", "none");
    h.frame();
    events = canvas.take_events();
    check(events.size() == 1 && events[0].left, "hiding an ancestor did not queue one leave");
    move_to(h, 30, 30);
    h.frame();
    check(canvas.take_events().empty(), "a move over the hidden canvas queued an event");
    check(h.log.empty(), "RmlUi logged a message");
}

// Left and Right step by centre x within a row, whatever the heights of its items.
void neighbors_step_by_position_within_a_row() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto a = marker("a", 50, 100, 8), b = marker("b", 100, 100, 12);
    auto p = rect("p", 10, 190, 30, 210, "charts.blue"), q = rect("q", 40, 170, 60, 205, "charts.blue");
    auto r = rect("r", 70, 195, 90, 200, "charts.blue");
    for (auto* item : {&a, &b, &p, &q, &r}) item->accessible_name = "Item " + item->id;
    canvas.set_layer("a", 0, layer_of({a, b, p, q, r}));
    h.frame();
    const auto next = [&](std::string_view from, CanvasKey key) { return canvas.neighbor(from, key).value_or(""); };
    // b's diamond reaches higher than a's, so b's top is above a's.
    check(next("a", CanvasKey::Right) == "b" && next("a", CanvasKey::Left).empty(), "Right from a did not reach b");
    check(next("b", CanvasKey::Left) == "a" && next("b", CanvasKey::Right).empty(), "Left from b did not reach a");
    check(next("p", CanvasKey::Right) == "q" && next("q", CanvasKey::Right) == "r" &&
        next("r", CanvasKey::Right).empty(),
        "Right did not step through a mixed-height row by position");
    check(next("r", CanvasKey::Left) == "q" && next("q", CanvasKey::Left) == "p" && next("p", CanvasKey::Left).empty(),
        "Left did not step through a mixed-height row by position");
    check(next("q", CanvasKey::Up) == "a" && next("b", CanvasKey::Down) == "q", "Up and Down did not cross rows");
    check(h.log.empty(), "RmlUi logged a message");
}

// A builder that fills the container with a text input.
struct InputBuilder {
    std::size_t runs = 0;

    std::function<void(const CanvasItem&, Rml::Element&)> callback() {
        return [this](const CanvasItem&, Rml::Element& container) {
            ++runs;
            auto input = container.GetOwnerDocument()->CreateElement("input");
            input->SetAttribute("type", "text");
            input->SetProperty("display", "block");
            input->SetProperty("width", "100%");
            input->SetProperty("height", "100%");
            container.AppendChild(std::move(input));
        };
    }
};

void widgets_exist_only_for_visible_items() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (int k = 0; k < 200; ++k)
        items.push_back(widget_item("w" + std::to_string(k), 50.0 * k, 10, 50.0 * k + 40, 40));
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    std::size_t runs = 0;
    std::set<std::string> built;
    canvas.set_widget_builder([&](const CanvasItem& item, Rml::Element&) {
        ++runs;
        built.insert(item.id);
    });
    const auto expected = [](double left) {
        std::set<std::string> ids;
        for (int k = 0; k < 200; ++k)
            if (50.0 * k <= left + 640 + canvas_cull_margin && 50.0 * k + 40 >= left - canvas_cull_margin)
                ids.insert("w" + std::to_string(k));
        return ids;
    };
    h.frame();
    h.frame();
    check(built == expected(0) && runs == built.size(), "the builder did not run once per visible widget item");
    check(canvas.stats().widgets == built.size() && canvas.element()->GetNumChildren() == built.size(),
        "the containers are not the visible widget items");
    canvas.set_view({{5000, 0}, 1, 1});
    h.frame();
    check(canvas.stats().widgets == expected(5000).size() &&
        canvas.element()->GetNumChildren() == expected(5000).size(), "panning away did not remove the containers");
    check(h.log.empty(), "RmlUi logged a message");
}

void widget_follows_its_item_while_panning() {
    for (const float ratio : {1.f, 1.5f}) {
        CanvasHarness h(ratio, 640, 400);
        Canvas canvas(h.body(), "c");
        fill_frame(h, canvas);
        canvas.set_layer("a", 0, layer_of({widget_item("w", 100.3, 50.6, 180.2, 80.4)}));
        InputBuilder builder;
        canvas.set_widget_builder(builder.callback());
        canvas.set_view({{0.1, 0.2}, 1.3, 1});
        h.frame();
        for (int k = 0; k < 20; ++k) {
            auto view = canvas.view();
            view.pan(-0.3, 0);
            canvas.set_view(view);
            h.frame();
            check(canvas.element()->GetNumChildren() == 1, "the widget has no container");
            auto* container = canvas.element()->GetChild(0);
            const double sx = view.scale_x * ratio, sy = view.scale_y * ratio;
            const double base_x = std::round(-view.origin.x * sx), base_y = std::round(-view.origin.y * sy);
            const double left = std::round(100.3 * sx) + base_x, right = std::round(180.2 * sx) + base_x;
            const double top = std::round(50.6 * sy) + base_y, bottom = std::round(80.4 * sy) + base_y;
            const auto offset = container->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = container->GetBox().GetSize(Rml::BoxArea::Border);
            check(close(offset.x, left) && close(offset.y, top) && close(size.x, right - left) &&
                close(size.y, bottom - top), "the container is not at the item's rounded pixel bounds");
        }
        check(builder.runs == 1, "the builder ran more than once");
        check(h.log.empty(), "RmlUi logged a message");
    }
}

// Containers are placed before the context's layout, so a layout that moves or resizes the canvas makes the canvas ask
// for the update that places them, and a host that waits for events draws them on their items one frame later.
void widgets_follow_a_layout_move() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* spacer = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    spacer->SetProperty("display", "block");
    spacer->SetProperty("height", "0px");
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "300px");
    canvas.element()->SetProperty("height", "200px");
    // "far" lies past the visible area of the 300 px canvas and inside that of the 600 px one.
    canvas.set_layer("a", 0, layer_of({widget_item("near", 100, 50, 180, 80), widget_item("far", 500, 50, 560, 80)}));
    std::map<std::string, Rml::Element*> containers;
    canvas.set_widget_builder([&](const CanvasItem& item, Rml::Element& container) {
        containers[item.id] = &container;
    });
    const auto on_item = [&](const std::string& id, double x0, double y0, double x1, double y1) {
        const auto found = containers.find(id);
        if (found == containers.end()) return false;
        const auto content = canvas.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
        const double base_x = std::round(content.x), base_y = std::round(content.y);
        const auto offset = found->second->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = found->second->GetBox().GetSize(Rml::BoxArea::Border);
        return close(offset.x, x0 + base_x) && close(offset.y, y0 + base_y) && close(size.x, x1 - x0) &&
            close(size.y, y1 - y0);
    };
    h.frame();
    h.frame();
    check(on_item("near", 100, 50, 180, 80) && containers.count("far") == 0 &&
        h.context().GetNextUpdateDelay() > 0, "the still canvas did not place its widget or asked for an update");
    spacer->SetProperty("height", "37.5px");
    canvas.element()->SetProperty("width", "600px");
    h.frame();
    check(h.context().GetNextUpdateDelay() == 0, "the moved canvas did not ask for the update that places its widgets");
    h.frame();
    check(on_item("near", 100, 50, 180, 80) && on_item("far", 500, 50, 560, 80),
        "the update after the move did not put the containers on their items");
    check(h.context().GetNextUpdateDelay() > 0, "the canvas asked for another update after placing its widgets");
    check(h.log.empty(), "RmlUi logged a message");
}

// The canvas clips widget containers at every edge: RmlUi clips overflow only past the right and bottom edges unless an
// element asks to clip always.
void widgets_are_clipped_at_every_edge() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"}, {"left", "100px"},
            {"top", "120px"}, {"width", "300px"}, {"height", "200px"}})
        canvas.element()->SetProperty(name, value);
    h.frame();
    const auto before = h.pixels();
    canvas.set_layer("a", 0, layer_of({widget_item("left", -50, 80, 50, 120), widget_item("top", 120, -50, 180, 40),
        widget_item("right", 250, 80, 350, 120), widget_item("bottom", 120, 160, 180, 250)}));
    canvas.set_widget_builder([](const CanvasItem&, Rml::Element& container) {
        auto fill = container.GetOwnerDocument()->CreateElement("div");
        fill->SetProperty("display", "block");
        fill->SetProperty("width", "100%");
        fill->SetProperty("height", "100%");
        fill->SetProperty("background-color", "var(--vscode-charts-red)");
        container.AppendChild(std::move(fill));
    });
    h.frame();
    h.frame();
    check(canvas.stats().widgets == 4, "the widgets were not built");
    const auto after = h.pixels();
    bool drawn = false;
    for (int y = 0; y < 400; ++y)
        for (int x = 0; x < 640; ++x) {
            const bool inside = x >= 100 && x < 400 && y >= 120 && y < 320;
            const auto old = pixel_at(before, 640, x, y), now = pixel_at(after, 640, x, y);
            if (inside) drawn = drawn || !same_rgb(old, now);
            else check(same_rgb(old, now), "a widget container drew outside the canvas");
        }
    check(drawn, "the widget containers drew nothing inside the canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

void focused_widget_survives_culling() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({widget_item("w", 100, 50, 200, 80)}));
    InputBuilder builder;
    canvas.set_widget_builder(builder.callback());
    h.frame();
    h.frame();
    check(canvas.element()->GetNumChildren() == 1, "the widget has no container");
    auto* container = canvas.element()->GetChild(0);
    auto* input = container->GetChild(0);
    input->Focus();
    h.context().ProcessTextInput("ab");
    for (int k = 0; k < 10; ++k) {
        canvas.set_view({{5000, 0}, 1, 1});
        h.frame();
        check(canvas.element()->GetNumChildren() == 1 && canvas.element()->GetChild(0) == container,
            "the focused container was removed");
    }
    canvas.set_view({});
    h.frame();
    h.context().ProcessTextInput("c");
    h.frame();
    check(input->GetAttribute<Rml::String>("value", "") == "abc", "typing into the widget lost text");
    check(canvas.element()->GetChild(0) == container && container->GetChild(0) == input && builder.runs == 1,
        "the widget was built again");
    input->Blur();
    canvas.set_view({{5000, 0}, 1, 1});
    h.frame();
    check(canvas.element()->GetNumChildren() == 0 && canvas.stats().widgets == 0,
        "a container without focus stayed out of view");
    canvas.set_view({});
    h.frame();
    check(canvas.element()->GetNumChildren() == 1 && builder.runs == 2, "the widget was not built again");
    canvas.element()->GetChild(0)->GetChild(0)->Focus();
    canvas.set_layer("a", 0, layer_of({}));
    h.frame();
    check(canvas.element()->GetNumChildren() == 0, "a focused container outlived its item");
    check(h.log.empty(), "RmlUi logged a message");
}

void mouse_down_on_a_widget_is_not_a_canvas_press() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({widget_item("w", 100, 50, 200, 80)}));
    InputBuilder builder;
    canvas.set_widget_builder(builder.callback());
    h.frame();
    h.frame();
    auto* input = canvas.element()->GetChild(0)->GetChild(0);
    move_to(h, 150, 65);
    click(h);
    check(h.context().GetFocusElement() == input, "the click did not focus the widget");
    h.context().ProcessKeyDown(Rml::Input::KI_LEFT, 0);
    h.context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    check(presses(canvas).empty(), "a press or key on the widget reached the canvas");
    move_to(h, 300, 65);
    click(h);
    const auto events = presses(canvas);
    check((types(events) == std::vector<Type>{Type::Down, Type::Up, Type::Click}) && events[0].item.empty(),
        "a press beside the widget was not a canvas press");
    check(h.context().GetFocusElement() == canvas.element(), "the press beside the widget did not focus the canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

// Tab during a press moves keyboard focus to a widget on the canvas: the press ends with one cancelled Up, then the
// canvas reports the focus loss.
void focus_moving_to_a_widget_cancels_the_press() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    canvas.set_layer("a", 0, layer_of({widget_item("w", 100, 50, 200, 80)}));
    InputBuilder builder;
    canvas.set_widget_builder(builder.callback());
    h.frame();
    h.frame();
    auto* input = canvas.element()->GetChild(0)->GetChild(0);
    move_to(h, 300, 150);
    h.context().ProcessMouseButtonDown(0, 0);
    check(h.context().GetFocusElement() == canvas.element() && types(presses(canvas)) == std::vector<Type>{Type::Down},
        "the press did not focus the canvas");
    h.context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
    check(h.context().GetFocusElement() == input, "Tab did not move keyboard focus to the widget");
    auto events = canvas.take_events();
    events.erase(std::remove_if(events.begin(), events.end(), [](const CanvasEvent& event) {
        return event.type == Type::Key || event.type == Type::Move;
    }), events.end());
    check((types(events) == std::vector<Type>{Type::Up, Type::Focus}) && events[0].cancelled && events[1].left,
        "focus moving to a widget did not end the press cancelled before the focus loss");
    move_to(h, 320, 150);
    h.context().ProcessMouseButtonUp(0, 0);
    check(presses(canvas).empty(), "the release after the cancelled press was reported");
    check(h.log.empty(), "RmlUi logged a message");
}


const AccessibleControl* find_control(const AccessibilityFrame& frame, std::string_view id) {
    for (const auto& control : frame.controls)
        if (control.id == id) return &control;
    return nullptr;
}

bool same_rect(const Rect& a, const Rect& b) {
    return close(a.x, b.x) && close(a.y, b.y) && close(a.width, b.width) && close(a.height, b.height);
}

// View dp bounds as the frame takes them: framebuffer pixels clipped to the canvas's content box, divided by the
// framebuffer scale.
Rect logical_bounds(const Canvas& canvas, const Rect& view, float framebuffer_scale) {
    auto* element = canvas.element();
    const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Content);
    const double ratio = element->GetContext()->GetDensityIndependentPixelRatio();
    const double left = std::max<double>(offset.x + view.x * ratio, offset.x);
    const double top = std::max<double>(offset.y + view.y * ratio, offset.y);
    const double right = std::min<double>(offset.x + (view.x + view.width) * ratio, offset.x + size.x);
    const double bottom = std::min<double>(offset.y + (view.y + view.height) * ratio, offset.y + size.y);
    return {static_cast<float>(left / framebuffer_scale), static_cast<float>(top / framebuffer_scale),
        static_cast<float>((right - left) / framebuffer_scale), static_cast<float>((bottom - top) / framebuffer_scale)};
}

// 50 items in a row, 20 of them visible and 15 of those named; the canvas sits at (20, 10) px at a dp ratio of 2,
// published at a framebuffer scale of 1.25, so each conversion shows.
void visible_named_items_are_published() {
    CanvasHarness h(2, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    auto& element = *canvas.element();
    element.SetProperty("margin-left", "20px");
    element.SetProperty("margin-top", "10px");
    element.SetProperty("width", "296px");
    element.SetProperty("height", "200px");
    std::vector<CanvasItem> items;
    for (int k = 0; k < 50; ++k) {
        const double x = 7.5 * (k - 15);
        auto item = rect("i" + std::to_string(k), x, 10, x + 6, 30, "charts.blue");
        if (k < 15 || k >= 20) item.accessible_name = "Item " + std::to_string(k);
        items.push_back(std::move(item));
    }
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    canvas.set_selection({"i21", "i40"});
    h.frame();
    h.frame();
    constexpr float scale = 1.25f;
    AccessibilityFrame frame;
    frame.controls.emplace_back("host/pane", "", "Pane", AccessibleRole::Group, Rect{0, 0, 100, 100});
    canvas.describe_accessibility(frame, "host/pane", scale);
    check(frame.controls.size() == 17, "the frame did not gain the list and the 15 visible named items");
    const auto& list = frame.controls[1];
    check(list.id == "host/canvas/c" && list.parent == "host/pane" && list.role == AccessibleRole::List &&
        list.multiple && list.focusable && !list.invokable,
        "the list is not a focusable multiple-selection List under the parent");
    check(same_rect(list.bounds, {20 / scale, 10 / scale, 296 / scale, 200 / scale}),
        "the list's bounds are not the canvas's content box in logical pixels");
    const std::string prefix = "host/canvas/c/item/";
    std::set<int> published;
    for (std::size_t k = 2; k < frame.controls.size(); ++k) {
        const auto& control = frame.controls[k];
        check(control.id.compare(0, prefix.size(), prefix) == 0 && control.parent == list.id &&
            control.role == AccessibleRole::ListItem && control.enabled && control.focusable && control.invokable,
            "an item is not a focusable, invokable ListItem of the list");
        const auto id = control.id.substr(prefix.size());
        const int index = std::stoi(id.substr(1));
        check(index >= 20 && index < 35 && control.name == "Item " + std::to_string(index),
            "an item out of view or without an accessible name was published");
        check(control.selected == std::optional<bool>(id == "i21"), "selected does not follow set_selection");
        check(same_rect(control.bounds, logical_bounds(canvas, *canvas.item_bounds(id), scale)),
            "an item's bounds are not its item_bounds() in logical pixels, clipped");
        check(published.empty() || index == *published.rbegin() + 1, "the items are not in drawing order");
        published.insert(index);
    }
    check(published.size() == 15, "an item was published twice");
    // i34 draws from 142.5 to 148.5 dp, past the canvas's right edge at 148.
    const auto* cut = find_control(frame, prefix + "i34");
    check(cut && close(cut->bounds.x + cut->bounds.width, (20 + 296) / scale) &&
        close(canvas.item_bounds("i34")->width, 6), "the item at the edge was not clipped to the canvas");
    check(frame.focused.empty(), "frame.focused was set without focus");
    AccessibilityFrame invalid;
    canvas.describe_accessibility(invalid, "", 0);
    canvas.describe_accessibility(invalid, "", std::numeric_limits<float>::infinity());
    check(invalid.controls.empty(), "a framebuffer scale that is not positive and finite described the canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

// Publishing a layer of 20,000 named items costs the items near the canvas, not the layer.
void publishing_costs_the_visible_items() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto items = *grid_layer("g", 200, 100);
    for (auto& item : items) item.accessible_name = "Cell " + item.id;
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    h.frame();
    canvas_index_visits = 0;
    AccessibilityFrame frame;
    canvas.describe_accessibility(frame, "", 1);
    // 20 columns start before x = 640 and 13 rows before y = 400.
    check(frame.controls.size() == 1 + 20 * 13, "the visible cells were not published");
    check(canvas_index_visits <= 2 * 20 * 13, "publishing visited more than the items near the canvas");
    check(h.log.empty(), "RmlUi logged a message");
}

void focus_is_published_while_the_canvas_has_it() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    std::vector<CanvasItem> items;
    for (const auto& [id, x] : {std::pair<std::string, double>{"a", 100}, {"b", 200}, {"c", 300}, {"far", 5000}}) {
        auto item = marker(id, x, 100, 10);
        item.accessible_name = "Key " + id;
        items.push_back(std::move(item));
    }
    canvas.set_layer("a", 0, layer_of(std::move(items)));
    h.frame();
    h.frame();
    const auto focused = [&] {
        AccessibilityFrame frame;
        canvas.describe_accessibility(frame, "", 1);
        return frame.focused;
    };
    check(focused().empty(), "frame.focused was set without focus");
    check(canvas.focus_item("b") && focused().empty(), "item focus was published without the element's focus");
    canvas.element()->Focus();
    check(focused() == "host/canvas/c/item/b", "the focused item was not published while the canvas has focus");
    canvas.focus_item("far");
    check(focused() == "host/canvas/c", "focus on an item out of view did not stay on the list");
    canvas.focus_item("b");
    canvas.element()->Blur();
    check(focused().empty(), "frame.focused was set after Blur()");
    check(h.log.empty(), "RmlUi logged a message");
}

AccessibilityRequest request(AccessibleAction action, std::string id) { return {action, std::move(id), {}}; }

void requests_map_to_events() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* pane = h.body().AppendChild(h.body().GetOwnerDocument()->CreateElement("div"));
    pane->SetProperty("display", "block");
    Canvas canvas(*pane, "c");
    Canvas other(h.body(), "d");
    for (auto* each : {&canvas, &other}) {
        each->element()->SetProperty("width", "400px");
        each->element()->SetProperty("height", "150px");
    }
    std::vector<CanvasItem> items;
    for (const auto& [id, x] : {std::pair<std::string, double>{"a", 100}, {"b", 200}, {"c", 300}, {"x", 50}}) {
        auto item = marker(id, x, 100, 10);
        if (id != "x") item.accessible_name = "Key " + id;
        items.push_back(std::move(item));
    }
    canvas.set_layer("a", 0, layer_of(items));
    other.set_layer("a", 0, layer_of({items[1]}));
    h.frame();
    h.frame();
    canvas.take_events();
    using Action = AccessibleAction;
    check(canvas.handle_accessibility(request(Action::Invoke, "host/canvas/c/item/b")), "Invoke on b was refused");
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Activate && events[0].item == "b" &&
        same_point(events[0].content, {200, 100}) && same_point(events[0].view, {200, 100}),
        "Invoke on b did not give Activate on b");
    check(canvas.focused_item().empty(), "Invoke moved item focus");
    check(canvas.handle_accessibility(request(Action::Focus, "host/canvas/c/item/c")), "Focus on c was refused");
    events = canvas.take_events();
    check(canvas.focused_item() == "c" && h.context().GetFocusElement() == canvas.element(),
        "Focus on c did not move item focus and keyboard focus");
    check(events.size() == 1 && events[0].type == Type::Focus && events[0].item == "c" && !events[0].left &&
        same_point(events[0].content, {300, 100}), "Focus on c did not give one Focus event on c");
    for (const auto& [action, id] : {std::pair<Action, std::string>{Action::Select, "a"}, {Action::AddSelection, "b"},
             {Action::RemoveSelection, "c"}}) {
        check(canvas.handle_accessibility(request(action, "host/canvas/c/item/" + id)) && canvas.focused_item() == id,
            "a selection request did not move item focus");
        events = canvas.take_events();
        check(events.size() == 1 && events[0].type == Type::Focus && events[0].item == id,
            "a selection request did not give one Focus event");
    }
    const auto unchanged = [&](const AccessibilityRequest& r) {
        return !canvas.handle_accessibility(r) && canvas.focused_item() == "c" && canvas.take_events().empty();
    };
    check(unchanged(request(Action::Focus, "host/other/x")), "a request for another control was handled");
    check(h.context().GetFocusElement() == canvas.element() && canvas.handle_accessibility(
        request(Action::Focus, "host/canvas/c")) && canvas.focused_item() == "c" && canvas.take_events().empty(),
        "Focus on the list of a focused canvas changed item focus or queued an event");
    for (const auto action : {Action::Invoke, Action::Select, Action::AddSelection, Action::Expand})
        check(unchanged(request(action, "host/canvas/c")), "a request other than Focus for the list was handled");
    check(unchanged(request(Action::Focus, "host/canvas/c/item/x")), "an item without a name took focus");
    check(unchanged(request(Action::Focus, "host/canvas/c/item/missing")), "an unknown item took focus");
    check(unchanged(request(Action::Expand, "host/canvas/c/item/a")), "Expand was handled");
    check(unchanged(request(Action::Invoke, "host/canvas/d/item/b")), "the other canvas's item was handled");
    check(other.handle_accessibility(request(Action::Invoke, "host/canvas/d/item/b")) &&
        other.take_events().size() == 1 && canvas.take_events().empty(), "the other canvas did not handle its item");
    AccessibilityFrame frame;
    canvas.describe_accessibility(frame, "", 1);
    other.describe_accessibility(frame, "", 1);
    std::set<std::string> ids;
    for (const auto& control : frame.controls) ids.insert(control.id);
    check(frame.controls.size() == 6 && ids.size() == 6, "two canvases published one ID twice");
    canvas.set_layer("a", 0, layer_of({items[0], items[2]}));
    check(unchanged(request(Action::Invoke, "host/canvas/c/item/b")) &&
        unchanged(request(Action::Focus, "host/canvas/c/item/b")), "a request for a removed item was handled");
    canvas.element()->SetProperty("visibility", "hidden");
    h.frame();
    canvas.take_events();
    AccessibilityFrame hidden;
    canvas.describe_accessibility(hidden, "", 1);
    check(hidden.controls.empty() && !canvas.handle_accessibility(request(Action::Invoke, "host/canvas/c/item/a")),
        "a hidden canvas was described or handled a request");
    canvas.element()->RemoveProperty("visibility");
    h.body().RemoveChild(pane);
    h.frame();
    AccessibilityFrame detached;
    canvas.describe_accessibility(detached, "", 1);
    check(!canvas.attached() && detached.controls.empty() &&
        !canvas.handle_accessibility(request(Action::Focus, "host/canvas/c/item/a")) && canvas.take_events().empty(),
        "a detached canvas was described or handled a request");
    check(h.log.empty(), "RmlUi logged a message");
}

// The element gaining or losing keyboard focus queues Focus, wherever focus comes from or goes; the host's own
// focus_item() and keys do not.
void focus_events_follow_the_element() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto a = marker("a", 100, 100, 10), b = marker("b", 200, 100, 10);
    a.accessible_name = "Key a";
    b.accessible_name = "Key b";
    canvas.set_layer("a", 0, layer_of({a, b, widget_item("w", 300, 50, 400, 80)}));
    InputBuilder builder;
    canvas.set_widget_builder(builder.callback());
    h.frame();
    h.frame();
    auto* input = canvas.element()->GetChild(0)->GetChild(0);
    canvas.take_events();
    check(canvas.focus_item("a") && canvas.take_events().empty(), "focus_item() queued an event");
    canvas.element()->Focus();
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && !events[0].left && events[0].item == "a" &&
        same_point(events[0].content, {100, 100}), "gaining focus did not give one Focus on the focused item");
    canvas.focus_item("b");
    h.context().ProcessKeyDown(Rml::Input::KI_RIGHT, 0);
    events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Key, "focus_item() or a key queued Focus");
    input->Focus();
    events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && events[0].left && events[0].item == "b",
        "focus moving into a widget did not give one Focus with left");
    canvas.element()->Focus();
    events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && !events[0].left,
        "focus moving from a widget to the canvas did not give one Focus");
    canvas.element()->Blur();
    events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && events[0].left, "Blur() did not give Focus with left");
    move_to(h, 100, 200);
    click(h);
    events = canvas.take_events();
    events.erase(std::remove_if(events.begin(), events.end(), [](const CanvasEvent& event) {
        return event.type == Type::Move;
    }), events.end());
    check((types(events) == std::vector<Type>{Type::Focus, Type::Down, Type::Up, Type::Click}) && !events[0].left,
        "a press on the canvas did not give Focus before Down");
    check(h.log.empty(), "RmlUi logged a message");
}

// The list is focusable: Focus on it gives the canvas element keyboard focus and keeps the focused item.
void list_focus_request_focuses_the_canvas() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto a = marker("a", 100, 100, 10), b = marker("b", 200, 100, 10);
    a.accessible_name = "Key a";
    b.accessible_name = "Key b";
    canvas.set_layer("a", 0, layer_of({a, b}));
    h.frame();
    h.frame();
    canvas.focus_item("b");
    canvas.take_events();
    const auto list = request(AccessibleAction::Focus, "host/canvas/c");
    check(canvas.handle_accessibility(list) && h.context().GetFocusElement() == canvas.element() &&
        canvas.focused_item() == "b", "Focus on the list did not focus the canvas or changed the focused item");
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && !events[0].left && events[0].item == "b",
        "Focus on the list did not give one Focus on the focused item");
    check(canvas.handle_accessibility(list) && canvas.take_events().empty(),
        "Focus on the list of a focused canvas queued an event");
    AccessibilityFrame frame;
    canvas.describe_accessibility(frame, "", 1);
    check(frame.focused == "host/canvas/c/item/b", "the focused item was not published after Focus on the list");
    canvas.element()->Blur();
    canvas.take_events();
    canvas.element()->SetProperty("visibility", "hidden");
    h.frame();
    check(!canvas.handle_accessibility(list) && h.context().GetFocusElement() != canvas.element() &&
        canvas.take_events().empty(), "a hidden canvas took Focus on its list");
    check(h.log.empty(), "RmlUi logged a message");
}

std::string construction_refusal(Rml::Element& parent, std::string id) {
    try {
        Canvas canvas(parent, std::move(id));
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return {};
}

// A canvas ID never contains "/", so "host/canvas/<id>/item/<item id>" names one canvas's item whatever the item ID.
void canvas_ids_cannot_collide() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    check(construction_refusal(h.body(), "") == "Empty canvas ID", "an empty canvas ID was not refused");
    check(construction_refusal(h.body(), "a/item/x") == "Invalid canvas ID: a/item/x",
        "a canvas ID with '/' was not refused by ID");
    check(construction_refusal(h.body(), "a/") == "Invalid canvas ID: a/", "a trailing '/' was not refused");
    check(h.body().GetNumChildren() == 0, "a refused canvas left an element");
    Canvas canvas(h.body(), "a"), other(h.body(), "b");
    for (auto* each : {&canvas, &other}) {
        each->element()->SetProperty("width", "400px");
        each->element()->SetProperty("height", "150px");
    }
    auto item = marker("x/item/y", 100, 100, 10);
    item.accessible_name = "Slashed";
    canvas.set_layer("a", 0, layer_of({item}));
    other.set_layer("a", 0, layer_of({marker("z", 100, 100, 10)}));
    h.frame();
    h.frame();
    AccessibilityFrame frame;
    canvas.describe_accessibility(frame, "", 1);
    check(find_control(frame, "host/canvas/a/item/x/item/y"), "an item ID with '/' was not published verbatim");
    const auto invoke = [](std::string id) { return request(AccessibleAction::Invoke, std::move(id)); };
    check(canvas.handle_accessibility(invoke("host/canvas/a/item/x/item/y")),
        "a request for an item ID with '/' was refused");
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Activate && events[0].item == "x/item/y",
        "the request did not activate the item it names");
    check(!canvas.handle_accessibility(invoke("host/canvas/b/item/z")) &&
        !canvas.handle_accessibility(invoke("host/canvas/a/item/z")) && canvas.take_events().empty(),
        "a request for another canvas's item was handled");
    check(h.log.empty(), "RmlUi logged a message");
}

// RmlUi keeps one focus element per context, so focus moving to the workbench's context leaves the canvas focused in
// the content context until the host blurs it there.
void blurring_the_content_context_ends_the_focus_claim() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    fill_frame(h, canvas);
    auto a = marker("a", 100, 100, 10);
    a.accessible_name = "Key a";
    canvas.set_layer("a", 0, layer_of({a}));
    h.frame();
    h.frame();
    canvas.focus_item("a");
    canvas.element()->Focus();
    canvas.take_events();
    const auto focused = [&] {
        AccessibilityFrame frame;
        canvas.describe_accessibility(frame, "", 1);
        return frame.focused;
    };
    auto* workbench = Rml::GetContext("rmlui-visual-workbench");
    check(workbench && workbench != &h.context(), "the workbench context was not found");
    auto* document = workbench->GetDocument(0);
    check(document && document->Focus(), "focus did not move to the workbench's document");
    h.frame();
    check(focused() == "host/canvas/c/item/a" && canvas.take_events().empty(),
        "focus in another context ended the canvas's focus claim");
    h.context().GetFocusElement()->Blur();
    auto events = canvas.take_events();
    check(events.size() == 1 && events[0].type == Type::Focus && events[0].left && events[0].item == "a",
        "blurring the content context did not queue one Focus loss");
    check(focused().empty(), "the canvas kept its focus claim after the content context was blurred");
    check(h.log.empty(), "RmlUi logged a message");
}

bool meets(const ContentRect& a, const ContentRect& b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}

template <typename Body>
bool refuses(Body body) {
    try {
        body();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

// The diagnostics' clip n as canvas_diagnostics.hpp places it, in content coordinates.
ContentRect diagnostic_clip(std::size_t n, double f) {
    const double x = static_cast<double>(n % 40) * f, y = 32 + 34.0 * static_cast<double>(n / 40);
    return {x + 1, y, x + f - 1, y + 28};
}

bool view_rect_is(const std::optional<Rect>& box, double x0, double y0, double x1, double y1) {
    return box && close(box->x, x0) && close(box->y, y0) && close(box->x + box->width, x1) &&
        close(box->y + box->height, y1);
}

void diagnostics_scene_follows_its_contract() {
    CanvasHarness h(1, 900, 600);
    Canvas canvas(h.body(), "diagnostics");
    fill_frame(h, canvas);
    std::vector<std::string> built;
    canvas.set_widget_builder([&](const CanvasItem& item, Rml::Element&) { built.push_back(item.id); });
    show_canvas_diagnostics(canvas);
    canvas.set_view({{0, 0}, 4, 1});
    h.frame();
    h.frame();
    // f = 24 at 4 dp per frame: clip 41 is row 1, slot 1.
    check(view_rect_is(canvas.item_bounds("clip.41"), 100, 66, 188, 94) &&
        view_rect_is(canvas.item_bounds("label.41"), 104, 78, 184, 92), "clip 41 is not where the header puts it");
    check(view_rect_is(canvas.item_bounds("key.41.0"), 116, 68, 124, 76) &&
        view_rect_is(canvas.item_bounds("key.41.1"), 164, 68, 172, 76), "clip 41's keys are not on its top band");
    check(view_rect_is(canvas.item_bounds("ruler.label.3"), 292, 0, 336, 14) && canvas.item_bounds("ruler.major.39") &&
        canvas.item_bounds("ruler.minor.39.3") && canvas.item_bounds("link") && canvas.item_bounds("widget") &&
        !canvas.item_bounds("clip.1000") && canvas.item_bounds("clip.999"), "the scene lacks an item it documents");
    check(canvas.stats().text_sizes == 1, "the scene uses more than one text size");
    check(built == std::vector<std::string>{"widget"}, "the widget builder did not run for the widget item alone");
    check(canvas.hit({144, 85}) == std::optional<std::string>("clip.41"), "a label took a hit from its clip");
    check(canvas.hit({120, 72}) == std::optional<std::string>("key.41.0"), "a key did not take a hit over its clip");
    check(!canvas.hit({20, 20}) && canvas.hit({240, 40}) == std::optional<std::string>("clip.2"),
        "the ruler or the playhead took a hit");
    const auto at = [&](double x, double y) { return h.pixel(static_cast<int>(x), static_cast<int>(y)); };
    check(same_rgb(at(180, 70), h.theme_color("charts.blue")), "a clip does not draw in charts.blue");
    check(same_rgb(at(120, 72), h.theme_color("charts.green")), "a key does not draw in charts.green");
    check(same_rgb(at(96, 20), h.theme_color("editorRuler.foreground")), "a major tick does not draw its color");
    // focusBorder and list.activeSelectionBackground are translucent in Dark 2026.
    const auto background = h.theme_color("editor.background");
    check(close_rgb(at(240, 10), over(h.theme_color("focusBorder"), background)),
        "the playhead does not draw in focusBorder");
    canvas.set_selection({"clip.41"});
    h.frame();
    check(close_rgb(at(180, 70), over(h.theme_color("list.activeSelectionBackground"), background)),
        "a selected clip did not draw in list.activeSelectionBackground");
    set_diagnostic_playhead(canvas, 30);
    h.frame();
    check(canvas.stats().tiles_built == canvas.stats().visible_tiles &&
        close_rgb(at(120, 10), over(h.theme_color("focusBorder"), background)) && close_rgb(at(240, 10), background),
        "moving the playhead rebuilt more than its layer or did not draw it");
    check(refuses([&] { show_canvas_diagnostics(canvas, {10, 0}); }) &&
        refuses([&] { set_diagnostic_playhead(canvas, std::nan("")); }),
        "a bad frame count or playhead frame was accepted");
    CanvasDiagnostics empty;
    empty.clips = 0;
    show_canvas_diagnostics(canvas, empty);
    h.frame();
    check(!canvas.item_bounds("clip.0") && !canvas.item_bounds("link") && canvas.item_bounds("ruler.label.0"),
        "a scene without clips kept clips or lost its ruler");
    check(h.log.empty(), "RmlUi logged a message");
}

// The clips meeting the view's visible area, the canvas grown by canvas_cull_margin on each side, as tiles see it.
std::size_t visible_clips(const CanvasView& view, CanvasPoint size, std::size_t clips, double f) {
    const double m = canvas_cull_margin;
    const ContentRect area{view.origin.x - m / view.scale_x, view.origin.y - m / view.scale_y,
        view.origin.x + (size.x + m) / view.scale_x, view.origin.y + (size.y + m) / view.scale_y};
    std::size_t count = 0;
    for (std::size_t n = 0; n < clips; ++n) count += meets(diagnostic_clip(n, f), area) ? 1 : 0;
    return count;
}

// What the canvas builds for the clips, labels and keys in a tile at ratio 1: the tile queries each layer's items
// meeting its rectangle grown by the layer's extent, the clips layer's by its 11 px text and the keys layer's by half
// a key, each plus the fixed extent.
std::size_t tile_items(const CanvasView& view, std::int64_t i, std::int64_t j, std::size_t clips, double f) {
    const double tile = canvas_tile_px, sx = view.scale_x, sy = view.scale_y;
    const auto grown = [&](double grow) {
        return ContentRect{(i * tile - grow) / sx, (j * tile - grow) / sy, ((i + 1) * tile + grow) / sx,
            ((j + 1) * tile + grow) / sy};
    };
    const auto text_area = grown(11 + canvas_fixed_extent_px), key_area = grown(4 + canvas_fixed_extent_px);
    std::size_t count = 0;
    for (std::size_t n = 0; n < clips; ++n) {
        const auto clip = diagnostic_clip(n, f);
        if (meets(clip, text_area)) ++count;
        if (meets({clip.left + 1, clip.top + 12, clip.right, clip.top + 26}, text_area)) ++count;
        for (const double x : {clip.left - 1 + f / 4, clip.left - 1 + 3 * f / 4})
            if (meets({x, clip.top + 6, x, clip.top + 6}, key_area)) ++count;
    }
    return count;
}

// The visible tiles' indices for a view of the canvas at (0, 0) in the frame, at ratio 1.
std::array<std::int64_t, 4> tile_range(const CanvasView& view, CanvasPoint size) {
    const double m = canvas_cull_margin, tile = canvas_tile_px;
    const double ox = view.origin.x * view.scale_x, oy = view.origin.y * view.scale_y;
    const auto first = [tile](double at) { return static_cast<std::int64_t>(std::floor(at / tile)); };
    return {first(ox - m), first(ox + size.x + m), first(oy - m), first(oy + size.y + m)};
}

// 10,000 clips with about 500 in view. The view sits at row 31, past the ruler, the link and the playhead, with its
// top-left 64 dp into a tile, so a pan of 40 dp stays in the built tiles.
void scale_10000_items() {
    CanvasHarness h(1, 900, 900);
    fill_body(h);
    const CanvasPoint size{855, 855};
    const double f = 24;
    const auto make = [&](std::size_t clips) {
        auto canvas = std::make_unique<Canvas>(h.body(), "scale");
        canvas->element()->SetProperty("width", "855px");
        canvas->element()->SetProperty("height", "855px");
        CanvasDiagnostics diagnostics;
        diagnostics.clips = clips;
        show_canvas_diagnostics(*canvas, diagnostics);
        return canvas;
    };
    const CanvasView start{{(512 + canvas_cull_margin) / 2.8, 2 * 512 + canvas_cull_margin}, 2.8, 1};
    auto canvas = make(10000);
    canvas->set_view(start);
    h.frame();
    const auto first = canvas->stats();
    const auto visible = visible_clips(start, size, 10000, f);
    check(visible >= 400 && visible <= 600, "the view does not show about 500 clips");
    check(first.items_built > 0 && first.items_built <= 2 * 4 * visible,
        "the first frame built more than twice the visible clips' items");

    auto view = start;
    view.pan(-40, 0);
    canvas->set_view(view);
    h.frame();
    check(canvas->stats().tiles_built == 0 && canvas->stats().strings_generated == 0,
        "a pan inside the built tiles built tiles or text");

    const auto before = tile_range(view, size);
    view.pan(-512, 0);
    canvas->set_view(view);
    h.frame();
    const auto after = tile_range(view, size);
    std::size_t fresh = 0;
    for (auto j = after[2]; j <= after[3]; ++j)
        for (auto i = after[0]; i <= after[1]; ++i)
            if (i < before[0] || i > before[1] || j < before[2] || j > before[3])
                fresh += tile_items(view, i, j, 10000, f);
    check(canvas->stats().tiles_built > 0 && canvas->stats().items_built <= fresh,
        "a pan into new tiles built more than the new tiles' items");
    canvas.reset();

    auto doubled = make(20000);
    doubled->set_view(start);
    h.frame();
    check(doubled->stats().items_built == first.items_built && doubled->stats().vertices_built == first.vertices_built,
        "20,000 clips built more than 10,000 for the same view");
    doubled.reset();

    // Continuous zoom at the view's centre: text keeps its one size and each frame builds what it shows.
    canvas = make(10000);
    view = start;
    view.scale_x = 1;
    canvas->set_view(view);
    for (int k = 0; k < 60; ++k) {
        view.zoom_x_at(size.x / 2, 1.03);
        canvas->set_view(view);
        h.frame();
        const auto& stats = canvas->stats();
        const auto shown = visible_clips(view, size, 10000, f);
        check(stats.text_sizes == 1, "zooming created a text size");
        check(stats.tiles_built > 0 && stats.items_built <= 2 * 4 * shown,
            "a zoom frame built more than twice the visible items");
        check(stats.draws <= 5 * stats.visible_tiles * (1 + stats.text_sizes), "a zoom frame drew more than its tiles");
    }
    check(h.log.empty(), "RmlUi logged a message");
}

CanvasEvent wheel_at(CanvasPoint view, double wheel_y, bool ctrl, bool shift = false) {
    CanvasEvent event;
    event.type = Type::Wheel;
    event.view = view;
    event.wheel_y = wheel_y;
    event.ctrl = ctrl;
    event.shift = shift;
    return event;
}

CanvasEvent pointer_event(Type type, CanvasPoint view, std::string item = {}, int button = 0) {
    CanvasEvent event;
    event.type = type;
    event.view = view;
    event.item = std::move(item);
    event.button = button;
    return event;
}

// Ctrl+wheel zooms the allowed axes and keeps the content under the pointer where it was.
void navigation_zooms_about_the_pointer() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    canvas.set_view({{10, 5}, 2, 3});
    CanvasNavigation navigation;
    const CanvasPoint pointer{150, 80};
    auto under = canvas.view().to_content(pointer);
    check(navigate_canvas(canvas, navigation, wheel_at(pointer, -2, true)), "Ctrl+wheel was not consumed");
    auto still = canvas.view().to_view(under);
    check(near(canvas.view().scale_x, 2 * 1.25 * 1.25) && canvas.view().scale_y == 3 && canvas.view().origin.y == 5 &&
        std::abs(still.x - pointer.x) < 1e-9, "Ctrl+wheel did not zoom x about the pointer alone");
    navigation.zoom_y = true;
    under = canvas.view().to_content(pointer);
    check(navigate_canvas(canvas, navigation, wheel_at(pointer, 1, true)), "Ctrl+wheel on both axes was not consumed");
    still = canvas.view().to_view(under);
    check(near(canvas.view().scale_x, 2 * 1.25) && near(canvas.view().scale_y, 3 / 1.25) &&
        std::abs(still.x - pointer.x) < 1e-9 && std::abs(still.y - pointer.y) < 1e-9,
        "Ctrl+wheel did not zoom both axes about the pointer");
    navigation.zoom_x = navigation.zoom_y = false;
    const auto view = canvas.view();
    check(!navigate_canvas(canvas, navigation, wheel_at(pointer, 1, true)) && same(canvas.view(), view),
        "Ctrl+wheel without a zoom axis was consumed or changed the view");
}

// The wheel pans, a drag from empty space pans with the pointer, and everything else stays the host's.
void navigation_reports_what_it_consumed() {
    CanvasHarness h(1, 640, 400);
    Canvas canvas(h.body(), "c");
    canvas.set_view({{10, 5}, 2, 4});
    CanvasNavigation navigation;
    check(navigate_canvas(canvas, navigation, wheel_at({100, 100}, 2, false)) && near(canvas.view().origin.y, 25) &&
        canvas.view().origin.x == 10, "a wheel did not pan the content up by its lines");
    check(navigate_canvas(canvas, navigation, wheel_at({100, 100}, -1, false, true)) &&
        near(canvas.view().origin.x, -10), "Shift+wheel did not pan horizontally");
    auto sideways = wheel_at({100, 100}, 0, false);
    sideways.wheel_x = 1;
    check(navigate_canvas(canvas, navigation, sideways) && near(canvas.view().origin.x, 10),
        "a horizontal wheel did not pan horizontally");
    navigation.wheel_step = 0;
    auto view = canvas.view();
    check(!navigate_canvas(canvas, navigation, wheel_at({100, 100}, 2, false)) && same(canvas.view(), view),
        "a wheel with no step was consumed or panned");

    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Down, {100, 100}, "a")) && !navigation.pan,
        "a Down on an item was consumed or started a pan");
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Drag, {120, 100}, "a")) && same(canvas.view(), view),
        "a Drag of an item was consumed or panned");
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Up, {120, 100}, "a")),
        "an Up of an item was consumed");
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Down, {100, 100}, {}, 1)) && !navigation.pan,
        "a Down of another button started a pan");
    navigation.drag_pans = false;
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Down, {100, 100})) && !navigation.pan,
        "a Down started a pan without drag_pans");
    navigation.drag_pans = true;
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Down, {100, 100})) && navigation.pan,
        "a Down on empty space was consumed or started no pan");
    check(navigate_canvas(canvas, navigation, pointer_event(Type::Drag, {130, 90})) &&
        near(canvas.view().origin.x, view.origin.x - 15) && near(canvas.view().origin.y, view.origin.y + 2.5),
        "a Drag of the pan was not consumed or did not move the content with the pointer");
    check(navigate_canvas(canvas, navigation, pointer_event(Type::Up, {130, 90})) && !navigation.pan,
        "the Up of the pan was not consumed or did not end it");
    view = canvas.view();
    for (const auto type : {Type::Click, Type::Move, Type::Key, Type::Focus, Type::Activate})
        check(!navigate_canvas(canvas, navigation, pointer_event(type, {100, 100})) && same(canvas.view(), view),
            "an event that does not navigate was consumed or changed the view");
}

// A press that ends cancelled ends its pan where it is, and nothing after it pans further.
void cancelled_drags_do_not_pan_further() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    auto* document = h.body().GetOwnerDocument();
    auto* other = h.body().AppendChild(document->CreateElement("div"));
    other->SetProperty("display", "block");
    other->SetProperty("tab-index", "auto");
    other->SetProperty("height", "20px");
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "400px");
    canvas.element()->SetProperty("height", "300px");
    canvas.set_layer("a", 0, layer_of({rect("r", 300, 200, 350, 250, "charts.blue")}));
    h.frame();
    CanvasNavigation navigation;
    const auto navigate = [&] {
        for (const auto& event : canvas.take_events()) navigate_canvas(canvas, navigation, event);
    };
    const auto top = canvas.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    move_to(h, top.x + 100, top.y + 100);
    h.context().ProcessMouseButtonDown(0, 0);
    move_to(h, top.x + 110, top.y + 100);
    move_to(h, top.x + 140, top.y + 120);
    navigate();
    check(navigation.pan && near(canvas.view().origin.x, -40) && near(canvas.view().origin.y, -20),
        "a drag from empty space did not pan with the pointer");
    other->Focus();
    navigate();
    check(!navigation.pan, "a cancelled press did not end the pan");
    const auto view = canvas.view();
    move_to(h, top.x + 200, top.y + 150);
    h.context().ProcessMouseButtonUp(0, 0);
    navigate();
    check(!navigate_canvas(canvas, navigation, pointer_event(Type::Drag, {250, 200})) && same(canvas.view(), view),
        "the pointer went on panning after the press was cancelled");
    check(h.log.empty(), "RmlUi logged a message");
}

void dashed_strokes_and_diagram_2d_navigation() {
    CanvasHarness h(1, 640, 400);
    fill_body(h);
    Canvas canvas(h.body(), "c");
    canvas.element()->SetProperty("width", "400px");
    canvas.element()->SetProperty("height", "300px");

    CanvasItem dashed;
    dashed.id = "dash";
    dashed.shape = CanvasShape::Bezier;
    dashed.points = {{20, 40}, {120, 40}, {180, 200}, {300, 200}};
    dashed.style.stroke = "charts.blue";
    dashed.style.stroke_dp = 2.0f;
    dashed.style.dash_dp = 6.0f;
    dashed.style.gap_dp = 4.0f;
    canvas.set_layer("a", 0, layer_of({dashed}));
    h.frame();
    check(canvas.stats().items_built > 0u && canvas.stats().dropped_items == 0u,
        "dashed bezier curve rendered cleanly");

    CanvasNavigation nav = CanvasNavigation::diagram_2d();
    check(nav.wheel_zooms && nav.zoom_x && nav.zoom_y && nav.middle_drag_pans,
        "diagram_2d enables uniform zoom and middle drag pan");
    canvas.set_view({{0, 0}, 1, 1});
    check(navigate_canvas(canvas, nav, wheel_at({200, 150}, -1, false)),
        "plain wheel zooms in diagram_2d mode");
    check(near(canvas.view().scale_x, canvas.view().scale_y) && canvas.view().scale_x > 1.0,
        "plain wheel zoomed both axes uniformly");
    check(h.log.empty(), "dashed stroke and diagram_2d navigation logged no errors");
}
}

int main() {
    return run_cases("canvas_test.cpp", {
        {"view_round_trips", view_round_trips},
        {"zoom_keeps_the_anchor_and_y", zoom_keeps_the_anchor_and_y},
        {"zoom_y_keeps_the_anchor_and_x", zoom_y_keeps_the_anchor_and_x},
        {"zoom_clamps_to_the_minimum", zoom_clamps_to_the_minimum},
        {"pan_moves_the_content_with_the_drag", pan_moves_the_content_with_the_drag},
        {"zoom_ignores_invalid_input", zoom_ignores_invalid_input},
        {"element_follows_its_box_and_ratio", element_follows_its_box_and_ratio},
        {"view_size_is_the_content_box", view_size_is_the_content_box},
        {"invalid_views_are_refused", invalid_views_are_refused},
        {"a_parent_outside_a_document_is_refused", a_parent_outside_a_document_is_refused},
        {"markup_cannot_make_a_canvas", markup_cannot_make_a_canvas},
        {"canvas_outlives_its_parent", canvas_outlives_its_parent},
        {"canvas_outlives_its_context", canvas_outlives_its_context},
        {"view_size_needs_a_context", view_size_needs_a_context},
        {"bad_layers_are_refused", bad_layers_are_refused},
        {"rect_pixels_take_the_theme_color", rect_pixels_take_the_theme_color},
        {"drawing_stays_inside_the_canvas", drawing_stays_inside_the_canvas},
        {"items_cross_tile_edges_without_seams", items_cross_tile_edges_without_seams},
        {"feathered_edges_have_coverage_levels", feathered_edges_have_coverage_levels},
        {"pan_translates_retained_tiles", pan_translates_retained_tiles},
        {"culling_builds_only_visible_items", culling_builds_only_visible_items},
        {"dense_tile_stops_at_the_vertex_cap", dense_tile_stops_at_the_vertex_cap},
        {"selection_rebuilds_its_tiles", selection_rebuilds_its_tiles},
        {"unchanged_selection_costs_a_comparison", unchanged_selection_costs_a_comparison},
        {"thin_shapes_draw_one_pixel_at_the_alpha", thin_shapes_draw_one_pixel_at_the_alpha},
        {"hairlines_keep_their_content_extent", hairlines_keep_their_content_extent},
        {"coverage_grows_with_size", coverage_grows_with_size},
        {"layers_draw_by_order_then_name", layers_draw_by_order_then_name},
        {"clipped_parent_limits_visible_tiles", clipped_parent_limits_visible_tiles},
        {"draws_far_from_the_origin", draws_far_from_the_origin},
        {"missing_italic_slants_only_until_registered", missing_italic_slants_only_until_registered},
        {"text_draws_in_the_document_font", text_draws_in_the_document_font},
        {"text_is_generated_at_its_pixel_size", text_is_generated_at_its_pixel_size},
        {"long_text_is_elided", long_text_is_elided},
        {"text_insets_stay_fixed_under_zoom", text_insets_stay_fixed_under_zoom},
        {"text_sizes_stay_bounded", text_sizes_stay_bounded},
        {"fractional_pan_moves_text_by_whole_pixels", fractional_pan_moves_text_by_whole_pixels},
        {"new_glyphs_refresh_built_tiles", new_glyphs_refresh_built_tiles},
        {"text_crosses_tile_edges_without_seams", text_crosses_tile_edges_without_seams},
        {"dense_text_stops_at_the_vertex_cap", dense_text_stops_at_the_vertex_cap},
        {"elision_keeps_code_points_and_marks", elision_keeps_code_points_and_marks},
        {"elision_cuts_keep_attached_code_points", elision_cuts_keep_attached_code_points},
        {"theme_change_reaches_offscreen_tiles", theme_change_reaches_offscreen_tiles},
        {"high_contrast_outlines_items", high_contrast_outlines_items},
        {"selection_uses_selected_colors", selection_uses_selected_colors},
        {"literal_canvas_colors", literal_canvas_colors},
        {"concave_canvas_polygon_with_holes", concave_canvas_polygon_with_holes},
        {"canvas_fills_polygon_with_collinear_hole_bridges", canvas_fills_polygon_with_collinear_hole_bridges},
        {"dp_change_matches_a_fresh_canvas", dp_change_matches_a_fresh_canvas},
        {"zooming_creates_no_text_sizes", zooming_creates_no_text_sizes},
        {"theme_colors_fall_back_to_transparent", theme_colors_fall_back_to_transparent},
        {"theme_swaps_rebuild_only_for_used_colors", theme_swaps_rebuild_only_for_used_colors},
        {"fallback_text_reaches_across_tile_edges", fallback_text_reaches_across_tile_edges},
        {"huge_text_keeps_tile_queries_small", huge_text_keeps_tile_queries_small},
        {"stale_tiles_ask_for_another_frame", stale_tiles_ask_for_another_frame},
        {"outside_glyphs_refresh_built_tiles", outside_glyphs_refresh_built_tiles},
        {"text_without_a_font_face_draws_nothing", text_without_a_font_face_draws_nothing},
        {"broken_variables_log_once_per_sheet", broken_variables_log_once_per_sheet},
        {"color_ids_dedupe_in_linear_steps", color_ids_dedupe_in_linear_steps},
        {"pixel_snapping_aligns_shapes_and_text", pixel_snapping_aligns_shapes_and_text},
        {"snapped_ink_follows_the_shape_across_tiles", snapped_ink_follows_the_shape_across_tiles},
        {"snapped_outlines_keep_one_device_pixel", snapped_outlines_keep_one_device_pixel},
        {"hit_picks_the_topmost_item", hit_picks_the_topmost_item},
        {"hit_matches_drawn_pixels", hit_matches_drawn_pixels},
        {"hit_respects_clipping_and_cover", hit_respects_clipping_and_cover},
        {"hit_costs_follow_nearby_items", hit_costs_follow_nearby_items},
        {"pointer_events_report_content_points", pointer_events_report_content_points},
        {"capture_ends_with_the_gesture", capture_ends_with_the_gesture},
        {"secondary_press_ends_where_the_pointer_leaves", secondary_press_ends_where_the_pointer_leaves},
        {"destroyed_focused_canvas_reports_the_loss", destroyed_focused_canvas_reports_the_loss},
        {"wheel_is_reported_and_stopped", wheel_is_reported_and_stopped},
        {"keys_are_reported_and_enter_activates", keys_are_reported_and_enter_activates},
        {"menu_keys_are_reported", menu_keys_are_reported},
        {"neighbors_step_by_position_within_a_row", neighbors_step_by_position_within_a_row},
        {"double_clicks_count_on_one_item", double_clicks_count_on_one_item},
        {"moves_report_hover_and_leave", moves_report_hover_and_leave},
        {"moves_keep_their_order", moves_keep_their_order},
        {"hiding_queues_one_leave", hiding_queues_one_leave},
        {"item_boxes_match_drawn_half_pixels", item_boxes_match_drawn_half_pixels},
        {"widget_builder_cannot_change_the_canvas", widget_builder_cannot_change_the_canvas},
        {"throwing_widget_builder_is_logged_once", throwing_widget_builder_is_logged_once},
        {"widget_scan_follows_the_widgets", widget_scan_follows_the_widgets},
        {"neighbor_steps_cost_the_row", neighbor_steps_cost_the_row},
        {"widgets_exist_only_for_visible_items", widgets_exist_only_for_visible_items},
        {"widget_follows_its_item_while_panning", widget_follows_its_item_while_panning},
        {"widgets_follow_a_layout_move", widgets_follow_a_layout_move},
        {"widgets_are_clipped_at_every_edge", widgets_are_clipped_at_every_edge},
        {"focused_widget_survives_culling", focused_widget_survives_culling},
        {"mouse_down_on_a_widget_is_not_a_canvas_press", mouse_down_on_a_widget_is_not_a_canvas_press},
        {"focus_moving_to_a_widget_cancels_the_press", focus_moving_to_a_widget_cancels_the_press},
        {"visible_named_items_are_published", visible_named_items_are_published},
        {"publishing_costs_the_visible_items", publishing_costs_the_visible_items},
        {"focus_is_published_while_the_canvas_has_it", focus_is_published_while_the_canvas_has_it},
        {"requests_map_to_events", requests_map_to_events},
        {"focus_events_follow_the_element", focus_events_follow_the_element},
        {"list_focus_request_focuses_the_canvas", list_focus_request_focuses_the_canvas},
        {"canvas_ids_cannot_collide", canvas_ids_cannot_collide},
        {"blurring_the_content_context_ends_the_focus_claim", blurring_the_content_context_ends_the_focus_claim},
        {"diagnostics_scene_follows_its_contract", diagnostics_scene_follows_its_contract},
        {"scale_10000_items", scale_10000_items},
        {"navigation_zooms_about_the_pointer", navigation_zooms_about_the_pointer},
        {"navigation_reports_what_it_consumed", navigation_reports_what_it_consumed},
        {"cancelled_drags_do_not_pan_further", cancelled_drags_do_not_pan_further},
        {"dashed_strokes_and_diagram_2d_navigation", dashed_strokes_and_diagram_2d_navigation},
    });
}
