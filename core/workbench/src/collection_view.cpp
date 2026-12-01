#include "collection_view.hpp"
#include "design_tokens.hpp"
#include "rml_document.hpp"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

// Sets the focused class on a collection while focus is inside it, the :focus-within RmlUi lacks. Focus and blur do not
// bubble, so it listens in the capture phase. It keeps no state, so one instance serves every collection.
class FocusWithin final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event& event) override {
        event.GetCurrentElement()->SetClass("focused", event.GetType() == "focus");
    }
};

FocusWithin focus_within;

}

void CollectionView::attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
    if (root_) restore_scroll_ = scroll_rows();
    mount_ = mount;
    const auto id = mount.empty() ? std::string(root_id) : std::string(root_id) + "-" + std::string(mount);
    if (document.GetElementById(id)) throw std::runtime_error("Reserved workbench mount ID: " + id);
    auto element = document.CreateElement("div");
    element->SetId(id);
    element->SetClass("workbench-collection", true);
    root_ = document.AppendChild(std::move(element));
    root_->AddEventListener("focus", &focus_within, true);
    root_->AddEventListener("blur", &focus_within, true);
    interaction_.reset();
    release_pointer();
    rebuild();
    position(frame.framebuffer_scale);
    set_blocked(frame.blocked);
    if (!visible_) root_->SetProperty("display", "none");
}

float CollectionView::scroll_rows() const {
    if (restore_scroll_) return *restore_scroll_;
    return ready() && row_height_ > 0 ? root_->GetScrollTop() / row_height_ : 0.f;
}

void CollectionView::rebuild() {
    items_.clear();
    viewport_ = {};
    content_ = status_ = empty_action_ = nullptr;
    if (!snapshot_) return;

    control_prefix_ = collection_control_id(snapshot_->id, {}, mount_);
    root_->SetAttribute("aria-label", snapshot_->label);
    root_->SetAttribute("aria-busy", snapshot_->state == CollectionState::Loading ? "true" : "false");
    if (ready()) {
        root_->SetAttribute("role", snapshot_->tree ? "tree" : "listbox");
        root_->SetAttribute("aria-multiselectable", snapshot_->multiple ? "true" : "false");
        root_->SetInnerRML("<div class=\"collection-content\"></div>");
        content_ = root_->GetChild(0);
    } else {
        root_->SetAttribute("role", "region");
        const bool error = snapshot_->state == CollectionState::Error;
        const char* tag = error ? "<div class=\"collection-status error\" role=\"alert\">"
                                : "<div class=\"collection-status\" role=\"status\">";
        auto markup = tag + escaped(snapshot_->message) + "</div>";
        if (snapshot_->empty_action)
            markup += "<button class=\"collection-empty-action\">" + escaped(snapshot_->empty_action->label) + "</button>";
        root_->SetInnerRML(markup);
        status_ = root_->GetChild(0);
        empty_action_ = root_->GetChild(1);
        action_control_ = collection_empty_action_id(snapshot_->id, mount_);
        set_blocked(blocked_);
    }
}

void CollectionView::present(const CollectionSnapshot& snapshot, const Rect& box, const Frame& frame, bool keyboard) {
    const bool same = snapshot_ && snapshot_->id == snapshot.id && snapshot_->label == snapshot.label &&
        snapshot_->state == snapshot.state && snapshot_->message == snapshot.message && snapshot_->tree == snapshot.tree &&
        snapshot_->filtering == snapshot.filtering && snapshot_->multiple == snapshot.multiple &&
        snapshot_->scope == snapshot.scope && snapshot_->row_actions == snapshot.row_actions &&
        snapshot_->empty_action == snapshot.empty_action && snapshot_->rows == snapshot.rows;
    present(same ? snapshot_ : std::make_shared<const CollectionSnapshot>(snapshot), box, frame, keyboard);
}

void CollectionView::present(std::shared_ptr<const CollectionSnapshot> snapshot, const Rect& box,
        const Frame& frame, bool keyboard) {
    if (!(box.width > 0 && box.height > 0) || !std::isfinite(box.x) || !std::isfinite(box.y) ||
            !std::isfinite(box.width) || !std::isfinite(box.height))
        throw std::invalid_argument("Invalid collection placement");
    if (!snapshot || snapshot->id.empty() || snapshot->id.find(':') != std::string::npos)
        throw std::invalid_argument("A collection requires a nonempty ID without a colon");

    auto* context = root_->GetContext();
    const bool same_view = snapshot_ && snapshot_->id == snapshot->id && snapshot_->scope == snapshot->scope;
    const bool stable_scope = same_view && !snapshot->scope.empty();
    // Keep a pressed row mounted while its provider refreshes. Its scoped ID
    // still has to be present in the new projection when the click is delivered.
    if (stable_scope && pointer_down_) snapshot = snapshot_;
    const bool changed = snapshot_ != snapshot;
    const bool restore_focus = changed && owns(context->GetFocusElement());
    if (changed) {
        if ((snapshot->state == CollectionState::Ready) != !snapshot->rows.empty())
            throw std::invalid_argument("Only the Ready state contains collection rows");
        if (snapshot->empty_action && ((snapshot->state != CollectionState::Empty && snapshot->state != CollectionState::Error) ||
                snapshot->empty_action->id.empty() || snapshot->empty_action->label.empty()))
            throw std::invalid_argument("An empty action requires an empty or error collection and a named action");
        std::unordered_set<std::string_view> ids;
        ids.reserve(snapshot->rows.size());
        for (const auto& row : snapshot->rows)
            if (row.id.empty() || !ids.insert(row.id).second)
                throw std::invalid_argument("Collection row IDs must be nonempty and unique");

        const float scroll = same_view ? scroll_rows() : 0.f;
        const auto top = static_cast<std::size_t>(scroll);
        std::string_view anchor;
        if (same_view && top < snapshot_->rows.size()) anchor = snapshot_->rows[top].id;
        // Retain the old snapshot until its scroll anchor has been resolved.
        const auto old = std::exchange(snapshot_, std::move(snapshot));
        restore_scroll_ = scroll;
        if (const auto index = row_index(anchor))
            restore_scroll_ = float(*index) + scroll - float(top);
        if (interaction_) {
            const bool current = interaction_->action == CollectionAction::ActivateEmpty ?
                snapshot_->empty_action && snapshot_->empty_action->enabled && snapshot_->empty_action->id == interaction_->row :
                ids.count(interaction_->row) != 0;
            if (!stable_scope || !current) interaction_.reset();
        }
        if (!same_view) release_pointer();
        if (!same_view || (!snapshot_->tree && snapshot_->state == CollectionState::Empty)) {
            selected_.clear();
            cursor_.clear();
        }
        cursor_index_.reset();
        if (ready()) {
            if (!snapshot_->multiple && (selected_.empty() || (!snapshot_->tree && !ids.count(selected_))))
                selected_ = snapshot_->rows.front().id;
            if (!ids.count(cursor_)) cursor_ = ids.count(selected_) ? selected_ : snapshot_->rows.front().id;
            cursor_index_ = row_index(cursor_);
        }
        two_lines_ = !snapshot_->tree && std::any_of(snapshot_->rows.begin(), snapshot_->rows.end(), [](const auto& row) {
            return !row.detail.empty();
        });
        rebuild();
    }
    const bool shown = !visible_;
    if (shown) {
        root_->RemoveProperty("display");
        visible_ = true;
    }
    box_ = box;
    submitted = true;
    const bool moved = position(frame.framebuffer_scale);
    // A focused row the rebuild removed sends no blur, so the class follows the focus element each frame too.
    const bool focus_inside = owns(context->GetFocusElement());
    const bool refocused = root_->IsClassSet("focused") != focus_inside;
    root_->SetClass("focused", focus_inside);
    if (changed || shown || moved || refocused) context->Update();
    if (sync_rows()) context->Update();
    if (restore_focus) focus_current(keyboard, false);
}

bool CollectionView::position(float ratio) {
    bool changed = set_px(root_, "left", box_.x * ratio);
    changed |= set_px(root_, "top", box_.y * ratio);
    if (box_.width > 0) changed |= set_px(root_, "width", box_.width * ratio);
    if (box_.height > 0) changed |= set_px(root_, "height", box_.height * ratio);
    if (!ready()) return changed;

    const auto line = design_metric(*root_, "--size-row");
    const auto pitch = std::max(1.f, std::round((two_lines_ ? 2.f * line : line) *
        root_->GetContext()->GetDensityIndependentPixelRatio()));
    if (row_height_ != pitch) {
        restore_scroll_ = scroll_rows();
        row_height_ = pitch;
        for (const auto& [index, item] : items_) position_row(index, item.element);
    }
    changed |= set_px(content_, "height", row_height_ * float(snapshot_->rows.size()));
    return changed;
}

void CollectionView::position_row(std::size_t index, Rml::Element* row) {
    set_px(row, "top", float(index) * row_height_);
    set_px(row, "height", row_height_);
}

void CollectionView::mount_row(std::size_t index) {
    auto [entry, inserted] = items_.try_emplace(index);
    if (!inserted) return;
    const auto& row = snapshot_->rows[index];
    auto element = root_->GetOwnerDocument()->CreateElement("button");
    element->SetClass("collection-row", true);
    element->SetAttribute("role", snapshot_->tree ? "treeitem" : "option");
    element->SetAttribute("aria-label", row.detail.empty() ? row.title : row.title + ", " + row.detail);
    if (snapshot_->tree) {
        element->SetAttribute("aria-level", std::to_string(row.depth + 1));
        if (row.expanded) element->SetAttribute("aria-expanded", *row.expanded ? "true" : "false");
        element->SetProperty("padding-left", std::to_string(7 + 10 * std::min<std::size_t>(8, row.depth)) + "dp");
    } else {
        element->SetAttribute("aria-posinset", std::to_string(index + 1));
        element->SetAttribute("aria-setsize", std::to_string(snapshot_->rows.size()));
    }
    element->SetProperty("tab-index", row.id == cursor_ ? "auto" : "none");
    const bool selected = row.id == selected_;
    element->SetClass("selected", selected);
    element->SetAttribute("aria-selected", selected ? "true" : "false");
    std::string markup;
    if (snapshot_->tree) {
        markup = "<span class=\"collection-tree-line\">";
        markup += "<span class=\"collection-disclosure\" aria-hidden=\"true\">";
        if (row.expanded) markup += *row.expanded ? "−" : "+";
        markup += "</span>";
        if (row.color) {
            char color[8];
            std::snprintf(color, sizeof(color), "#%06x", static_cast<unsigned>(*row.color & 0xffffff));
            markup += "<span class=\"collection-swatch\" aria-hidden=\"true\" style=\"background-color:" +
                std::string(color) + "\"></span>";
        }
    }
    if (snapshot_->tree) {
        markup += "<span class=\"collection-title\">" + escaped(row.title) + "</span>";
        if (!row.detail.empty())
            markup += "<span class=\"collection-detail\">" + escaped(row.detail) + "</span>";
        if (!row.badge.empty())
            markup += "<span class=\"collection-badge\" aria-hidden=\"true\">" + escaped(row.badge) + "</span>";
        markup += "</span>";
    } else if (!row.badge.empty()) {
        markup += "<span class=\"collection-line\"><span class=\"collection-title\">" + escaped(row.title) +
            "</span><span class=\"collection-badge\" aria-hidden=\"true\">" + escaped(row.badge) + "</span></span>";
        if (!row.detail.empty())
            markup += "<span class=\"collection-detail\">" + escaped(row.detail) + "</span>";
    } else {
        markup += "<span class=\"collection-title\">" + escaped(row.title) + "</span>";
        if (!row.detail.empty())
            markup += "<span class=\"collection-detail\">" + escaped(row.detail) + "</span>";
    }
    if (row.progress) {
        const auto& progress = *row.progress;
        markup += "<span class=\"collection-progress\" aria-hidden=\"true\">";
        if (progress.measured()) {
            const auto fill = 100.0 * (double(progress.completed) / double(progress.total));
            markup += "<span style=\"width:" + std::to_string(fill) + "%\" />";
        } else markup += "<span class=\"indeterminate\" />";
        markup += "</span>";
    }
    element->SetInnerRML(markup);
    position_row(index, element.get());
    const auto next = std::next(entry);
    auto* rendered = content_->InsertBefore(std::move(element), next == items_.end() ? nullptr : next->second.element);
    entry->second = {collection_control_id(snapshot_->id, row.id, mount_), rendered,
        snapshot_->tree && row.expanded ? rendered->GetChild(0)->GetChild(0) : nullptr};
}

bool CollectionView::sync_rows() {
    if (!visible_ || !ready() || row_height_ <= 0) return false;
    if (restore_scroll_) {
        root_->SetScrollTop(*restore_scroll_ * row_height_);
        restore_scroll_.reset();
    }
    constexpr std::size_t overscan = 2;
    const auto rows = snapshot_->rows.size();
    const auto top = std::min(rows, static_cast<std::size_t>(root_->GetScrollTop() / row_height_));
    const auto bottom = static_cast<std::size_t>(std::ceil((root_->GetScrollTop() + root_->GetClientHeight()) / row_height_));
    const auto first = top > overscan ? top - overscan : 0;
    const auto end = std::min(rows, bottom + overscan);
    bool changed = false;
    for (auto at = items_.begin(); at != items_.end();) {
        if ((at->first >= first && at->first < end) || cursor_index_ == at->first) {
            ++at;
        } else {
            content_->RemoveChild(at->second.element);
            at = items_.erase(at);
            changed = true;
        }
    }
    const auto retained = items_.size();
    for (auto index = first; index < end; ++index) mount_row(index);
    if (cursor_index_) mount_row(*cursor_index_);
    viewport_ = {first, end, items_.size()};
    return changed || items_.size() != retained;
}

void CollectionView::set_blocked(bool blocked) {
    blocked_ = blocked;
    if (blocked) release_pointer();
    root_->SetAttribute("aria-disabled", blocked ? "true" : "false");
    if (empty_action_) {
        const bool enabled = !blocked && snapshot_->empty_action->enabled;
        empty_action_->SetPseudoClass("disabled", !enabled);
        if (enabled) {
            empty_action_->RemoveAttribute("disabled");
            empty_action_->RemoveProperty("tab-index");
        } else {
            empty_action_->SetAttribute("disabled", true);
            empty_action_->SetProperty("tab-index", "none");
        }
    }
}

void CollectionView::hide() {
    if (!visible_) return;
    restore_scroll_ = scroll_rows();
    interaction_.reset();
    release_pointer();
    visible_ = false;
    root_->SetProperty("display", "none");
    root_->GetContext()->Update();
}

bool CollectionView::owns(const Rml::Element* element) const {
    return visible_ && belongs_to(element, root_);
}

std::optional<std::size_t> CollectionView::row_index(std::string_view id) const {
    if (!ready() || id.empty()) return {};
    const auto& rows = snapshot_->rows;
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.id == id; });
    if (found == rows.end()) return {};
    return static_cast<std::size_t>(found - rows.begin());
}

std::optional<std::size_t> CollectionView::item_index(const Rml::Element* element) const {
    for (const auto& [index, item] : items_)
        if (belongs_to(element, item.element)) return index;
    return {};
}

void CollectionView::update_selection() {
    for (const auto& [index, item] : items_) {
        const bool selected = snapshot_->rows[index].id == selected_;
        item.element->SetClass("selected", selected);
        item.element->SetAttribute("aria-selected", selected ? "true" : "false");
    }
}

bool CollectionView::select(std::string_view id, bool reveal) {
    if (!visible_ || (!ready() && !id.empty())) return false;
    const auto index = id.empty() ? std::nullopt : row_index(id);
    if (!id.empty() && !index) return false;
    if (selected_ != id) {
        selected_ = id;
        update_selection();
    }
    if (reveal && index) {
        if (!owns(root_->GetContext()->GetFocusElement())) remember_cursor(*index);
        reveal_item(*index);
        if (sync_rows()) root_->GetContext()->Update();
    }
    return true;
}

void CollectionView::select_rows(std::string_view primary, const std::function<bool(std::string_view)>& selected) {
    if (!visible_ || !snapshot_->multiple) return;
    selected_ = primary;
    for (const auto& [index, item] : items_) {
        const bool active = selected(snapshot_->rows[index].id);
        item.element->SetClass("selected", active);
        item.element->SetAttribute("aria-selected", active ? "true" : "false");
    }
}

std::optional<CollectionInteraction> CollectionView::take_interaction() {
    return std::exchange(interaction_, std::nullopt);
}

void CollectionView::remember_cursor(std::size_t index) {
    if (cursor_index_ == index) return;
    if (cursor_index_) {
        const auto previous = items_.find(*cursor_index_);
        if (previous != items_.end()) previous->second.element->SetProperty("tab-index", "none");
    }
    cursor_index_ = index;
    cursor_ = snapshot_->rows[index].id;
    const auto item = items_.find(index);
    if (item != items_.end()) item->second.element->SetProperty("tab-index", "auto");
}

bool CollectionView::handle(const Rml::Event& event) {
    const auto* target = event.GetTargetElement();
    const auto& type = event.GetType();
    if (!owns(target)) return false;
    if (empty_action_ && belongs_to(target, empty_action_)) {
        if (type == "mousedown" && !blocked_ && snapshot_->empty_action->enabled) pointer_down_ = true;
        if (type == "click") activate_empty();
        return true;
    }
    if (ready() && !blocked_ && (type == "focus" || type == "mousedown" || type == "click")) {
        if (const auto index = item_index(target)) {
            remember_cursor(*index);
            if (type == "mousedown") pointer_down_ = true;
            if (type == "click") {
                const auto& id = snapshot_->rows[*index].id;
                if (const auto* disclosure = items_.at(*index).disclosure; disclosure && belongs_to(target, disclosure)) {
                    if (!snapshot_->filtering) interaction_ = CollectionInteraction{CollectionAction::ToggleBranch, id};
                    return true;
                }
                interaction_ = CollectionInteraction{CollectionAction::Select, id,
                    event.GetParameter<int>("ctrl_key", 0) != 0, event.GetParameter<int>("shift_key", 0) != 0};
                if (!snapshot_->multiple && selected_ != id) {
                    selected_ = id;
                    update_selection();
                }
            }
        }
    }
    return true;
}

bool CollectionView::activate_empty() {
    if (!visible_ || blocked_ || !empty_action_ || !snapshot_->empty_action->enabled) return false;
    interaction_ = CollectionInteraction{CollectionAction::ActivateEmpty, snapshot_->empty_action->id,
        false, false, snapshot_->scope};
    return true;
}

bool CollectionView::focus_item(std::size_t index, bool keyboard, bool reveal) {
    if (!visible_ || blocked_) return false;
    remember_cursor(index);
    if (reveal) reveal_item(index);
    if (sync_rows()) root_->GetContext()->Update();
    return items_.at(index).element->Focus(keyboard);
}

void CollectionView::reveal_item(std::size_t index) {
    const float start = float(index) * row_height_;
    const float end = start + row_height_;
    const float scroll = root_->GetScrollTop(), height = root_->GetClientHeight();
    if (start < scroll || row_height_ >= height) root_->SetScrollTop(start);
    else if (end > scroll + height) root_->SetScrollTop(end - height);
}

bool CollectionView::focus_current(bool keyboard, bool reveal) {
    if (!visible_ || blocked_) return false;
    if (ready()) return focus_item(cursor_index_.value_or(0), keyboard, reveal);
    if (empty_action_ && snapshot_->empty_action->enabled && empty_action_->Focus(keyboard)) return true;
    return status_ && status_->Focus(keyboard);
}

bool CollectionView::focus(std::string_view control, bool keyboard, bool reveal) {
    if (!visible_ || blocked_) return false;
    if (empty_action_ && control == action_control_ && snapshot_->empty_action->enabled) return empty_action_->Focus(keyboard);
    if (!ready()) return status_ && control == control_prefix_ && status_->Focus(keyboard);
    if (control.size() <= control_prefix_.size() || control.compare(0, control_prefix_.size(), control_prefix_) != 0 ||
            control[control_prefix_.size()] != ':') return false;
    const auto index = row_index(control.substr(control_prefix_.size() + 1));
    return index && focus_item(*index, keyboard, reveal);
}

bool CollectionView::show_actions(const Rml::Element* target) {
    if (!ready() || blocked_ || !snapshot_->row_actions) return false;
    if (const auto index = item_index(target)) {
        interaction_ = CollectionInteraction{CollectionAction::ShowActions, snapshot_->rows[*index].id,
            false, false, snapshot_->scope};
        return true;
    }
    return false;
}

bool CollectionView::navigate(CollectionNavigation navigation, Rml::Element* focus) {
    if (!ready() || !owns(focus) || navigation == CollectionNavigation::None) return false;
    auto next = item_index(focus).value_or(0);
    const auto last = snapshot_->rows.size() - 1;
    if (navigation == CollectionNavigation::Left || navigation == CollectionNavigation::Right) {
        if (!snapshot_->tree) return false;
        const auto& row = snapshot_->rows[next];
        const bool right = navigation == CollectionNavigation::Right;
        if (row.expanded && *row.expanded != right && !snapshot_->filtering) {
            interaction_ = CollectionInteraction{CollectionAction::ToggleBranch, row.id};
            return true;
        }
        if (right && row.expanded && *row.expanded && next < last) ++next;
        else if (!right) {
            if (const auto parent = row_index(row.parent)) next = *parent;
        }
        return focus_item(next, true, true);
    }
    switch (navigation) {
    case CollectionNavigation::Previous: if (next > 0) --next; break;
    case CollectionNavigation::Next: next = std::min(next + 1, last); break;
    case CollectionNavigation::First: next = 0; break;
    case CollectionNavigation::Last: next = last; break;
    case CollectionNavigation::None: case CollectionNavigation::Left: case CollectionNavigation::Right: return false;
    }
    return focus_item(next, true, true);
}

std::string_view CollectionView::focused_id(const Rml::Element* element) const {
    if (!visible_) return {};
    if (empty_action_ && belongs_to(element, empty_action_)) return action_control_;
    if (status_ && belongs_to(element, status_)) return control_prefix_;
    if (const auto index = item_index(element)) return items_.at(*index).control;
    return {};
}

std::string_view CollectionView::selection() const {
    return visible_ && (ready() || snapshot_->tree) ? std::string_view(selected_) : std::string_view{};
}

Rect CollectionView::bounds(float ratio) const { return visible_ ? element_rect(root_, ratio) : Rect{}; }

Rect CollectionView::bounds(std::string_view control, float ratio) const {
    if (!visible_) return {};
    const auto clip = [&] {
        const auto offset = root_->GetAbsoluteOffset(Rml::BoxArea::Border);
        return Rect{(offset.x + root_->GetClientLeft()) / ratio, (offset.y + root_->GetClientTop()) / ratio,
            root_->GetClientWidth() / ratio, root_->GetClientHeight() / ratio};
    };
    if (status_ && control == control_prefix_) return intersect(clip(), element_rect(status_, ratio));
    if (empty_action_ && control == action_control_) return intersect(clip(), element_rect(empty_action_, ratio));
    constexpr std::string_view disclosure = "disclosure:";
    for (const auto& [index, item] : items_) {
        if (item.control == control) return intersect(clip(), element_rect(item.element, ratio));
        if (item.disclosure && control.substr(0, disclosure.size()) == disclosure &&
                control.substr(disclosure.size()) == item.control)
            return intersect(clip(), element_rect(item.disclosure, ratio));
    }
    return {};
}

std::string CollectionView::accessibility_id() const {
    return "collection/" + control_prefix_ + "/" + std::to_string(snapshot_->scope.size()) + ":" + snapshot_->scope;
}

void CollectionView::describe_accessibility(AccessibilityFrame& frame, float ratio, const Rml::Element* focus) const {
    if (!visible_ || !snapshot_) return;
    const auto root = accessibility_id();
    const auto label = snapshot_->label;
    const auto tree = snapshot_->tree;
    auto& parent = frame.controls.emplace_back(root, "", label, tree ? AccessibleRole::Tree : AccessibleRole::List, bounds(ratio));
    parent.enabled = !blocked_;
    parent.multiple = snapshot_->multiple;
    if (status_) {
        auto& status = frame.controls.emplace_back(root + "/status", root, snapshot_->message,
            AccessibleRole::Text, bounds(control_prefix_, ratio));
        status.live = true;
        status.focusable = status.enabled = !blocked_;
        if (focus == status_) frame.focused = status.id;
    }
    if (empty_action_) {
        auto& action = frame.controls.emplace_back(root + "/empty-action", root, snapshot_->empty_action->label,
            AccessibleRole::Button, bounds(action_control_, ratio));
        action.enabled = action.focusable = action.invokable = !blocked_ && snapshot_->empty_action->enabled;
        if (focus == empty_action_) frame.focused = action.id;
    }
    const auto offset = root_->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rect clip{(offset.x + root_->GetClientLeft()) / ratio, (offset.y + root_->GetClientTop()) / ratio,
        root_->GetClientWidth() / ratio, root_->GetClientHeight() / ratio};
    for (const auto& [index, item] : items_) {
        const auto& row = snapshot_->rows[index];
        auto& control = frame.controls.emplace_back(root + "/row/" + row.id, root, row.title,
            tree ? AccessibleRole::TreeItem : AccessibleRole::ListItem,
            intersect(element_rect(item.element, ratio), clip));
        control.help = row.detail;
        control.enabled = control.focusable = !blocked_;
        control.invokable = true;
        control.selected = item.element->GetAttribute<Rml::String>("aria-selected", "false") == "true";
        if (!snapshot_->filtering) control.expanded = row.expanded;
        if (tree) control.level = static_cast<int>(row.depth + 1);
        if (belongs_to(focus, item.element)) frame.focused = control.id;
        if (row.progress) {
            const auto row_id = control.id;
            const auto row_box = control.bounds;
            auto& progress = frame.controls.emplace_back(row_id + "/progress", row_id, row.detail,
                row.progress->measured() ? AccessibleRole::ProgressBar : AccessibleRole::Status, row_box);
            if (row.progress->measured()) progress.range = AccessibleRange{double(row.progress->completed), double(row.progress->total)};
        }
    }
}

bool CollectionView::accessibility_request(const AccessibilityRequest& request) {
    if (!visible_ || blocked_ || !snapshot_) return false;
    const auto root = accessibility_id();
    if (request.id == root + "/empty-action" && empty_action_ && snapshot_->empty_action->enabled) {
        if (request.action == AccessibleAction::Focus) return empty_action_->Focus(true);
        if (request.action == AccessibleAction::Invoke) return activate_empty();
        return false;
    }
    if (request.id == root + "/status" && request.action == AccessibleAction::Focus)
        return status_ && status_->Focus(true);
    const auto prefix = root + "/row/";
    const std::string_view id = request.id;
    if (id.substr(0, prefix.size()) != prefix) return false;
    for (const auto& [index, item] : items_) {
        const auto& row = snapshot_->rows[index];
        if (id.substr(prefix.size()) != row.id) continue;
        if (request.action == AccessibleAction::Focus) return focus_item(index, true, true);
        if (request.action == AccessibleAction::Expand || request.action == AccessibleAction::Collapse) {
            if (!snapshot_->filtering && row.expanded && *row.expanded != (request.action == AccessibleAction::Expand))
                interaction_ = CollectionInteraction{CollectionAction::ToggleBranch, row.id};
            return focus_item(index, true, true);
        }
        if (request.action == AccessibleAction::SetValue) return false;
        const bool toggle = request.action == AccessibleAction::AddSelection || request.action == AccessibleAction::RemoveSelection;
        if (toggle) {
            const bool selected = item.element->GetAttribute<Rml::String>("aria-selected", "false") == "true";
            if (!snapshot_->multiple || selected == (request.action == AccessibleAction::AddSelection)) return false;
        }
        interaction_ = CollectionInteraction{CollectionAction::Select, row.id, toggle};
        if (!snapshot_->multiple) select(row.id);
        return focus_item(index, true, true);
    }
    return false;
}

}
