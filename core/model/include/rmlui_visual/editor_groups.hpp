#pragma once

#include <rmlui_visual/grid.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <iterator>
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
        return index < groups_.size() && (index == focused_ || !group(index).tabs.empty());
    }
    bool pinned(const Id& id) const { return pinned_.count(id) != 0; }
    const std::set<Id>& pins() const { return pinned_; }
    const Grid& grid() const { return grid_; }
    bool is_canonical_two_column() const {
        if (groups_.size() != count || focused_ >= count) return false;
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
        focused_ = index;
        return true;
    }

    bool open(const Id& id) {
        if (id == Id{}) return false;
        if (const auto index = location(id)) focused_ = *index;
        else {
            groups_[focused_].tabs.push_back(id);
            ensure_leaf(focused_);
        }
        groups_[focused_].selected = id;
        return true;
    }

    bool open_background(const Id& id) {
        if (id == Id{} || location(id)) return false;
        auto& grp = groups_[focused_];
        grp.tabs.push_back(id);
        ensure_leaf(focused_);
        if (grp.selected == Id{}) grp.selected = id;
        return true;
    }

    bool close(const Id& id) {
        const auto index = location(id);
        if (!index) return false;
        pinned_.erase(id);
        erase(groups_[*index], id);
        if (groups_[*index].tabs.empty()) collapse_if_empty(*index);
        return true;
    }

    bool close_others(const Id& keep) {
        const auto index = location(keep);
        if (!index) return false;
        auto& grp = groups_[*index];
        std::vector<Id> next;
        for (const auto& id : grp.tabs) {
            if (id == keep || pinned(id)) next.push_back(id);
        }
        if (next.size() == grp.tabs.size()) return false;
        Id selected = keep;
        grp.tabs = std::move(next);
        grp.selected = std::move(selected);
        return true;
    }

    bool close_to_right(const Id& from) {
        const auto index = location(from);
        if (!index) return false;
        auto& grp = groups_[*index];
        const auto at = find(grp, from);
        if (at == grp.tabs.end() || std::next(at) == grp.tabs.end()) return false;
        std::vector<Id> next(grp.tabs.begin(), std::next(at));
        bool selected_kept = std::find(next.begin(), next.end(), grp.selected) != next.end();
        for (auto it = std::next(at); it != grp.tabs.end(); ++it) {
            if (pinned(*it)) {
                next.push_back(*it);
                if (*it == grp.selected) selected_kept = true;
            }
        }
        if (next.size() == grp.tabs.size()) return false;
        Id selected = selected_kept ? grp.selected : from;
        grp.tabs = std::move(next);
        grp.selected = std::move(selected);
        return true;
    }

    bool set_pinned(const Id& id, bool enabled) {
        const auto index = location(id);
        if (!index || pinned(id) == enabled) return false;
        auto& grp = groups_[*index];
        const auto tab = find(grp, id);
        Id moving = *tab;
        grp.tabs.erase(tab);
        if (enabled) pinned_.insert(moving);
        else pinned_.erase(moving);
        grp.tabs.insert(end_of_pins(grp), std::move(moving));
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
        if (at < before) std::rotate(at, std::next(at), before);
        else std::rotate(before, at, std::next(at));
        return true;
    }

    bool can_move_to_other(const Id& id) const {
        const auto index = location(id);
        if (!index) return false;
        if (groups_[*index].tabs.size() > 1) return true;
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
        return move_tab(id, target);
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
        if (moving != Id{}) {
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
        erase(groups_[*source], moving);
        groups_[created].tabs.push_back(moving);
        groups_[created].selected = std::move(moving);
        if (groups_[*source].tabs.empty()) collapse_if_empty(*source);
        focused_ = created;
        return true;
    }

    std::vector<std::pair<std::size_t, Rect>> layout_groups(Rect editor_rect, float scale,
            std::vector<SashDescriptor>* sashes = nullptr) const {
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
        return grid_.resize_sash(sash_id, delta, editor_rect, scale);
    }

    bool reset_sash(std::string_view sash_id) {
        return grid_.reset_sash(sash_id);
    }

    bool focus_direction(SplitDirection dir, Rect editor_rect, float scale) {
        const auto target = grid_.neighbor(std::to_string(focused_), dir, editor_rect, scale);
        const auto idx = parse_group_index(target);
        return idx && focus(*idx);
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
        return true;
    }

private:
    std::vector<Group> groups_{count};
    std::size_t focused_ = 0;
    std::set<Id> pinned_;
    Grid grid_{"0"};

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
        if (grid_.leaf_count() > 1 && grid_.remove(std::to_string(index)) && focused_ == index) {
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
