#include <rmlui_visual/widget_manager.hpp>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

const std::string* companion_owner(const EditorGroups<std::string>& editors, const std::string& id) {
    for (const auto& [owner, companion] : editors.companions())
        if (companion == id) return &owner;
    return nullptr;
}

} // namespace

void WorkbenchController::register_view(ViewPaneDescriptor view) {
    if (view.id.empty()) throw std::invalid_argument("View ID cannot be empty");
    std::optional<WhenClause> when_clause;
    if (!view.when.empty()) {
        when_clause = WhenClause::parse(view.when);
        if (!when_clause) throw std::invalid_argument("Invalid view when clause: " + view.id);
    }
    if (!defer_editor_open_) forget_closed_editor(view.id);
    const bool editor = view.default_area == ViewArea::Editor;
    if (!editor) {
        const auto& container = view.container.empty() ? view.id : view.container;
        const bool add_view = !layout_.has_view(view.id);
        if ((add_view || !view.container.empty()) && !layout_.container_area(container))
            layout_.add_container(container, view.default_area, view.title);
        if (add_view) layout_.add_view({view.id, view.default_area, view.open_by_default,
            view.title, view.move_targets, view.fixed_container}, container);
    }
    const bool open = editor && view.open_by_default && !defer_editor_open_;
    auto key = view.id;
    const auto& id = views_.insert_or_assign(std::move(key),
        RegisteredView{std::move(view), std::move(when_clause), false, ++next_registration_}).first->first;
    if (open && !editor_detached(id) && !editors_.location(id)) {
        editors_.open_implicit(id);
        select_editor(false);
    }
}

bool WorkbenchController::unregister_view(std::string_view id) {
    const auto it = views_.find(id);
    if (it == views_.end()) return false;
    // The entry leaves the map before its callbacks run, so they may register or unregister views.
    const auto entry = std::move(it->second);
    views_.erase(it);
    const auto& removed = entry.descriptor.id;
    closed_.erase(std::remove_if(closed_.begin(), closed_.end(), [&](const auto& saved) {
        return saved.source.id == removed || (saved.view.id == removed && saved.source.id.empty());
    }), closed_.end());
    std::string companion;
    if (const auto* second = editors_.companion(removed)) companion = *second;
    if (const auto* owner = companion_owner(editors_, removed)) editors_.join_in_group(*owner);
    if (auto detached = detached_.extract(removed)) companion = std::move(detached.mapped().companion);
    if (editors_.close(removed)) {
        visits_.forget(removed);
        select_editor(false);
    }
    const auto second = views_.find(companion);
    const auto registration = second == views_.end() ? 0 : second->second.registration;
    if (entry.last_visible && entry.descriptor.on_visibility_changed) entry.descriptor.on_visibility_changed(false);
    if (registration) finish_editor_close(companion, registration);
    return true;
}

bool WorkbenchController::editor_view(std::string_view id) const {
    const auto it = views_.find(id);
    return it != views_.end() && it->second.descriptor.default_area == ViewArea::Editor;
}

// Recent order stays fixed while Ctrl is held. Back/Forward is a separate, chronological trail, keyed by view
// rather than group so moving a tab does not strand a history entry in its old split.
void WorkbenchController::EditorVisits::promote() {
    if (current.empty() || (!recent.empty() && recent.front() == current)) return;
    const auto it = std::find(recent.begin(), recent.end(), current);
    if (it == recent.end()) recent.insert(recent.begin(), current);
    else std::rotate(recent.begin(), it, std::next(it));
}

void WorkbenchController::EditorVisits::visit(const std::string& id, bool cycling) {
    if (id != current) {
        if (!current.empty()) {
            if (back.size() == 256) back.pop_front();
            back.push_back(std::move(current));
            forward.clear();
        }
        current = id;
    }
    if (!cycling) promote();
}

void WorkbenchController::EditorVisits::forget(const std::string& id) {
    const auto remove = [&](auto& list) { list.erase(std::remove(list.begin(), list.end(), id), list.end()); };
    remove(recent);
    remove(back);
    remove(forward);
    if (current == id) current.clear();
}

bool WorkbenchController::EditorVisits::can_step(int direction) const {
    const auto& from = direction < 0 ? back : forward;
    return direction && std::any_of(from.rbegin(), from.rend(), [&](const auto& id) { return id != current; });
}

bool WorkbenchController::EditorVisits::step(int direction) {
    if (!can_step(direction)) return false;
    auto& from = direction < 0 ? back : forward;
    auto& to = direction < 0 ? forward : back;
    while (from.back() == current) from.pop_back();
    if (!current.empty()) to.push_back(std::move(current));
    current = std::move(from.back());
    from.pop_back();
    promote();
    return true;
}

void WorkbenchController::select_editor(bool request_keyboard) {
    const auto& active = editors_.active();
    visits_.visit(active);
    if (request_keyboard) request_focus(active);
    else if (!pending_focus_view_.empty() && pending_focus_view_ != active && editor_view(pending_focus_view_))
        request_focus({});
}

bool WorkbenchController::open_editor(std::string_view view) {
    const auto it = views_.find(view);
    if (it == views_.end() || it->second.descriptor.default_area != ViewArea::Editor || editor_detached(view))
        return false;
    if (!editors_.open(it->first)) return false;
    forget_closed_editor(it->first);
    select_editor(false);
    return true;
}

bool WorkbenchController::open_editor_beside(std::string_view view, std::string_view beside, SplitDirection direction) {
    const auto entry = views_.find(view), anchor = views_.find(beside);
    if (entry == views_.end() || anchor == views_.end() || entry == anchor ||
            entry->second.descriptor.default_area != ViewArea::Editor || editor_detached(view)) return false;
    const auto& id = entry->first;
    const auto target = editors_.location(anchor->first);
    if (!target || companion_owner(editors_, id)) return false;
    const auto source = editors_.location(id);
    editors_.open(anchor->first);
    if (!source) {
        const auto created = editors_.split_group(*target, direction);
        if (created == *target) return false;
        editors_.focus(created);
        editors_.open(id);
        forget_closed_editor(id);
    } else if (*source == *target) {
        if (!editors_.split_with_tab(id, *target, direction)) return false;
    } else {
        if (!editors_.move_group(*source, *target, direction)) return false;
        editors_.open(id);
    }
    select_editor();
    return true;
}

bool WorkbenchController::preview_editor(std::string_view view) {
    const auto it = views_.find(view);
    if (it == views_.end() || it->second.descriptor.default_area != ViewArea::Editor || editor_detached(view))
        return false;
    std::string replaced;
    const auto replaceable = [&](const std::string& id) {
        return editor_closable(id) && (!retained_editor_ || !retained_editor_(id).dirty);
    };
    if (!editors_.open_preview(it->first, &replaced, replaceable)) return false;
    forget_closed_editor(it->first);
    if (!replaced.empty()) {
        visits_.forget(replaced);
        finish_editor_close(replaced);
    }
    select_editor(false);
    return true;
}

bool WorkbenchController::navigate_editor(int direction) {
    if (!visits_.step(direction)) return false;
    editors_.open(visits_.current);
    request_focus(visits_.current);
    return true;
}

bool WorkbenchController::cycle_editor(int direction) {
    const auto& order = visits_.recent;
    if (!direction || order.size() < 2) return false;
    const auto current = std::find(order.begin(), order.end(), editors_.active());
    const auto next = direction < 0 ? (current == order.begin() ? std::prev(order.end()) : std::prev(current)) :
        (current == order.end() || std::next(current) == order.end() ? order.begin() : std::next(current));
    editors_.open(*next);
    visits_.visit(*next, true);
    request_focus(*next);
    return true;
}

std::string_view WorkbenchController::editor_title(std::string_view view) const {
    const auto it = views_.find(view);
    if (it == views_.end() || it->second.descriptor.default_area != ViewArea::Editor) return {};
    return it->second.descriptor.title;
}

bool WorkbenchController::can_duplicate_editor(std::string_view view) const {
    const auto it = views_.find(view);
    return it != views_.end() && it->second.descriptor.default_area == ViewArea::Editor &&
        it->second.descriptor.duplicate && editors_.location(it->first).has_value();
}

std::optional<std::string> WorkbenchController::copy_editor(std::string_view view, bool restoring) {
    if (!restoring && !can_duplicate_editor(view)) return {};
    const std::string source(view);
    const auto& origin = views_.find(view)->second;
    const auto duplicate = origin.descriptor.duplicate;
    const auto registration = origin.registration, before = next_registration_;
    // Register first, then place the copy exactly once. In particular an explicit split of a locked group must not
    // create a transient unlocked group and perturb the sizes of the other splits.
    struct Defer {
        bool& flag;
        bool previous;
        ~Defer() { flag = previous; }
    } defer{defer_editor_open_, std::exchange(defer_editor_open_, true)};
    auto copy = duplicate();
    if (!copy || *copy == source || !editor_view(*copy) || editor_detached(*copy)) return {};
    if (restoring && (views_.at(*copy).registration <= before || editors_.location(*copy))) return {};
    forget_closed_editor(*copy, restoring ? registration : 0);
    return copy;
}

bool WorkbenchController::duplicate_editor(std::string_view view) {
    const auto copy = copy_editor(view);
    if (!copy || !editors_.open_implicit(*copy)) return false;
    select_editor();
    return true;
}

std::optional<std::string> WorkbenchController::duplicate_editor_here(std::string_view view, bool preview) {
    const std::string id(view);
    const auto group = editors_.location(id);
    if (!group) return {};
    auto copy = copy_editor(id);
    if (!copy) return {};
    if (editors_.location(id) != group || editors_.location(*copy)) return {};
    editors_.focus(*group);
    if (preview) preview_editor(*copy);
    else {
        editors_.open(*copy);
        if (editors_.pinned(id)) editors_.set_pinned(*copy, true);
        editors_.reorder(*copy, id, true);
        select_editor(false);
    }
    return copy;
}

bool WorkbenchController::split_editor(std::string_view view, SplitDirection direction) {
    const std::string id(view);
    const auto source = editors_.location(id);
    if (!source) return false;
    if (editors_.group(*source).tabs.size() > 1) {
        if (!editors_.split_targets(id, *source, direction)) return false;
        select_editor();
        return true;
    }
    // EditorGroups holds a view once and cannot split a lone tab, so the view's copy moves out instead.
    const auto copy = copy_editor(id);
    if (!copy || editors_.location(id) != source) return false;
    if (const auto at = editors_.location(*copy); !at) {
        editors_.focus(*source);
        editors_.open(*copy);
    } else if (*at != *source) {
        editors_.move_tab(*copy, *source);
    }
    if (editors_.split_with_tab(*copy, *source, direction)) {
        select_editor();
        return true;
    }
    discard_editor_copy(*copy);
    return false;
}

bool WorkbenchController::split_editor_in_group(std::string_view view) {
    const std::string id(view);
    if (editors_.companion(id)) return false;
    const auto copy = copy_editor(id);
    if (!copy) return false;
    if (!editors_.split_in_group(id, *copy)) {
        if (!editors_.location(*copy)) finish_editor_close(*copy);
        return false;
    }
    editors_.open(id);
    select_editor();
    return true;
}

bool WorkbenchController::join_editor_in_group(std::string_view view) {
    const std::string id(view);
    const auto* second = editors_.companion(id);
    if (!second || !editor_closable(*second)) return false;
    const auto copy = *second;
    editors_.join_in_group(id);
    finish_editor_close(copy);
    request_focus(editors_.active());
    return true;
}

bool WorkbenchController::select_all_editors() {
    if (!editors_.select_all(editors_.focused())) return false;
    request_focus(editors_.active());
    pending_tab_focus_ = true;
    return true;
}

bool WorkbenchController::keep_editor(std::string_view view) {
    const auto it = views_.find(view);
    return it != views_.end() && editors_.keep_open(it->first);
}

bool WorkbenchController::set_editor_dirty(std::string_view view, bool dirty) {
    const auto it = views_.find(view);
    return it != views_.end() && editors_.set_dirty(it->first, dirty);
}

bool WorkbenchController::editor_closable(const std::string& id) const {
    const auto allowed = [this](const std::string& view) {
        const auto it = views_.find(view);
        if (it == views_.end()) return false;
        const auto& descriptor = it->second.descriptor;
        return descriptor.default_area == ViewArea::Editor && !descriptor.fixed_container &&
            (!descriptor.can_close || descriptor.can_close());
    };
    const auto* second = editors_.companion(id);
    return allowed(id) && (!second || allowed(*second));
}

bool WorkbenchController::close_targets(std::string_view view, EditorClose action, std::vector<CloseTarget>* targets) const {
    const auto it = views_.find(view);
    if (it == views_.end()) return false;
    const auto& anchor = it->first;
    const auto group = editors_.location(anchor);
    if (!group) return false;
    if (action == EditorClose::Selected && editors_.target_count(anchor) == 1) action = EditorClose::Tab;
    if (!targets && action == EditorClose::Tab) return editor_closable(anchor);
    const auto& tabs = editors_.group(*group).tabs;
    const auto first = action == EditorClose::ToRight ? editors_.first_on_right(*group, anchor) : 0;
    const auto end = action == EditorClose::Tab ? 1 : tabs.size();
    for (auto i = first; i < end; ++i) {
        const auto& id = action == EditorClose::Tab ? anchor : tabs[i];
        if (action == EditorClose::Selected && !editors_.targeted(anchor, id)) continue;
        if (action == EditorClose::Others && editors_.targeted(anchor, id)) continue;
        if ((action != EditorClose::Tab && editors_.pinned(id)) || !editor_closable(id)) continue;
        const auto document = retained_editor_ ? retained_editor_(id) : RetainedEditor{};
        const auto source = document.primary.empty() ? views_.end() : views_.find(document.primary);
        const bool retained = source != views_.end() && source->second.descriptor.default_area == ViewArea::Editor;
        const bool dirty = retained ? document.dirty : editors_.dirty(id);
        if (dirty && (action == EditorClose::Saved || (action != EditorClose::Tab && !retained))) continue;
        if (!targets) return true;
        auto& target = targets->emplace_back();
        const auto& entry = views_.at(id);
        target.view = {id, entry.registration};
        target.recoverable = !dirty || retained;
        if (const auto* second = editors_.companion(id)) target.companion = {*second, views_.at(*second).registration};
        if (retained && source->first != id && source->second.descriptor.duplicate && entry.descriptor.on_close)
            target.source = {source->first, source->second.registration};
    }
    return targets && !targets->empty();
}

bool WorkbenchController::can_close_editors(std::string_view view, EditorClose action) const {
    return close_targets(view, action, nullptr);
}

bool WorkbenchController::close_editor(std::string_view view) {
    return close_editors(view, EditorClose::Tab);
}

bool WorkbenchController::close_selected_editors(std::string_view view) {
    return close_editors(view, EditorClose::Selected);
}

bool WorkbenchController::discard_editor_copy(std::string_view view) {
    return apply_editor_close(view, EditorClose::Tab, false);
}

bool WorkbenchController::close_editors(std::string_view view, EditorClose action) {
    return apply_editor_close(view, action, true);
}

bool WorkbenchController::apply_editor_close(std::string_view view, EditorClose action, bool remember) {
    std::vector<CloseTarget> closing;
    if (!close_targets(view, action, &closing)) return false;

    // Resolve every target and registration before notifying the first host: a callback may replace any of them.
    const auto& anchor = views_.find(view)->first;
    const auto group = *editors_.location(anchor);
    const auto& tabs = editors_.group(group).tabs;
    auto next = closing.begin();
    bool closed_active = false;
    editors_.close_matching(group, 0, [&](const std::string& id, std::size_t position) {
        if (next == closing.end() || next->view.id != id) return false;
        closed_active |= id == editors_.active();
        auto& target = *next++;
        visits_.forget(id);
        if (!remember || !target.recoverable) return true;
        closed_.push_back({target.view, std::move(target.source), group, position,
            editors_.pinned(id), editors_.locked(group), {}});
        if (position == 0 && &id == &tabs.back() && editors_.grid().leaf_count() > 1) closed_.back().split = editors_.grid();
        return true;
    });
    const bool bulk = action != EditorClose::Tab && action != EditorClose::Selected;
    if (action == EditorClose::Others && editors_.target_count(anchor) == 1) editors_.open(anchor);
    else if (bulk) editors_.focus(group);
    for (const auto& target : closing) {
        finish_editor_close(target.view.id, target.view.registration);
        if (!target.companion.id.empty()) finish_editor_close(target.companion.id, target.companion.registration);
    }
    // Self-unregistering views without a live source must not evict recoverable tabs.
    while (closed_.size() > 20) closed_.pop_front();
    select_editor(bulk || (remember && closed_active));
    return true;
}

void WorkbenchController::finish_editor_close(const std::string& id, std::uint64_t registration) {
    if (tab_menu_ && tab_menu_->tab == id) tab_menu_->registration = 0;
    const auto in_use = [&] {
        return editors_.location(id) || editor_detached(id) || companion_owner(editors_, id);
    };
    auto it = views_.find(id);
    if (it == views_.end() || (registration && it->second.registration != registration) || in_use()) return;
    if (std::exchange(it->second.last_visible, false) && it->second.descriptor.on_visibility_changed) {
        registration = it->second.registration;
        const auto changed = it->second.descriptor.on_visibility_changed;
        changed(false);
        it = views_.find(id);
        if (it == views_.end() || it->second.registration != registration || in_use()) return;
    }
    if (const auto on_close = it->second.descriptor.on_close) {
        registration = it->second.registration;
        on_close();
        if (views_.count(id)) {
            for (auto& saved : closed_)
                if (saved.view.registration == registration) saved.source = {};
        }
    }
}

void WorkbenchController::set_retained_editor_provider(std::function<RetainedEditor(std::string_view)> provider) {
    clear_closed_editors();
    retained_editor_ = std::move(provider);
}

void WorkbenchController::clear_closed_editors() {
    closed_.clear();
    if (tab_menu_) tab_menu_->registration = 0;
}

void WorkbenchController::forget_closed_editor(std::string_view view, std::uint64_t restoring_source) {
    const auto it = std::find_if(closed_.begin(), closed_.end(), [&](const auto& saved) { return saved.view.id == view; });
    if (it == closed_.end()) return;
    // A live duplicator can allocate the first free ID instead of the one being restored. Another closed
    // copy of that same source remains recoverable, but no longer has any claim on the recycled ID.
    if (restoring_source && it->source.registration == restoring_source) it->view = {};
    else closed_.erase(it);
}

bool WorkbenchController::can_reopen(const ClosedEditor& saved) const {
    const auto& id = saved.view.id;
    const auto it = views_.find(id);
    if (it != views_.end()) return it->second.registration == saved.view.registration &&
        !editors_.location(id) && !editor_detached(id) && !companion_owner(editors_, id);
    if (saved.source.id.empty()) return false;
    const auto source = views_.find(saved.source.id);
    return source != views_.end() && source->second.registration == saved.source.registration &&
        !editor_detached(saved.source.id) && retained_editor_(source->first).primary == source->first;
}

bool WorkbenchController::can_reopen_closed_editor() const {
    return std::any_of(closed_.rbegin(), closed_.rend(), [&](const auto& saved) { return can_reopen(saved); });
}

bool WorkbenchController::reopen_closed_editor() {
    while (!closed_.empty() && !can_reopen(closed_.back())) closed_.pop_back();
    if (closed_.empty()) return false;
    auto saved = std::move(closed_.back());
    closed_.pop_back();
    auto& id = saved.view.id;
    if (!views_.count(id)) {
        auto copy = copy_editor(saved.source.id, true);
        if (!copy) return false;
        id = std::move(*copy);
    }
    if (!saved.split || (!editors_.active().empty() && editors_.reopen_group(saved.group, std::move(*saved.split))))
        editors_.focus(saved.group);
    const auto& tabs = editors_.group(editors_.focused()).tabs;
    if (tabs.empty() && saved.locked) editors_.set_locked(editors_.focused(), true);
    if (!editors_.open(id)) return false;
    if (saved.pinned) editors_.set_pinned(id, true);
    if (saved.position < tabs.size()) {
        const auto anchor = std::find_if(tabs.begin() + saved.position, tabs.end(),
            [&](const auto& tab) { return editors_.pinned(tab) == saved.pinned; });
        if (anchor != tabs.end() && *anchor != id) editors_.reorder(id, *anchor, false);
    }
    if (retained_editor_ && retained_editor_(id).dirty) editors_.set_dirty(id, true);
    select_editor();
    return true;
}

bool WorkbenchController::focus_editor_group(std::size_t group) {
    if (!editors_.focus(group)) return false;
    select_editor();
    return true;
}

std::optional<std::size_t> WorkbenchController::adjacent_editor_group(SplitDirection direction) const {
    return editors_.neighbor_group(direction, editor_area_, last_scale_);
}

bool WorkbenchController::move_editor(std::string_view view, int step, bool between_groups) {
    if (!step) return false;
    const std::string id(view);
    const auto source = editors_.location(id);
    if (!source) return false;
    if (between_groups) {
        const auto groups = editors_.active_groups();
        if (groups.size() < 2) return false;
        const auto at = std::find(groups.begin(), groups.end(), *source);
        const auto to = step < 0 ? (at == groups.begin() ? std::prev(groups.end()) : std::prev(at)) :
            (std::next(at) == groups.end() ? groups.begin() : std::next(at));
        if (!editors_.move_targets(id, *to)) return false;
    } else {
        if (!editors_.move_targets(id, *source, editors_.target_neighbor(id, step), step > 0)) return false;
        if (editors_.target_count(id) == 1) editors_.open(id);
    }
    select_editor();
    return true;
}

bool WorkbenchController::pin_editor(std::string_view view, bool pinned) {
    const auto it = views_.find(view);
    return it != views_.end() && editors_.pin_targets(it->first, pinned);
}

bool WorkbenchController::set_editor_locked(std::size_t group, bool locked) {
    return editors_.set_locked(group, locked);
}

bool WorkbenchController::set_editor_maximized(bool value) {
    return editors_.set_maximized(value);
}

bool WorkbenchController::editor_detached(std::string_view view) const {
    return detached_.find(view) != detached_.end() || std::any_of(detached_.begin(), detached_.end(),
        [&](const auto& entry) { return !entry.second.companion.empty() && entry.second.companion == view; });
}

bool WorkbenchController::detach_editor(std::string_view view) {
    const auto it = views_.find(view);
    if (it == views_.end()) return false;
    const auto& id = it->first;
    const auto group = editors_.location(id);
    if (!group) return false;
    const auto& tabs = editors_.group(*group).tabs;
    const auto position = static_cast<std::size_t>(std::find(tabs.begin(), tabs.end(), id) - tabs.begin());
    DetachedEditor saved{*group, position, editors_.pinned(id), editors_.locked(*group), editors_.maximized(), {},
        {}, editors_.dirty(id)};
    if (const auto* second = editors_.companion(id)) saved.companion = *second;
    if (tabs.size() == 1 && editors_.grid().leaf_count() > 1) saved.split = editors_.grid();
    detached_.emplace(id, std::move(saved));
    if (tab_menu_ && tab_menu_->tab == id) tab_menu_->registration = 0;
    editors_.close(id);
    visits_.forget(id);
    select_editor(false);
    return true;
}

bool WorkbenchController::dock_editor(std::string_view view) {
    const auto it = detached_.find(view);
    if (it == detached_.end()) return false;
    auto entry = detached_.extract(it);
    const auto& id = entry.key();
    auto& saved = entry.mapped();
    // A recycled group number is not the returning editor's group. Never replace its new occupant or
    // resurrect an empty split when the rest of the workspace has closed.
    const bool restore_split = saved.split && !editors_.active().empty();
    const bool restored = restore_split && editors_.reopen_group(saved.group, std::move(*saved.split));
    if (restore_split && !restored)
        editors_.focus(editors_.split_group(editors_.focused(), SplitDirection::Right));
    else editors_.focus(saved.group);
    const auto& tabs = editors_.group(editors_.focused()).tabs;
    if (tabs.empty() && saved.locked) editors_.set_locked(editors_.focused(), true);
    editors_.open(id);
    if (saved.pinned) editors_.set_pinned(id, true);
    if (saved.dirty) editors_.set_dirty(id, true);
    if (!saved.companion.empty() && editor_view(saved.companion)) editors_.split_in_group(id, saved.companion);
    if (saved.position < tabs.size() && tabs[saved.position] != id)
        editors_.reorder(id, tabs[saved.position], false);
    if (restored && saved.maximized) editors_.set_maximized(true);
    select_editor();
    return true;
}

} // namespace rmlui_visual
