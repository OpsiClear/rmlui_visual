#include <rmlui_visual/icons.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>

extern const unsigned char rmlui_visual_icon_font_data[];
extern const unsigned long long rmlui_visual_icon_font_data_size;

namespace rmlui_visual {
namespace {

struct Icon {
    std::string_view name;
    char32_t codepoint;
};

// Generated from third_party/material-symbols/codepoints.txt and sorted by name.
constexpr Icon icons[] = {
#include "icon_table.inc"
};

}

std::optional<char32_t> icon_codepoint(std::string_view name) {
    const auto* end = std::end(icons);
    const auto* found = std::lower_bound(std::begin(icons), end, name,
        [](const Icon& icon, std::string_view key) { return icon.name < key; });
    if (found == end || found->name != name) return std::nullopt;
    return found->codepoint;
}

FontFace icon_font() {
    return {rmlui_visual_icon_font_data, static_cast<std::size_t>(rmlui_visual_icon_font_data_size),
        std::string(icon_font_family)};
}

}
