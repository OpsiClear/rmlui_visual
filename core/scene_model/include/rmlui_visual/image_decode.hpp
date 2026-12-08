#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rmlui_visual {

struct DecodedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

DecodedImage decode_png_rgba8(const std::uint8_t* data, std::size_t size);
DecodedImage decode_jpeg_rgba8(const std::uint8_t* data, std::size_t size);
DecodedImage decode_image_rgba8(const Blob& blob);

} // namespace rmlui_visual
