#include "contrast_stylesheet.hpp"

#include <RmlUi/Core/ElementDocument.h>
#include <array>
#include <utility>

namespace rmlui_visual {

void apply_theme_type(Rml::ElementDocument& document, ColorThemeType type) {
    document.SetClass("vs", type == ColorThemeType::Light);
    document.SetClass("vs-dark", type == ColorThemeType::Dark);
    document.SetClass("hc-black", type == ColorThemeType::HighContrastDark);
    document.SetClass("hc-light", type == ColorThemeType::HighContrastLight);
    document.SetClass("light", type == ColorThemeType::Light);
    document.SetClass("contrast",
        type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight);
}

void apply_contrast(Rml::ElementDocument& document, const std::optional<ContrastColors>& colors) {
    const std::pair<const char*, std::uint32_t ContrastColors::*> roles[] = {
        {"--workbench-contrast-window", &ContrastColors::window},
        {"--workbench-contrast-text", &ContrastColors::text},
        {"--workbench-contrast-highlight", &ContrastColors::highlight},
        {"--workbench-contrast-highlight-text", &ContrastColors::highlight_text},
        {"--workbench-contrast-disabled", &ContrastColors::disabled_text},
    };
    if (!colors) {
        for (const auto& role : roles) document.RemoveProperty(role.first);
        return;
    }
    constexpr char digits[] = "0123456789abcdef";
    for (const auto& role : roles) {
        const auto rgb = (*colors).*role.second;
        std::array<char, 8> hex{'#'};
        for (unsigned i = 0; i < 6; ++i) hex[i + 1] = digits[(rgb >> (20 - i * 4)) & 0xf];
        document.SetProperty(role.first, hex.data());
    }
}

}
