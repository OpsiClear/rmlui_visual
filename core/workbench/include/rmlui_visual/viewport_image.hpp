#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rmlui_visual {

// Apply both limits before reading back a viewport texture.
inline constexpr int viewport_image_max_dimension = 8192;
inline constexpr int viewport_image_max_pixels = 16 * 1024 * 1024;

inline constexpr bool valid_viewport_image_dimensions(int width, int height) {
    return width > 0 && height > 0 && width <= viewport_image_max_dimension && height <= viewport_image_max_dimension &&
        width <= viewport_image_max_pixels / height;
}

// Encode tightly packed straight RGBA8 rows (top first unless bottom_up) as binary PNG.
// Fits within 1024 x 1024 without upscaling and clears RGB under zero alpha. May run on a worker.
// Throws std::invalid_argument for invalid dimensions or byte count, std::runtime_error on codec failure.
std::string encode_viewport_png(const std::vector<std::uint8_t>& rgba, int width, int height, bool bottom_up = false);

// Same input and limits, but export every texel at the original viewport dimensions.
std::string encode_full_viewport_png(const std::vector<std::uint8_t>& rgba, int width, int height, bool bottom_up = false);

}
