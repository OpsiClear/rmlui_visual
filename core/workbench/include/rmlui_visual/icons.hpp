#pragma once

#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/workbench.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr std::string_view icon_font_family = "Material Symbols";

// The embedded subset, for hosts that draw the same icons with another toolkit. The bytes live as long as the process.
FontFace icon_font();

// Markup for a host's content document using Workbench::theme_stylesheet(). A single "$(name)" uses the shared
// icon renderer; other text renders as a label, so "\$(name)" shows the literal "$(name)".
// A glyph shaped as one token whose name is not a known icon throws std::invalid_argument("Unknown icon: " + name).
std::string glyph_markup(std::string_view glyph);

// Runs of equal, nonzero alpha in a square of device pixels, from the top left.
// Empty for names without a vector outline. Hosts can cache by name and size.
struct IconSpan {
    int x, y, width;
    std::uint8_t alpha;
};

std::vector<IconSpan> icon_spans(std::string_view name, int size);

// IconBuilder for shared vector symbols. The box is in device pixels and the
// input is straight RGBA. Unknown names or an empty box produce an empty mesh.
IconMesh icon_mesh(std::string_view name, float width, float height, Color color);

}
