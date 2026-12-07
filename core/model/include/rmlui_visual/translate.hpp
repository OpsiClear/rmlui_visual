#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace rmlui_visual {

using Translate = std::function<std::string(std::string_view)>;

} // namespace rmlui_visual
