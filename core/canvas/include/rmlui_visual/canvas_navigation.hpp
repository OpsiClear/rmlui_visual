#pragma once

#include <rmlui_visual/canvas.hpp>

#include <optional>

namespace rmlui_visual {

// The options of navigate_canvas() and the pan it carries between events. A host keeps one per canvas.
struct CanvasNavigation {
    // The axes that wheel zooming scales about the pointer. With neither, zoom is left to the host.
    bool zoom_x = true, zoom_y = false;
    // The zoom factor per wheel line, and the pan per wheel line in dp. 0 leaves plain wheel panning to the host.
    double zoom_step = 1.25, wheel_step = 40;
    // Whether a primary-button drag that starts on empty space pans.
    bool drag_pans = true;
    // Optional node-canvas navigation modes: plain mouse wheel zooms uniformly toward pointer and middle-drag pans.
    bool wheel_zooms = false, middle_drag_pans = false;
    double min_scale = canvas_min_scale, max_scale = canvas_max_scale;
    // The view point the pan has reached, from the Down on empty space to its Up. navigate_canvas() keeps it.
    std::optional<CanvasPoint> pan;
    bool pan_middle = false;

    static CanvasNavigation diagram_2d();
};

// Applies the view-changing part of an event to the canvas's view and returns whether it consumed the event:
// - Wheel with Ctrl zooms the allowed axes about the pointer, by zoom_step per line, scrolling up zooming in.
// - Wheel without Ctrl pans by wheel_step dp per line: vertically, horizontally with Shift, and horizontally for a
//   horizontal wheel.
// - Down of the primary button on empty space starts a pan when drag_pans is set, and is not consumed, so the host
//   still sees every Down. Each Drag of that press moves the content with the pointer, and its Up, cancelled or not,
//   ends the pan where it is; both are consumed. A Drag or Up of no pan is the host's.
// Every other event, Click, Move, Key, Focus and Activate included, is the host's: selection and item focus are host
// data. The canvas itself never changes its view.
bool navigate_canvas(Canvas& canvas, CanvasNavigation& navigation, const CanvasEvent& event);

}
