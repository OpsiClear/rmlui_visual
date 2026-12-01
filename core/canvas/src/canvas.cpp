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
}

// The press in progress ends with a cancelled Up, which take_events() still returns; nothing is queued afterwards.
void Canvas::Impl::detach() {
    pending_leave = false;
    cancel_press();
    scene.drop_tiles();
    element = nullptr;
    press = {};
    widgets.clear();
    failed_widgets.clear();
    hovering = pending_leave = false;
}

Canvas::Canvas(Rml::Element& parent, std::string id) : impl_(std::make_unique<Impl>()) {
    if (id.empty()) throw std::invalid_argument("Empty canvas ID");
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

}
