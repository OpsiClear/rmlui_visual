#pragma once

#include <rmlui_visual/settings.hpp>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// <application>/settings.json in the user's configuration folder, or an empty path without such a folder.
std::filesystem::path user_settings_file(std::string_view application);

// The one place that holds, changes and saves a host's settings, so that the panel, commands and application code cannot
// disagree. It belongs to the UI thread.
//
// The file is JSON: {"version": 1, "settings": {"<id>": value}, "workspaces": {"<name>": {"<id>": value}}}. An invalid
// value in it falls back to the default, and entries that nothing here defines stay in the file. A save writes only the
// entries that this store changed, so two windows keep each other's changes.
class SettingsStore {
public:
    using Save = std::function<void(SettingScope scope, const std::vector<std::string>& ids)>;
    using Watch = std::function<void(std::string_view id, const SettingValue& value)>;

    // An empty path keeps the values in memory.
    explicit SettingsStore(std::filesystem::path file = {});
    // For a host with a settings file of its own. `save` runs once after each user or workspace change, with the
    // settings that it changed, and throws to report a failure.
    explicit SettingsStore(Save save);
    SettingsStore(const SettingsStore&) = delete;
    SettingsStore& operator=(const SettingsStore&) = delete;

    // Replaces the definitions and reads their saved values. Call it again after an extension adds or removes settings.
    // Throws std::invalid_argument for an invalid or duplicate definition, and then changes nothing.
    void define(std::vector<SettingDefinition> definitions);
    // The object stays the same for the store's lifetime.
    const Settings& settings() const { return settings_; }

    // Both apply at once, end a session override of the setting, and then save. False means that the setting is unknown
    // or the value invalid, and changes nothing. A user value that equals the default removes the override. The forms of
    // shared_value() are accepted too, such as a theme's preset ID.
    bool set(std::string_view id, const SettingValue& value, SettingScope scope = SettingScope::User);
    bool reset(std::string_view id, SettingScope scope = SettingScope::User);
    struct Change {
        std::string id;
        std::optional<SettingValue> value;  // Nothing resets the setting.
    };
    // Several changes as one, with a single save. False means that an unknown setting or invalid value was left out.
    bool apply(const std::vector<Change>& changes, SettingScope scope = SettingScope::User);

    // Selects the values that SettingScope::Workspace refers to, such as those of a folder.
    void set_workspace(std::string name);
    // Adopts a model that the host prepared, such as after a profile switch, without saving it.
    void replace(Settings settings);

    // Reports each setting once now, and later each one whose value in effect changes. The callback must stay valid for
    // the store's lifetime, and may change settings.
    void watch(Watch watch);
    // Changes with the settings, their definitions or the workspace.
    std::uint64_t revision() const { return revision_; }

    // Text for the user about values that could not be read or saved, or nothing. An unsaved change stays in effect and
    // is saved with the next one.
    std::string problem() const;

private:
    using Values = std::map<std::string, ContextValue, std::less<>>;
    using Entry = std::pair<std::optional<std::string>, std::string>;  // A workspace or none, and a setting ID.

    std::filesystem::path file_;
    Save save_;
    Settings settings_{{}};
    // Values as the file spells them, with those that nothing defines.
    Values user_;
    std::map<std::string, Values, std::less<>> workspaces_;
    std::string workspace_;
    std::set<Entry> unsaved_;
    std::deque<Watch> watches_;  // Adding one during a call leaves the others in place.
    std::uint64_t revision_ = 0;
    const char* problem_ = nullptr;
    std::string detail_;

    Values& saved(SettingScope scope) { return scope == SettingScope::Workspace ? workspaces_[workspace_] : user_; }
    void remember(SettingScope scope, std::string_view id);
    void adopt(Settings settings);
    void notify(std::string_view id);
    void write(SettingScope scope, const std::vector<std::string>& ids);
    std::string merged(const std::optional<std::string>& current) const;
};

}
