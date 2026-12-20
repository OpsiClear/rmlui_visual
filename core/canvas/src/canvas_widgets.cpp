#include <rmlui_visual/canvas.hpp>

#include "canvas_impl.hpp"
#include "canvas_scene.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Property.h>

#include <cmath>
#include <exception>
#include <stdexcept>
#include <string>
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

bool CanvasScene::has_widget_items() const {
    for (const auto& [name, layer] : layers_)
        if (!layer.widgets.empty()) return true;
    return false;
}

CanvasLayoutBox canvas_layout_box(Rml::Element& element) {
    const auto* context = element.GetContext();
    return {element.GetAbsoluteOffset(Rml::BoxArea::Content), element.GetBox().GetSize(Rml::BoxArea::Content),
        context ? context->GetDensityIndependentPixelRatio() : 0.f};
}

// Runs in the canvas element's OnUpdate, before RmlUi lays the frame out, so the containers move with the view that
// frame draws. The visible area is the one tiles use: the clip grown by canvas_cull_margin.
void CanvasImpl::update_widgets() {
    if (!element) return;
    check_visibility();
    sync_focus();
    for (auto failed = failed_widgets.begin(); failed != failed_widgets.end();) {
        if (scene.layer_items(failed->first) == failed->second) ++failed;
        else failed = failed_widgets.erase(failed);
    }
    if (!widget_builder && widgets.empty()) return;
    widgets_placed = canvas_layout_box(*element);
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
    for (const auto* item : shown)
        if (widgets.find(item->id) == widgets.end() && failed_widgets.find(item->id) == failed_widgets.end())
            build_widget(*item, *at);
    if (!at) return;
    for (const auto& [id, container] : widgets) {
        const auto* item = scene.find(id);
        if (auto* placed = container.get(); placed && item) place(*placed, *element, scene.item_box(*at, *item));
    }
}

// The layout runs after the context's update placed the containers, so a host that waits for events would leave them
// where the canvas was until something else asked for an update.
void CanvasImpl::follow_layout() {
    if (widgets.empty() && !(widget_builder && scene.has_widget_items())) return;
    auto* context = element->GetContext();
    if (context && canvas_layout_box(*element) != widgets_placed) context->RequestNextUpdate(0);
}

// A builder's exception stays in the canvas, so the context's update goes on and places the other widgets. The item
// waits for its layer or the builder to change, so a builder that keeps failing logs once.
bool CanvasImpl::build_widget(const CanvasItem& item, const CanvasPlacement& at) {
    auto* container = element->AppendChild(element->GetOwnerDocument()->CreateElement("div"));
    container->SetProperty("position", "absolute");
    // A press on a widget starts no drag of the canvas.
    container->SetProperty("drag", "block");
    place(*container, *element, scene.item_box(at, item));
    const auto guard = container->GetObserverPtr();
    widgets.emplace(item.id, guard);
    std::string failure;
    building = true;
    try {
        widget_builder(item, *container);
    } catch (const std::exception& error) {
        failure = error.what();
    } catch (...) {
        failure = "unknown exception";
    }
    building = false;
    if (failure.empty()) return true;
    widgets.erase(item.id);
    if (guard && guard->GetParentNode() == element) element->RemoveChild(guard.get());
    failed_widgets[item.id] = scene.layer_items(item.id);
    Rml::Log::Message(Rml::Log::LT_ERROR, "Canvas widget builder failed: %s: %s", item.id.c_str(), failure.c_str());
    return false;
}

void CanvasImpl::check_not_building() const {
    if (building) throw std::logic_error("Canvas changed from its widget builder");
}

void Canvas::set_widget_builder(std::function<void(const CanvasItem& item, Rml::Element& container)> builder) {
    impl_->check_not_building();
    impl_->widget_builder = std::move(builder);
    impl_->failed_widgets.clear();
}

}
