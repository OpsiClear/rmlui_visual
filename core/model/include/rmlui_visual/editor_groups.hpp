#pragma once

#include <rmlui_visual/grid.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// N-way split editor groups backed by Grid. A document has one tab across the workbench.
// Documents and their editor state belong to the host and use its stable IDs.
template<class Id>
class EditorGroups {
public:
    static constexpr std::size_t count = 2;
    struct Group {
        std::vector<Id> tabs;
        Id selected{};
    };
    using Groups = std::array<Group, count>;

    const Group& group(std::size_t index) const { return groups_.at(index); }
    std::size_t group_count() const { return groups_.size(); }
    std::size_t focused() const { return focused_; }
    const Id& active() const { return groups_[focused_].selected; }
    bool visible(std::size_t index) const {
        return index < groups_.size() && grid_.contains(std::to_string(index));
    }
    bool pinned(const Id& id) const { return pinned_.count(id) != 0; }
    const std::set<Id>& pins() const { return pinned_; }
    const Grid& grid() const { return grid_; }
    std::uint64_t decoration_revision() const { return decoration_revision_; }
    bool locked(std::size_t index) const { return locked_.count(index) != 0; }
    bool set_locked(std::size_t index, bool value) {
        if (!visible(index) || value == locked(index)) return false;
        if (value) locked_.insert(index);
        else locked_.erase(index);
        ++decoration_revision_;
        return true;
    }

    // Maximizing changes presentation, never the split tree or its weights.
    bool maximized() const { return maximized_; }
    bool set_maximized(bool value) {
        if (value == maximized_ || (value && grid_.leaf_count() < 2)) return false;
        maximized_ = value;
        ++decoration_revision_;
        return true;
    }

    bool is_canonical_two_column() const {
        if (maximized_ || groups_.size() != count || focused_ >= count) return false;
        const bool left = !groups_[0].tabs.empty(), right = !groups_[1].tabs.empty();
        // The compact session format can only replay exactly equal columns.
        if (left && right) return grid_.is_equal_horizontal_pair("0", "1", 0.f);
        return grid_.is_single_leaf(!left && right ? "1" : "0");
    }

    std::vector<std::size_t> active_groups() const {
        std::vector<std::size_t> out;
        for (const auto& leaf : grid_.leaves()) {
            if (const auto index = parse_group_index(leaf); index && *index < groups_.size())
                out.push_back(*index);
        }
        return out;
    }

    std::optional<std::size_t> location(const Id& id) const {
        for (std::size_t index = 0; index < groups_.size(); ++index)
            if (find(group(index), id) != group(index).tabs.end()) return index;
        return {};
    }

    bool focus(std::size_t index) {
        if (index >= groups_.size() || !visible(index)) return false;
        if (index != focused_) clear_selection();
        focused_ = index;
        return true;
    }

    // Only the focused group has a range. Its primary tab remains the editor shown in the body.
    bool selected(const Id& id) const { return (id != Id{} && id == active()) || selection_.count(id) != 0; }
    std::size_t target_count(const Id& id) const { return selection_.count(id) ? selection_.size() : 1; }
    std::vector<Id> targets(const Id& id) const {
        if (!selection_.count(id)) return location(id) ? std::vector<Id>{id} : std::vector<Id>{};
        std::vector<Id> result;
        result.reserve(selection_.size());
        for (const auto& tab : group(focused_).tabs)
            if (selection_.count(tab)) result.push_back(tab);
        return result;
    }

    bool select_tab(const Id& id, bool toggle, bool extend) {
        const auto index = location(id);
        if (!index) return false;
        if (!toggle && !extend) return open(id);
        focus(*index);
        auto& grp = groups_[focused_];
        if (selection_.empty()) {
            selection_.insert(grp.selected);
            anchor_ = grp.selected;
        }
        if (extend) {
            auto first = find(grp, anchor_), last = find(grp, id);
            if (first > last) std::swap(first, last);
            if (!toggle) selection_.clear();
            selection_.insert(first, std::next(last));
            grp.selected = id;
        } else if (!selection_.count(id)) {
            selection_.insert(id);
            grp.selected = anchor_ = id;
        } else if (selection_.size() > 1) {
            selection_.erase(id);
            if (grp.selected == id) {
                const auto at = find(grp, id);
                const auto chosen = [&](const Id& tab) { return selection_.count(tab) != 0; };
                const auto right = std::find_if(at, grp.tabs.end(), chosen);
                grp.selected = right == grp.tabs.end() ?
                    *std::find_if(std::make_reverse_iterator(at), grp.tabs.rend(), chosen) : *right;
            }
            anchor_ = grp.selected;
        }
        if (selection_.size() == 1) selection_.clear();
        ++decoration_revision_;
        return true;
    }

    bool select_all(std::size_t index) {
        if (!visible(index) || group(index).tabs.size() < 2) return false;
        focus(index);
        const auto& grp = group(index);
        selection_.insert(grp.tabs.begin(), grp.tabs.end());
        anchor_ = grp.selected;
        ++decoration_revision_;
        return true;
    }

    bool preview(const Id& id) const { return previews_.count(id) != 0; }
    bool dirty(const Id& id) const { return dirty_.count(id) != 0; }
    bool keep_open(const Id& id) {
        if (!previews_.erase(id)) return false;
        ++decoration_revision_;
        return true;
    }
    bool set_dirty(const Id& id, bool value) {
        if (value == dirty(id) || !location(id)) return false;
        if (value) {
            keep_open(id);
            dirty_.insert(id);
        } else dirty_.erase(id);
        ++decoration_revision_;
        return true;
    }

    // A preview can replace only a clean preview in the receiving group, never a permanent tab.
    bool open_preview(const Id& id, Id* replaced = nullptr) {
        return open_preview(id, replaced, [](const Id&) { return true; });
    }

    template<class CanReplace>
    bool open_preview(const Id& id, Id* replaced, CanReplace can_replace) {
        if (id == Id{} || owned_companion(id)) return false;
        if (location(id)) return open(id);
        clear_selection();
        focused_ = implicit_target();
        auto& grp = groups_[focused_];
        const auto at = std::find_if(grp.tabs.begin(), grp.tabs.end(), [&](const Id& tab) { return preview(tab); });
        if (at == grp.tabs.end() || !can_replace(*at)) {
            if (at != grp.tabs.end()) keep_open(*at);
            grp.tabs.push_back(id);
        } else {
            if (replaced) *replaced = *at;
            previews_.erase(*at);
            *at = id;
        }
        previews_.insert(id);
        grp.selected = id;
        ++decoration_revision_;
        return true;
    }

    // A second view shares the tab; hosts with independent cameras can use the same document ID twice.
    const Id* companion(const Id& id) const {
        const auto it = companions_.find(id);
        return it == companions_.end() ? nullptr : &it->second;
    }
    const auto& companions() const { return companions_; }
    bool split_in_group(const Id& first, const Id& second) {
        if (!location(first) || second == Id{} || (first != second && location(second)) || companion(first)) return false;
        for (const auto& pair : companions_) if (pair.second == second) return false;
        keep_open(first);
        companions_.emplace(first, second);
        ++decoration_revision_;
        return true;
    }
    bool join_in_group(const Id& id) {
        if (!companions_.erase(id)) return false;
        ++decoration_revision_;
        return true;
    }

    // Explicit open() and moves can target a locked group. Only new, untargeted opens are redirected.
    bool open(const Id& id) { return open_tab(id, false); }
    bool open_implicit(const Id& id) { return open_tab(id, true); }

    bool open_background(const Id& id) {
        if (id == Id{} || location(id) || owned_companion(id)) return false;
        const auto target = implicit_target();
        auto& grp = groups_[target];
        grp.tabs.push_back(id);
        ensure_leaf(target);
        if (grp.selected == Id{}) grp.selected = id;
        return true;
    }

    bool close(const Id& id) {
        const auto index = location(id);
        if (!index) return false;
        forget_tab(id);
        erase(groups_[*index], id);
        if (groups_[*index].tabs.empty()) collapse_if_empty(*index);
        return true;
    }

    bool targeted(const Id& from, const Id& tab) const {
        return tab == from || (selection_.count(from) && selection_.count(tab));
    }

    std::size_t first_on_right(std::size_t index, const Id& from) const {
        const auto& tabs = group(index).tabs;
        const auto last = std::find_if(tabs.rbegin(), tabs.rend(), [&](const Id& tab) { return targeted(from, tab); });
        return last == tabs.rend() ? tabs.size() : static_cast<std::size_t>(last.base() - tabs.begin());
    }

    // The predicate sees the original selection and the number of surviving tabs to the left. Hosts can
    // therefore restore a batch in reverse order without snapshots of the group or the documents.
    template<class Remove>
    bool close_matching(std::size_t index, std::size_t first, Remove remove) {
        if (index >= groups_.size()) return false;
        auto& grp = groups_[index];
        if (first >= grp.tabs.size()) return false;
        auto kept = first;
        bool clear = false;
        std::optional<std::size_t> next;
        for (auto i = first; i < grp.tabs.size(); ++i) {
            auto& id = grp.tabs[i];
            if (remove(id, kept)) {
                if (id == grp.selected) next = kept;
                clear |= selection_.count(id) != 0;
                forget_decorations(id);
            } else {
                if (kept != i) grp.tabs[kept] = std::move(id);
                ++kept;
            }
        }
        if (kept == grp.tabs.size()) return false;
        grp.tabs.erase(grp.tabs.begin() + kept, grp.tabs.end());
        if (clear) clear_selection();
        if (grp.tabs.empty()) {
            grp.selected = {};
            collapse_if_empty(index);
        } else if (next) grp.selected = grp.tabs[std::min(*next, kept - 1)];
        return true;
    }

    bool close_others(const Id& keep) {
        const auto index = location(keep);
        if (!index) return false;
        Id selected = keep;
        if (!close_matching(*index, 0, [&](const Id& id, std::size_t) {
                return !targeted(selected, id) && !pinned(id) && !dirty(id);
            })) return false;
        if (*index == focused_ && !selection_.count(selected)) clear_selection();
        groups_[*index].selected = std::move(selected);
        return true;
    }

    bool close_to_right(const Id& from) {
        const auto index = location(from);
        return index && close_matching(*index, first_on_right(*index, from),
            [&](const Id& id, std::size_t) { return !pinned(id) && !dirty(id); });
    }

    bool set_pinned(const Id& id, bool enabled) {
        const auto index = location(id);
        if (!index || pinned(id) == enabled) return false;
        auto& grp = groups_[*index];
        const auto tab = find(grp, id);
        Id moving = *tab;
        grp.tabs.erase(tab);
        if (enabled) {
            keep_open(moving);
            pinned_.insert(moving);
        }
        else pinned_.erase(moving);
        grp.tabs.insert(end_of_pins(grp), std::move(moving));
        ++decoration_revision_;
        return true;
    }

    Id neighbor(const Id& id, int direction) const {
        const auto index = location(id);
        if (!index || !direction) return {};
        const auto& grp = groups_[*index];
        const auto at = find(grp, id);
        if (direction < 0 ? at == grp.tabs.begin() : std::next(at) == grp.tabs.end()) return {};
        const auto& other = *std::next(at, direction < 0 ? -1 : 1);
        return pinned(other) == pinned(id) ? other : Id{};
    }

    bool reorder(const Id& id, const Id& anchor, bool after) {
        const auto index = location(id);
        if (!index || location(anchor) != index || id == anchor || pinned(id) != pinned(anchor)) return false;
        auto& grp = groups_[*index];
        const auto at = find(grp, id);
        const auto before = std::next(find(grp, anchor), after ? 1 : 0);
        if (at == before || std::next(at) == before) return false;
        keep_open(id);
        if (at < before) std::rotate(at, std::next(at), before);
        else std::rotate(before, at, std::next(at));
        return true;
    }

    bool close_targets(const Id& id) {
        if (!selection_.count(id)) return close(id);
        for (const auto& tab : targets(id)) close(tab);
        return true;
    }

    bool pin_targets(const Id& id, bool enabled) {
        if (!selection_.count(id)) return set_pinned(id, enabled);
        bool changed = false;
        for (const auto& tab : selection_) {
            if (enabled) {
                keep_open(tab);
                changed |= pinned_.insert(tab).second;
            } else changed |= pinned_.erase(tab) != 0;
        }
        if (changed) {
            auto& tabs = groups_[focused_].tabs;
            std::stable_partition(tabs.begin(), tabs.end(), [&](const Id& tab) { return pinned(tab); });
            ++decoration_revision_;
        }
        return changed;
    }

    Id target_neighbor(const Id& id, int direction) const {
        if (!selection_.count(id)) return neighbor(id, direction);
        const auto& tabs = group(focused_).tabs;
        if (!direction || std::any_of(selection_.begin(), selection_.end(),
                [&](const Id& tab) { return pinned(tab) != pinned(id); })) return {};
        const auto marked = [&](const Id& tab) { return selection_.count(tab) != 0; };
        return direction < 0 ? neighbor(*std::find_if(tabs.begin(), tabs.end(), marked), -1) :
            neighbor(*std::find_if(tabs.rbegin(), tabs.rend(), marked), 1);
    }

    bool move_targets(const Id& id, std::size_t target, const Id& anchor = {}, bool after = false) {
        if (!selection_.count(id)) return move_tab(id, target, anchor, after);
        if (target >= groups_.size() || (anchor != Id{} && location(anchor) != target)) return false;
        if (target == focused_) {
            if (anchor == Id{} || selection_.count(anchor) || std::any_of(selection_.begin(), selection_.end(),
                    [&](const Id& tab) { return pinned(tab) != pinned(anchor); })) return false;
        } else if (!visible(target) && group(focused_).tabs.size() == selection_.size()) return false;
        auto moving = targets(id);
        Id primary = active(), before = anchor;
        if (after && before != Id{}) {
            // Reverse only the tabs inserted after a fixed anchor. The other pin class appends in source order.
            const auto pivot = std::partition_point(moving.begin(), moving.end(), [&](const Id& tab) { return pinned(tab); });
            if (pinned(before)) std::reverse(moving.begin(), pivot);
            else std::reverse(pivot, moving.end());
        }
        bool changed = false;
        for (const auto& tab : moving) changed |= move_tab(tab, target, before, after);
        if (changed) {
            groups_[target].selected = primary;
            selection_.insert(moving.begin(), moving.end());
            anchor_ = std::move(primary);
        }
        return changed;
    }

    bool split_targets(const Id& id, std::size_t target, SplitDirection dir) {
        if (!selection_.count(id)) return split_with_tab(id, target, dir);
        if (!visible(target) || (target == focused_ && selection_.size() == group(target).tabs.size())) return false;
        const Id moving = id;
        const auto created = split_group(target, dir);
        return created != target && move_targets(moving, created);
    }

    bool can_move_to_other(const Id& id) const {
        const auto index = location(id);
        if (!index) return false;
        if (groups_[*index].tabs.size() > target_count(id)) return true;
        for (std::size_t i = 0; i < groups_.size(); ++i)
            if (i != *index && !groups_[i].tabs.empty()) return true;
        return false;
    }

    bool move_to_other(const Id& id) {
        const auto source = location(id);
        if (!source || !can_move_to_other(id)) return false;
        std::size_t target = *source == 0 ? 1 : 0;
        const auto active_list = active_groups();
        if (active_list.size() > 1) {
            for (const auto idx : active_list)
                if (idx != *source) { target = idx; break; }
        }
        return move_targets(id, target);
    }

    std::size_t split_group(std::size_t source, SplitDirection dir, const Id& move_tab_id = {}) {
        if (source >= groups_.size() || !grid_.contains(std::to_string(source))) return source;
        if (move_tab_id != Id{} && (location(move_tab_id) != source || groups_[source].tabs.size() < 2))
            return source;
        Id moving = move_tab_id;
        std::size_t target = groups_.size();
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            if (i != source && groups_[i].tabs.empty() && !grid_.contains(std::to_string(i))) {
                target = i;
                break;
            }
        }
        if (target == groups_.size()) groups_.emplace_back();
        if (!grid_.split(std::to_string(source), dir, std::to_string(target))) return source;
        set_maximized(false);
        if (moving != Id{}) {
            clear_selection();
            keep_open(moving);
            erase(groups_[source], moving);
            groups_[target].tabs.push_back(moving);
            groups_[target].selected = std::move(moving);
            focused_ = target;
        }
        return target;
    }

    bool move_tab(const Id& id, std::size_t target_group, const Id& anchor = Id{}, bool after = false) {
        const auto source = location(id);
        if (!source || target_group >= groups_.size()) return false;
        if (*source == target_group) {
            if (anchor == Id{}) return false;
            return reorder(id, anchor, after);
        }
        if (groups_[*source].tabs.size() == 1 && !visible(target_group) && groups_[target_group].tabs.empty())
            return false;
        Id moving = id;
        clear_selection();
        keep_open(moving);
        erase(groups_[*source], moving);
        ensure_leaf(target_group, *source);
        auto& destination = groups_[target_group];
        auto insert_at = pinned(moving) ? end_of_pins(destination) : destination.tabs.end();
        if (anchor != Id{}) {
            const auto pos = find(destination, anchor);
            if (pos != destination.tabs.end() && pinned(*pos) == pinned(moving))
                insert_at = std::next(pos, after ? 1 : 0);
        }
        destination.tabs.insert(insert_at, moving);
        destination.selected = std::move(moving);
        if (groups_[*source].tabs.empty()) collapse_if_empty(*source);
        focused_ = target_group;
        return true;
    }

    bool split_with_tab(const Id& id, std::size_t target_group, SplitDirection dir) {
        const auto source = location(id);
        if (!source || target_group >= groups_.size() || !grid_.contains(std::to_string(target_group))) return false;
        if (*source == target_group && groups_[*source].tabs.size() < 2) return false;
        Id moving = id;
        std::size_t created = groups_.size();
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            if (i != target_group && i != *source && groups_[i].tabs.empty() && !grid_.contains(std::to_string(i))) {
                created = i;
                break;
            }
        }
        if (created == groups_.size()) groups_.emplace_back();
        if (!grid_.split(std::to_string(target_group), dir, std::to_string(created))) return false;
        set_maximized(false);
        clear_selection();
        keep_open(moving);
        erase(groups_[*source], moving);
        groups_[created].tabs.push_back(moving);
        groups_[created].selected = std::move(moving);
        if (groups_[*source].tabs.empty()) collapse_if_empty(*source);
        focused_ = created;
        return true;
    }

    std::vector<std::pair<std::size_t, Rect>> layout_groups(Rect editor_rect, float scale,
            std::vector<SashDescriptor>* sashes = nullptr) const {
        if (maximized_) {
            if (sashes) sashes->clear();
            if (editor_rect.width <= 0 || editor_rect.height <= 0 || scale <= 0) return {};
            return {{focused_, editor_rect}};
        }
        const auto leaves = grid_.layout(editor_rect, scale, sashes, "editor-grid");
        std::vector<std::pair<std::size_t, Rect>> out;
        out.reserve(leaves.size());
        for (const auto& leaf : leaves) {
            if (const auto idx = parse_group_index(leaf.id); idx && *idx < groups_.size())
                out.emplace_back(*idx, leaf.bounds);
        }
        return out;
    }

    bool resize_sash(std::string_view sash_id, float delta, Rect editor_rect, float scale) {
        if (maximized_ || !grid_.resize_sash(sash_id, delta, editor_rect, scale)) return false;
        ++decoration_revision_;
        return true;
    }

    bool reset_sash(std::string_view sash_id) {
        if (maximized_ || !grid_.reset_sash(sash_id)) return false;
        ++decoration_revision_;
        return true;
    }

    void reset_sizes() {
        grid_.reset_sizes();
        ++decoration_revision_;
    }

    bool restore_sizes(const Grid& saved) {
        if (!grid_.restore_sizes(saved)) return false;
        ++decoration_revision_;
        return true;
    }

    // Restore a leaf removed while its only tab was floating, without undoing intervening layout changes.
    bool reopen_group(std::size_t index, Grid saved) {
        if (index > groups_.size() || !grid_.reopen_leaf(std::to_string(index), std::move(saved))) return false;
        if (index == groups_.size()) groups_.emplace_back();
        return true;
    }

    std::optional<std::size_t> neighbor_group(SplitDirection dir, Rect editor_rect, float scale) const {
        return parse_group_index(grid_.neighbor(std::to_string(focused_), dir, editor_rect, scale));
    }

    bool focus_direction(SplitDirection dir, Rect editor_rect, float scale) {
        const auto idx = neighbor_group(dir, editor_rect, scale);
        return idx && focus(*idx);
    }

    // A host restoring same-document views can supply the transient state separately from the portable Grid.
    bool restore_decorations(const std::set<Id>& previews, const std::set<Id>& selected_tabs,
            const std::set<Id>& split) {
        std::set<std::size_t> used;
        for (const auto& id : previews) {
            const auto index = location(id);
            if (!index || pinned(id) || dirty(id) || split.count(id) || !used.insert(*index).second) return false;
        }
        for (const auto& id : selected_tabs) if (location(id) != focused_) return false;
        for (const auto& id : split) if (!location(id)) return false;
        previews_ = previews;
        selection_ = selected_tabs;
        if (!selection_.empty()) {
            selection_.insert(active());
            if (selection_.size() == 1) selection_.clear();
            anchor_ = active();
        }
        companions_.clear();
        for (const auto& id : split) companions_.emplace(id, id);
        ++decoration_revision_;
        return true;
    }

    // Verify the whole snapshot before changing the visible groups.
    bool restore(Groups groups, std::size_t focused, std::set<Id> pins = {}) {
        if (focused >= count || (groups[focused].tabs.empty() && !groups[1 - focused].tabs.empty())) return false;
        Grid next_grid(groups[0].tabs.empty() && !groups[1].tabs.empty() ? "1" : "0");
        if (!groups[0].tabs.empty() && !groups[1].tabs.empty())
            next_grid.split("0", SplitDirection::Right, "1");
        std::vector<Group> all{groups[0], groups[1]};
        return restore_grid(std::move(all), focused, std::move(pins), next_grid.serialize());
    }

    bool restore_grid(std::vector<Group> groups, std::size_t focused, std::set<Id> pins, std::string_view grid_serialized) {
        if (groups.size() < count) groups.resize(count);
        Grid next_grid;
        if (!next_grid.restore(grid_serialized)) return false;
        if (focused >= groups.size() || !next_grid.contains(std::to_string(focused))) return false;
        std::set<Id> seen;
        for (std::size_t idx = 0; idx < groups.size(); ++idx) {
            const auto& grp = groups[idx];
            if (grp.tabs.empty() ? grp.selected != Id{} : find(grp, grp.selected) == grp.tabs.end()) return false;
            bool unpinned = false;
            for (const auto& id : grp.tabs) {
                if (id == Id{} || !seen.insert(id).second) return false;
                if (!pins.count(id)) unpinned = true;
                else if (unpinned) return false;
            }
            if (!grp.tabs.empty() && !next_grid.contains(std::to_string(idx))) return false;
        }
        if (!std::includes(seen.begin(), seen.end(), pins.begin(), pins.end())) return false;
        for (const auto& leaf : next_grid.leaves()) {
            const auto idx = parse_group_index(leaf);
            if (!idx || *idx >= groups.size() || leaf != std::to_string(*idx)) return false;
        }
        while (groups.size() > count && groups.back().tabs.empty() &&
               !next_grid.contains(std::to_string(groups.size() - 1))) {
            groups.pop_back();
        }
        groups_ = std::move(groups);
        pinned_ = std::move(pins);
        focused_ = focused;
        grid_ = std::move(next_grid);
        locked_.clear();
        clear_selection();
        previews_.clear();
        dirty_.clear();
        companions_.clear();
        maximized_ = false;
        ++decoration_revision_;
        return true;
    }

private:
    std::vector<Group> groups_{count};
    std::size_t focused_ = 0;
    std::set<Id> pinned_, previews_, dirty_, selection_;
    std::map<Id, Id> companions_;
    Id anchor_{};
    Grid grid_{"0"};
    std::set<std::size_t> locked_;
    bool maximized_ = false;
    std::uint64_t decoration_revision_ = 0;

    void clear_selection() {
        if (selection_.empty()) return;
        selection_.clear();
        ++decoration_revision_;
    }

    void forget_decorations(const Id& id) {
        pinned_.erase(id);
        previews_.erase(id);
        dirty_.erase(id);
        companions_.erase(id);
    }

    void forget_tab(const Id& id) {
        forget_decorations(id);
        if (selection_.count(id)) clear_selection();
    }

    bool owned_companion(const Id& id) const {
        return std::any_of(companions_.begin(), companions_.end(), [&](const auto& pair) {
            return pair.first != pair.second && pair.second == id;
        });
    }

    bool open_tab(const Id& id, bool implicit) {
        if (id == Id{} || owned_companion(id)) return false;
        clear_selection();
        if (const auto index = location(id)) focused_ = *index;
        else {
            if (implicit) focused_ = implicit_target();
            groups_[focused_].tabs.push_back(id);
            ensure_leaf(focused_);
        }
        groups_[focused_].selected = id;
        return true;
    }

    std::size_t implicit_target() {
        if (!locked(focused_)) return focused_;
        for (const auto index : active_groups()) if (!locked(index)) return index;
        return split_group(focused_, SplitDirection::Right);
    }

    static std::optional<std::size_t> parse_group_index(std::string_view text) {
        if (text.empty()) return std::nullopt;
        std::size_t value = 0;
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (ec != std::errc{} || ptr != text.data() + text.size()) return std::nullopt;
        return value;
    }

    void ensure_leaf(std::size_t index, std::size_t split_from = 0) {
        const auto name = std::to_string(index);
        if (grid_.contains(name)) return;
        const auto anchor = grid_.contains(std::to_string(split_from)) ? std::to_string(split_from) : grid_.leaves().front();
        grid_.split(anchor, SplitDirection::Right, name);
    }

    void collapse_if_empty(std::size_t index) {
        set_locked(index, false);
        const bool removed = grid_.leaf_count() > 1 && grid_.remove(std::to_string(index));
        if (removed && grid_.leaf_count() == 1) set_maximized(false);
        if (removed && focused_ == index) {
            bool updated = false;
            for (const auto idx : active_groups()) {
                if (!groups_[idx].tabs.empty()) {
                    focused_ = idx;
                    updated = true;
                    break;
                }
            }
            if (!updated) focused_ = active_groups().front();
        }
        while (groups_.size() > count && groups_.back().tabs.empty() &&
               !grid_.contains(std::to_string(groups_.size() - 1))) {
            groups_.pop_back();
        }
    }

    template<class GroupType>
    static auto find(GroupType& group, const Id& id) {
        return std::find(group.tabs.begin(), group.tabs.end(), id);
    }

    auto end_of_pins(Group& group) const {
        return std::find_if(group.tabs.begin(), group.tabs.end(), [&](const auto& id) { return !pinned(id); });
    }

    static void erase(Group& group, const Id& id) {
        const bool selected = group.selected == id;
        auto next = group.tabs.erase(find(group, id));
        if (!selected) return;
        if (group.tabs.empty()) group.selected = {};
        else group.selected = next == group.tabs.end() ? group.tabs.back() : *next;
    }
};

}
