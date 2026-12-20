#include <rmlui_visual/viewport2d_model.hpp>

#include "check.hpp"

#include <cmath>
#include <limits>

using namespace rmlui_visual;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-8; }

void check_triangles(const Polygon2D& polygon, double expected_area) {
    const auto triangles = triangulate_polygon2d(polygon);
    check(!triangles.empty(), "expected valid triangles");
    double area = 0;
    for (const auto& triangle : triangles) {
        const auto a = signed_area_2d({triangle[0], triangle[1], triangle[2]});
        check(a > 0, "triangle winds counterclockwise");
        check(point_in_polygon2d({(triangle[0].x + triangle[1].x + triangle[2].x) / 3,
            (triangle[0].y + triangle[1].y + triangle[2].y) / 3}, polygon), "triangle centroid is in polygon");
        area += a;
    }
    check(near(area, expected_area), "triangles preserve domain area");
}

} // namespace

int main() {
    return run_cases("viewport2d_model_test", {
        {"concave_rings_and_holes", [] {
            Polygon2D shape{{{0, 0}, {5, 0}, {12, 0}, {12, 10}, {8, 10}, {8, 6}, {0, 6}, {0, 0}},
                {{{1, 1}, {3, 1}, {3, 3}, {1, 3}}, {{9, 7}, {9, 9}, {11, 9}, {11, 7}}}};
            check_triangles(shape, 80);
            check(point_in_polygon2d({0, 3}, shape), "outer border is included");
            check(!point_in_polygon2d({1, 1}, shape) && !point_in_polygon2d({2, 2}, shape), "hole is excluded");
            check(!point_in_polygon2d({3, 9}, shape), "concave cutout is excluded");
            normalize_ring_winding(shape.outer, false);
            check(signed_area_2d(shape.outer) < 0, "winding reversed");
            check_triangles(shape, 80);
        }},
        {"collinear_hole_bridges_preserve_area", [] {
            check_triangles({{{0, 0}, {100, 0}, {100, 100}, {0, 100}},
                {{{50, 35}, {57, 35}, {57, 39}, {50, 39}},
                 {{61, 39}, {67, 39}, {67, 44}, {61, 44}}}}, 9942);
        }},
        {"fit_huge_layer_with_bounded_center_first_plan", [] {
            Viewport2DLayerSpec layer;
            layer.width = layer.height = 1000000;
            Viewport2DCamera camera;
            camera.fit_bounds({0, 0, layer.width, layer.height}, 1000, 1000);
            const auto tiles = plan_pyramid_tiles(camera, layer, 1000, 1000);
            check(tiles.size() == 4096 && tiles.front().level == 0 &&
                tiles.front().tx == 1953 && tiles.front().ty == 1953, "single-level center window");
            layer.level_scales = {1, 2, 128, 64};
            camera.zoom = 1;
            layer.width = layer.height = 1000000;
            layer.tile_size = 1;
            const auto medium = plan_pyramid_tiles(camera, layer, 1000, 1000);
            check(!medium.empty() && medium.size() <= 4096 && medium.front().level == 3,
                "steps up to finest level within budget");
            const auto coarse = plan_pyramid_tiles(camera, layer, 4200, 4200);
            check(!coarse.empty() && coarse.size() <= 4096 && coarse.front().level == 2,
                "steps further to coarser level when intermediate exceeds budget");
            layer.level_scales.clear();
            layer.max_level = 8;
            const auto implicit = plan_pyramid_tiles(camera, layer, 100, 100);
            check(!implicit.empty() && implicit.size() == 2500 && implicit.front().level == 1,
                "implicit pyramid stops at first level under budget");
        }},
        {"tiny_zoom_does_not_commit_nonfinite_camera", [] {
            Viewport2DCamera camera{10, 20, 1e-308};
            camera.pan(32, 0);
            camera.zoom_at(0, 0, 100, 100, 2);
            check(camera.center_x == 10 && camera.center_y == 20 && camera.zoom == 1e-308,
                "overflow leaves the previous camera intact");
        }},
        {"invalid_rings_and_distance", [] {
            check(triangulate_polygon2d({{{0, 0}, {1, 0}, {2, 0}}, {}}).empty(), "collinear ring");
            check(triangulate_polygon2d({{{0, 0}, {3, 3}, {0, 3}, {4, 0}}, {}}).empty(), "crossing ring");
            check(triangulate_polygon2d({{{0, 0}, {5, 0}, {5, 5}, {0, 5}},
                {{{4, 4}, {6, 4}, {6, 6}, {4, 6}}}}).empty(), "hole crossing the outer edge");
            check(near(distance_to_polyline_2d({4, 3}, {{0, 0}, {0, 0}, {10, 0}}), 3), "segment distance");
            check(near(distance_to_polyline_2d({2, 2}, {{0, 0}, {4, 0}, {4, 4}}, true), 0), "closing segment");
            check(std::isinf(distance_to_polyline_2d({0, 0}, {})), "empty polyline");
        }},
        {"label_boxes_reserve_space_in_priority_order", [] {
            Viewport2DLabelLayout layout(500, 100, 16, 2);
            const auto first = layout.place({10.25, 30.25});
            check(first && first->x == 10.5 && first->y == 6.5 && first->width == 160 && first->height == 20,
                "caption is placed above the anchor and rounded to the device grid");
            check(!layout.place({10.25, 30.25}) && !layout.place({174, 30.25}) && !layout.place({10.25, 54}),
                "later captions cannot displace a reserved caption or consume its gap");
            check(layout.place({174.25, 30.25}) && layout.place({10.25, 54.25}),
                "a full gap is sufficient along either axis");
            const auto edge = layout.place({499.9, 1});
            check(edge && edge->x == 340 && edge->y == 5, "clamp at the right and flip below at the top");
        }},
        {"label_boxes_require_visible_anchor_and_room", [] {
            Viewport2DLabelLayout layout(48, 36, 24);
            check(!layout.place({-0.1, 0}) && !layout.place({48, 0}) && !layout.place({0, 36}) &&
                !layout.place({0, std::numeric_limits<double>::quiet_NaN()}) && !layout.place({0, 1}),
                "reject offscreen anchors and captions that cannot fit above or below");
            const auto box = layout.place({0, 0});
            check(box && box->x == 0 && box->y == 6 && box->width == 48 && box->height == 30,
                "an exact fit uses the scaled gap, height and available width");
            check(!Viewport2DLabelLayout(47.9, 36, 24).place({0, 0}) &&
                !Viewport2DLabelLayout(200, 100, 16, 0).place({0, 0}),
                "skip unreadably narrow boxes or invalid device metrics");
        }},
        {"label_boxes_bound_dense_views", [] {
            Viewport2DLabelLayout layout(4096, 4096, 16, 1.25);
            for (int i = 0; i < 128; ++i) {
                check(!layout.full() && layout.place({.8, 24.8 + 24 * i}).has_value(),
                    "device-aligned gaps at fractional DPR should not lose rows");
            }
            check(layout.full() && !layout.place({500, 100}),
                "omit even non-overlapping labels after the display budget");
        }},
        {"physical_axes_and_horizontal_ruler", [] {
            Viewport2DState state;
            state.unit_name = "px";
            check(state.scale().distance({3, 4}) == "5 px", "uncalibrated distances stay in image pixels");
            state.microns_per_world = Point2D{.25, .5};
            const auto scale = state.scale();
            check(scale.distance({12, 0}) == "3 \xc2\xb5m" && scale.distance({0, 8}) == "4 \xc2\xb5m" &&
                scale.distance({12, 8}) == "5 \xc2\xb5m", "distance uses both physical axes");
            check(scale.distance({0, 6000}) == "3 mm", "millimetres on large images");
            const auto horizontal = scale.ruler(500, 1.25);
            const auto vertical = scale.ruler(500, 1.25, 90);
            const auto diagonal = scale.ruler(500, 1.25, 45);
            check(horizontal.label == "20 \xc2\xb5m (X)" && near(horizontal.pixels, 100) &&
                vertical.label == "40 \xc2\xb5m (Y)" && near(vertical.pixels, 100) &&
                diagonal.label == "30 \xc2\xb5m" && near(diagonal.pixels, 30 * 1.25 / std::sqrt(.15625)),
                "ruler projects a horizontal screen distance onto the calibrated axes");
            const auto whole = Viewport2DScale{.499, .499, "um"}.ruler(717, 717. / 46000);
            check(whole.label == "3 mm" && near(whole.pixels, 3000 * 717. / 46000 / .499),
                "unit conversion leaves the calibrated length unchanged");
        }},
        {"camera_rotation_zoom_pan_and_fit", [] {
            Viewport2DCamera cam{10, 20, 2, 90, 5, 6};
            auto view = cam.world_to_view(13, 24, 100, 80);
            check(near(view.x, 42) && near(view.y, 46), "clockwise logical pixels");
            auto world = cam.view_to_world(view.x, view.y, 100, 80);
            check(near(world.x, 13) && near(world.y, 24), "rotated inverse");
            cam.zoom_at(view.x, view.y, 100, 80, 1.5);
            world = cam.view_to_world(view.x, view.y, 100, 80);
            check(near(world.x, 13) && near(world.y, 24), "zoom preserves cursor world coordinate");
            cam.pan(3, -6);
            const auto moved = cam.world_to_view(13, 24, 100, 80);
            check(near(moved.x, view.x + 3) && near(moved.y, view.y - 6), "pan follows view deltas");
            cam.fit_bounds({0, 0, 20, 10}, 100, 80, 10);
            check(near(cam.center_x, 10) && near(cam.center_y, 5) && near(cam.zoom, 3), "fit rotated bounds");
            check(cam.plane_z == 5 && cam.plane_t == 6, "camera changes preserve plane");
        }},
        {"level_thresholds_and_explicit_scales", [] {
            Viewport2DLayerSpec layer;
            layer.width = layer.height = 4096;
            layer.max_level = 4;
            Viewport2DCamera cam{512, 512, 0.5};
            check(plan_pyramid_tiles(cam, layer, 32, 32).at(0).level == 1, "inclusive zoom threshold");
            cam.zoom = 0.5001;
            check(plan_pyramid_tiles(cam, layer, 32, 32).at(0).level == 0, "zoom above threshold");
            cam.zoom = 0.25;
            check(plan_pyramid_tiles(cam, layer, 32, 32, 2).at(0).level == 1, "device pixel threshold");
            layer.level_scales = {8, 3, 1, 3};
            check(plan_pyramid_tiles(cam, layer, 32, 32).at(0).level == 1, "level IDs are original indices");
            cam.zoom = 10;
            check(plan_pyramid_tiles(cam, layer, 32, 32).at(0).level == 2, "finest fallback");
        }},
        {"rotated_visibility_edges_and_large_coordinates", [] {
            Viewport2DLayerSpec layer;
            layer.width = layer.height = 600;
            Viewport2DCamera cam{256, 256, 1, 45};
            const auto tiles = plan_pyramid_tiles(cam, layer, 150, 10);
            check(tiles.size() == 4 && tiles[0].tx == 0 && tiles[0].ty == 0 && tiles[3].tx == 1 && tiles[3].ty == 1,
                "rotated corners and deterministic tie order");
            cam = {595, 595, 1};
            const auto edge = plan_pyramid_tiles(cam, layer, 60, 60);
            check(edge.size() == 1 && edge[0].tx == 2 && edge[0].ty == 2 && near(edge[0].distance2, 3042),
                "partial edge tile center and extent");
            layer.width = layer.height = 1e12;
            layer.pixel_size = 10;
            cam = {4.0e12, 4.0e12, 1, 35};
            const auto large = plan_pyramid_tiles(cam, layer, 64, 64);
            check(!large.empty() && large[0].tx > 1000000000, "large tile indices");
            const auto world = cam.view_to_world(25, 10, 100, 100);
            const auto view = cam.world_to_view(world.x, world.y, 100, 100);
            check(std::abs(view.x - 25) < 0.001 && std::abs(view.y - 10) < 0.001, "large rotated roundtrip");
        }},
        {"invalid_plans", [] {
            Viewport2DLayerSpec layer;
            Viewport2DCamera cam;
            check(plan_pyramid_tiles(cam, layer, 100, 100).empty(), "empty layer");
            layer.width = layer.height = 100;
            check(plan_pyramid_tiles(cam, layer, 0, 100).empty(), "empty view");
            check(plan_pyramid_tiles(cam, layer, std::numeric_limits<double>::infinity(), 100).empty(), "infinite view");
            cam.center_x = -100;
            check(plan_pyramid_tiles(cam, layer, 100, 100).empty(), "outside layer");
            cam.zoom = 0;
            check(plan_pyramid_tiles(cam, layer, 100, 100).empty(), "invalid camera");
            cam = {};
            layer.tile_size = 0;
            check(plan_pyramid_tiles(cam, layer, 100, 100).empty(), "invalid tile size");
        }},
    });
}
