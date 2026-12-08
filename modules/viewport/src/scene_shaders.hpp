#pragma once

#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_renderer.hpp>
#include <rmlui_visual/scene_types.hpp>

#include "viewport_math.hpp"

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

namespace rmlui_visual::viewport_detail {

constexpr std::uint64_t scene_uniform_binding_size = 576;
constexpr std::uint64_t object_uniform_binding_size = 208;
constexpr std::size_t initial_uniform_slots = 128;
constexpr std::size_t kept_depth_buffers = 4;
constexpr std::size_t max_gpu_cache_entries = 256;

constexpr std::array<float, 4> base_color{
    static_cast<float>(default_object_color.r),
    static_cast<float>(default_object_color.g),
    static_cast<float>(default_object_color.b),
    static_cast<float>(default_object_color.a),
};
constexpr std::array<float, 4> selected_color{0x72 / 255.f, 0xa4 / 255.f, 0xdc / 255.f, 1.f};
constexpr double pi = 3.14159265358979323846;

struct SceneLightUniforms {
    float view_proj[16];
    float camera_right[4];
    float camera_up[4];
    float camera_eye[4];
    float ambient_sky[4];
    float ambient_ground[4];
    float counts[4];
    float dir_dir[4][4];
    float dir_color[4][4];
    float point_pos[4][4];
    float point_color[4][4];
    float spot_dir[4][4];
    float spot_params[4][4];
    float fog_color[4];
    float fog_params[4];
};
static_assert(sizeof(SceneLightUniforms) == scene_uniform_binding_size);

struct alignas(256) ObjectUniforms {
    float clip[16];
    float model[16];
    float normal[12];
    float color[4];
    float params[4];
};
static_assert(sizeof(ObjectUniforms) == 256);

constexpr char scene_object_shader[] = R"wgsl(
struct SceneLights {
    view_proj: mat4x4f,
    camera_right: vec4f,
    camera_up: vec4f,
    camera_eye: vec4f,
    ambient_sky: vec4f,
    ambient_ground: vec4f,
    counts: vec4f,
    dir_dir: array<vec4f, 4>,
    dir_color: array<vec4f, 4>,
    point_pos: array<vec4f, 4>,
    point_color: array<vec4f, 4>,
    spot_dir: array<vec4f, 4>,
    spot_params: array<vec4f, 4>,
    fog_color: vec4f,
    fog_params: vec4f,
}

struct ObjectData {
    clip: mat4x4f,
    model: mat4x4f,
    normal: mat3x3f,
    color: vec4f,
    params: vec4f,
}

@group(0) @binding(0) var<uniform> scene: SceneLights;
@group(1) @binding(0) var<uniform> obj: ObjectData;

fn apply_fog_and_exposure(rgb: vec3f, world_pos: vec3f) -> vec3f {
    var out_rgb = rgb;
    if (scene.fog_color.w > 0.5) {
        let dist = length(world_pos - scene.camera_eye.xyz);
        let span = max(scene.fog_params.y - scene.fog_params.x, 1e-4);
        let factor = clamp((dist - scene.fog_params.x) / span, 0.0, 1.0);
        out_rgb = mix(out_rgb, scene.fog_color.rgb, factor);
    }
    return out_rgb * max(scene.fog_params.z, 0.0);
}

struct MeshVaryings {
    @builtin(position) position: vec4f,
    @location(0) normal: vec3f,
    @location(1) color: vec4f,
    @location(2) world_pos: vec3f,
}

@vertex
fn mesh_vertex_main(
    @location(0) position: vec3f,
    @location(1) normal: vec3f,
    @location(2) color: vec4f,
) -> MeshVaryings {
    var out: MeshVaryings;
    out.position = obj.clip * vec4f(position, 1.0);
    out.normal = obj.normal * normal;
    out.color = color;
    out.world_pos = (obj.model * vec4f(position, 1.0)).xyz;
    return out;
}

@fragment
fn mesh_fragment_main(input: MeshVaryings, @builtin(front_facing) front_facing: bool) -> @location(0) vec4f {
    let raw_n = select(-input.normal, input.normal, front_facing);
    let n_len = length(raw_n);
    let n = select(vec3f(0.0, 1.0, 0.0), raw_n / max(n_len, 1e-6), n_len > 1e-6);
    let vert_col = select(input.color, vec4f(1.0, 1.0, 1.0, 1.0), obj.params.x > 0.5);
    let base_rgb = obj.color.rgb * vert_col.rgb;
    let out_alpha = obj.color.a * vert_col.a;
    if (obj.params.y > 0.5) {
        return vec4f(apply_fog_and_exposure(base_rgb, input.world_pos), out_alpha);
    }
    let hemi = 0.5 * clamp(n.y, -1.0, 1.0) + 0.5;
    var accum = mix(scene.ambient_ground.rgb, scene.ambient_sky.rgb, hemi);
    for (var i: u32 = 0u; i < 4u; i = i + 1u) {
        if (f32(i) < scene.counts.x) {
            let ldir = normalize(scene.dir_dir[i].xyz);
            accum += scene.dir_color[i].rgb * max(0.0, dot(n, ldir));
        }
    }
    for (var i: u32 = 0u; i < 4u; i = i + 1u) {
        if (f32(i) < scene.counts.y) {
            let to_light = scene.point_pos[i].xyz - input.world_pos;
            let dist = length(to_light);
            let max_dist = scene.point_pos[i].w;
            if (max_dist <= 0.0 || dist <= max_dist) {
                let ldir = to_light / max(dist, 1e-4);
                var atten = 1.0 / pow(max(dist, 0.1), max(0.0, scene.point_color[i].w));
                if (max_dist > 0.0) {
                    let ratio = dist / max_dist;
                    let win = max(0.0, 1.0 - ratio * ratio);
                    atten *= win * win;
                }
                if (scene.spot_dir[i].w > -1.5) {
                    let cos_theta = dot(-ldir, normalize(scene.spot_dir[i].xyz));
                    let cos_outer = scene.spot_dir[i].w;
                    let cos_inner = scene.spot_params[i].x;
                    atten *= smoothstep(cos_outer, max(cos_inner, cos_outer + 1e-4), cos_theta);
                }
                accum += scene.point_color[i].rgb * (max(0.0, dot(n, ldir)) * atten);
            }
        }
    }
    return vec4f(apply_fog_and_exposure(base_rgb * accum, input.world_pos), out_alpha);
}

struct LineVaryings {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
    @location(1) world_pos: vec3f,
}

@vertex
fn line_vertex_main(@location(0) position: vec3f, @location(1) color: vec4f) -> LineVaryings {
    var out: LineVaryings;
    out.position = obj.clip * vec4f(position, 1.0);
    out.world_pos = (obj.model * vec4f(position, 1.0)).xyz;
    let vert_col = select(color, vec4f(1.0, 1.0, 1.0, 1.0), obj.params.x > 0.5);
    out.color = vec4f(obj.color.rgb * vert_col.rgb, obj.color.a * vert_col.a);
    return out;
}

@fragment
fn line_fragment_main(input: LineVaryings) -> @location(0) vec4f {
    return vec4f(apply_fog_and_exposure(input.color.rgb, input.world_pos), input.color.a);
}

struct PointVaryings {
    @builtin(position) position: vec4f,
    @location(0) color: vec4f,
    @location(1) quad_uv: vec2f,
    @location(2) world_pos: vec3f,
}

@vertex
fn point_vertex_main(
    @location(0) quad_xy: vec2f,
    @location(1) inst_pos: vec3f,
    @location(2) inst_color: vec4f,
) -> PointVaryings {
    var out: PointVaryings;
    let world_center = (obj.model * vec4f(inst_pos, 1.0)).xyz;
    let size = max(0.001, obj.params.w);
    let world_pos = world_center + scene.camera_right.xyz * (quad_xy.x * size) +
        scene.camera_up.xyz * (quad_xy.y * size);
    out.position = scene.view_proj * vec4f(world_pos, 1.0);
    out.world_pos = world_pos;
    let vert_col = select(inst_color, vec4f(1.0, 1.0, 1.0, 1.0), obj.params.x > 0.5);
    out.color = vec4f(obj.color.rgb * vert_col.rgb, obj.color.a * vert_col.a);
    out.quad_uv = quad_xy * 2.0;
    return out;
}

@fragment
fn point_fragment_main(input: PointVaryings) -> @location(0) vec4f {
    let shape = obj.params.z;
    if (shape > 0.5 && shape < 1.5) {
        if (dot(input.quad_uv, input.quad_uv) > 1.0) { discard; }
    } else if (shape >= 1.5) {
        let d = abs(input.quad_uv);
        if (d.x + d.y > 1.0) { discard; }
    }
    return vec4f(apply_fog_and_exposure(input.color.rgb, input.world_pos), input.color.a);
}

@vertex
fn splat_vertex_main(
    @location(0) quad_xy: vec2f,
    @location(1) inst_pos: vec3f,
    @location(2) inst_radius: f32,
    @location(3) inst_color: vec4f,
) -> PointVaryings {
    var out: PointVaryings;
    let r = max(0.002, inst_radius);
    let world_pos = inst_pos + scene.camera_right.xyz * (quad_xy.x * 2.0 * r) +
        scene.camera_up.xyz * (quad_xy.y * 2.0 * r);
    out.position = scene.view_proj * vec4f(world_pos, 1.0);
    out.world_pos = world_pos;
    out.color = inst_color;
    out.quad_uv = quad_xy * 2.0;
    return out;
}

@fragment
fn splat_fragment_main(input: PointVaryings) -> @location(0) vec4f {
    let r2 = dot(input.quad_uv, input.quad_uv);
    if (r2 > 1.0) { discard; }
    let alpha = input.color.a * exp(-3.125 * r2);
    if (alpha < 0.005) { discard; }
    return vec4f(apply_fog_and_exposure(input.color.rgb, input.world_pos), alpha);
}
)wgsl";

constexpr char quad_shader[] = R"wgsl(
struct SceneLights {
    view_proj: mat4x4f,
    camera_right: vec4f,
    camera_up: vec4f,
    camera_eye: vec4f,
    ambient_sky: vec4f,
    ambient_ground: vec4f,
    counts: vec4f,
    dir_dir: array<vec4f, 4>,
    dir_color: array<vec4f, 4>,
    point_pos: array<vec4f, 4>,
    point_color: array<vec4f, 4>,
    spot_dir: array<vec4f, 4>,
    spot_params: array<vec4f, 4>,
    fog_color: vec4f,
    fog_params: vec4f,
}

struct ObjectData {
    clip: mat4x4f,
    model: mat4x4f,
    normal: mat3x3f,
    color: vec4f,
    params: vec4f,
}

@group(0) @binding(0) var<uniform> scene: SceneLights;
@group(1) @binding(0) var<uniform> obj: ObjectData;
@group(2) @binding(0) var quad_tex: texture_2d<f32>;
@group(2) @binding(1) var quad_sampler: sampler;

struct QuadVaryings {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
}

@vertex
fn quad_vertex_main(@location(0) position: vec3f, @location(1) uv: vec2f) -> QuadVaryings {
    var out: QuadVaryings;
    out.position = obj.clip * vec4f(position, 1.0);
    out.uv = uv;
    return out;
}

@fragment
fn quad_fragment_main(input: QuadVaryings) -> @location(0) vec4f {
    let sampled = textureSample(quad_tex, quad_sampler, input.uv);
    if (sampled.a < 0.01) { discard; }
    return vec4f(sampled.rgb * obj.color.rgb, sampled.a * obj.color.a);
}
)wgsl";

using Matrix3 = std::array<std::array<double, 3>, 3>;

Matrix3 linear_part(const Matrix4& matrix);
Matrix3 world_rotation(const EvaluatedView& view, std::string_view object, const StreamOverrides* streams);
Matrix3 cofactors(const Matrix3& m);

struct ModelDraw {
    ObjectUniforms uniforms{};
    bool mirrored = false;
};

ModelDraw build_object_uniforms(const std::array<float, 16>& view_projection, const Matrix4& model,
    const std::function<Matrix3()>& rotation, const std::array<float, 4>& color, float ignore_vertex_color,
    float unlit = 0.f, float point_shape = 0.f, float point_size = 0.05f);
Matrix4 scale_matrix(double sx, double sy, double sz);
Matrix4 translation_matrix(double tx, double ty, double tz);
std::optional<std::array<double, 2>> aabb_span(const Vec3& origin, const Vec3& direction, const Vec3& min_b,
    const Vec3& max_b);
wgpu::Buffer upload_buffer(const wgpu::Device& device, const wgpu::Queue& queue, wgpu::BufferUsage usage,
    const void* data, std::size_t size);
bool get_bool(const DocumentValue* val, bool fallback);
double get_real(const DocumentValue* val, double fallback);
int get_int(const DocumentValue* val, int fallback);
std::string_view get_string(const DocumentValue* val, std::string_view fallback);
Vec3 get_vec3(const DocumentValue* val, const Vec3& fallback);
const Blob* get_blob(const DocumentValue* val);
std::array<float, 4> clamp_color(const DocumentColor& color);
std::array<float, 4> get_color(const DocumentValue* val, const std::array<float, 4>& fallback);
bool is_light_type(std::string_view type);
bool is_non_drawable_type(std::string_view type);
std::array<float, 4> blend_selection_tint(const std::array<float, 4>& base, float weight = 0.6f);

} // namespace rmlui_visual::viewport_detail
