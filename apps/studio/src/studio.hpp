#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct GLFWwindow;
namespace Rml { class Context; }

namespace rmlui_visual {

struct StudioOptions {
    // Frames go to an offscreen texture instead of the window, as in the check.
    bool offscreen = false;
    // Receives RmlUi errors and warnings as Options::log does. It can run until the workbench is gone, so its captures
    // outlive the studio.
    std::function<void(std::string_view message)> log;
};

// What the parts that a frame places before its dispatch show: the toolbar, the side bars, the status bar and the
// workbench's layout and theme. A change to it after a frame placed those parts, made by the frame's dispatch and ticks
// or between frames, needs another frame.
struct StudioShown {
    std::uint64_t revision = 0, undo_state = 0, keys = 0, reports = 0;
    Selection selection;
    std::string alert, layout, pending_focus;
    bool light = false;
    float scale = 1;
    std::optional<ContrastColors> contrast;
};

// The studio's host state. ~Studio() releases the input router, restores the window callbacks it replaced, detaches the
// modules in reverse order and removes the content context. The members then go in reverse order, so the workbench and
// its backend go before the device, and the job system goes last.
struct Studio {
    GLFWwindow* window;
    // Whether something outside the frames asks for one: the job system's wake callback sets it from a worker thread
    // when a completion is ready, and the window's refresh, size, framebuffer size, content scale and focus callbacks
    // set it. draw_frame() clears it. Declared before jobs, whose callback may set it until the JobSystem is gone.
    std::atomic<bool> woken{false};
    // Work off the UI thread. Declared before the modules; draw_frame() drains its completions first. Its wake
    // callback posts an empty GLFW event, so GLFW stays initialized until the studio is destroyed.
    JobSystem jobs{1};
    GpuDevice gpu;
    // Owned by the workbench.
    DawnBackend* backend = nullptr;
    Workbench workbench;
    Rml::Context* content = nullptr;
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    ContextKeyService keys;
    OperatorRegistry operators{document, undo, actions};
    ViewLayout layout{{}};
    WorkbenchController controller{layout, actions, keys};
    Selection selection;
    Frame frame;
    // The editor area below the toolbar, where the last frame placed the editor groups, in logical coordinates.
    Rect view_bounds;
    // The title bar's height in the last frame, in logical coordinates.
    float title_height = 0;
    // The actions that the open Command Palette or menu offers, captured when it opened.
    std::vector<ActionTarget> offered;
    // The request of the menu bar menu that the Quick Pick shows, if it shows one.
    std::optional<MenuBarRequest> menu;
    // The theme sheet at the head of the content document, which follows the workbench's theme.
    std::string theme_sheet;
    // Built-in labels stay in English.
    ModuleContext context{operators, document, selection, controller, layout, nullptr, &frame, &gpu, backend, &actions,
        &keys, nullptr};
    // Asks in the Quick Pick for the parameters that an operator run from the palette, a menu or a shortcut lacks. It
    // owns the Quick Pick while prompt_session is the open session, and another picker that opens drops it.
    ParameterPrompt prompt{operators, context.translate};
    std::optional<std::uint64_t> prompt_session;
    // Why the last palette or menu run, prompt or Properties commit was refused. The status bar shows it as an alert
    // until a click on it, a run that applies or a change of the undo state from alert_state.
    std::string alert;
    std::uint64_t alert_state = 0;
    // Counts the refusals shown as the alert, so a frame that took one asks for the next frame, which takes the next.
    std::uint64_t reports = 0;
    SceneModule scene;
    InspectorModule inspector;
    ViewportModule viewport;
    // The attached modules in the order of attachment. Only these are ticked.
    std::vector<Module*> attached;
    std::unique_ptr<GlfwInput> input;
    // Whether a module's tick in the last frame asked for another frame that the frame did not provide. The viewport's
    // request to render is provided by the frame, which places the editor groups after the ticks.
    bool frame_requested = false;
    // Whether draw_frame() presents the editor groups through WorkbenchController::place_editors(). The check turns it
    // off to draw the frames of a host that does not: the controller closes the tab menu it holds, and the views hide.
    bool present_editors = true;
    // What the last drawn frame showed in the parts it placed before its dispatch.
    StudioShown shown;

    // Throws GpuUnavailable without a Vulkan adapter. The font's bytes outlive the studio.
    Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options = {});
    ~Studio();
    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;

    // Draws one frame at a logical size and its framebuffer size. It first drains the jobs' ready completions. Returns
    // false, drawing nothing else, for an empty size or when the device has no frame to draw into.
    bool draw_frame(int width, int height, int framebuffer_width, int framebuffer_height);
    // Whether the next frame must be drawn without waiting: a module asked for one, a job completion is ready, a window
    // event or a change since the last frame placed its parts needs one, or RmlUi needs an update now.
    bool frame_needed() const;
    // Seconds the loop may wait for input before drawing; infinity waits for input alone. It is 0 when frame_needed(),
    // and otherwise the time until the workbench's or the content's RmlUi context needs an update, as for a caret
    // blink or a transition, counted from the last frame's updates.
    double idle_timeout() const;
    // The GlfwInputOptions::key handler. Ctrl+Z runs edit.undo, Ctrl+Shift+Z runs edit.redo and Ctrl+Shift+P opens the
    // Command Palette. Undo and redo run through the prompt's guard, so an exception shows as the alert. Returns true
    // for those keys.
    bool shortcut(int key, int action, int mods);
    // Captures the palette actions with the selected object as their item and opens them in Quick Pick.
    void open_palette();
    // Attaches a module of the studio and records it as attached. Attaching an attached module throws, and a module
    // whose attach() throws is detached again, so none of its contributions remain.
    void attach(Module& module);
    // Detaches a module and forgets it. A module that is not attached is left alone.
    void detach(Module& module);
};

// Runs the studio's --check scenario in the window, drawing offscreen. Returns 0 when it passes, 1 when it fails and
// 77 without a Vulkan adapter.
int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font);

}
