#pragma once

#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/workbench_manifest.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace rmlui_visual {

struct WorkbenchSmokeOptions {
    std::vector<std::string> required_panes;
    std::string settings_action;
    bool check_palette = true;
    bool sweep_themes = true;
    // Returns the first unexpected log error since the last call, or empty when clean.
    std::function<std::string()> take_log_error;
    // Optional stories JSON file validated via parse_action_stories() and action_story_problems().
    std::filesystem::path stories_path;
};

struct WorkbenchSmokeReport {
    bool passed = false;
    std::vector<std::string> errors;
    int frames_rendered = 0;
};

// Exercise a live host workbench across initial layout, required panes, built-in themes
// (Dark, Light, HighContrastDark, HighContrastLight), Settings, Command Palette, and optional
// user stories.
WorkbenchSmokeReport run_workbench_smoke_check(
    Workbench& workbench,
    WorkbenchController& controller,
    ActionRegistry& actions,
    WorkbenchRegistration& registration,
    const RmlPanes* panes,
    const std::function<bool()>& draw_frame,
    const WorkbenchSmokeOptions& options = {});

}
