#include <rmlui_visual/canvas.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace rmlui_visual;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-9 * std::max(1.0, std::abs(a)); }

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

void element_follows_its_box_and_ratio() {
    CanvasHarness h(1, 640, 400);
    {
        Canvas canvas(h.body(), "c");
        canvas.element().SetProperty("width", "300px");
        canvas.element().SetProperty("height", "200px");
        h.frame();
        check(canvas.view_size().x == 300 && canvas.view_size().y == 200, "view_size is not the content box");
        h.set_dp_ratio(2);
        h.frame();
        check(canvas.view_size().x == 150, "view_size is not in dp at ratio 2");
    }
    check(h.body().GetNumChildren() == 0, "the destructor left the element");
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
        const auto unchanged = [&] {
            const auto& view = canvas.view();
            return view.origin.x == 4 && view.origin.y == 8 && view.scale_x == 2 && view.scale_y == 3;
        };
        CanvasView nan_origin = kept;
        nan_origin.origin.x = std::numeric_limits<double>::quiet_NaN();
        check(refused(canvas, nan_origin) && unchanged(), "set_view accepted a NaN origin");
        CanvasView zero_scale = kept;
        zero_scale.scale_y = 0;
        check(refused(canvas, zero_scale) && unchanged(), "set_view accepted a scale of 0");
        CanvasView huge_scale = kept;
        huge_scale.scale_x = 1e9;
        check(refused(canvas, huge_scale) && unchanged(), "set_view accepted a scale of 1e9");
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

}

int main() {
    return run_cases("canvas_test.cpp", {
        {"view_round_trips", view_round_trips},
        {"zoom_keeps_the_anchor_and_y", zoom_keeps_the_anchor_and_y},
        {"element_follows_its_box_and_ratio", element_follows_its_box_and_ratio},
        {"invalid_views_are_refused", invalid_views_are_refused},
    });
}
