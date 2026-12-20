#pragma once

#include <rmlui_visual/icons.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Each "$(name)" with a known name becomes an icon span; unknown names and "\$(" stay literal; the rest is escaped.
std::string label_markup(std::string_view label);
// Like label_markup, for a flex container: each literal run sits in its own status-text element, because RmlUi
// gives bare text nodes in a flex container no lines.
std::string flex_label_markup(const std::vector<IconSegment>& segments);
// True when the glyph is exactly one icon token. Its control centers the icon box with the has-icon class.
bool glyph_is_icon(std::string_view glyph);

}
