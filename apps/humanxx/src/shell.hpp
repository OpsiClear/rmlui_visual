#pragma once

#include <filesystem>
#include <memory>

namespace Rml {
class Context;
}

namespace rmlui_visual {
class Workbench;
class WorkbenchController;
struct Frame;
struct Options;
}

namespace hx {

class Session;

// The native workbench around the images: title bar, menus, side bars, editors, toolbar, status bar and settings. It
// places the elements hx-subject, hx-details, hx-live and hx-reference of the content context's document.
// Construct it before the workbench. Destroy it after the workbench and the content context.
class Shell {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    // Without a settings file, changed settings last until the shell is destroyed.
    explicit Shell(Session& session, std::filesystem::path settings_file = {});
    ~Shell();

    // Adds the title bar and the controls. The fonts and the log stay the host's.
    void configure(rmlui_visual::Options& options);
    rmlui_visual::WorkbenchController& controller();

    // Runs the workbench's input since the last frame, then updates it and places its parts and the panes. The frame
    // has the window's own scale. The user's settings adjust a copy, and the content's density ratio follows that.
    void present(rmlui_visual::Workbench& workbench, const rmlui_visual::Frame& window, Rml::Context& content);

    // Runs the native command bound to a key, given as GLFW reports it. False leaves the key to the host.
    bool key(rmlui_visual::Workbench& workbench, int key, int action, int mods);
};

}
