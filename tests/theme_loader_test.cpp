#include <rmlui_visual/color_theme_loader.hpp>

#include "check.hpp"

#include <filesystem>

using namespace rmlui_visual;

namespace {

std::filesystem::path fixtures;

}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fixtures = argv[1];
    return run_cases("theme_loader_test", {
        {"jsonc_include_and_default", [] {
            const auto load = load_color_theme(fixtures / "child.json", ColorThemeType::Light, "Child");
            check(load.theme.has_value(), "child loads");
            const auto& theme = *load.theme;
            check(theme.label == "Child" && theme.type == ColorThemeType::Light, "label and type as passed");
            check(theme.colors.at("editor.background") == *parse_theme_color("#112233"), "included color present");
            check(theme.colors.at("editor.foreground") == *parse_theme_color("#000000"), "child overrides");
            check(theme.colors.at("badge.background") == *parse_theme_color("#abc"), "block comment skipped");
            check(!theme.colors.count("statusBar.background"), "default deletes");
            check(!theme.colors.count("ignored.number"), "non-strings ignored");
            check(css_color(theme.colors.at("bad.color")) == "#ff0000ff", "invalid color is red");
            check(load.diagnostics.size() == 1, "one diagnostic");
            check(load.diagnostics[0].find("bad.color") != std::string::npos, "diagnostic names the id");
            check(load.diagnostics[0].find("#12") != std::string::npos, "diagnostic names the value");
        }},
        {"syntax_errors_reject", [] {
            const auto load = load_color_theme(fixtures / "broken.json", ColorThemeType::Dark);
            check(!load.theme && !load.error.empty(), "broken rejects");
        }},
        {"include_cycle_and_missing_file_fail", [] {
            const auto cycle = load_color_theme(fixtures / "loop_a.json", ColorThemeType::Dark);
            check(!cycle.theme && !cycle.error.empty(), "cycle fails");
            const auto missing = load_color_theme(fixtures / "missing.json", ColorThemeType::Dark);
            check(!missing.theme && !missing.error.empty(), "missing include fails");
            const auto absent = load_color_theme(fixtures / "absent.json", ColorThemeType::Dark);
            check(!absent.theme && !absent.error.empty(), "missing file fails");
        }},
        {"theme_extensions_map_ui_theme", [] {
            const auto ext = read_theme_extension(fixtures / "ext");
            check(ext.error.empty(), "no error");
            check(ext.themes.size() == 5, "five themes");
            const ColorThemeType expected[] = {ColorThemeType::Light, ColorThemeType::Dark,
                ColorThemeType::HighContrastDark, ColorThemeType::HighContrastLight, ColorThemeType::Dark};
            for (size_t i = 0; i < 5; ++i) {
                check(ext.themes[i].type == expected[i], "ui theme type");
                check(ext.themes[i].file.is_absolute(), "absolute file");
            }
            check(ext.themes[0].label == "Light One" && ext.themes[0].id == "light-one", "label and id");
            const auto missing = read_theme_extension(fixtures / "nope");
            check(!missing.error.empty(), "missing folder errors");
        }},
    });
}
