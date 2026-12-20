#include <rmlui_visual/icons.hpp>

#include "symbol_paths.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <iterator>
#include <vector>

extern const unsigned char rmlui_visual_icon_font_data[];
extern const unsigned long long rmlui_visual_icon_font_data_size;

namespace rmlui_visual {
namespace {

struct SymbolPath {
    std::string_view name;
    std::initializer_list<std::initializer_list<int>> contours;
};

const SymbolPath symbols[] = {
#include "symbol_paths.inc"
};

const SymbolPath* find_symbol(std::string_view name) {
    const auto* it = std::lower_bound(std::begin(symbols), std::end(symbols), name,
        [](const SymbolPath& path, std::string_view key) { return path.name < key; });
    return it != std::end(symbols) && it->name == name ? it : nullptr;
}

// Match the browser's nonzero winding and integer span endpoints. Sixteen
// rows resolve a 1/16-em stroke at every whole device-pixel size.
void rasterize(const SymbolPath& path, int size, std::vector<IconSpan>& spans) {
    constexpr int rows = 16, columns = 32, samples = rows * columns;
    constexpr int dy = 1024 / rows, dx = 1024 / columns;
    std::vector<int> crossings;
    std::vector<int> coverage(size);
    for (int y = 0; y < size; ++y) {
        std::fill(coverage.begin(), coverage.end(), 0);
        for (int sample = 0; sample < rows; ++sample) {
            const int scan = (y * rows + sample) * dy + dy / 2;
            crossings.clear();
            for (auto contour : path.contours) {
                auto a = contour.end() - 2;
                for (auto b = contour.begin(); b != contour.end(); a = b, b += 2) {
                    if ((a[1] * size > scan) == (b[1] * size > scan)) continue;
                    const double x = a[0] * size + double(b[0] - a[0]) * (scan - a[1] * size) / (b[1] - a[1]);
                    const int end = std::clamp(int(std::floor((x + dx / 2) / dx)), 0, size * columns);
                    crossings.push_back(end * 2 + (b[1] > a[1]));
                }
            }
            std::sort(crossings.begin(), crossings.end());
            int winding = 0, start = 0;
            for (int edge : crossings) {
                const int end = edge / 2;
                if (winding) {
                    while (start < end) {
                        const int x = start / columns;
                        const int next = std::min(end, (x + 1) * columns);
                        coverage[x] += next - start;
                        start = next;
                    }
                }
                winding += (edge & 1) ? 1 : -1;
                start = end;
            }
        }
        for (int x = 0; x < size;) {
            const int start = x;
            const int count = coverage[x++];
            while (x < size && coverage[x] == count) ++x;
            const auto alpha = static_cast<std::uint8_t>((count * 255 + samples / 2) / samples);
            if (alpha) spans.push_back({start, y, x - start, alpha});
        }
    }
}

}

bool has_symbol_path(std::string_view name) { return find_symbol(name) != nullptr; }

std::vector<IconSpan> icon_spans(std::string_view name, int size) {
    std::vector<IconSpan> spans;
    const auto* path = find_symbol(name);
    if (path && size > 0) rasterize(*path, size, spans);
    return spans;
}

IconMesh icon_mesh(std::string_view name, float width, float height, Color color) {
    const auto* path = find_symbol(name);
    const auto size = static_cast<int>(std::lround(std::min(width, height)));
    if (!path || size <= 0 || !color[3]) return {};
    if (color[3] != 255) {
        for (int i = 0; i < 3; ++i)
            color[i] = static_cast<std::uint8_t>((color[i] * color[3] + 127) / 255);
    }

    // Keep the last physical mask per symbol so a tint change never has to
    // rescan the outline. The texture, like a CSS mask layer, stores byte
    // products: multiplying by vertex ink in the shader loses low bits.
    struct Mask {
        int size = 0;
        std::vector<IconSpan> spans;
    };
    static thread_local Mask masks[std::size(symbols)];
    auto& mask = masks[path - symbols];
    if (mask.size != size) {
        mask.spans.clear();
        rasterize(*path, size, mask.spans);
        mask.size = size;
    }

    IconMesh mesh;
    mesh.texture_width = mesh.texture_height = size;
    mesh.premultiplied_rgba.resize(std::size_t(size) * size * 4);
    for (const auto& span : mask.spans) {
        auto* row = mesh.premultiplied_rgba.data() + (std::size_t(span.y) * size + span.x) * 4;
        Color ink;
        for (std::size_t i = 0; i < ink.size(); ++i)
            ink[i] = static_cast<std::uint8_t>((color[i] * span.alpha + 127) / 255);
        for (int i = 0; i < span.width; ++i) row = std::copy(ink.begin(), ink.end(), row);
    }
    const float x = std::round((width - size) / 2), y = std::round((height - size) / 2);
    constexpr Color white{255, 255, 255, 255};
    mesh.vertices = {{x, y, 0, 0, white}, {x + size, y, 1, 0, white},
        {x + size, y + size, 1, 1, white}, {x, y + size, 0, 1, white}};
    mesh.triangles = {0, 1, 2, 0, 2, 3};
    return mesh;
}

FontFace icon_font() {
    return {rmlui_visual_icon_font_data, static_cast<std::size_t>(rmlui_visual_icon_font_data_size),
        std::string(icon_font_family)};
}

}
