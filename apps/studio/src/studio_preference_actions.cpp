#include "studio.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rmlui_visual {
namespace {

using Values = StudioPreferenceValues;
constexpr auto settings_action = "studio.ui.settings";
constexpr auto zoom_in = "studio.ui.zoom-in", zoom_out = "studio.ui.zoom-out", zoom_reset = "studio.ui.zoom-reset";
constexpr int preferences_group = 8;

std::filesystem::path preference_path() {
    std::filesystem::path folder;
#ifdef _WIN32
    const auto size = GetEnvironmentVariableW(L"APPDATA", nullptr, 0);
    if (size) {
        std::wstring path(size, L'\0');
        const auto length = GetEnvironmentVariableW(L"APPDATA", path.data(), size);
        if (length && length < size) {
            path.resize(length);
            folder = std::move(path);
        }
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) folder = xdg;
    else if (const char* home = std::getenv("HOME"); home && *home) folder = std::filesystem::path(home) / ".config";
#endif
    if (folder.empty()) return {};
    return folder / "rmlui_visual" / "studio.preferences";
}

bool system_reduced_motion() {
#ifdef _WIN32
    BOOL animations = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && !animations;
#else
    return false;
#endif
}

BuiltinTheme theme_for(std::string_view value) {
    if (value == contract::theme_hc_dark) return BuiltinTheme::HighContrastDark;
    if (value == contract::theme_hc_light) return BuiltinTheme::HighContrastLight;
    if (value == contract::theme_light) return BuiltinTheme::Light2026;
    return BuiltinTheme::Dark2026;
}

std::optional<std::string> setting_label(std::string_view id, const SettingValue& choice) {
    const auto& text = std::get<std::string>(choice);
    if (id == theme_setting) return builtin_color_theme(theme_for(text)).label;
    if (text == "on") return "On";
    if (text == "off") return "Off";
    if (text == "compact") return "Compact";
    if (text == "default") return "Default";
    return {};
}

std::string key_label(int key, int mods) {
    int held = mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SHIFT | GLFW_MOD_SUPER);
    if (key == GLFW_KEY_KP_ADD) key = GLFW_KEY_EQUAL;
    if (key == GLFW_KEY_KP_SUBTRACT) key = GLFW_KEY_MINUS;
    if (key == GLFW_KEY_KP_0) key = GLFW_KEY_0;
    if (key == GLFW_KEY_EQUAL && held == (GLFW_MOD_SHIFT | GLFW_MOD_CONTROL)) held = GLFW_MOD_CONTROL;
    std::string label;
    if (held & GLFW_MOD_CONTROL) label += "Ctrl+";
    if (held & GLFW_MOD_ALT) label += "Alt+";
    if (held & GLFW_MOD_SHIFT) label += "Shift+";
    if (held & GLFW_MOD_SUPER) label += "Super+";
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F24) return label + "F" + std::to_string(key - GLFW_KEY_F1 + 1);
    if (!(held & ~GLFW_MOD_SHIFT)) return {};
    if ((key >= GLFW_KEY_A && key <= GLFW_KEY_Z) || (key >= GLFW_KEY_0 && key <= GLFW_KEY_9))
        return label + static_cast<char>(key);
    switch (key) {
    case GLFW_KEY_LEFT: return label + "Left";
    case GLFW_KEY_RIGHT: return label + "Right";
    case GLFW_KEY_UP: return label + "Up";
    case GLFW_KEY_DOWN: return label + "Down";
    case GLFW_KEY_TAB: return label + "Tab";
    case GLFW_KEY_MINUS: return label + "-";
    case GLFW_KEY_EQUAL: return label + "=";
    case GLFW_KEY_COMMA: return label + ",";
    case GLFW_KEY_SLASH:
    case GLFW_KEY_KP_DIVIDE: return label + "/";
    default: return {};
    }
}

} // namespace

void StudioPreferences::open_editor(Workbench& workbench, bool shortcuts, bool profiles) {
    if (workbench.quick_pick_open()) return;
    editor_.open(workbench, shortcuts, profiles ? std::string{} : "Profile: " + profile() + " · @modified · @id: · @category:");
    editor_.configure_profiles(profiles_, files_, {}, profiles);
    editor_session_ = workbench.quick_pick_session();
}

bool StudioPreferences::editing(const Workbench& workbench) const {
    return editor_.active() && workbench.quick_pick_open() && editor_session_ == workbench.quick_pick_session();
}

bool present_preferences(Studio& studio, const Rect& bounds) {
    auto& preferences = studio.preferences;
    if (!preferences.editing(studio.workbench)) return false;
    preferences.editor_.present(studio.workbench, bounds, preferences.settings_, preferences.keys_, {}, setting_label,
        [&](std::string_view id) { return std::string(preferences.shortcut(id)); });
    return true;
}

bool dispatch_preferences(Studio& studio) {
    auto& preferences = studio.preferences;
    if (!preferences.editing(studio.workbench)) return false;
    preferences.editor_.dispatch_profiles(studio.workbench, [&](SettingScope scope, bool shortcuts, std::string_view id,
            std::optional<SettingValue> value) {
        auto error = preferences.edit(scope, shortcuts, id, std::move(value));
        if (!preferences.files_.problem().empty()) preferences.editor_.configure_profiles(preferences.profiles_, preferences.files_);
        return error;
    }, [&](PreferenceCommand command, std::string_view input) {
        preferences.manage(command, input);
        preferences.editor_.configure_profiles(preferences.profiles_, preferences.files_);
        return std::exchange(preferences.notice_, {});
    });
    return true;
}

bool StudioPreferences::matches(std::string_view id, int key, int mods) const {
    const auto label = shortcut(id);
    return !label.empty() && label == key_label(key, mods);
}

bool preference_shortcut(Studio& studio, int key, int action, int mods) {
    auto& preferences = studio.preferences;
    const bool picker = studio.workbench.quick_pick_open();
    if (picker && (!preferences.editing(studio.workbench) || !preferences.editor_.recording())) return false;
    auto chord = key_label(key, mods);
    if (chord.empty()) return false;
    if (picker) {
        if (action == GLFW_PRESS) preferences.editor_.record(std::move(chord));
        return true;
    }
    // Resolve before the generic override path so a remapped dock shortcut keeps the same focus rules.
    for (const auto* id : {primary_side_bar_action, secondary_side_bar_action, panel_toggle_action, zen_action}) {
        if (preferences.shortcut(id) != chord) continue;
        const auto& workbench = studio.workbench;
        auto* focused = studio.content->GetFocusElement();
        if (studio.frame.blocked || studio.access.open() || workbench.menu_bar_focused() ||
                workbench.sash_active() || workbench.view_drag_active() ||
                (!workbench.keyboard_active() && dynamic_cast<Rml::ElementFormControl*>(focused)) ||
                !studio.actions.status(id).enabled) return false;
        if (action == GLFW_PRESS) studio.run_ui_action(id);
        return true;
    }
    std::string_view command;
    const auto custom = preferences.overrides_.find(chord);
    if (custom != preferences.overrides_.end()) command = custom->second;
    else if (chord == "Ctrl+=") command = zoom_in;
    else if (chord == "Ctrl+-") command = zoom_out;
    else if (chord == "Ctrl+0") command = zoom_reset;
    else if (chord == "Ctrl+,") command = settings_action;
    else return false;
    if (!command.empty() && (action == GLFW_PRESS || (action == GLFW_REPEAT &&
            (command == "edit.undo" || command == "edit.redo" || command == zoom_in || command == zoom_out))))
        studio.run_ui_action(command);
    return true;
}

void register_preference_actions(Studio& studio, bool load_preferences) {
    auto& prefs = studio.preferences;
    studio.add_ui_action(settings_action, "Settings...", [&] { prefs.open_editor(studio.workbench, false); },
        {}, "Ctrl+,", preferences_group);
    studio.add_ui_action("studio.ui.keyboard-shortcuts", "Keyboard Shortcuts...", [&] {
        prefs.open_editor(studio.workbench, true);
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.settings-sync", "Profiles and Settings Sync: Import or Export...", [&] {
        prefs.open_editor(studio.workbench, false, true);
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.switch-profile", "Switch Profile...", [&] {
        std::vector<StudioPickItem> choices;
        for (const auto& entry : prefs.profiles_.profiles)
            choices.push_back({entry.first, entry.first, {}, {}, true, entry.first == prefs.profile()});
        studio.open_picker("Switch Profile", std::move(choices), [&](std::string_view choice) {
            prefs.switch_profile(choice);
        });
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.create-profile", "Create Profile...", [&] {
        PromptQuestion name;
        name.parameter = {"name", "Name the new profile", ParameterType::String, true};
        name.validate = [&](const DocumentValue& value) { return prefs.validate_name(std::get<std::string>(value)); };
        studio.ask_ui(std::move(name), [&](const OperatorParams& answers) {
            prefs.create_profile(std::get<std::string>(answers.at("name")));
        });
    }, {}, {}, preferences_group);
    const auto choose = [&](const char* command, const char* id) {
        studio.add_ui_action(command, prefs.settings_.find(id)->title + "...", [&, id] {
            const auto& definition = *prefs.settings_.find(id);
            const auto& current = std::get<std::string>(prefs.settings_.value(id));
            std::vector<StudioPickItem> choices;
            for (const auto& choice : definition.choices)
                choices.push_back({choice, setting_label(id, choice).value_or(choice), {}, {}, true, choice == current});
            studio.open_picker(definition.title, std::move(choices), [&, id](std::string_view choice) {
                const auto scope = prefs.settings_.override_value(SettingScope::Workspace, id) ?
                    SettingScope::Workspace : SettingScope::User;
                prefs.edit(scope, false, id, std::string(choice));
            });
        }, {}, {}, preferences_group);
    };
    choose("studio.ui.color-theme", theme_setting);
    choose("studio.ui.density", density_setting);
    choose("studio.ui.text-size", text_size_setting);
    for (const int step : {1, -1}) {
        studio.add_ui_action(step > 0 ? zoom_in : zoom_out, step > 0 ? "Zoom In" : "Zoom Out", [&, step] {
            const auto& levels = contract::scale_levels;
            const auto at = std::find(levels.begin(), levels.end(), prefs.values().zoom);
            if (step > 0 ? at != levels.end() - 1 : at != levels.begin()) prefs.set(&Values::zoom, at[step]);
        }, [&, step] {
            const auto& levels = contract::scale_levels;
            return ActionStatus{true, step > 0 ? prefs.values().zoom < levels.back() : prefs.values().zoom > levels.front()};
        }, step > 0 ? "Ctrl+=" : "Ctrl+-", preferences_group);
    }
    studio.add_ui_action(zoom_reset, "Reset Zoom", [&] {
        prefs.set(&Values::zoom, static_cast<float>(contract::scale_default));
    }, {}, "Ctrl+0", preferences_group);
    studio.add_ui_action("studio.ui.toggle-reduced-motion", "Toggle Reduced Motion", [&] {
        prefs.set(&Values::reduced_motion, !prefs.values().reduced_motion);
    }, [&] { return ActionStatus{true, true, prefs.values().reduced_motion}; }, {}, preferences_group);

    const auto file = load_preferences ? preference_path() : std::filesystem::path{};
    prefs = StudioPreferences(file, studio.actions);
    if (load_preferences) {
        if (file.empty()) prefs.notice_ = "No user configuration folder. Preference changes are temporary.";
        std::error_code error;
        prefs.startup_folder_ = std::filesystem::current_path(error);
        prefs.set_workspace(prefs.startup_folder_);
        prefs.use_system_motion_ = true;
    }
}

void apply_preferences(Studio& studio) {
    auto& prefs = studio.preferences;
    auto& frame = studio.frame;
    if (prefs.document_ != studio.path) {
        prefs.document_ = studio.path;
        prefs.set_workspace(studio.path.empty() ? prefs.startup_folder_ : studio.path.parent_path());
    }
    const auto& values = prefs.values();
    // Offscreen callers can supply their own scale. Never multiply last frame's zoomed scale a second time.
    if (studio.window_content_scale) prefs.base_scale_ = *studio.window_content_scale / frame.framebuffer_scale;
    else if (frame.scale != prefs.applied_scale_) prefs.base_scale_ = frame.scale;
    frame.scale = prefs.applied_scale_ = prefs.base_scale_ * values.zoom;
    frame.appearance.compact = values.density == "compact";
    frame.appearance.text_size = values.text_size;
    const bool reduced = values.reduced_motion || (prefs.use_system_motion_ && system_reduced_motion());
    if (frame.appearance.reduced_motion != reduced) {
        frame.appearance.reduced_motion = reduced;
        set_reduced_motion(*studio.content, reduced);
    }
    std::optional<BuiltinTheme> selected;
    if (prefs.settings_.override_value(SettingScope::User, theme_setting) ||
            prefs.settings_.override_value(SettingScope::Workspace, theme_setting)) selected = theme_for(values.theme);
    if (selected != prefs.applied_theme_) {
        std::shared_ptr<const ColorTheme> theme;
        if (selected) theme = std::shared_ptr<const ColorTheme>(theme, &builtin_color_theme(*selected));
        studio.workbench.set_color_theme(std::move(theme));
        prefs.applied_theme_ = selected;
    }
    if (!prefs.notice_.empty()) {
        studio.alert = std::exchange(prefs.notice_, {});
        studio.alert_state = studio.undo.state();
        ++studio.reports;
        notify(studio, studio.alert, true);
    }
}

} // namespace rmlui_visual
