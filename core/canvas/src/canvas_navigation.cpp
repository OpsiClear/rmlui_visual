#include <rmlui_visual/canvas_navigation.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

// A pan so large that the origin is not finite changes nothing, so input never makes set_view() throw.
void use_view(Canvas& canvas, const CanvasView& view) {
    if (std::isfinite(view.origin.x) && std::isfinite(view.origin.y)) canvas.set_view(view);
}

void zoom_axes(CanvasView& view, const CanvasNavigation& navigation, CanvasPoint pointer, double factor) {
    const double low = std::max(canvas_min_scale, navigation.min_scale);
    const double high = std::min(canvas_max_scale, std::max(low, navigation.max_scale));
    if (navigation.zoom_x && navigation.zoom_y && view.scale_x > 0 && view.scale_y > 0) {
        const double next_x = std::clamp(view.scale_x * factor, low, high);
        const double next_y = std::clamp(view.scale_y * factor, low, high);
        const double ratio = std::min(next_x / view.scale_x, next_y / view.scale_y);
        if (factor < 1.0 && (next_x > view.scale_x * factor || next_y > view.scale_y * factor)) {
            const double min_r = std::max(low / view.scale_x, low / view.scale_y);
            view.zoom_x_at(pointer.x, min_r);
            view.zoom_y_at(pointer.y, min_r);
            return;
        }
        view.zoom_x_at(pointer.x, ratio);
        view.zoom_y_at(pointer.y, ratio);
        return;
    }
    if (navigation.zoom_x && view.scale_x > 0) {
        view.zoom_x_at(pointer.x, std::clamp(view.scale_x * factor, low, high) / view.scale_x);
    }
    if (navigation.zoom_y && view.scale_y > 0) {
        view.zoom_y_at(pointer.y, std::clamp(view.scale_y * factor, low, high) / view.scale_y);
    }
}

}

CanvasNavigation CanvasNavigation::diagram_2d() {
    CanvasNavigation nav;
    nav.zoom_x = true;
    nav.zoom_y = true;
    nav.zoom_step = 1.18;
    nav.wheel_step = 40;
    nav.drag_pans = true;
    nav.wheel_zooms = true;
    nav.middle_drag_pans = true;
    nav.min_scale = 0.14;
    nav.max_scale = 3.2;
    return nav;
}

bool navigate_canvas(Canvas& canvas, CanvasNavigation& navigation, const CanvasEvent& event) {
    auto view = canvas.view();
    switch (event.type) {
    case CanvasEventType::Wheel:
        if (event.ctrl || (navigation.wheel_zooms && !event.shift && event.wheel_x == 0 && event.wheel_y != 0)) {
            if (!navigation.zoom_x && !navigation.zoom_y) return false;
            const double factor = std::pow(navigation.zoom_step, -event.wheel_y);
            zoom_axes(view, navigation, event.view, factor);
        } else {
            const double step = navigation.wheel_step;
            if (step == 0) return false;
            if (event.shift) view.pan(-(event.wheel_x + event.wheel_y) * step, 0);
            else view.pan(-event.wheel_x * step, -event.wheel_y * step);
        }
        use_view(canvas, view);
        return true;
    case CanvasEventType::Down:
        if (navigation.drag_pans && event.button == 0 && event.item.empty()) {
            navigation.pan = event.view;
            navigation.pan_middle = false;
        } else if (navigation.middle_drag_pans && event.button == 2) {
            navigation.pan = event.view;
            navigation.pan_middle = true;
        }
        return false;
    case CanvasEventType::Drag:
        if (!navigation.pan) return false;
        view.pan(event.view.x - navigation.pan->x, event.view.y - navigation.pan->y);
        navigation.pan = event.view;
        use_view(canvas, view);
        return true;
    case CanvasEventType::Move:
        if (!navigation.pan || !navigation.pan_middle) return false;
        if (event.left) {
            navigation.pan.reset();
            navigation.pan_middle = false;
            return false;
        }
        view.pan(event.view.x - navigation.pan->x, event.view.y - navigation.pan->y);
        navigation.pan = event.view;
        use_view(canvas, view);
        return true;
    case CanvasEventType::Up:
        if (!navigation.pan) return false;
        navigation.pan.reset();
        navigation.pan_middle = false;
        return true;
    default: return false;
    }
}

}
