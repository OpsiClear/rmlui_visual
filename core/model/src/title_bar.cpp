#include <rmlui_visual/title_bar.hpp>

namespace rmlui_visual {

namespace {

bool contains(const Rect& rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

}

TitleBarRegion hit_test_title_bar(const TitleBarGeometry& geometry, float x, float y) {
    if (!geometry.maximized) {
        const bool left = x < geometry.resize_border;
        const bool right = x >= geometry.width - geometry.resize_border;
        const bool top = y < geometry.resize_border;
        const bool bottom = y >= geometry.height - geometry.resize_border;
        if (top && left) return TitleBarRegion::TopLeft;
        if (top && right) return TitleBarRegion::TopRight;
        if (bottom && left) return TitleBarRegion::BottomLeft;
        if (bottom && right) return TitleBarRegion::BottomRight;
        if (left) return TitleBarRegion::Left;
        if (right) return TitleBarRegion::Right;
        if (top) return TitleBarRegion::Top;
        if (bottom) return TitleBarRegion::Bottom;
    }
    if (contains(geometry.minimize, x, y)) return TitleBarRegion::Minimize;
    if (contains(geometry.maximize, x, y)) return TitleBarRegion::Maximize;
    if (contains(geometry.close, x, y)) return TitleBarRegion::Close;
    for (const auto& rect : geometry.interactive)
        if (contains(rect, x, y)) return TitleBarRegion::Client;
    if (y < geometry.bar_height) return TitleBarRegion::Caption;
    return TitleBarRegion::Client;
}

Rect caption_free_client_area(const Rect& window, bool maximized, float frame) {
    if (!maximized) return window;
    return {window.x + frame, window.y + frame, window.width - 2 * frame, window.height - 2 * frame};
}

}
