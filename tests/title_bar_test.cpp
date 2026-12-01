#include <rmlui_visual/title_bar.hpp>

#include "check.hpp"

using namespace rmlui_visual;

namespace {

TitleBarGeometry geometry(float scale, bool maximized) {
    TitleBarGeometry g;
    g.width = 1000 * scale;
    g.height = 700 * scale;
    g.bar_height = 35 * scale;
    g.resize_border = 8 * scale;
    g.maximized = maximized;
    g.minimize = {860 * scale, 0, 46 * scale, 35 * scale};
    g.maximize = {906 * scale, 0, 46 * scale, 35 * scale};
    g.close = {952 * scale, 0, 48 * scale, 35 * scale};
    g.interactive = {{100 * scale, 4 * scale, 300 * scale, 27 * scale}};
    return g;
}

// Alt+Space reaches the window menu past GLFW, Alt alone belongs to the menu bar, and other Alt keys keep GLFW's
// handling.
void key_menu_routes() {
    check(route_key_menu(KeyMenuMessage::SystemCharacter, U' ') == KeyMenuRoute::Default, "Alt+Space character");
    check(route_key_menu(KeyMenuMessage::SystemCharacter, U'f') == KeyMenuRoute::Chain, "other Alt characters");
    check(route_key_menu(KeyMenuMessage::KeyMenu, 0) == KeyMenuRoute::Swallow, "Alt alone");
    check(route_key_menu(KeyMenuMessage::KeyMenu, U' ') == KeyMenuRoute::Default, "window menu command");
    check(route_key_menu(KeyMenuMessage::KeyMenu, U'f') == KeyMenuRoute::Chain, "mnemonic command");
}

void edges_and_corners() {
    const auto g = geometry(1, false);
    check(hit_test_title_bar(g, 2, 300) == TitleBarRegion::Left, "left edge");
    check(hit_test_title_bar(g, 998, 300) == TitleBarRegion::Right, "right edge");
    check(hit_test_title_bar(g, 500, 2) == TitleBarRegion::Top, "top edge");
    check(hit_test_title_bar(g, 500, 698) == TitleBarRegion::Bottom, "bottom edge");
    check(hit_test_title_bar(g, 2, 2) == TitleBarRegion::TopLeft, "top left corner");
    check(hit_test_title_bar(g, 998, 2) == TitleBarRegion::TopRight, "corner beats close button");
    check(hit_test_title_bar(g, 2, 698) == TitleBarRegion::BottomLeft, "bottom left corner");
    check(hit_test_title_bar(g, 998, 698) == TitleBarRegion::BottomRight, "bottom right corner");
    check(hit_test_title_bar(g, 8, 300) == TitleBarRegion::Client, "inside the border");
}

void controls_and_interactive_beat_caption() {
    const auto g = geometry(1, false);
    check(hit_test_title_bar(g, 880, 17) == TitleBarRegion::Minimize, "minimize");
    check(hit_test_title_bar(g, 930, 17) == TitleBarRegion::Maximize, "maximize");
    check(hit_test_title_bar(g, 975, 17) == TitleBarRegion::Close, "close");
    check(hit_test_title_bar(g, 200, 17) == TitleBarRegion::Client, "interactive rectangle");
    check(hit_test_title_bar(g, 600, 17) == TitleBarRegion::Caption, "empty bar");
}

void caption_below_bar_is_client() {
    const auto g = geometry(1, false);
    check(hit_test_title_bar(g, 600, 34) == TitleBarRegion::Caption, "last bar row");
    check(hit_test_title_bar(g, 600, 35) == TitleBarRegion::Client, "first row below the bar");
    check(hit_test_title_bar(g, 600, 300) == TitleBarRegion::Client, "content");
}

void maximized_has_no_resize_edges() {
    const auto g = geometry(1, true);
    check(hit_test_title_bar(g, 2, 300) == TitleBarRegion::Client, "no left edge");
    check(hit_test_title_bar(g, 500, 698) == TitleBarRegion::Client, "no bottom edge");
    check(hit_test_title_bar(g, 2, 2) == TitleBarRegion::Caption, "no corner");
    check(hit_test_title_bar(g, 500, 2) == TitleBarRegion::Caption, "no top edge");
    check(hit_test_title_bar(g, 998, 2) == TitleBarRegion::Close, "close reaches the corner");
}

void scaled_geometry_hits() {
    const auto g = geometry(2, false);
    check(g.bar_height == 70 && g.resize_border == 16, "scaled metrics");
    check(hit_test_title_bar(g, 10, 10) == TitleBarRegion::TopLeft, "corner uses the scaled border");
    check(hit_test_title_bar(g, 10, 300) == TitleBarRegion::Left, "edge uses the scaled border");
    check(hit_test_title_bar(g, 1760, 40) == TitleBarRegion::Minimize, "scaled minimize");
    check(hit_test_title_bar(g, 1860, 40) == TitleBarRegion::Maximize, "scaled maximize");
    check(hit_test_title_bar(g, 1950, 40) == TitleBarRegion::Close, "scaled close");
    check(hit_test_title_bar(g, 400, 69) == TitleBarRegion::Caption, "scaled bar bottom");
    check(hit_test_title_bar(g, 400, 70) == TitleBarRegion::Client, "scaled bar end");
}

bool same(const Rect& a, const Rect& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

void client_area_removes_only_the_caption() {
    // A restored window: 8 px side and bottom borders and a 31 px caption beneath an 8 px top border.
    const Rect window{100, 50, 916, 639}, native{108, 89, 900, 592};
    check(same(caption_free_client_area(window, native, false, 8), {108, 50, 900, 631}), "restored client area");
    check(same(caption_free_client_area(window, native, false, 8, TaskbarEdge::Bottom), {108, 50, 900, 631}),
        "a restored window ignores an auto-hide taskbar");
    // A maximized window extends the frame past the monitor's 1920 x 1040 work area.
    const Rect zoomed{-8, -8, 1936, 1056}, zoomed_native{0, 23, 1920, 1017};
    check(same(caption_free_client_area(zoomed, zoomed_native, true, 8), {0, 0, 1920, 1040}), "maximized client area");
    check(same(caption_free_client_area(zoomed, zoomed_native, true, 8, TaskbarEdge::Bottom), {0, 0, 1920, 1038}),
        "bottom auto-hide taskbar");
    check(same(caption_free_client_area(zoomed, zoomed_native, true, 8, TaskbarEdge::Left), {2, 0, 1918, 1040}),
        "left auto-hide taskbar");
    check(same(caption_free_client_area(zoomed, zoomed_native, true, 8, TaskbarEdge::Top), {0, 2, 1920, 1038}),
        "top auto-hide taskbar");
    check(same(caption_free_client_area(zoomed, zoomed_native, true, 8, TaskbarEdge::Right), {0, 0, 1918, 1040}),
        "right auto-hide taskbar");
}

}

int main() {
    return run_cases("title_bar_test", {
        {"key_menu_routes", key_menu_routes},
        {"edges_and_corners", edges_and_corners},
        {"controls_and_interactive_beat_caption", controls_and_interactive_beat_caption},
        {"caption_below_bar_is_client", caption_below_bar_is_client},
        {"maximized_has_no_resize_edges", maximized_has_no_resize_edges},
        {"scaled_geometry_hits", scaled_geometry_hits},
        {"client_area_removes_only_the_caption", client_area_removes_only_the_caption},
    });
}
