#pragma once

#include <rmlui_visual/canvas_types.hpp>

#include <RmlUi/Core/Colour.h>
#include <RmlUi/Core/Types.h>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

// Test hook: the color IDs ids() examined.
inline std::size_t canvas_color_id_steps = 0;

inline constexpr std::string_view canvas_contrast_border = "contrastBorder";
inline constexpr std::string_view canvas_contrast_active_border = "contrastActiveBorder";
// The width of a high contrast outline.
inline constexpr double canvas_contrast_outline = 1; // dp

// The theme colors of one canvas: every color ID its layers use, plus the two contrast borders, read from the
// element's --vscode-<id> variables (the ID with '.' replaced by '-'), so a host's own body rule overrides them. A
// variable the element does not have, and a value that is not a color, read as transparent, as does an ID the theme
// leaves unset, whose variable holds a transparent color.
// A variable that reads no property, because the element does not have it or RmlUi cannot resolve it (RmlUi logs
// "Invalid substitution" on every such read), is read again only after a style change, so a broken host variable
// logs once per style sheet instead of once per frame.
class CanvasTheme {
    struct Entry {
        std::string variable;
        // How many layers use the ID; the contrast borders are always in use.
        std::size_t layers = 0;
        // Whether the color was read by a refresh, so a later different value is a change.
        bool resolved = false;
        // Whether the last read found no property; such an ID waits for a style change.
        bool missing = false;
        Rml::ColourbPremultiplied color{0, 0};
    };
    std::map<std::string, Entry, std::less<>> entries_;

    void add(std::string_view id);

public:
    CanvasTheme();

    // The items' distinct color IDs, sorted. Throws std::invalid_argument for an ID the registry lacks.
    static std::vector<std::string> ids(const std::vector<CanvasItem>& items);
    // Counts the IDs of a new layer as in use, and stops counting those of the layer it replaces or removes. An ID
    // that comes into use is read by the next refresh without counting as a change, since no built tile used it.
    void use(const std::vector<std::string>& added, const std::vector<std::string>& removed);
    // Reads every ID in use from the element and counts the variables read; true when a color that an earlier
    // refresh read differs. An ID whose last read found no property is skipped unless the styles changed since.
    bool refresh(Rml::Element& element, std::size_t& resolved, bool styles_changed);
    // Premultiplied; transparent for an empty ID or one not in use.
    Rml::ColourbPremultiplied color(std::string_view id) const;
    // None while the color is transparent, as in every theme without high contrast.
    std::optional<Rml::ColourbPremultiplied> contrast_border() const;
    std::optional<Rml::ColourbPremultiplied> contrast_active_border() const;
};

}
