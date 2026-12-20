#include <rmlui_visual/agent_viewport.hpp>
#include <rmlui_visual/viewport2d_overlay.hpp>

#include "check.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace rmlui_visual;

namespace {

using Pixels = std::vector<std::uint8_t>;
constexpr Rgba8 clear{0, 0, 0, 0};

Rgba8 pixel(const Pixels& pixels, int width, int x, int y) {
    const auto i = 4 * (y * width + x);
    return {pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

bool near(double a, double b) { return std::abs(a - b) < 1e-8; }

template<class F>
void expect_invalid(F run, const char* message) {
    try {
        run();
    } catch (const std::invalid_argument&) {
        return;
    }
    check(false, message);
}

} // namespace

int main() {
    return run_cases("agent_viewport_test", {
        {"rotated_world_frame_and_logical_pan", [] {
            const Viewport2DCamera initial{110, 220, 4, 90, 5, 7};
            const auto apply = [](const Viewport2DCamera& camera, const AgentViewportCommand& command) {
                return agent_viewport_camera(command, camera, 160, 120, {100, 200, 220, 280});
            };
            const auto fit = apply(initial, {"a", "fit"});
            check(near(fit.center_x, 160) && near(fit.center_y, 240) && near(fit.zoom, 1),
                "fit accounts for the rotated extent and world origin");
            const auto frame = apply(fit, {"b", "frame", 110, 220, 40, 10});
            const auto corner = frame.world_to_view(110, 220, 160, 120);
            check(near(frame.zoom, 3) && near(corner.x, 95) && near(corner.y, 0),
                "rotated world rectangle fills the limiting axis");
            const auto pan = apply(frame, {"c", "pan", 12, 6});
            const auto moved = pan.world_to_view(130, 225, 160, 120);
            check(near(moved.x, 92) && near(moved.y, 66), "pan moves the image right and down in view pixels");
            const auto zoom = apply(pan, {"d", "zoom", 0, 0, 0, 0, 2});
            check(near(zoom.center_x, 128) && near(zoom.center_y, 229) && near(zoom.zoom, 6),
                "zoom preserves the new world center");
            const auto center = apply(zoom, {"e", "center", 150, 250});
            check(near(center.center_x, 150) && near(center.center_y, 250) && near(center.zoom, 6),
                "absolute center preserves magnification");
            check(center.rotation_deg == 90 && center.plane_z == 5 && center.plane_t == 7,
                "navigation preserves orientation and planes");
        }},
        {"fractional_frame_at_content_edges", [] {
            const auto frame = [](double width, double height) {
                return agent_viewport_camera({"f", "frame", .1, .1, width, height}, {.15, .15},
                    120, 90, {0, 0, .3, .3});
            };
            // In binary double, .1 + .2 lands one representable value past .3.
            const auto camera = frame(.2, .2);
            check(near(camera.center_x, .2) && near(camera.center_y, .2) && near(camera.zoom, 450),
                "a fractional frame ending at the right and bottom edges fits the requested region");
            expect_invalid([&] { frame(.20000001, .2); }, "real overshoot of the right edge accepted");
            expect_invalid([&] { frame(.2, .20000001); }, "real overshoot of the bottom edge accepted");
        }},
        {"rotated_pan_requires_visible_content", [] {
            const auto pan = [](double delta) {
                return agent_viewport_camera({"p", "pan", delta, delta}, {50, 50, 1, 45}, 100, 100, {0, 0, 100, 100});
            };
            const auto visible = pan(80).world_to_view(0, 50, 100, 100);
            check(visible.x > 90 && visible.x < 100 && visible.y > 90 && visible.y < 100,
                "a corner can remain visible with the center off screen");
            expect_invalid([&] { pan(110); }, "overlapping bounding boxes alone do not guarantee visible content");
        }},
        {"invalid_camera_requests", [] {
            const Viewport2DBounds bounds{0, 0, 100, 100};
            const Viewport2DCamera camera{50, 50, 1, 0};
            const auto reject = [&](const AgentViewportCommand& command, const char* message) {
                expect_invalid([&] { agent_viewport_camera(command, camera, 100, 100, bounds); }, message);
            };
            reject({"a", "center", -1, 50}, "center outside the image accepted");
            reject({"b", "frame", 90, 90, 20, 20}, "partially outside frame accepted");
            reject({"c", "frame", 20, 20, 0, 10}, "empty frame accepted");
            reject({"d", "pan", std::numeric_limits<double>::quiet_NaN(), 1}, "nonfinite pan accepted");
            reject({"e", "orbit", 1, 1}, "3D action accepted by image camera");
            const AgentViewportCommand fit{"f", "fit"};
            expect_invalid([&] { agent_viewport_camera(fit, camera, 100, 0, bounds); }, "empty viewport accepted");
            expect_invalid([&] { agent_viewport_camera(fit, camera, 100, 100, {}); }, "empty content accepted");
            expect_invalid([&] {
                agent_viewport_camera({"g", "zoom", 0, 0, 0, 0, 2}, {50, 50, 1e6}, 100, 100, bounds);
            }, "zoom beyond supported magnification accepted");
        }},
        {"visible_snapshot_redacts_metadata_and_preserves_style", [] {
            Viewport2DState state;
            state.layers.resize(3);
            state.layers[0].id = "hidden";
            state.layers[0].visible = false;
            state.layers[1].id = "muted";
            state.layers[1].opacity = 0;
            state.layers[2].id = "visible";
            state.layers[2].opacity = .5;
            const auto add = [&](const char* layer_id, double x) -> Viewport2DVectorItem& {
                auto& item = state.vectors.emplace_back();
                item.layer_id = layer_id;
                item.id = "private-" + item.layer_id;
                item.label = "private-label";
                item.label_anchor = Point2D{x, 13};
                item.geometry.label = "private-geometry";
                item.geometry.kind = Viewport2DGeometryKind::Point;
                item.geometry.points = {{x, 4}};
                item.fill = {1, 2, 3, 101};
                item.stroke = {4, 5, 6, 155};
                item.selected_fill = {7, 8, 9, 201};
                item.selected_stroke = {10, 11, 12, 255};
                return item;
            };
            add("hidden", 4);
            add("unlisted", 12);
            add("muted", 20);
            add("visible", 28).selected = true;

            const auto snapshot = snapshot_viewport2d_overlays(state);
            check(snapshot.vectors.size() == 2 && snapshot.rasters.empty(),
                "hidden and zero-opacity layers are excluded, rasters are host-supplied");
            for (const auto& item : snapshot.vectors) {
                check(item.id.empty() && item.layer_id.empty() && item.label.empty() && item.geometry.label.empty() &&
                    !item.label_anchor, "snapshot leaked identifiers, labels or label anchors");
            }
            const auto& first = snapshot.vectors.front();
            const auto& last = snapshot.vectors.back();
            check(first.geometry.points.at(0).x == 12 && first.fill == Rgba8{1, 2, 3, 101} &&
                last.geometry.points.at(0).x == 28 && last.selected, "unlisted vectors retain visibility and draw order");
            check(last.fill == Rgba8{1, 2, 3, 51} && last.stroke == Rgba8{4, 5, 6, 78} &&
                last.selected_fill == Rgba8{7, 8, 9, 101} && last.selected_stroke == Rgba8{10, 11, 12, 128},
                "layer opacity rounds each normal and selected alpha without premultiplying RGB");
            const auto& source = state.vectors.back();
            check(source.id == "private-visible" && source.layer_id == "visible" && source.label == "private-label" &&
                source.geometry.label == "private-geometry" && source.label_anchor && source.label_anchor->y == 13 &&
                source.selected_fill.a == 201,
                "redaction and opacity must not modify the live viewport");
        }},
        {"faint_marker_does_not_switch_to_stroke", [] {
            Viewport2DState state;
            auto& layer = state.layers.emplace_back();
            layer.id = "faint";
            layer.opacity = .25;
            auto& marker = state.vectors.emplace_back();
            marker.layer_id = layer.id;
            marker.geometry.kind = Viewport2DGeometryKind::Point;
            marker.geometry.points = {{4, 4}};
            marker.fill = {255, 0, 0, 1};
            marker.stroke = {0, 255, 0, 255};
            Pixels pixels(8 * 8 * 4);
            composite_viewport2d_overlays(pixels, 8, 8, {4, 4}, snapshot_viewport2d_overlays(state));
            check(pixel(pixels, 8, 4, 4) == clear,
                "rounding a faint marker fill to transparent must not reveal its fallback stroke");
        }},
        {"rasters_above_and_below_annotations", [] {
            Viewport2DOverlays layers;
            auto& marker = layers.vectors.emplace_back();
            marker.geometry.kind = Viewport2DGeometryKind::Point;
            marker.geometry.points = {{8, 4}};
            marker.fill = {10, 120, 230, 255};
            marker.radius_px = 6;
            const auto red = std::make_shared<const Pixels>(Pixels{255, 0, 0, 255});
            const auto blue = std::make_shared<const Pixels>(Pixels{0, 0, 255, 255});
            layers.rasters.push_back({red, 1, 1, {8, 0, 16, 8}, 1, true});
            layers.rasters.push_back({blue, 1, 1, {0, 0, 16, 8}});
            Pixels pixels(16 * 8 * 4);
            composite_viewport2d_overlays(pixels, 16, 8, {8, 4}, layers);
            check(pixel(pixels, 16, 0, 4) == Rgba8{0, 0, 255, 255} && pixel(pixels, 16, 5, 4) == marker.fill &&
                pixel(pixels, 16, 10, 4) == Rgba8{255, 0, 0, 255},
                "foreground masks cover annotations even when background masks are supplied last");
        }},
        {"cardinal_and_oblique_mask_sampling", [] {
            auto mask = std::make_shared<Pixels>(8 * 8 * 4);
            for (int y = 0; y < 8; ++y) {
                for (int x = 0; x < 8; ++x) {
                    const int i = 4 * (8 * y + x);
                    (*mask)[i] = static_cast<std::uint8_t>(x);
                    (*mask)[i + 1] = static_cast<std::uint8_t>(y);
                    (*mask)[i + 3] = 255;
                }
            }
            Viewport2DOverlays layers;
            layers.rasters.push_back({mask, 8, 8, {0, 0, 8, 8}});
            Pixels pixels(4 * 4 * 4);
            composite_viewport2d_overlays(pixels, 4, 4, {4, 4, .5, 90}, layers);
            for (int y = 0; y < 4; ++y) {
                for (int x = 0; x < 4; ++x) {
                    const auto texel = pixel(pixels, 4, x, y);
                    check(texel.r == 2 * y + 1 && texel.g == 7 - 2 * x && texel.a == 255,
                        "clockwise quarter turn picked the preceding label at an exact texel boundary");
                }
            }
            composite_viewport2d_overlays(pixels, 4, 4, {4, 4, .5, 37}, layers);
            // Inverse rotation puts these pixel centers at (2.600, 3.803) and (2.206, 6.604).
            check(pixel(pixels, 4, 1, 1) == Rgba8{2, 3, 0, 255} && pixel(pixels, 4, 0, 2) == Rgba8{2, 6, 0, 255},
                "oblique mask registration must not snap to a cardinal direction");
        }},
        {"detached_hole_only_draws_outlines", [] {
            Viewport2DOverlays layers;
            auto& polygon = layers.vectors.emplace_back();
            polygon.geometry.kind = Viewport2DGeometryKind::Polygon;
            polygon.geometry.points = {{2, 2}, {24, 2}, {24, 22}, {2, 22}};
            polygon.geometry.holes = {{{30, 4}, {30, 20}, {46, 20}, {46, 4}}};
            polygon.fill = {255, 0, 0, 255};
            polygon.stroke = {0, 255, 0, 255};
            polygon.stroke_px = 4;
            Pixels pixels(48 * 24 * 4);
            composite_viewport2d_overlays(pixels, 48, 24, {24, 12}, layers);
            check(pixel(pixels, 48, 12, 12) == clear && pixel(pixels, 48, 38, 12) == clear,
                "invalid polygon must not fill the outer ring or turn a detached hole into an island");
            check(pixel(pixels, 48, 2, 12) == polygon.stroke && pixel(pixels, 48, 30, 12) == polygon.stroke,
                "invalid polygon still shows the outer and detached outlines");
        }},
        {"crossing_rings_preserve_strokes_without_fills", [] {
            Viewport2DOverlays layers;
            layers.vectors.resize(2);
            const Rgba8 stroke{10, 90, 230, 255};
            for (auto& item : layers.vectors) {
                item.geometry.kind = Viewport2DGeometryKind::Polygon;
                item.fill = {255, 0, 0, 255};
                item.stroke = stroke;
                item.stroke_px = 3;
            }
            layers.vectors[0].geometry.points = {{2, 2}, {30, 2}, {4, 28}, {24, 28}};
            auto& overlapping = layers.vectors[1].geometry;
            overlapping.points = {{36, 2}, {76, 2}, {76, 30}, {36, 30}};
            overlapping.holes = {{{40, 6}, {40, 20}, {56, 20}, {56, 6}},
                {{50, 12}, {50, 26}, {68, 26}, {68, 12}}};
            Pixels pixels(80 * 32 * 4);
            composite_viewport2d_overlays(pixels, 80, 32, {40, 16}, layers);
            check(pixel(pixels, 80, 16, 2) == stroke && pixel(pixels, 80, 16, 6) == clear &&
                pixel(pixels, 80, 14, 24) == clear, "self-intersecting shell shows its outline but neither lobe fills");
            check(pixel(pixels, 80, 71, 16) == clear && pixel(pixels, 80, 53, 16) == clear,
                "overlapping holes suppress fill in both the shell and the overlap");
            check(pixel(pixels, 80, 36, 16) == stroke && pixel(pixels, 80, 40, 10) == stroke &&
                pixel(pixels, 80, 68, 16) == stroke, "overlapping holes retain all three outlines");
        }},
        {"selected_polygon_and_mask_share_world_coordinates", [] {
            const Pixels source{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 0};
            const auto mask = std::make_shared<Pixels>(source);
            Viewport2DOverlays layers;
            layers.rasters.push_back({mask, 2, 2, {94, 190, 110, 202}});
            auto& polygon = layers.vectors.emplace_back();
            polygon.geometry.kind = Viewport2DGeometryKind::Polygon;
            polygon.geometry.points = {{94, 190}, {110, 190}, {110, 196}, {94, 196}};
            polygon.geometry.holes = {{{96, 191}, {96, 195}, {100, 195}, {100, 191}}};
            polygon.selected = true;
            polygon.hit_testable = false;
            polygon.fill = {255, 255, 255, 255};
            polygon.selected_fill = {81, 32, 177, 255};
            polygon.selected_stroke = clear;
            Pixels pixels(49 * 41 * 4);
            composite_viewport2d_overlays(pixels, 49, 41, {100, 200, 2, 90}, layers);
            // The four mask texel centers rotate clockwise around an offset camera center.
            check(pixel(pixels, 49, 38, 16) == Rgba8{255, 0, 0, 255}, "hole exposes the red mask texel");
            check(pixel(pixels, 49, 38, 32) == polygon.selected_fill,
                "selected non-interactive annotation covers the green texel");
            check(pixel(pixels, 49, 26, 16) == Rgba8{0, 0, 255, 255}, "blue texel follows rotation and zoom");
            check(pixel(pixels, 49, 26, 32) == clear && pixel(pixels, 49, 10, 16) == clear,
                "transparent texels and space outside the mask leave the image alone");
            check(*mask == source, "composition modified the host's mask");
        }},
        {"straight_alpha_and_hidden_styles", [] {
            Pixels pixel_data{0, 0, 255, 128};
            Viewport2DOverlays layers;
            const auto red = std::make_shared<const Pixels>(Pixels{255, 0, 0, 128});
            layers.rasters.push_back({red, 1, 1, {0, 0, 1, 1}, .5});
            layers.rasters.push_back({red, 1, 1, {0, 0, 1, 1}, 0});
            auto& hidden = layers.vectors.emplace_back();
            hidden.geometry.kind = Viewport2DGeometryKind::Point;
            hidden.geometry.points = {{.5, .5}};
            hidden.fill = hidden.stroke = clear;
            composite_viewport2d_overlays(pixel_data, 1, 1, {.5, .5}, layers);
            check(pixel(pixel_data, 1, 0, 0) == Rgba8{102, 0, 153, 160},
                "mask opacity multiplies source alpha and colors remain straight RGBA");
        }},
        {"marker_shapes_and_open_strokes_in_screen_pixels", [] {
            Viewport2DOverlays layers;
            auto& diamond = layers.vectors.emplace_back();
            diamond.geometry.kind = Viewport2DGeometryKind::Point;
            diamond.geometry.points = {{7, 7}};
            diamond.radius_px = 5;
            const Rgba8 ink{0, 90, 210, 255};
            diamond.stroke = ink;
            auto& circles = layers.vectors.emplace_back();
            circles.geometry.kind = Viewport2DGeometryKind::Points;
            circles.geometry.points = {{23, 7}, {27, 18}};
            circles.radius_px = 5;
            circles.fill = ink;
            auto& line = layers.vectors.emplace_back();
            line.geometry.kind = Viewport2DGeometryKind::Polyline;
            line.geometry.points = {{-8, 24}, {19, 24}, {19, 31}};
            line.selected = true;
            line.selected_stroke = ink;
            line.stroke_px = 3;
            Pixels pixels(64 * 64 * 4);
            composite_viewport2d_overlays(pixels, 64, 64, {16, 16, 2}, layers, 2);
            check(pixel(pixels, 64, 22, 14) == ink && pixel(pixels, 64, 27, 14) == clear,
                "marker radius uses output scale but not camera zoom, falling back to stroke");
            check(pixel(pixels, 64, 20, 20) == clear && pixel(pixels, 64, 51, 19) == ink &&
                pixel(pixels, 64, 54, 36) == ink, "single markers are diamonds and point sets are circles");
            check(pixel(pixels, 64, 0, 50) == ink && pixel(pixels, 64, 38, 56) == ink &&
                pixel(pixels, 64, 11, 55) == clear, "selected line clips at the edge without closing or filling");
        }},
        {"opposite_corner_rectangles_and_ellipses", [] {
            Viewport2DOverlays layers;
            const Rgba8 ink{10, 200, 80, 255};
            auto& rect = layers.vectors.emplace_back();
            rect.geometry.kind = Viewport2DGeometryKind::Rect;
            rect.geometry.points = {{24, 26}, {-8, 4}};
            rect.stroke = clear;
            rect.fill = ink;
            auto& ellipse = layers.vectors.emplace_back();
            ellipse.geometry.kind = Viewport2DGeometryKind::Ellipse;
            ellipse.geometry.points = {{34, 6}, {62, 26}};
            ellipse.stroke = clear;
            ellipse.fill = ink;
            Pixels pixels(64 * 32 * 4);
            composite_viewport2d_overlays(pixels, 64, 32, {32, 16}, layers);
            check(pixel(pixels, 64, 0, 10) == ink && pixel(pixels, 64, 27, 10) == clear,
                "reversed rectangle corners clip to the viewport");
            check(pixel(pixels, 64, 58, 16) == ink && pixel(pixels, 64, 36, 7) == clear,
                "ellipse is inscribed in its bounds, not filled as a box");
        }},
        {"invalid_overlay_storage_and_projection", [] {
            const auto image = std::make_shared<Pixels>(16, 255);
            Viewport2DOverlays layers;
            const Viewport2DCamera camera{1, 1};
            Pixels wide(8193 * 4);
            expect_invalid([&] { composite_viewport2d_overlays(wide, 8193, 1, camera, layers); },
                "target exceeding the per-axis limit accepted despite small area");
            expect_invalid([&] { composite_viewport2d_overlays(*image, 3, 2, camera, layers); }, "short output accepted");
            expect_invalid([&] { composite_viewport2d_overlays(*image, 2, 2, camera, layers, 0); }, "zero scale accepted");
            layers.rasters.push_back({image, 2, 2, {0, 0, 2, 2}});
            expect_invalid([&] { composite_viewport2d_overlays(*image, 2, 2, camera, layers); }, "aliased mask accepted");
            Pixels output(16);
            layers.rasters.front().width = 3;
            expect_invalid([&] { composite_viewport2d_overlays(output, 2, 2, camera, layers); }, "short mask accepted");
            layers.rasters.front().width = 2;
            layers.rasters.front().bounds.max_x = std::numeric_limits<double>::infinity();
            expect_invalid([&] { composite_viewport2d_overlays(output, 2, 2, camera, layers); }, "infinite mask accepted");
        }},
    });
}
