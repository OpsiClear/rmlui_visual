#include "scene_pipelines.hpp"
#include "scene_shaders.hpp"

#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>

#include "scene_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <variant>

namespace rmlui_visual::viewport_detail {

Matrix3 linear_part(const Matrix4& matrix) {
    Matrix3 linear{};
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) linear[row][column] = matrix[column * 4 + row];
    return linear;
}

Matrix3 world_rotation(const EvaluatedView& view, std::string_view object, const StreamOverrides* streams, bool axial) {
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
        if (const auto* transform = value ? std::get_if<Transform>(value) : nullptr) {
            rotation.rotation_degrees = transform->rotation_degrees;
            if (axial) {
                // A reflection reverses handedness: an angular vector transforms by det(R) R.
                const auto& s = transform->scale;
                const double x = std::copysign(1., s.x), y = std::copysign(1., s.y), z = std::copysign(1., s.z);
                rotation.scale = {y * z, z * x, x * y};
            }
        }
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

ModelDraw build_object_uniforms(const std::array<float, 16>& view_projection, const Matrix4& model,
        const std::function<Matrix3()>& rotation, const std::array<float, 4>& color, float ignore_vertex_color,
        float unlit, float point_shape, float point_size) {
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
        const void* data, std::size_t size, std::uint64_t max_size) {
    const std::size_t padded = std::max<std::size_t>(4, (size + 3) & ~std::size_t(3));
    if (max_size && padded > max_size) return {};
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

std::array<float, 4> blend_selection_tint(const std::array<float, 4>& base, float weight) {
    return {
        base[0] * (1.f - weight) + selected_color[0] * weight,
        base[1] * (1.f - weight) + selected_color[1] * weight,
        base[2] * (1.f - weight) + selected_color[2] * weight,
        base[3]
    };
}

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

        wgpu::VertexAttribute endpoints[4] = {attrs[0], attrs[1], attrs[0], attrs[1]};
        for (std::uint32_t i = 2; i < 4; ++i) {
            endpoints[i].offset += sizeof(LineVertex);
            endpoints[i].shaderLocation = i;
        }
        wgpu::VertexBufferLayout segment;
        segment.stepMode = wgpu::VertexStepMode::Instance;
        segment.arrayStride = 2 * sizeof(LineVertex);
        segment.attributeCount = 4;
        segment.attributes = endpoints;
        desc.vertex.buffers = &segment;
        desc.vertex.entryPoint = "stroke_vertex_main";
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleStrip;
        frag.targets = &target_alpha;
        frag.entryPoint = "stroke_fragment_main";
        desc.label = "Viewport guides";
        desc.depthStencil = &depth_read_only;
        out.guide = device.CreateRenderPipeline(&desc);
        desc.label = "Viewport handle strokes";
        desc.depthStencil = &depth_always;
        out.handle_line = device.CreateRenderPipeline(&desc);

        desc.label = "Viewport handle faces";
        desc.vertex.buffers = &vlayout;
        desc.vertex.entryPoint = "handle_face_vertex_main";
        desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        frag.entryPoint = "editor_fragment_main";
        out.handle_face = device.CreateRenderPipeline(&desc);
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

} // namespace rmlui_visual::viewport_detail
