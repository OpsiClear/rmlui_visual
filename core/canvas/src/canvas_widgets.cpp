#include <rmlui_visual/canvas.hpp>

#include "canvas_element.hpp"
#include "canvas_scene.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Property.h>

#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

namespace {

// Sets a length in px, skipping an unchanged one, so a still widget causes no relayout.
void set_px(Rml::Element& element, Rml::PropertyId id, double value) {
    const auto px = static_cast<float>(value);
    const auto* old = element.GetLocalProperty(id);
    if (old && old->unit == Rml::Unit::PX && old->Get<float>() == px) return;
    element.SetProperty(id, Rml::Property(px, Rml::Unit::PX));
}

// Puts the container's border box on the item's pixels rounded to whole framebuffer pixels. The canvas is the
// container's positioned ancestor, so left and top start at its padding box.
void place(Rml::Element& container, Rml::Element& canvas, const PixelBox& box) {
    const auto padding = canvas.GetAbsoluteOffset(Rml::BoxArea::Padding);
    const double left = std::round(box.left), top = std::round(box.top);
    set_px(container, Rml::PropertyId::Left, left - padding.x);
    set_px(container, Rml::PropertyId::Top, top - padding.y);
    set_px(container, Rml::PropertyId::Width, std::round(box.right) - left);
    set_px(container, Rml::PropertyId::Height, std::round(box.bottom) - top);
}

// Whether keyboard focus is on an element inside the container. The container itself takes focus when a focused
// child blurs, which does not count.
bool holds_focus(const Rml::Element* focus, const Rml::Element* container) {
    for (auto* element = focus ? focus->GetParentNode() : nullptr; element; element = element->GetParentNode())
        if (element == container) return true;
    return false;
}

}

// Each layer keeps its widget items, so finding the visible ones costs the widgets, not the visible items.
std::vector<const CanvasItem*> CanvasScene::widget_items(const ContentRect& rect) const {
    std::vector<const CanvasItem*> out;
    for (const auto* layer : drawing_order())
        for (const auto k : layer->widgets) {
            ++canvas_widget_visits;
            const auto& b = layer->index.bounds[k];
            if (b.left <= rect.right && rect.left <= b.right && b.top <= rect.bottom && rect.top <= b.bottom)
                out.push_back(&(*layer->items)[k]);
        }
    return out;
}

// Runs in the canvas element's OnUpdate, before RmlUi lays the frame out, so the containers move with the view that
// frame draws. The visible area is the one tiles use: the clip grown by canvas_cull_margin.
void Canvas::Impl::update_widgets() {
    if (!element) return;
    if (press.active && !element->IsVisible(true)) cancel_press();
    if (!widget_builder && widgets.empty()) return;
    const auto at = canvas_placement(*element, view);
    std::vector<const CanvasItem*> shown;
    if (at && widget_builder && at->clip.Width() > 0 && at->clip.Height() > 0) {
        const double margin = canvas_cull_margin * at->ratio;
        const auto& clip = at->clip;
        shown = scene.widget_items({(clip.Left() - margin - at->base_x) / at->sx,
            (clip.Top() - margin - at->base_y) / at->sy, (clip.Right() + margin - at->base_x) / at->sx,
            (clip.Bottom() + margin - at->base_y) / at->sy});
    }
    std::unordered_set<std::string_view> visible;
    for (const auto* item : shown) visible.insert(item->id);
    auto* context = element->GetContext();
    const auto* focus = context ? context->GetFocusElement() : nullptr;
    for (auto entry = widgets.begin(); entry != widgets.end();) {
        auto* container = entry->second.get();
        const auto* item = scene.find(entry->first);
        const bool owned = container && container->GetParentNode() == element;
        if (owned && item && item->widget && (visible.count(entry->first) || holds_focus(focus, container))) {
            ++entry;
            continue;
        }
        if (owned) element->RemoveChild(container);
        entry = widgets.erase(entry);
    }
    for (const auto* item : shown) {
        if (widgets.find(item->id) != widgets.end()) continue;
        auto* container = element->AppendChild(element->GetOwnerDocument()->CreateElement("div"));
        container->SetProperty("position", "absolute");
        // A press on a widget starts no drag of the canvas.
        container->SetProperty("drag", "block");
        place(*container, *element, scene.item_box(*at, *item));
        widgets.emplace(item->id, container->GetObserverPtr());
        // A builder that throws leaves no container; the exception leaves the context's update.
        building = true;
        try {
            widget_builder(*item, *container);
        } catch (...) {
            building = false;
            widgets.erase(item->id);
            element->RemoveChild(container);
            throw;
        }
        building = false;
    }
    if (!at) return;
    for (const auto& [id, container] : widgets) {
        const auto* item = scene.find(id);
        if (auto* placed = container.get(); placed && item) place(*placed, *element, scene.item_box(*at, *item));
    }
}

void Canvas::Impl::check_not_building() const {
    if (building) throw std::logic_error("Canvas changed from its widget builder");
}

void Canvas::set_widget_builder(std::function<void(const CanvasItem& item, Rml::Element& container)> builder) {
    impl_->check_not_building();
    impl_->widget_builder = std::move(builder);
}

}
