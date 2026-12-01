#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace rmlui_visual {

// "$(name)" alone becomes an icon span, and other text renders as a label, so "\$(name)" shows the literal "$(name)".
// A glyph shaped as one token whose name is not a known icon throws std::invalid_argument("Unknown icon: " + name).
std::string glyph_markup(std::string_view glyph);
// Each "$(name)" with a known name becomes an icon span; unknown names and "\$(" stay literal; the rest is escaped.
std::string label_markup(std::string_view label);
// Like label_markup, for a flex container: each literal run sits in its own status-text element, because RmlUi
// gives bare text nodes in a flex container no lines.
std::string flex_label_markup(std::string_view label);
// True when the glyph is exactly one icon token. Its control centers the icon box with the has-icon class.
bool glyph_is_icon(std::string_view glyph);
// The label without its icon tokens, for code that measures text. The count receives the number of icons removed.
std::string label_text(std::string_view label, std::size_t* icons = nullptr);

}
