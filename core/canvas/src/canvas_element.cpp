#include "canvas_element.hpp"

#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/PropertyIdSet.h>

namespace rmlui_visual {

namespace {

// dragstart starts no Drag by itself, since it comes at the press point, but it is a move like drag.
constexpr const char* listened_events[] = {"mousedown", "mouseup", "dragstart", "drag", "dragend", "mousescroll",
    "keydown", "blur", "dblclick", "mousemove", "mouseover", "mouseout"};

}

CanvasElement::CanvasElement(const Rml::String& tag) : Rml::Element(tag) {
    SetProperty("display", "block");
    SetProperty("drag", "drag");
    SetProperty("tab-index", "auto");
    // Widget containers are placed relative to the canvas and clipped by it, even while out of view with focus. RmlUi
    // clips overflow only past the right and bottom edges unless an element clips always.
    SetProperty("position", "relative");
    SetProperty("overflow", "hidden");
    SetProperty("clip", "always");
    for (const char* type : listened_events) AddEventListener(type, this);
}

CanvasElement::~CanvasElement() {
    for (const char* type : listened_events) RemoveEventListener(type, this);
    if (owner_) owner_->on_detach();
}

void CanvasElement::set_owner(CanvasElementHost* owner) { owner_ = owner; }

void CanvasElement::ProcessEvent(Rml::Event& event) {
    if (owner_) owner_->on_event(event);
}

void CanvasElement::OnUpdate() {
    Rml::Element::OnUpdate();
    if (owner_) owner_->on_update_widgets();
}

void CanvasElement::OnPropertyChange(const Rml::PropertyIdSet& changed) {
    Rml::Element::OnPropertyChange(changed);
    if (owner_) owner_->on_styles_changed();
    using Rml::PropertyId;
    if (owner_ && (changed.Contains(PropertyId::FontFamily) || changed.Contains(PropertyId::FontSize) ||
            changed.Contains(PropertyId::FontStyle) || changed.Contains(PropertyId::FontWeight)))
        owner_->on_fonts_changed();
    // An inherited visibility change reaches the canvas in the frame it is made; an ancestor's display waits for the
    // canvas's OnUpdate, which runs after its ancestors' properties in the same frame.
    if (owner_ && (changed.Contains(PropertyId::Visibility) || changed.Contains(PropertyId::Display)))
        owner_->on_check_visibility();
}

// RmlUi calls this when a document's compiled style sheet changes, which SetStyleSheetContainer() and a media query
// change both do.
void CanvasElement::OnStyleSheetChange() {
    Rml::Element::OnStyleSheetChange();
    if (owner_) owner_->on_styles_changed();
}

void CanvasElement::OnChildAdd(Rml::Element* child) {
    Rml::Element::OnChildAdd(child);
    if (owner_ && child == this) owner_->on_styles_changed();
}

// RmlUi tells the removed element itself too; it then cancels its own drag of the element.
void CanvasElement::OnChildRemove(Rml::Element* child) {
    Rml::Element::OnChildRemove(child);
    if (owner_ && child == this) owner_->on_cancel_press();
}

void CanvasElement::OnRender() {
    Rml::ElementUtilities::SetClippingRegion(this, true);
    if (owner_) owner_->on_render();
}

Rml::ElementPtr create_canvas_element(Rml::Element& parent) {
    // The instancer is not registered with RmlUi's factory, so markup cannot make a canvas element without a Canvas,
    // and it outlives every RmlUi restart.
    static Rml::ElementInstancerGeneric<CanvasElement> instancer;
    auto element = instancer.InstanceElement(&parent, "rvis-canvas", {});
    element->SetInstancer(&instancer);
    return element;
}

}
