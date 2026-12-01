#pragma once

#include <rmlui_visual/editor_groups.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/view_header.hpp>
#include <optional>
#include <tuple>

namespace rmlui_visual {

struct EditorTab {
    std::string id, title;
    bool selected, pinned, enabled;
    bool dirty = false;
};

// The strip lists the tabs, their overflow and then the actions, which must be Command items. The workbench draws the
// actions as icon buttons at the strip's end and keeps them while tabs move into the overflow. A strip without tabs
// has no items.
std::vector<ViewHeaderItem> editor_tab_header(const std::vector<EditorTab>& tabs,
    std::string_view more, std::string_view close, bool blocked, std::vector<ViewHeaderItem> actions = {});

struct EditorTabGesture {
    std::string mount, tab;
    // An empty anchor requests the tab's context menu (unless target_mount is set).
    std::string anchor;
    bool after = false;
    std::string target_mount;
    std::optional<SplitDirection> split_direction;
};

template<class Id>
std::vector<CommandContribution> editor_tab_menu(const EditorGroups<Id>& groups, const Id& tab) {
    const auto source = groups.location(tab);
    if (!source) return {};
    const auto& src_group = groups.group(*source);
    const bool has_unpinned_others = std::any_of(src_group.tabs.begin(), src_group.tabs.end(),
        [&](const Id& candidate) { return candidate != tab && !groups.pinned(candidate); });
    const bool can_split = src_group.tabs.size() > 1;
    std::optional<std::size_t> other_group;
    for (const auto idx : groups.active_groups()) {
        if (idx != *source) { other_group = idx; break; }
    }
    using Definition = std::tuple<std::string_view, std::string_view, bool>;
    const Definition choices[]{
        {"close", "Close Tab", true},
        {"close-others", "Close Others", has_unpinned_others},
        {"pin", "Pin Tab", !groups.pinned(tab)},
        {"unpin", "Unpin Tab", groups.pinned(tab)},
        {"earlier", "Move Tab Left", groups.neighbor(tab, -1) != Id{}},
        {"later", "Move Tab Right", groups.neighbor(tab, 1) != Id{}},
        {"move", "Move Tab to Other Group", groups.can_move_to_other(tab)},
        {"split-right", "Split Right", can_split},
        {"split-down", "Split Down", can_split},
        {"focus", "Focus Other Editor Group", other_group.has_value()},
    };
    std::vector<CommandContribution> rows;
    for (const auto& [id, title, enabled] : choices)
        if (enabled) rows.push_back({id, title, {}, {}, true, {}, {}, {}});
    return rows;
}

template<class Id>
bool apply_editor_tab_action(EditorGroups<Id>& groups, const Id& tab, std::size_t group, std::string_view action) {
    if (groups.location(tab) != group) return false;
    if (action == "close") return groups.close(tab);
    if (action == "close-others") return groups.close_others(tab);
    if (action == "pin" || action == "unpin") return groups.set_pinned(tab, action == "pin");
    if (action == "move") return groups.move_to_other(tab);
    if (action == "split-right") return groups.split_with_tab(tab, group, SplitDirection::Right);
    if (action == "split-down") return groups.split_with_tab(tab, group, SplitDirection::Down);
    if (action == "focus") {
        for (const auto idx : groups.active_groups())
            if (idx != group) return groups.focus(idx);
        return false;
    }
    if (action != "earlier" && action != "later") return false;
    const bool later = action == "later";
    return groups.reorder(tab, groups.neighbor(tab, later ? 1 : -1), later);
}

}
