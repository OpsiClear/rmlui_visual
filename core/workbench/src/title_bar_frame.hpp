#pragma once

#include <rmlui_visual/title_bar.hpp>

#include <memory>

struct GLFWwindow;

namespace rmlui_visual {

// The window frame of TitleBar::Custom on Windows. It subclasses the GLFW window so the client area takes the caption
// and hit testing follows the title bar the workbench places. Elsewhere it installs nothing.
class TitleBarFrame {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit TitleBarFrame(GLFWwindow* window);
    ~TitleBarFrame();
    TitleBarFrame(const TitleBarFrame&) = delete;
    TitleBarFrame& operator=(const TitleBarFrame&) = delete;

    bool active() const;
    // The bar height, the window controls and the interactive parts in client pixels. The frame fills in the client
    // size, the resize border for the window's DPI and the maximized state when it hit tests.
    void set_geometry(TitleBarGeometry geometry);
    void set_dark(bool dark);
    bool maximized() const;
    // The maximize button takes non-client input, which never reaches RmlUi, so the frame tracks its hover.
    bool maximize_hovered() const;
};

}
