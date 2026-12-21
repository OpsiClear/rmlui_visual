#include <rmlui_visual/settings.hpp>

#include "check.hpp"

#ifdef PORTABLE_PREFERENCES_FIXTURE
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/portable_preferences.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#endif

using namespace rmlui_visual;

namespace {

constexpr auto user = SettingScope::User, workspace = SettingScope::Workspace;

void basic_appearance() {
    Settings settings(appearance_settings());
    check(!settings.find(density_setting) && !settings.find(reduced_motion_setting) && !settings.find(signals_setting),
        "A host without density, animation or sound controls was offered those settings");
    check(settings.set(user, theme_setting, "system") && settings.set(user, scale_setting, 1.375) &&
        settings.set(user, text_size_setting, "120%"), "A system theme or continuous scale was rejected");
    check(!settings.set(workspace, theme_setting, "hc-dark") && !settings.set(workspace, scale_setting, "110%") &&
        !settings.set(workspace, scale_setting, 3.01) && !settings.set(workspace, text_size_setting, "125%"),
        "A host accepted an unsupported appearance override");
    check(settings.search("@modified @id:appearance.scale") == std::vector<const SettingDefinition*>{settings.find(scale_setting)} &&
        settings.reset(user, scale_setting) && settings.search("@modified @id:appearance.scale").empty() &&
        settings.set(user, scale_setting, 1.375), "Settings discovery kept a reset field in the modified filter");
    Settings loaded(appearance_settings());
    check(loaded.restore(user, settings.serialize(user)) && std::get<double>(loaded.value(scale_setting)) == 1.375 &&
        ui_text_scale(loaded) == 1.2f && std::get<std::string>(loaded.value(theme_setting)) == "system",
        "Reopening changed the independent scale, text size or theme");
}

void workbench_profiles() {
    Settings settings(workbench_appearance_settings());
    // A saved Studio profile uses its original percentage strings, not a host's numeric scale.
    check(settings.restore(user, "settings-v1 617070656172616e63652e7363616c65 s31313025 "
        "617070656172616e63652e7468656d65 s68632d6c69676874 6163636573736962696c6974792e7369676e616c73 s6f6e") &&
        std::get<std::string>(settings.value(scale_setting)) == "110%" &&
        std::get<std::string>(settings.value(theme_setting)) == "hc-light" &&
        std::get<std::string>(settings.value(signals_setting)) == "on", "Studio profile was not preserved");
    check(settings.set(workspace, scale_setting, "90%") && settings.set(workspace, reduced_motion_setting, "on") &&
        settings.set(workspace, density_setting, "compact"), "Workbench overrides were rejected");
    Settings basic(appearance_settings());
    check(basic.set(user, scale_setting, 1.1) && !settings.restore(workspace, basic.serialize(user)) &&
        std::get<std::string>(settings.value(scale_setting)) == "90%" &&
        std::get<std::string>(settings.value(reduced_motion_setting)) == "on",
        "A numeric scale replaced a valid Studio workspace");
    check(settings.set(user, scale_setting, "175%") && settings.set(user, text_size_setting, "120%") &&
        settings.set(workspace, scale_setting, "200%"), "Workbench rejected enlarged zoom or text");
    Settings reopened(workbench_appearance_settings());
    check(reopened.restore(user, settings.serialize(user)) && reopened.restore(workspace, settings.serialize(workspace)) &&
        reopened.value(scale_setting) == SettingValue{"200%"} && ui_text_scale(reopened) == 1.2f &&
        reopened.reset(workspace, scale_setting) && reopened.value(scale_setting) == SettingValue{"175%"} &&
        ui_text_scale(reopened) == 1.2f, "Reopening or resetting workspace zoom changed inherited zoom or text size");
}

bool rejected(const SettingDefinition& definition) {
    try {
        Settings settings({definition});
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

void reserved_definitions() {
    for (auto& item : workbench_appearance_settings()) {
        item.choices.push_back("custom");
        check(rejected(item), "An extra choice redefined a framework setting outside a complete catalog");
    }
    Settings basic(appearance_settings());
    auto scale = *basic.find(scale_setting);
    scale.range->maximum += 1;
    check(rejected(scale), "An application widened the interface scale range");
    auto theme = *basic.find(theme_setting);
    theme.initial = "light";
    check(rejected(theme), "An application replaced the default theme");
    check(rejected({text_size_setting, "Custom text", "Application", "any"}),
        "An unrestricted string replaced the text size choices");
    Settings shortcuts({{"appearance.theme.next", "Next Theme", "View", "Ctrl+T"}});
    check(shortcuts.set(user, "appearance.theme.next", "") && shortcuts.set(workspace, "appearance.theme.next", "F8"),
        "Unrelated shortcut bindings were treated as appearance settings");
}

#ifdef PORTABLE_PREFERENCES_FIXTURE

namespace fs = std::filesystem;

std::string read_file(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void portable_schema() {
    const auto data = parse_portable_preferences(read_file(PORTABLE_PREFERENCES_FIXTURE));
    check(data.active == u8"Review \u0394" && data.profiles.at("Default").bindings.empty() &&
        data.current().theme == "high-contrast-dark" && data.current().bindings.at("edit.undo") == "Ctrl+Shift+F11" &&
        !data.current().bindings.at("edit.redo") && data.current().hidden(false) == PreferenceIds{"editor.toggle-grid"} &&
        data.current().hidden(true) == PreferenceIds{"status.selection"}, "Shared portable profile lost its identity or bindings");
    const auto restored = parse_portable_preferences(write_portable_preferences(data));
    check(restored.active == data.active && restored.current().user == data.current().user &&
        restored.current().bindings == data.current().bindings && restored.current().theme == data.current().theme,
        "Portable preferences changed on a JSON round trip");

    auto definitions = workbench_appearance_settings();
    for (auto& item : editor_settings()) definitions.push_back(std::move(item));
    definitions.push_back({"extension.private.path", "Folder", "Private", "default"});
    Settings settings(std::move(definitions)), keys({{"edit.undo", "Undo", "Edit", "Ctrl+Z"},
        {"edit.redo", "Redo", "Edit", "Ctrl+Shift+Z"}});
    settings.set(workspace, theme_setting, "light");
    settings.set(user, "extension.private.path", "/private/project");
    keys.set(workspace, "edit.redo", "Ctrl+Y");
    data.current().apply(settings, keys);
    check(settings.value(theme_setting) == SettingValue{"light"} && settings.inherited(workspace, theme_setting) == SettingValue{"hc-dark"} &&
        settings.value(scale_setting) == SettingValue{"120%"} && settings.value(preview_setting) == SettingValue{"off"} &&
        keys.value("edit.redo") == SettingValue{"Ctrl+Y"} && keys.inherited(workspace, "edit.redo") == SettingValue{""} &&
        settings.value("extension.private.path") == SettingValue{"/private/project"}, "Import changed local-only or workspace state");
    PortablePreferences exported;
    exported.current().capture(settings, keys);
    check(exported.current().theme == "high-contrast-dark" && !exported.current().bindings.at("edit.redo") &&
        write_portable_preferences(exported).find("/private/project") == std::string::npos,
        "Capture exported a private extension setting or an effective workspace override");

    Settings basic(appearance_settings()), empty_keys({});
    Settings workbench(workbench_appearance_settings());
    check(restored.profiles.at("Paper").apply(workbench, empty_keys) == 0 &&
        workbench.value(theme_setting) == SettingValue{"quiet-light"}, "Shared palette did not activate natively");
    check(restored.profiles.at("Legacy").apply(workbench, empty_keys) == 1 &&
        !workbench.override_value(user, theme_setting) && restored.profiles.at("Legacy").theme == "dracula",
        "Web-only palette must remain portable without becoming a native override");
    basic.set(user, theme_setting, "system");
    basic.set(user, scale_setting, 1.375);
    exported.current().theme = "light-2026";
    exported.current().apply(basic, empty_keys);
    check(basic.value(scale_setting) == SettingValue{1.375} && basic.value(theme_setting) == SettingValue{"system"} &&
        basic.value(text_size_setting) == SettingValue{"110%"}, "Import replaced a system theme or a local-only scale");

    const auto invalid = [](std::string_view text) {
        try { parse_portable_preferences(text); }
        catch (const std::invalid_argument&) { return true; }
        return false;
    };
    const std::string header = R"({"format":"rmlui_visual.user-data","version":1,"active":"Default","profiles":[)";
    const std::string item = R"({"name":"Default","user":{},"bindings":{}})";
    check(invalid(header + item + "," + item + "]}") &&
        invalid(header + R"({"name":"Default","user":{"zoom":1.2,"zoom":1.5},"bindings":{}}]})") &&
        invalid(header + R"({"name":"Default","user":{"zoom":1.25},"bindings":{}}]})") &&
        invalid(header + R"({"name":"Default","user":{"hiddenTools":["x","x"]},"bindings":{}}]})") &&
        invalid(header + R"({"name":"Default","user":{"raw.host.key":true},"bindings":{}}]})") &&
        invalid(header + R"({"name":"Default","user":{},"bindings":{"edit.undo":"F6"}}]})") &&
        invalid(header + item + R"(],"workspace":{"private":true}})"),
        "A malformed, ambiguous, reserved or host-specific payload was accepted");
}

void portable_builtin_themes() {
    Settings settings(workbench_appearance_settings()), keys({});
    for (const auto& builtin : builtin_color_themes()) {
        PortableProfile imported;
        imported.theme = builtin.id;
        check(imported.apply(settings, keys) == 0 &&
            find_builtin_color_theme(std::get<std::string>(settings.value(theme_setting))) == builtin.theme,
            "Imported palette was unavailable or activated a different built-in");
        Settings reopened(workbench_appearance_settings());
        check(reopened.restore(user, settings.serialize(user)), "Saved native theme could not be reopened");
        PortablePreferences exported;
        exported.current().capture(reopened, keys);
        const auto saved = parse_portable_preferences(write_portable_preferences(exported));
        check(saved.current().theme == builtin.id, "Native choice lost its canonical preset ID on export");
    }
}

void portable_conflict() {
    struct Temporary {
        const fs::path path = fs::temp_directory_path() /
            ("rmlui_visual_profile_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        Temporary() { check(fs::create_directory(path), "Cannot create an isolated settings directory"); }
        ~Temporary() { std::error_code error; fs::remove_all(path, error); }
    } directory;
    using Command = PreferenceCommand;
    const auto path = directory.path / "sync copy.json";
    PortablePreferences local, other;
    PreferenceFiles first, second;
    const auto apply = [&](PortablePreferences next) { local = std::move(next); };
    const auto apply_other = [&](PortablePreferences next) { other = std::move(next); };
    first.perform(Command::Connect, path.u8string(), local, apply);
    second.perform(Command::Connect, path.u8string(), other, apply_other);
    local.current().user["zoom"] = 1.2;
    first.push(write_portable_preferences(local));
    second.perform(Command::Sync, {}, other, apply_other);
    check(other.current().user == local.current().user && second.can_restore(), "Sync did not pull the remote-only edit");
    local.current().user["zoom"] = 1.3;
    first.push(write_portable_preferences(local));
    other.current().user["zoom"] = 1.4;
    const auto disk = read_file(path);
    bool refused = false, conflict = false;
    try { second.push(write_portable_preferences(other)); }
    catch (const std::runtime_error&) { refused = true; }
    try { second.perform(Command::Sync, {}, other, apply_other); }
    catch (const std::runtime_error&) { conflict = true; }
    check(refused && conflict && read_file(path) == disk && std::get<double>(other.current().user.at("zoom")) == 1.4,
        "Concurrent edits silently replaced a local or remote profile");
    second.perform(Command::Import, path.u8string(), other, apply_other);
    check(!second.connected() && other.current().user == local.current().user, "Import did not stop the stale sync connection");
    second.perform(Command::Restore, {}, other, apply_other);
    check(std::get<double>(other.current().user.at("zoom")) == 1.4 && read_file(path) == disk,
        "Restore overwrote the shared file or forgot the local revision");
    const auto unrelated = directory.path / "project.json";
    std::ofstream(unrelated) << R"({"document":"private"})";
    refused = false;
    try { first.perform(Command::Export, unrelated.u8string(), local, apply); }
    catch (const std::runtime_error&) { refused = true; }
    check(refused && read_file(unrelated) == R"({"document":"private"})" && first.path() == path,
        "Export replaced an existing unrelated file or redirected sync");
    std::ofstream(path) << "{";
    refused = false;
    try { first.perform(Command::Sync, {}, local, apply); }
    catch (const std::invalid_argument&) { refused = true; }
    check(refused && read_file(path) == "{" && write_portable_preferences(local) == disk,
        "A broken sync source replaced valid local settings");
}

#endif

}

int main() {
    return run_cases("settings_test", {
        {"basic appearance", basic_appearance},
        {"workbench profiles", workbench_profiles},
        {"reserved definitions", reserved_definitions},
#ifdef PORTABLE_PREFERENCES_FIXTURE
        {"portable profile contract", portable_schema},
        {"portable built-in themes", portable_builtin_themes},
        {"non-destructive sync", portable_conflict},
#endif
    });
}
