#include <rmlui_visual/editor_tabs.hpp>

#include <stdexcept>

namespace rmlui_visual {

std::vector<ViewHeaderItem> editor_tab_header(const std::vector<EditorTab>& tabs,
        std::string_view more, std::string_view close, bool blocked, std::vector<ViewHeaderItem> actions) {
    for (const auto& action : actions)
        if (!action.is_command()) throw std::invalid_argument("Editor action is not a command: " + action.id);
    std::vector<ViewHeaderItem> items;
    if (tabs.empty()) return items;
    items.reserve(tabs.size() * 2 + 1 + actions.size());
    for (const auto& tab : tabs) {
        auto& label = items.emplace_back(ViewHeaderAction::View, tab.id, tab.title, 1,
            tab.selected, tab.enabled && !blocked);
        label.editor = true;
        label.pinned = tab.pinned;
        label.dirty = tab.dirty;
        auto& close_item = items.emplace_back(ViewHeaderAction::EditorClose, tab.id,
            std::string(close) + " " + tab.title, 1, false, !blocked);
        // A pinned tab's close slot shows its pin, as VS Code's does, until the pointer is over the slot.
        close_item.pinned = tab.pinned;
        close_item.dirty = tab.dirty;
        close_item.glyph = tab.dirty ? "\xE2\x97\x8F" : "$(close)";
    }
    items.emplace_back(ViewHeaderAction::Overflow, std::string_view{}, std::string(more),
        1, false, !blocked).glyph = "$(more_horiz)";
    for (auto& action : actions) {
        // The actions share the tabs' row, so the strip stays one line.
        action.row = 1;
        action.enabled = action.enabled && !blocked;
        items.push_back(std::move(action));
    }
    return items;
}

}
