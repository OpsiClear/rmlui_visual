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
            for (const char* name : {"fit_screen", "restart_alt", "save", "note_add", "link", "content_copy",
                    "content_paste", "download", "upload", "arrow_back", "arrow_forward", "select_all", "deselect",
                    "arrow_selector_tool", "rectangle", "circle", "pentagon", "polyline", "scatter_plot",
                    "shape_line", "donut_large", "image", "format_shapes", "check_circle", "biotech", "diamond",
                    "skip_previous", "skip_next", "repeat"})
                check(icon_codepoint(name).has_value(), "A host icon name is not in the subset");
        }},
        {"timeline icons", [] {
            for (const char* name : {"diamond", "skip_previous", "skip_next", "repeat"})
                check(icon_codepoint(name).has_value(), "an icon of the timeline is missing");
            check(strip_icons("$(repeat) Loop") == "Loop", "a new name is not an icon in labels");
        }},
        {"unknown name", [] {
            check(!icon_codepoint("not_an_icon"), "unknown name has no codepoint");
            check(!icon_codepoint(""), "empty name has no codepoint");
        }},
        {"strip icons", [] {
            check(strip_icons("$(check) Ready") == "Ready", "Leading icon was not stripped");
            check(strip_icons("Ready $(check)") == "Ready", "Trailing icon was not stripped");
            check(strip_icons("Save $(check) now") == "Save now", "Inner icon left two spaces");
            check(strip_icons("a$(check)b") == "ab", "Icon between words changed the spacing");
            check(strip_icons("$(nope) Ready") == "$(nope) Ready", "An unknown token must stay literal");
            check(strip_icons("Plain") == "Plain" && strip_icons("").empty(), "Plain text changed");
            check(strip_icons("$(search)").empty(), "An icon-only label did not strip to nothing");
        }},
        {"escaped token", [] {
            const auto segments = parse_icon_label("\\$(check) x $(check)");
            check(segments.size() == 2 && segments[0].icon.empty() && segments[0].text == "$(check) x " &&
                segments[1].icon == "check", "An escaped token did not display literally");
            check(strip_icons("\\$(check) Ready") == "$(check) Ready", "An escaped token was stripped from a name");
            check(strip_icons("\\$(check) $(check) Ready") == "$(check) Ready", "A real token next to an escaped one");
        }},
        {"accessible control keeps its name", [] {
            check(AccessibleControl("id", "", "$(check) Tests", AccessibleRole::Tab, {}).name == "$(check) Tests",
                "AccessibleControl must not rewrite a name that displays literally");
        }},
        {"icon-only fallback name", [] {
            check(accessible_icon_name("$(check)", "Notifications $(check)") == "Notifications",
                "An icon-only label did not fall back to its description");
            check(accessible_icon_name("$(check) Ready", "ignored") == "Ready", "A named label used the fallback");
            check(accessible_icon_name("$(check)", "").empty(), "No fallback left a name");
        }},
        {"font bytes", [] {
            const auto font = icon_font();
            check(font.data && font.size > 0, "font has bytes");
            check(font.family == icon_font_family, "font family");
            check(!font.fallback && !font.bold, "font is a plain face");
        }},
    });
}
