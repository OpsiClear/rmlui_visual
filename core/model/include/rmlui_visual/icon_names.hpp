#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// The codepoint of a Material Symbols name in the embedded subset; nullopt when the subset lacks it.
std::optional<char32_t> icon_codepoint(std::string_view name);

// One run of a label: literal text, or the name of a known icon when icon is not empty.
struct IconSegment {
    std::string text, icon;
};

// Splits a label at its "$(name)" tokens. A token with a known name becomes an icon segment. An unknown name stays
// literal. "\$(" displays as a literal "$(" and the backslash is dropped. Adjacent literal runs are merged.
std::vector<IconSegment> parse_icon_label(std::string_view label);

// Removes each icon token and collapses the whitespace around it, so "$(check) Ready" becomes "Ready". An escaped
// token reads as its literal text. Use it for text that assistive technology reads where tokens render as icons.
std::string strip_icons(std::string_view text);

// The accessible name of a label that renders icons. An icon-only label takes the stripped fallback instead.
std::string accessible_icon_name(std::string_view label, std::string_view fallback);

}
