#include <rmlui_visual/dialog_overlay.hpp>

#include "icon_markup.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace rmlui_visual {

struct DialogOverlay::Impl final : Rml::EventListener {
    view_elements::Root root;
    Respond respond;
    DialogState state;
    bool answered = false;
    std::chrono::steady_clock::time_point submit_time{};
    Rml::ElementFormControlInput* input = nullptr;
    Rml::Element* message = nullptr;
    Rml::ObserverPtr<Rml::Element> previous_focus;
    std::vector<Rml::Element*> focusable;
    std::string primary, control_prefix;

    Impl(Rml::Element& parent, Respond callback) : root(parent, "rv-dialog-overlay"), respond(std::move(callback)) {
        root->SetProperty("display", "none");
        root->SetAttribute("tabindex", "0");
        root->SetAttribute("role", "dialog");
        root->SetAttribute("aria-modal", "true");
        root->AddEventListener("keydown", this, true);
        root->AddEventListener("click", this);
    }

    void restore_focus() {
        if (previous_focus) previous_focus->Focus();
        previous_focus = {};
        if (root && root->GetContext() && belongs_to(root->GetContext()->GetFocusElement(), root.get())) {
            if (auto* doc = root->GetOwnerDocument()) doc->Focus();
            else if (auto* focused = root->GetContext()->GetFocusElement()) focused->Blur();
        }
    }

    ~Impl() override {
        if (root && state.open) {
            root->SetProperty("display", "none");
            restore_focus();
        }
    }

    void update(const DialogState& next) {
        if (!root || (next.open == state.open && next.id == state.id && next.revision == state.revision)) return;
        const bool was_open = state.open;
        state = next;
        answered = false;
        view_elements::clear(*root);
        focusable.clear();
        primary.clear();
        input = nullptr;
        message = nullptr;
        if (!state.open) {
            root->SetProperty("display", "none");
            restore_focus();
            return;
        }
        if (!was_open) {
            if (auto* focused = root->GetContext()->GetFocusElement()) previous_focus = focused->GetObserverPtr();
        }
        root->RemoveProperty("display");
        root->SetAttribute("aria-label", state.title);
        control_prefix = "host/dialog/" + state.id + "/" + std::to_string(view_elements::next_overlay_session());
        auto& panel = *view_elements::append(*root, "div", "rv-dialog");
        view_elements::append(panel, "div", "rv-dialog-title", state.title);
        auto& body = *view_elements::append(panel, "div", "rv-dialog-body");
        message = view_elements::append(body, "div", "rv-dialog-message", state.message);
        if (state.kind == DialogKind::Prompt || state.kind == DialogKind::File) {
            const bool file = state.kind == DialogKind::File;
            input = static_cast<Rml::ElementFormControlInput*>(view_elements::append(body, "input", "rv-dialog-input"));
            input->SetAttribute("type", "text");
            input->SetAttribute("placeholder", state.placeholder);
            input->SetAttribute("aria-label", file ? "Path" : "Response");
            input->SetValue(file ? state.default_path : state.prompt_value);
            focusable.push_back(input);
            if (file && !state.filters.empty()) view_elements::append(body, "div", "rv-dialog-hint", state.filters);
        }
        auto& buttons = *view_elements::append(panel, "div", "rv-dialog-actions");
        auto actions = state.actions;
        if (actions.empty()) {
            if (state.kind != DialogKind::Info) actions.push_back({"cancel", "Cancel", false, false});
            actions.push_back({"ok", "OK", true, false});
        }
        Rml::Element* primary_button = nullptr;
        Rml::Element* safe_button = nullptr;
        for (const auto& action : actions) {
            auto* button = view_elements::append(buttons, "button", "rv-view-button");
            if (action.destructive) {
                button->SetInnerRML(glyph_markup("$(warning)"));
                view_elements::append(*button, "span", "action-label", action.label);
            } else {
                button->AppendChild(button->GetOwnerDocument()->CreateTextNode(action.label));
                if (!safe_button) safe_button = button;
            }
            button->SetAttribute("data-dialog-action", action.id);
            button->SetAttribute("aria-label", action.label);
            button->SetClass("primary", action.primary);
            button->SetClass("destructive", action.destructive);
            if (action.destructive) button->SetAttribute("aria-description", "Destructive action");
            focusable.push_back(button);
            // A destructive action must be chosen explicitly, even if designated primary.
            if (action.primary && !action.destructive && !primary_button) {
                primary = action.id;
                primary_button = button;
            }
        }
        root->GetOwnerDocument()->UpdateDocument();
        auto* target = input ? static_cast<Rml::Element*>(input) : primary_button;
        if (!target) target = safe_button ? safe_button : root.get();
        target->Focus(true);
        target->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        if (input) input->Select();
    }

    std::string control_id(Rml::Element* element) const {
        if (element == input) return control_prefix + "/input";
        return control_prefix + "/action/" + element->GetAttribute<Rml::String>("data-dialog-action", "");
    }

    void submit(std::string action = {}) {
        if (!state.open || !respond || answered) return;
        answered = true;
        submit_time = std::chrono::steady_clock::now();
        DialogResponse response;
        response.dialog_id = state.id;
        response.action_id = std::move(action);
        response.cancelled = response.action_id.empty() || response.action_id == "cancel";
        if (input && state.kind == DialogKind::Prompt) response.input_text = input->GetValue();
        if (input && state.kind == DialogKind::File) response.selected_path = input->GetValue();
        for (auto* element : focusable) element->SetAttribute("disabled", "");
        root->Focus(true);
        auto callback = respond;
        callback(response);
    }

    bool recovery_ready() const {
        return answered && std::chrono::steady_clock::now() - submit_time >= std::chrono::seconds(5);
    }

    void unlock_for_retry() {
        answered = false;
        for (auto* element : focusable) element->RemoveAttribute("disabled");
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!state.open) return;
        if (event.GetType() == "click") {
            if (auto* button = view_elements::find_target(event, root.get(), "data-dialog-action"))
                submit(button->GetAttribute<Rml::String>("data-dialog-action", ""));
            else if (event.GetTargetElement() == root.get()) {
                if (recovery_ready()) unlock_for_retry();
                submit();
            }
            return;
        }
        const int key = event.GetParameter<int>("key_identifier", 0);
        if (answered) {
            if (key == Rml::Input::KI_ESCAPE && recovery_ready()) {
                event.StopPropagation();
                unlock_for_retry();
                submit();
                return;
            }
            event.StopPropagation();
            return;
        }
        if (key == Rml::Input::KI_ESCAPE) {
            event.StopPropagation();
            submit();
        } else if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER || key == Rml::Input::KI_SPACE) {
            auto* button = view_elements::find_target(event, root.get(), "data-dialog-action");
            if (!button && (key == Rml::Input::KI_SPACE || primary.empty())) return;
            event.StopPropagation();
            submit(button ? button->GetAttribute<Rml::String>("data-dialog-action", "") : primary);
        } else if (key == Rml::Input::KI_TAB && !focusable.empty()) {
            event.StopPropagation();
            const auto current = std::find(focusable.begin(), focusable.end(), event.GetTargetElement());
            const auto index = static_cast<std::size_t>(current - focusable.begin());
            const auto size = focusable.size();
            const bool reverse = event.GetParameter<bool>("shift_key", false);
            auto* next = focusable[reverse ? (index + size - 1) % size : index == size ? 0 : (index + 1) % size];
            next->Focus(true);
            next->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        }
    }
};

DialogOverlay::DialogOverlay(Rml::Element& parent, Respond callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
DialogOverlay::~DialogOverlay() = default;
void DialogOverlay::update(const DialogState& state) { impl_->update(state); }

void DialogOverlay::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    const auto& p = *impl_;
    if (!p.state.open || !p.root || !p.root->IsVisible(true)) return;
    frame.controls.clear();
    frame.focused.clear();
    frame.modal = true;
    const auto owner = "host/dialog/" + p.state.id;
    const auto clip = element_rect(p.root->GetFirstChild(), ratio);
    const auto* focus = p.root->GetContext()->GetFocusElement();
    auto& dialog = frame.controls.emplace_back(owner, "", p.state.title, AccessibleRole::Dialog, clip);
    dialog.help = p.state.message;
    dialog.focusable = true;
    if (focus == p.root.get()) frame.focused = owner;
    frame.controls.emplace_back(owner + "/message", owner, p.state.message, AccessibleRole::Status,
        intersect(clip, element_rect(p.message, ratio))).live = true;
    for (auto* element : p.focusable) {
        const bool edit = element == p.input;
        auto& control = frame.controls.emplace_back(p.control_id(element), owner,
            element->GetAttribute<Rml::String>("aria-label", ""), edit ? AccessibleRole::Edit : AccessibleRole::Button,
            intersect(clip, element_rect(element, ratio)));
        control.enabled = control.focusable = !element->HasAttribute("disabled") && (edit || p.respond);
        if (edit) {
            control.value = p.input->GetValue();
            control.read_only = p.answered;
            if (p.state.kind == DialogKind::File) control.help = p.state.filters;
        } else {
            control.invokable = control.enabled;
            control.help = element->GetAttribute<Rml::String>("aria-description", "");
        }
        if (element == focus) frame.focused = control.id;
    }
}

bool DialogOverlay::accessibility_request(const AccessibilityRequest& request) {
    auto& p = *impl_;
    if (!p.state.open || !p.root || !p.root->IsVisible(true)) return false;
    if (request.id == "host/dialog/" + p.state.id)
        return request.action == AccessibleAction::Focus && p.root->Focus(true);
    if (p.answered) return false;
    for (auto* element : p.focusable) {
        if (request.id != p.control_id(element) || element->HasAttribute("disabled")) continue;
        if (element != p.input && !p.respond) return false;
        if (request.action == AccessibleAction::Focus) {
            element->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
            return element->Focus(true);
        }
        if (element == p.input && request.action == AccessibleAction::SetValue) {
            if (request.value.find_first_of("\r\n\t") != std::string::npos) return false;
            p.input->SetValue(request.value);
            return true;
        }
        if (element != p.input && request.action == AccessibleAction::Invoke) {
            p.submit(element->GetAttribute<Rml::String>("data-dialog-action", ""));
            return true;
        }
        return false;
    }
    return false;
}

}
