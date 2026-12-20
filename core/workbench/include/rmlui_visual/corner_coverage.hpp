#pragma once

#include <algorithm>

namespace rmlui_visual {

// Pixel coordinates run inward from a box corner. In sixteenths of a pixel the
// 8 x 8 sample centers are odd integers, so circle tests need no floating point.
inline int corner_coverage(int x, int y, int radius) {
    if (radius <= 0 || x >= radius || y >= radius) return 64;
    const auto r = 16LL * radius;
    const auto dx = r - 16LL * x, dy = r - 16LL * y;
    const auto square = [](long long v) { return v * v; };
    if (square(dx - 1) + square(dy - 1) <= square(r)) return 64;
    if (square(dx - 15) + square(dy - 15) > square(r)) return 0;
    int samples = 0;
    for (int j = 1; j < 16; j += 2) {
        const auto limit = square(r) - square(dy - j);
        for (int i = 1; i < 16; i += 2) samples += square(dx - i) <= limit;
    }
    return samples;
}

inline int corner_channel(int back, int edge, int fill, int outer, int inner) {
    return (back * (64 - outer) + edge * (outer - inner) + fill * inner + 32) / 64;
}

enum class RoundedBoxEnd { Rounded, Square, Open };

// Emit non-overlapping local pixel rectangles (x, y, width, height, outer, inner).
// Adjacent controls share one seam by pairing a square end with an open end.
template <class Emit>
void rounded_box_spans(int width, int height, int radius, int border, Emit&& emit,
        RoundedBoxEnd left = RoundedBoxEnd::Rounded, RoundedBoxEnd right = RoundedBoxEnd::Rounded) {
    if (width <= 0 || height <= 0) return;
    const int limit = (width < height ? width : height) / 2;
    radius = std::clamp(radius, 0, limit);
    border = std::clamp(border, 0, limit);
    const int rows = radius > border ? radius : border;
    const int l = left == RoundedBoxEnd::Open ? 0 : border;
    const int r = right == RoundedBoxEnd::Open ? 0 : border;
    const int top_left = left == RoundedBoxEnd::Rounded ? rows : 0;
    const int top_right = right == RoundedBoxEnd::Rounded ? rows : 0;
    if (l && height > 2 * top_left) emit(0, top_left, l, height - 2 * top_left, 64, 0);
    if (r && height > 2 * top_right) emit(width - r, top_right, r, height - 2 * top_right, 64, 0);
    if (width > l + r && height > 2 * rows) emit(l, rows, width - l - r, height - 2 * rows, 64, 64);

    for (int y = 0; y < rows; ++y) {
        const auto pair = [&](int x, int w, int outer, int inner) {
            emit(x, y, w, 1, outer, inner);
            emit(x, height - 1 - y, w, 1, outer, inner);
        };
        int x = 0;
        for (; x < rows; ++x) {
            const int outer = corner_coverage(x, y, radius);
            if (!outer) continue;
            int inner = outer;
            if (border > 0) inner = x < border || y < border ? 0 :
                corner_coverage(x - border, y - border, radius - border);
            if (outer == 64 && (y < border || inner == 64)) break;
            if (left == RoundedBoxEnd::Rounded) pair(x, 1, outer, inner);
            if (right == RoundedBoxEnd::Rounded) pair(width - 1 - x, 1, outer, inner);
        }
        const int begin = left == RoundedBoxEnd::Rounded ? x : l;
        const int end = right == RoundedBoxEnd::Rounded ? width - x : width - r;
        if (end > begin) pair(begin, end - begin, 64, y < border ? 0 : 64);
    }
}

}
