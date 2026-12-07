#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>

#include "dawn_shaders.hpp"
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/RenderInterface.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rmlui_visual {
namespace {

// One draw's uniforms, padded to the 256-byte alignment of dynamic uniform buffer offsets.
struct alignas(256) DrawUniforms {
    float transform[16];
    float translation[2];
};

// The WGSL Uniforms struct: a mat4x4f and a vec2f, rounded up to its 16-byte alignment.
constexpr std::uint64_t uniform_binding_size = 80;
// Draws per frame that the first uniform buffer holds. The buffer doubles whenever a frame needs more.
constexpr std::size_t initial_uniform_slots = 256;
constexpr std::size_t tga_header_size = 18;

struct Geometry {
    wgpu::Buffer vertices, indices;
    std::uint32_t index_count = 0;
};

// A texture's bind group. A registered texture also holds a reference to the host's texture, which only
// release_texture() drops.
struct BoundTexture {
    wgpu::BindGroup group;
    wgpu::Texture registered;
};

// The pipelines share the shader, vertex layout and blending, and differ in how they use the stencil.
struct Pipelines {
    // Geometry with the clip mask disabled, and geometry where the stencil equals the reference value.
    wgpu::RenderPipeline unclipped, clipped[2];
    // Clip writes replace all bits, clear one bit, or set the next bit where the previous one is set.
    wgpu::RenderPipeline replace, clear[2], intersect[2];
};

// Premultiplied RGBA rows, top row first.
struct TgaImage {
    std::vector<Rml::byte> pixels;
    Rml::Vector2i size;
};

// Decodes the files RenderInterface_GL3::LoadTexture reads: uncompressed 24- and 32-bit TGA images.
std::optional<TgaImage> decode_tga(const std::vector<Rml::byte>& file) {
    if (file.size() < tga_header_size) return {};
    const unsigned id_length = file[0], type = file[2], bits = file[16], descriptor = file[17];
    const int width = file[12] | file[13] << 8, height = file[14] | file[15] << 8;
    const std::size_t channels = bits / 8, start = tga_header_size + id_length;
    const auto count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (type != 2 || (bits != 24 && bits != 32) || count == 0 || file.size() < start + count * channels) return {};
    TgaImage image{std::vector<Rml::byte>(count * 4), {width, height}};
    const bool top_first = (descriptor & 0x20) != 0;
    const auto* in = file.data() + start;
    for (int y = 0; y < height; ++y) {
        auto* out = image.pixels.data() + static_cast<std::size_t>(top_first ? y : height - 1 - y) * width * 4;
        for (int x = 0; x < width; ++x, in += channels, out += 4) {
            // TGA pixels are BGR or BGRA.
            const unsigned alpha = channels == 4 ? in[3] : 255;
            out[0] = static_cast<Rml::byte>(in[2] * alpha / 255);
            out[1] = static_cast<Rml::byte>(in[1] * alpha / 255);
            out[2] = static_cast<Rml::byte>(in[0] * alpha / 255);
            out[3] = static_cast<Rml::byte>(alpha);
        }
    }
    return image;
}

// RmlUi's OpenGL projection, with depth moved from OpenGL's [-1, 1] to WebGPU's [0, 1].
Rml::Matrix4f frame_projection(int width, int height) {
    const auto depth = Rml::Matrix4f::FromRows({1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0.5f, 0.5f}, {0, 0, 0, 1});
    return depth * Rml::Matrix4f::ProjectOrtho(0, static_cast<float>(width), static_cast<float>(height), 0,
            -10000, 10000);
}

wgpu::BindGroupLayout create_layout(const wgpu::Device& device, const wgpu::BindGroupLayoutEntry* entries,
        std::size_t count) {
    wgpu::BindGroupLayoutDescriptor descriptor;
    descriptor.entryCount = count;
    descriptor.entries = entries;
    return device.CreateBindGroupLayout(&descriptor);
}

// Filters linearly, as RmlUi's OpenGL renderer does.
wgpu::Sampler create_sampler(const wgpu::Device& device, wgpu::AddressMode address) {
    wgpu::SamplerDescriptor descriptor;
    descriptor.addressModeU = address;
    descriptor.addressModeV = address;
    descriptor.magFilter = wgpu::FilterMode::Linear;
    descriptor.minFilter = wgpu::FilterMode::Linear;
    return device.CreateSampler(&descriptor);
}

Pipelines create_pipelines(const wgpu::Device& device, wgpu::TextureFormat format,
        const wgpu::BindGroupLayout (&layouts)[2]) {
    wgpu::ShaderSourceWGSL source;
    source.code = geometry_shader;
    wgpu::ShaderModuleDescriptor module_descriptor;
    module_descriptor.nextInChain = &source;
    const auto module = device.CreateShaderModule(&module_descriptor);
    wgpu::PipelineLayoutDescriptor layout_descriptor;
    layout_descriptor.bindGroupLayoutCount = 2;
    layout_descriptor.bindGroupLayouts = layouts;
    const auto layout = device.CreatePipelineLayout(&layout_descriptor);

    wgpu::VertexAttribute attributes[3];
    attributes[0].format = wgpu::VertexFormat::Float32x2;
    attributes[0].offset = offsetof(Rml::Vertex, position);
    attributes[0].shaderLocation = 0;
    attributes[1].format = wgpu::VertexFormat::Unorm8x4;
    attributes[1].offset = offsetof(Rml::Vertex, colour);
    attributes[1].shaderLocation = 1;
    attributes[2].format = wgpu::VertexFormat::Float32x2;
    attributes[2].offset = offsetof(Rml::Vertex, tex_coord);
    attributes[2].shaderLocation = 2;
    wgpu::VertexBufferLayout vertices;
    vertices.stepMode = wgpu::VertexStepMode::Vertex;
    vertices.arrayStride = sizeof(Rml::Vertex);
    vertices.attributeCount = 3;
    vertices.attributes = attributes;

    // Premultiplied source-over, as RmlUi's OpenGL renderer blends.
    wgpu::BlendComponent over;
    over.operation = wgpu::BlendOperation::Add;
    over.srcFactor = wgpu::BlendFactor::One;
    over.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
    wgpu::BlendState blend;
    blend.color = over;
    blend.alpha = over;

    // Every pass has a stencil attachment for clip masks. Each pipeline tests it with compare and applies
    // operation where the test passes.
    const auto create = [&](const char* label, wgpu::CompareFunction compare, wgpu::StencilOperation operation,
            std::uint32_t read_mask = 0xff, std::uint32_t write_mask = 0xff) {
        wgpu::ColorTargetState target;
        target.format = format;
        target.blend = &blend;
        // Clip mask writes leave the color untouched, as in RenderInterface_GL3.
        if (operation != wgpu::StencilOperation::Keep) target.writeMask = wgpu::ColorWriteMask::None;
        wgpu::FragmentState fragment;
        fragment.module = module;
        fragment.entryPoint = "fragment_main";
        fragment.targetCount = 1;
        fragment.targets = &target;

        wgpu::StencilFaceState face;
        face.compare = compare;
        face.failOp = wgpu::StencilOperation::Keep;
        face.depthFailOp = wgpu::StencilOperation::Keep;
        face.passOp = operation;
        wgpu::DepthStencilState stencil;
        stencil.format = wgpu::TextureFormat::Stencil8;
        stencil.depthWriteEnabled = wgpu::OptionalBool::False;
        stencil.depthCompare = wgpu::CompareFunction::Always;
        stencil.stencilFront = face;
        stencil.stencilBack = face;
        stencil.stencilReadMask = read_mask;
        stencil.stencilWriteMask = write_mask;

        wgpu::RenderPipelineDescriptor descriptor;
        descriptor.label = label;
        descriptor.layout = layout;
        descriptor.vertex.module = module;
        descriptor.vertex.entryPoint = "vertex_main";
        descriptor.vertex.bufferCount = 1;
        descriptor.vertex.buffers = &vertices;
        descriptor.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
        descriptor.depthStencil = &stencil;
        descriptor.fragment = &fragment;
        return device.CreateRenderPipeline(&descriptor);
    };
    using wgpu::CompareFunction, wgpu::StencilOperation;
    Pipelines pipelines;
    pipelines.unclipped = create("DawnBackend geometry", CompareFunction::Always, StencilOperation::Keep);
    pipelines.replace = create("DawnBackend clip mask replace", CompareFunction::Always, StencilOperation::Replace);
    for (int index = 0; index < 2; ++index) {
        const std::uint32_t bit = 1u << index, next = bit ^ 3u;
        pipelines.clipped[index] = create("DawnBackend clipped geometry", CompareFunction::Equal,
            StencilOperation::Keep, bit, 0);
        pipelines.clear[index] = create("DawnBackend clip bit clear", CompareFunction::Always,
            StencilOperation::Replace, 0xff, bit);
        pipelines.intersect[index] = create("DawnBackend clip intersection", CompareFunction::Equal,
            StencilOperation::Replace, bit, next);
    }
    return pipelines;
}

}

struct DawnBackend::Impl final : Rml::RenderInterface {
    GpuDevice& gpu;
    wgpu::Device device;
    wgpu::Queue queue;
    std::uint32_t max_texture_dimension = 0;
    // Group 0 holds a draw's uniforms and group 1 its texture, as in geometry_shader.
    wgpu::BindGroupLayout layouts[2];
    Pipelines pipelines;
    // RmlUi's textures repeat, as in its OpenGL renderer, because tiled decorators scale texture coordinates past 1.
    wgpu::Sampler repeat_sampler;
    // A registered texture is one image on one quad, where repeating would bleed each edge into the opposite one.
    wgpu::Sampler clamp_sampler;
    // Bound for untextured geometry, so that one shader draws both kinds.
    wgpu::BindGroup white;
    // Covers the frame in clip space when drawn with an identity transform.
    Geometry frame_quad;
    std::unordered_map<Rml::CompiledGeometryHandle, Geometry> geometries;
    std::unordered_map<Rml::TextureHandle, BoundTexture> textures;
    std::uintptr_t next_handle = 1;
    wgpu::Buffer uniform_buffer;
    wgpu::BindGroup uniform_group;
    std::size_t uniform_slots = 0;
    // The current frame's draws. They are uploaded before the frame is submitted.
    std::vector<DrawUniforms> uniforms;
    wgpu::Texture stencil;
    wgpu::TextureView stencil_view;
    // The unsupported kinds of rendering that have logged their warning.
    std::unordered_set<std::string_view> warned;
    // Set between begin_frame() and end_frame().
    wgpu::TextureView target;
    wgpu::CommandEncoder encoder;
    wgpu::RenderPassEncoder pass;
    int width = 0, height = 0;
    Rml::Matrix4f projection = Rml::Matrix4f::Identity(), transform = Rml::Matrix4f::Identity();
    bool scissor_enabled = false;
    Rml::Rectanglei scissor;
    // While the clip mask is enabled, geometry draws where the stencil equals stencil_reference.
    bool clip_mask_enabled = false;
    std::uint32_t stencil_reference = 0;
    // Layers are unsupported, so geometry drawn while one is pushed reaches nothing. Clip masks still write the
    // stencil, which RenderInterface_GL3 also shares across layers: RmlUi keeps a mask applied inside a layer after
    // the layer pops, without applying it again.
    int layers = 0;

    explicit Impl(GpuDevice& owner) : gpu(owner), device(owner.device()), queue(owner.queue()) {
        wgpu::Limits limits;
        if (device.GetLimits(&limits) != wgpu::Status::Success)
            throw std::runtime_error("Dawn device limit query failed");
        max_texture_dimension = limits.maxTextureDimension2D;
        wgpu::BindGroupLayoutEntry uniform_entry;
        uniform_entry.binding = 0;
        uniform_entry.visibility = wgpu::ShaderStage::Vertex;
        uniform_entry.buffer.type = wgpu::BufferBindingType::Uniform;
        uniform_entry.buffer.hasDynamicOffset = true;
        uniform_entry.buffer.minBindingSize = uniform_binding_size;
        layouts[0] = create_layout(device, &uniform_entry, 1);
        wgpu::BindGroupLayoutEntry texture_entries[2];
        texture_entries[0].binding = 0;
        texture_entries[0].visibility = wgpu::ShaderStage::Fragment;
        texture_entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
        texture_entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
        texture_entries[1].binding = 1;
        texture_entries[1].visibility = wgpu::ShaderStage::Fragment;
        texture_entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
        layouts[1] = create_layout(device, texture_entries, 2);
        pipelines = create_pipelines(device, static_cast<wgpu::TextureFormat>(gpu.frame_format()), layouts);
        repeat_sampler = create_sampler(device, wgpu::AddressMode::Repeat);
        clamp_sampler = create_sampler(device, wgpu::AddressMode::ClampToEdge);
        const Rml::byte texel[] = {255, 255, 255, 255};
        white = create_texture(texel, {1, 1});
        const Rml::Vertex corners[] = {{{-1, -1}}, {{1, -1}}, {{1, 1}}, {{-1, 1}}};
        const int corner_indices[] = {0, 1, 2, 0, 2, 3};
        frame_quad = create_geometry({corners, std::size(corners)}, {corner_indices, std::size(corner_indices)});
        create_uniform_buffer(initial_uniform_slots);
    }

    wgpu::Buffer upload(wgpu::BufferUsage usage, const void* data, std::size_t size) const {
        wgpu::BufferDescriptor descriptor;
        descriptor.usage = usage | wgpu::BufferUsage::CopyDst;
        descriptor.size = size;
        auto buffer = device.CreateBuffer(&descriptor);
        queue.WriteBuffer(buffer, 0, data, size);
        return buffer;
    }

    Geometry create_geometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) const {
        Geometry geometry;
        geometry.vertices = upload(wgpu::BufferUsage::Vertex, vertices.data(), vertices.size() * sizeof(Rml::Vertex));
        geometry.indices = upload(wgpu::BufferUsage::Index, indices.data(), indices.size() * sizeof(int));
        geometry.index_count = static_cast<std::uint32_t>(indices.size());
        return geometry;
    }

    wgpu::BindGroup bind_texture(const wgpu::TextureView& view, const wgpu::Sampler& sampler) const {
        wgpu::BindGroupEntry entries[2];
        entries[0].binding = 0;
        entries[0].textureView = view;
        entries[1].binding = 1;
        entries[1].sampler = sampler;
        wgpu::BindGroupDescriptor group;
        group.layout = layouts[1];
        group.entryCount = 2;
        group.entries = entries;
        return device.CreateBindGroup(&group);
    }

    // Returns the bind group of a new RGBA8Unorm texture holding premultiplied pixels.
    wgpu::BindGroup create_texture(const Rml::byte* pixels, Rml::Vector2i size) const {
        const auto w = static_cast<std::uint32_t>(size.x), h = static_cast<std::uint32_t>(size.y);
        wgpu::TextureDescriptor descriptor;
        descriptor.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
        descriptor.size = {w, h, 1};
        descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
        const auto texture = device.CreateTexture(&descriptor);
        wgpu::TexelCopyTextureInfo destination;
        destination.texture = texture;
        wgpu::TexelCopyBufferLayout rows;
        rows.bytesPerRow = w * 4;
        rows.rowsPerImage = h;
        queue.WriteTexture(&destination, pixels, std::size_t{w} * h * 4, &rows, &descriptor.size);
        return bind_texture(texture.CreateView(), repeat_sampler);
    }

    void create_uniform_buffer(std::size_t slots) {
        wgpu::BufferDescriptor descriptor;
        descriptor.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
        descriptor.size = slots * sizeof(DrawUniforms);
        uniform_buffer = device.CreateBuffer(&descriptor);
        uniform_slots = slots;
        wgpu::BindGroupEntry entry;
        entry.binding = 0;
        entry.buffer = uniform_buffer;
        entry.size = uniform_binding_size;
        wgpu::BindGroupDescriptor group;
        group.layout = layouts[0];
        group.entryCount = 1;
        group.entries = &entry;
        uniform_group = device.CreateBindGroup(&group);
    }

    // Adds a draw's uniforms and returns their dynamic offset.
    std::uint32_t add_uniforms(const Rml::Matrix4f& matrix, Rml::Vector2f translation) {
        DrawUniforms slot{};
        std::memcpy(slot.transform, matrix.data(), sizeof slot.transform);
        slot.translation[0] = translation.x;
        slot.translation[1] = translation.y;
        uniforms.push_back(slot);
        if (uniforms.size() > uniform_slots) {
            // The draws recorded so far keep the full buffer, so it receives their uniforms before it is replaced.
            queue.WriteBuffer(uniform_buffer, 0, uniforms.data(), uniform_slots * sizeof(DrawUniforms));
            create_uniform_buffer(uniform_slots * 2);
        }
        return static_cast<std::uint32_t>((uniforms.size() - 1) * sizeof(DrawUniforms));
    }

    // Clamps the scissor region to the frame. Returns false when nothing of the frame remains.
    bool apply_scissor() {
        int left = 0, top = 0, right = width, bottom = height;
        if (scissor_enabled) {
            left = std::clamp(scissor.Left(), 0, width);
            top = std::clamp(scissor.Top(), 0, height);
            right = std::clamp(scissor.Right(), 0, width);
            bottom = std::clamp(scissor.Bottom(), 0, height);
        }
        if (left >= right || top >= bottom) return false;
        pass.SetScissorRect(static_cast<std::uint32_t>(left), static_cast<std::uint32_t>(top),
                static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top));
        return true;
    }

    // Draws with the bound pipeline, inside the scissor that apply_scissor() set.
    void draw(const Geometry& geometry, const Rml::Matrix4f& matrix, Rml::Vector2f translation,
            const wgpu::BindGroup& image) {
        const auto offset = add_uniforms(matrix, translation);
        pass.SetBindGroup(0, uniform_group, 1, &offset);
        pass.SetBindGroup(1, image);
        pass.SetVertexBuffer(0, geometry.vertices);
        pass.SetIndexBuffer(geometry.indices, wgpu::IndexFormat::Uint32);
        pass.DrawIndexed(geometry.index_count);
    }

    // Binds the pipeline for geometry, which tests the stencil while the clip mask is enabled.
    void bind_geometry_pipeline() {
        pass.SetPipeline(clip_mask_enabled ? pipelines.clipped[stencil_reference == 2 ? 1 : 0] : pipelines.unclipped);
        pass.SetStencilReference(stencil_reference);
    }

    void open_pass(wgpu::LoadOp load) {
        wgpu::RenderPassColorAttachment color;
        color.view = target;
        color.loadOp = load;
        color.storeOp = wgpu::StoreOp::Store;
        color.clearValue = {0, 0, 0, 1};
        wgpu::RenderPassDepthStencilAttachment mask;
        mask.view = stencil_view;
        mask.stencilLoadOp = wgpu::LoadOp::Clear;
        mask.stencilStoreOp = wgpu::StoreOp::Discard;
        mask.stencilClearValue = 0;
        wgpu::RenderPassDescriptor descriptor;
        descriptor.colorAttachmentCount = 1;
        descriptor.colorAttachments = &color;
        descriptor.depthStencilAttachment = &mask;
        pass = encoder.BeginRenderPass(&descriptor);
        bind_geometry_pipeline();
    }

    void begin(const GpuFrame& frame) {
        width = frame.width;
        height = frame.height;
        projection = frame_projection(width, height);
        transform = projection;
        scissor_enabled = false;
        clip_mask_enabled = false;
        stencil_reference = 0;
        layers = 0;
        uniforms.clear();
        target = wgpu::Texture(frame.texture).CreateView();
        const auto w = static_cast<std::uint32_t>(width), h = static_cast<std::uint32_t>(height);
        if (!stencil || stencil.GetWidth() != w || stencil.GetHeight() != h) {
            wgpu::TextureDescriptor descriptor;
            descriptor.usage = wgpu::TextureUsage::RenderAttachment;
            descriptor.size = {w, h, 1};
            descriptor.format = wgpu::TextureFormat::Stencil8;
            stencil = device.CreateTexture(&descriptor);
            stencil_view = stencil.CreateView();
        }
        encoder = device.CreateCommandEncoder();
        open_pass(wgpu::LoadOp::Load);
    }

    void end() {
        pass.End();
        pass = nullptr;
        if (!uniforms.empty())
            queue.WriteBuffer(uniform_buffer, 0, uniforms.data(), uniforms.size() * sizeof(DrawUniforms));
        const auto commands = encoder.Finish();
        encoder = nullptr;
        target = nullptr;
        queue.Submit(1, &commands);
    }

    // Logs the first use of each kind of rendering that the backend does not support, and returns a null handle.
    std::uintptr_t unsupported(const char* kind) {
        if (warned.insert(kind).second)
            Rml::Log::Message(Rml::Log::LT_WARNING, "DawnBackend does not support %s", kind);
        return 0;
    }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
            Rml::Span<const int> indices) override {
        geometries.emplace(next_handle, create_geometry(vertices, indices));
        return next_handle++;
    }

    void RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
            Rml::TextureHandle texture) override {
        if (!pass || layers > 0) return;
        const auto geometry = geometries.find(handle);
        if (geometry == geometries.end()) return;
        const wgpu::BindGroup* image = &white;
        if (texture) {
            const auto found = textures.find(texture);
            if (found == textures.end()) return;
            image = &found->second.group;
        }
        if (apply_scissor()) draw(geometry->second, transform, translation, *image);
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle handle) override { geometries.erase(handle); }

    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override {
        auto* files = Rml::GetFileInterface();
        const auto file = files ? files->Open(source) : Rml::FileHandle{};
        if (!file) return 0;
        std::vector<Rml::byte> bytes(files->Length(file));
        bytes.resize(files->Read(bytes.data(), bytes.size(), file));
        files->Close(file);
        const auto image = decode_tga(bytes);
        if (!image) {
            Rml::Log::Message(Rml::Log::LT_WARNING, "DawnBackend reads only uncompressed 24- and 32-bit TGA files: %s",
                    source.c_str());
            return 0;
        }
        dimensions = image->size;
        return GenerateTexture(image->pixels, image->size);
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i size) override {
        if (size.x <= 0 || size.y <= 0 || static_cast<std::uint32_t>(size.x) > max_texture_dimension ||
                static_cast<std::uint32_t>(size.y) > max_texture_dimension ||
                source.size() != static_cast<std::size_t>(size.x) * size.y * 4) return 0;
        textures.emplace(next_handle, BoundTexture{create_texture(source.data(), size), {}});
        return next_handle++;
    }

    void ReleaseTexture(Rml::TextureHandle texture) override { textures.erase(texture); }
    void EnableScissorRegion(bool enable) override { scissor_enabled = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override { scissor = region; }

    void EnableClipMask(bool enable) override {
        clip_mask_enabled = enable;
        if (pass) bind_geometry_pipeline();
    }

    // Ports RenderInterface_GL3::RenderToClipMask. Set resets the stencil to 0 and marks its geometry 1, and
    // SetInverse resets it to 1 and marks its geometry 0, so that geometry then draws where the stencil is 1.
    // Intersect alternates two bits: clear the next, then set it only where the previous mask covers the geometry.
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle handle,
            Rml::Vector2f translation) override {
        const bool intersect = operation == Rml::ClipMaskOperation::Intersect;
        const int previous = stencil_reference == 2 ? 1 : 0;
        stencil_reference = intersect ? (1u << (1 - previous)) : 1;
        if (!pass) return;
        if (!apply_scissor()) return bind_geometry_pipeline();
        if (intersect) {
            pass.SetPipeline(pipelines.clear[1 - previous]);
            pass.SetStencilReference(0);
            draw(frame_quad, Rml::Matrix4f::Identity(), {}, white);
            pass.SetPipeline(pipelines.intersect[previous]);
            // The read mask tests only the previous bit, and Replace writes only the next bit.
            pass.SetStencilReference((1u << previous) | stencil_reference);
        } else {
            // WebGPU cannot clear the stencil inside a pass, so a frame quad resets it inside the scissor.
            const std::uint32_t mark = operation == Rml::ClipMaskOperation::Set ? 1 : 0;
            pass.SetPipeline(pipelines.replace);
            pass.SetStencilReference(1 - mark);
            draw(frame_quad, Rml::Matrix4f::Identity(), {}, white);
            pass.SetStencilReference(mark);
        }
        const auto geometry = geometries.find(handle);
        if (geometry != geometries.end()) draw(geometry->second, transform, translation, white);
        bind_geometry_pipeline();
    }

    void SetTransform(const Rml::Matrix4f* matrix) override {
        transform = matrix ? projection * *matrix : projection;
    }

    Rml::LayerHandle PushLayer() override {
        ++layers;
        return unsupported("layers");
    }
    void CompositeLayers(Rml::LayerHandle, Rml::LayerHandle, Rml::BlendMode,
            Rml::Span<const Rml::CompiledFilterHandle>) override {
        unsupported("layers");
    }
    void PopLayer() override {
        unsupported("layers");
        if (layers > 0) --layers;
    }
    // RmlUi keeps the saved texture, so a box-shadow's texture callback runs once, and its quad draws transparent
    // pixels.
    Rml::TextureHandle SaveLayerAsTexture() override {
        unsupported("layers");
        const Rml::byte transparent[4] = {};
        return GenerateTexture({transparent, 4}, {1, 1});
    }
    Rml::CompiledFilterHandle SaveLayerAsMaskImage() override { return unsupported("layers"); }
    Rml::CompiledFilterHandle CompileFilter(const Rml::String&, const Rml::Dictionary&) override {
        return unsupported("filters");
    }
    Rml::CompiledShaderHandle CompileShader(const Rml::String&, const Rml::Dictionary&) override {
        return unsupported("shaders");
    }
    void RenderShader(Rml::CompiledShaderHandle, Rml::CompiledGeometryHandle, Rml::Vector2f,
            Rml::TextureHandle) override {
        unsupported("shaders");
    }
};

DawnBackend::DawnBackend(GpuDevice& gpu) : impl_(std::make_unique<Impl>(gpu)) {}

DawnBackend::~DawnBackend() = default;

Rml::RenderInterface& DawnBackend::render_interface() { return *impl_; }

void DawnBackend::begin_frame(int width, int height) {
    const auto& frame = impl_->gpu.frame();
    if (!frame.texture) throw std::logic_error("DawnBackend::begin_frame needs an active GpuDevice frame");
    if (width != frame.width || height != frame.height)
        throw std::invalid_argument("The DawnBackend frame size differs from the GpuDevice frame");
    impl_->begin(frame);
}

void DawnBackend::end_frame() {
    if (impl_->pass) impl_->end();
}

void DawnBackend::clear() {
    auto& impl = *impl_;
    if (!impl.pass) return;
    impl.pass.End();
    impl.open_pass(wgpu::LoadOp::Clear);
}

bool DawnBackend::supports_layers() const { return false; }

std::uintptr_t DawnBackend::register_texture(WGPUTexture texture) {
    auto& impl = *impl_;
    const wgpu::Texture wrapped(texture);
    const auto format = wrapped ? wrapped.GetFormat() : wgpu::TextureFormat::Undefined;
    if ((format != wgpu::TextureFormat::RGBA8Unorm && format != wgpu::TextureFormat::BGRA8Unorm) ||
            !(wrapped.GetUsage() & wgpu::TextureUsage::TextureBinding))
        throw std::invalid_argument(
                "register_texture needs an RGBA8Unorm or BGRA8Unorm texture with TextureBinding usage");
    const auto group = impl.bind_texture(wrapped.CreateView(), impl.clamp_sampler);
    impl.textures.emplace(impl.next_handle, BoundTexture{group, wrapped});
    return impl.next_handle++;
}

bool DawnBackend::release_texture(std::uintptr_t handle) {
    auto& textures = impl_->textures;
    const auto found = textures.find(handle);
    if (found == textures.end() || !found->second.registered) return false;
    textures.erase(found);
    return true;
}

}
