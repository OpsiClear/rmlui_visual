#include "workbench_mounts.hpp"

namespace rmlui_visual {

std::vector<CommandContribution> overflow_entries(const HeaderMount& header) {
    std::vector<CommandContribution> entries;
    for (const bool tabs : {true, false})
        for (std::size_t i = 0; i < header.items.size(); ++i) {
            const auto& item = header.items[i];
            const bool tab = !item.editor_tab().empty() || !item.container_tab().empty() ||
                (!item.view_tab().empty() && !item.stack_section());
            if ((tabs ? !tab : !item.is_command()) || !header.buttons[i]->IsClassSet("overflowed")) continue;
            CommandContribution entry{item.id, item.title, tabs ? "tabs" : "actions", {}, item.enabled};
            entry.disabled_reason = item.disabled_reason;
            entry.checked = tabs && item.selected;
            entries.push_back(entry);
        }
    return entries;
}

} // namespace rmlui_visual
