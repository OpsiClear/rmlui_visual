#pragma once

#include <string_view>

#define RMLUI_VISUAL_VERSION_MAJOR 0
#define RMLUI_VISUAL_VERSION_MINOR 1
#define RMLUI_VISUAL_VERSION_PATCH 0
#define RMLUI_VISUAL_CONTRACT_VERSION 1

namespace rmlui_visual {

inline constexpr int contract_version = RMLUI_VISUAL_CONTRACT_VERSION;
inline constexpr std::string_view version_string = "0.1.0";

}
