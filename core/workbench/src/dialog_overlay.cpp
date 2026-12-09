#include <rmlui_visual/dialog_overlay.hpp>

#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <utility>

namespace rmlui_visual {

struct DialogOverlay::Impl final : Rml::EventListener {
    view_elements::Root root;
    Respond respond;
    DialogState state;
    bool answered = false;
    Rml::ElementFormControlInput* input = nullptr;
    Rml::ObserverPtr<Rml::Element> previous_focus;
    std::vector<Rml::Element*> focusable;
    std::string primary;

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
        auto& panel = *view_elements::append(*root, "div", "rv-dialog");
        view_elements::append(panel, "div", "rv-dialog-title", state.title);
        view_elements::append(panel, "div", "rv-dialog-message", state.message);
        if (state.kind == DialogKind::Prompt || state.kind == DialogKind::File) {
            const bool file = state.kind == DialogKind::File;
            input = static_cast<Rml::ElementFormControlInput*>(view_elements::append(panel, "input", "rv-dialog-input"));
            input->SetAttribute("type", "text");
            input->SetAttribute("placeholder", state.placeholder);
            input->SetAttribute("aria-label", file ? "Path" : "Response");
            input->SetValue(file ? state.default_path : state.prompt_value);
            focusable.push_back(input);
            if (file && !state.filters.empty()) view_elements::append(panel, "div", nullptr, state.filters);
        }
        auto& buttons = *view_elements::append(panel, "div", "rv-dialog-actions");
        auto actions = state.actions;
        if (actions.empty()) {
            if (state.kind != DialogKind::Info) actions.push_back({"cancel", "Cancel", false, false});
            actions.push_back({"ok", "OK", true, false});
        }
        Rml::Element* primary_button = nullptr;
        for (const auto& action : actions) {
            auto* button = view_elements::append(buttons, "button", "rv-view-button", action.label);
            button->SetAttribute("data-dialog-action", action.id);
            button->SetClass("primary", action.primary);
            button->SetClass("destructive", action.destructive);
            focusable.push_back(button);
            if (action.primary && !primary_button) {
                primary = action.id;
                primary_button = button;
            }
        }
        root->GetOwnerDocument()->UpdateDocument();
        auto* target = input ? static_cast<Rml::Element*>(input) : primary_button;
        (target ? target : root.get())->Focus();
    }

    void submit(std::string action = {}) {
        if (!state.open || !respond || answered) return;
        answered = true;
        DialogResponse response;
        response.dialog_id = state.id;
        response.action_id = std::move(action);
        response.cancelled = response.action_id.empty() || response.action_id == "cancel";
        if (input && state.kind == DialogKind::Prompt) response.input_text = input->GetValue();
        if (input && state.kind == DialogKind::File) response.selected_path = input->GetValue();
        auto callback = respond;
        callback(response);
    }

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetType() == "click") {
            if (auto* button = view_elements::find_target(event, root.get(), "data-dialog-action"))
                submit(button->GetAttribute<Rml::String>("data-dialog-action", ""));
            return;
        }
        const int key = event.GetParameter<int>("key_identifier", 0);
        if (key == Rml::Input::KI_ESCAPE) {
            event.StopPropagation();
            submit();
        } else if (key == Rml::Input::KI_RETURN) {
            auto* button = view_elements::find_target(event, root.get(), "data-dialog-action");
            if (!button && primary.empty()) return;
            event.StopPropagation();
            submit(button ? button->GetAttribute<Rml::String>("data-dialog-action", "") : primary);
        } else if (key == Rml::Input::KI_TAB && !focusable.empty()) {
            event.StopPropagation();
            const auto current = std::find(focusable.begin(), focusable.end(), event.GetTargetElement());
            const auto index = static_cast<std::size_t>(current - focusable.begin());
            const auto size = focusable.size();
            const bool reverse = event.GetParameter<bool>("shift_key", false);
            focusable[(index + (reverse ? size - 1 : 1)) % size]->Focus();
        }
    }
};

DialogOverlay::DialogOverlay(Rml::Element& parent, Respond callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
DialogOverlay::~DialogOverlay() = default;
void DialogOverlay::update(const DialogState& state) { impl_->update(state); }

}
