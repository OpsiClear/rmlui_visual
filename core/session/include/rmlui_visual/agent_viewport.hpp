#pragma once

#include <rmlui_visual/viewport2d_model.hpp>

#include <string>

namespace rmlui_visual {

enum class AgentViewportKind { None, Image2D, Scene3D };

// Both kinds support fit, pan (x,y logical pixels, positive moves content right/down) and zoom
// (factor 0.01 to 100, above 1 zooms in at the center). Scene3D adds orbit (x,y yaw/pitch deltas
// in degrees). Image2D adds center (world x,y) and frame (world top-left x,y and width,height).
struct AgentViewportCommand {
    std::string call_id;
    std::string action;
    double x = 0, y = 0, width = 0, height = 0, factor = 1;
};

// Apply an Image2D command at the logical viewport size, preserving rotation and planes. The center
// or frame requested must be inside the content bounds. Throws std::invalid_argument on invalid input,
// zoom outside [1e-6, 1e6] or a view that no longer intersects the content.
Viewport2DCamera agent_viewport_camera(const AgentViewportCommand& command, const Viewport2DCamera& current,
    double width, double height, const Viewport2DBounds& bounds);

} // namespace rmlui_visual
