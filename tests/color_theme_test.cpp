#include <rmlui_visual/color_theme.hpp>

#include "check.hpp"

#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using namespace rmlui_visual;

std::string color_ids_path;

ColorDefaults same(const ColorValue& value) { return {value, value, value, value}; }

ThemeColor hex(const char* text) { return *parse_theme_color(text); }

std::string resolved(const ResolvedColors& colors, const char* id) {
    auto found = colors.find(id);
    return found == colors.end() ? "none" : css_color(found->second);
}

}

int main(int argc, char** argv) {
    if (argc > 1) color_ids_path = argv[1];
    return run_cases("color_theme_test", {
        {"nan_opacity_has_a_defined_byte_value", [] {
            ColorRegistry registry;
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            registry.add("a", same(opacity(literal(hex("#ffffff")), nan)));
            const auto colors = resolve_colors(registry, {});
            check(colors.at("a").a == 0, "NaN opacity escaped the RGBA constructor");
            check(resolved(colors, "a") == "#ffffff00" && colors.at("a") == ThemeColor{255, 255, 255, 0},
                "transparent white has inconsistent bytes");
            check(css_color({nan, 1e300, -1e300, nan}) == "#00ff0000", "nonfinite channels have undefined bytes");
        }},
        {"registry_rejects_malformed_transforms", [] {
            ColorValue missing;
            missing.kind = ColorValue::Kind::Darken;
            auto wrong_arity = darken(literal(hex("#ffffff")), .5);
            wrong_arity.kind = ColorValue::Kind::Mix;
            for (const auto& invalid : {missing, wrong_arity, one_of({missing})}) {
                for (int slot = 0; slot < 4; ++slot) {
                    ColorRegistry registry;
                    ColorDefaults defaults;
                    if (slot == 0) defaults.dark = invalid;
                    else if (slot == 1) defaults.light = invalid;
                    else if (slot == 2) defaults.high_contrast_dark = invalid;
                    else defaults.high_contrast_light = invalid;
                    bool rejected = false;
                    try { registry.add("invalid", defaults); }
                    catch (const std::invalid_argument&) { rejected = true; }
                    check(rejected && registry.ids().empty() && !registry.find("invalid"),
                        "a malformed transform was registered");
                }
            }
        }},
        {"transforms_cannot_resolve_a_reference_cycle", [] {
            ColorRegistry registry;
            const auto white = literal(hex("#ffffff"));
            registry.add("a", same(mix(reference("a"), white, .5)));
            registry.add("b", same(mix(reference("c"), white, .5)));
            registry.add("c", same(reference("b")));
            registry.add("choice", same(one_of({reference("choice"), white})));
            registry.add("independent", same(mix(reference("missing"), white, .5)));
            const auto colors = resolve_colors(registry, {});
            check(!colors.count("a") && !colors.count("b") && !colors.count("c") && !colors.count("choice"),
                "a transform supplied a color for a cyclic ID");
            check(resolved(colors, "independent") == "#7f7f7f80", "an ordinary missing operand changed");
            ColorTheme theme;
            theme.colors["a"] = hex("#ffffff");
            check(resolved(resolve_colors(registry, theme), "a") == "#ffffffff", "a theme could not break the cycle");
        }},
        {"parses_vscode_hex_forms", [] {
            check(parse_theme_color("#abc") == ThemeColor{170, 187, 204, 1}, "#RGB");
            check(css_color(*parse_theme_color("#AABBCCDD")) == "#aabbccdd", "#RRGGBBAA round trip");
            check(!parse_theme_color("abc") && !parse_theme_color("#ab") && !parse_theme_color("#gggggg"), "invalid forms");
            check(css_color(*parse_theme_color("#f008")) == "#ff000088", "#RGBA");
        }},
        {"transforms_match_vscode", [] {
            ColorRegistry registry;
            registry.add("a", same(literal(hex("#808080"))));
            registry.add("white", same(literal(hex("#ffffff"))));
            registry.add("t", same(transparent(reference("white"), 0.5)));
            registry.add("d", same(darken(reference("a"), 0.5)));
            registry.add("l", same(lighten(literal(hex("#404040")), 0.5)));
            registry.add("o", same(opaque(literal(hex("#ffffff40")), literal(hex("#000000")))));
            registry.add("one", same(one_of({no_color(), reference("a")})));
            registry.add("op", same(opacity(literal(hex("#ff000080")), 1.0)));
            registry.add("cond", same(if_defined_then_else("x", literal(hex("#111111")), literal(hex("#222222")))));
            // mix: r = 0 + (255 - 0) * 0.25 = 63.75, truncated to 63 as VS Code's RGBA constructor does.
            registry.add("mix", same(mix(literal(hex("#000000")), literal(hex("#ffffff")), 0.25)));
            // less_prominent(#808080, #000000, 0.5, 0.5): #808080 is not darker than black, so getDarkerColor darkens
            // it by 0.5 * (lum - 0) / lum = 0.5. HSL lightness 0.502 becomes 0.251, which is 64 per channel, and
            // transparent(0.5) gives alpha 128.
            registry.add("lp", same(less_prominent(reference("a"), literal(hex("#000000")), 0.5, 0.5)));
            // With no background the color is made transparent by factor * transparency = 0.25, which is 64.
            registry.add("lp_none", same(less_prominent(reference("a"), no_color(), 0.5, 0.5)));

            // VS Code divides 0 by 0 for black on black, and NaN lightness becomes channel 0 in the RGBA constructor.
            registry.add("lp_black", same(less_prominent(literal(hex("#000000")), literal(hex("#000000")), 0.3, 0.6)));

            ColorTheme theme;
            auto colors = resolve_colors(registry, theme);
            check(resolved(colors, "lp_black") == "#00000099", "less_prominent black on black");
            check(resolved(colors, "t") == "#ffffff80", "transparent");
            check(resolved(colors, "d") == "#404040ff", "darken");
            check(resolved(colors, "l") == "#606060ff", "lighten");
            check(resolved(colors, "o") == "#404040ff", "opaque");
            check(resolved(colors, "one") == "#808080ff", "one_of");
            check(resolved(colors, "op") == "#ff0000ff", "opacity");
            check(resolved(colors, "cond") == "#222222ff", "else branch when x is unset");
            check(resolved(colors, "mix") == "#3f3f3fff", "mix");
            check(resolved(colors, "lp") == "#40404080", "less_prominent");
            check(resolved(colors, "lp_none") == "#80808040", "less_prominent without background");

            theme.colors["x"] = hex("#ffffff");
            check(resolved(resolve_colors(registry, theme), "cond") == "#111111ff", "then branch when the theme sets x");
        }},
        {"lookup_order_and_types", [] {
            ColorRegistry registry;
            registry.add("c", {literal(hex("#111111")), literal(hex("#eeeeee")), literal(hex("#222222")),
                literal(hex("#dddddd"))});
            registry.add("unset", same(no_color()));
            ColorTheme theme;
            check(resolved(resolve_colors(registry, theme), "c") == "#111111ff", "dark default");
            check(resolved(resolve_colors(registry, theme), "unset") == "none", "no default");
            theme.type = ColorThemeType::Light;
            check(resolved(resolve_colors(registry, theme), "c") == "#eeeeeeff", "light default");
            theme.type = ColorThemeType::HighContrastDark;
            check(resolved(resolve_colors(registry, theme), "c") == "#222222ff", "hc dark default");
            theme.type = ColorThemeType::HighContrastLight;
            check(resolved(resolve_colors(registry, theme), "c") == "#ddddddff", "hc light default");
            theme.colors["c"] = hex("#123456");
            check(resolved(resolve_colors(registry, theme), "c") == "#123456ff", "theme overrides default");
            ColorCustomizations customizations{{"c", hex("#654321")}};
            check(resolved(resolve_colors(registry, theme, customizations), "c") == "#654321ff", "customization wins");
        }},
        {"default_customization_hides_theme_color", [] {
            ColorRegistry registry;
            registry.add("x", same(literal(hex("#111111"))));
            registry.add("cond", same(if_defined_then_else("x", literal(hex("#aaaaaa")), literal(hex("#bbbbbb")))));
            ColorTheme theme;
            theme.colors["x"] = hex("#123456");
            check(resolved(resolve_colors(registry, theme), "x") == "#123456ff", "theme color");
            check(resolved(resolve_colors(registry, theme), "cond") == "#aaaaaaff", "defined by the theme");
            ColorCustomizations customizations{{"x", std::nullopt}};
            auto colors = resolve_colors(registry, theme, customizations);
            check(resolved(colors, "x") == "#111111ff", "registry default applies");
            check(resolved(colors, "cond") == "#bbbbbbff", "ID is undefined");
        }},
        {"cycles_resolve_to_nothing", [] {
            ColorRegistry registry;
            registry.add("a", same(reference("b")));
            registry.add("b", same(reference("a")));
            registry.add("ok", same(literal(hex("#010203"))));
            auto colors = resolve_colors(registry, ColorTheme{});
            check(!colors.count("a") && !colors.count("b"), "cycle members are absent");
            check(resolved(colors, "ok") == "#010203ff", "other IDs still resolve");
        }},
        {"registry_rejects_duplicates", [] {
            ColorRegistry registry;
            registry.add("a", same(no_color()));
            bool threw = false;
            try {
                registry.add("a", same(no_color()));
            } catch (const std::invalid_argument&) {
                threw = true;
            }
            check(threw && registry.contains("a") && registry.ids().size() == 1, "duplicate ID");
        }},
        {"builtin_catalog_and_legacy_ids", [] {
            const auto& catalog = builtin_color_themes();
            check(catalog.size() == 21, "missing built-in color theme (19 VS Code + Obsidian/Paper)");
            for (std::size_t i = 0; i < catalog.size(); ++i) {
                const auto& entry = catalog[i];
                check(!entry.id.empty() && static_cast<std::size_t>(entry.theme) == i &&
                    find_builtin_color_theme(entry.id) == entry.theme, "unreachable or ambiguous theme preset");
                const auto& theme = builtin_color_theme(entry.theme);
                check(!entry.label.empty() && theme.label == entry.label, "catalog and theme labels differ");
            }
            check(find_builtin_color_theme("dark") == BuiltinTheme::Obsidian &&
                find_builtin_color_theme("light") == BuiltinTheme::Paper &&
                find_builtin_color_theme("dark-2026") == BuiltinTheme::Dark2026 &&
                find_builtin_color_theme("light-2026") == BuiltinTheme::Light2026 &&
                find_builtin_color_theme("hc-dark") == BuiltinTheme::HighContrastDark &&
                find_builtin_color_theme("hc-black") == BuiltinTheme::HighContrastDark &&
                find_builtin_color_theme("hc-light") == BuiltinTheme::HighContrastLight,
                "native default, VS Code, and high-contrast IDs");
            const auto& obsidian = builtin_color_theme(BuiltinTheme::Obsidian);
            const auto& paper = builtin_color_theme(BuiltinTheme::Paper);
            check(obsidian.type == ColorThemeType::Dark && obsidian.label == "Obsidian" &&
                obsidian.colors.at("editor.background") == hex("#111216") &&
                obsidian.colors.at("foreground") == hex("#e6eaf0"),
                "Obsidian default dark palette");
            check(paper.type == ColorThemeType::Light && paper.label == "Paper" &&
                paper.colors.at("foreground") == hex("#1a1f29"),
                "Paper default light palette");
            check(!find_builtin_color_theme("") && !find_builtin_color_theme("custom"),
                "unknown presets must not silently select a default");
        }},
        {"builtin_package_colors_and_includes", [] {
            const auto& plus = builtin_color_theme(BuiltinTheme::DarkPlus);
            const auto& classic = builtin_color_theme(BuiltinTheme::VisualStudioDark);
            const auto& modern = builtin_color_theme(BuiltinTheme::DarkModern);
            check(plus.label == "Dark+" && classic.label == "Dark (Visual Studio)" &&
                plus.colors.at("editor.background") == hex("#1E1E1E") && plus.colors == classic.colors,
                "Dark+ inherits Visual Studio colors but has a distinct identity");
            check(modern.colors.at("editor.selectionHighlightBackground") == hex("#ADD6FF26") &&
                modern.colors.at("editor.background") == hex("#1F1F1F"), "Dark Modern inherited and replaced colors");
            const auto& quiet = builtin_color_theme(BuiltinTheme::QuietLight);
            check(quiet.type == ColorThemeType::Light && quiet.colors.at("focusBorder") == hex("#9769dc"),
                "Quiet Light uses its own light palette");
            const auto& blue = builtin_color_theme(BuiltinTheme::TomorrowNightBlue);
            check(blue.type == ColorThemeType::Dark && blue.label == "Tomorrow Night Blue" &&
                blue.colors.at("editor.background") == hex("#002451") &&
                blue.colors.at("list.hoverBackground") == hex("#ffffff30"), "Tomorrow Night Blue surfaces and alpha");
        }},
        {"sparse_themes_derive_workbench_colors", [] {
            const auto& registry = vscode_color_registry();
            const auto& abyss = builtin_color_theme(BuiltinTheme::Abyss);
            const auto dark = resolve_colors(registry, abyss);
            const auto light = resolve_colors(registry, builtin_color_theme(BuiltinTheme::QuietLight));
            check(resolved(dark, "actionBar.toggledBackground") == "#596f9966" &&
                resolved(light, "actionBar.toggledBackground") == "#9769dc33",
                "selected actions use the theme's focus border at 40% dark or 20% light");
            check(resolved(dark, "checkbox.background") == "#181f2fff" &&
                resolved(light, "checkbox.border") == "#cececeff", "checkboxes inherit dropdown colors");
            check(resolved(dark, "textLink.foreground") == "#3794ffff" &&
                resolved(light, "textLink.activeForeground") == "#006ab1ff", "links use registered colors");
            const auto customized = resolve_colors(registry, abyss, {{"inputOption.activeBackground", hex("#abc")}});
            check(resolved(customized, "actionBar.toggledBackground") == "#aabbccff",
                "customizing the active option also updates selected actions");
        }},
        {"builtin_themes_match_vscode", [] {
            const auto dark = resolve_colors(vscode_color_registry(), builtin_color_theme(BuiltinTheme::Dark2026));
            const auto is = [&](const char* id, const char* hex) { return dark.at(id) == *parse_theme_color(hex); };
            check(is("editor.background", "#121314") && is("sideBar.background", "#191A1B"), "Dark 2026 surfaces");
            check(is("titleBar.activeBackground", "#191A1B") && is("statusBar.background", "#191A1B"), "Dark 2026 bars");
            check(is("list.activeSelectionBackground", "#FFFFFF22") && is("list.hoverBackground", "#FFFFFF14"), "lists");
            check(is("focusBorder", "#3994BCB3") && is("tab.activeBorderTop", "#3994BC"), "accents");
            check(is("button.background", "#297AA0") && is("foreground", "#bfbfbf"), "button and text");
            const auto light = resolve_colors(vscode_color_registry(), builtin_color_theme(BuiltinTheme::Light2026));
            check(light.at("sideBar.background") == *parse_theme_color("#FAFAFD"), "Light 2026 side bar");
            check(light.at("button.background") == *parse_theme_color("#0069CC"), "Light 2026 button");
            check(is("charts.green", "#86CF86"), "Dark 2026 charts.green");
            check(light.at("charts.green") == *parse_theme_color("#388A34"), "Light 2026 charts.green");
            // Every ID in color_ids.txt is registered. contrastBorder resolves in both high-contrast themes and is
            // absent from Dark 2026, as in VS Code.
            std::ifstream ids(color_ids_path);
            check(ids.is_open(), "Pass the path of tools/vscode_themes/color_ids.txt");
            int listed = 0;
            for (std::string line; std::getline(ids, line);) {
                line.erase(line.find_last_not_of(" \t\r") + 1);
                if (line.empty() || line[0] == '#') continue;
                check(vscode_color_registry().contains(line), ("Unregistered color ID: " + line).c_str());
                ++listed;
            }
            check(listed > 0, "color_ids.txt lists no IDs");
            check(builtin_color_theme(BuiltinTheme::HighContrastDark).type == ColorThemeType::HighContrastDark &&
                builtin_color_theme(BuiltinTheme::HighContrastLight).type == ColorThemeType::HighContrastLight,
                "high-contrast theme types");
            for (auto theme : {BuiltinTheme::HighContrastDark, BuiltinTheme::HighContrastLight})
                check(resolve_colors(vscode_color_registry(), builtin_color_theme(theme)).count("contrastBorder") == 1,
                    "contrastBorder in a high-contrast theme");
            check(!dark.count("contrastBorder"), "no contrastBorder in Dark 2026");
        }},
    });
}
