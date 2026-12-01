#include "canvas_diagnostics_view.hpp"

#include <rmlui_visual/canvas_diagnostics.hpp>

#include <RmlUi/Core/Element.h>

#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

// The diagnostics show four dp per frame, so a clip slot is 96 dp wide.
constexpr double initial_scale_x = 4;

bool moves_item_focus(CanvasKey key) {
    switch (key) {
    case CanvasKey::Left: case CanvasKey::Right: case CanvasKey::Up: case CanvasKey::Down: case CanvasKey::Home:
    case CanvasKey::End: return true;
    default: return false;
    }
}

}

CanvasDiagnosticsView::CanvasDiagnosticsView(Rml::Element& panes_parent, WorkbenchController& controller,
        const Frame& frame, std::string title)
    : controller_(controller), frame_(frame), parent_(panes_parent) {
    auto* pane = panes_.create(canvas_diagnostics_view, parent_);
    if (!pane) throw std::invalid_argument("The canvas diagnostics view cannot mount under its parent");
    pane->SetClass("canvas-diagnostics", true);
    panes_.set_visible(canvas_diagnostics_view, false);
    ViewPaneDescriptor descriptor;
    descriptor.id = canvas_diagnostics_view;
    descriptor.title = std::move(title);
    descriptor.default_area = ViewArea::Editor;
    descriptor.open_by_default = false;
    descriptor.on_layout = [this](const Rect& bounds) { place(bounds); };
    descriptor.on_visibility_changed = [this](bool visible) {
        if (!visible) panes_.set_visible(canvas_diagnostics_view, false);
    };
    // The controller focuses the view after a tab click, before the layout that makes the canvas of a tab that just
    // opened, so that canvas takes focus when it is made.
    descriptor.on_focus = [this] {
        if (canvas_ && canvas_->element()) return canvas_->element()->Focus();
        focus_pending_ = true;
        return true;
    };
    descriptor.on_close = [this] { close(); };
    controller_.register_view(std::move(descriptor));
}

CanvasDiagnosticsView::~CanvasDiagnosticsView() {
    controller_.unregister_view(canvas_diagnostics_view);
    canvas_.reset();
    panes_.clear();
}

void CanvasDiagnosticsView::place(const Rect& bounds) {
    if (!panes_.place(canvas_diagnostics_view, bounds, frame_.framebuffer_scale)) return;
    panes_.set_visible(canvas_diagnostics_view, true);
    if (canvas_) return;
    auto* pane = panes_.element(canvas_diagnostics_view);
    canvas_ = std::make_unique<Canvas>(*pane, canvas_diagnostics_id);
    canvas_->element()->SetProperty("width", "100%");
    canvas_->element()->SetProperty("height", "100%");
    show_canvas_diagnostics(*canvas_);
    canvas_->set_view({{0, 0}, initial_scale_x, 1});
    if (std::exchange(focus_pending_, false)) canvas_->element()->Focus();
}

void CanvasDiagnosticsView::close() {
    panes_.set_visible(canvas_diagnostics_view, false);
    canvas_.reset();
    navigation_ = {};
    selection_.clear();
    focused_ = focus_pending_ = false;
}

void CanvasDiagnosticsView::hide() { panes_.set_visible(canvas_diagnostics_view, false); }

void CanvasDiagnosticsView::tick() {
    if (!canvas_) return;
    auto& canvas = *canvas_;
    for (const auto& event : canvas.take_events()) {
        if (navigate_canvas(canvas, navigation_, event)) continue;
        switch (event.type) {
        case CanvasEventType::Click:
            selection_.clear();
            if (!event.item.empty()) selection_.push_back(event.item);
            break;
        case CanvasEventType::Key:
            if (!moves_item_focus(event.key)) break;
            if (canvas.focused_item().empty()) canvas.focus_item("clip.0");
            else if (const auto next = canvas.neighbour(canvas.focused_item(), event.key)) canvas.focus_item(*next);
            break;
        case CanvasEventType::Activate: selection_ = {event.item}; break;
        case CanvasEventType::Focus:
            // An accessibility request that moves item focus reports a gain while the element keeps its focus.
            focused_ = !event.left;
            break;
        default: break;
        }
    }
    canvas.set_selection(selection_);
}

void CanvasDiagnosticsView::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    if (canvas_) canvas_->describe_accessibility(frame, "", framebuffer_scale);
}

bool CanvasDiagnosticsView::handle_accessibility(const AccessibilityRequest& request) {
    return canvas_ && canvas_->handle_accessibility(request);
}

}
