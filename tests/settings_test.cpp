#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/settings.hpp>

#include "check.hpp"
#include "temp_dir.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#ifdef PORTABLE_PREFERENCES_FIXTURE
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/portable_preferences.hpp>
#include <rmlui_visual/settings_store.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#endif

using namespace rmlui_visual;

namespace {

constexpr auto user = SettingScope::User, workspace = SettingScope::Workspace, session = SettingScope::Session;

std::vector<SettingDefinition> garden_settings() {
    SettingDefinition grid{"garden.grid", "Map grid", "Maps", "dots", {"dots", "lines"}};
    grid.choice_labels = {"Dotted", "Ruled"};
    grid.description = "Pattern behind every map.";
    grid.owner = "Botanic Atlas";
    SettingDefinition labels{"garden.labels", "Plant labels", "Maps", "on", {"off", "on"}};
    labels.toggle = true;
    SettingDefinition depth{"garden.depth", "Bed depth", "Beds", 3., {}, SettingRange{1, 12}};
    return {grid, labels, depth};
}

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

std::vector<std::string> ids(const std::vector<SettingDefinition>& definitions) {
    std::vector<std::string> result;
    for (const auto& item : definitions) result.push_back(item.id);
    return result;
}

void framework_rows() {
    const std::vector<std::string> core{language_setting, theme_setting, previous_theme_setting, scale_setting,
        text_size_setting, density_setting, reduced_motion_setting};
    check(ids(framework_settings()) == core, "The core settings changed their set or order");
    auto expected = core;
    expected.insert(expected.end(), {compact_rail_setting, pinned_row_setting});
    auto rows = framework_settings({pinned_row_setting, compact_rail_setting});
    check(ids(rows) == expected, "The order of a host's list moved its optional settings");
    for (const auto* id : {theme_setting, "workbench.unknown", hidden_tools_setting}) {
        bool refused = false;
        try { refused = ids(framework_settings({id})) == core; }
        catch (const std::invalid_argument&) { refused = true; }
        check(refused, "A core, unknown or list setting was offered as an optional row");
    }
    for (const auto& item : garden_settings()) rows.push_back(item);
    Settings settings(std::move(rows));
    check(settings.set(user, language_setting, "zh-CN") && !settings.set(user, language_setting, "zh") &&
        settings.set(user, theme_setting, "hc-dark") && settings.reset(user, theme_setting) &&
        settings.value(theme_setting) == SettingValue{""}, "A framework row accepts the wrong values");
}

void layered_values() {
    Settings settings(garden_settings());
    check(settings.set(user, "garden.depth", 5.) && settings.set(workspace, "garden.depth", 6.) &&
        settings.set(session, "garden.depth", 7.) && settings.value("garden.depth") == SettingValue{7.} &&
        settings.inherited(session, "garden.depth") == SettingValue{6.}, "A session value lost to a saved one");
    settings.set(session, "garden.grid", "lines");
    check(!settings.modified("garden.grid") && settings.modified("garden.depth") &&
        settings.search("@modified").size() == 1, "A session value counted as a user's change");
    check(settings.search("ruled").size() == 1 && settings.search("behind every").size() == 1 &&
        settings.search("atlas dotted").size() == 1, "Search ignored a choice label, a description or the owner");

    ContextKeyService keys;
    publish_settings(keys, settings);
    const auto revision = keys.revision();
    check(keys.get("config.garden.grid") == ContextValue{std::string("lines")} && keys.get("config.garden.labels") ==
        ContextValue{true} && keys.get("config.garden.depth") == ContextValue{7.}, "A context key lost its value's type");
    settings.set(session, "garden.labels", "off");
    publish_settings(keys, settings);
    check(keys.get("config.garden.labels") == ContextValue{false} && keys.revision() == revision + 1,
        "An unchanged setting changed its context key");
}

void hidden_settings() {
    Settings settings(framework_settings());
    const auto listed = settings.search("").size();
    check(settings.find(previous_theme_setting)->hidden && listed == settings.definitions().size() - 1,
        "A hidden setting was listed");
    check(settings.set(user, previous_theme_setting, "nord") && settings.value(previous_theme_setting) ==
        SettingValue{"nord"} && !settings.modified(previous_theme_setting), "A hidden setting counted as modified");
    settings.set(workspace, previous_theme_setting, "abyss");
    settings.set(user, density_setting, "compact");
    check(settings.search("@modified") == std::vector<const SettingDefinition*>{settings.find(density_setting)} &&
        settings.search("@id:appearance.previousTheme").empty() && settings.search("nord").empty(),
        "A search found a hidden setting");
}

void everyday_words() {
    const Settings settings(framework_settings({compact_rail_setting}));
    const auto finds = [&](std::string_view query, std::string_view id) {
        const auto found = settings.search(query);
        return std::any_of(found.begin(), found.end(), [id](const auto* item) { return item->id == id; });
    };
    check(finds("bigger", scale_setting) && finds("larger", text_size_setting) &&
        finds("make text bigger", text_size_setting) && finds("darkmode", theme_setting) &&
        finds("sidebar", compact_rail_setting), "An everyday word found nothing");
    struct English { ~English() { select_language("en"); } } restore;
    select_language("de");
    check(finds("dunkel", theme_setting) && finds("Kontrast", theme_setting) && finds("dark", theme_setting) &&
        finds(u8"Schriftgr\u00f6\u00dfe", text_size_setting), "A German word or its English one found nothing");
    select_language("ja");
    check(finds(u8"\u30c0\u30fc\u30af", theme_setting), "A Japanese word found nothing");
    select_language("zh-CN");
    check(finds(u8"\u6df1\u8272", theme_setting), "A Chinese word found nothing");
}

void shared_forms() {
    const Settings settings(framework_settings());
    const auto& theme = *settings.find(theme_setting);
    const auto& scale = *settings.find(scale_setting);
    check(shared_value(theme, "hc-light") == ContextValue{std::string("high-contrast-light")} &&
        setting_value(theme, std::string("high-contrast-light")) == SettingValue{"hc-light"} &&
        shared_value(theme, "") == ContextValue{std::string()}, "A theme did not keep its preset ID");
    check(shared_value(scale, "110%") == ContextValue{1.1} && setting_value(scale, 1.1) == SettingValue{"110%"} &&
        !setting_value(scale, true) && !setting_value(scale, 1.105), "A percentage changed on the way to a file and back");
}

void typed_accessors() {
    Settings settings(garden_settings());
    check(setting_bool(make_bool_setting(true)) == true &&
        setting_bool(make_bool_setting(false)) == false &&
        !setting_bool(SettingValue{"dots"}) && !setting_bool(SettingValue{3.}),
        "setting_bool did not convert on/off strings cleanly");
    check(setting_number(SettingValue{3.}) == 3. && !setting_number(SettingValue{"dots"}),
        "setting_number did not guard non-numeric values");
    check(setting_text(SettingValue{"dots"}) == "dots" && !setting_text(SettingValue{3.}),
        "setting_text did not guard non-text values");
    check(settings.bool_value("garden.labels") &&
        settings.number_value("garden.depth") == 3. &&
        settings.text_value("garden.grid") == "dots",
        "Settings typed accessors returned unexpected values");
    const auto throws_invalid = [](auto fn) {
        try {
            fn();
            return false;
        } catch (const std::invalid_argument&) {
            return true;
        }
    };
    check(throws_invalid([&] { settings.bool_value("garden.grid"); }) &&
        throws_invalid([&] { settings.bool_value("garden.depth"); }) &&
        throws_invalid([&] { settings.number_value("garden.grid"); }) &&
        throws_invalid([&] { settings.text_value("garden.depth"); }),
        "Settings typed accessors did not reject mismatched types");
}

void tolerant_restore() {
    Settings current(garden_settings());
    current.set(user, "garden.grid", "lines");
    current.set(user, "garden.depth", 9.);
    auto changed = garden_settings();
    changed[0].choices = {"dots", "waves"};
    changed.erase(changed.begin() + 1);
    Settings next(changed);
    next.set(user, "garden.grid", "waves");
    const auto before = next.serialize(user);
    check(!next.restore(user, current.serialize(user)) && next.serialize(user) == before,
        "A strict restore accepted a removed choice or changed the layer");
    const auto rejected = next.restore_valid(user, current.serialize(user));
    check(rejected == std::vector<std::string>{"garden.grid"} && next.value("garden.grid") == SettingValue{"dots"} &&
        next.value("garden.depth") == SettingValue{9.}, "One invalid value took the others with it");
    check(!next.restore_valid(user, "settings-v1 0") && next.value("garden.depth") == SettingValue{9.},
        "An unreadable payload emptied the layer");

    current.set(user, "garden.labels", "off");
    check(next.restore_valid(user, current.serialize(user)) && next.set(user, "garden.grid", "waves"),
        "A setting that this version does not know blocked the restore");
    Settings reopened(garden_settings());
    check(reopened.restore_valid(user, next.serialize(user)) == std::vector<std::string>{"garden.grid"} &&
        reopened.value("garden.labels") == SettingValue{"off"}, "Saving dropped a value that this version does not know");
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

void portable_previous_theme() {
    PortablePreferences saved;
    saved.current().user["previousTheme"] = "nord";
    const auto read = parse_portable_preferences(write_portable_preferences(saved));
    Settings settings(framework_settings()), keys({});
    check(read.current().apply(settings, keys) == 0 && settings.value(previous_theme_setting) == SettingValue{"nord"},
        "A theme that only the web has did not reach the settings");
    PortablePreferences exported;
    exported.current().capture(settings, keys);
    check(exported.current().user == saved.current().user, "A round trip changed the previous theme");
    for (const PortableValue& invalid : {PortableValue(true), PortableValue(std::string(1025, 'x'))}) {
        saved.current().user["previousTheme"] = invalid;
        bool refused = false;
        try { write_portable_preferences(saved); }
        catch (const std::invalid_argument&) { refused = true; }
        check(refused, "A previous theme that is no short text was saved");
    }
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

struct Temporary {
    TempDir temp{"rmlui_visual_profile_"};
    const fs::path& path = temp.path();
};

void portable_conflict() {
    const Temporary directory;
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

void local_profile_values() {
    const auto define = [] {
        auto definitions = framework_settings();
        for (auto& item : garden_settings()) definitions.push_back(std::move(item));
        return Settings(std::move(definitions));
    };
    auto settings = define();
    Settings keys({});
    settings.set(user, language_setting, "de");
    settings.set(user, "garden.depth", 7.);
    settings.set(user, "garden.labels", "off");
    PortablePreferences local;
    local.current().local_user.emplace();
    local.current().capture(settings, keys);

    auto reopened = parse_local_preferences(write_local_preferences(local));
    auto restarted = define();
    check(reopened.current().apply(restarted, keys) == 0 && restarted.value("garden.depth") == SettingValue{7.} &&
        restarted.value("garden.labels") == SettingValue{"off"} && restarted.value(language_setting) == SettingValue{"de"},
        "A restart lost an application's setting");
    PreferenceFiles files;
    const auto adopt = [&](PortablePreferences next) { reopened = std::move(next); };
    files.perform(PreferenceCommand::Create, "Second", reopened, adopt);
    reopened.current().apply(restarted, keys);
    check(restarted.value("garden.depth") == SettingValue{3.}, "A new profile inherited another one's setting");
    files.perform(PreferenceCommand::Switch, "Default", reopened, adopt);
    reopened.current().apply(restarted, keys);
    check(restarted.value("garden.depth") == SettingValue{7.}, "Returning to a profile lost its setting");

    const Temporary directory;
    const auto exported = directory.path / "profiles.json";
    files.perform(PreferenceCommand::Export, exported.u8string(), reopened, adopt);
    check(read_file(exported).find("garden") == std::string::npos, "An export contains an application's setting");
    std::ofstream(exported) << R"({"format":"rmlui_visual.user-data","version":1,"active":"Default","profiles":[)"
        R"({"name":"Default","user":{"density":"compact"},"bindings":{}}]})";
    files.perform(PreferenceCommand::Import, exported.u8string(), reopened, adopt);
    reopened.current().apply(restarted, keys);
    check(restarted.value("garden.depth") == SettingValue{7.} && restarted.value(density_setting) == SettingValue{"compact"} &&
        restarted.value(language_setting) == SettingValue{"auto"}, "An import replaced more than the portable settings");
}

void store_keeps_what_it_does_not_own() {
    const Temporary directory;
    const auto file = directory.path / "app" / "settings.json";
    fs::create_directory(file.parent_path());
    std::ofstream(file) << R"({"version": 1, "future": [1, 2], "settings": {"garden.grid": "waves", "garden.depth": 8,)"
        R"( "garden.next": {"a": 1}, "other.app": true}})";
    SettingsStore store(file);
    store.define(garden_settings());
    check(store.settings().value("garden.grid") == SettingValue{"dots"} &&
        store.settings().value("garden.depth") == SettingValue{8.}, "One invalid value took the others with it");
    check(store.problem().find("garden.grid") != std::string::npos, "The invalid value was not reported");
    check(store.set("garden.labels", "off") && store.problem().empty(), "A change was not saved");
    const auto saved = read_file(file);
    for (const auto* kept : {"\"future\"", "\"waves\"", "\"garden.depth\": 8", "\"garden.next\"", "\"other.app\": true",
            "\"garden.labels\": false"})
        check(saved.find(kept) != std::string::npos, "A save lost an entry of the file");
    check(store.reset("garden.grid") && read_file(file).find("waves") == std::string::npos,
        "Resetting did not remove the invalid value");

    std::ofstream(file) << "{";
    SettingsStore broken(file);
    broken.define(garden_settings());
    check(!broken.problem().empty() && broken.set("garden.depth", 5.) &&
        broken.settings().value("garden.depth") == SettingValue{5.} && !broken.problem().empty() && read_file(file) == "{",
        "A damaged file was replaced, or blocked a change for this session");
}

void store_merges_windows() {
    const Temporary directory;
    const auto file = directory.path / "settings.json";
    SettingsStore first(file), second(file);
    first.define(garden_settings());
    second.define(garden_settings());
    check(first.set("garden.depth", 5.) && second.set("garden.grid", "lines") && first.set("garden.labels", "off") &&
        second.set("garden.depth", 6.), "A valid value was refused");
    SettingsStore third(file);
    third.define(garden_settings());
    check(third.settings().value("garden.depth") == SettingValue{6.} && third.settings().value("garden.grid") ==
        SettingValue{"lines"} && third.settings().value("garden.labels") == SettingValue{"off"} &&
        first.settings().value("garden.depth") == SettingValue{5.}, "Two windows overwrote each other's changes");
    check(third.set("garden.depth", 3.) && !third.settings().modified("garden.depth") &&
        read_file(file).find("garden.depth") == std::string::npos, "Choosing the default kept an override");
    third.set_workspace("north");
    check(third.set("garden.depth", 4., workspace) && !third.set("garden.depth", 13., workspace),
        "A workspace accepted the wrong value");
    third.set_workspace("south");
    check(third.settings().value("garden.depth") == SettingValue{3.}, "A value leaked into another workspace");
    SettingsStore reopened(file);
    reopened.define(garden_settings());
    reopened.set_workspace("north");
    check(reopened.settings().value("garden.depth") == SettingValue{4.}, "A workspace value was not saved");
}

void store_reports_changes() {
    std::vector<std::pair<SettingScope, std::string>> saves;
    bool fails = false;
    SettingsStore store(SettingsStore::Save([&](SettingScope scope, const std::vector<std::string>& ids) {
        if (fails) throw std::runtime_error("Disk full");
        for (const auto& id : ids) saves.emplace_back(scope, id);
    }));
    store.define(garden_settings());
    std::vector<std::pair<std::string, SettingValue>> seen;
    store.watch([&](std::string_view id, const SettingValue& value) { seen.emplace_back(id, value); });
    check(seen.size() == 3 && seen[2] == std::pair<std::string, SettingValue>{"garden.depth", 3.},
        "A watcher did not start with every value");
    seen.clear();
    check(store.set("garden.depth", 9., session) && saves.empty() && seen.size() == 1 &&
        !store.settings().modified("garden.depth"), "A session value was saved or not reported");
    check(store.set("garden.depth", 9.) && saves.size() == 1 && seen.size() == 1 &&
        !store.settings().override_value(session, "garden.depth"), "A change kept the session value or reported no change");
    check(store.set("garden.depth", 9.) && saves.size() == 1 && !store.set("garden.depth", 99.) &&
        !store.set("garden.unknown", 1.) && saves.size() == 1, "An unchanged or invalid value was saved");

    // A setting that answers another one, as a layout does.
    store.watch([&](std::string_view id, const SettingValue& value) {
        if (id == "garden.grid" && value == SettingValue{"lines"}) store.set("garden.labels", "off");
    });
    seen.clear();
    store.set("garden.grid", "lines");
    check(seen.size() == 2 && store.settings().value("garden.labels") == SettingValue{"off"} && saves.size() == 3,
        "A change made by a watcher was lost");
    fails = true;
    check(store.set("garden.depth", 2.) && store.settings().value("garden.depth") == SettingValue{2.} &&
        store.problem().find("Disk full") != std::string::npos, "A failed save hid its reason or undid the change");

    auto without = garden_settings();
    without.pop_back();
    seen.clear();
    store.define(without);
    check(!store.settings().find("garden.depth") && seen.empty(), "Removing a setting reported a change");
    store.define(garden_settings());
    check(store.settings().value("garden.depth") == SettingValue{2.} && seen.size() == 1,
        "A setting that came back lost its value");
}

void store_saves_several_changes_once() {
    std::vector<std::vector<std::string>> saves;
    SettingsStore store(SettingsStore::Save([&](SettingScope, const std::vector<std::string>& ids) {
        saves.push_back(ids);
    }));
    store.define(garden_settings());
    check(store.apply({{"garden.grid", "lines"}, {"garden.depth", 5.}}) && saves ==
        std::vector<std::vector<std::string>>{{"garden.grid", "garden.depth"}}, "Two changes were not one save");
    std::vector<SettingValue> grids;
    store.watch([&](std::string_view id, const SettingValue&) {
        if (id == "garden.grid") grids.push_back(store.settings().value("garden.depth"));
    });
    grids.clear();
    saves.clear();
    const auto revision = store.revision();
    check(store.apply({{"garden.grid", {}}, {"garden.labels", {}}, {"garden.depth", {}}}) && saves ==
        std::vector<std::vector<std::string>>{{"garden.grid", "garden.depth"}} && store.revision() == revision + 1 &&
        !store.settings().modified("garden.grid") && !store.settings().modified("garden.depth"),
        "Resetting several settings was not one save of those that changed");
    check(grids == std::vector<SettingValue>{3.}, "A watcher saw one of the changes without the others");
    check(!store.apply({{"garden.depth", 99.}, {"garden.unknown", 1.}, {"garden.grid", "lines"}}) &&
        store.settings().value("garden.grid") == SettingValue{"lines"} && !store.settings().modified("garden.depth"),
        "An invalid change was accepted, or took the valid one with it");
}

#endif

}

int main() {
    return run_cases("settings_test", {
        {"basic appearance", basic_appearance},
        {"workbench profiles", workbench_profiles},
        {"reserved definitions", reserved_definitions},
        {"framework rows", framework_rows},
        {"layered values", layered_values},
        {"hidden settings", hidden_settings},
        {"everyday words", everyday_words},
        {"shared forms", shared_forms},
        {"typed accessors", typed_accessors},
        {"tolerant restore", tolerant_restore},
#ifdef PORTABLE_PREFERENCES_FIXTURE
        {"portable profile contract", portable_schema},
        {"portable previous theme", portable_previous_theme},
        {"portable built-in themes", portable_builtin_themes},
        {"non-destructive sync", portable_conflict},
        {"local profile values", local_profile_values},
        {"store keeps what it does not own", store_keeps_what_it_does_not_own},
        {"store merges windows", store_merges_windows},
        {"store reports changes", store_reports_changes},
        {"store saves several changes once", store_saves_several_changes_once},
#endif
    });
}
