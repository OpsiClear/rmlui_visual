#pragma once

#include <rmlui_visual/color_theme.hpp>

#include <cmath>

namespace rmlui_visual {

inline double relative_luminance(const ThemeColor& color) {
    const auto linear = [](double channel) {
        const double value = channel / 255.0;
        return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b);
}

}
