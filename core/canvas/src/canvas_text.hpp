#pragma once

#include <rmlui_visual/canvas.hpp>

#include <RmlUi/Core/Colour.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/Texture.h>
#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/Vector2.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Rml {
class Element;
class RenderManager;
}

namespace rmlui_visual {

inline constexpr int canvas_min_text_px = 6, canvas_max_text_px = 96;
inline constexpr std::size_t canvas_max_text_sizes = 8;

// The byte offsets where elision may cut the text: 0 and the start of every code point that does not attach to the one
// before it (a combining mark, a variation selector or the zero width joiner), in ascending order.
std::vector<std::size_t> elision_cuts(std::string_view text);

// The pixel sizes one canvas draws text at, each a face of the element's font family from RmlUi's font engine. Faces
// live for the process and each adds an atlas, so a canvas keeps at most canvas_max_text_sizes of them per dp ratio.
// The default font engine draws one glyph per code point, left to right, without shaping: right-to-left runs draw in
// logical order and combining marks sit where the font's own metrics put them.
class CanvasText {
    struct Size {
        int px = 0;
        Rml::FontFaceHandle face = 0;
        Rml::FontEffectsHandle effects = 0;
        // The line's glyph box is ascent above the baseline and line_height - ascent below it.
        float ascent = 0, line_height = 0;
        // The face's atlas version when changed_versions() last looked.
        int version = 0;
    };
    std::vector<Size> sizes_;
    std::string family_;   // lowercase
    Rml::String language_;
    float ratio_ = 0;

public:
    // Reads font-family from the element's computed values and lowercases it; clears the sizes when it or the ratio
    // changes, and returns whether it did.
    bool use(Rml::Element& element, float ratio);
    // Forgets every size, as after RmlUi released its font faces.
    void clear();
    std::size_t sizes() const { return sizes_.size(); }
    // Once the set is full, an item may draw at any kept size, up to the largest.
    bool full() const { return sizes_.size() == canvas_max_text_sizes; }
    int largest_px() const;
    // The kept size for size_dp (Decision 1); counts a fallback when the set is full. Null when the family has no face.
    const Size* size(float size_dp, float ratio, CanvasStats& stats);
    float width(const Size& size, std::string_view text) const;
    // The longest prefix (by UTF-8 code point, never before a combining mark) that fits with an ellipsis (U+2026), or
    // the whole text when it fits, or the ellipsis alone, or empty when not even that fits.
    std::string elide(const Size& size, std::string_view text, float max_width) const;
    // Appends glyph meshes for one line whose baseline starts at origin (tile-local px), merging per texture.
    void generate(Rml::RenderManager& rm, const Size& size, std::string_view text, Rml::Vector2f origin,
            Rml::ColourbPremultiplied color, std::vector<std::pair<Rml::Texture, Rml::Mesh>>& out, CanvasStats& stats);
    // The face's current atlas version for a kept pixel size.
    int version(int px) const;
    // Sizes whose face version changed since the last call; tiles built against an older version are dropped.
    std::vector<int> changed_versions();
};

}
