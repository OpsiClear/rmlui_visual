#include "properties_pane.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Event.h>

#include <algorithm>
#include <utility>

namespace rmlui_visual {

namespace {

constexpr auto pane_id = "inspector.properties";
constexpr auto empty_markup = "<div class=\"properties-empty\">Select an object to edit its properties.</div>";

Rml::ElementFormControl* control_of(Rml::Element* element) {
    return dynamic_cast<Rml::ElementFormControl*>(element);
}

}

InspectorModule::PropertiesPane::PropertiesPane(ModuleContext& context) : context_(context) {
    element_ = panes_.create(pane_id, *context.content);
    if (!element_) return;
    panes_.set_visible(pane_id, false);
    element_->AddEventListener("change", this, true);
    element_->AddEventListener("blur", this, true);
}

InspectorModule::PropertiesPane::~PropertiesPane() { clear(); }

void InspectorModule::PropertiesPane::clear() {
    panes_.clear();
    element_ = nullptr;
    built_ = false;
}

void InspectorModule::PropertiesPane::hide() { panes_.set_visible(pane_id, false); }

void InspectorModule::PropertiesPane::place(const Rect& box) {
    if (!element_) return;
    panes_.place(pane_id, box, context_.frame ? context_.frame->framebuffer_scale : 1.f);
    panes_.set_visible(pane_id, true);
    if (!built_ || rendered_object_ != context_.selection.object) rebuild();
    else if (dirty_) refresh_values();
    dirty_ = false;
}

void InspectorModule::PropertiesPane::rebuild() {
    const auto& object = context_.selection.object;
    const auto fields = property_fields(context_.document, object);
    updating_ = true;
    element_->SetInnerRML(fields.empty() ? std::string(empty_markup) : property_panel_markup(fields));
    updating_ = false;
    rendered_object_ = object;
    built_ = true;
}

void InspectorModule::PropertiesPane::refresh_values() {
    const auto fields = property_fields(context_.document, rendered_object_);
    // The object stopped existing or its form changed shape, so show the form again from scratch.
    if (fields.empty()) return rebuild();
    const auto* focused = element_->GetContext() ? element_->GetContext()->GetFocusElement() : nullptr;
    updating_ = true;
    for (const auto& field : fields) {
        auto* control = control_of(element_->GetElementById(field.id));
        if (!control || control == focused) continue;
        if (control->GetValue() != field.draft) control->SetValue(field.draft);
    }
    updating_ = false;
}

void InspectorModule::PropertiesPane::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const auto& type = event.GetType();
    auto* control = control_of(event.GetTargetElement());
    if (!control || control->GetId().empty()) return;
    const std::string field = control->GetId();
    const std::string draft = type == "change" ? event.GetParameter<Rml::String>("value", "") : control->GetValue();
    const bool enter = type == "change" && event.GetParameter<bool>("linebreak", false);
    if (type == "change" && !enter) return;
    const auto& object = rendered_object_;
    if (type == "blur") {
        const auto fields = property_fields(context_.document, object);
        const auto found = std::find_if(fields.begin(), fields.end(),
            [&field](const auto& candidate) { return candidate.id == field; });
        if (found == fields.end() || found->draft == draft) return;
        if (commit_property(context_.operators, context_.document, object, field, draft)) return;
        updating_ = true;
        control->SetValue(found->draft);
        updating_ = false;
        return;
    }
    commit_property(context_.operators, context_.document, object, field, draft);
}

}
