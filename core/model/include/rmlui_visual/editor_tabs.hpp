#pragma once

#include <rmlui_visual/editor_groups.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/view_header.hpp>
#include <optional>
#include <tuple>

namespace rmlui_visual {

struct EditorTab {
    std::string id, title;
    bool selected, pinned, enabled;
    bool dirty = false;
    PinnedTabSizing pinned_sizing = PinnedTabSizing::Normal;
    unsigned row = 1;
    bool preview = false, marked = false;
    bool closable = true;
};

// The strip lists the tabs, their overflow and then the actions, which must be Command items. The workbench draws the
// actions as icon buttons at the strip's end and keeps them while tabs move into the overflow. A strip without tabs
// has no items. Close names each tab's close button: a sentence with a {name} field, or a word put before the title.
std::vector<ViewHeaderItem> editor_tab_header(const std::vector<EditorTab>& tabs,
    std::string_view more, std::string_view close, bool blocked, std::vector<ViewHeaderItem> actions = {});

struct EditorTabGesture {
    std::string mount, tab;
    // An empty anchor requests the tab's context menu (unless target_mount is set).
    std::string anchor;
    bool after = false;
    std::string target_mount;
    std::optional<SplitDirection> split_direction;
    // Arrow navigation selects the tab without transferring keyboard focus into its content.
    bool select_only = false;
    bool toggle = false, extend = false, keep_open = false;
    // Only an explicit release outside the native window can request a detach.
    std::optional<std::pair<float, float>> outside;
};

struct EditorWindowRequest {
    bool group = false, copy = false;
    std::optional<std::pair<float, float>> outside;
};

void append_editor_window_actions(std::vector<CommandContribution>& rows, bool allow_copy, bool allow_group);
std::optional<EditorWindowRequest> editor_window_action(std::string_view id);

// The rows' titles are in the selected language.
template<class Id, class CloseActions>
std::vector<CommandContribution> editor_tab_menu(const EditorGroups<Id>& groups, const Id& tab, CloseActions close_actions) {
    const auto source = groups.location(tab);
    if (!source) return {};
    const auto& src_group = groups.group(*source);
    const bool multi = groups.target_count(tab) > 1;
    const bool can_split = src_group.tabs.size() > groups.target_count(tab);
    const bool mixed = multi && std::any_of(src_group.tabs.begin(), src_group.tabs.end(), [&](const Id& candidate) {
        return groups.selected(candidate) && groups.pinned(candidate) != groups.pinned(tab);
    });
    std::optional<std::size_t> other_group;
    for (const auto idx : groups.active_groups()) {
        if (idx != *source) { other_group = idx; break; }
    }
    using Definition = std::tuple<std::string_view, std::string_view, bool>;
    const Definition choices[]{
        {"pin", multi ? message("Pin Selected Tabs") : message("Pin Tab"), mixed || !groups.pinned(tab)},
        {"unpin", multi ? message("Unpin Selected Tabs") : message("Unpin Tab"), mixed || groups.pinned(tab)},
        {"keep", message("Keep Open"), groups.preview(tab)},
        {"earlier", multi ? message("Move Selected Tabs Left") : message("Move Tab Left"), groups.target_neighbor(tab, -1) != Id{}},
        {"later", multi ? message("Move Selected Tabs Right") : message("Move Tab Right"), groups.target_neighbor(tab, 1) != Id{}},
        {"move", multi ? message("Move Selected Tabs to Other Group") : message("Move Tab to Other Group"), groups.can_move_to_other(tab)},
        {"split-right", message("Split Right"), can_split},
        {"split-down", message("Split Down"), can_split},
        {"focus", message("Focus Other Editor Group"), other_group.has_value()},
        {"select-all", message("Select All Tabs"), src_group.tabs.size() > groups.target_count(tab)},
    };
    std::vector<CommandContribution> rows;
    close_actions(rows, src_group, multi);
    for (const auto& [id, title, enabled] : choices)
        if (enabled) rows.push_back({id, localize(title), {}, {}, true});
    return rows;
}

// Hosts that manage their own document lifetimes get only the close actions handled by apply_editor_tab_action.
template<class Id>
std::vector<CommandContribution> editor_tab_menu(const EditorGroups<Id>& groups, const Id& tab) {
    return editor_tab_menu(groups, tab, [&](auto& rows, const auto& group, bool multi) {
        rows.push_back({"close", localize(multi ? message("Close Selected Tabs") : message("Close Tab")), {}, {}, true});
        if (std::any_of(group.tabs.begin(), group.tabs.end(), [&](const Id& id) {
                return !groups.targeted(tab, id) && !groups.pinned(id) && !groups.dirty(id);
            })) rows.push_back({"close-others", localize("Close Others"), {}, {}, true});
    });
}

template<class Id>
bool apply_editor_tab_action(EditorGroups<Id>& groups, const Id& tab, std::size_t group, std::string_view action) {
    if (groups.location(tab) != group) return false;
    if (action == "close") return groups.close_targets(tab);
    if (action == "close-others") return groups.close_others(tab);
    if (action == "pin" || action == "unpin") return groups.pin_targets(tab, action == "pin");
    if (action == "keep") return groups.keep_open(tab);
    if (action == "select-all") return groups.select_all(group);
    if (action == "move") return groups.move_to_other(tab);
    if (action == "split-right") return groups.split_targets(tab, group, SplitDirection::Right);
    if (action == "split-down") return groups.split_targets(tab, group, SplitDirection::Down);
    if (action == "focus") {
        for (const auto idx : groups.active_groups())
            if (idx != group) return groups.focus(idx);
        return false;
    }
    if (action != "earlier" && action != "later") return false;
    const bool later = action == "later";
    return groups.move_targets(tab, group, groups.target_neighbor(tab, later ? 1 : -1), later);
}

}
