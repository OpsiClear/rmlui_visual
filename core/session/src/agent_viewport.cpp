#include "agent_viewport.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;

constexpr double max_pan = 1e6, max_orbit = 360, max_world = 1e12;
constexpr double min_factor = 0.01, max_factor = 100;

bool image_viewport(AgentViewportKind kind) {
    if (kind == AgentViewportKind::Image2D) return true;
    if (kind == AgentViewportKind::Scene3D) return false;
    throw std::invalid_argument("Viewport control is unavailable");
}

void validate_command(AgentViewportKind kind, const AgentViewportCommand& command) {
    const bool image = image_viewport(kind);
    const auto& action = command.action;
    if (action == "fit") return;
    if (action == "zoom") {
        if (!(command.factor >= min_factor && command.factor <= max_factor))
            throw std::invalid_argument("Supply a zoom factor between 0.01 and 100");
        return;
    }
    double limit;
    if (action == "pan") limit = max_pan;
    else if (!image && action == "orbit") limit = max_orbit;
    else if (image && (action == "center" || action == "frame")) limit = max_world;
    else throw std::invalid_argument("Unsupported viewport action");
    if (!(std::abs(command.x) <= limit && std::abs(command.y) <= limit))
        throw std::invalid_argument("Viewport coordinates are out of range");
    if (action == "frame" && !(command.width > 0 && command.width <= max_world &&
            command.height > 0 && command.height <= max_world))
        throw std::invalid_argument("Supply positive frame dimensions up to 1e12");
}

bool positive(double value) {
    return value > 0 && std::isfinite(value);
}

bool valid_zoom(double zoom) {
    return zoom >= 1e-6 && zoom <= 1e6;
}

template <typename Project>
bool overlaps_axes(const Viewport2DBounds& source, const Viewport2DBounds& target, Project project) {
    bool past_left = false, past_top = false, before_right = false, before_bottom = false;
    for (double x : {source.min_x, source.max_x}) {
        for (double y : {source.min_y, source.max_y}) {
            const auto point = project(x, y);
            if (!std::isfinite(point.x) || !std::isfinite(point.y)) return false;
            past_left |= point.x > target.min_x;
            past_top |= point.y > target.min_y;
            before_right |= point.x < target.max_x;
            before_bottom |= point.y < target.max_y;
        }
    }
    return past_left && past_top && before_right && before_bottom;
}

} // namespace

std::string detail::agent_viewport_schema(AgentViewportKind kind) {
    const bool image = image_viewport(kind);
    const double limit = image ? max_world : max_pan;
    Json fields{
        {"action", {{"type", "string"}, {"enum", image ? Json::array({"fit", "pan", "zoom", "center", "frame"})
            : Json::array({"fit", "pan", "zoom", "orbit"})}}},
        {"x", {{"type", "number"}, {"minimum", -limit}, {"maximum", limit}}},
        {"y", {{"type", "number"}, {"minimum", -limit}, {"maximum", limit}}},
        {"factor", {{"type", "number"}, {"minimum", min_factor}, {"maximum", max_factor}}}};
    if (image) {
        for (const auto* key : {"width", "height"})
            fields[key] = {{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", max_world}};
    }
    return Json{{"type", "object"}, {"properties", std::move(fields)}, {"required", {"action"}},
        {"additionalProperties", false}}.dump();
}

std::string detail::agent_viewport_description(AgentViewportKind kind) {
    std::string description = "Move the active camera without editing the document. Supply only the fields for one "
        "action: pan(x,y) moves content right/down in logical pixels (up to 1e6 per axis); zoom(factor) zooms "
        "about the center (above 1 zooms in); ";
    if (image_viewport(kind))
        description += "fit() shows the entire image; center(x,y) keeps the current zoom; frame(x,y,width,height) "
            "fits a rectangle from its top left. Use world coordinates inside the image for center and frame.";
    else description += "fit() resets the scene camera; orbit(x,y) changes yaw and pitch in degrees (up to 360 per axis).";
    return description;
}

AgentViewportCommand detail::parse_agent_viewport_command(AgentViewportKind kind, const Json& args) {
    const auto action = args.find("action");
    if (action == args.end() || !action->is_string()) throw std::invalid_argument("Supply a viewport action");
    const auto& name = action->get_ref<const std::string&>();
    std::size_t fields = 1;
    const auto number = [&](const char* key) {
        const auto value = args.find(key);
        if (value == args.end() || !value->is_number()) throw std::invalid_argument(std::string("Expected a number for ") + key);
        ++fields;
        return value->get<double>();
    };
    AgentViewportCommand command;
    if (name == "zoom") command.factor = number("factor");
    else if (name == "pan" || name == "center" || name == "frame" || name == "orbit") {
        command.x = number("x");
        command.y = number("y");
        if (name == "frame") {
            command.width = number("width");
            command.height = number("height");
        }
    } else if (name != "fit") throw std::invalid_argument("Unsupported viewport action");
    if (args.size() != fields) throw std::invalid_argument("Unexpected viewport arguments");
    command.action = name;
    validate_command(kind, command);
    return command;
}

Viewport2DCamera agent_viewport_camera(const AgentViewportCommand& command, const Viewport2DCamera& current,
        double width, double height, const Viewport2DBounds& bounds) {
    validate_command(AgentViewportKind::Image2D, command);
    if (!positive(width) || !positive(height) || !positive(bounds.max_x - bounds.min_x) ||
            !positive(bounds.max_y - bounds.min_y)) throw std::invalid_argument("Invalid viewport size or content bounds");
    if (!valid_zoom(current.zoom) || !std::isfinite(current.center_x) || !std::isfinite(current.center_y) ||
            !std::isfinite(current.rotation_deg)) throw std::invalid_argument("Invalid viewport camera");

    auto next = current;
    if (command.action == "pan") next.pan(command.x, command.y);
    else if (command.action == "zoom") next.zoom_at(width * 0.5, height * 0.5, width, height, command.factor);
    else if (command.action == "center") {
        if (command.x < bounds.min_x || command.y < bounds.min_y || command.x > bounds.max_x || command.y > bounds.max_y)
            throw std::invalid_argument("Center the view inside the content bounds");
        next.center_x = command.x;
        next.center_y = command.y;
    } else {
        auto target = bounds;
        if (command.action == "frame") {
            // Adding the extent can round a shared far edge one representable step past the content.
            const auto far_edge = [](double end, double limit) {
                return end > limit && std::nextafter(end, limit) == limit ? limit : end;
            };
            target = {command.x, command.y, far_edge(command.x + command.width, bounds.max_x),
                far_edge(command.y + command.height, bounds.max_y)};
            if (target.min_x < bounds.min_x || target.min_y < bounds.min_y || target.max_x > bounds.max_x ||
                    target.max_y > bounds.max_y) throw std::invalid_argument("Frame a rectangle inside the content bounds");
        }
        next.zoom = 0; // fit_bounds leaves its receiver unchanged if the fit cannot be represented.
        next.fit_bounds(target, width, height);
    }
    if (!valid_zoom(next.zoom)) throw std::invalid_argument("Viewport zoom must be between 1e-6 and 1e6");

    // A rotated view can miss the image even if their world-aligned bounding boxes overlap.
    const Viewport2DBounds view{0, 0, width, height};
    if (!overlaps_axes(view, bounds, [&](double x, double y) { return next.view_to_world(x, y, width, height); }) ||
            !overlaps_axes(bounds, view, [&](double x, double y) { return next.world_to_view(x, y, width, height); }))
        throw std::invalid_argument("Keep part of the content visible");
    return next;
}

} // namespace rmlui_visual
