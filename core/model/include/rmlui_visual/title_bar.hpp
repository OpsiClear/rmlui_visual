#pragma once

#include <rmlui_visual/accessibility.hpp>

#include <vector>

namespace rmlui_visual {

enum class TitleBarRegion {
    Client, Caption, Minimize, Maximize, Close,
    Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight
};

// Physical pixels relative to the window's client origin after the caption is removed.
struct TitleBarGeometry {
    float width = 0, height = 0;   // client size
    float bar_height = 0;          // 35 px times the scale
    float resize_border = 0;       // the system frame size for the window's DPI
    bool maximized = false;
    Rect minimize, maximize, close;
    std::vector<Rect> interactive; // menus, the command center, layout controls
};

TitleBarRegion hit_test_title_bar(const TitleBarGeometry& geometry, float x, float y);

// The client rectangle a window without a caption takes from its proposed window rectangle (WM_NCCALCSIZE): all of
// it, or, when maximized, all of it inset on every side by the resize frame, which a maximized window extends past
// its monitor.
Rect caption_free_client_area(const Rect& window, bool maximized, float frame);

}
