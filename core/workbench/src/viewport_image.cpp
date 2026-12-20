#include <rmlui_visual/viewport_image.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <stdlib.h>
#include <string.h>

// Hosts may already link an incompatible LodePNG decoder. Keep even the C entry points local.
#ifdef _MSC_VER
#pragma warning(push)
#endif
namespace {
#include <lodepng.cpp>
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace rmlui_visual {
namespace {

using Pixels = std::vector<std::uint8_t>;

Pixels downsample(const Pixels& rgba, int width, int height, bool bottom_up, int out_width, int out_height) {
    Pixels result(4 * out_width * out_height);
    // Intersect pixel footprints in integer units of 1/out_width and 1/out_height. Weight colors by
    // alpha so a fine line survives reduction without picking up RGB from invisible neighbors.
    const std::uint64_t area = width * height;
    for (int y = 0; y < out_height; ++y) {
        const int top = y * height, bottom = top + height;
        for (int x = 0; x < out_width; ++x) {
            const int left = x * width, right = left + width;
            std::uint64_t sum[4] = {};
            for (int sy = top / out_height; sy * out_height < bottom; ++sy) {
                const int dy = std::min(bottom, (sy + 1) * out_height) - std::max(top, sy * out_height);
                const auto* row = rgba.data() + 4 * width * (bottom_up ? height - 1 - sy : sy);
                for (int sx = left / out_width; sx * out_width < right; ++sx) {
                    const int dx = std::min(right, (sx + 1) * out_width) - std::max(left, sx * out_width);
                    const auto* pixel = row + 4 * sx;
                    const std::uint64_t weight = dx * dy * pixel[3];
                    sum[3] += weight;
                    for (int c = 0; c < 3; ++c) sum[c] += weight * pixel[c];
                }
            }
            auto* dst = result.data() + 4 * (y * out_width + x);
            dst[3] = static_cast<std::uint8_t>((sum[3] + area / 2) / area);
            if (dst[3]) {
                for (int c = 0; c < 3; ++c) dst[c] = static_cast<std::uint8_t>((sum[c] + sum[3] / 2) / sum[3]);
            }
        }
    }
    return result;
}

std::string encode_png(const Pixels& rgba, int width, int height, bool bottom_up, int max_edge) {
    if (!valid_viewport_image_dimensions(width, height)) throw std::invalid_argument("Invalid viewport dimensions");
    if (rgba.size() != std::size_t{4} * width * height)
        throw std::invalid_argument("Viewport RGBA byte count does not match its dimensions");

    Pixels prepared;
    const int edge = std::max(width, height);
    if (edge > max_edge) {
        const auto scaled = [edge, max_edge](int length) { return std::max(1, (length * max_edge + edge / 2) / edge); };
        const int out_width = scaled(width), out_height = scaled(height);
        prepared = downsample(rgba, width, height, bottom_up, out_width, out_height);
        width = out_width;
        height = out_height;
    } else {
        if (bottom_up && height > 1) {
            const int stride = 4 * width;
            prepared.reserve(rgba.size());
            for (auto end = rgba.end(); end != rgba.begin(); end -= stride)
                prepared.insert(prepared.end(), end - stride, end);
        }
        const auto& rows = prepared.empty() ? rgba : prepared;
        for (std::size_t i = 0; i < rows.size(); i += 4) {
            if (rows[i + 3] || !(rows[i] | rows[i + 1] | rows[i + 2])) continue;
            if (prepared.empty()) prepared = rgba;
            prepared[i] = prepared[i + 1] = prepared[i + 2] = 0;
        }
    }

    unsigned char* bytes = nullptr;
    std::size_t size = 0;
    const auto* pixels = prepared.empty() ? rgba.data() : prepared.data();
    const auto error = lodepng_encode32(&bytes, &size, pixels, width, height);
    const std::unique_ptr<unsigned char, decltype(&::free)> owner(bytes, &::free);
    if (error) throw std::runtime_error(std::string("Viewport PNG encoding failed: ") + lodepng_error_text(error));
    return {reinterpret_cast<const char*>(owner.get()), size};
}

}

std::string encode_viewport_png(const std::vector<std::uint8_t>& rgba, int width, int height, bool bottom_up) {
    return encode_png(rgba, width, height, bottom_up, 1024);
}

std::string encode_full_viewport_png(const std::vector<std::uint8_t>& rgba, int width, int height, bool bottom_up) {
    return encode_png(rgba, width, height, bottom_up, viewport_image_max_dimension);
}

}
