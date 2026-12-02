#pragma once

#include <string>
#include <string_view>

namespace rmlui_visual::web_bridge_detail {

std::string websocket_accept(std::string_view key);

}
