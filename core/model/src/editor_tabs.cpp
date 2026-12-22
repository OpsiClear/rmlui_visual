#include <rmlui_visual/editor_tabs.hpp>
#include <rmlui_visual/locale.hpp>

#include <stdexcept>

namespace rmlui_visual {
namespace {

std::string close_label(std::string_view close, const std::string& title) {
    constexpr std::string_view field = "{name}";
    std::string label(close);
    const auto at = label.find(field);
    if (at == std::string::npos) return label + " " + title;
    return label.replace(at, field.size(), title);
}

}

std::vector<ViewHeaderItem> editor_tab_header(const std::vector<EditorTab>& tabs,
        std::string_view more, std::string_view close, bool blocked, std::vector<ViewHeaderItem> actions) {
    for (const auto& action : actions)
        if (!action.is_command()) throw std::invalid_argument("Editor action is not a command: " + action.id);
    std::vector<ViewHeaderItem> items;
    if (tabs.empty()) return items;
    items.reserve(tabs.size() * 2 + 1 + actions.size());
    for (const auto& tab : tabs) {
        auto& label = items.emplace_back(ViewHeaderAction::View, tab.id, tab.title, tab.row,
            tab.selected, tab.enabled && !blocked);
        label.editor = true;
        label.pinned = tab.pinned;
        if (tab.pinned) {
            label.pinned_sizing = tab.pinned_sizing;
            if (tab.pinned_sizing == PinnedTabSizing::Compact) label.glyph = "$(push_pin)";
        }
        label.dirty = tab.dirty;
        label.preview = tab.preview && !tab.pinned && !tab.dirty;
        label.marked = tab.marked;
        if (tab.closable) items.emplace_back(ViewHeaderAction::EditorClose, tab.id,
            close_label(close, tab.title), tab.row, false, !blocked).glyph = "$(close)";
    }
    items.emplace_back(ViewHeaderAction::Overflow, std::string_view{}, std::string(more),
        tabs.back().row, false, !blocked).glyph = "$(more_horiz)";
    for (auto& action : actions) {
        action.row = tabs.back().row;
        action.enabled = action.enabled && !blocked;
        items.push_back(std::move(action));
    }
    return items;
}

void append_editor_window_actions(std::vector<CommandContribution>& rows, bool allow_copy, bool allow_group) {
    rows.push_back({"float", localize("Move Editor into Floating Window"), {}, {}, true});
    if (allow_copy) rows.push_back({"float-copy", localize("Copy Editor into Floating Window"), {}, {}, true});
    if (allow_group) {
        rows.push_back({"float-group", localize("Move Editor Group into Floating Window"), {}, {}, true});
        if (allow_copy) rows.push_back({"float-copy-group", localize("Copy Editor Group into Floating Window"), {}, {}, true});
    }
}

std::optional<EditorWindowRequest> editor_window_action(std::string_view id) {
    if (id == "float") return EditorWindowRequest{};
    if (id == "float-copy") return EditorWindowRequest{false, true, {}};
    if (id == "float-group") return EditorWindowRequest{true, false, {}};
    if (id == "float-copy-group") return EditorWindowRequest{true, true, {}};
    return {};
}

}
