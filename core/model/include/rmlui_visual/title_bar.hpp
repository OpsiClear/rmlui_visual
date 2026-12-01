#pragma once

#include <rmlui_visual/accessibility.hpp>

#include <cstdint>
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

enum class TaskbarEdge { None, Left, Top, Right, Bottom };

// The client rectangle a window without a caption takes in WM_NCCALCSIZE, from its window rectangle and the native
// client rectangle the system computed. Only the caption goes: the client reaches the window's top edge and keeps the
// native side and bottom borders. A maximized window extends its frame past the monitor, so its top stays inset by the
// frame size, and it leaves 2 px free on the edge of an auto-hide taskbar, which could not slide out otherwise.
Rect caption_free_client_area(const Rect& window, const Rect& native_client, bool maximized, float frame,
    TaskbarEdge autohide = TaskbarEdge::None);

// The custom frame's routing of the keyboard's window-menu messages: a system character (WM_SYSCHAR) or the key menu
// command (WM_SYSCOMMAND with SC_KEYMENU), with its character. Chain passes the message on to GLFW, which drops both
// unless the host enabled keyboard menus. Swallow ends it, and Default sends it to the system's default handling.
enum class KeyMenuMessage { SystemCharacter, KeyMenu };
enum class KeyMenuRoute { Chain, Swallow, Default };

// Alt+Space reaches the window menu, Alt alone belongs to the menu bar, and other Alt keys keep GLFW's handling.
KeyMenuRoute route_key_menu(KeyMenuMessage message, std::uint32_t character);

}
