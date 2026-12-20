#include "check.hpp"

#include <rmlui_visual/icons.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

using namespace rmlui_visual;

namespace {

void icon_alpha(std::string_view name, int size, std::vector<std::uint8_t>& alpha) {
    const auto spans = icon_spans(name, size);
    check(!spans.empty(), "An icon would render blank");
    alpha.assign(std::size_t(size) * size, 0);
    for (const auto& span : spans) {
        check(span.x >= 0 && span.width > 0 && span.x + span.width <= size &&
            span.y >= 0 && span.y < size && span.alpha > 0, "Invalid icon coverage");
        auto* row = alpha.data() + std::size_t(span.y) * size + span.x;
        for (int x = 0; x < span.width; ++x) {
            check(!row[x], "Overlapping icon spans");
            row[x] = span.alpha;
        }
    }
}

// checkSymbolParity.ts requests row-major alpha bytes in size, then name order.
int write_alpha(int argc, char** argv) {
    const auto end = argv + argc;
    const auto separator = std::find(argv + 2, end, std::string_view("--"));
    check(separator != argv + 2 && separator != end && separator + 1 != end,
        "Usage: icons_test --alpha <sizes...> -- <names...>");
#ifdef _WIN32
    check(_setmode(_fileno(stdout), _O_BINARY) != -1, "Cannot set binary stdout");
#endif
    std::vector<std::uint8_t> alpha;
    for (auto arg = argv + 2; arg != separator; ++arg) {
        const int size = std::stoi(*arg);
        check(size > 0, "Expected positive icon size");
        for (auto name = separator + 1; name != end; ++name) {
            try {
                icon_alpha(*name, size, alpha);
            } catch (const std::exception& error) {
                std::cerr << *name << " at " << size << "px: " << error.what() << '\n';
                return 1;
            }
            std::cout.write(reinterpret_cast<const char*>(alpha.data()), static_cast<std::streamsize>(alpha.size()));
        }
    }
    return std::cout.flush() ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--alpha") return write_alpha(argc, argv);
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
        {"small controls have scalable coverage without a font renderer", [] {
            std::vector<std::uint8_t> alpha;
            for (const char* name : {"save", "add", "edit", "delete", "filter_none", "info", "restart_alt", "view_sidebar",
                    "arrow_back", "arrow_forward", "arrow_upward", "arrow_downward", "folder_open", "note_add", "link",
                    "content_copy", "content_paste", "download", "upload", "select_all", "tune", "layers", "expand_less",
                    "expand_more", "menu", "check", "account_tree", "folder_copy", "palette", "settings", "image",
                    "polyline", "draw_select", "draw_rect", "draw_ellipse", "draw_polygon", "draw_polyline",
                    "draw_points", "draw_vertices",
                    "draw_hole", "diamond", "skip_previous", "play_arrow", "pause", "skip_next", "repeat"}) {
                for (int size : {16, 18, 20, 24, 25, 30, 48}) icon_alpha(name, size, alpha);
            }
        }},
        {"close has continuous crossing diagonals, not a plus or a hollow center", [] {
            std::vector<std::uint8_t> alpha;
            for (int size : {16, 20, 24, 25, 30}) {
                icon_alpha("close", size, alpha);
                const int arm = size / 3, middle = size / 2;
                for (int y = arm; y < size - arm; ++y)
                    check(alpha[y * size + y] > 127 && alpha[y * size + size - 1 - y] > 127,
                        "A close-icon diagonal is broken");
                check(!alpha[arm * size + middle] && !alpha[middle * size + arm],
                    "The gap between the close-icon arms is filled");
            }
        }},
        {"refresh and reset have single open arrows in opposite directions", [] {
            std::vector<std::uint8_t> alpha;
            const auto ink = [](std::uint8_t a) { return a >= 64; };
            const auto check_arrow = [&](int size) {
                const int mid = size / 2, inner = mid - size / 12;
                for (int y = inner; y < size - inner; ++y) {
                    const int end = y == (size - 1) / 2 || y == (size + 1) / 2 ? size : size - inner;
                    for (int x = inner; x < end; ++x)
                        check(!ink(alpha[y * size + x]), "Circular arrow center or aperture filled");
                }

                const auto runs = [&](int start, int step, int length) {
                    int count = 0;
                    for (int i = 0; i < length; ++i, start += step)
                        if (ink(alpha[start]) && (!i || !ink(alpha[start - step]))) ++count;
                    return count;
                };
                check(runs(mid * size, 1, size) == 1 && runs(mid, size, size) == 2, "Circular arrow missing arc");
                // Near the crown the two sides of the arc can share a pixel.
                // Look for separation from each arm in the tip's quadrant alone.
                bool above = false, right = false;
                for (int i = 0; i < mid; ++i) {
                    const int opposite = size - 1 - i;
                    above |= runs(i * size + size - mid, 1, mid) == 2;
                    right |= runs(opposite, size, mid) == 2;
                    check(runs(opposite * size, 1, size) <= 2 && runs(i, size, size) <= 2, "Second arrowhead");
                }
                check(above && right, "Missing open arrowhead or wrong direction");

                const auto erase = [&](const auto& self, int x, int y) -> void {
                    if (x < 0 || y < 0 || x >= size || y >= size || !ink(alpha[y * size + x])) return;
                    alpha[y * size + x] = 0;
                    for (int v = y - 1; v <= y + 1; ++v)
                        for (int u = x - 1; u <= x + 1; ++u) self(self, u, v);
                };
                const int seed = static_cast<int>(std::find_if(alpha.begin(), alpha.end(), ink) - alpha.begin());
                erase(erase, seed % size, seed / size);
                check(std::none_of(alpha.begin(), alpha.end(), ink), "Disconnected arrow or stray dot");
            };
            for (int size : {16, 17, 18, 19, 20, 24, 25, 30}) {
                icon_alpha("refresh", size, alpha);
                check_arrow(size);
                icon_alpha("restart_alt", size, alpha);
                for (int row = 0; row < size * size; row += size)
                    std::reverse(alpha.begin() + row, alpha.begin() + row + size);
                check_arrow(size);
            }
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
