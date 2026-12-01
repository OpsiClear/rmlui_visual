#include "title_bar_frame.hpp"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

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

LRESULT hit_code(TitleBarRegion region) {
    switch (region) {
    case TitleBarRegion::Caption: return HTCAPTION;
    case TitleBarRegion::Maximize: return HTMAXBUTTON;
    case TitleBarRegion::Left: return HTLEFT;
    case TitleBarRegion::Right: return HTRIGHT;
    case TitleBarRegion::Top: return HTTOP;
    case TitleBarRegion::Bottom: return HTBOTTOM;
    case TitleBarRegion::TopLeft: return HTTOPLEFT;
    case TitleBarRegion::TopRight: return HTTOPRIGHT;
    case TitleBarRegion::BottomLeft: return HTBOTTOMLEFT;
    case TitleBarRegion::BottomRight: return HTBOTTOMRIGHT;
    // The workbench handles minimize, close and every interactive part as client input.
    default: return HTCLIENT;
    }
}

void apply_frame(HWND window, int top_margin) {
    const MARGINS margins{0, 0, top_margin, 0};
    DwmExtendFrameIntoClientArea(window, &margins);
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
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

    TitleBarRegion hit(POINT point) const {
        auto current = geometry;
        RECT client{};
        GetClientRect(window, &client);
        current.width = static_cast<float>(client.right);
        current.height = static_cast<float>(client.bottom);
        current.resize_border = frame_size(window);
        current.maximized = IsZoomed(window) != FALSE;
        return hit_test_title_bar(current, static_cast<float>(point.x), static_cast<float>(point.y));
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
            auto& proposed = w ? reinterpret_cast<NCCALCSIZE_PARAMS*>(l)->rgrc[0] : *reinterpret_cast<RECT*>(l);
            const auto area = caption_free_client_area({static_cast<float>(proposed.left),
                static_cast<float>(proposed.top), static_cast<float>(proposed.right - proposed.left),
                static_cast<float>(proposed.bottom - proposed.top)}, IsZoomed(window) != FALSE, frame_size(window));
            proposed = {static_cast<LONG>(area.x), static_cast<LONG>(area.y),
                static_cast<LONG>(area.x + area.width), static_cast<LONG>(area.y + area.height)};
            return 0;
        }
        case WM_NCHITTEST: {
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(window, &point);
            return hit_code(self.hit(point));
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
