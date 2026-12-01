#include <rmlui_visual/test_scene_renderer.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/scene.hpp>

#include "viewport_math.hpp"

#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

// One cube's uniforms, padded to the 256-byte alignment of dynamic uniform buffer offsets. WGSL pads each column
// of a mat3x3f to four floats.
struct alignas(256) CubeUniforms {
    float clip[16];
    float normal[12];
    float color[4];
};

// The WGSL Cube struct: a mat4x4f, a mat3x3f and a vec4f.
constexpr std::uint64_t uniform_binding_size = 128;
// Cubes per frame that the first uniform buffer holds. The buffer doubles whenever a frame needs more.
constexpr std::size_t initial_uniform_slots = 64;
// How many depth buffers of different sizes the renderer keeps, for views of different sizes.
constexpr std::size_t kept_depth_buffers = 4;
// An object without a color property is drawn in the color that object.add gives a new cube.
constexpr std::array<float, 4> base_color{static_cast<float>(default_object_color.r),
    static_cast<float>(default_object_color.g), static_cast<float>(default_object_color.b),
    static_cast<float>(default_object_color.a)};
constexpr std::array<float, 4> selected_color{0x72 / 255.f, 0xa4 / 255.f, 0xdc / 255.f, 1};

constexpr double pi = 3.14159265358979323846;

// Draws a cube with its clip-space transform, and shades it with a fixed light in world space.
constexpr char cube_shader[] = R"wgsl(
struct Cube {
    clip: mat4x4f,
    normal: mat3x3f,
    color: vec4f,
}

struct Varyings {
    @builtin(position) position: vec4f,
    @location(0) normal: vec3f,
}

@group(0) @binding(0) var<uniform> cube: Cube;

@vertex
fn vertex_main(@location(0) position: vec3f, @location(1) normal: vec3f) -> Varyings {
    var result: Varyings;
    result.position = cube.clip * vec4f(position, 1.0);
    result.normal = cube.normal * normal;
    return result;
}

@fragment
fn fragment_main(input: Varyings) -> @location(0) vec4f {
    let light = normalize(vec3f(0.3, 0.8, 0.5));
    let shade = 0.35 + 0.65 * max(0.0, dot(normalize(input.normal), light));
    return vec4f(cube.color.rgb * shade, 1.0);
}
)wgsl";

// The object's own color, each channel clamped to 0 to 1 with NaN as 0, or base_color without one.
std::array<float, 4> object_color(const EvaluatedView& view, std::string_view object) {
    const auto* value = view.get(object, object_color_property);
    const auto* color = value ? std::get_if<DocumentColor>(value) : nullptr;
    if (!color) return base_color;
    const auto channel = [](double level) { return static_cast<float>(level > 0 ? std::min(level, 1.0) : 0.0); };
    return {channel(color->r), channel(color->g), channel(color->b), channel(color->a)};
}

struct Vertex {
    float position[3], normal[3];
};

using Matrix3 = std::array<std::array<double, 3>, 3>;

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint16_t> indices;
};

// Four vertices per face, carrying the face's normal. Each face winds counter-clockwise seen from outside, because
// its tangent x bitangent is its normal.
Mesh unit_cube() {
    struct Face {
        Vec3 normal, tangent, bitangent;
    };
    const Face faces[] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}, {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    const double corners[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    Mesh mesh;
    for (const auto& [n, t, b] : faces) {
        const auto base = static_cast<std::uint16_t>(mesh.vertices.size());
        for (const auto& corner : corners) {
            const auto at = [&corner](double normal, double tangent, double bitangent) {
                return static_cast<float>((normal + corner[0] * tangent + corner[1] * bitangent) / 2);
            };
            mesh.vertices.push_back({{at(n.x, t.x, b.x), at(n.y, t.y, b.y), at(n.z, t.z, b.z)},
                {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)}});
        }
        for (const int index : {0, 1, 2, 0, 2, 3})
            mesh.indices.push_back(static_cast<std::uint16_t>(base + index));
    }
    return mesh;
}

// The upper 3x3 of a column-major matrix, indexed [row][column].
Matrix3 linear_part(const Matrix4& matrix) {
    Matrix3 linear;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column) linear[row][column] = matrix[column * 4 + row];
    return linear;
}

// The world rotation alone: every level's rotation without its scale and translation.
Matrix3 world_rotation(const EvaluatedView& view, std::string_view object) {
    const auto& document = view.document();
    Matrix4 turn = identity_matrix;
    for (auto at = object; !at.empty(); at = document.parent(at)) {
        const auto* value = view.get(at, object_transform_property);
        Transform rotation;
        if (const auto* transform = value ? std::get_if<Transform>(value) : nullptr)
            rotation.rotation_degrees = transform->rotation_degrees;
        turn = matrix_product(transform_matrix(rotation), turn);
    }
    return linear_part(turn);
}

// The cofactor matrix. Divided by the determinant, it is the inverse transpose.
Matrix3 cofactors(const Matrix3& m) {
    Matrix3 result;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int r0 = (row + 1) % 3, r1 = (row + 2) % 3, c0 = (column + 1) % 3, c1 = (column + 2) % 3;
            result[row][column] = m[r0][c0] * m[r1][c1] - m[r0][c1] * m[r1][c0];
        }
    }
    return result;
}

// One cube's uniforms, and whether its transform mirrors it, which reverses its winding on screen.
struct CubeDraw {
    CubeUniforms uniforms{};
    bool mirrored = false;
};

// The rotation is asked for only when the model's linear part is singular.
CubeDraw cube_draw(const std::array<float, 16>& view_projection, const Matrix4& model,
        const std::function<Matrix3()>& rotation, const std::array<float, 4>& color) {
    const auto linear = linear_part(model);
    const auto cofactor = cofactors(linear);
    const double determinant =
        linear[0][0] * cofactor[0][0] + linear[0][1] * cofactor[0][1] + linear[0][2] * cofactor[0][2];
    // A singular matrix has no inverse transpose, so its normals fall back to the rotation alone.
    Matrix3 normal;
    if (std::abs(determinant) >= singular_determinant) {
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column) normal[row][column] = cofactor[row][column] / determinant;
    } else {
        normal = rotation();
    }

    CubeDraw draw;
    draw.mirrored = determinant < 0;
    auto& uniforms = draw.uniforms;
    // Column-major view-projection times the column-major model matrix.
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            double sum = 0;
            for (int k = 0; k < 4; ++k) sum += view_projection[k * 4 + row] * model[column * 4 + k];
            uniforms.clip[column * 4 + row] = static_cast<float>(sum);
        }
    }
    for (int column = 0; column < 3; ++column) {
        for (int row = 0; row < 3; ++row)
            uniforms.normal[column * 4 + row] = static_cast<float>(normal[row][column]);
    }
    for (int channel = 0; channel < 4; ++channel) uniforms.color[channel] = color[channel];
    return draw;
}

// The ray's parameter where it enters and leaves the unit cube, in the cube's local space, or nothing when it misses.
std::optional<std::array<double, 2>> unit_cube_span(const Vec3& origin, const Vec3& direction) {
    double enter = -std::numeric_limits<double>::infinity(), leave = std::numeric_limits<double>::infinity();
    for (const auto& [from, along] : {std::array<double, 2>{origin.x, direction.x}, {origin.y, direction.y},
             {origin.z, direction.z}}) {
        if (along == 0) {
            if (std::abs(from) > 0.5) return {};
            continue;
        }
        double near_side = (-0.5 - from) / along, far_side = (0.5 - from) / along;
        if (near_side > far_side) std::swap(near_side, far_side);
        enter = std::max(enter, near_side);
        leave = std::min(leave, far_side);
    }
    if (!(enter <= leave)) return {};
    return std::array<double, 2>{enter, leave};
}

wgpu::Buffer upload(const wgpu::Device& device, const wgpu::Queue& queue, wgpu::BufferUsage usage,
        const void* data, std::size_t size) {
    wgpu::BufferDescriptor descriptor;
    descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
    descriptor.size = size;
    auto buffer = device.CreateBuffer(&descriptor);
    queue.WriteBuffer(buffer, 0, data, size);
    return buffer;
}

// The pipelines differ only in their front face. Cubes wind counter-clockwise seen from outside, and a mirroring
// transform reverses that on screen, so mirrored cubes keep their outer faces with clockwise front faces.
struct Pipelines {
    wgpu::RenderPipeline unmirrored, mirrored;
};

Pipelines create_pipelines(const wgpu::Device& device, const wgpu::BindGroupLayout& group) {
    wgpu::ShaderSourceWGSL source;
    source.code = cube_shader;
    wgpu::ShaderModuleDescriptor module_descriptor;
    module_descriptor.nextInChain = &source;
    const auto module = device.CreateShaderModule(&module_descriptor);
    wgpu::PipelineLayoutDescriptor layout_descriptor;
    layout_descriptor.bindGroupLayoutCount = 1;
    layout_descriptor.bindGroupLayouts = &group;

    wgpu::VertexAttribute attributes[2];
    attributes[0].format = wgpu::VertexFormat::Float32x3;
    attributes[0].offset = offsetof(Vertex, position);
    attributes[0].shaderLocation = 0;
    attributes[1].format = wgpu::VertexFormat::Float32x3;
    attributes[1].offset = offsetof(Vertex, normal);
    attributes[1].shaderLocation = 1;
    wgpu::VertexBufferLayout vertices;
    vertices.stepMode = wgpu::VertexStepMode::Vertex;
    vertices.arrayStride = sizeof(Vertex);
    vertices.attributeCount = 2;
    vertices.attributes = attributes;

    wgpu::ColorTargetState target;
    target.format = wgpu::TextureFormat::RGBA8Unorm;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fragment_main";
    fragment.targetCount = 1;
    fragment.targets = &target;
    wgpu::DepthStencilState depth;
    depth.format = wgpu::TextureFormat::Depth24Plus;
    depth.depthWriteEnabled = wgpu::OptionalBool::True;
    depth.depthCompare = wgpu::CompareFunction::Less;

    wgpu::RenderPipelineDescriptor descriptor;
    descriptor.layout = device.CreatePipelineLayout(&layout_descriptor);
    descriptor.vertex.module = module;
    descriptor.vertex.entryPoint = "vertex_main";
    descriptor.vertex.bufferCount = 1;
    descriptor.vertex.buffers = &vertices;
    descriptor.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    descriptor.primitive.cullMode = wgpu::CullMode::Back;
    descriptor.depthStencil = &depth;
    descriptor.fragment = &fragment;
    const auto create = [&](const char* label, wgpu::FrontFace front_face) {
        descriptor.label = label;
        descriptor.primitive.frontFace = front_face;
        return device.CreateRenderPipeline(&descriptor);
    };
    return {create("TestSceneRenderer cubes", wgpu::FrontFace::CCW),
        create("TestSceneRenderer mirrored cubes", wgpu::FrontFace::CW)};
}

}

struct TestSceneRenderer::Impl {
    // A cube that the last frame drew, with the world matrix it was drawn with. The ID views the document's pre-order,
    // which stays as it is while the document's revision does.
    struct Drawn {
        std::string_view id;
        Matrix4 world;
    };

    wgpu::Device device;
    wgpu::Queue queue;
    const EvaluatedView* view;
    // Bound to view for life, so use_view() builds new ones.
    std::unique_ptr<WorldMatrices> worlds;
    const Selection& selection;
    // The cubes of the last frame in pre-order, and the view and the document revision it was drawn at.
    std::vector<Drawn> drawn;
    const EvaluatedView* drawn_view = nullptr;
    std::uint64_t drawn_document = 0;
    bool drawn_valid = false;
    std::array<double, 4> clear_color;
    wgpu::BindGroupLayout layout;
    Pipelines pipelines;
    wgpu::Buffer vertices, indices;
    std::uint32_t index_count = 0;
    wgpu::Buffer uniform_buffer;
    wgpu::BindGroup uniform_group;
    std::size_t uniform_slots = 0;
    // The current frame's cubes, in document order.
    std::vector<CubeUniforms> uniforms;
    std::vector<bool> mirrored;
    // Depth buffers for the latest target sizes, the latest first. Views of different sizes share the renderer, so
    // several are kept instead of one recreated at every change of size.
    struct DepthBuffer {
        wgpu::Texture texture;
        wgpu::TextureView view;
    };
    std::vector<DepthBuffer> depths;
    std::uint64_t frames = 0;

    Impl(GpuDevice& gpu, const EvaluatedView& scene, const Selection& selected, const std::array<double, 4>& clear)
        : device(gpu.device()), queue(gpu.queue()), view(&scene), worlds(std::make_unique<WorldMatrices>(scene)),
        selection(selected), clear_color(clear) {
        wgpu::BindGroupLayoutEntry entry;
        entry.binding = 0;
        entry.visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
        entry.buffer.type = wgpu::BufferBindingType::Uniform;
        entry.buffer.hasDynamicOffset = true;
        entry.buffer.minBindingSize = uniform_binding_size;
        wgpu::BindGroupLayoutDescriptor descriptor;
        descriptor.entryCount = 1;
        descriptor.entries = &entry;
        layout = device.CreateBindGroupLayout(&descriptor);
        pipelines = create_pipelines(device, layout);
        const auto cube = unit_cube();
        vertices = upload(device, queue, wgpu::BufferUsage::Vertex, cube.vertices.data(),
            cube.vertices.size() * sizeof(Vertex));
        indices = upload(device, queue, wgpu::BufferUsage::Index, cube.indices.data(),
            cube.indices.size() * sizeof(std::uint16_t));
        index_count = static_cast<std::uint32_t>(cube.indices.size());
        create_uniform_buffer(initial_uniform_slots);
    }

    void create_uniform_buffer(std::size_t slots) {
        wgpu::BufferDescriptor descriptor;
        descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        descriptor.size = slots * sizeof(CubeUniforms);
        uniform_buffer = device.CreateBuffer(&descriptor);
        uniform_slots = slots;
        wgpu::BindGroupEntry entry;
        entry.binding = 0;
        entry.buffer = uniform_buffer;
        entry.size = uniform_binding_size;
        wgpu::BindGroupDescriptor group;
        group.layout = layout;
        group.entryCount = 1;
        group.entries = &entry;
        uniform_group = device.CreateBindGroup(&group);
    }

    // The depth buffer for a target size, which becomes the latest.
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

    // Collects every cube in document order, each with its world matrix, which composes its ancestors' transforms.
    void collect(const ViewportCamera& camera, double aspect) {
        uniforms.clear();
        mirrored.clear();
        drawn.clear();
        const auto& document = view->document();
        const auto view_projection = camera.view_projection(aspect);
        for (const auto& id : document.preorder()) {
            if (document.type(id) != cube_object_type) continue;
            const auto& world = worlds->world(id);
            drawn.push_back({id, world});
            const auto cube = cube_draw(view_projection, world, [&] { return world_rotation(*view, id); },
                selection.contains(id) ? selected_color : object_color(*view, id));
            uniforms.push_back(cube.uniforms);
            mirrored.push_back(cube.mirrored);
        }
        drawn_view = view;
        drawn_document = document.revision();
        drawn_valid = true;
        if (uniforms.size() > uniform_slots) {
            auto slots = uniform_slots;
            while (slots < uniforms.size()) slots *= 2;
            create_uniform_buffer(slots);
        }
        if (!uniforms.empty())
            queue.WriteBuffer(uniform_buffer, 0, uniforms.data(), uniforms.size() * sizeof(CubeUniforms));
    }

    // Calls visit with every cube in pre-order and its world matrix: as the last frame drew it while the document is
    // unchanged since, and otherwise as the view places it now.
    template<typename Visit>
    void each_cube(const Visit& visit) const {
        const auto& document = view->document();
        if (drawn_valid && drawn_view == view && drawn_document == document.revision()) {
            for (const auto& cube : drawn) visit(cube.id, cube.world);
            return;
        }
        for (const auto& id : document.preorder())
            if (document.type(id) == cube_object_type) visit(std::string_view(id), worlds->world(id));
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

void TestSceneRenderer::set_clear_color(const std::array<double, 4>& color) { impl_->clear_color = color; }

void TestSceneRenderer::render(WGPUTexture target, const ViewportCamera& camera, int width, int height) {
    auto& impl = *impl_;
    if (!target || width <= 0 || height <= 0) return;
    impl.collect(camera, static_cast<double>(width) / height);

    wgpu::RenderPassColorAttachment color;
    color.view = wgpu::Texture(target).CreateView();
    color.loadOp = wgpu::LoadOp::Clear;
    color.storeOp = wgpu::StoreOp::Store;
    const auto& clear = impl.clear_color;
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
    pass.SetVertexBuffer(0, impl.vertices);
    pass.SetIndexBuffer(impl.indices, wgpu::IndexFormat::Uint16);
    for (std::size_t cube = 0; cube < impl.uniforms.size(); ++cube) {
        const auto offset = static_cast<std::uint32_t>(cube * sizeof(CubeUniforms));
        pass.SetPipeline(impl.mirrored[cube] ? impl.pipelines.mirrored : impl.pipelines.unmirrored);
        pass.SetBindGroup(0, impl.uniform_group, 1, &offset);
        pass.DrawIndexed(impl.index_count);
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
    // The ray through the pixel's centre. Along this direction the ray's parameter is the depth in front of the eye,
    // which the near and far planes clip as view_projection() does.
    const auto [right, up, back] = camera_axes(camera);
    const double half = std::tan(camera.fov_y_degrees * pi / 360);
    const double across = (2 * (std::floor(x) + 0.5) / width - 1) * half * width / height;
    const double upward = (1 - 2 * (std::floor(y) + 0.5) / height) * half;
    const Vec3 direction{right.x * across + up.x * upward - back.x, right.y * across + up.y * upward - back.y,
        right.z * across + up.z * upward - back.z};
    const auto eye = camera.eye();
    std::optional<std::string> nearest;
    double nearest_depth = viewport_far_plane;
    impl_->each_cube([&](std::string_view id, const Matrix4& world) {
        const auto inverse = inverse_linear(world);
        if (!inverse) return;
        const auto& m = *inverse;
        const auto local = [&m](const Vec3& v) {
            return Vec3{m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
                m[6] * v.x + m[7] * v.y + m[8] * v.z};
        };
        const auto span = unit_cube_span(local({eye.x - world[12], eye.y - world[13], eye.z - world[14]}),
            local(direction));
        // Back faces are culled, so a cube shows where the ray enters it, and only when that is past the near plane.
        // At equal depth the cube drawn first stays, as the depth test keeps it.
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
    impl_->each_cube([&](std::string_view id, const Matrix4& world) {
        double clip[4];
        for (int row = 0; row < 4; ++row) {
            clip[row] = view_projection[row] * world[12] + view_projection[4 + row] * world[13] +
                view_projection[8 + row] * world[14] + view_projection[12 + row];
        }
        // w is the depth in front of the eye.
        if (!(clip[3] >= viewport_near_plane && clip[3] <= viewport_far_plane)) return;
        const double px = (clip[0] / clip[3] + 1) / 2 * width, py = (1 - clip[1] / clip[3]) / 2 * height;
        if (px >= rect.x && px < rect.x + rect.width && py >= rect.y && py < rect.y + rect.height)
            picked.emplace_back(id);
    });
    return picked;
}

}
