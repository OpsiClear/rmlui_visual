#include "properties_pane.hpp"

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/parameter_prompt.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmlui_visual {

namespace {

constexpr auto pane_id = "inspector.properties";
constexpr auto empty_markup =
    "<div class=\"properties-empty\" role=\"status\">Select an object to edit its properties.</div>";

// One input of the form: a whole field, or one component of a Vector field.
struct Control {
    std::string id, draft, placeholder;
};

Rml::ElementFormControl* control_of(Rml::Element* element) {
    return dynamic_cast<Rml::ElementFormControl*>(element);
}

std::vector<Control> controls_of(const std::vector<PropertyField>& fields) {
    std::vector<Control> controls;
    for (const auto& field : fields) {
        if (field.kind != PropertyKind::Vector) {
            controls.push_back({field.id, field.draft, field.placeholder});
            continue;
        }
        for (const auto& component : field.components)
            controls.push_back({field.id + "-" + component.suffix, component.draft, component.placeholder});
    }
    return controls;
}

// One key button of the form, "<control>-key", and the state it shows.
struct KeyButton {
    std::string id;
    PropertyKeyState state = PropertyKeyState::None;
};

std::vector<KeyButton> key_buttons_of(const std::vector<PropertyField>& fields) {
    std::vector<KeyButton> buttons;
    for (const auto& field : fields) {
        if (field.kind != PropertyKind::Vector) {
            if (field.key != PropertyKeyState::None) buttons.push_back({field.id + "-key", field.key});
            continue;
        }
        for (const auto& component : field.components)
            if (component.key != PropertyKeyState::None)
                buttons.push_back({field.id + "-" + component.suffix + "-key", component.key});
    }
    return buttons;
}

// What a refresh cannot change in place: the fields, whether each one is enabled and which controls have a key
// button. A button's state changes in place.
std::string form_of(const std::vector<PropertyField>& fields) {
    std::string form;
    for (const auto& field : fields) form += field.id + (field.enabled ? "+" : "-");
    for (const auto& button : key_buttons_of(fields)) form += "|" + button.id;
    return form;
}

void show_key(Rml::Element& button, PropertyKeyState state) {
    button.SetClass("property-animated", state == PropertyKeyState::Animated);
    const bool keyed = state == PropertyKeyState::Keyed;
    if (button.IsClassSet("property-keyed") != keyed) {
        button.SetClass("property-keyed", keyed);
        button.SetAttribute("aria-pressed", keyed ? "true" : "false");
    }
}

// Puts the input's selection back after its text changed from before: a selection of the whole text, as select-all
// leaves it, stays whole, and another range or the caret stays put.
void keep_selection(Rml::ElementFormControlInput& input, const Rml::String& before, int start, int end) {
    const auto after = input.GetValue();
    const auto length = static_cast<int>(Rml::StringUtilities::LengthUTF8(before));
    const auto now = static_cast<int>(Rml::StringUtilities::LengthUTF8(after));
    if (after != before && length > 0 && start == 0 && end == length) input.SetSelectionRange(0, now);
    else input.SetSelectionRange(std::min(start, now), std::min(end, now));
}

std::string swatch_of(const std::vector<PropertyField>& fields) {
    for (const auto& field : fields)
        if (field.kind == PropertyKind::Color) return field.draft;
    return {};
}

std::uint64_t types_revision(const ModuleContext& context) { return context.types ? context.types->revision() : 0; }

}

InspectorModule::PropertiesPane::PropertiesPane(ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback)
        : context_(context), fallback_(fallback) {
    element_ = panes_.create(pane_id, *context.content, {}, PaneOverflow::Auto);
    if (!element_) return;
    element_->SetClass("properties-pane", true);
    panes_.set_visible(pane_id, false);
    element_->AddEventListener("change", this, true);
    element_->AddEventListener("blur", this, true);
    element_->AddEventListener("click", this);
}

InspectorModule::PropertiesPane::~PropertiesPane() { clear(); }

void InspectorModule::PropertiesPane::clear() {
    panes_.clear();
    element_ = nullptr;
    shown_.clear();
    built_ = placed_ = false;
    shown_view_ = asked_view_ = nullptr;
}

void InspectorModule::PropertiesPane::hide() {
    panes_.set_visible(pane_id, false);
    placed_ = false;
}

const EvaluatedView& InspectorModule::PropertiesPane::view() const { return evaluated_view(context_, fallback_); }

bool InspectorModule::PropertiesPane::shows_view() const {
    const auto& current = view();
    return &current == shown_view_ && current.revision() == shown_revision_ &&
        types_revision(context_) == shown_types_;
}

void InspectorModule::PropertiesPane::remember_view() {
    const auto& current = view();
    shown_view_ = &current;
    shown_revision_ = current.revision();
    shown_types_ = types_revision(context_);
}

void InspectorModule::PropertiesPane::follow_view() {
    if (!element_ || !placed_ || !built_ || rendered_.revision() != context_.selection.revision() || shows_view())
        return;
    refresh_values();
}

bool InspectorModule::PropertiesPane::take_view_moved() {
    if (!placed_ || !built_ || shows_view()) return false;
    const auto& current = view();
    const auto revision = current.revision();
    const auto types = types_revision(context_);
    if (&current == asked_view_ && revision == asked_revision_ && types == asked_types_) return false;
    asked_view_ = &current;
    asked_revision_ = revision;
    asked_types_ = types;
    return true;
}

void InspectorModule::PropertiesPane::update_metrics(float density) {
    const auto* sheet = element_->GetStyleSheet();
    if (metrics_density_ == density && metrics_sheet_ == sheet) return;

    // Snap each repeatable box before layout, not its accumulated offset down a stack of axes.
    const auto pixels = [&](const char* token) { return std::lround(design_metric(*element_, token) * density); };
    const auto set = [&](const char* name, long value) { element_->SetProperty(name, std::to_string(value) + "px"); };
    const auto row = pixels("--size-row");
    const auto label = pixels("--line-tight");
    const auto gutter = pixels("--space-4");
    const auto inset = pixels("--space-2");
    const auto edge = std::max(1L, pixels("--border-width"));
    const auto focus = std::max(1L, pixels("--border-indicator"));
    set("--property-row", row);
    set("--property-label-height", label);
    set("--property-gutter", gutter);
    set("--property-inset", inset);
    set("--property-gap", pixels("--space-1"));
    set("--property-axis-width", pixels("--font-caption"));
    set("--property-icon", pixels("--size-icon-s"));
    set("--property-line", row - 2 * edge);
    set("--property-focus-line", row - 2 * focus);
    set("--property-focus-inset", inset + edge - focus);
    // Keep all three axes together until each has less than five lines of width.
    stack_width_ = static_cast<float>(2 * gutter + 15 * label);
    metrics_sheet_ = sheet;
    metrics_density_ = density;
}

void InspectorModule::PropertiesPane::place(const Rect& box) {
    if (!element_) return;
    const float framebuffer = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    panes_.place(pane_id, box, framebuffer);
    panes_.set_visible(pane_id, true);
    update_metrics(context_.frame ? context_.frame->scale * framebuffer : 1.f);
    element_->SetClass("properties-stacked", box.width * framebuffer < stack_width_);
    placed_ = true;
    const auto& selection = context_.selection;
    // A selection changed and changed back selects what the form shows, so the form and its draft stay.
    if (built_ && rendered_.revision() != selection.revision() && rendered_ == selection) rendered_ = selection;
    if (!built_ || rendered_.revision() != selection.revision()) {
        // A draft typed for the objects the form shows commits to them before the form shows the new selection, as
        // leaving the field would. A replace already dropped the drafts when it rebuilt the form. The commit comes
        // after the host placed other parts for this frame, so the module asks for another frame.
        if (built_ && commit_focused()) placed_commit_ = true;
        rebuild();
    } else if (dirty_ || !shows_view()) {
        refresh_values();
    }
    dirty_ = false;
}

void InspectorModule::PropertiesPane::drop_drafts() {
    dirty_ = true;
    // rebuild() ignores the blur of the focused control it removes, so its draft commits nothing.
    if (element_ && built_) rebuild();
}

std::vector<PropertyField> InspectorModule::PropertiesPane::fields(const Selection& selection) const {
    return property_fields(view(), selection, context_.translate, context_.types);
}

void InspectorModule::PropertiesPane::rebuild() {
    const auto& selection = context_.selection;
    const auto shown_fields = fields(selection);
    updating_ = true;
    element_->SetInnerRML(shown_fields.empty() ? std::string(empty_markup) :
        property_panel_markup(shown_fields, PropertyPanelLabels::Explicit));
    shown_.clear();
    for (const auto& control : controls_of(shown_fields)) {
        if (auto* found = control_of(element_->GetElementById(control.id)))
            show(*found, control.id, control.draft, control.placeholder);
    }
    updating_ = false;
    rendered_ = selection;
    form_ = form_of(shown_fields);
    swatch_ = swatch_of(shown_fields);
    built_ = true;
    remember_view();
}

void InspectorModule::PropertiesPane::refresh_values() {
    const auto shown_fields = fields(rendered_);
    // The objects stopped existing or the form changed shape, as when a key button appears or goes, so show the form
    // again from scratch. A form for the same objects keeps the focused control and its edit.
    if (shown_fields.empty() && !form_.empty()) return rebuild();
    if (form_of(shown_fields) != form_) return rebuild_keeping_focus();
    const auto* focused = element_->GetContext() ? element_->GetContext()->GetFocusElement() : nullptr;
    updating_ = true;
    for (const auto& control : controls_of(shown_fields)) {
        auto* found = control_of(element_->GetElementById(control.id));
        // A focused control with an edit keeps it. Without one it follows the values, as after an undo or a time
        // change, and keeps its focus and caret.
        if (!found || (found == focused && found->GetValue() != shown_[control.id])) continue;
        auto* input = found == focused ? dynamic_cast<Rml::ElementFormControlInput*>(found) : nullptr;
        if (!input) {
            show(*found, control.id, control.draft, control.placeholder);
            continue;
        }
        int start = 0, end = 0;
        input->GetSelection(&start, &end, nullptr);
        const auto before = input->GetValue();
        show(*found, control.id, control.draft, control.placeholder);
        if (input->GetValue() != before) keep_selection(*input, before, start, end);
    }
    for (const auto& button : key_buttons_of(shown_fields))
        if (auto* found = element_->GetElementById(button.id)) show_key(*found, button.state);
    const auto color = swatch_of(shown_fields);
    if (color != swatch_) show_swatch(color);
    updating_ = false;
    remember_view();
}

void InspectorModule::PropertiesPane::rebuild_keeping_focus() {
    auto* context = element_->GetContext();
    auto* focused = context ? context->GetFocusElement() : nullptr;
    const auto inside = [this](Rml::Element* element) {
        for (; element; element = element->GetParentNode())
            if (element == element_) return true;
        return false;
    };
    if (!focused || focused == element_ || focused->GetId().empty() || !inside(focused)) return rebuild();
    const auto id = focused->GetId();
    auto* control = control_of(focused);
    const auto value = control ? control->GetValue() : Rml::String();
    const auto shown = shown_.find(id);
    const bool edited = control && shown != shown_.end() && shown->second != value;
    int start = 0, end = 0;
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(control)) input->GetSelection(&start, &end, nullptr);
    rebuild();
    auto* replacement = element_->GetElementById(id);
    // A control that went or turned disabled drops the edit, as a removed field's draft is dropped.
    if (!replacement || replacement->HasAttribute("disabled")) return;
    updating_ = true;
    // The edit stays an edit: shown_ holds the new form's text, so the draft still commits when it differs.
    auto* replaced = control_of(replacement);
    if (edited && replaced) replaced->SetValue(value);
    replacement->Focus();
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(replaced)) keep_selection(*input, value, start, end);
    updating_ = false;
}

void InspectorModule::PropertiesPane::show(Rml::ElementFormControl& control, const std::string& id,
        const std::string& draft, const std::string& placeholder) {
    if (control.GetValue() != draft) control.SetValue(draft);
    if (control.GetAttribute<Rml::String>("placeholder", "") != placeholder)
        control.SetAttribute("placeholder", placeholder);
    shown_[id] = control.GetValue();
}

void InspectorModule::PropertiesPane::show_swatch(const std::string& color) {
    // The swatch is the color field's only non-control part, so it is found by the class the hosts style.
    Rml::ElementList swatches;
    element_->GetElementsByClassName(swatches, "property-swatch");
    for (auto* swatch : swatches) swatch->SetProperty("background-color", color.empty() ? "transparent" : color);
    swatch_ = color;
}

bool InspectorModule::PropertiesPane::commit_focused() {
    auto* context = element_->GetContext();
    auto* control = control_of(context ? context->GetFocusElement() : nullptr);
    if (!control || control->GetId().empty()) return false;
    // When every object the form showed is gone, the draft has nothing to go to, and the user refused nothing.
    const auto& objects = rendered_.objects();
    const auto& document = context_.document;
    if (std::none_of(objects.begin(), objects.end(), [&](const std::string& id) { return document.contains(id); }))
        return false;
    for (auto* parent = control->GetParentNode(); parent; parent = parent->GetParentNode())
        if (parent == element_) return commit(control->GetId(), control->GetValue());
    return false;
}

void InspectorModule::PropertiesPane::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const auto& type = event.GetType();
    if (type == "click") return press(event.GetTargetElement());
    auto* control = control_of(event.GetTargetElement());
    if (!control || control->GetId().empty()) return;
    const bool enter = type == "change" && event.GetParameter<bool>("linebreak", false);
    if (type != "blur" && !enter) return;
    commit(control->GetId(), enter ? event.GetParameter<Rml::String>("value", "") : control->GetValue());
}

void InspectorModule::PropertiesPane::press(Rml::Element* target) {
    // A click on the glyph targets its button, because the library's sheet lets the pointer through the glyph. The
    // walk still finds the button when a host sheet changes that.
    for (; target && target != element_; target = target->GetParentNode()) {
        if (target->GetTagName() != "button") continue;
        if (target->IsClassSet("property-key") && !target->HasAttribute("disabled") && !target->GetId().empty())
            key(target->GetId());
        return;
    }
}

void InspectorModule::PropertiesPane::key(const std::string& id) {
    dirty_ = true;
    // The click comes from RmlUi's input processing, which an exception must not cross.
    auto result = run_guarded(context_.operators, [&] {
        return key_property_field(context_.operators, view(), rendered_, id, context_.translate, context_.types);
    }, context_.translate);
    if (result) refusals_.applied();
    else refusals_.push(std::move(result));
}

bool InspectorModule::PropertiesPane::commit(const std::string& id, const std::string& draft) {
    // The next frame shows the document's values again, so a control left with a rejected draft gets its value back.
    dirty_ = true;
    const auto shown = shown_.find(id);
    // Only an edit commits. The pane's own text can be older than the document, as right after an undo, and
    // committing it would bring the undone change back as a new step that drops the redo history.
    if (shown == shown_.end() || shown->second == draft) return false;
    // The commit runs inside RmlUi's input processing or the host's layout, which an exception must not cross, so a
    // commit that throws anything is reported as a refusal, which says when a listener threw after the change was made.
    auto result = run_guarded(context_.operators, [&] {
        return commit_property(context_.operators, view(), rendered_, shown->first, draft, context_.translate,
            context_.types);
    }, context_.translate);
    if (result) {
        shown->second = draft;
        refusals_.applied();
    } else {
        refusals_.push(std::move(result));
    }
    return true;
}

}
