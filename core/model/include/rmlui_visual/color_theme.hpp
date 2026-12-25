#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class ColorThemeType { Dark, Light, HighContrastDark, HighContrastLight };

// Straight (not premultiplied) RGBA: channels 0-255, alpha 0-1, as VS Code's Color.
struct ThemeColor {
    double r = 0, g = 0, b = 0, a = 1;
    bool operator==(const ThemeColor& other) const;
    bool operator!=(const ThemeColor& other) const;
};

// Accepts #RGB, #RGBA, #RRGGBB or #RRGGBBAA; anything else is nullopt.
std::optional<ThemeColor> parse_theme_color(std::string_view text);
// Always "#rrggbbaa", lower case, channels rounded to the nearest integer.
std::string css_color(const ThemeColor& color);

struct ColorValueNode;

// A VS Code ColorValue: nothing, a literal, a reference to another ID, or a transform.
struct ColorValue {
    enum class Kind { None, Literal, Reference, Darken, Lighten, Transparent, Opacity, Opaque, OneOf, LessProminent,
        IfDefinedThenElse, Mix };
    Kind kind = Kind::None;
    ThemeColor color;
    std::string id;
    std::shared_ptr<const ColorValueNode> node;
};

ColorValue no_color();
ColorValue literal(ThemeColor color);
ColorValue reference(std::string id);
ColorValue darken(ColorValue value, double factor);
ColorValue lighten(ColorValue value, double factor);
ColorValue transparent(ColorValue value, double factor);
ColorValue opacity(ColorValue value, double opacity);
ColorValue opaque(ColorValue value, ColorValue background);
ColorValue one_of(std::vector<ColorValue> values);
ColorValue less_prominent(ColorValue value, ColorValue background, double factor, double transparency);
ColorValue if_defined_then_else(std::string id, ColorValue then, ColorValue otherwise);
ColorValue mix(ColorValue color, ColorValue with, double ratio = 0.5);

struct ColorDefaults {
    ColorValue dark, light, high_contrast_dark, high_contrast_light;
};

class ColorRegistry {
    std::vector<std::string> order_;
    std::map<std::string, ColorDefaults, std::less<>> defaults_;

public:
    void add(std::string id, ColorDefaults defaults);
    bool contains(std::string_view id) const;
    std::vector<std::string> ids() const;
    const ColorDefaults* find(std::string_view id) const;
};

struct ColorTheme {
    std::string label;
    ColorThemeType type = ColorThemeType::Dark;
    std::map<std::string, ThemeColor, std::less<>> colors;
};
// A nullopt value is VS Code's "default": it hides the theme's color so the registry default applies.
using ColorCustomizations = std::map<std::string, std::optional<ThemeColor>, std::less<>>;
using ResolvedColors = std::map<std::string, ThemeColor, std::less<>>;

// VS Code's lookup order per ID: customizations, then the theme's colors, then the registry default for the theme's
// type. IDs that resolve to no color are absent. Reference cycles resolve to no color. The result holds every
// registry ID plus every ID the theme or the customizations set.
ResolvedColors resolve_colors(const ColorRegistry& registry, const ColorTheme& theme,
    const ColorCustomizations& customizations = {});

// The registered defaults of every VS Code color ID listed in tools/vscode_themes/color_ids.txt, and of every ID those
// defaults refer to, as VS Code 1.148.0 registers them.
const ColorRegistry& vscode_color_registry();

// Stable ordinal order shared with the UI configuration contract.
enum class BuiltinTheme {
    Dark2026, Light2026, HighContrastDark, HighContrastLight, DarkPlus, LightPlus, DarkModern, LightModern,
    VisualStudioDark, VisualStudioLight, Abyss, KimbieDark, Monokai, MonokaiDimmed, QuietLight, Red,
    SolarizedDark, SolarizedLight, TomorrowNightBlue, Obsidian, Paper
};

struct BuiltinThemeInfo {
    BuiltinTheme theme;
    std::string_view id; // Portable preset ID.
    std::string_view label;
};

// In BuiltinTheme order. Lookup also accepts legacy dark, light, hc-dark, hc-black and hc-light IDs.
const std::vector<BuiltinThemeInfo>& builtin_color_themes();
std::optional<BuiltinTheme> find_builtin_color_theme(std::string_view id);
// The theme's own colors after following its include chain, as VS Code 1.148.0 ships it.
const ColorTheme& builtin_color_theme(BuiltinTheme theme);

}
