#include <rmlui_visual/test_scene_renderer.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>

#include "scene_geometry.hpp"
#include "viewport_math.hpp"

#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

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

Matrix3 linear_part(const Matrix4& matrix) {
    Matrix3 linear{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) linear[row][column] = matrix[column * 4 + row];
    return linear;
}

Matrix3 world_rotation(const EvaluatedView& view, std::string_view object, const StreamOverrides* streams) {
    const auto& document = view.document();
    Matrix4 turn = identity_matrix;
    for (auto at = object; !at.empty(); at = document.parent(at)) {
        const DocumentValue* value = nullptr;
        if (streams) {
            if (const auto obj_it = streams->find(at); obj_it != streams->end()) {
                if (const auto prop_it = obj_it->second.find(object_transform_property);
                        prop_it != obj_it->second.end()) {
                    value = &prop_it->second;
                }
            }
        }
        if (!value) value = view.get(at, object_transform_property);
        Transform rotation;
        if (const auto* transform = value ? std::get_if<Transform>(value) : nullptr)
            rotation.rotation_degrees = transform->rotation_degrees;
        turn = matrix_product(transform_matrix(rotation), turn);
    }
    return linear_part(turn);
}

Matrix3 cofactors(const Matrix3& m) {
    Matrix3 result{};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int r0 = (row + 1) % 3, r1 = (row + 2) % 3, c0 = (column + 1) % 3, c1 = (column + 2) % 3;
            result[row][column] = m[r0][c0] * m[r1][c1] - m[r0][c1] * m[r1][c0];
        }
    }
    return result;
}

struct ModelDraw {
    ObjectUniforms uniforms{};
    bool mirrored = false;
};

ModelDraw build_object_uniforms(const std::array<float, 16>& view_projection, const Matrix4& model,
        const std::function<Matrix3()>& rotation, const std::array<float, 4>& color, float ignore_vertex_color,
        float unlit = 0.f, float point_shape = 0.f, float point_size = 0.05f) {
    const auto linear = linear_part(model);
    const auto cofactor = cofactors(linear);
    const double determinant =
        linear[0][0] * cofactor[0][0] + linear[0][1] * cofactor[0][1] + linear[0][2] * cofactor[0][2];
    Matrix3 normal{};
    if (std::abs(determinant) >= singular_determinant) {
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column) normal[row][column] = cofactor[row][column] / determinant;
    } else {
        normal = rotation();
    }

    ModelDraw draw;
    draw.mirrored = determinant < 0;
    auto& u = draw.uniforms;
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            double sum = 0;
            for (int k = 0; k < 4; ++k) sum += view_projection[k * 4 + row] * model[column * 4 + k];
            u.clip[column * 4 + row] = static_cast<float>(sum);
            u.model[column * 4 + row] = static_cast<float>(model[column * 4 + row]);
        }
    }
    for (int column = 0; column < 3; ++column)
        for (int row = 0; row < 3; ++row) u.normal[column * 4 + row] = static_cast<float>(normal[row][column]);
    for (int channel = 0; channel < 4; ++channel) u.color[channel] = color[channel];
    u.params[0] = ignore_vertex_color;
    u.params[1] = unlit;
    u.params[2] = point_shape;
    u.params[3] = point_size;
    return draw;
}

Matrix4 scale_matrix(double sx, double sy, double sz) {
    return {
        sx, 0, 0, 0,
        0, sy, 0, 0,
        0, 0, sz, 0,
        0, 0, 0, 1
    };
}

Matrix4 translation_matrix(double tx, double ty, double tz) {
    return {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        tx, ty, tz, 1
    };
}

std::optional<std::array<double, 2>> aabb_span(const Vec3& origin, const Vec3& direction, const Vec3& min_b,
        const Vec3& max_b) {
    double enter = -std::numeric_limits<double>::infinity(), leave = std::numeric_limits<double>::infinity();
    const double orig[3] = {origin.x, origin.y, origin.z};
    const double dir[3] = {direction.x, direction.y, direction.z};
    const double lo[3] = {min_b.x, min_b.y, min_b.z};
    const double hi[3] = {max_b.x, max_b.y, max_b.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (dir[axis] == 0.0) {
            if (orig[axis] < lo[axis] || orig[axis] > hi[axis]) return {};
            continue;
        }
        double near_side = (lo[axis] - orig[axis]) / dir[axis];
        double far_side = (hi[axis] - orig[axis]) / dir[axis];
        if (near_side > far_side) std::swap(near_side, far_side);
        enter = std::max(enter, near_side);
        leave = std::min(leave, far_side);
    }
    if (!(enter <= leave)) return {};
    return std::array<double, 2>{enter, leave};
}

wgpu::Buffer upload_buffer(const wgpu::Device& device, const wgpu::Queue& queue, wgpu::BufferUsage usage,
        const void* data, std::size_t size) {
    const std::size_t padded = std::max<std::size_t>(4, (size + 3) & ~std::size_t(3));
    wgpu::BufferDescriptor descriptor;
    descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
    descriptor.size = padded;
    auto buffer = device.CreateBuffer(&descriptor);
    if (data && size > 0) queue.WriteBuffer(buffer, 0, data, size);
    return buffer;
}

bool get_bool(const DocumentValue* val, bool fallback) {
    if (const auto* b = val ? std::get_if<bool>(val) : nullptr) return *b;
    return fallback;
}

double get_real(const DocumentValue* val, double fallback) {
    if (!val) return fallback;
    if (const auto* d = std::get_if<double>(val)) return std::isfinite(*d) ? *d : fallback;
    if (const auto* i = std::get_if<std::int64_t>(val)) return static_cast<double>(*i);
    return fallback;
}

int get_int(const DocumentValue* val, int fallback) {
    if (!val) return fallback;
    if (const auto* i = std::get_if<std::int64_t>(val)) return static_cast<int>(*i);
    if (const auto* d = std::get_if<double>(val)) return std::isfinite(*d) ? static_cast<int>(std::llround(*d)) : fallback;
    return fallback;
}

std::string_view get_string(const DocumentValue* val, std::string_view fallback) {
    if (const auto* s = val ? std::get_if<std::string>(val) : nullptr) return *s;
    return fallback;
}

Vec3 get_vec3(const DocumentValue* val, const Vec3& fallback) {
    if (const auto* v = val ? std::get_if<Vec3>(val) : nullptr) return *v;
    return fallback;
}

const Blob* get_blob(const DocumentValue* val) {
    return val ? std::get_if<Blob>(val) : nullptr;
}

std::array<float, 4> clamp_color(const DocumentColor& color) {
    const auto channel = [](double level) { return static_cast<float>(level > 0 ? std::min(level, 1.0) : 0.0); };
    return {channel(color.r), channel(color.g), channel(color.b), channel(color.a)};
}

std::array<float, 4> get_color(const DocumentValue* val, const std::array<float, 4>& fallback) {
    if (const auto* color = val ? std::get_if<DocumentColor>(val) : nullptr) return clamp_color(*color);
    return fallback;
}

bool is_light_type(std::string_view type) {
    return type == light_directional_type || type == light_ambient_type || type == light_hemisphere_type ||
        type == light_point_type || type == light_spot_type;
}

bool is_non_drawable_type(std::string_view type) {
    if (type == group_object_type || type == scene_camera_type || is_light_type(type)) return true;
    const auto* schema = find_scene_type_schema(type);
    return schema && !schema->spatial;
}

std::array<float, 4> blend_selection_tint(const std::array<float, 4>& base, float weight = 0.6f) {
    return {
        base[0] * (1.f - weight) + selected_color[0] * weight,
        base[1] * (1.f - weight) + selected_color[1] * weight,
        base[2] * (1.f - weight) + selected_color[2] * weight,
        base[3]
    };
}

struct GpuMesh {
    wgpu::Buffer vertices;
    wgpu::Buffer indices;
    std::uint32_t index_count = 0;
    wgpu::Buffer wireframe_vertices;
    std::uint32_t wireframe_count = 0;
    Aabb bounds;
};

struct GpuLineSet {
    wgpu::Buffer vertices;
    std::uint32_t vertex_count = 0;
    Aabb bounds;
};

struct GpuPointSet {
    wgpu::Buffer instances;
    std::uint32_t instance_count = 0;
    bool has_colors = false;
    Aabb bounds;
};

struct GpuGlbAsset {
    struct Part {
        Matrix4 node_matrix;
        std::array<float, 4> base_color;
        GpuMesh mesh;
    };
    std::vector<Part> parts;
    Aabb bounds;
};

struct GpuSplatSet {
    std::vector<SplatInstance> cpu_splats;
    Aabb bounds;
};

struct GpuTextureQuad {
    wgpu::Texture texture;
    wgpu::BindGroup bind_group;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct Pipelines {
    wgpu::RenderPipeline mesh_ccw;
    wgpu::RenderPipeline mesh_cw;
    wgpu::RenderPipeline mesh_double_opaque;
    wgpu::RenderPipeline mesh_double_alpha;
    wgpu::RenderPipeline line;
    wgpu::RenderPipeline point;
    wgpu::RenderPipeline splat;
    wgpu::RenderPipeline quad_depth;
    wgpu::RenderPipeline quad_nodepth;
};

Pipelines create_pipelines(const wgpu::Device& device, const wgpu::BindGroupLayout& scene_layout,
        const wgpu::BindGroupLayout& object_layout, const wgpu::BindGroupLayout& texture_layout) {
    wgpu::ShaderSourceWGSL scene_src;
    scene_src.code = scene_object_shader;
    wgpu::ShaderModuleDescriptor scene_mod_desc;
    scene_mod_desc.nextInChain = &scene_src;
    const auto scene_mod = device.CreateShaderModule(&scene_mod_desc);

    wgpu::ShaderSourceWGSL quad_src;
    quad_src.code = quad_shader;
    wgpu::ShaderModuleDescriptor quad_mod_desc;
    quad_mod_desc.nextInChain = &quad_src;
    const auto quad_mod = device.CreateShaderModule(&quad_mod_desc);

    wgpu::BindGroupLayout layouts2[2] = {scene_layout, object_layout};
    wgpu::PipelineLayoutDescriptor layout2_desc;
    layout2_desc.bindGroupLayoutCount = 2;
    layout2_desc.bindGroupLayouts = layouts2;
    const auto layout2 = device.CreatePipelineLayout(&layout2_desc);

    wgpu::BindGroupLayout layouts3[3] = {scene_layout, object_layout, texture_layout};
    wgpu::PipelineLayoutDescriptor layout3_desc;
    layout3_desc.bindGroupLayoutCount = 3;
    layout3_desc.bindGroupLayouts = layouts3;
    const auto layout3 = device.CreatePipelineLayout(&layout3_desc);

    wgpu::BlendState alpha_blend;
    alpha_blend.color.operation = wgpu::BlendOperation::Add;
    alpha_blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
    alpha_blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
    alpha_blend.alpha.operation = wgpu::BlendOperation::Add;
    alpha_blend.alpha.srcFactor = wgpu::BlendFactor::One;
    alpha_blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;

    wgpu::ColorTargetState target_opaque;
    target_opaque.format = wgpu::TextureFormat::RGBA8Unorm;

    wgpu::ColorTargetState target_alpha;
    target_alpha.format = wgpu::TextureFormat::RGBA8Unorm;
    target_alpha.blend = &alpha_blend;

    wgpu::DepthStencilState depth_write;
    depth_write.format = wgpu::TextureFormat::Depth24Plus;
    depth_write.depthWriteEnabled = wgpu::OptionalBool::True;
    depth_write.depthCompare = wgpu::CompareFunction::Less;

    wgpu::DepthStencilState depth_read_only;
    depth_read_only.format = wgpu::TextureFormat::Depth24Plus;
    depth_read_only.depthWriteEnabled = wgpu::OptionalBool::False;
    depth_read_only.depthCompare = wgpu::CompareFunction::Less;

    wgpu::DepthStencilState depth_always;
    depth_always.format = wgpu::TextureFormat::Depth24Plus;
    depth_always.depthWriteEnabled = wgpu::OptionalBool::False;
    depth_always.depthCompare = wgpu::CompareFunction::Always;

    Pipelines out;

    // 1. Mesh pipelines
    {
        wgpu::VertexAttribute attrs[3];
        attrs[0].format = wgpu::VertexFormat::Float32x3;
        attrs[0].offset = offsetof(MeshVertex, position);
        attrs[0].shaderLocation = 0;
        attrs[1].format = wgpu::VertexFormat::Float32x3;
        attrs[1].offset = offsetof(MeshVertex, normal);
        attrs[1].shaderLocation = 1;
        attrs[2].format = wgpu::VertexFormat::Float32x4;
        attrs[2].offset = offsetof(MeshVertex, color);
        attrs[2].shaderLocation = 2;
        wgpu::VertexBufferLayout vlayout;
        vlayout.stepMode = wgpu::VertexStepMode::Vertex;
        vlayout.arrayStride = sizeof(MeshVertex);
        vlayout.attributeCount = 3;
        vlayout.attributes = attrs;

        wgpu::FragmentState frag;
        frag.module = scene_mod;
        frag.entryPoint = "mesh_fragment_main";
        frag.targetCount = 1;
        frag.targets = &target_opaque;

        wgpu::RenderPipelineDescriptor desc;
        desc.layout = layout2;
        desc.vertex.module = scene_mod;
        desc.vertex.entryPoint = "mesh_vertex_main";
        desc.vertex.bufferCount = 1;
        desc.vertex.buffers = &vlayout;
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        desc.primitive.cullMode = wgpu::CullMode::Back;
        desc.depthStencil = &depth_write;
        desc.fragment = &frag;

        desc.label = "SceneRenderer mesh CCW";
        desc.primitive.frontFace = wgpu::FrontFace::CCW;
        out.mesh_ccw = device.CreateRenderPipeline(&desc);

        desc.label = "SceneRenderer mesh CW";
        desc.primitive.frontFace = wgpu::FrontFace::CW;
        out.mesh_cw = device.CreateRenderPipeline(&desc);

        desc.label = "SceneRenderer mesh double opaque";
        desc.primitive.cullMode = wgpu::CullMode::None;
        desc.primitive.frontFace = wgpu::FrontFace::CCW;
        out.mesh_double_opaque = device.CreateRenderPipeline(&desc);

        desc.label = "SceneRenderer mesh double alpha";
        frag.targets = &target_alpha;
        desc.depthStencil = &depth_read_only;
        out.mesh_double_alpha = device.CreateRenderPipeline(&desc);
    }

    // 2. Line pipeline
    {
        wgpu::VertexAttribute attrs[2];
        attrs[0].format = wgpu::VertexFormat::Float32x3;
        attrs[0].offset = offsetof(LineVertex, position);
        attrs[0].shaderLocation = 0;
        attrs[1].format = wgpu::VertexFormat::Float32x4;
        attrs[1].offset = offsetof(LineVertex, color);
        attrs[1].shaderLocation = 1;
        wgpu::VertexBufferLayout vlayout;
        vlayout.stepMode = wgpu::VertexStepMode::Vertex;
        vlayout.arrayStride = sizeof(LineVertex);
        vlayout.attributeCount = 2;
        vlayout.attributes = attrs;

        wgpu::FragmentState frag;
        frag.module = scene_mod;
        frag.entryPoint = "line_fragment_main";
        frag.targetCount = 1;
        frag.targets = &target_opaque;

        wgpu::RenderPipelineDescriptor desc;
        desc.label = "SceneRenderer lines";
        desc.layout = layout2;
        desc.vertex.module = scene_mod;
        desc.vertex.entryPoint = "line_vertex_main";
        desc.vertex.bufferCount = 1;
        desc.vertex.buffers = &vlayout;
        desc.primitive.topology = wgpu::PrimitiveTopology::LineList;
        desc.primitive.cullMode = wgpu::CullMode::None;
        desc.depthStencil = &depth_write;
        desc.fragment = &frag;
        out.line = device.CreateRenderPipeline(&desc);
    }

    // 3. Point cloud instanced billboard pipeline
    {
        wgpu::VertexAttribute quad_attr;
        quad_attr.format = wgpu::VertexFormat::Float32x2;
        quad_attr.offset = 0;
        quad_attr.shaderLocation = 0;

        wgpu::VertexAttribute inst_attrs[2];
        inst_attrs[0].format = wgpu::VertexFormat::Float32x3;
        inst_attrs[0].offset = offsetof(PointInstance, position);
        inst_attrs[0].shaderLocation = 1;
        inst_attrs[1].format = wgpu::VertexFormat::Float32x4;
        inst_attrs[1].offset = offsetof(PointInstance, color);
        inst_attrs[1].shaderLocation = 2;

        wgpu::VertexBufferLayout buffers[2];
        buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
        buffers[0].arrayStride = sizeof(float) * 2;
        buffers[0].attributeCount = 1;
        buffers[0].attributes = &quad_attr;
        buffers[1].stepMode = wgpu::VertexStepMode::Instance;
        buffers[1].arrayStride = sizeof(PointInstance);
        buffers[1].attributeCount = 2;
        buffers[1].attributes = inst_attrs;

        wgpu::FragmentState frag;
        frag.module = scene_mod;
        frag.entryPoint = "point_fragment_main";
        frag.targetCount = 1;
        frag.targets = &target_opaque;

        wgpu::RenderPipelineDescriptor desc;
        desc.label = "SceneRenderer points";
        desc.layout = layout2;
        desc.vertex.module = scene_mod;
        desc.vertex.entryPoint = "point_vertex_main";
        desc.vertex.bufferCount = 2;
        desc.vertex.buffers = buffers;
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        desc.primitive.cullMode = wgpu::CullMode::None;
        desc.depthStencil = &depth_write;
        desc.fragment = &frag;
        out.point = device.CreateRenderPipeline(&desc);
    }

    // 4. Gaussian splats instanced alpha billboard pipeline
    {
        wgpu::VertexAttribute quad_attr;
        quad_attr.format = wgpu::VertexFormat::Float32x2;
        quad_attr.offset = 0;
        quad_attr.shaderLocation = 0;

        wgpu::VertexAttribute inst_attrs[3];
        inst_attrs[0].format = wgpu::VertexFormat::Float32x3;
        inst_attrs[0].offset = offsetof(SplatInstance, position);
        inst_attrs[0].shaderLocation = 1;
        inst_attrs[1].format = wgpu::VertexFormat::Float32;
        inst_attrs[1].offset = offsetof(SplatInstance, radius);
        inst_attrs[1].shaderLocation = 2;
        inst_attrs[2].format = wgpu::VertexFormat::Float32x4;
        inst_attrs[2].offset = offsetof(SplatInstance, color);
        inst_attrs[2].shaderLocation = 3;

        wgpu::VertexBufferLayout buffers[2];
        buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
        buffers[0].arrayStride = sizeof(float) * 2;
        buffers[0].attributeCount = 1;
        buffers[0].attributes = &quad_attr;
        buffers[1].stepMode = wgpu::VertexStepMode::Instance;
        buffers[1].arrayStride = sizeof(SplatInstance);
        buffers[1].attributeCount = 3;
        buffers[1].attributes = inst_attrs;

        wgpu::FragmentState frag;
        frag.module = scene_mod;
        frag.entryPoint = "splat_fragment_main";
        frag.targetCount = 1;
        frag.targets = &target_alpha;

        wgpu::RenderPipelineDescriptor desc;
        desc.label = "SceneRenderer gaussian splats";
        desc.layout = layout2;
        desc.vertex.module = scene_mod;
        desc.vertex.entryPoint = "splat_vertex_main";
        desc.vertex.bufferCount = 2;
        desc.vertex.buffers = buffers;
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        desc.primitive.cullMode = wgpu::CullMode::None;
        desc.depthStencil = &depth_read_only;
        desc.fragment = &frag;
        out.splat = device.CreateRenderPipeline(&desc);
    }

    // 5. Textured quad pipelines (image + label)
    {
        wgpu::VertexAttribute attrs[2];
        attrs[0].format = wgpu::VertexFormat::Float32x3;
        attrs[0].offset = offsetof(QuadVertex, position);
        attrs[0].shaderLocation = 0;
        attrs[1].format = wgpu::VertexFormat::Float32x2;
        attrs[1].offset = offsetof(QuadVertex, uv);
        attrs[1].shaderLocation = 1;
        wgpu::VertexBufferLayout vlayout;
        vlayout.stepMode = wgpu::VertexStepMode::Vertex;
        vlayout.arrayStride = sizeof(QuadVertex);
        vlayout.attributeCount = 2;
        vlayout.attributes = attrs;

        wgpu::FragmentState frag;
        frag.module = quad_mod;
        frag.entryPoint = "quad_fragment_main";
        frag.targetCount = 1;
        frag.targets = &target_alpha;

        wgpu::RenderPipelineDescriptor desc;
        desc.layout = layout3;
        desc.vertex.module = quad_mod;
        desc.vertex.entryPoint = "quad_vertex_main";
        desc.vertex.bufferCount = 1;
        desc.vertex.buffers = &vlayout;
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        desc.primitive.cullMode = wgpu::CullMode::None;
        desc.fragment = &frag;

        desc.label = "SceneRenderer quad depth";
        desc.depthStencil = &depth_write;
        out.quad_depth = device.CreateRenderPipeline(&desc);

        desc.label = "SceneRenderer quad nodepth";
        desc.depthStencil = &depth_always;
        out.quad_nodepth = device.CreateRenderPipeline(&desc);
    }

    return out;
}

} // namespace

struct TestSceneRenderer::Impl {
    struct Drawn {
        std::string id;
        Matrix4 world;
        Aabb bounds;
    };

    struct MeshDrawCmd {
        const GpuMesh* mesh = nullptr;
        std::uint32_t uniform_offset = 0;
        bool mirrored = false;
        bool double_sided = false;
        bool alpha = false;
        double depth_sq = 0;
    };

    struct LineDrawCmd {
        wgpu::Buffer vertices;
        std::uint32_t vertex_count = 0;
        std::uint32_t uniform_offset = 0;
    };

    struct PointDrawCmd {
        const GpuPointSet* points = nullptr;
        std::uint32_t uniform_offset = 0;
    };

    struct QuadDrawCmd {
        wgpu::BindGroup texture_group;
        std::uint32_t uniform_offset = 0;
        bool depth_test = true;
    };

    wgpu::Device device;
    wgpu::Queue queue;
    const EvaluatedView* view;
    std::unique_ptr<WorldMatrices> worlds;
    const Selection& selection;
    const StreamOverrides* stream_overrides = nullptr;
    std::uint64_t stream_revision = 0;

    std::vector<Drawn> drawn;
    const EvaluatedView* drawn_view = nullptr;
    std::uint64_t drawn_document = 0;
    std::uint64_t drawn_stream_revision = 0;
    bool drawn_valid = false;
    std::array<double, 4> clear_color;
    std::array<double, 4> active_clear_color;

    wgpu::BindGroupLayout scene_layout;
    wgpu::BindGroupLayout object_layout;
    wgpu::BindGroupLayout texture_layout;
    wgpu::Sampler linear_sampler;
    Pipelines pipelines;

    wgpu::Buffer scene_uniform_buffer;
    wgpu::BindGroup scene_group;
    wgpu::Buffer object_uniform_buffer;
    wgpu::BindGroup object_group;
    std::size_t object_uniform_slots = 0;

    GpuMesh unit_cube_gpu;
    wgpu::Buffer billboard_quad_buffer;
    wgpu::Buffer textured_quad_buffer;

    mutable std::unordered_map<std::string, GpuMesh> mesh_cache;
    mutable std::unordered_map<std::string, GpuLineSet> line_cache;
    mutable std::unordered_map<std::string, GpuPointSet> point_cache;
    mutable std::unordered_map<std::string, GpuSplatSet> splat_cache;
    mutable std::unordered_map<std::string, GpuGlbAsset> glb_cache;
    std::unordered_map<std::string, GpuTextureQuad> texture_cache;

    std::vector<ObjectUniforms> uniforms;
    std::vector<MeshDrawCmd> opaque_meshes;
    std::vector<MeshDrawCmd> alpha_meshes;
    std::vector<LineDrawCmd> line_draws;
    std::vector<PointDrawCmd> point_draws;
    std::vector<QuadDrawCmd> depth_quads;
    std::vector<QuadDrawCmd> overlay_quads;
    std::vector<SplatInstance> sorted_splats;
    wgpu::Buffer splat_instance_buffer;
    std::size_t splat_instance_capacity = 0;

    struct DepthBuffer {
        wgpu::Texture texture;
        wgpu::TextureView view;
    };
    std::vector<DepthBuffer> depths;
    std::uint64_t frames = 0;

    Impl(GpuDevice& gpu, const EvaluatedView& scene, const Selection& selected, const std::array<double, 4>& clear)
        : device(gpu.device()), queue(gpu.queue()), view(&scene), worlds(std::make_unique<WorldMatrices>(scene)),
        selection(selected), clear_color(clear), active_clear_color(clear) {
        {
            wgpu::BindGroupLayoutEntry entry;
            entry.binding = 0;
            entry.visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
            entry.buffer.type = wgpu::BufferBindingType::Uniform;
            entry.buffer.hasDynamicOffset = false;
            entry.buffer.minBindingSize = scene_uniform_binding_size;
            wgpu::BindGroupLayoutDescriptor desc;
            desc.entryCount = 1;
            desc.entries = &entry;
            scene_layout = device.CreateBindGroupLayout(&desc);
        }
        {
            wgpu::BindGroupLayoutEntry entry;
            entry.binding = 0;
            entry.visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
            entry.buffer.type = wgpu::BufferBindingType::Uniform;
            entry.buffer.hasDynamicOffset = true;
            entry.buffer.minBindingSize = object_uniform_binding_size;
            wgpu::BindGroupLayoutDescriptor desc;
            desc.entryCount = 1;
            desc.entries = &entry;
            object_layout = device.CreateBindGroupLayout(&desc);
        }
        {
            wgpu::BindGroupLayoutEntry entries[2];
            entries[0].binding = 0;
            entries[0].visibility = wgpu::ShaderStage::Fragment;
            entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
            entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
            entries[1].binding = 1;
            entries[1].visibility = wgpu::ShaderStage::Fragment;
            entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
            wgpu::BindGroupLayoutDescriptor desc;
            desc.entryCount = 2;
            desc.entries = entries;
            texture_layout = device.CreateBindGroupLayout(&desc);
        }

        wgpu::SamplerDescriptor sampler_desc;
        sampler_desc.addressModeU = wgpu::AddressMode::ClampToEdge;
        sampler_desc.addressModeV = wgpu::AddressMode::ClampToEdge;
        sampler_desc.magFilter = wgpu::FilterMode::Linear;
        sampler_desc.minFilter = wgpu::FilterMode::Linear;
        linear_sampler = device.CreateSampler(&sampler_desc);

        pipelines = create_pipelines(device, scene_layout, object_layout, texture_layout);

        scene_uniform_buffer = upload_buffer(device, queue, wgpu::BufferUsage::Uniform, nullptr,
            scene_uniform_binding_size);
        {
            wgpu::BindGroupEntry entry;
            entry.binding = 0;
            entry.buffer = scene_uniform_buffer;
            entry.size = scene_uniform_binding_size;
            wgpu::BindGroupDescriptor desc;
            desc.layout = scene_layout;
            desc.entryCount = 1;
            desc.entries = &entry;
            scene_group = device.CreateBindGroup(&desc);
        }

        create_object_uniform_buffer(initial_uniform_slots);

        const float billboard_verts[] = {
            -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f,
            -0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f
        };
        billboard_quad_buffer = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, billboard_verts,
            sizeof(billboard_verts));

        const QuadVertex textured_verts[] = {
            {{-0.5f, -0.5f, 0.f}, {0.f, 1.f}},
            {{ 0.5f, -0.5f, 0.f}, {1.f, 1.f}},
            {{ 0.5f,  0.5f, 0.f}, {1.f, 0.f}},
            {{-0.5f, -0.5f, 0.f}, {0.f, 1.f}},
            {{ 0.5f,  0.5f, 0.f}, {1.f, 0.f}},
            {{-0.5f,  0.5f, 0.f}, {0.f, 0.f}},
        };
        textured_quad_buffer = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, textured_verts,
            sizeof(textured_verts));

        unit_cube_gpu = upload_cpu_mesh(build_unit_cube_mesh(), false);
    }

    ~Impl() { clear_texture_cache(); }

    void clear_texture_cache() {
        for (auto& [key, tex] : texture_cache) {
            if (tex.texture) tex.texture.Destroy();
        }
        texture_cache.clear();
    }

    void create_object_uniform_buffer(std::size_t slots) {
        wgpu::BufferDescriptor desc;
        desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        desc.size = slots * sizeof(ObjectUniforms);
        object_uniform_buffer = device.CreateBuffer(&desc);
        object_uniform_slots = slots;

        wgpu::BindGroupEntry entry;
        entry.binding = 0;
        entry.buffer = object_uniform_buffer;
        entry.size = object_uniform_binding_size;
        wgpu::BindGroupDescriptor group;
        group.layout = object_layout;
        group.entryCount = 1;
        group.entries = &entry;
        object_group = device.CreateBindGroup(&group);
    }

    GpuMesh upload_cpu_mesh(const CpuMesh& cpu, bool with_wireframe) const {
        GpuMesh gpu;
        gpu.bounds = cpu.bounds;
        if (cpu.vertices.empty() || cpu.indices.empty()) return gpu;
        gpu.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, cpu.vertices.data(),
            cpu.vertices.size() * sizeof(MeshVertex));
        gpu.indices = upload_buffer(device, queue, wgpu::BufferUsage::Index, cpu.indices.data(),
            cpu.indices.size() * sizeof(std::uint32_t));
        gpu.index_count = static_cast<std::uint32_t>(cpu.indices.size());
        if (with_wireframe) {
            const auto wire = build_wireframe_lines(cpu);
            if (!wire.empty()) {
                gpu.wireframe_vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, wire.data(),
                    wire.size() * sizeof(LineVertex));
                gpu.wireframe_count = static_cast<std::uint32_t>(wire.size());
            }
        }
        return gpu;
    }

    GpuLineSet upload_cpu_lines(const std::vector<LineVertex>& lines, const Aabb& bounds) const {
        GpuLineSet gpu;
        gpu.bounds = bounds;
        if (lines.empty()) return gpu;
        gpu.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, lines.data(),
            lines.size() * sizeof(LineVertex));
        gpu.vertex_count = static_cast<std::uint32_t>(lines.size());
        return gpu;
    }

    const GpuTextureQuad* get_or_upload_image(std::string_view key, const std::function<DecodedImage()>& decode) {
        if (texture_cache.size() >= max_gpu_cache_entries) clear_texture_cache();
        const auto found = texture_cache.find(std::string(key));
        if (found != texture_cache.end()) return &found->second;

        const DecodedImage img = decode();
        if (img.width == 0 || img.height == 0 || img.rgba.empty()) return nullptr;

        wgpu::TextureDescriptor tex_desc;
        tex_desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
        tex_desc.size = {img.width, img.height, 1};
        tex_desc.format = wgpu::TextureFormat::RGBA8Unorm;
        auto texture = device.CreateTexture(&tex_desc);

        wgpu::TexelCopyTextureInfo dst;
        dst.texture = texture;
        wgpu::TexelCopyBufferLayout layout_info;
        layout_info.bytesPerRow = img.width * 4;
        layout_info.rowsPerImage = img.height;
        queue.WriteTexture(&dst, img.rgba.data(), img.rgba.size(), &layout_info, &tex_desc.size);

        wgpu::BindGroupEntry entries[2];
        entries[0].binding = 0;
        entries[0].textureView = texture.CreateView();
        entries[1].binding = 1;
        entries[1].sampler = linear_sampler;
        wgpu::BindGroupDescriptor group_desc;
        group_desc.layout = texture_layout;
        group_desc.entryCount = 2;
        group_desc.entries = entries;

        GpuTextureQuad quad;
        quad.texture = texture;
        quad.bind_group = device.CreateBindGroup(&group_desc);
        quad.width = img.width;
        quad.height = img.height;
        const auto [it, _] = texture_cache.emplace(std::string(key), std::move(quad));
        return &it->second;
    }

    const DocumentValue* effective_get(std::string_view object, std::string_view property) const {
        if (stream_overrides) {
            if (const auto obj_it = stream_overrides->find(object); obj_it != stream_overrides->end()) {
                if (const auto prop_it = obj_it->second.find(property); prop_it != obj_it->second.end()) {
                    return &prop_it->second;
                }
            }
        }
        return view->get(object, property);
    }

    bool has_stream_transforms() const {
        return stream_overrides && !stream_overrides->empty();
    }

    const wgpu::TextureView& depth_for(int width, int height) {
        const auto w = static_cast<std::uint32_t>(width), h = static_cast<std::uint32_t>(height);
        auto found = std::find_if(depths.begin(), depths.end(),
            [&](const DepthBuffer& depth) { return depth.texture.GetWidth() == w && depth.texture.GetHeight() == h; });
        if (found == depths.end()) {
            if (depths.size() == kept_depth_buffers) {
                depths.back().texture.Destroy();
                depths.pop_back();
            }
            wgpu::TextureDescriptor descriptor;
            descriptor.usage = wgpu::TextureUsage::RenderAttachment;
            descriptor.size = {w, h, 1};
            descriptor.format = wgpu::TextureFormat::Depth24Plus;
            DepthBuffer depth;
            depth.texture = device.CreateTexture(&descriptor);
            depth.view = depth.texture.CreateView();
            depths.insert(depths.begin(), std::move(depth));
        } else {
            std::rotate(depths.begin(), found, std::next(found));
        }
        return depths.front().view;
    }

    std::uint32_t push_uniforms(const ObjectUniforms& u) {
        const std::uint32_t offset = static_cast<std::uint32_t>(uniforms.size() * sizeof(ObjectUniforms));
        uniforms.push_back(u);
        return offset;
    }

    const GpuMesh* get_primitive_mesh(std::string_view type, bool flat_shading, bool wireframe) const {
        const std::string key = std::string(type) + ":" + (flat_shading ? "1" : "0") + ":" +
            (wireframe ? "1" : "0");
        if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
        const auto it = mesh_cache.find(key);
        if (it != mesh_cache.end()) return &it->second;
        CpuMesh cpu;
        if (type == cube_object_type || type == box_object_type) cpu = build_unit_cube_mesh();
        else return nullptr;
        auto [inserted, _] = mesh_cache.emplace(key, upload_cpu_mesh(cpu, wireframe));
        return &inserted->second;
    }

    const GpuMesh* get_icosphere_mesh(int subdivisions, bool flat_shading, bool wireframe) const {
        const int clamped = std::max(0, std::min(5, subdivisions));
        const std::string key = "ico:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
            (wireframe ? "1" : "0");
        if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
        if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
        auto [inserted, _] = mesh_cache.emplace(key,
            upload_cpu_mesh(build_icosphere_mesh(clamped, flat_shading), wireframe));
        return &inserted->second;
    }

    const GpuMesh* get_cylinder_mesh(int radial_segments, bool flat_shading, bool wireframe) const {
        const int clamped = std::max(3, std::min(128, radial_segments));
        const std::string key = "cyl:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
            (wireframe ? "1" : "0");
        if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
        if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
        auto [inserted, _] = mesh_cache.emplace(key,
            upload_cpu_mesh(build_cylinder_mesh(clamped, flat_shading), wireframe));
        return &inserted->second;
    }

    const GpuMesh* get_user_mesh(std::string_view id, bool flat_shading, bool wireframe) const {
        const auto* v_blob = get_blob(effective_get(id, "vertices"));
        const auto* f_blob = get_blob(effective_get(id, "faces"));
        if (!v_blob || !f_blob) return nullptr;
        const auto* n_blob = get_blob(effective_get(id, "normals"));
        const auto* c_blob = get_blob(effective_get(id, "colors"));
        const std::string key = "mesh:" + v_blob->hash + ":" + f_blob->hash + ":" +
            (n_blob ? n_blob->hash : "") + ":" + (c_blob ? c_blob->hash : "") + ":" +
            (flat_shading ? "1" : "0") + ":" + (wireframe ? "1" : "0");
        if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
        if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
        const CpuMesh cpu = build_user_mesh(*v_blob, *f_blob, n_blob, c_blob, flat_shading);
        auto [inserted, _] = mesh_cache.emplace(key, upload_cpu_mesh(cpu, wireframe));
        return &inserted->second;
    }

    const GpuGlbAsset* get_glb_asset(std::string_view id) const {
        const auto* data_blob = get_blob(effective_get(id, "data"));
        if (!data_blob) return nullptr;
        const std::string key = "glb:" + data_blob->hash;
        if (glb_cache.size() >= max_gpu_cache_entries) glb_cache.clear();
        if (const auto it = glb_cache.find(key); it != glb_cache.end()) return &it->second;
        Aabb bounds;
        const auto cpu_parts = parse_glb_v2(*data_blob, bounds);
        GpuGlbAsset asset;
        asset.bounds = bounds;
        asset.parts.reserve(cpu_parts.size());
        for (const auto& part : cpu_parts) {
            asset.parts.push_back({part.node_matrix, part.base_color, upload_cpu_mesh(part.mesh, false)});
        }
        auto [inserted, _] = glb_cache.emplace(key, std::move(asset));
        return &inserted->second;
    }

    const GpuPointSet* get_point_cloud(std::string_view id) const {
        const auto* p_blob = get_blob(effective_get(id, "points"));
        if (!p_blob) return nullptr;
        const auto* c_blob = get_blob(effective_get(id, "colors"));
        const std::string key = "pc:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
        if (point_cache.size() >= max_gpu_cache_entries) point_cache.clear();
        if (const auto it = point_cache.find(key); it != point_cache.end()) return &it->second;
        Aabb bounds;
        const auto instances = build_point_cloud_instances(*p_blob, c_blob, {1.f, 1.f, 1.f, 1.f}, bounds);
        GpuPointSet gpu;
        gpu.bounds = bounds;
        gpu.has_colors = c_blob && !c_blob->empty();
        if (!instances.empty()) {
            gpu.instances = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, instances.data(),
                instances.size() * sizeof(PointInstance));
            gpu.instance_count = static_cast<std::uint32_t>(instances.size());
        }
        auto [inserted, _] = point_cache.emplace(key, std::move(gpu));
        return &inserted->second;
    }

    const GpuSplatSet* get_gaussian_splats(std::string_view id) const {
        const auto* centers = get_blob(effective_get(id, "centers"));
        const auto* rgbs = get_blob(effective_get(id, "rgbs"));
        const auto* opacities = get_blob(effective_get(id, "opacities"));
        const auto* covariances = get_blob(effective_get(id, "covariances"));
        if (!centers || !rgbs || !opacities || !covariances) return nullptr;
        const std::string key = "splats:" + centers->hash + ":" + rgbs->hash + ":" + opacities->hash + ":" +
            covariances->hash;
        if (splat_cache.size() >= max_gpu_cache_entries) splat_cache.clear();
        if (const auto it = splat_cache.find(key); it != splat_cache.end()) return &it->second;
        GpuSplatSet gpu;
        gpu.cpu_splats = extract_gaussian_splats(*centers, *rgbs, *opacities, *covariances, gpu.bounds);
        auto [inserted, _] = splat_cache.emplace(key, std::move(gpu));
        return &inserted->second;
    }

    const GpuLineSet* get_lines_for_object(std::string_view id, std::string_view type) const {
        if (type == line_segments_object_type) {
            const auto* p_blob = get_blob(effective_get(id, "points"));
            if (!p_blob) return nullptr;
            const auto* c_blob = get_blob(effective_get(id, "colors"));
            const std::string key = "ls:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds;
            const auto lines = build_line_segments(*p_blob, c_blob, {1.f, 1.f, 1.f, 1.f}, bounds);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        if (type == spline_catmull_rom_type) {
            const auto* p_blob = get_blob(effective_get(id, "points"));
            if (!p_blob) return nullptr;
            const auto curve_type = get_string(effective_get(id, "curve_type"), "centripetal");
            const double tension = get_real(effective_get(id, "tension"), 0.5);
            const bool closed = get_bool(effective_get(id, "closed"), false);
            const int segments = get_int(effective_get(id, "segments"), 64);
            const std::string key = "cr:" + p_blob->hash + ":" + std::string(curve_type) + ":" +
                std::to_string(tension) + ":" + (closed ? "1" : "0") + ":" + std::to_string(segments);
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds;
            const auto lines = build_catmull_rom_lines(*p_blob, curve_type, tension, closed, segments,
                {1.f, 1.f, 1.f, 1.f}, bounds);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        if (type == spline_cubic_bezier_type) {
            const auto* p_blob = get_blob(effective_get(id, "points"));
            const auto* c_blob = get_blob(effective_get(id, "control_points"));
            if (!p_blob || !c_blob) return nullptr;
            const int segments = get_int(effective_get(id, "segments"), 64);
            const std::string key = "cb:" + p_blob->hash + ":" + c_blob->hash + ":" + std::to_string(segments);
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds;
            const auto lines = build_cubic_bezier_lines(*p_blob, *c_blob, segments, {1.f, 1.f, 1.f, 1.f}, bounds);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        if (type == grid_object_type) {
            const double width = get_real(effective_get(id, "width"), 10.0);
            const double height = get_real(effective_get(id, "height"), 10.0);
            const auto plane = get_string(effective_get(id, "plane"), "xy");
            const auto cell_color = get_color(effective_get(id, "cell_color"), {0.78f, 0.78f, 0.78f, 1.f});
            const double cell_size = get_real(effective_get(id, "cell_size"), 0.5);
            const auto sec_color = get_color(effective_get(id, "section_color"), {0.55f, 0.55f, 0.55f, 1.f});
            const double sec_size = get_real(effective_get(id, "section_size"), 1.0);
            const std::string key = "grid:" + std::to_string(width) + ":" + std::to_string(height) + ":" +
                std::string(plane) + ":" + std::to_string(cell_size) + ":" + std::to_string(sec_size) + ":" +
                std::to_string(cell_color[0]) + ":" + std::to_string(cell_color[1]) + ":" +
                std::to_string(cell_color[2]) + ":" + std::to_string(sec_color[0]) + ":" +
                std::to_string(sec_color[1]) + ":" + std::to_string(sec_color[2]);
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds;
            const auto lines = build_grid_lines(width, height, plane, cell_color, cell_size, sec_color, sec_size,
                bounds);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        if (type == camera_frustum_type) {
            const double fov = get_real(effective_get(id, "fov"), 1.04719755);
            const double aspect = get_real(effective_get(id, "aspect"), 1.77777778);
            const double scale = get_real(effective_get(id, "scale"), 0.3);
            const std::string key = "frustum:" + std::to_string(fov) + ":" + std::to_string(aspect) + ":" +
                std::to_string(scale);
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds;
            const auto lines = build_camera_frustum_lines(fov, aspect, scale, {1.f, 1.f, 1.f, 1.f}, bounds);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        if (type == frame_object_type) {
            const double axes_length = get_real(effective_get(id, "axes_length"), 0.5);
            const std::string key = "frame:" + std::to_string(axes_length);
            if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
            if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
            Aabb bounds{{-axes_length, -axes_length, -axes_length}, {axes_length, axes_length, axes_length}, true};
            const auto lines = build_frame_axes_lines(axes_length);
            auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
            return &inserted->second;
        }
        return nullptr;
    }

    Aabb fallback_bounds(std::string_view id, std::string_view type) const {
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

    std::unordered_map<std::string_view, Matrix4> compute_world_map() const {
        std::unordered_map<std::string_view, Matrix4> map;
        const auto& document = view->document();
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

    std::unordered_map<std::string_view, bool> compute_visibility_map() const {
        std::unordered_map<std::string_view, bool> map;
        const auto& document = view->document();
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

    void collect(const ViewportCamera& camera, int width, int height) {
        uniforms.clear();
        opaque_meshes.clear();
        alpha_meshes.clear();
        line_draws.clear();
        point_draws.clear();
        depth_quads.clear();
        overlay_quads.clear();
        sorted_splats.clear();
        drawn.clear();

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
        struct SplatSortItem {
            float depth = 0;
            SplatInstance splat{};
        };
        std::vector<SplatSortItem> splat_items;

        for (const auto& id : document.preorder()) {
            const auto vis_it = visible_map.find(id);
            if (vis_it != visible_map.end() && !vis_it->second) continue;
            const auto type = document.type(id);
            if (is_non_drawable_type(type)) continue;

            const auto& world = world_of(id);
            const bool selected = selection.contains(id);
            const auto obj_col = selected ? selected_color : get_color(effective_get(id, object_color_property),
                base_color);
            const auto rot_fn = [&] { return world_rotation(*view, id, stream_overrides); };
            const double dx = world[12] - eye.x, dy = world[13] - eye.y, dz = world[14] - eye.z;
            const double depth_sq = dx * dx + dy * dy + dz * dz;

            if (type == cube_object_type) {
                std::array<float, 4> opaque_col = obj_col;
                opaque_col[3] = 1.f;
                const auto draw = build_object_uniforms(view_projection, world, rot_fn, opaque_col, 1.f);
                const auto off = push_uniforms(draw.uniforms);
                opaque_meshes.push_back({&unit_cube_gpu, off, draw.mirrored, false, false, depth_sq});
                drawn.push_back({id, world, {{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, true}});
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
                    drawn.push_back({id, world, pick_bounds});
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
                    MeshDrawCmd cmd{mesh_gpu, off, draw.mirrored, double_sided, is_alpha, depth_sq};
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
                drawn.push_back({id, world, pick_bounds});

                const Matrix4 scaled_world = matrix_product(world, scale_matrix(scale, scale, scale));
                for (const auto& part : glb->parts) {
                    if (part.mesh.index_count == 0) continue;
                    const Matrix4 part_world = matrix_product(scaled_world, part.node_matrix);
                    const auto col = selected ? selected_color : part.base_color;
                    const float ignore_vert = selected ? 1.f : 0.f;
                    const auto draw = build_object_uniforms(view_projection, part_world, rot_fn, col, ignore_vert);
                    const auto off = push_uniforms(draw.uniforms);
                    const bool is_alpha = col[3] < 0.999f;
                    MeshDrawCmd cmd{&part.mesh, off, draw.mirrored, true, is_alpha, depth_sq};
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
                drawn.push_back({id, world, pick_bounds});
                const float ignore_vert = (selected || !pc->has_colors) ? 1.f : 0.f;
                const auto draw = build_object_uniforms(view_projection, world, rot_fn, obj_col, ignore_vert, 1.f,
                    shape_id, pt_size);
                point_draws.push_back({pc, push_uniforms(draw.uniforms)});
                continue;
            }

            if (type == gaussian_splats_object_type) {
                const auto* splats = get_gaussian_splats(id);
                if (!splats || splats->cpu_splats.empty()) continue;
                drawn.push_back({id, world, splats->bounds});
                const double col0 = std::sqrt(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
                const double col1 = std::sqrt(world[4] * world[4] + world[5] * world[5] + world[6] * world[6]);
                const double col2 = std::sqrt(world[8] * world[8] + world[9] * world[9] + world[10] * world[10]);
                const float world_scale = static_cast<float>(std::max({col0, col1, col2, 1e-4}));
                for (const auto& s : splats->cpu_splats) {
                    const double wx = world[0] * s.position[0] + world[4] * s.position[1] +
                        world[8] * s.position[2] + world[12];
                    const double wy = world[1] * s.position[0] + world[5] * s.position[1] +
                        world[9] * s.position[2] + world[13];
                    const double wz = world[2] * s.position[0] + world[6] * s.position[1] +
                        world[10] * s.position[2] + world[14];
                    // Depth along camera view direction (-back).
                    const float view_depth = static_cast<float>((eye.x - wx) * back.x + (eye.y - wy) * back.y +
                        (eye.z - wz) * back.z);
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
                    splat_items.push_back({view_depth, world_splat});
                }
                continue;
            }

            if (type == line_segments_object_type || type == spline_catmull_rom_type ||
                    type == spline_cubic_bezier_type || type == grid_object_type) {
                const auto* ls = get_lines_for_object(id, type);
                if (!ls || ls->vertex_count == 0) continue;
                drawn.push_back({id, world, ls->bounds});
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
                drawn.push_back({id, world, {{-ext, -ext, -ext}, {ext, ext, ext}, true}});

                const auto* sphere = get_icosphere_mesh(1, false, false);
                const Matrix4 sphere_world = matrix_product(world, scale_matrix(origin_r, origin_r, origin_r));
                const auto sdraw = build_object_uniforms(view_projection, sphere_world, rot_fn, origin_col, 1.f, 1.f);
                opaque_meshes.push_back({sphere, push_uniforms(sdraw.uniforms), sdraw.mirrored, false, false,
                    depth_sq});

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
                drawn.push_back({id, world, ls->bounds});
                const auto col = selected ? selected_color : get_color(effective_get(id, object_color_property),
                    {1.f, 1.f, 1.f, 1.f});
                const auto draw = build_object_uniforms(view_projection, world, rot_fn, col, 1.f, 1.f);
                line_draws.push_back({ls->vertices, ls->vertex_count, push_uniforms(draw.uniforms)});

                if (const auto* img_blob = get_blob(effective_get(id, "image"))) {
                    const auto* tex = get_or_upload_image("img:" + img_blob->hash,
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
                drawn.push_back({id, world, {{-rw * 0.5, -rh * 0.5, -0.01}, {rw * 0.5, rh * 0.5, 0.01}, true}});
                if (const auto* data_blob = get_blob(effective_get(id, "data"))) {
                    const auto* tex = get_or_upload_image("img:" + data_blob->hash,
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
                drawn.push_back({id, world,
                    {{-label_w * 0.5, -label_h * 0.5, -0.05}, {label_w * 0.5, label_h * 0.5, 0.05}, true}});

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

        if (!splat_items.empty()) {
            std::sort(splat_items.begin(), splat_items.end(),
                [](const SplatSortItem& a, const SplatSortItem& b) { return a.depth > b.depth; });
            sorted_splats.reserve(splat_items.size());
            for (const auto& item : splat_items) sorted_splats.push_back(item.splat);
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

        drawn_view = view;
        drawn_document = document.revision();
        drawn_stream_revision = stream_revision;
        drawn_valid = true;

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

    template <typename Visit>
    void each_drawable(const Visit& visit) const {
        const auto& document = view->document();
        if (drawn_valid && drawn_view == view && drawn_document == document.revision() &&
                drawn_stream_revision == stream_revision) {
            for (const auto& d : drawn) visit(std::string_view(d.id), d.world, d.bounds);
            return;
        }
        const auto visible_map = compute_visibility_map();
        const bool use_stream_world = has_stream_transforms();
        const auto stream_worlds = use_stream_world ? compute_world_map() :
            std::unordered_map<std::string_view, Matrix4>{};
        for (const auto& id : document.preorder()) {
            const auto vis_it = visible_map.find(id);
            if (vis_it != visible_map.end() && !vis_it->second) continue;
            const auto type = document.type(id);
            if (is_non_drawable_type(type)) continue;
            const auto& world = use_stream_world ?
                (stream_worlds.count(id) ? stream_worlds.at(id) : identity_matrix) : worlds->world(id);
            visit(std::string_view(id), world, fallback_bounds(id, type));
        }
    }
};

TestSceneRenderer::TestSceneRenderer(GpuDevice& gpu, const EvaluatedView& view, const Selection& selection,
        const std::array<double, 4>& clear_color)
    : impl_(std::make_unique<Impl>(gpu, view, selection, clear_color)) {}

TestSceneRenderer::~TestSceneRenderer() = default;

void TestSceneRenderer::use_view(const EvaluatedView& view) {
    auto& impl = *impl_;
    if (&view == impl.view) return;
    impl.view = &view;
    impl.worlds = std::make_unique<WorldMatrices>(view);
    impl.drawn.clear();
    impl.drawn_valid = false;
}

void TestSceneRenderer::set_stream_overrides(const StreamOverrides* overrides, std::uint64_t revision) {
    auto& impl = *impl_;
    impl.stream_overrides = overrides;
    if (revision != impl.stream_revision) {
        impl.stream_revision = revision;
        impl.drawn_valid = false;
    }
}

void TestSceneRenderer::set_clear_color(const std::array<double, 4>& color) { impl_->clear_color = color; }

void TestSceneRenderer::render(WGPUTexture target, const ViewportCamera& camera, int width, int height) {
    auto& impl = *impl_;
    if (!target || width <= 0 || height <= 0) return;
    impl.collect(camera, width, height);

    wgpu::RenderPassColorAttachment color;
    color.view = wgpu::Texture(target).CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    const auto& clear = impl.active_clear_color;
    color.clearValue = {clear[0], clear[1], clear[2], clear[3]};

    wgpu::RenderPassDepthStencilAttachment depth;
    depth.view = impl.depth_for(width, height);
    depth.depthLoadOp = wgpu::LoadOp::Clear;
    depth.depthStoreOp = wgpu::StoreOp::Discard;
    depth.depthClearValue = 1;

    wgpu::RenderPassDescriptor descriptor;
    descriptor.colorAttachmentCount = 1;
    descriptor.colorAttachments = &color;
    descriptor.depthStencilAttachment = &depth;

    const auto encoder = impl.device.CreateCommandEncoder();
    const auto pass = encoder.BeginRenderPass(&descriptor);
    pass.SetBindGroup(0, impl.scene_group);

    // 1. Opaque meshes
    for (const auto& cmd : impl.opaque_meshes) {
        if (!cmd.mesh || cmd.mesh->index_count == 0) continue;
        if (cmd.double_sided) pass.SetPipeline(impl.pipelines.mesh_double_opaque);
        else pass.SetPipeline(cmd.mirrored ? impl.pipelines.mesh_cw : impl.pipelines.mesh_ccw);
        pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
        pass.SetVertexBuffer(0, cmd.mesh->vertices);
        pass.SetIndexBuffer(cmd.mesh->indices, wgpu::IndexFormat::Uint32);
        pass.DrawIndexed(cmd.mesh->index_count);
    }

    // 2. Colored lines
    if (!impl.line_draws.empty()) {
        pass.SetPipeline(impl.pipelines.line);
        for (const auto& cmd : impl.line_draws) {
            if (!cmd.vertices || cmd.vertex_count == 0) continue;
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetVertexBuffer(0, cmd.vertices);
            pass.Draw(cmd.vertex_count);
        }
    }

    // 3. Point clouds
    if (!impl.point_draws.empty()) {
        pass.SetPipeline(impl.pipelines.point);
        pass.SetVertexBuffer(0, impl.billboard_quad_buffer);
        for (const auto& cmd : impl.point_draws) {
            if (!cmd.points || cmd.points->instance_count == 0) continue;
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetVertexBuffer(1, cmd.points->instances);
            pass.Draw(6, cmd.points->instance_count);
        }
    }

    // 4. Depth-tested textured quads (image, frustum image, depth-tested labels)
    if (!impl.depth_quads.empty()) {
        pass.SetPipeline(impl.pipelines.quad_depth);
        pass.SetVertexBuffer(0, impl.textured_quad_buffer);
        for (const auto& cmd : impl.depth_quads) {
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetBindGroup(2, cmd.texture_group);
            pass.Draw(6);
        }
    }

    // 5. Alpha-blended meshes (sorted back-to-front)
    if (!impl.alpha_meshes.empty()) {
        pass.SetPipeline(impl.pipelines.mesh_double_alpha);
        for (const auto& cmd : impl.alpha_meshes) {
            if (!cmd.mesh || cmd.mesh->index_count == 0) continue;
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetVertexBuffer(0, cmd.mesh->vertices);
            pass.SetIndexBuffer(cmd.mesh->indices, wgpu::IndexFormat::Uint32);
            pass.DrawIndexed(cmd.mesh->index_count);
        }
    }

    // 6. Depth-sorted Gaussian splats
    if (!impl.sorted_splats.empty() && impl.splat_instance_buffer) {
        const std::uint32_t zero_offset = 0;
        pass.SetPipeline(impl.pipelines.splat);
        pass.SetBindGroup(1, impl.object_group, 1, &zero_offset);
        pass.SetVertexBuffer(0, impl.billboard_quad_buffer);
        pass.SetVertexBuffer(1, impl.splat_instance_buffer);
        pass.Draw(6, static_cast<std::uint32_t>(impl.sorted_splats.size()));
    }

    // 7. Overlay labels (depth_test: false)
    if (!impl.overlay_quads.empty()) {
        pass.SetPipeline(impl.pipelines.quad_nodepth);
        pass.SetVertexBuffer(0, impl.textured_quad_buffer);
        for (const auto& cmd : impl.overlay_quads) {
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetBindGroup(2, cmd.texture_group);
            pass.Draw(6);
        }
    }

    pass.End();
    const auto commands = encoder.Finish();
    impl.queue.Submit(1, &commands);
    ++impl.frames;
}

std::uint64_t TestSceneRenderer::render_count() const { return impl_->frames; }

std::optional<std::string> TestSceneRenderer::pick(const ViewportCamera& camera, int width, int height, float x,
        float y) const {
    if (width <= 0 || height <= 0) return {};
    const auto [right, up, back] = camera_axes(camera);
    const double half = std::tan(camera.fov_y_degrees * pi / 360.0);
    const double across = (2 * (std::floor(x) + 0.5) / width - 1) * half * width / height;
    const double upward = (1 - 2 * (std::floor(y) + 0.5) / height) * half;
    const Vec3 direction{right.x * across + up.x * upward - back.x, right.y * across + up.y * upward - back.y,
        right.z * across + up.z * upward - back.z};
    const auto eye = camera.eye();
    std::optional<std::string> nearest;
    double nearest_depth = viewport_far_plane;
    impl_->each_drawable([&](std::string_view id, const Matrix4& world, const Aabb& bounds) {
        if (!bounds.valid) return;
        const auto inverse = inverse_linear(world);
        if (!inverse) return;
        const auto& m = *inverse;
        const auto local = [&m](const Vec3& v) {
            return Vec3{m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
                m[6] * v.x + m[7] * v.y + m[8] * v.z};
        };
        const auto span = aabb_span(local({eye.x - world[12], eye.y - world[13], eye.z - world[14]}),
            local(direction), bounds.min, bounds.max);
        if (!span || (*span)[0] < viewport_near_plane || !((*span)[0] < nearest_depth)) return;
        nearest_depth = (*span)[0];
        nearest = std::string(id);
    });
    return nearest;
}

std::vector<std::string> TestSceneRenderer::pick_rect(const ViewportCamera& camera, int width, int height,
        const Rect& rect) const {
    std::vector<std::string> picked;
    if (width <= 0 || height <= 0) return picked;
    const auto view_projection = camera.view_projection(static_cast<double>(width) / height);
    impl_->each_drawable([&](std::string_view id, const Matrix4& world, const Aabb&) {
        double clip[4];
        for (int row = 0; row < 4; ++row) {
            clip[row] = view_projection[row] * world[12] + view_projection[4 + row] * world[13] +
                view_projection[8 + row] * world[14] + view_projection[12 + row];
        }
        if (!(clip[3] >= viewport_near_plane && clip[3] <= viewport_far_plane)) return;
        const double px = (clip[0] / clip[3] + 1) / 2 * width, py = (1 - clip[1] / clip[3]) / 2 * height;
        if (px >= rect.x && px < rect.x + rect.width && py >= rect.y && py < rect.y + rect.height)
            picked.emplace_back(id);
    });
    return picked;
}

} // namespace rmlui_visual
