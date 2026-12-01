#include <rmlui_visual/canvas_navigation.hpp>

#include <cmath>

namespace rmlui_visual {
namespace {

// A pan so large that the origin is not finite changes nothing, so input never makes set_view() throw.
void use_view(Canvas& canvas, const CanvasView& view) {
    if (std::isfinite(view.origin.x) && std::isfinite(view.origin.y)) canvas.set_view(view);
}

}

bool navigate_canvas(Canvas& canvas, CanvasNavigation& navigation, const CanvasEvent& event) {
    auto view = canvas.view();
    switch (event.type) {
    case CanvasEventType::Wheel:
        if (event.ctrl) {
            if (!navigation.zoom_x && !navigation.zoom_y) return false;
            const double factor = std::pow(navigation.zoom_step, -event.wheel_y);
            if (navigation.zoom_x) view.zoom_x_at(event.view.x, factor);
            if (navigation.zoom_y) view.zoom_y_at(event.view.y, factor);
        } else {
            const double step = navigation.wheel_step;
            if (step == 0) return false;
            if (event.shift) view.pan(-(event.wheel_x + event.wheel_y) * step, 0);
            else view.pan(-event.wheel_x * step, -event.wheel_y * step);
        }
        use_view(canvas, view);
        return true;
    case CanvasEventType::Down:
        if (navigation.drag_pans && event.button == 0 && event.item.empty()) navigation.pan = event.view;
        return false;
    case CanvasEventType::Drag:
        if (!navigation.pan) return false;
        view.pan(event.view.x - navigation.pan->x, event.view.y - navigation.pan->y);
        navigation.pan = event.view;
        use_view(canvas, view);
        return true;
    case CanvasEventType::Up:
        if (!navigation.pan) return false;
        navigation.pan.reset();
        return true;
    default: return false;
    }
}

}
