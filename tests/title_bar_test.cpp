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

}

int main() {
    return run_cases("title_bar_test", {
        {"edges_and_corners", edges_and_corners},
        {"controls_and_interactive_beat_caption", controls_and_interactive_beat_caption},
        {"caption_below_bar_is_client", caption_below_bar_is_client},
        {"maximized_has_no_resize_edges", maximized_has_no_resize_edges},
        {"scaled_geometry_hits", scaled_geometry_hits},
    });
}
