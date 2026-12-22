#include "studio.hpp"

#include <rmlui_visual/framework_settings.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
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

constexpr auto settings_action = "studio.ui.settings";
constexpr auto zoom_in = "studio.ui.zoom-in", zoom_out = "studio.ui.zoom-out", zoom_reset = "studio.ui.zoom-reset";
constexpr int preferences_group = 8;
constexpr auto unset_choice = ":default";  // A picker reads an empty row ID as a dismissal.

std::filesystem::path preference_path() {
    auto file = user_settings_file("rmlui_visual");
    if (!file.empty()) file.replace_filename("studio.preferences");
    return file;
}

bool system_reduced_motion() {
#ifdef _WIN32
    BOOL animations = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && !animations;
#else
    return false;
#endif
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

void StudioPreferences::open_editor(Workbench& workbench, bool profiles) {
    if (workbench.modal_open()) return;
    editor_.open(workbench, true, profiles ? std::string{} :
        localize("Profile: {name}", {{"name", profile()}}) + " · @modified · @id: · @category:");
    editor_.configure_profiles(profiles_, files_, {}, profiles);
    editor_session_ = workbench.quick_pick_session();
}

bool StudioPreferences::editing(const Workbench& workbench) const {
    return editor_.active() && workbench.quick_pick_open() && editor_session_ == workbench.quick_pick_session();
}

bool present_preferences(Studio& studio, const Rect& bounds) {
    auto& preferences = studio.preferences;
    if (!preferences.editing(studio.workbench)) return false;
    // The Settings panel holds the settings, so the editor gets none and shows only shortcuts and profiles.
    static const Settings none({});
    preferences.editor_.present(studio.workbench, bounds, none, preferences.keys_, {}, {},
        [&](std::string_view id) { return std::string(preferences.shortcut(id)); });
    return true;
}

bool dispatch_preferences(Studio& studio) {
    auto& preferences = studio.preferences;
    if (!preferences.editing(studio.workbench)) return false;
    preferences.editor_.dispatch_profiles(studio.workbench, [&](SettingScope scope, bool, std::string_view id,
            std::optional<SettingValue> value) {
        auto error = preferences.edit_shortcut(scope, id, std::move(value));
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
    const bool recording = preferences.editing(studio.workbench) && preferences.editor_.recording();
    if (studio.workbench.modal_open() && !recording) return false;
    auto chord = key_label(key, mods);
    if (chord.empty()) return false;
    if (recording) {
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
    studio.add_ui_action(settings_action, message("Settings..."), [&] { studio.settings_pane.open(); },
        {}, "Ctrl+,", preferences_group);
    studio.add_ui_action("studio.ui.keyboard-shortcuts", message("Keyboard Shortcuts..."), [&] {
        prefs.open_editor(studio.workbench, false);
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.settings-sync", message("Profiles and Settings Sync: Import or Export..."), [&] {
        prefs.open_editor(studio.workbench, true);
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.switch-profile", message("Switch Profile..."), [&] {
        std::vector<StudioPickItem> choices;
        for (const auto& entry : prefs.profiles_.profiles)
            choices.push_back({entry.first, entry.first, {}, {}, true, entry.first == prefs.profile()});
        studio.open_picker(localize("Switch Profile"), std::move(choices), [&](std::string_view choice) {
            prefs.switch_profile(choice);
        });
    }, {}, {}, preferences_group);
    studio.add_ui_action("studio.ui.create-profile", message("Create Profile..."), [&] {
        PromptQuestion name;
        name.parameter = {"name", std::string(localize("Name the new profile")), ParameterType::String, true};
        name.validate = [&](const DocumentValue& value) {
            return display_text(prefs.validate_name(std::get<std::string>(value)));
        };
        studio.ask_ui(std::move(name), [&](const OperatorParams& answers) {
            prefs.create_profile(std::get<std::string>(answers.at("name")));
        });
    }, {}, {}, preferences_group);
    const auto choose = [&](const char* command, const char* title, const char* id) {
        studio.add_ui_action(command, title, [&, id] {
            const auto& definition = *prefs.settings().find(id);
            const auto& current = prefs.value(id);
            std::vector<StudioPickItem> choices;
            choices.reserve(definition.choices.size());
            for (std::size_t i = 0; i < definition.choices.size(); ++i) {
                const auto& choice = definition.choices[i];
                const bool unset = choice.empty();
                const auto& fallback = builtin_color_theme(
                    studio.frame.light ? BuiltinTheme::Light2026 : BuiltinTheme::Dark2026);
                choices.push_back({unset ? unset_choice : choice,
                    unset ? localize("Default ({name})", {{"name", fallback.label}}) :
                        std::string(localize(definition.choice_labels[i])), {}, {}, true, choice == current});
            }
            studio.open_picker(localize(definition.title), std::move(choices), [&, id](std::string_view choice) {
                prefs.set(id, choice == unset_choice ? std::string_view{} : choice);
            });
        }, {}, {}, preferences_group);
    };
    choose("studio.ui.color-theme", message("Color Theme..."), theme_setting);
    choose("studio.ui.density", message("Workbench Density..."), density_setting);
    choose("studio.ui.text-size", message("UI Text Size..."), text_size_setting);
    for (const int step : {1, -1}) {
        const auto next = [&prefs, step]() -> const std::string* {
            const auto& levels = prefs.settings().find(scale_setting)->choices;
            const auto at = std::find(levels.begin(), levels.end(), prefs.value(scale_setting));
            if (step > 0 ? at == levels.end() - 1 : at == levels.begin()) return nullptr;
            return &at[step];
        };
        studio.add_ui_action(step > 0 ? zoom_in : zoom_out, step > 0 ? message("Zoom In") : message("Zoom Out"),
            [&prefs, next] { if (const auto* level = next()) prefs.set(scale_setting, *level); },
            [next] { return ActionStatus{true, next() != nullptr}; }, step > 0 ? "Ctrl+=" : "Ctrl+-", preferences_group);
    }
    studio.add_ui_action(zoom_reset, message("Reset Zoom"), [&] { prefs.set(scale_setting, "100%"); },
        {}, "Ctrl+0", preferences_group);
    studio.add_ui_action("studio.ui.toggle-reduced-motion", message("Toggle Reduced Motion"), [&] {
        prefs.toggle(reduced_motion_setting);
    }, [&] { return ActionStatus{true, true, prefs.on(reduced_motion_setting)}; }, {}, preferences_group);

    const auto file = load_preferences ? preference_path() : std::filesystem::path{};
    prefs.load(file, studio.actions);
    // Checks and captures compare English text, whatever language this computer uses.
    if (!load_preferences) prefs.store().set(language_setting, std::string("en"), SettingScope::Session);
    if (load_preferences) {
        if (file.empty()) prefs.notice_ = message("No user configuration folder. Preference changes are temporary.");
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
    // Offscreen callers can supply their own scale. Never multiply last frame's zoomed scale a second time.
    if (studio.window_content_scale) prefs.base_scale_ = *studio.window_content_scale / frame.framebuffer_scale;
    else if (frame.scale != prefs.applied_scale_) prefs.base_scale_ = frame.scale;
    FrameworkDefaults defaults;
    defaults.scale = prefs.base_scale_;
    defaults.reduced_motion = prefs.use_system_motion_ && system_reduced_motion();
    const bool reduced = frame.appearance.reduced_motion;
    apply_framework_settings(prefs.settings(), defaults, studio.workbench, frame, &studio.controller);
    prefs.applied_scale_ = frame.scale;
    if (frame.appearance.reduced_motion != reduced)
        set_reduced_motion(*studio.content, frame.appearance.reduced_motion);
    if (prefs.published_ != prefs.store_.revision()) {
        prefs.published_ = prefs.store_.revision();
        publish_settings(studio.keys, prefs.settings());
    }
    studio.keys.set(ctx_settings_open, studio.settings_pane.is_open());
    if (!prefs.notice_.empty()) {
        studio.alert = std::exchange(prefs.notice_, {});
        studio.alert_state = studio.undo.state();
        ++studio.reports;
        notify(studio, studio.alert, true);
    }
}

} // namespace rmlui_visual
