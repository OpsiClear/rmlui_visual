#pragma once

#include <rmlui_visual/appearance_contract.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/settings_contract.hpp>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

// Session values come from a command line or an explicit override for one run. They are never saved, and do not make a
// setting count as modified.
enum class SettingScope { User, Workspace, Session };
using SettingValue = std::variant<std::string, double>;

// An open end is an infinity.
struct SettingRange { double minimum, maximum; };

struct SettingDefinition {
    std::string id, title, category;
    SettingValue initial;
    std::vector<std::string> choices;
    std::optional<SettingRange> range;
    std::string keywords;
    std::string description;
    std::vector<std::string> choice_labels;  // One per choice, or none to show the choices themselves.
    double step = 0;  // The increment of a number field. Values between two steps are valid.
    std::string unit;
    bool toggle = false;  // A checkbox. The choices are "off" and "on".
    std::string owner;  // The application or extension that declares it, and empty for the framework.
    bool hidden = false;  // Saved and portable, but never listed, found or counted as modified.
};

// System theme, continuous scale and text size for hosts implementing just these controls.
std::vector<SettingDefinition> appearance_settings();
// Built-in themes, stepped zoom, text size, density, reduced motion and signals.
std::vector<SettingDefinition> workbench_appearance_settings();
// The Settings panel's rows in its order: the core ones, which every host has, and those optional ones that the host
// implements and lists. An empty theme follows the host's manifest. Hidden toolbar and status items have no row here,
// because a list belongs to a portable profile.
std::vector<SettingDefinition> framework_settings(const std::vector<std::string>& optional = {});

class Settings {
    using Values = std::map<std::string, SettingValue, std::less<>>;
    std::vector<SettingDefinition> definitions_;
    std::map<std::string, std::size_t, std::less<>> index_;
    std::array<Values, 3> layers_;
    static std::size_t index(SettingScope scope) { return static_cast<std::size_t>(scope); }
    static bool valid(const SettingDefinition&, const SettingValue&);
    bool read(std::string_view payload, Values& values, std::vector<std::string>* rejected) const;

public:
    static constexpr std::size_t max_bytes = 64 * 1024;
    using Translate = std::function<std::string(const std::string&)>;

    explicit Settings(std::vector<SettingDefinition>);
    const std::vector<SettingDefinition>& definitions() const { return definitions_; }
    const SettingDefinition* find(std::string_view id) const;
    const SettingValue* override_value(SettingScope, std::string_view id) const;
    // Session, then workspace, then user, then the definition's initial value.
    const SettingValue& value(std::string_view id) const;
    bool bool_value(std::string_view id) const;
    double number_value(std::string_view id) const;
    std::string_view text_value(std::string_view id) const;
    const SettingValue& inherited(SettingScope, std::string_view id) const;
    // Whether the user or the workspace has a value of its own. A hidden setting never counts.
    bool modified(std::string_view id) const;
    bool set(SettingScope, std::string_view id, SettingValue);
    bool reset(SettingScope, std::string_view id);
    // Matches the English text and its translation: ID, title, description, category, owner, keywords, choices and the
    // current value. Also takes @modified, @id:, @category: and @extension. Leaves out hidden settings.
    std::vector<const SettingDefinition*> search(std::string_view query,
        std::string_view category = {}, const Translate& translate = {}) const;

    std::string serialize(SettingScope) const;
    // A rejected payload leaves the layer intact. Values of settings that are not defined here are kept, so that saving
    // does not lose them.
    bool restore(SettingScope, std::string_view);
    // As restore(), but an invalid value loses only itself. Returns the IDs that lost their value, or nothing when the
    // payload itself cannot be read and the layer is intact.
    std::optional<std::vector<std::string>> restore_valid(SettingScope, std::string_view);
};

float ui_text_scale(const Settings&);

// Typed accessors for SettingValue (manifest booleans are stored as "on" / "off" strings).
std::optional<bool> setting_bool(const SettingValue& value);
std::optional<double> setting_number(const SettingValue& value);
std::optional<std::string_view> setting_text(const SettingValue& value);
SettingValue make_bool_setting(bool enabled);

// A value as settings files, context keys and the web host hold it: a toggle as a boolean, a framework percentage as a
// number, and a theme as its preset ID.
ContextValue shared_value(const SettingDefinition& item, const SettingValue& value);
// The same value for Settings::set(), or nothing when its type does not fit. set() still checks its range and choices.
std::optional<SettingValue> setting_value(const SettingDefinition& item, const ContextValue& value);

// Sets config.<id> to the current value of every setting. A key changes only with its value.
void publish_settings(ContextKeyService& keys, const Settings& settings);

}
