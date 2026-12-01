#include "properties_pane.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Event.h>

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
    shown_.clear();
    built_ = false;
}

void InspectorModule::PropertiesPane::hide() { panes_.set_visible(pane_id, false); }

void InspectorModule::PropertiesPane::place(const Rect& box) {
    if (!element_) return;
    panes_.place(pane_id, box, context_.frame ? context_.frame->framebuffer_scale : 1.f);
    panes_.set_visible(pane_id, true);
    if (!built_ || rendered_object_ != context_.selection.primary) rebuild();
    else if (dirty_) refresh_values();
    dirty_ = false;
}

void InspectorModule::PropertiesPane::rebuild() {
    const auto& object = context_.selection.primary;
    const auto fields = property_fields(context_.document, object);
    updating_ = true;
    element_->SetInnerRML(fields.empty() ? std::string(empty_markup) : property_panel_markup(fields));
    shown_.clear();
    for (const auto& field : fields) {
        if (auto* control = control_of(element_->GetElementById(field.id))) show(*control, field);
    }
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
        // A focused field with an edit keeps it. Without one it follows the document, as after an undo.
        if (!control || (control == focused && control->GetValue() != shown_[field.id])) continue;
        show(*control, field);
    }
    updating_ = false;
}

void InspectorModule::PropertiesPane::show(Rml::ElementFormControl& control, const PropertyField& field) {
    if (control.GetValue() != field.draft) control.SetValue(field.draft);
    shown_[field.id] = control.GetValue();
}

void InspectorModule::PropertiesPane::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const auto& type = event.GetType();
    auto* control = control_of(event.GetTargetElement());
    if (!control || control->GetId().empty()) return;
    const bool enter = type == "change" && event.GetParameter<bool>("linebreak", false);
    if (type != "blur" && !enter) return;
    // The next frame shows the document's values again, so a field left with a rejected draft gets its value back.
    dirty_ = true;
    const auto shown = shown_.find(control->GetId());
    const std::string draft = enter ? event.GetParameter<Rml::String>("value", "") : control->GetValue();
    // Only an edit commits. The pane's own text can be older than the document, as right after an undo, and
    // committing it would bring the undone change back as a new step that drops the redo history.
    if (shown == shown_.end() || shown->second == draft) return;
    if (commit_property(context_.operators, context_.document, rendered_object_, shown->first, draft))
        shown->second = draft;
}

}
