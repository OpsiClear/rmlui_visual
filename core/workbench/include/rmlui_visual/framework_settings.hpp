#pragma once

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/settings.hpp>
#include <rmlui_visual/workbench.hpp>

#include <memory>

namespace rmlui_visual {

class WorkbenchController;

// What the framework settings start from.
struct FrameworkDefaults {
    // For an unset color theme. Null leaves the built-in one that Frame::light picks.
    std::shared_ptr<const ColorTheme> theme;
    // The window's own scale, which the interface scale multiplies.
    float scale = 1;
    // The system asks for less motion.
    bool reduced_motion = false;
};

// Puts the framework settings into effect: display language, color theme, interface scale, text size, density, reduced
// motion, compact Activity Bar and Quick Input position, and with a controller the look of editor tabs and groups. A
// setting that the model does not define is left alone. The host acts on the others: the Status Bar, centered layout,
// preview tabs, sounds and notifications.
//
// Call it each frame before Workbench::update(), with the frame that goes there. It costs little while nothing changes.
// It leaves Frame::light alone, so ask Workbench::theme_type() for the kind of theme in use.
void apply_framework_settings(const Settings& settings, const FrameworkDefaults& defaults, Workbench& workbench,
    Frame& frame, WorkbenchController* controller = nullptr);

}
