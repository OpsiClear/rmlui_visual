#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/preferences_editor.hpp>
#include <rmlui_visual/settings_store.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

struct Studio;

// The user's profiles and each folder's own values, in one file. The settings of the active profile and folder live in
// a store that the Settings panel edits, and shortcuts beside it.
class StudioPreferences {
public:
    using Ids = PreferenceIds;

    // Empty path: isolated, in-memory preferences (offscreen Studio and checks).
    explicit StudioPreferences(std::filesystem::path file = {});
    StudioPreferences(std::filesystem::path file, const ActionRegistry& actions);
    StudioPreferences(const StudioPreferences&) = delete;
    StudioPreferences& operator=(const StudioPreferences&) = delete;
    // Starts over from another file. Session values, such as a forced language, stay.
    void load(std::filesystem::path file, const ActionRegistry& actions);

    SettingsStore& store() { return store_; }
    const Settings& settings() const { return store_.settings(); }
    const std::string& value(std::string_view id) const { return std::get<std::string>(settings().value(id)); }
    bool on(std::string_view id) const { return value(id) == "on"; }
    float zoom() const;
    // Toolbar or status bar items that the active profile hides.
    const Ids& hidden(bool status) const { return profiles_.current().hidden(status); }
    std::uint64_t revision() const { return revision_ + store_.revision(); }
    const std::string& profile() const { return profiles_.active; }
    std::filesystem::path user_folder() const { return file_.parent_path(); }
    void manage(PreferenceCommand, std::string_view input = {});
    std::string validate_name(std::string_view name) const;
    bool create_profile(std::string name);
    bool switch_profile(std::string_view name);
    void set_workspace(const std::filesystem::path& folder);

    // Commands change the value in effect: the workspace's when it has one. The panel chooses User or Workspace.
    bool set(std::string_view id, std::string_view value);
    void toggle(std::string_view id) { set(id, on(id) ? "off" : "on"); }
    bool set_hidden(bool status, Ids ids);
    std::string edit_shortcut(SettingScope scope, std::string_view id, std::optional<SettingValue> value);
    std::string_view shortcut(std::string_view id, std::string_view fallback = {}) const;
    bool uses_default_shortcut(std::string_view id) const;
    bool matches(std::string_view id, int key, int mods) const;

private:
    struct Layer { std::string settings, shortcuts; };
    using Layers = std::map<std::string, Layer, std::less<>>;
    std::filesystem::path file_, document_, startup_folder_;
    Layers workspaces_;
    PortablePreferences profiles_;
    PreferenceFiles files_;
    std::string workspace_, notice_;
    std::optional<std::string> disk_;
    SettingsStore store_;
    Settings keys_{{}};
    std::uint64_t revision_ = 0;
    // Only overrides are routed before Studio's default handlers. Empty IDs suppress removed defaults.
    std::map<std::string, std::string, std::less<>> overrides_;
    PreferencesEditor editor_;
    std::uint64_t editor_session_ = 0;
    float base_scale_ = 1, applied_scale_ = 1;
    std::optional<std::uint64_t> published_;
    bool use_system_motion_ = false;

    bool read();
    void persist(const PortablePreferences& profiles);
    void save(bool user);
    void save_settings(SettingScope scope, const std::vector<std::string>& ids);
    void save_or_notice(bool user);
    void activate(const PortablePreferences&, bool persist);
    void restore_workspace(const Layer& layer);
    void resolve_shortcuts();
    void open_editor(Workbench& workbench, bool profiles);
    bool editing(const Workbench& workbench) const;

    friend void register_preference_actions(Studio&, bool);
    friend void apply_preferences(Studio&);
    friend bool present_preferences(Studio&, const Rect&);
    friend bool dispatch_preferences(Studio&);
    friend bool preference_shortcut(Studio&, int, int, int);
};

void register_preference_actions(Studio& studio, bool load_preferences);
void apply_preferences(Studio& studio);
bool present_preferences(Studio& studio, const Rect& bounds);
bool dispatch_preferences(Studio& studio);
bool preference_shortcut(Studio& studio, int key, int action, int mods);

namespace studio_check {
void check_preferences(Studio& studio);
}

} // namespace rmlui_visual
