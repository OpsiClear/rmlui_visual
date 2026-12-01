#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/canvas_navigation.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

inline constexpr auto canvas_diagnostics_view = "canvas_diagnostics";
inline constexpr auto canvas_diagnostics_id = "diagnostics";

// Interim: the studio's consumer of the canvas until a timeline module replaces it, deleted with
// canvas_diagnostics.hpp. An editor-area view ("canvas_diagnostics") that holds a Canvas with the diagnostics scene
// in a pane of the content document while its tab is open. navigate_canvas() zooms x at the pointer with Ctrl+wheel
// and pans with the wheel and with a drag from empty space; a click selects its item, the arrows move item focus
// through Canvas::neighbour() (the first of them focuses clip 0), and Enter's Activate selects the focused item. The
// selection is the view's own and never enters the document.
class CanvasDiagnosticsView {
    WorkbenchController& controller_;
    const Frame& frame_;
    Rml::Element& parent_;
    RmlPanes panes_;
    std::unique_ptr<Canvas> canvas_;
    CanvasNavigation navigation_;
    std::vector<std::string> selection_;
    bool focused_ = false, focus_pending_ = false;

    void place(const Rect& bounds);
    void close();

public:
    // Registers the view with the controller under the title; the destructor unregisters it. The parent, the
    // controller and the frame, whose framebuffer scale places the pane, outlive the view.
    CanvasDiagnosticsView(Rml::Element& panes_parent, WorkbenchController& controller, const Frame& frame,
        std::string title);
    ~CanvasDiagnosticsView();
    CanvasDiagnosticsView(const CanvasDiagnosticsView&) = delete;
    CanvasDiagnosticsView& operator=(const CanvasDiagnosticsView&) = delete;

    // Applies the canvas's queued events. Called in each frame before the content's update, so that frame draws and
    // publishes what they changed and the view never asks for another; the canvas asks its context for one while it
    // has tiles left to draw.
    void tick();
    // Hides the pane until the next layout, for a frame that places no editors.
    void hide();
    // Appends the canvas's controls while its tab shows.
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    // Handles a request for one of the canvas's controls; false for any other.
    bool handle_accessibility(const AccessibilityRequest& request);
    // Null while the tab is closed.
    Canvas* canvas() { return canvas_.get(); }
    const std::vector<std::string>& selection() const { return selection_; }
    // Whether the canvas element has keyboard focus, as its Focus events said.
    bool focused() const { return focused_; }
};

}
