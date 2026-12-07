#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace rmlui_visual {

// Computes the lowercase hexadecimal SHA-256 digest of a byte span.
std::string sha256_hex(const std::uint8_t* data, std::size_t size);
std::string sha256_hex(std::string_view bytes);

} // namespace rmlui_visual
