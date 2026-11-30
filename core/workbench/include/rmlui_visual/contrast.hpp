#pragma once

#include <cstdint>
#include <optional>

namespace rmlui_visual {

// Opaque RGB in 0xRRGGBB form. Use the foreground from the same color pair.
struct ContrastColors {
    std::uint32_t window, text, highlight, highlight_text, disabled_text;

    bool operator==(const ContrastColors& other) const {
        return window == other.window && text == other.text && highlight == other.highlight &&
            highlight_text == other.highlight_text && disabled_text == other.disabled_text;
    }
    bool operator!=(const ContrastColors& other) const { return !(*this == other); }
};

// Read the Windows contrast setting and its current system colors.
std::optional<ContrastColors> system_contrast_colors();

}
