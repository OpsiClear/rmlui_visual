#include "check.hpp"

#include <rmlui_visual/icons.hpp>

using namespace rmlui_visual;

int main() {
    return run_cases("icons_test", {
        {"known names", [] {
            check(icon_codepoint("search") == char32_t{0xEF7A}, "search codepoint");
            check(icon_codepoint("close") == char32_t{0xE5CD}, "close codepoint");
            check(icon_codepoint("minimize").has_value(), "minimize is in the subset");
            check(icon_codepoint("3d_rotation").has_value(), "3d_rotation is in the subset");
        }},
        {"unknown name", [] {
            check(!icon_codepoint("not_an_icon"), "unknown name has no codepoint");
            check(!icon_codepoint(""), "empty name has no codepoint");
        }},
        {"accessible names strip icons", [] {
            const auto name = [](const char* text) {
                return AccessibleControl("id", "", text, AccessibleRole::Button, {}).name;
            };
            check(name("$(check) Ready") == "Ready", "Leading icon was not stripped");
            check(name("Ready $(check)") == "Ready", "Trailing icon was not stripped");
            check(name("Save $(check) now") == "Save now", "Inner icon left two spaces");
            check(name("$(nope) Ready") == "$(nope) Ready", "An unknown token must stay literal");
            check(name("Plain") == "Plain" && name("") == "", "Plain names changed");
            check(strip_icons("$(search)").empty(), "An icon-only label did not strip to nothing");
        }},
        {"font bytes", [] {
            const auto font = icon_font();
            check(font.data && font.size > 0, "font has bytes");
            check(font.family == icon_font_family, "font family");
            check(!font.fallback && !font.bold, "font is a plain face");
        }},
    });
}
