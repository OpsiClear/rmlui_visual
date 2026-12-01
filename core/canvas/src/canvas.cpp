#include <rmlui_visual/canvas.hpp>

#include "canvas_element.hpp"

#include <RmlUi/Core/Context.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

bool valid_scale(double scale) { return scale >= canvas_min_scale && scale <= canvas_max_scale; }

// The new origin keeps the content at the view coordinate in place. A product that underflows to 0 or overflows to
// infinity clamps like any other. A view coordinate so large that the origin would not be finite changes nothing.
void zoom_axis(double& origin, double& scale, double view, double factor) {
    if (!std::isfinite(view) || !std::isfinite(factor) || !(factor > 0)) return;
    const auto anchor = view / scale + origin;
    const auto next_scale = std::clamp(scale * factor, canvas_min_scale, canvas_max_scale);
    const auto next_origin = anchor - view / next_scale;
    if (!std::isfinite(anchor) || !std::isfinite(next_origin)) return;
    scale = next_scale;
    origin = next_origin;
}

}

CanvasPoint CanvasView::to_view(CanvasPoint content) const {
    return {(content.x - origin.x) * scale_x, (content.y - origin.y) * scale_y};
}

CanvasPoint CanvasView::to_content(CanvasPoint view) const {
    return {view.x / scale_x + origin.x, view.y / scale_y + origin.y};
}

void CanvasView::zoom_x_at(double view_x, double factor) { zoom_axis(origin.x, scale_x, view_x, factor); }

void CanvasView::zoom_y_at(double view_y, double factor) { zoom_axis(origin.y, scale_y, view_y, factor); }

void CanvasView::pan(double view_dx, double view_dy) {
    origin.x -= view_dx / scale_x;
    origin.y -= view_dy / scale_y;
}

void Canvas::Impl::render() {
    stats = {};
    if (!element) return;
    scene.render(*element, view, stats, id);
    for (const auto& [item, container] : widgets)
        if (container) ++stats.widgets;
    follow_layout();
}

// The press in progress ends with a cancelled Up and keyboard focus with a Focus loss, which take_events() still
// returns; nothing is queued afterwards.
void Canvas::Impl::detach() {
    pending_leave = false;
    cancel_press();
    set_element_focused(false);
    scene.drop_tiles();
    element = nullptr;
    press = {};
    widgets.clear();
    failed_widgets.clear();
    hovering = pending_leave = element_focused = false;
}

Canvas::Canvas(Rml::Element& parent, std::string id) : impl_(std::make_unique<Impl>()) {
    if (id.empty()) throw std::invalid_argument("Empty canvas ID");
    if (id.find('/') != std::string::npos) throw std::invalid_argument("Invalid canvas ID: " + id);
    if (!parent.GetOwnerDocument()) throw std::invalid_argument("Canvas parent outside a document: " + id);
    impl_->id = std::move(id);
    auto* element = static_cast<CanvasElement*>(parent.AppendChild(create_canvas_element(parent)));
    element->set_owner(impl_.get());
    impl_->element = element;
}

Canvas::~Canvas() {
    auto* element = impl_->element;
    if (!element) return;
    impl_->scene.drop_tiles();
    element->set_owner(nullptr);
    if (auto* parent = element->GetParentNode()) parent->RemoveChild(element);
}

bool Canvas::attached() const { return impl_->element != nullptr; }

Rml::Element* Canvas::element() const { return impl_->element; }

CanvasPoint Canvas::view_size() const {
    if (!impl_->element) return {};
    auto& element = *impl_->element;
    const auto* context = element.GetContext();
    if (!context) return {};
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Content);
    const double ratio = context->GetDensityIndependentPixelRatio();
    return {size.x / ratio, size.y / ratio};
}

void Canvas::set_view(const CanvasView& view) {
    if (!std::isfinite(view.origin.x) || !std::isfinite(view.origin.y))
        throw std::invalid_argument("Non-finite canvas origin: " + impl_->id);
    if (!valid_scale(view.scale_x) || !valid_scale(view.scale_y))
        throw std::invalid_argument("Canvas scale outside the limits: " + impl_->id);
    impl_->view = view;
}

const CanvasView& Canvas::view() const { return impl_->view; }

void Canvas::set_layer(std::string_view layer, int order, CanvasLayer items) {
    impl_->check_not_building();
    impl_->scene.set_layer(layer, order, std::move(items));
}

bool Canvas::remove_layer(std::string_view layer) {
    impl_->check_not_building();
    return impl_->scene.remove_layer(layer);
}

void Canvas::set_selection(std::vector<std::string> ids) { impl_->scene.set_selection(std::move(ids)); }

const CanvasStats& Canvas::stats() const { return impl_->stats; }

void Canvas::describe_accessibility(AccessibilityFrame& frame, std::string_view parent, float framebuffer_scale) const {
    const auto& p = *impl_;
    const auto at = p.placement();
    if (!at || !(framebuffer_scale > 0) || !std::isfinite(framebuffer_scale)) return;
    const auto& clip = at->clip;
    if (clip.Width() <= 0 || clip.Height() <= 0) return;
    const double scale = framebuffer_scale;
    const auto logical = [scale](const PixelBox& box) {
        return Rect{static_cast<float>(box.left / scale), static_cast<float>(box.top / scale),
            static_cast<float>((box.right - box.left) / scale), static_cast<float>((box.bottom - box.top) / scale)};
    };
    const auto list = "host/canvas/" + p.id;
    auto& list_control = frame.controls.emplace_back(list, std::string(parent), std::string(), AccessibleRole::List,
        logical({static_cast<double>(clip.Left()), static_cast<double>(clip.Top()), static_cast<double>(clip.Right()),
            static_cast<double>(clip.Bottom())}));
    list_control.multiple = list_control.focusable = true;
    auto* context = p.element->GetContext();
    const bool focus = context && context->GetFocusElement() == p.element;
    if (focus) frame.focused = list;
    const auto* focused = p.focused_target();
    for (const auto& [item, box] : p.scene.accessible_items(*at)) {
        auto& control = frame.controls.emplace_back(list + "/item/" + item->id, list, item->accessible_name,
            AccessibleRole::ListItem, logical(box));
        control.focusable = control.invokable = true;
        control.selected = p.scene.selected(item->id);
        if (focus && item == focused) frame.focused = control.id;
    }
}

bool Canvas::handle_accessibility(const AccessibilityRequest& request) {
    auto& p = *impl_;
    const auto list = "host/canvas/" + p.id;
    const auto prefix = list + "/item/";
    const std::string_view id = request.id;
    // Focus on the list gives the element keyboard focus and keeps the focused item; gaining focus reports Focus.
    if (id == list) {
        if (request.action != AccessibleAction::Focus || !p.placement()) return false;
        p.sync_focus();
        if (!p.element_focused) {
            p.element->Focus(true);
            p.sync_focus();
        }
        return p.element_focused;
    }
    if (id.substr(0, prefix.size()) != prefix || !p.placement()) return false;
    const auto* item = p.scene.find(id.substr(prefix.size()));
    if (!item || item->accessible_name.empty()) return false;
    switch (request.action) {
    case AccessibleAction::Invoke:
        p.events.push_back(p.item_event(CanvasEventType::Activate, item));
        return true;
    case AccessibleAction::Focus:
    case AccessibleAction::Select:
    case AccessibleAction::AddSelection:
    case AccessibleAction::RemoveSelection:
        // A focus change still unreported is reported first, with the item it had.
        p.sync_focus();
        p.focused = item->id;
        // Gaining keyboard focus reports Focus with the new item; with focus already there, or refused, it is reported
        // here.
        if (!p.element_focused) {
            p.element->Focus(true);
            p.sync_focus();
            if (p.element_focused) return true;
        }
        p.events.push_back(p.item_event(CanvasEventType::Focus, item));
        return true;
    default: return false;
    }
}

}
