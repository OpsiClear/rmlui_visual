#include <rmlui_visual/icons.hpp>

#include <cstddef>

extern const unsigned char rmlui_visual_icon_font_data[];
extern const unsigned long long rmlui_visual_icon_font_data_size;

namespace rmlui_visual {

FontFace icon_font() {
    return {rmlui_visual_icon_font_data, static_cast<std::size_t>(rmlui_visual_icon_font_data_size),
        std::string(icon_font_family)};
}

}
