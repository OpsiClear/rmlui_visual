#pragma once

#include <rmlui_visual/settings.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

std::vector<SettingDefinition> editor_settings();

using PreferenceIds = std::vector<std::string>;
using PortableValue = std::variant<std::string, double, bool, PreferenceIds>;

// Only explicitly portable user overrides travel. Workspace overrides and
// settings contributed by a host or extension are never part of a transfer.
struct PortableProfile {
    std::map<std::string, PortableValue, std::less<>> user;
    std::map<std::string, std::optional<std::string>, std::less<>> bindings;
    std::optional<std::string> theme;
    // The user's other values, for a host that saves its profiles with write_local_preferences(). They never travel.
    // Without a map, capture and apply leave such values to the host.
    std::optional<std::map<std::string, SettingValue, std::less<>>> local_user{};

    const PreferenceIds& hidden(bool status) const;
    void set_hidden(bool status, PreferenceIds ids);
    void capture(const Settings& settings, const Settings& shortcuts);
    void capture_setting(const Settings& settings, std::string_view id);
    bool capture_binding(const Settings& shortcuts, std::string_view id);
    // Apply to staged models. Unknown commands and unsupported options stay
    // in the portable profile for other frontends, but cannot be activated.
    std::size_t apply(Settings& settings, Settings& shortcuts) const;
};

struct PortablePreferences {
    static constexpr std::size_t max_bytes = 1024 * 1024;
    std::string active = "Default";
    std::map<std::string, PortableProfile, std::less<>> profiles{{"Default", {}}};
    PortableProfile& current() { return profiles.at(active); }
    const PortableProfile& current() const { return profiles.at(active); }
    std::string validate_name(std::string_view name) const;
};

PortablePreferences parse_portable_preferences(std::string_view bytes);
std::string write_portable_preferences(const PortablePreferences&);
// The same for the host's own file, with each profile's local_user. Parsing also reads a portable file, and gives every
// profile a map.
PortablePreferences parse_local_preferences(std::string_view bytes);
std::string write_local_preferences(const PortablePreferences&);

enum class PreferenceCommand { Create, Switch, Export, Import, Connect, Sync, Disconnect, Restore };

// A file connection is an explicit, session-local grant. Edits push only
// against the last observed bytes; Sync also pulls remote-only changes.
class PreferenceFiles {
public:
    using Replace = std::function<void(PortablePreferences)>;
    bool connected() const { return !path_.empty(); }
    const std::filesystem::path& path() const { return path_; }
    bool can_restore() const { return previous_.has_value(); }
    const std::string& problem() const { return problem_; }
    void perform(PreferenceCommand, std::string_view input, const PortablePreferences& local, const Replace&);
    void push(const std::string& serialized);

private:
    std::filesystem::path path_;
    std::string observed_, baseline_, problem_;
    std::optional<PortablePreferences> previous_;
};

} // namespace rmlui_visual
