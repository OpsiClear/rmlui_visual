#pragma once

#include <rmlui_visual/ui_config.hpp>
#include <nlohmann/json.hpp>

namespace rmlui_visual::ui_config_detail {

// Share the binding schema without expanding binary previews into JSON numbers on the live bridge.
enum class PixelEncoding { Array, Binary };
nlohmann::json write_collection(const CollectionSnapshot& collection, PixelEncoding pixels);
nlohmann::json write_fields(const std::vector<UiPropertyFieldConfig>& fields, PixelEncoding pixels);
nlohmann::json write_status_bar(const std::vector<UiStatusBarItemConfig>& items);
nlohmann::json write_config(const UiConfig& config, PixelEncoding pixels);

}
