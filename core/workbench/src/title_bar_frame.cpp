#include "title_bar_frame.hpp"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

// The system frame for the window's DPI: the resize border and its padding.
float frame_size(HWND window) {
    const auto dpi = GetDpiForWindow(window);
    return static_cast<float>(GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
        GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi));
}

Rect to_rect(const RECT& rect) {
    return {static_cast<float>(rect.left), static_cast<float>(rect.top), static_cast<float>(rect.right - rect.left),
        static_cast<float>(rect.bottom - rect.top)};
}

// The edge of an auto-hide taskbar on the window's monitor, if there is one.
TaskbarEdge autohide_edge(HWND window) {
    APPBARDATA state{};
    state.cbSize = sizeof state;
    if (!(SHAppBarMessage(ABM_GETSTATE, &state) & ABS_AUTOHIDE)) return TaskbarEdge::None;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return TaskbarEdge::None;
    constexpr std::pair<UINT, TaskbarEdge> edges[] = {{ABE_LEFT, TaskbarEdge::Left}, {ABE_TOP, TaskbarEdge::Top},
        {ABE_RIGHT, TaskbarEdge::Right}, {ABE_BOTTOM, TaskbarEdge::Bottom}};
    for (const auto& [edge, value] : edges) {
        APPBARDATA bar{};
        bar.cbSize = sizeof bar;
        bar.uEdge = edge;
        bar.rc = monitor.rcMonitor;
        if (SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar)) return value;
    }
    return TaskbarEdge::None;
}

// Inside the client only the top edge resizes: the native borders around it answer the sides and the bottom.
std::optional<LRESULT> hit_code(TitleBarRegion region) {
    switch (region) {
    case TitleBarRegion::Caption: return HTCAPTION;
    case TitleBarRegion::Maximize: return HTMAXBUTTON;
    case TitleBarRegion::Top: return HTTOP;
    case TitleBarRegion::TopLeft: return HTTOPLEFT;
    case TitleBarRegion::TopRight: return HTTOPRIGHT;
    case TitleBarRegion::Left: case TitleBarRegion::Right: case TitleBarRegion::Bottom:
    case TitleBarRegion::BottomLeft: case TitleBarRegion::BottomRight: return {};
    // The workbench handles minimize, close and every interactive part as client input.
    default: return HTCLIENT;
    }
}

void apply_frame(HWND window, int top_margin) {
    // A custom caption changes the non-client area. Keep the host's requested
    // client dimensions, but leave maximized and minimized placement to Windows.
    RECT before{}, after{}, outer{};
    const bool preserve = !IsZoomed(window) && !IsIconic(window) && GetClientRect(window, &before);
    const MARGINS margins{0, 0, top_margin, 0};
    DwmExtendFrameIntoClientArea(window, &margins);
    constexpr UINT flags = SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
    SetWindowPos(window, nullptr, 0, 0, 0, 0, flags | SWP_NOSIZE | SWP_FRAMECHANGED);
    if (preserve && GetClientRect(window, &after) && !EqualRect(&before, &after) && GetWindowRect(window, &outer)) {
        SetWindowPos(window, nullptr, 0, 0, outer.right - outer.left + before.right - after.right,
            outer.bottom - outer.top + before.bottom - after.bottom, flags);
    }
}

}

struct TitleBarFrame::Impl {
    GLFWwindow* glfw;
    HWND window;
    TitleBarGeometry geometry;
    int dark = -1;
    bool hovered = false, pressed = false;

    explicit Impl(GLFWwindow* owner) : glfw(owner), window(glfwGetWin32Window(owner)) {
        if (!window || !SetWindowSubclass(window, procedure, reinterpret_cast<UINT_PTR>(this),
                reinterpret_cast<DWORD_PTR>(this)))
            throw std::runtime_error("Cannot install the custom title bar frame");
        // A one-pixel frame margin keeps the DWM shadow and border.
        apply_frame(window, 1);
    }

    ~Impl() {
        if (!window) return;
        RemoveWindowSubclass(window, procedure, reinterpret_cast<UINT_PTR>(this));
        if (dark > 0) {
            const BOOL light = FALSE;
            DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &light, sizeof light);
        }
        apply_frame(window, 0);
    }

    // The hit test code for a client point, or nothing where the native handling answers.
    std::optional<LRESULT> hit(POINT point) const {
        RECT client{};
        GetClientRect(window, &client);
        if (point.x < 0 || point.y < 0 || point.x >= client.right || point.y >= client.bottom) return {};
        auto current = geometry;
        current.width = static_cast<float>(client.right);
        current.height = static_cast<float>(client.bottom);
        current.resize_border = (GetWindowLongPtrW(window, GWL_STYLE) & WS_THICKFRAME) ? frame_size(window) : 0.f;
        current.maximized = IsZoomed(window) != FALSE;
        const float x = static_cast<float>(point.x), y = static_cast<float>(point.y);
        auto region = hit_test_title_bar(current, x, y);
        // A side band below the top corners belongs to what lies inward of it, the bar's caption among them.
        if (region == TitleBarRegion::Left || region == TitleBarRegion::Right) {
            const float inward =
                std::max(current.resize_border, std::min(x, current.width - current.resize_border - 1));
            region = hit_test_title_bar(current, inward, y);
        }
        return hit_code(region);
    }

    void hover(bool over) {
        if (over && !hovered) {
            TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, window, 0};
            TrackMouseEvent(&track);
        }
        hovered = over;
        if (!over) pressed = false;
    }

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR context) {
        auto& self = *reinterpret_cast<Impl*>(context);
        switch (message) {
        case WM_NCCALCSIZE: {
            // The native calculation keeps the resize borders, and only the caption is taken back.
            auto& proposed = w ? reinterpret_cast<NCCALCSIZE_PARAMS*>(l)->rgrc[0] : *reinterpret_cast<RECT*>(l);
            const auto outer = to_rect(proposed);
            const auto result = DefSubclassProc(window, message, w, l);
            const bool maximized = IsZoomed(window) != FALSE;
            const auto area = caption_free_client_area(outer, to_rect(proposed), maximized, frame_size(window),
                maximized ? autohide_edge(window) : TaskbarEdge::None);
            proposed = {static_cast<LONG>(area.x), static_cast<LONG>(area.y),
                static_cast<LONG>(area.x + area.width), static_cast<LONG>(area.y + area.height)};
            return w ? 0 : result;
        }
        case WM_NCHITTEST: {
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(window, &point);
            if (const auto code = self.hit(point)) return *code;
            break;
        }
        // The maximize button answers HTMAXBUTTON for the snap layout flyout, so its input arrives as non-client
        // messages. They stop here, because the default handling would draw and run a classic caption button.
        case WM_NCMOUSEMOVE:
            self.hover(w == HTMAXBUTTON);
            if (w == HTMAXBUTTON) return 0;
            break;
        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE:
            self.hover(false);
            break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (w != HTMAXBUTTON) break;
            self.pressed = true;
            return 0;
        case WM_NCLBUTTONUP:
            if (w != HTMAXBUTTON) break;
            if (std::exchange(self.pressed, false)) {
                if (IsZoomed(window)) glfwRestoreWindow(self.glfw);
                else glfwMaximizeWindow(self.glfw);
            }
            return 0;
        // Alt+Space opens the window menu: its WM_SYSCHAR becomes SC_KEYMENU in the default handling, and both
        // bypass GLFW, which drops them unless the host enabled keyboard menus. Alt alone never enters menu mode.
        case WM_SYSCHAR:
        case WM_SYSCOMMAND: {
            const bool character = message == WM_SYSCHAR;
            if (!character && (w & 0xfff0) != SC_KEYMENU) break;
            const auto route = route_key_menu(character ? KeyMenuMessage::SystemCharacter : KeyMenuMessage::KeyMenu,
                static_cast<std::uint32_t>(character ? w : l));
            if (route == KeyMenuRoute::Swallow) return 0;
            if (route == KeyMenuRoute::Default) return DefWindowProcW(window, message, w, l);
            break;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(window, procedure, reinterpret_cast<UINT_PTR>(&self));
            self.window = nullptr;
            break;
        default:
            break;
        }
        return DefSubclassProc(window, message, w, l);
    }
};

TitleBarFrame::TitleBarFrame(GLFWwindow* window) : impl_(std::make_unique<Impl>(window)) {}
TitleBarFrame::~TitleBarFrame() = default;
bool TitleBarFrame::active() const { return impl_->window != nullptr; }
void TitleBarFrame::set_geometry(TitleBarGeometry geometry) { impl_->geometry = std::move(geometry); }

void TitleBarFrame::set_dark(bool dark) {
    if (!impl_->window || impl_->dark == int(dark)) return;
    impl_->dark = dark;
    const BOOL value = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(impl_->window, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof value);
}

bool TitleBarFrame::maximized() const { return impl_->window && IsZoomed(impl_->window) != FALSE; }
bool TitleBarFrame::maximize_hovered() const { return impl_->hovered; }

}

#else

namespace rmlui_visual {
struct TitleBarFrame::Impl {};
TitleBarFrame::TitleBarFrame(GLFWwindow*) {}
TitleBarFrame::~TitleBarFrame() = default;
bool TitleBarFrame::active() const { return false; }
void TitleBarFrame::set_geometry(TitleBarGeometry) {}
void TitleBarFrame::set_dark(bool) {}
bool TitleBarFrame::maximized() const { return false; }
bool TitleBarFrame::maximize_hovered() const { return false; }
}

#endif
