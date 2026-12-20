#include "scene_renderer_impl.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

using namespace viewport_detail;

namespace {

std::string blob_image_key(const Blob& blob) {
    std::string key = "img:" + blob.hash + ":" + std::to_string(blob.byte_size()) + ":" +
        std::to_string(static_cast<int>(blob.dtype));
    for (const auto dim : blob.shape) {
        key += ":" + std::to_string(dim);
    }
    return key;
}

} // namespace

Aabb SceneRenderer::Impl::fallback_bounds(std::string_view id, std::string_view type) const {
    if (type == cube_object_type) return {{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, true};
    if (type == box_object_type) {
        const Vec3 dims = get_vec3(effective_get(id, "dimensions"), {1, 1, 1});
        const double hx = std::abs(dims.x) * 0.5, hy = std::abs(dims.y) * 0.5, hz = std::abs(dims.z) * 0.5;
        return {{-hx, -hy, -hz}, {hx, hy, hz}, true};
    }
    if (type == icosphere_object_type) {
        const double r = std::max(0.001, get_real(effective_get(id, "radius"), 0.5));
        return {{-r, -r, -r}, {r, r, r}, true};
    }
    if (type == cylinder_object_type) {
        const double r = std::max(0.001, get_real(effective_get(id, "radius"), 0.5));
        const double h = std::max(0.001, get_real(effective_get(id, "height"), 1.0)) * 0.5;
        return {{-r, -h, -r}, {r, h, r}, true};
    }
    if (type == mesh_object_type) {
        if (const auto* mesh = get_user_mesh(id, get_bool(effective_get(id, "flat_shading"), false), false))
            return mesh->bounds;
    } else if (type == glb_object_type) {
        const double scale = std::max(0.0001, get_real(effective_get(id, "scale"), 1.0));
        if (const auto* glb = get_glb_asset(id); glb && glb->bounds.valid) {
            Aabb scaled = glb->bounds;
            scaled.min = {scaled.min.x * scale, scaled.min.y * scale, scaled.min.z * scale};
            scaled.max = {scaled.max.x * scale, scaled.max.y * scale, scaled.max.z * scale};
            return scaled;
        }
    } else if (type == point_cloud_object_type) {
        if (const auto* pc = get_point_cloud(id)) {
            const double pt_size = std::max(0.001, get_real(effective_get(id, "point_size"), 0.05));
            Aabb padded = pc->bounds;
            const double pad = std::max(0.02, pt_size * 0.5);
            if (padded.valid) {
                padded.min = {padded.min.x - pad, padded.min.y - pad, padded.min.z - pad};
                padded.max = {padded.max.x + pad, padded.max.y + pad, padded.max.z + pad};
            }
            return padded;
        }
    } else if (type == gaussian_splats_object_type) {
        if (const auto* splats = get_gaussian_splats(id)) return splats->bounds;
    } else if (type == line_segments_object_type || type == spline_catmull_rom_type ||
            type == spline_cubic_bezier_type || type == grid_object_type || type == camera_frustum_type) {
        if (const auto* ls = get_lines_for_object(id, type)) return ls->bounds;
    } else if (type == frame_object_type) {
        const double len = std::max(get_real(effective_get(id, "axes_length"), 0.5),
            get_real(effective_get(id, "origin_radius"), 0.05));
        return {{-len, -len, -len}, {len, len, len}, true};
    } else if (type == image_object_type) {
        const double hw = std::max(0.01, get_real(effective_get(id, "render_width"), 1.0)) * 0.5;
        const double hh = std::max(0.01, get_real(effective_get(id, "render_height"), 1.0)) * 0.5;
        return {{-hw, -hh, -0.01}, {hw, hh, 0.01}, true};
    } else if (type == label_object_type) {
        return {{-0.25, -0.15, -0.05}, {0.25, 0.15, 0.05}, true};
    }
    return {{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, true};
}

std::unordered_map<std::string_view, Matrix4> SceneRenderer::Impl::compute_world_map() const {
    std::unordered_map<std::string_view, Matrix4> map;
    const auto& document = view->document();
    map.reserve(document.preorder().size());
    for (const auto& id : document.preorder()) {
        Matrix4 parent = identity_matrix;
        if (const auto p = document.parent(id); !p.empty()) {
            if (const auto pit = map.find(p); pit != map.end()) parent = pit->second;
        }
        const auto* val = effective_get(id, object_transform_property);
        const auto* t = val ? std::get_if<Transform>(val) : nullptr;
        map.emplace(std::string_view(id), matrix_product(parent, transform_matrix(t ? *t : Transform{})));
    }
    return map;
}

std::unordered_map<std::string_view, bool> SceneRenderer::Impl::compute_visibility_map() const {
    std::unordered_map<std::string_view, bool> map;
    const auto& document = view->document();
    map.reserve(document.preorder().size());
    for (const auto& id : document.preorder()) {
        bool vis = true;
        if (const auto p = document.parent(id); !p.empty()) {
            if (const auto pit = map.find(p); pit != map.end() && !pit->second) vis = false;
        }
        if (vis) vis = get_bool(effective_get(id, object_visible_property), true);
        map.emplace(std::string_view(id), vis);
    }
    return map;
}

void SceneRenderer::Impl::collect(const ViewportCamera& camera, int width, int height, Pass pass,
        ViewControls* controls) {
    ++texture_frame;
    uniforms.clear();
    opaque_meshes.clear();
    alpha_meshes.clear();
    line_draws.clear();
    point_draws.clear();
    depth_quads.clear();
    overlay_quads.clear();
    sorted_splats.clear();
    if (pass == Pass::Display) {
        drawn.clear();
        labels_drawn = selection_drawn = false;
    }

    const double aspect = static_cast<double>(width) / height;
    const auto view_projection = camera.view_projection(aspect);
    const auto [right, up, back] = camera_axes(camera);
    const auto eye = camera.eye();

    const auto& document = view->document();
    const auto visible_map = compute_visibility_map();
    const bool use_stream_world = has_stream_transforms();
    const auto stream_worlds = use_stream_world ? compute_world_map() :
        std::unordered_map<std::string_view, Matrix4>{};
    const auto world_of = [&](std::string_view id) -> const Matrix4& {
        if (!use_stream_world) return worlds->world(id);
        const auto it = stream_worlds.find(id);
        return it != stream_worlds.end() ? it->second : identity_matrix;
    };

    if (controls) {
        controls->clear();
        controls->selection_revision = selection.revision();
        const auto primary = selection.primary();
        if (controls->orbit_origin()) {
            controls->build(camera, width, height, identity_matrix);
        } else if (controls->tool() != ViewportTool::Select && document.contains(primary) && visible_map.at(primary) &&
                (!controls->types || controls->types->spatial(document.type(primary)))) {
            const auto parent = document.parent(primary);
            const auto* pose = effective_get(primary, object_transform_property);
            if ((!pose || std::holds_alternative<Transform>(*pose)) &&
                    (parent.empty() || inverse_linear(world_of(parent)))) {
                auto world = world_of(primary);
                if (controls->tool() == ViewportTool::Scale) {
                    const auto rotation = world_rotation(*view, primary, stream_overrides);
                    for (int i = 0; i < 3; ++i)
                        for (int j = 0; j < 3; ++j) world[i * 4 + j] = rotation[j][i];
                }
                controls->build(camera, width, height, world);
            }
        }
        prepare_controls(*controls, view_projection);
    }

    // 1. Collect lights (matching default lighting identically when zero visible lights exist).
    SceneLightUniforms scene_u{};
    for (int i = 0; i < 16; ++i) scene_u.view_proj[i] = view_projection[i];
    scene_u.camera_right[0] = static_cast<float>(right.x);
    scene_u.camera_right[1] = static_cast<float>(right.y);
    scene_u.camera_right[2] = static_cast<float>(right.z);
    scene_u.camera_right[3] = static_cast<float>(width);
    scene_u.camera_up[0] = static_cast<float>(up.x);
    scene_u.camera_up[1] = static_cast<float>(up.y);
    scene_u.camera_up[2] = static_cast<float>(up.z);
    scene_u.camera_up[3] = static_cast<float>(height);
    scene_u.camera_eye[0] = static_cast<float>(eye.x);
    scene_u.camera_eye[1] = static_cast<float>(eye.y);
    scene_u.camera_eye[2] = static_cast<float>(eye.z);
    scene_u.camera_eye[3] = static_cast<float>(std::tan(camera.fov_y_degrees * pi / 360.0));

    active_clear_color = clear_color;

    bool enable_default_lights = true;
    double environment_intensity = 1.0;
    double exposure = 1.0;
    bool fog_enabled = false;
    std::array<float, 4> fog_col{0.5f, 0.5f, 0.5f, 0.0f};
    double fog_near = 10.0;
    double fog_far = 50.0;

    int visible_lights = 0;
    int dir_count = 0;
    int point_count = 0;
    for (const auto& id : document.preorder()) {
        const auto vis_it = visible_map.find(id);
        if (vis_it != visible_map.end() && !vis_it->second) continue;
        const auto type = document.type(id);
        if (type == scene_environment_type) {
            enable_default_lights = get_bool(effective_get(id, "enable_default_lights"), true);
            environment_intensity = std::max(0.0, get_real(effective_get(id, "environment_intensity"), 1.0));
            if (get_bool(effective_get(id, "background"), false)) {
                const auto bg = get_color(effective_get(id, "background_color"),
                    {0.12f, 0.12f, 0.12f, 1.f});
                active_clear_color = {bg[0], bg[1], bg[2], 1.0};
            }
            continue;
        }
        if (type == scene_fog_type) {
            fog_enabled = get_bool(effective_get(id, "enabled"), false);
            if (fog_enabled) {
                const auto fc = get_color(effective_get(id, object_color_property), {0.5f, 0.5f, 0.5f, 1.f});
                fog_col = {fc[0], fc[1], fc[2], 1.0f};
                fog_near = get_real(effective_get(id, "near"), 10.0);
                fog_far = get_real(effective_get(id, "far"), 50.0);
            } else {
                fog_col[3] = 0.0f;
            }
            continue;
        }
        if (type == viewport_post_fx_type) {
            exposure = std::max(0.0, get_real(effective_get(id, "exposure"), 1.0));
            continue;
        }
        if (!is_light_type(type)) continue;
        ++visible_lights;
        const double intensity = std::max(0.0, get_real(effective_get(id, "intensity"), 1.0));
        const auto& world = world_of(id);
        if (type == light_ambient_type) {
            const auto c = get_color(effective_get(id, object_color_property), {1.f, 1.f, 1.f, 1.f});
            for (int k = 0; k < 3; ++k) {
                const float add = static_cast<float>(c[k] * intensity);
                scene_u.ambient_sky[k] += add;
                scene_u.ambient_ground[k] += add;
            }
        } else if (type == light_hemisphere_type) {
            const auto sky = get_color(effective_get(id, "sky_color"), {1.f, 1.f, 1.f, 1.f});
            const auto ground = get_color(effective_get(id, "ground_color"), {0.3f, 0.3f, 0.3f, 1.f});
            for (int k = 0; k < 3; ++k) {
                scene_u.ambient_sky[k] += static_cast<float>(sky[k] * intensity);
                scene_u.ambient_ground[k] += static_cast<float>(ground[k] * intensity);
            }
        } else if (type == light_directional_type && dir_count < 4) {
            const auto c = get_color(effective_get(id, object_color_property), {1.f, 1.f, 1.f, 1.f});
            double dx = world[12], dy = world[13], dz = world[14];
            double len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (len <= 1e-4) {
                dx = world[4];
                dy = world[5];
                dz = world[6];
                len = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            if (len <= 1e-4) {
                dx = 0.0;
                dy = 1.0;
                dz = 0.0;
                len = 1.0;
            }
            scene_u.dir_dir[dir_count][0] = static_cast<float>(dx / len);
            scene_u.dir_dir[dir_count][1] = static_cast<float>(dy / len);
            scene_u.dir_dir[dir_count][2] = static_cast<float>(dz / len);
            scene_u.dir_color[dir_count][0] = static_cast<float>(c[0] * intensity);
            scene_u.dir_color[dir_count][1] = static_cast<float>(c[1] * intensity);
            scene_u.dir_color[dir_count][2] = static_cast<float>(c[2] * intensity);
            ++dir_count;
        } else if ((type == light_point_type || type == light_spot_type) && point_count < 4) {
            const auto c = get_color(effective_get(id, object_color_property), {1.f, 1.f, 1.f, 1.f});
            const double dist = std::max(0.0, get_real(effective_get(id, "distance"), 0.0));
            const double decay = std::max(0.0, get_real(effective_get(id, "decay"), 2.0));
            scene_u.point_pos[point_count][0] = static_cast<float>(world[12]);
            scene_u.point_pos[point_count][1] = static_cast<float>(world[13]);
            scene_u.point_pos[point_count][2] = static_cast<float>(world[14]);
            scene_u.point_pos[point_count][3] = static_cast<float>(dist);
            scene_u.point_color[point_count][0] = static_cast<float>(c[0] * intensity);
            scene_u.point_color[point_count][1] = static_cast<float>(c[1] * intensity);
            scene_u.point_color[point_count][2] = static_cast<float>(c[2] * intensity);
            scene_u.point_color[point_count][3] = static_cast<float>(decay);
            if (type == light_spot_type) {
                const double angle = std::max(0.01, std::min(pi * 0.49,
                    get_real(effective_get(id, "angle"), 1.04719755)));
                const double penumbra = std::max(0.0, std::min(1.0,
                    get_real(effective_get(id, "penumbra"), 0.0)));
                double sx = -world[12], sy = -world[13], sz = -world[14];
                double slen = std::sqrt(sx * sx + sy * sy + sz * sz);
                if (slen <= 1e-4) {
                    sx = -world[8];
                    sy = -world[9];
                    sz = -world[10];
                    slen = std::sqrt(sx * sx + sy * sy + sz * sz);
                }
                if (slen <= 1e-4) {
                    sx = 0.0;
                    sy = -1.0;
                    sz = 0.0;
                    slen = 1.0;
                }
                scene_u.spot_dir[point_count][0] = static_cast<float>(sx / slen);
                scene_u.spot_dir[point_count][1] = static_cast<float>(sy / slen);
                scene_u.spot_dir[point_count][2] = static_cast<float>(sz / slen);
                scene_u.spot_dir[point_count][3] = static_cast<float>(std::cos(angle));
                scene_u.spot_params[point_count][0] = static_cast<float>(std::cos(angle * (1.0 - penumbra)));
            } else {
                scene_u.spot_dir[point_count][3] = -2.0f;
            }
            ++point_count;
        }
    }

    if (visible_lights == 0 && enable_default_lights) {
        scene_u.ambient_sky[0] = scene_u.ambient_sky[1] = scene_u.ambient_sky[2] =
            static_cast<float>(0.35 * environment_intensity);
        scene_u.ambient_ground[0] = scene_u.ambient_ground[1] = scene_u.ambient_ground[2] =
            static_cast<float>(0.35 * environment_intensity);
        const double len = std::sqrt(0.3 * 0.3 + 0.8 * 0.8 + 0.5 * 0.5);
        scene_u.dir_dir[0][0] = static_cast<float>(0.3 / len);
        scene_u.dir_dir[0][1] = static_cast<float>(0.8 / len);
        scene_u.dir_dir[0][2] = static_cast<float>(0.5 / len);
        scene_u.dir_color[0][0] = scene_u.dir_color[0][1] = scene_u.dir_color[0][2] = 0.65f;
        dir_count = 1;
    } else if (visible_lights > 0 && environment_intensity != 1.0) {
        for (int k = 0; k < 3; ++k) {
            scene_u.ambient_sky[k] = static_cast<float>(scene_u.ambient_sky[k] * environment_intensity);
            scene_u.ambient_ground[k] = static_cast<float>(scene_u.ambient_ground[k] * environment_intensity);
        }
    }
    scene_u.counts[0] = static_cast<float>(dir_count);
    scene_u.counts[1] = static_cast<float>(point_count);
    for (int k = 0; k < 4; ++k) scene_u.fog_color[k] = fog_col[k];
    scene_u.fog_params[0] = static_cast<float>(fog_near);
    scene_u.fog_params[1] = static_cast<float>(fog_far);
    scene_u.fog_params[2] = static_cast<float>(exposure);
    scene_u.fog_params[3] = 0.0f;
    queue.WriteBuffer(scene_uniform_buffer, 0, &scene_u, sizeof(scene_u));

    // 2. Collect drawables in document pre-order.
    splat_scratch.clear();
    splat_order.clear();

    for (const auto& id : document.preorder()) {
        const auto vis_it = visible_map.find(id);
        if (vis_it != visible_map.end() && !vis_it->second) continue;
        const auto type = document.type(id);
        if (is_non_drawable_type(type)) continue;
        if (type == label_object_type && pass != Pass::Display) continue;

        const auto& world = world_of(id);
        const bool selected = pass != Pass::CleanCapture && selection.contains(id);
        // A filtered readback must not replace the displayed scene's picking bounds or layer inventory.
        const auto remember = [&](const Aabb& bounds) {
            if (pass != Pass::Display) return;
            drawn.push_back({id, world, bounds});
            labels_drawn |= type == label_object_type;
            selection_drawn |= selected;
        };
        const auto obj_col = selected ? selected_color : get_color(effective_get(id, object_color_property),
            base_color);
        const auto rot_fn = [&] { return world_rotation(*view, id, stream_overrides); };
        const double dx = world[12] - eye.x, dy = world[13] - eye.y, dz = world[14] - eye.z;
        const double raw_depth_sq = dx * dx + dy * dy + dz * dz;
        const double depth_sq = std::isfinite(raw_depth_sq) ? raw_depth_sq : 0.0;

        if (type == cube_object_type) {
            std::array<float, 4> opaque_col = obj_col;
            opaque_col[3] = 1.f;
            const auto draw = build_object_uniforms(view_projection, world, rot_fn, opaque_col, 1.f);
            const auto off = push_uniforms(draw.uniforms);
            opaque_meshes.push_back({unit_cube_gpu.vertices, unit_cube_gpu.indices, unit_cube_gpu.index_count, off,
                draw.mirrored, false, false, depth_sq});
            remember({{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, true});
            continue;
        }

        if (type == box_object_type || type == icosphere_object_type || type == cylinder_object_type ||
                type == mesh_object_type) {
            const bool wireframe = get_bool(effective_get(id, "wireframe"), false);
            const bool flat_shading = get_bool(effective_get(id, "flat_shading"), false);
            const double opacity = std::max(0.0, std::min(1.0, get_real(effective_get(id, "opacity"), 1.0)));
            std::array<float, 4> effective_col = obj_col;
            effective_col[3] = static_cast<float>(effective_col[3] * opacity);

            Matrix4 draw_world = world;
            Aabb pick_bounds;
            const GpuMesh* mesh_gpu = nullptr;

            if (type == box_object_type) {
                const Vec3 dims = get_vec3(effective_get(id, "dimensions"), {1, 1, 1});
                draw_world = matrix_product(world, scale_matrix(dims.x, dims.y, dims.z));
                const double hx = std::abs(dims.x) * 0.5, hy = std::abs(dims.y) * 0.5, hz = std::abs(dims.z) * 0.5;
                pick_bounds = {{-hx, -hy, -hz}, {hx, hy, hz}, true};
                mesh_gpu = get_primitive_mesh(box_object_type, false, wireframe);
            } else if (type == icosphere_object_type) {
                const double r = std::max(0.001, get_real(effective_get(id, "radius"), 0.5));
                const int subdiv = get_int(effective_get(id, "subdivisions"), 2);
                draw_world = matrix_product(world, scale_matrix(r, r, r));
                pick_bounds = {{-r, -r, -r}, {r, r, r}, true};
                mesh_gpu = get_icosphere_mesh(subdiv, flat_shading, wireframe);
            } else if (type == cylinder_object_type) {
                const double r = std::max(0.001, get_real(effective_get(id, "radius"), 0.5));
                const double h = std::max(0.001, get_real(effective_get(id, "height"), 1.0));
                const int segs = get_int(effective_get(id, "radial_segments"), 24);
                draw_world = matrix_product(world, scale_matrix(r, h, r));
                pick_bounds = {{-r, -h * 0.5, -r}, {r, h * 0.5, r}, true};
                mesh_gpu = get_cylinder_mesh(segs, flat_shading, wireframe);
            } else {
                mesh_gpu = get_user_mesh(id, flat_shading, wireframe);
                if (mesh_gpu) pick_bounds = mesh_gpu->bounds;
            }

            if (pick_bounds.valid) {
                pick_bounds.pad_min_half_extent(0.01);
                remember(pick_bounds);
            }
            if (!mesh_gpu || mesh_gpu->index_count == 0) continue;

            const float ignore_vert = (selected || type != mesh_object_type) ? 1.f : 0.f;
            const auto draw = build_object_uniforms(view_projection, draw_world, rot_fn, effective_col, ignore_vert);
            const auto off = push_uniforms(draw.uniforms);
            if (wireframe && mesh_gpu->wireframe_count > 0) {
                line_draws.push_back({mesh_gpu->wireframe_vertices, mesh_gpu->wireframe_count, off});
            } else {
                const bool is_alpha = effective_col[3] < 0.999f;
                const bool double_sided = (type == mesh_object_type) || is_alpha;
                MeshDrawCmd cmd{mesh_gpu->vertices, mesh_gpu->indices, mesh_gpu->index_count, off,
                    draw.mirrored, double_sided, is_alpha, depth_sq};
                if (is_alpha) alpha_meshes.push_back(cmd);
                else opaque_meshes.push_back(cmd);
            }
            continue;
        }

        if (type == glb_object_type) {
            const auto* glb = get_glb_asset(id);
            const double scale = std::max(0.0001, get_real(effective_get(id, "scale"), 1.0));
            if (!glb || glb->parts.empty()) continue;
            Aabb pick_bounds = glb->bounds;
            pick_bounds.min = {pick_bounds.min.x * scale, pick_bounds.min.y * scale, pick_bounds.min.z * scale};
            pick_bounds.max = {pick_bounds.max.x * scale, pick_bounds.max.y * scale, pick_bounds.max.z * scale};
            pick_bounds.pad_min_half_extent(0.01);
            remember(pick_bounds);

            const Matrix4 scaled_world = matrix_product(world, scale_matrix(scale, scale, scale));
            for (const auto& part : glb->parts) {
                if (part.mesh.index_count == 0) continue;
                const Matrix4 part_world = matrix_product(scaled_world, part.node_matrix);
                const auto col = selected ? selected_color : part.base_color;
                const float ignore_vert = selected ? 1.f : 0.f;
                const auto draw = build_object_uniforms(view_projection, part_world, rot_fn, col, ignore_vert);
                const auto off = push_uniforms(draw.uniforms);
                const bool is_alpha = col[3] < 0.999f;
                MeshDrawCmd cmd{part.mesh.vertices, part.mesh.indices, part.mesh.index_count, off,
                    draw.mirrored, true, is_alpha, depth_sq};
                if (is_alpha) alpha_meshes.push_back(cmd);
                else opaque_meshes.push_back(cmd);
            }
            continue;
        }

        if (type == point_cloud_object_type) {
            const auto* pc = get_point_cloud(id);
            if (!pc || pc->instance_count == 0) continue;
            const auto shape_name = get_string(effective_get(id, "point_shape"), "square");
            const float shape_id = shape_name == "circle" ? 1.f : (shape_name == "diamond" ? 2.f : 0.f);
            const float pt_size = static_cast<float>(std::max(0.001,
                get_real(effective_get(id, "point_size"), 0.05)));
            Aabb pick_bounds = pc->bounds;
            const double pad = std::max(0.02, static_cast<double>(pt_size) * 0.5);
            pick_bounds.min = {pick_bounds.min.x - pad, pick_bounds.min.y - pad, pick_bounds.min.z - pad};
            pick_bounds.max = {pick_bounds.max.x + pad, pick_bounds.max.y + pad, pick_bounds.max.z + pad};
            remember(pick_bounds);
            const float ignore_vert = (selected || !pc->has_colors) ? 1.f : 0.f;
            const auto draw = build_object_uniforms(view_projection, world, rot_fn, obj_col, ignore_vert, 1.f,
                shape_id, pt_size);
            point_draws.push_back({pc->instances, pc->instance_count, push_uniforms(draw.uniforms)});
            continue;
        }

        if (type == gaussian_splats_object_type) {
            const auto* splats = get_gaussian_splats(id);
            if (!splats || splats->cpu_splats.empty()) continue;
            remember(splats->bounds);
            const double col0 = std::sqrt(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
            const double col1 = std::sqrt(world[4] * world[4] + world[5] * world[5] + world[6] * world[6]);
            const double col2 = std::sqrt(world[8] * world[8] + world[9] * world[9] + world[10] * world[10]);
            const double raw_world_scale = std::max({col0, col1, col2, 1e-4});
            const float world_scale = static_cast<float>(std::isfinite(raw_world_scale) ? raw_world_scale : 1.0);
            for (const auto& s : splats->cpu_splats) {
                const double wx = world[0] * s.position[0] + world[4] * s.position[1] +
                    world[8] * s.position[2] + world[12];
                const double wy = world[1] * s.position[0] + world[5] * s.position[1] +
                    world[9] * s.position[2] + world[13];
                const double wz = world[2] * s.position[0] + world[6] * s.position[1] +
                    world[10] * s.position[2] + world[14];
                if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) continue;
                // Depth along camera view direction (-back).
                const float view_depth = static_cast<float>((eye.x - wx) * back.x + (eye.y - wy) * back.y +
                    (eye.z - wz) * back.z);
                if (!std::isfinite(view_depth)) continue;
                SplatInstance world_splat;
                world_splat.position[0] = static_cast<float>(wx);
                world_splat.position[1] = static_cast<float>(wy);
                world_splat.position[2] = static_cast<float>(wz);
                world_splat.radius = s.radius * world_scale;
                if (selected) {
                    const auto tinted = blend_selection_tint({s.color[0], s.color[1], s.color[2], s.color[3]},
                        0.55f);
                    for (int k = 0; k < 4; ++k) world_splat.color[k] = tinted[k];
                } else {
                    for (int k = 0; k < 4; ++k) world_splat.color[k] = s.color[k];
                }
                const auto index = static_cast<std::uint32_t>(splat_scratch.size());
                splat_scratch.push_back(world_splat);
                splat_order.emplace_back(view_depth, index);
            }
            continue;
        }

        if (type == line_segments_object_type || type == spline_catmull_rom_type ||
                type == spline_cubic_bezier_type || type == grid_object_type) {
            const auto* ls = get_lines_for_object(id, type);
            if (!ls || ls->vertex_count == 0) continue;
            remember(ls->bounds);
            const bool per_vertex = (type == line_segments_object_type &&
                get_blob(effective_get(id, "colors")) != nullptr) || (type == grid_object_type);
            const float ignore_vert = (selected || !per_vertex) ? 1.f : 0.f;
            const auto col = per_vertex && !selected ? std::array<float, 4>{1.f, 1.f, 1.f, 1.f} : obj_col;
            const auto draw = build_object_uniforms(view_projection, world, rot_fn, col, ignore_vert, 1.f);
            line_draws.push_back({ls->vertices, ls->vertex_count, push_uniforms(draw.uniforms)});
            continue;
        }

        if (type == frame_object_type) {
            const bool show_axes = get_bool(effective_get(id, "show_axes"), true);
            const double axes_len = std::max(0.005, get_real(effective_get(id, "axes_length"), 0.5));
            const double origin_r = std::max(0.001, get_real(effective_get(id, "origin_radius"), 0.05));
            const auto origin_col = selected ? selected_color :
                get_color(effective_get(id, "origin_color"), {0.93f, 0.87f, 0.f, 1.f});
            const double ext = std::max(axes_len, origin_r);
            remember({{-ext, -ext, -ext}, {ext, ext, ext}, true});

            const auto* sphere = get_icosphere_mesh(1, false, false);
            if (sphere && sphere->index_count > 0) {
                const Matrix4 sphere_world = matrix_product(world, scale_matrix(origin_r, origin_r, origin_r));
                const auto sdraw = build_object_uniforms(view_projection, sphere_world, rot_fn, origin_col, 1.f, 1.f);
                opaque_meshes.push_back({sphere->vertices, sphere->indices, sphere->index_count,
                    push_uniforms(sdraw.uniforms), sdraw.mirrored, false, false, depth_sq});
            }

            if (show_axes) {
                if (const auto* axes = get_lines_for_object(id, frame_object_type)) {
                    const auto ldraw = build_object_uniforms(view_projection, world, rot_fn,
                        selected ? selected_color : std::array<float, 4>{1.f, 1.f, 1.f, 1.f},
                        selected ? 1.f : 0.f, 1.f);
                    line_draws.push_back({axes->vertices, axes->vertex_count, push_uniforms(ldraw.uniforms)});
                }
            }
            continue;
        }

        if (type == camera_frustum_type) {
            const auto* ls = get_lines_for_object(id, camera_frustum_type);
            if (!ls || ls->vertex_count == 0) continue;
            remember(ls->bounds);
            const auto col = selected ? selected_color : get_color(effective_get(id, object_color_property),
                {1.f, 1.f, 1.f, 1.f});
            const auto draw = build_object_uniforms(view_projection, world, rot_fn, col, 1.f, 1.f);
            line_draws.push_back({ls->vertices, ls->vertex_count, push_uniforms(draw.uniforms)});

            if (const auto* img_blob = get_blob(effective_get(id, "image"))) {
                const auto* tex = get_or_upload_image(blob_image_key(*img_blob),
                    [&] { return decode_image_rgba8(*img_blob); });
                if (tex) {
                    const double fov = std::max(0.05, std::min(3.0, get_real(effective_get(id, "fov"), 1.04719755)));
                    const double aspect_f = std::max(0.1, get_real(effective_get(id, "aspect"), 1.77777778));
                    const double scale_f = std::max(0.01, get_real(effective_get(id, "scale"), 0.3));
                    const double half_h = std::tan(fov * 0.5) * scale_f;
                    const double half_w = half_h * aspect_f;
                    const Matrix4 qworld = matrix_product(world,
                        matrix_product(translation_matrix(0, 0, -scale_f),
                            scale_matrix(2.0 * half_w, 2.0 * half_h, 1.0)));
                    const auto qdraw = build_object_uniforms(view_projection, qworld, rot_fn,
                        selected ? selected_color : std::array<float, 4>{1.f, 1.f, 1.f, 1.f}, 1.f, 1.f);
                    depth_quads.push_back({tex->bind_group, push_uniforms(qdraw.uniforms), true});
                }
            }
            continue;
        }

        if (type == image_object_type) {
            const double rw = std::max(0.01, get_real(effective_get(id, "render_width"), 1.0));
            const double rh = std::max(0.01, get_real(effective_get(id, "render_height"), 1.0));
            remember({{-rw * 0.5, -rh * 0.5, -0.01}, {rw * 0.5, rh * 0.5, 0.01}, true});
            if (const auto* data_blob = get_blob(effective_get(id, "data"))) {
                const auto* tex = get_or_upload_image(blob_image_key(*data_blob),
                    [&] { return decode_image_rgba8(*data_blob); });
                if (tex) {
                    const Matrix4 qworld = matrix_product(world, scale_matrix(rw, rh, 1.0));
                    const auto col = selected ? selected_color : std::array<float, 4>{1.f, 1.f, 1.f, 1.f};
                    const auto draw = build_object_uniforms(view_projection, qworld, rot_fn, col, 1.f, 1.f);
                    depth_quads.push_back({tex->bind_group, push_uniforms(draw.uniforms), true});
                }
            }
            continue;
        }

        if (type == label_object_type) {
            const auto text = get_string(effective_get(id, "text"), id);
            const std::string key = "lbl:" + std::string(text);
            const auto* tex = get_or_upload_image(key, [&] { return rasterize_label_rgba8(text); });
            if (!tex) continue;
            const auto mode = get_string(effective_get(id, "font_size_mode"), "screen");
            const bool depth_test = get_bool(effective_get(id, "depth_test"), true);
            const double tex_aspect = static_cast<double>(tex->width) / std::max<std::uint32_t>(1, tex->height);
            double label_h = get_real(effective_get(id, "font_size_scene"), 0.25);
            if (mode == "screen") {
                const double px_size = std::max(8.0, get_real(effective_get(id, "font_size_screen"), 14.0));
                const double view_depth = std::max(viewport_near_plane,
                    (eye.x - world[12]) * back.x + (eye.y - world[13]) * back.y + (eye.z - world[14]) * back.z);
                label_h = (px_size / std::max(1, height)) * 2.0 * view_depth *
                    std::tan(camera.fov_y_degrees * pi / 360.0);
            }
            const double label_w = label_h * tex_aspect;
            remember({{-label_w * 0.5, -label_h * 0.5, -0.05}, {label_w * 0.5, label_h * 0.5, 0.05}, true});

            const Matrix4 billboard = {
                right.x * label_w, right.y * label_w, right.z * label_w, 0.0,
                up.x * label_h, up.y * label_h, up.z * label_h, 0.0,
                back.x, back.y, back.z, 0.0,
                world[12], world[13], world[14], 1.0
            };
            const auto col = selected ? selected_color : std::array<float, 4>{1.f, 1.f, 1.f, 1.f};
            const auto draw = build_object_uniforms(view_projection, billboard, rot_fn, col, 1.f, 1.f);
            const auto off = push_uniforms(draw.uniforms);
            if (depth_test) depth_quads.push_back({tex->bind_group, off, true});
            else overlay_quads.push_back({tex->bind_group, off, false});
            continue;
        }
    }

    // Back-to-front sort for translucent meshes & gaussian splats.
    std::sort(alpha_meshes.begin(), alpha_meshes.end(),
        [](const MeshDrawCmd& a, const MeshDrawCmd& b) { return a.depth_sq > b.depth_sq; });

    if (!splat_order.empty()) {
        std::sort(splat_order.begin(), splat_order.end(),
            [](const auto& a, const auto& b) { return a.first > b.first; });
        sorted_splats.reserve(splat_order.size());
        for (const auto& [depth, index] : splat_order) {
            (void)depth;
            sorted_splats.push_back(splat_scratch[index]);
        }
        if (sorted_splats.size() > splat_instance_capacity) {
            splat_instance_capacity = std::max<std::size_t>(256, splat_instance_capacity * 2);
            while (splat_instance_capacity < sorted_splats.size()) splat_instance_capacity *= 2;
            wgpu::BufferDescriptor desc;
            desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
            desc.size = splat_instance_capacity * sizeof(SplatInstance);
            splat_instance_buffer = device.CreateBuffer(&desc);
        }
        queue.WriteBuffer(splat_instance_buffer, 0, sorted_splats.data(),
            sorted_splats.size() * sizeof(SplatInstance));
    }

    if (pass == Pass::Display) {
        drawn_view = view;
        drawn_document = document.revision();
        drawn_stream_revision = stream_revision;
        drawn_valid = true;
    }

    if (uniforms.size() > object_uniform_slots) {
        auto slots = std::max<std::size_t>(initial_uniform_slots, object_uniform_slots);
        while (slots < uniforms.size()) slots *= 2;
        create_object_uniform_buffer(slots);
    }
    if (!uniforms.empty()) {
        queue.WriteBuffer(object_uniform_buffer, 0, uniforms.data(),
            uniforms.size() * sizeof(ObjectUniforms));
    }
}

} // namespace rmlui_visual
