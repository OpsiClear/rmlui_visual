#pragma once

#include <rmlui_visual/appearance_contract.hpp>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

enum class SettingScope { User, Workspace };
using SettingValue = std::variant<std::string, double>;

struct SettingRange { double minimum, maximum; };

struct SettingDefinition {
    std::string id, title, category;
    SettingValue initial;
    std::vector<std::string> choices;
    std::optional<SettingRange> range;
    std::string keywords;
};

// System theme, continuous scale and text size for hosts implementing just these controls.
std::vector<SettingDefinition> appearance_settings();
// Built-in themes, stepped zoom, text size, density, reduced motion and signals.
std::vector<SettingDefinition> workbench_appearance_settings();

class Settings {
    using Values = std::map<std::string, SettingValue, std::less<>>;
    std::vector<SettingDefinition> definitions_;
    std::map<std::string, std::size_t, std::less<>> index_;
    std::array<Values, 2> layers_;
    static std::size_t index(SettingScope scope) { return static_cast<std::size_t>(scope); }
    static bool valid(const SettingDefinition&, const SettingValue&);

public:
    static constexpr std::size_t max_bytes = 64 * 1024;
    using Translate = std::function<std::string(const std::string&)>;

    explicit Settings(std::vector<SettingDefinition>);
    const std::vector<SettingDefinition>& definitions() const { return definitions_; }
    const SettingDefinition* find(std::string_view id) const;
    const SettingValue* override_value(SettingScope, std::string_view id) const;
    const SettingValue& value(std::string_view id) const;
    const SettingValue& inherited(SettingScope, std::string_view id) const;
    bool set(SettingScope, std::string_view id, SettingValue);
    bool reset(SettingScope, std::string_view id);
    std::vector<const SettingDefinition*> search(std::string_view query,
        std::string_view category = {}, const Translate& translate = {}) const;

    std::string serialize(SettingScope) const;
    // A rejected payload leaves the layer intact.
    bool restore(SettingScope, std::string_view);
};

float ui_text_scale(const Settings&);

}
