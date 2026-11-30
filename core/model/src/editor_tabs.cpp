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
        if (tab.pinned) label.glyph = "\xE2\x97\x86 " + tab.title;
        auto& close_item = items.emplace_back(ViewHeaderAction::EditorClose, tab.id,
            std::string(close) + " " + tab.title, 1, false, !blocked);
        close_item.dirty = tab.dirty;
        close_item.glyph = tab.dirty ? "\xE2\x97\x8F" : "\xC3\x97";
    }
    if (!tabs.empty())
        items.emplace_back(ViewHeaderAction::Overflow, std::string_view{}, std::string(more),
            1, false, !blocked).glyph = "\xE2\x80\xA6";
    return items;
}

}
