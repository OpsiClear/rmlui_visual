#include "canvas_element.hpp"

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Factory.h>

#include <stdexcept>

namespace rmlui_visual {

CanvasElement::CanvasElement(const Rml::String& tag) : Rml::Element(tag) {
    SetProperty("display", "block");
    SetProperty("drag", "drag");
    SetProperty("tab-index", "auto");
}

CanvasElement::~CanvasElement() {
    if (owner_) owner_->element = nullptr;
}

void CanvasElement::set_owner(Canvas::Impl* owner) { owner_ = owner; }

void CanvasElement::ProcessEvent(Rml::Event&) {}

void CanvasElement::OnRender() {
    Rml::ElementUtilities::SetClippingRegion(this, true);
    if (owner_) owner_->render();
}

Rml::ElementPtr create_canvas_element(Rml::Element& parent) {
    static Rml::ElementInstancerGeneric<CanvasElement> instancer;
    // RmlUi forgets its instancers when it shuts down, and each workbench restarts it.
    if (Rml::Factory::GetElementInstancer(canvas_tag) != &instancer)
        Rml::Factory::RegisterElementInstancer(canvas_tag, &instancer);
    auto* document = parent.GetOwnerDocument();
    if (!document) throw std::invalid_argument("The canvas parent is not in a document");
    return document->CreateElement(canvas_tag);
}

}
