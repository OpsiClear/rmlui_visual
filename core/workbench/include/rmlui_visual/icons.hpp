#pragma once

#include <rmlui_visual/workbench.hpp>

#include <optional>
#include <string_view>

namespace rmlui_visual {

inline constexpr std::string_view icon_font_family = "Material Symbols";

// The codepoint of a Material Symbols name in the embedded subset; nullopt when the subset lacks it.
std::optional<char32_t> icon_codepoint(std::string_view name);

// The embedded subset, for hosts that draw the same icons with another toolkit. The bytes live as long as the process.
FontFace icon_font();

}
