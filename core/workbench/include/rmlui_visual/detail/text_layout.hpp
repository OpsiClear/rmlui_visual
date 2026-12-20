#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual::text_detail {

// A host-supplied font engine owns its own face handles and fitting policy.
std::optional<std::string> elide(std::uintptr_t face, const char* language, std::string_view text, int width);

}
