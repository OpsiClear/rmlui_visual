#pragma once

#include <rmlui_visual/settings.hpp>

namespace rmlui_visual {

inline constexpr std::string_view contributed_shortcut_prefix = "extension.";

struct ShortcutDefinition {
    SettingDefinition setting;
    // Empty views means the command is available across the workbench.
    std::vector<std::string> views;
    bool active = true;
};

struct ConfiguredShortcut {
    std::string_view chord;
    bool overridden;
};

bool valid_contributed_shortcut(std::string_view chord);
ConfiguredShortcut configured_shortcut(const ShortcutDefinition&, const Settings* keys, bool workspace = true);
bool shortcut_contexts_overlap(const ShortcutDefinition&, const ShortcutDefinition&);
const ShortcutDefinition* shortcut_conflict(const ShortcutDefinition&, const std::vector<ShortcutDefinition>&,
    const Settings&, bool workspace);

}
