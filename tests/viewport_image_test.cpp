#include <rmlui_visual/viewport_image.hpp>

#include "check.hpp"

#include <lodepng.h>

#include <algorithm>
#include <limits>
#include <string_view>

using namespace rmlui_visual;

namespace {

using Pixels = std::vector<std::uint8_t>;

Pixels decode(std::string_view png, unsigned width, unsigned height) {
    unsigned w = 0, h = 0;
    Pixels pixels;
    const auto error = lodepng::decode(pixels, w, h, reinterpret_cast<const unsigned char*>(png.data()), png.size());
    check(!error, "Viewport is not a decodable PNG");
    check(w == width && h == height, "Viewport changed aspect or dimensions");
    return pixels;
}

void rows_and_alpha() {
    const Pixels visible{255, 20, 10, 255, 15, 17, 21, 128};
    check(decode(encode_viewport_png(visible, 2, 1), 2, 1) == visible, "Changed straight RGBA values");
    const Pixels rows{255, 20, 10, 255, 15, 17, 21, 128, 15, 23, 42, 0, 4, 5, 6, 255};
    check(decode(encode_viewport_png(rows, 2, 2), 2, 2) ==
        Pixels{255, 20, 10, 255, 15, 17, 21, 128, 0, 0, 0, 0, 4, 5, 6, 255}, "Exposed hidden RGB");
    check(decode(encode_viewport_png(rows, 2, 2, true), 2, 2) ==
        Pixels{0, 0, 0, 0, 4, 5, 6, 255, 255, 20, 10, 255, 15, 17, 21, 128}, "Incorrect bottom-up conversion");
}

void fractional_reduction() {
    Pixels rows(1536 * 3 * 4);
    const Pixels edge{255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255};
    for (int y = 0; y < 3; ++y) std::copy(edge.begin(), edge.end(), rows.begin() + y * 1536 * 4);
    const auto reduced = decode(encode_viewport_png(rows, 1536, 3), 1024, 2);
    const Pixels expected{255, 0, 0, 170, 0, 0, 255, 170};
    check(std::equal(expected.begin(), expected.end(), reduced.begin()),
        "Thin features or transparent neighbors were incorrectly mixed");
}

void full_resolution() {
    constexpr int width = 1537;
    Pixels rows(width * 2 * 4, 255);
    rows[0] = 12;
    rows[4 * (width - 1) + 3] = 128;
    rows[4 * width + 1] = 7;
    rows[rows.size() - 2] = 42;
    check(decode(encode_full_viewport_png(rows, width, 2), width, 2) == rows,
        "Full-resolution export resized or changed the displayed pixels");
    std::swap_ranges(rows.begin(), rows.begin() + width * 4, rows.begin() + width * 4);
    const auto flipped = decode(encode_full_viewport_png(rows, width, 2, true), width, 2);
    check(flipped[0] == 12 && flipped[flipped.size() - 2] == 42, "Full-resolution export ignored row order");
}

void narrow_bottom_up() {
    Pixels column(8192 * 4);
    column[0] = 255;
    column[3] = 1;
    column[column.size() - 2] = 192;
    column.back() = 255;
    const auto reduced = decode(encode_viewport_png(column, 1, 8192, true), 1, 1024);
    check(reduced[2] == 192 && reduced[3] == 32, "Bottom-up reduction missed the top edge");
    check(reduced[reduced.size() - 4] == 0 && reduced.back() == 0, "Rounding alpha to zero retained hidden color");
}

void invalid_inputs() {
    const auto rejected = [](const Pixels& pixels, int w, int h) {
        for (const auto encode : {encode_viewport_png, encode_full_viewport_png}) {
            try {
                encode(pixels, w, h, false);
                return false;
            } catch (const std::invalid_argument&) {
            }
        }
        return true;
    };
    const int big = std::numeric_limits<int>::max();
    check(rejected({}, 0, 1) && rejected({}, 1, 0) && rejected(Pixels(4), -1, -1), "Accepted nonpositive dimensions");
    check(rejected(Pixels(4), big, big) && rejected(Pixels(8193 * 4), 8193, 1), "Accepted oversize dimensions");
    check(rejected(Pixels(3), 1, 1) && rejected(Pixels(5), 1, 1), "Accepted truncated or padded RGBA");
}

}

int main() {
    return run_cases("viewport_image_test.cpp", {
        {"rows_and_alpha", rows_and_alpha},
        {"fractional_reduction", fractional_reduction},
        {"full_resolution", full_resolution},
        {"narrow_bottom_up", narrow_bottom_up},
        {"invalid_inputs", invalid_inputs},
    });
}
