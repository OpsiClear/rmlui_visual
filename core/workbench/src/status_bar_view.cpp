#include "status_bar_view.hpp"
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include "icon_markup.hpp"

#include <RmlUi/Core/ElementUtilities.h>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

void StatusBarView::attach(Rml::ElementDocument& document, const Frame& frame) {
    if (document.GetElementById(root_id)) throw std::invalid_argument("Reserved status bar ID");
    auto root = document.CreateElement("div");
    root->SetId(root_id);
    root->SetClass("workbench-status", true);
    root->SetAttribute("role", "status");
    root_ = document.AppendChild(std::move(root));
    pending_.clear();
    pressed_.reset();
    fitted_scale_ = 0;
    rebuild();
    present(snapshot_, slot_, frame);
}

void StatusBarView::rebuild() {
    root_->SetInnerRML("");
    elements_.resize(snapshot_.items.size());
    auto* document = root_->GetOwnerDocument();
    const auto append = [&](std::size_t i) {
        const auto& item = snapshot_.items[i];
        auto element = document->CreateElement(item.action ? "button" : "span");
        const auto id = status_control_id(item.id);
        if (document->GetElementById(id)) throw std::invalid_argument("Reserved status item ID: " + id);
        element->SetId(id);
        element->SetClass("status-item", true);
        elements_[i] = root_->AppendChild(std::move(element));
    };
    bool has_right = false;
    for (std::size_t i = 0; i < snapshot_.items.size(); ++i) {
        if (snapshot_.items[i].alignment == StatusAlignment::Right) has_right = true;
        else append(i);
    }
    if (has_right) {
        auto spacer = document->CreateElement("span");
        spacer->SetClass("status-spacer", true);
        spacer->SetAttribute("aria-hidden", "true");
        root_->AppendChild(std::move(spacer));
        for (std::size_t i = 0; i < snapshot_.items.size(); ++i)
            if (snapshot_.items[i].alignment == StatusAlignment::Right) append(i);
    }
}

bool StatusBarView::same_structure(const StatusBarSnapshot& next) const {
    return next.items.size() == snapshot_.items.size() &&
        std::equal(next.items.begin(), next.items.end(), snapshot_.items.begin(), [](const auto& a, const auto& b) {
            return a.id == b.id && a.action == b.action && a.alignment == b.alignment;
        });
}

void StatusBarView::validate(const StatusBarSnapshot& next, Rect slot) const {
    if (!std::isfinite(slot.x) || !std::isfinite(slot.y) || !std::isfinite(slot.width) || !std::isfinite(slot.height) ||
            slot.width < 0 || slot.height < 0) throw std::invalid_argument("Invalid status bar placement");
    const bool same_items = same_structure(next);
    if (!same_items || next.id != snapshot_.id) {
        std::unordered_set<std::string_view> ids;
        if (next.id.empty() && !next.items.empty()) throw std::invalid_argument("Status bar requires an ID");
        for (const auto& item : next.items)
            if (item.id.empty() || item.id.find('/') != std::string::npos || !ids.insert(item.id).second)
                throw std::invalid_argument("Invalid or duplicate status item ID: " + item.id);
    }
    if (!same_items && root_) {
        auto* document = root_->GetOwnerDocument();
        for (const auto& item : next.items) {
            const auto id = status_control_id(item.id);
            if (const auto* existing = document->GetElementById(id);
                    existing && (existing == root_ || !owns(existing)))
                throw std::invalid_argument("Reserved status item ID: " + id);
        }
    }
}

void StatusBarView::present(const StatusBarSnapshot& next, Rect slot, const Frame& frame) {
    validate(next, slot);
    const bool same_items = same_structure(next);
    const bool fit_needed = !same_items || slot.width != slot_.width || slot.height != slot_.height ||
        !std::equal(next.items.begin(), next.items.end(), snapshot_.items.begin(), [](const auto& a, const auto& b) {
            return a.label == b.label && a.compact_label == b.compact_label;
        });
    snapshot_ = next;
    slot_ = slot;
    if (!same_items) rebuild();
    if (slot.width == 0 || slot.height == 0 || snapshot_.items.empty()) {
        root_->SetProperty("display", "none");
        pending_.clear();
        pressed_.reset();
        return;
    }
    root_->RemoveProperty("display");
    root_->SetAttribute("aria-label", snapshot_.label);
    place(root_, slot_, frame.framebuffer_scale);
    set_blocked(frame.blocked);
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        auto& element = *elements_[i];
        const auto& item = snapshot_.items[i];
        element.SetClass("status-alert", item.alert);
        std::string tooltip = item.label;
        if (!item.description.empty()) tooltip += " · " + item.description;
        element.SetAttribute("aria-label", item.label);
        element.SetAttribute("data-help", tooltip);
        element.SetAttribute("data-icons", "true");
    }
    const float scale = frame.scale * frame.framebuffer_scale;
    if (fit_needed || fitted_scale_ != scale) {
        fitted_scale_ = scale;
        for (auto* element : elements_) element->RemoveProperty("display");
        root_->GetContext()->Update();
        fit();
    }
    root_->GetContext()->Update();
}

void StatusBarView::fit() {
    const auto decoration = [](Rml::Element* element) {
        const auto& box = element->GetBox();
        return box.GetSize(Rml::BoxArea::Border).x - box.GetSize(Rml::BoxArea::Content).x;
    };
    const auto width = [&](std::size_t i, const std::string& label) {
        if (label.empty()) return 0.f;
        std::size_t icons = 0;
        const auto text = label_text(label, &icons);
        const auto icon_width = icons ? static_cast<float>(icons) * design_metric(*elements_[i], "--size-icon-s") *
            elements_[i]->GetContext()->GetDensityIndependentPixelRatio() : 0.f;
        return static_cast<float>(Rml::ElementUtilities::GetStringWidth(elements_[i], text)) + icon_width +
            decoration(elements_[i]) + 1;
    };
    float remaining = root_->GetBox().GetSize(Rml::BoxArea::Content).x;
    const auto action_width = [&](bool compact) {
        float total = 0;
        for (std::size_t i = 0; i < elements_.size(); ++i) {
            const auto& item = snapshot_.items[i];
            if (item.action) total += width(i, compact && !item.compact_label.empty() ? item.compact_label : item.label);
        }
        return total;
    };
    const bool compact = action_width(false) > remaining;
    float actions = action_width(compact);
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        const auto& item = snapshot_.items[i];
        const auto& label = compact && !item.compact_label.empty() ? item.compact_label : item.label;
        const auto desired = width(i, label);
        if (item.action) actions -= desired;
        const auto available = item.action ? remaining : std::max(0.f, remaining - actions);
        const auto visible = std::min(desired, available);
        auto* element = elements_[i];
        if (visible <= decoration(element) || label.empty()) element->SetProperty("display", "none");
        else {
            element->RemoveProperty("display");
            element->SetInnerRML(flex_label_markup(label));
            set_px(element, "width", visible);
            remaining -= visible;
        }
    }
}

void StatusBarView::set_blocked(bool blocked) {
    blocked_ = blocked;
    if (blocked_) {
        pending_.clear();
        pressed_.reset();
    }
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        if (!snapshot_.items[i].action) continue;
        auto* button = elements_[i];
        const bool enabled = !blocked && snapshot_.items[i].enabled;
        button->SetPseudoClass("disabled", !enabled);
        if (enabled) {
            button->RemoveAttribute("disabled");
            button->RemoveProperty("tab-index");
        } else {
            button->SetAttribute("disabled", true);
            button->SetProperty("tab-index", "none");
        }
    }
}

Rect StatusBarView::bounds(float ratio) const { return element_rect(root_, ratio); }

Rml::Element* StatusBarView::element(std::string_view id, bool actions_only) const {
    for (std::size_t i = 0; i < elements_.size(); ++i)
        if (elements_[i]->GetId() == id && elements_[i]->IsVisible(true) && (!actions_only || snapshot_.items[i].action))
            return elements_[i];
    return nullptr;
}

Rml::Element* StatusBarView::accessible_button(std::string_view id) const {
    const auto prefix = snapshot_.id + "/";
    if (id.substr(0, prefix.size()) != prefix) return nullptr;
    return element(status_control_id(id.substr(prefix.size())), true);
}

Rml::Element* StatusBarView::handle(const Rml::Event& event) {
    const auto* target = event.GetTargetElement();
    if (!root_ || !belongs_to(target, root_)) return nullptr;
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        auto* element = elements_[i];
        if (!belongs_to(target, element)) continue;
        const auto& item = snapshot_.items[i];
        if (item.action && item.enabled && !blocked_) {
            if (event.GetType() == "mousedown") pressed_ = StatusInvocation{item.id, item.target};
            if (event.GetType() == "click" && pending_.size() < 32 &&
                    (!pressed_ || (pressed_->id == item.id && pressed_->target == item.target)))
                pending_.push_back({item.id, item.target});
        }
        return element;
    }
    return nullptr;
}

Rml::Element* StatusBarView::first_action() const {
    if (!root_) return nullptr;
    for (auto* element = root_->GetFirstChild(); element; element = element->GetNextSibling())
        if (element->GetTagName() == "button" && !element->IsPseudoClassSet("disabled") && element->IsVisible(true))
            return element;
    return nullptr;
}

Rml::Element* StatusBarView::adjacent_action(const Rml::Element* current, CollectionNavigation direction) const {
    if (direction != CollectionNavigation::Left && direction != CollectionNavigation::Right) return nullptr;
    if (!current || current->GetParentNode() != root_) return nullptr;
    const auto sibling = direction == CollectionNavigation::Right ? &Rml::Element::GetNextSibling : &Rml::Element::GetPreviousSibling;
    for (auto* element = (current->*sibling)(); element; element = (element->*sibling)())
        if (element->GetTagName() == "button" && !element->IsPseudoClassSet("disabled") && element->IsVisible(true))
            return element;
    return nullptr;
}

std::vector<StatusInvocation> StatusBarView::take_actions() { return std::exchange(pending_, {}); }

void StatusBarView::describe(AccessibilityFrame& frame, float ratio, const Rml::Element* focus) const {
    const auto slot = bounds(ratio);
    if (slot.width <= 0 || slot.height <= 0) return;
    frame.controls.emplace_back(snapshot_.id, "", snapshot_.label, AccessibleRole::Status, slot).enabled = !blocked_;
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        const auto& item = snapshot_.items[i];
        const auto box = intersect(slot, element_rect(elements_[i], ratio));
        if (box.width <= 0 || box.height <= 0) continue;
        // An icon-only item takes its name from its description.
        auto& node = frame.controls.emplace_back(snapshot_.id + "/" + item.id, snapshot_.id,
            accessible_icon_name(item.label, item.description),
            item.action ? AccessibleRole::Button : AccessibleRole::Text, box);
        node.help = item.description;
        node.live = item.alert;
        node.enabled = item.enabled && !blocked_;
        node.focusable = node.invokable = item.action && node.enabled;
        if (elements_[i] == focus) frame.focused = node.id;
    }
}

}
