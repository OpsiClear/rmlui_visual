#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/preferences_editor.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

struct Studio;

struct StudioPreferenceValues {
    std::string theme = contract::theme_default, density = contract::density_default;
    std::optional<BuiltinTheme> theme_override;
    float zoom = static_cast<float>(contract::scale_default), text_size = static_cast<float>(contract::text_size_default);
    bool dim_inactive = false, reduced_motion = contract::reduced_motion_default, signals = contract::signals_default;
    std::string quick_input = "top", pinned_sizing = "normal";
    bool pinned_row = false, compact_rail = false, enable_preview = true;
    bool centered_layout = false, status_bar_visible = true;
    std::vector<std::string> hidden_tools, hidden_status;
    bool do_not_disturb = false;
};

class StudioPreferences {
public:
    using Field = std::variant<std::string StudioPreferenceValues::*, float StudioPreferenceValues::*,
        bool StudioPreferenceValues::*>;
    using Ids = std::vector<std::string>;

    // Empty path: isolated, in-memory preferences (offscreen Studio and checks).
    explicit StudioPreferences(std::filesystem::path file = {});
    StudioPreferences(std::filesystem::path file, const ActionRegistry& actions);
    const StudioPreferenceValues& values() const { return values_; }
    std::uint64_t revision() const { return revision_; }
    const std::string& profile() const { return profiles_.active; }
    std::filesystem::path user_folder() const { return file_.parent_path(); }
    void manage(PreferenceCommand, std::string_view input = {});
    std::string validate_name(std::string_view name) const;
    bool create_profile(std::string name);
    bool switch_profile(std::string_view name);
    void set_workspace(const std::filesystem::path& folder);

    // Direct controls change the effective layer. The settings editor explicitly chooses User or Workspace.
    bool set(std::string StudioPreferenceValues::* field, std::string value);
    bool set(float StudioPreferenceValues::* field, float value);
    bool set(bool StudioPreferenceValues::* field, bool value);
    bool set(Ids StudioPreferenceValues::* field, Ids ids);
    std::string edit(SettingScope scope, bool shortcuts, std::string_view id, std::optional<SettingValue> value);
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
    Settings settings_, keys_;
    StudioPreferenceValues values_;
    std::uint64_t revision_ = 0;
    // Only overrides are routed before Studio's default handlers. Empty IDs suppress removed defaults.
    std::map<std::string, std::string, std::less<>> overrides_;
    PreferencesEditor editor_;
    std::uint64_t editor_session_ = 0;
    float base_scale_ = 1, applied_scale_ = 1;
    std::optional<BuiltinTheme> applied_theme_;
    bool use_system_motion_ = false;

    bool read();
    void persist(const std::string& profiles);
    void save(bool user);
    void activate(const PortablePreferences&, bool persist);
    void restore_workspace(const Layer& layer);
    void resolve_values();
    void resolve_shortcuts();
    bool change(Field field, std::string value);
    void open_editor(Workbench& workbench, bool shortcuts, bool profiles = false);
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
