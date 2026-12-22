#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/workbench_policy.hpp>

#include "icon_markup.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace rmlui_visual {

struct DialogOverlay::Impl final : Rml::EventListener {
    enum class Result { Ready, Sending, Sent, Failed };
    static constexpr auto retry_message = rmlui_visual::message("Could not confirm the response. Try again.");
    std::uint64_t language = 0;

    // A host can publish the state just once. Drive the deadline from the RmlUi frame, not the next host update.
    struct Panel final : Rml::Element {
        using Rml::Element::Element;
        Impl* owner = nullptr;
        void OnUpdate() override { owner->check_deadline(); }
        void OnLayout() override {
            // A disabled input cannot take focus until its computed properties have been updated.
            if (auto* target = std::exchange(owner->retry_focus, nullptr)) target->Focus(true);
        }
    };

    view_elements::Root root;
    Respond respond;
    std::function<double()> now_ms;
    DialogState state;
    Result result = Result::Ready;
    double sent_at = 0;
    int held_keys = 0;
    Rml::ElementFormControlInput* input = nullptr;
    Rml::Element* message = nullptr;
    Rml::Element* error = nullptr;
    Rml::Element* retry_focus = nullptr;
    Rml::ObserverPtr<Rml::Element> previous_focus;
    std::vector<Rml::Element*> focusable;
    std::string primary, control_prefix;

    Impl(Rml::Element& parent, Respond callback, std::function<double()> clock)
        : root(parent, "rv-dialog-overlay"), respond(std::move(callback)), now_ms(std::move(clock)) {
        root->SetProperty("display", "none");
        root->SetAttribute("tabindex", "0");
        root->SetAttribute("role", "dialog");
        root->SetAttribute("aria-modal", "true");
        root->AddEventListener("keydown", this, true);
        root->AddEventListener("keyup", this, true);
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
        if (!root) return;
        if (!next.open && !next.id.empty() && state.open && next.id != state.id) return;
        if (next.id == state.id) {
            if ((next.open || !next.id.empty()) && next.revision < state.revision) return;
            if (next.revision == state.revision && next.open == state.open) {
                check_deadline();
                return;
            }
        }
        const bool was_open = state.open;
        state = next;
        result = Result::Ready;
        language = language_revision();
        retry_focus = error = nullptr;
        root->SetAttribute("aria-busy", "false");
        view_elements::clear(*root);
        focusable.clear();
        primary.clear();
        input = nullptr;
        message = nullptr;
        if (!state.open) {
            held_keys = 0;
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
        static Rml::ElementInstancerGeneric<Panel> instancer;
        auto element = instancer.InstanceElement(root.get(), "div", {});
        element->SetInstancer(&instancer);
        auto& panel = static_cast<Panel&>(*element);
        panel.owner = this;
        panel.SetClass("rv-dialog", true);
        root->AppendChild(std::move(element));
        view_elements::append(panel, "div", "rv-dialog-title", state.title);
        auto& body = *view_elements::append(panel, "div", "rv-dialog-body");
        message = view_elements::append(body, "div", "rv-dialog-message", state.message);
        if (state.kind == DialogKind::Prompt || state.kind == DialogKind::File) {
            const bool file = state.kind == DialogKind::File;
            input = static_cast<Rml::ElementFormControlInput*>(view_elements::append(body, "input", "rv-dialog-input"));
            input->SetAttribute("type", "text");
            input->SetAttribute("placeholder", state.placeholder);
            name_input();
            input->SetValue(file ? state.default_path : state.prompt_value);
            focusable.push_back(input);
            if (file && !state.filters.empty()) view_elements::append(body, "div", "rv-dialog-hint", state.filters);
        }
        auto& buttons = *view_elements::append(panel, "div", "rv-dialog-actions");
        auto actions = state.actions;
        if (actions.empty()) {
            if (state.kind != DialogKind::Info) actions.push_back({"cancel", std::string(default_caption("cancel")), false, false});
            actions.push_back({"ok", std::string(default_caption("ok")), true, false});
        }
        Rml::Element* primary_button = nullptr;
        Rml::Element* safe_button = nullptr;
        for (const auto& action : actions) {
            auto* button = view_elements::append_button(buttons, action.label,
                action.destructive ? glyph_markup("$(warning)") : std::string{});
            if (!action.destructive && !safe_button) safe_button = button;
            button->SetAttribute("data-dialog-action", action.id);
            button->SetAttribute("aria-label", action.label);
            button->SetClass("primary", action.primary);
            button->SetClass("destructive", action.destructive);
            if (action.destructive) button->SetAttribute("aria-description", std::string(localize("Destructive action")));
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

    static std::string_view default_caption(std::string_view action) {
        return action == "cancel" ? localize("Cancel") : localize("OK");
    }

    void name_input() {
        input->SetAttribute("aria-label",
            std::string(state.kind == DialogKind::File ? localize("Path") : localize("Response")));
    }

    // The dialog's own words follow the language while it is open. The host's stay as given.
    void follow_language() {
        if (std::exchange(language, language_revision()) == language_revision()) return;
        if (input) name_input();
        if (error)
            static_cast<Rml::ElementText*>(error->GetFirstChild())->SetText(std::string(localize(retry_message)));
        for (auto* element : focusable) {
            if (element == input) continue;
            if (element->IsClassSet("destructive"))
                element->SetAttribute("aria-description", std::string(localize("Destructive action")));
            if (!state.actions.empty()) continue;
            const std::string caption(default_caption(element->GetAttribute<Rml::String>("data-dialog-action", "")));
            element->SetAttribute("aria-label", caption);
            static_cast<Rml::ElementText*>(element->GetLastChild()->GetFirstChild())->SetText(caption);
        }
    }

    std::string control_id(Rml::Element* element) const {
        if (element == input) return control_prefix + "/input";
        return control_prefix + "/action/" + element->GetAttribute<Rml::String>("data-dialog-action", "");
    }

    bool pending() const { return result == Result::Sending || result == Result::Sent; }

    void unlock_for_retry(Rml::Element* target) {
        result = Result::Failed;
        root->SetAttribute("aria-busy", "false");
        for (auto* element : focusable) {
            element->RemoveAttribute("disabled");
            if (element != input) element->SetPseudoClass("disabled", false);
        }
        error = view_elements::append(*message->GetParentNode(), "div", "rv-dialog-error", std::string(localize(retry_message)));
        error->SetAttribute("role", "alert");
        error->SetClass("rv-dialog-hint", true);
        error->SetProperty("color", "var(--vscode-errorForeground)");
        if (target && !target->Focus(true)) retry_focus = target;
    }

    void check_deadline() {
        follow_language();
        if (result != Result::Sent) return;
        const double elapsed = now_ms() - sent_at;
        if (design::dialog_can_retry(pending(), elapsed)) unlock_for_retry(input ? input : root.get());
        else root->GetContext()->RequestNextUpdate((design::dialog_retry_ms - elapsed) / 1000.);
    }

    void submit(std::string action = {}, bool repeated = false, bool implicit = false) {
        if (!state.open || !respond || !design::dialog_can_submit(pending(), repeated, result == Result::Failed, implicit))
            return;
        DialogResponse response;
        response.dialog_id = state.id;
        response.action_id = std::move(action);
        response.cancelled = response.action_id.empty() || response.action_id == "cancel";
        if (input && state.kind == DialogKind::Prompt) response.input_text = input->GetValue();
        if (input && state.kind == DialogKind::File) response.selected_path = input->GetValue();
        result = Result::Sending;
        retry_focus = nullptr;
        const auto session = message->GetObserverPtr();
        auto* focused = root->GetContext()->GetFocusElement();
        const auto source = belongs_to(focused, root.get()) ? focused->GetObserverPtr() : root->GetObserverPtr();
        root->SetAttribute("aria-busy", "true");
        root->Focus(true);
        if (!session) return;
        if (error) {
            error->GetParentNode()->RemoveChild(error);
            error = nullptr;
        }
        for (auto* element : focusable) {
            element->SetAttribute("disabled", "");
            if (element != input) element->SetPseudoClass("disabled", true);
        }
        auto callback = respond;
        try {
            callback(response);
        } catch (...) {
            if (session) unlock_for_retry(source.get());
            throw;
        }
        // A synchronous response may already have closed, replaced or destroyed this overlay.
        if (!session) return;
        result = Result::Sent;
        sent_at = now_ms();
        root->GetContext()->RequestNextUpdate(design::dialog_retry_ms / 1000.);
    }

    static int command_key(int key) {
        switch (key) {
        case Rml::Input::KI_ESCAPE: return 1;
        case Rml::Input::KI_RETURN: return 2;
        case Rml::Input::KI_NUMPADENTER: return 4;
        case Rml::Input::KI_SPACE: return 8;
        default: return 0;
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        if (!state.open) return;
        check_deadline();
        if (event.GetType() == "click") {
            if (event.GetParameter<int>("button", 0) != 0) return;
            if (auto* button = view_elements::find_target(event, root.get(), "data-dialog-action")) {
                event.StopPropagation();
                submit(button->GetAttribute<Rml::String>("data-dialog-action", ""));
            } else if (event.GetTargetElement() == root.get()) {
                event.StopPropagation();
                submit();
            }
            return;
        }
        const int key = event.GetParameter<int>("key_identifier", 0);
        const int bit = command_key(key);
        if (event.GetType() == "keyup") {
            held_keys &= ~bit;
            return;
        }
        // RmlUi forwards auto-repeat as another keydown, without a repeat flag.
        const bool repeated = (held_keys & bit) != 0 || event.GetParameter<bool>("repeat", false);
        held_keys |= bit;
        if (pending()) {
            event.StopPropagation();
            return;
        }
        if (key == Rml::Input::KI_ESCAPE) {
            event.StopPropagation();
            submit({}, repeated);
        } else if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER || key == Rml::Input::KI_SPACE) {
            auto* button = view_elements::find_target(event, root.get(), "data-dialog-action");
            if (!button && key == Rml::Input::KI_SPACE) return;
            event.StopPropagation();
            if (button) submit(button->GetAttribute<Rml::String>("data-dialog-action", ""), repeated);
            else if (!primary.empty()) submit(primary, repeated, true);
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
    : DialogOverlay(parent, std::move(callback), [] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }) {}
DialogOverlay::DialogOverlay(Rml::Element& parent, Respond callback, std::function<double()> now_ms)
    : impl_(std::make_unique<Impl>(parent, std::move(callback), std::move(now_ms))) {}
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
    if (p.error)
        frame.controls.emplace_back(owner + "/error", owner, std::string(localize(Impl::retry_message)), AccessibleRole::Status,
            intersect(clip, element_rect(p.error, ratio))).live = true;
    for (auto* element : p.focusable) {
        const bool edit = element == p.input;
        auto& control = frame.controls.emplace_back(p.control_id(element), owner,
            element->GetAttribute<Rml::String>("aria-label", ""), edit ? AccessibleRole::Edit : AccessibleRole::Button,
            intersect(clip, element_rect(element, ratio)));
        control.enabled = control.focusable = !element->HasAttribute("disabled") && (edit || p.respond);
        if (edit) {
            control.value = p.input->GetValue();
            control.read_only = p.pending();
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
    p.check_deadline();
    if (request.id == "host/dialog/" + p.state.id)
        return request.action == AccessibleAction::Focus && p.root->Focus(true);
    if (p.pending()) return false;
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
