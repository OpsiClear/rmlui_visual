#pragma once

#include <rmlui_visual/workbench_layout.hpp>

#include <RmlUi/Core/ObserverPtr.h>

#include <optional>
#include <string>

namespace Rml { class Element; }

namespace rmlui_visual {

struct Studio;
struct StudioHost;

struct StudioZenReturn {
    Grid sizes;
    bool maximized = false;
    std::string editor, control, content_id;
    Rml::ObserverPtr<Rml::Element> content;
    enum class Canvas { None, Timeline, Ruler } canvas = Canvas::None;
};

struct StudioLayout {
    std::string defaults;
    bool zen = false, toolbar_visible = true;
    std::optional<StudioZenReturn> zen_return;
    bool restore_ready = false;
};

void register_side_bar_toggle(StudioHost& studio, StudioLayout& layout_ui, ViewArea area);
void register_studio_layout(StudioHost& studio, StudioLayout& layout_ui);
WorkbenchLayout present_studio_layout(StudioHost& studio, StudioLayout& layout_ui, float status_height);
Rect studio_picker_limits(StudioHost& studio);
void exit_studio_zen(StudioHost& studio, StudioLayout& layout_ui);
void restore_layout_focus(StudioHost& studio, StudioLayout& layout_ui);
bool layout_shortcut(StudioHost& studio, const StudioLayout& layout_ui, int key, int action, int mods);

namespace studio_check {
void check_layout(Studio& studio);
}

} // namespace rmlui_visual
