#include <rmlui_visual/editor_tabs.hpp>

namespace rmlui_visual {

std::vector<ViewHeaderItem> editor_tab_header(const std::vector<EditorTab>& tabs,
        std::string_view more, std::string_view close, bool blocked) {
    std::vector<ViewHeaderItem> items;
    items.reserve(tabs.size() * 2 + 1);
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
    if (!tabs.empty())
        items.emplace_back(ViewHeaderAction::Overflow, std::string_view{}, std::string(more),
            1, false, !blocked).glyph = "$(more_horiz)";
    return items;
}

}
