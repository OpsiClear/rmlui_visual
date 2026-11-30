#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <memory>

struct GLFWwindow;

namespace rmlui_visual {

class WindowAccessibility {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit WindowAccessibility(GLFWwindow*);
    ~WindowAccessibility();
    bool observed() const;
    void publish(AccessibilityFrame, int width, int height);
    std::vector<AccessibilityRequest> take_requests();
};

}
