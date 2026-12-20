#pragma once

namespace rmlui_visual {

struct Studio;
struct StudioHost;

void register_editor_actions(StudioHost& studio);
void apply_editor_preferences(StudioHost& studio);
bool editor_shortcut(StudioHost& studio, int key, int mods);
void editor_cycle_end(StudioHost& studio);

namespace studio_check {
void check_editors(Studio& studio);
}

} // namespace rmlui_visual
