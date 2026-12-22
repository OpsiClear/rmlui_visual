#pragma once

#include <rmlui_visual/settings.hpp>

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace rmlui_visual::detail {

// One setting of a manifest. Its type follows the default. Throws std::invalid_argument that names the setting.
SettingDefinition read_setting(const nlohmann::json& row);
nlohmann::json write_setting(const SettingDefinition& setting);

// The settings of an application. Their IDs are unique and outside the framework's own prefixes.
std::vector<SettingDefinition> read_application_settings(const nlohmann::json& rows, const std::string& owner);
// IDs of optional framework settings, each at most once.
std::vector<std::string> read_optional_settings(const nlohmann::json& ids);

}
