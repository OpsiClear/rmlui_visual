#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

// The codepoint of a Material Symbols name in the embedded subset; nullopt when the subset lacks it.
std::optional<char32_t> icon_codepoint(std::string_view name);

// Removes each "$(name)" token with a known name and collapses the whitespace around it, so "$(check) Ready"
// becomes "Ready". Use it for text that assistive technology reads.
std::string strip_icons(std::string_view text);

}
