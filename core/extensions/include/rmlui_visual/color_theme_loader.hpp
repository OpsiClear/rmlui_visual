#pragma once

#include <rmlui_visual/color_theme.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

struct ColorThemeLoad {
    std::optional<ColorTheme> theme;
    std::string error;
    std::vector<std::string> diagnostics;
};

// VS Code's loader rules: JSONC, include first (relative to the including file, at most 16 deep), later files win per
// ID, "default" deletes, non-strings are ignored, and an invalid color becomes red with a diagnostic. Never throws for
// file content.
ColorThemeLoad load_color_theme(const std::filesystem::path& file, ColorThemeType type, std::string label = {});

struct ThemeContribution {
    std::string id, label;
    ColorThemeType type = ColorThemeType::Dark;
    std::filesystem::path file;
};

struct ThemeExtension {
    std::vector<ThemeContribution> themes;
    std::string error;
};

// Reads contributes.themes from an unpacked extension's package.json. Paths are made absolute against the folder.
ThemeExtension read_theme_extension(const std::filesystem::path& folder);

}
