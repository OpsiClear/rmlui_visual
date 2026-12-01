#include <rmlui_visual/canvas.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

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
    // A finite positive factor whose product underflows to 0 or overflows to infinity clamps.
    CanvasView small = start;
    small.scale_x = small.scale_y = canvas_min_scale;
    small.zoom_x_at(100, std::numeric_limits<double>::denorm_min());
    small.zoom_y_at(100, std::numeric_limits<double>::denorm_min());
    check(small.scale_x == canvas_min_scale && small.scale_y == canvas_min_scale && std::isfinite(small.origin.x) &&
        std::isfinite(small.origin.y), "an underflowing zoom did not clamp to the minimum");
    CanvasView large = start;
    large.scale_x = large.scale_y = canvas_max_scale;
    large.zoom_x_at(100, 1e308);
    large.zoom_y_at(100, 1e308);
    check(large.scale_x == canvas_max_scale && large.scale_y == canvas_max_scale && std::isfinite(large.origin.x) &&
        std::isfinite(large.origin.y), "an overflowing zoom did not clamp to the maximum");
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
    });
}
