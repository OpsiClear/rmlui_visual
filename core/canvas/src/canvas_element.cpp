#include "canvas_element.hpp"

#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/PropertyIdSet.h>

namespace rmlui_visual {

CanvasElement::CanvasElement(const Rml::String& tag) : Rml::Element(tag) {
    SetProperty("display", "block");
    SetProperty("drag", "drag");
    SetProperty("tab-index", "auto");
}

CanvasElement::~CanvasElement() {
    if (!owner_) return;
    owner_->scene.drop_tiles();
    owner_->element = nullptr;
}

void CanvasElement::set_owner(Canvas::Impl* owner) { owner_ = owner; }

void CanvasElement::ProcessEvent(Rml::Event&) {}

void CanvasElement::OnPropertyChange(const Rml::PropertyIdSet& changed) {
    Rml::Element::OnPropertyChange(changed);
    if (owner_) owner_->scene.styles_changed();
    using Rml::PropertyId;
    if (owner_ && (changed.Contains(PropertyId::FontFamily) || changed.Contains(PropertyId::FontSize) ||
            changed.Contains(PropertyId::FontStyle) || changed.Contains(PropertyId::FontWeight)))
        owner_->scene.fonts_changed();
}

// RmlUi calls this when a document's compiled style sheet changes, which SetStyleSheetContainer() and a media query
// change both do.
void CanvasElement::OnStyleSheetChange() {
    Rml::Element::OnStyleSheetChange();
    if (owner_) owner_->scene.styles_changed();
}

void CanvasElement::OnChildAdd(Rml::Element* child) {
    Rml::Element::OnChildAdd(child);
    if (owner_ && child == this) owner_->scene.styles_changed();
}

void CanvasElement::OnRender() {
    Rml::ElementUtilities::SetClippingRegion(this, true);
    if (owner_) owner_->render();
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
