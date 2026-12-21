#include "pane_toolbar.hpp"

#include "view_elements.hpp"
#include "workbench_mounts.hpp"

#include <RmlUi/Core/ElementText.h>

#include <utility>

namespace rmlui_visual {

PaneToolbar::PaneToolbar(Rml::Element& parent, std::function<void(std::string_view)> invoke)
    : row_(view_elements::append(parent, "div", "rv-pane-tools")), invoke_(std::move(invoke)) {
    row_->SetAttribute("role", "toolbar");
    row_->AddEventListener("click", this);
    auto* status = view_elements::append(parent, "div", "rv-pane-summary");
    status->SetAttribute("role", "status");
    status->SetAttribute("aria-live", "polite");
    summary_ = static_cast<Rml::ElementText*>(status->AppendChild(status->GetOwnerDocument()->CreateTextNode("")));
}

bool PaneToolbar::update(const std::vector<ActionBarItem>& sources, const std::vector<ActionBarItem>& actions,
        std::string_view summary) {
    const auto count = sources.size() + actions.size();
    bool resized = buttons_.size() != count || sources_ != sources.size();
    if (resized) row_->SetClass("visible", count != 0);
    while (buttons_.size() > count) {
        row_->RemoveChild(buttons_.back().node);
        buttons_.pop_back();
    }
    for (std::size_t i = 0; i < count; ++i) {
        const bool source = i < sources.size();
        const auto& item = source ? sources[i] : actions[i - sources.size()];
        const bool create = i == buttons_.size();
        if (create) buttons_.push_back({view_elements::append(*row_, "button"), {}});
        auto& button = buttons_[i];
        auto* node = button.node;
        const bool first_action = i == sources.size();
        if (!create && first_action == (i == sources_) && source == (i < sources_) &&
                same_action_item(button.item, item)) continue;
        if (create || button.item.id != item.id) {
            node->SetAttribute("data-pane-action", item.id);
            node->SetAttribute("data-tool", item.id);
            resized = true;
        }
        if (create || button.item.glyph != item.glyph || button.item.label != item.label) {
            view_elements::clear(*node);
            auto* label = view_elements::append(*node, "span", "rv-pane-caption", item.glyph.empty() ? item.label : "");
            if (!item.glyph.empty()) label->SetInnerRML(glyph_markup(item.glyph));
            view_elements::append(*node, "div", "active-indicator");
            view_elements::append(*node, "div", "focus-ring");
            resized = true;
        }
        node->SetClass("first-command", first_action);
        node->SetClass("source", source);
        if (!source) node->RemoveAttribute("aria-pressed");
        apply_state(node, {}, {item.label, item.enabled, item.selected}, true,
            source ? ToolbarRole::Choice : ToolbarRole::Command);
        if (!item.enabled && !item.disabled_reason.empty())
            node->SetAttribute("data-help", item.label + " · " + item.disabled_reason);
        else if (!item.glyph.empty() && item.glyph != item.label) node->SetAttribute("data-help", item.label);
        else node->RemoveAttribute("data-help");
        button.item = item;
    }
    sources_ = sources.size();
    if (summary_->GetText() != summary) {
        summary_->SetText(std::string(summary));
        summary_->GetParentNode()->SetClass("visible", !summary.empty());
        resized = true;
    }
    return resized;
}

void PaneToolbar::ProcessEvent(Rml::Event& event) {
    auto* button = view_elements::find_target(event, row_, "data-pane-action");
    if (!button || button->HasAttribute("disabled") || !invoke_) return;
    invoke_(button->GetAttribute<Rml::String>("data-pane-action", ""));
}

void PaneToolbar::describe_accessibility(AccessibilityFrame& frame, float ratio, const std::string& owner, Rect clip) const {
    const auto* focus = row_->GetContext()->GetFocusElement();
    for (const auto& button : buttons_) {
        const auto box = intersect(clip, element_rect(button.node, ratio));
        if (box.width <= 0 || box.height <= 0) continue;
        const auto& item = button.item;
        auto& control = frame.controls.emplace_back(owner + "/action/" + item.id, owner, item.label,
            AccessibleRole::Button, box);
        control.enabled = control.focusable = item.enabled;
        control.invokable = item.enabled && bool(invoke_);
        if (button.node->IsClassSet("source") || item.selected) control.selected = item.selected;
        if (!item.enabled) control.help = item.disabled_reason;
        if (focus == button.node) frame.focused = control.id;
    }
    if (!summary_->GetText().empty()) {
        const auto box = intersect(clip, element_rect(summary_->GetParentNode(), ratio));
        if (box.width > 0 && box.height > 0)
            frame.controls.emplace_back(owner + "/summary", owner, summary_->GetText(), AccessibleRole::Status, box).live = true;
    }
}

bool PaneToolbar::accessibility_request(const AccessibilityRequest& request, const std::string& owner) {
    const auto prefix = owner + "/action/";
    const std::string_view id = request.id;
    if (id.substr(0, prefix.size()) != prefix) return false;
    for (const auto& button : buttons_) {
        if (id.substr(prefix.size()) != button.item.id) continue;
        if (!button.item.enabled || !button.node->IsVisible(true)) return false;
        if (request.action == AccessibleAction::Focus) return button.node->Focus(true);
        if (!invoke_ || (request.action != AccessibleAction::Invoke &&
                !(request.action == AccessibleAction::Select && button.node->IsClassSet("source")))) return false;
        button.node->Click();
        return true;
    }
    return false;
}

}
