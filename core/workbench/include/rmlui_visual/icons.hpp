#pragma once

#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/workbench.hpp>

#include <string_view>

namespace rmlui_visual {

inline constexpr std::string_view icon_font_family = "Material Symbols";

// The embedded subset, for hosts that draw the same icons with another toolkit. The bytes live as long as the process.
FontFace icon_font();

}
