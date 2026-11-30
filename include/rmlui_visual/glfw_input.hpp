#pragma once

#include <functional>
#include <memory>

struct GLFWwindow;

namespace Rml {
class Context;
}

namespace rmlui_visual {

class Workbench;
class ViewLayout;

struct GlfwInputOptions {
    // Queried on input so a newly opened host modal owns the next event.
    std::function<bool()> modal_open;
    // Runs before workbench and content key handling when no modal or picker is open.
    // Return true to consume the event within the router.
    std::function<bool(int key, int action, int mods)> key;
    // Notifies the host after a mouse-button release or pointer cancellation.
    std::function<void()> pointer_release;
    // Supplies the current layout for workbench view and container dragging.
    std::function<const ViewLayout*()> layout;
};

// Routes a GLFW window to the workbench and a separate host RmlUi context.
// Construct and destroy it on the GLFW thread, within the lifetime of the
// window, workbench, and content context. Install it after host callbacks.
// Those callbacks still receive raw events, and are restored on destruction.
// The GLFW window user pointer remains host-owned.
class GlfwInput {
public:
    GlfwInput(GLFWwindow* window, Workbench& workbench, Rml::Context& content,
        GlfwInputOptions options = {});
    ~GlfwInput();

    GlfwInput(const GlfwInput&) = delete;
    GlfwInput& operator=(const GlfwInput&) = delete;

    void cancel_pointer();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rmlui_visual
