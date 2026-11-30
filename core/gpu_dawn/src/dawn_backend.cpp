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
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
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

wgpu::RenderPipeline create_pipeline(const wgpu::Device& device, wgpu::TextureFormat format,
        const wgpu::BindGroupLayout (&layouts)[2]) {
    wgpu::ShaderSourceWGSL source;
    source.code = geometry_shader;
    wgpu::ShaderModuleDescriptor module_descriptor;
    module_descriptor.nextInChain = &source;
    const auto module = device.CreateShaderModule(&module_descriptor);
    wgpu::PipelineLayoutDescriptor layout;
    layout.bindGroupLayoutCount = 2;
    layout.bindGroupLayouts = layouts;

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
    wgpu::ColorTargetState target;
    target.format = format;
    target.blend = &blend;
    wgpu::FragmentState fragment;
    fragment.module = module;
    fragment.entryPoint = "fragment_main";
    fragment.targetCount = 1;
    fragment.targets = &target;

    // Every pass has a stencil attachment for clip masks. Geometry neither tests nor writes it.
    wgpu::StencilFaceState keep;
    keep.compare = wgpu::CompareFunction::Always;
    keep.failOp = wgpu::StencilOperation::Keep;
    keep.depthFailOp = wgpu::StencilOperation::Keep;
    keep.passOp = wgpu::StencilOperation::Keep;
    wgpu::DepthStencilState stencil;
    stencil.format = wgpu::TextureFormat::Stencil8;
    stencil.depthWriteEnabled = wgpu::OptionalBool::False;
    stencil.depthCompare = wgpu::CompareFunction::Always;
    stencil.stencilFront = keep;
    stencil.stencilBack = keep;

    wgpu::RenderPipelineDescriptor descriptor;
    descriptor.label = "DawnBackend geometry";
    descriptor.layout = device.CreatePipelineLayout(&layout);
    descriptor.vertex.module = module;
    descriptor.vertex.entryPoint = "vertex_main";
    descriptor.vertex.bufferCount = 1;
    descriptor.vertex.buffers = &vertices;
    descriptor.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
    descriptor.depthStencil = &stencil;
    descriptor.fragment = &fragment;
    return device.CreateRenderPipeline(&descriptor);
}

}

struct DawnBackend::Impl final : Rml::RenderInterface {
    GpuDevice& gpu;
    wgpu::Device device;
    wgpu::Queue queue;
    // Group 0 holds a draw's uniforms and group 1 its texture, as in geometry_shader.
    wgpu::BindGroupLayout layouts[2];
    wgpu::RenderPipeline pipeline;
    // RmlUi's textures repeat, as in its OpenGL renderer, because tiled decorators scale texture coordinates past 1.
    wgpu::Sampler repeat_sampler;
    // Bound for untextured geometry, so that one shader draws both kinds.
    wgpu::BindGroup white;
    std::unordered_map<Rml::CompiledGeometryHandle, Geometry> geometries;
    std::unordered_map<Rml::TextureHandle, wgpu::BindGroup> textures;
    std::uintptr_t next_handle = 1;
    wgpu::Buffer uniform_buffer;
    wgpu::BindGroup uniform_group;
    std::size_t uniform_slots = 0;
    // The current frame's draws. They are uploaded before the frame is submitted.
    std::vector<DrawUniforms> uniforms;
    wgpu::Texture stencil;
    wgpu::TextureView stencil_view;
    // Set between begin_frame() and end_frame().
    wgpu::TextureView target;
    wgpu::CommandEncoder encoder;
    wgpu::RenderPassEncoder pass;
    int width = 0, height = 0;
    Rml::Matrix4f projection = Rml::Matrix4f::Identity(), transform = Rml::Matrix4f::Identity();
    bool scissor_enabled = false;
    Rml::Rectanglei scissor;

    explicit Impl(GpuDevice& owner) : gpu(owner), device(owner.device()), queue(owner.queue()) {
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
        pipeline = create_pipeline(device, static_cast<wgpu::TextureFormat>(gpu.frame_format()), layouts);
        repeat_sampler = create_sampler(device, wgpu::AddressMode::Repeat);
        const Rml::byte texel[] = {255, 255, 255, 255};
        white = create_texture(texel, {1, 1});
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
        wgpu::BindGroupEntry entries[2];
        entries[0].binding = 0;
        entries[0].textureView = texture.CreateView();
        entries[1].binding = 1;
        entries[1].sampler = repeat_sampler;
        wgpu::BindGroupDescriptor group;
        group.layout = layouts[1];
        group.entryCount = 2;
        group.entries = entries;
        return device.CreateBindGroup(&group);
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
    std::uint32_t add_uniforms(Rml::Vector2f translation) {
        DrawUniforms draw{};
        std::memcpy(draw.transform, transform.data(), sizeof draw.transform);
        draw.translation[0] = translation.x;
        draw.translation[1] = translation.y;
        uniforms.push_back(draw);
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
        pass.SetPipeline(pipeline);
    }

    void begin(const GpuFrame& frame) {
        width = frame.width;
        height = frame.height;
        projection = frame_projection(width, height);
        transform = projection;
        scissor_enabled = false;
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

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
            Rml::Span<const int> indices) override {
        Geometry geometry;
        geometry.vertices = upload(wgpu::BufferUsage::Vertex, vertices.data(), vertices.size() * sizeof(Rml::Vertex));
        geometry.indices = upload(wgpu::BufferUsage::Index, indices.data(), indices.size() * sizeof(int));
        geometry.index_count = static_cast<std::uint32_t>(indices.size());
        geometries.emplace(next_handle, std::move(geometry));
        return next_handle++;
    }

    void RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
            Rml::TextureHandle texture) override {
        if (!pass) return;
        const auto geometry = geometries.find(handle);
        if (geometry == geometries.end()) return;
        const wgpu::BindGroup* image = &white;
        if (texture) {
            const auto found = textures.find(texture);
            if (found == textures.end()) return;
            image = &found->second;
        }
        if (!apply_scissor()) return;
        const auto offset = add_uniforms(translation);
        pass.SetBindGroup(0, uniform_group, 1, &offset);
        pass.SetBindGroup(1, *image);
        pass.SetVertexBuffer(0, geometry->second.vertices);
        pass.SetIndexBuffer(geometry->second.indices, wgpu::IndexFormat::Uint32);
        pass.DrawIndexed(geometry->second.index_count);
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
        if (size.x <= 0 || size.y <= 0 || source.size() != static_cast<std::size_t>(size.x) * size.y * 4) return 0;
        textures.emplace(next_handle, create_texture(source.data(), size));
        return next_handle++;
    }

    void ReleaseTexture(Rml::TextureHandle texture) override { textures.erase(texture); }
    void EnableScissorRegion(bool enable) override { scissor_enabled = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override { scissor = region; }

    void SetTransform(const Rml::Matrix4f* matrix) override {
        transform = matrix ? projection * *matrix : projection;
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

}
