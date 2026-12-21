#include "status_bar_view.hpp"
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include "icon_markup.hpp"

#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/StringUtilities.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

// Each literal is a separate nowrap flex item. Its edge whitespace collapses;
// only the margins between a literal and an icon separate those two boxes.
void collapse_status_spaces(std::string& text) {
    std::size_t length = 0;
    bool space = false;
    for (char c : text) {
        if (Rml::StringUtilities::IsWhitespace(c)) {
            space = length != 0;
        } else {
            if (space) text[length++] = ' ';
            text[length++] = c;
            space = false;
        }
    }
    text.resize(length);
}

}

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
    placed_fb_scale_ = 0;
    presented_ = false;
    hidden_ = false;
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
    const bool same_content = same_items && next.id == snapshot_.id && next.label == snapshot_.label &&
        std::equal(next.items.begin(), next.items.end(), snapshot_.items.begin(), [](const auto& a, const auto& b) {
            return a.label == b.label && a.compact_label == b.compact_label && a.description == b.description &&
                a.target == b.target && a.enabled == b.enabled && a.alert == b.alert;
        });
    const float scale = frame.scale * frame.framebuffer_scale;
    const bool will_hide = slot.width == 0 || slot.height == 0 || next.items.empty();
    if (presented_ && same_content && blocked_ == frame.blocked) {
        if (hidden_ && will_hide) {
            snapshot_ = next;
            slot_ = slot;
            pending_.clear();
            pressed_.reset();
            return;
        }
        if (!hidden_ && !will_hide && slot.x == slot_.x && slot.y == slot_.y &&
                slot.width == slot_.width && slot.height == slot_.height &&
                placed_fb_scale_ == frame.framebuffer_scale && fitted_scale_ == scale) {
            return;
        }
    }
    const bool fit_needed = !same_items || slot.width != slot_.width || slot.height != slot_.height ||
        !std::equal(next.items.begin(), next.items.end(), snapshot_.items.begin(), [](const auto& a, const auto& b) {
            return a.label == b.label && a.compact_label == b.compact_label;
        });
    snapshot_ = next;
    slot_ = slot;
    if (!same_items) rebuild();
    if (will_hide) {
        root_->SetProperty("display", "none");
        pending_.clear();
        pressed_.reset();
        hidden_ = true;
        presented_ = true;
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
    if (fit_needed || fitted_scale_ != scale) {
        fitted_scale_ = scale;
        for (auto* element : elements_) element->RemoveProperty("display");
        root_->GetContext()->Update();
        fit();
    }
    placed_fb_scale_ = frame.framebuffer_scale;
    hidden_ = false;
    presented_ = true;
    root_->GetContext()->Update();
}

void StatusBarView::fit() {
    std::vector<std::vector<IconSegment>> labels(elements_.size());
    const float target = design_metric(*root_, "--size-pointer-target") * fitted_scale_;
    const auto width = [&](std::size_t i, std::string_view label) {
        if (label.empty()) return 0.f;
        auto* element = elements_[i];
        auto& runs = labels[i];
        runs = parse_icon_label(label);
        float ink = 0;
        std::size_t icons = 0, gaps = 0;
        for (std::size_t j = 0; j < runs.size(); ++j) {
            auto& run = runs[j];
            if (!run.icon.empty()) {
                ++icons;
                continue;
            }
            collapse_status_spaces(run.text);
            if (!run.text.empty()) ink += Rml::ElementUtilities::GetStringWidth(element, run.text);
            // The parser merges adjacent literals, so each neighbour here is an icon.
            if (j) ++gaps;
            if (j + 1 < runs.size()) ++gaps;
        }
        if (icons) {
            const float scale = element->GetContext()->GetDensityIndependentPixelRatio();
            ink += static_cast<float>(icons) * design_metric(*element, "--size-icon-s") * scale;
            if (gaps) ink += static_cast<float>(gaps) * design_metric(*element, "--space-1") * scale;
        }
        const auto& box = element->GetBox();
        const float chrome = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Content).x;
        const float measured = ink + chrome + 1;
        if (!snapshot_.items[i].action) return measured;
        const float margin = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Border).x;
        return std::max(measured, margin + target);
    };
    float remaining = root_->GetBox().GetSize(Rml::BoxArea::Content).x;
    widths_.resize(elements_.size());
    float total = 0;
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        widths_[i] = width(i, snapshot_.items[i].label);
        total += widths_[i];
    }
    // A short reading can carry the only useful part of a long summary. Reserve it
    // alongside actions before spending the remaining width on secondary readings.
    const bool compact = total > remaining;
    if (compact) {
        for (std::size_t i = 0; i < elements_.size(); ++i) {
            const auto& item = snapshot_.items[i];
            if (!item.compact_label.empty() && !item.label.empty()) widths_[i] = width(i, item.compact_label);
        }
        enum class Priority { CompactReading, Command, Reading };
        for (const auto pass : {Priority::CompactReading, Priority::Command, Priority::Reading}) {
            std::optional<std::size_t> overflow;
            for (std::size_t i = 0; i < elements_.size(); ++i) {
                const auto& item = snapshot_.items[i];
                const auto priority = item.action ? Priority::Command :
                    item.compact_label.empty() ? Priority::Reading : Priority::CompactReading;
                if (priority != pass) continue;
                if (widths_[i] > remaining) {
                    if (!overflow) overflow = i;
                    widths_[i] = 0;
                } else remaining -= widths_[i];
            }
            // Native hosts need not supply a status overflow menu. Keep one
            // long command or reading, with its full tooltip, in usable slack.
            if (overflow && remaining > 0 && pass != Priority::CompactReading) {
                auto* element = elements_[*overflow];
                const auto& box = element->GetBox();
                const float chrome = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Content).x;
                const float icon = design_metric(*element, "--size-icon-s") * fitted_scale_;
                if (remaining >= chrome + icon) {
                    widths_[*overflow] = remaining;
                    remaining = 0;
                }
            }
        }
    }
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        auto* element = elements_[i];
        if (!widths_[i]) {
            element->SetProperty("display", "none");
            continue;
        }
        const auto& box = element->GetBox();
        const float margin = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Border).x;
        element->SetInnerRML(flex_label_markup(labels[i]));
        set_px(element, "width", widths_[i] - margin);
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
    if (!current || current->GetParentNode() != root_) return nullptr;
    if (direction == CollectionNavigation::First) return first_action();
    if (direction != CollectionNavigation::Left && direction != CollectionNavigation::Right &&
            direction != CollectionNavigation::Last) return nullptr;
    const auto sibling = direction == CollectionNavigation::Right ? &Rml::Element::GetNextSibling : &Rml::Element::GetPreviousSibling;
    auto* start = direction == CollectionNavigation::Last ? root_->GetLastChild() : (current->*sibling)();
    for (auto* element = start; element; element = (element->*sibling)())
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
