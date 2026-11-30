#include <rmlui_visual/shortcuts.hpp>

#include <algorithm>
#include <charconv>

namespace rmlui_visual {

bool valid_contributed_shortcut(std::string_view chord) {
    const auto original = chord;
    bool modified = false;
    for (const std::string_view prefix : {"Ctrl+", "Alt+", "Shift+", "Super+"})
        if (chord.substr(0, prefix.size()) == prefix) {
            chord.remove_prefix(prefix.size());
            modified |= prefix != "Shift+";
        }
    if (chord.size() == 1)
        return modified && ((chord[0] >= 'A' && chord[0] <= 'Z') || (chord[0] >= '0' && chord[0] <= '9'));
    if (chord.size() < 2 || chord.size() > 3 || chord.front() != 'F' || chord[1] == '0') return false;
    int function = 0;
    const auto limit = chord.data() + chord.size();
    const auto [end, error] = std::from_chars(chord.data() + 1, limit, function);
    return end == limit && error == std::errc{} && function >= 1 && function <= 24 &&
        original != "Alt+F4" && original != "Shift+F10";
}

ConfiguredShortcut configured_shortcut(const ShortcutDefinition& binding, const Settings* keys, bool workspace) {
    const SettingValue* value = nullptr;
    if (keys) {
        if (workspace) value = keys->override_value(SettingScope::Workspace, binding.setting.id);
        if (!value) value = keys->override_value(SettingScope::User, binding.setting.id);
    }
    return {std::get<std::string>(value ? *value : binding.setting.initial), value != nullptr};
}

bool shortcut_contexts_overlap(const ShortcutDefinition& left, const ShortcutDefinition& right) {
    if (left.views.empty() || right.views.empty()) return true;
    return std::any_of(left.views.begin(), left.views.end(), [&](const auto& view) {
        return std::find(right.views.begin(), right.views.end(), view) != right.views.end();
    });
}

const ShortcutDefinition* shortcut_conflict(const ShortcutDefinition& entry,
        const std::vector<ShortcutDefinition>& all, const Settings& keys, bool workspace) {
    const auto chosen = configured_shortcut(entry, &keys, workspace).chord;
    if (chosen.empty() || !entry.active) return nullptr;
    const auto at = std::find_if(all.begin(), all.end(), [&](const auto& other) {
        return other.active && entry.setting.id != other.setting.id && shortcut_contexts_overlap(entry, other) &&
            configured_shortcut(other, &keys, workspace).chord == chosen;
    });
    return at == all.end() ? nullptr : &*at;
}

}
