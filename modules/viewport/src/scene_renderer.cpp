#include "scene_renderer_impl.hpp"
#include "viewport_stats.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

using namespace viewport_detail;

SceneRenderer::Impl::Impl(GpuDevice& gpu, const EvaluatedView& scene, const Selection& selected, const std::array<double, 4>& clear)
    : device(gpu.device()), queue(gpu.queue()), view(&scene), worlds(std::make_unique<WorldMatrices>(scene)),
    selection(selected), clear_color(clear), active_clear_color(clear) {
    wgpu::Limits limits{};
    if (device.GetLimits(&limits) == wgpu::Status::Success) {
        if (limits.maxTextureDimension2D > 0) max_texture_dim_2d = limits.maxTextureDimension2D;
        if (limits.maxBufferSize > 0) max_buffer_size = limits.maxBufferSize;
    }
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

SceneRenderer::Impl::~Impl() { clear_texture_cache(); }

void SceneRenderer::Impl::clear_texture_cache() {
    for (auto& [key, tex] : texture_cache) {
        if (tex.texture) tex.texture.Destroy();
    }
    texture_cache.clear();
    texture_cache_bytes = 0;
}

void SceneRenderer::Impl::create_object_uniform_buffer(std::size_t slots) {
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

const wgpu::TextureView& SceneRenderer::Impl::depth_for(int width, int height) {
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

SceneRenderer::SceneRenderer(GpuDevice& gpu, const EvaluatedView& view, const Selection& selection,
        const std::array<double, 4>& clear_color)
    : impl_(std::make_unique<Impl>(gpu, view, selection, clear_color)) {}

SceneRenderer::~SceneRenderer() = default;

void SceneRenderer::use_view(const EvaluatedView& view) {
    auto& impl = *impl_;
    if (&view == impl.view) return;
    impl.view = &view;
    impl.worlds = std::make_unique<WorldMatrices>(view);
    impl.drawn.clear();
    impl.drawn_valid = false;
}

void SceneRenderer::set_stream_overrides(const StreamOverrides* overrides, std::uint64_t revision) {
    auto& impl = *impl_;
    impl.stream_overrides = overrides;
    if (revision != impl.stream_revision) {
        impl.stream_revision = revision;
        impl.drawn_valid = false;
    }
}

void SceneRenderer::set_clear_color(const std::array<double, 4>& color) { impl_->clear_color = color; }

void SceneRenderer::Impl::prepare_controls(const ViewControls& controls, const std::array<float, 16>& projection) {
    if (!controls.grid && !controls.axes && !controls.orbit_origin() && controls.lines.empty() &&
            controls.faces.empty()) return;
    ObjectUniforms u{};
    std::copy(projection.begin(), projection.end(), u.clip);
    std::fill_n(u.color, 4, 1.f);
    editor_offset = push_uniforms(u);
    if (controls.grid && !grid.vertices) {
        Aabb bounds;
        constexpr float light = 136.f / 255, dark = 68.f / 255;
        const auto lines = build_grid_lines(20, 20, "xz", {dark, dark, dark, .4f}, 1,
            {light, light, light, .4f}, 20, bounds);
        grid = upload_cpu_lines(lines, bounds);
    }
    if (controls.orbit_origin()) {
        if (!orbit_grid.vertices) {
            Aabb bounds;
            const auto lines = build_grid_lines(20, 20, "xz", {1, .8f, 1, .5f}, 1,
                {1, 170.f / 255, 1, .5f}, 20, bounds);
            orbit_grid = upload_cpu_lines(lines, bounds);
        }
        // Translate only this guide, leaving the world grid and the handles in world coordinates.
        const auto& p = controls.frame.pivot;
        for (int i = 0; i < 4; ++i)
            u.clip[12 + i] = static_cast<float>(projection[i] * p.x + projection[4 + i] * p.y +
                projection[8 + i] * p.z + projection[12 + i]);
        orbit_offset = push_uniforms(u);
    }
    if (controls.axes && !axes.vertices) {
        const LineVertex vertices[] = {
            {{0, 0, 0}, {1, 0, 0, 1}}, {{1, 0, 0}, {1, .8f, 0, 1}},
            {{0, 0, 0}, {0, 1, 0, 1}}, {{0, 1, 0}, {.8f, 1, 0, 1}},
            {{0, 0, 0}, {0, 0, 1, 1}}, {{0, 0, 1}, {0, .8f, 1, 1}},
        };
        axes.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, vertices, sizeof(vertices));
        axes.vertex_count = std::size(vertices);
    }
    const auto lines = controls.lines.size() * sizeof(LineVertex);
    const auto faces = controls.faces.size() * sizeof(LineVertex);
    if (!lines && !faces) return;
    if (!handles || handles.GetSize() < lines + faces)
        handles = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, nullptr, lines + faces);
    if (lines) queue.WriteBuffer(handles, 0, controls.lines.data(), lines);
    if (faces) queue.WriteBuffer(handles, lines, controls.faces.data(), faces);
}

void SceneRenderer::render(WGPUTexture target, const ViewportCamera& camera, int width, int height) {
    render_editor(target, camera, width, height, nullptr);
}

void SceneRenderer::render_editor(WGPUTexture target, const ViewportCamera& camera, int width, int height,
        ViewControls* controls, ViewportStats* stats) {
    if (!target || width <= 0 || height <= 0) return;
    if (stats) stats->begin_frame();
    impl_->collect(camera, width, height, Impl::Pass::Display, controls);
    draw(target, width, height, controls, stats);
    ++impl_->frames;
    if (stats) stats->submitted();
}

std::vector<std::uint8_t> SceneRenderer::capture(GpuDevice& gpu, ViewportView& view, bool include_selection) {
    const int width = view.texture_width(), height = view.texture_height();
    if (width <= 0 || height <= 0)
        throw std::invalid_argument("Scene capture requires positive dimensions");
    // Unlike document layers, editor overlays vary between split views.
    if (!view.grid_visible() && !view.axes_visible() && view.tool() == ViewportTool::Select &&
            !impl_->labels_drawn && (include_selection || !impl_->selection_drawn))
        return gpu.read_pixels(view.texture(), 0, 0, width, height);

    wgpu::TextureDescriptor descriptor;
    descriptor.label = "Scene capture";
    descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
    descriptor.size = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
    descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
    const auto target = impl_->device.CreateTexture(&descriptor);
    impl_->collect(view.camera(), width, height, include_selection ? Impl::Pass::Capture : Impl::Pass::CleanCapture);
    draw(target.Get(), width, height);
    return gpu.read_pixels(target.Get(), 0, 0, width, height);
}

void SceneRenderer::draw(WGPUTexture target, int width, int height, const ViewControls* controls, ViewportStats* stats) {
    auto& impl = *impl_;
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

    const auto draw_mesh = [&](const Impl::MeshDrawCmd& cmd) {
        pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
        pass.SetVertexBuffer(0, cmd.vertices);
        pass.SetIndexBuffer(cmd.indices, wgpu::IndexFormat::Uint32);
        pass.DrawIndexed(cmd.index_count);
        if (stats) stats->triangles(cmd.vertices.Get(), cmd.index_count / 3);
    };
    const auto draw_quads = [&](const auto& quads, const wgpu::RenderPipeline& pipeline) {
        if (quads.empty()) return;
        pass.SetPipeline(pipeline);
        pass.SetVertexBuffer(0, impl.textured_quad_buffer);
        for (const auto& cmd : quads) {
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetBindGroup(2, cmd.texture_group);
            pass.Draw(6);
            if (stats) stats->triangles(impl.textured_quad_buffer.Get(), 2, cmd.texture_group.Get());
        }
    };

    // 1. Opaque meshes
    for (const auto& cmd : impl.opaque_meshes) {
        if (!cmd.vertices || !cmd.indices || cmd.index_count == 0) continue;
        if (cmd.double_sided) pass.SetPipeline(impl.pipelines.mesh_double_opaque);
        else pass.SetPipeline(cmd.mirrored ? impl.pipelines.mesh_cw : impl.pipelines.mesh_ccw);
        draw_mesh(cmd);
    }

    // 2. Colored lines
    if (!impl.line_draws.empty()) {
        pass.SetPipeline(impl.pipelines.line);
        for (const auto& cmd : impl.line_draws) {
            if (!cmd.vertices || cmd.vertex_count == 0) continue;
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetVertexBuffer(0, cmd.vertices);
            pass.Draw(cmd.vertex_count);
            if (stats) stats->lines(cmd.vertices.Get(), cmd.vertex_count / 2);
        }
    }

    // 3. Point clouds
    if (!impl.point_draws.empty()) {
        pass.SetPipeline(impl.pipelines.point);
        pass.SetVertexBuffer(0, impl.billboard_quad_buffer);
        for (const auto& cmd : impl.point_draws) {
            if (!cmd.instances || cmd.instance_count == 0) continue;
            pass.SetBindGroup(1, impl.object_group, 1, &cmd.uniform_offset);
            pass.SetVertexBuffer(1, cmd.instances);
            pass.Draw(6, cmd.instance_count);
            if (stats) stats->points(cmd.instances.Get(), cmd.instance_count);
        }
    }

    // 4. Depth-tested textured quads (image, frustum image, depth-tested labels)
    draw_quads(impl.depth_quads, impl.pipelines.quad_depth);

    // 5. Alpha-blended meshes (sorted back-to-front)
    if (!impl.alpha_meshes.empty()) {
        pass.SetPipeline(impl.pipelines.mesh_double_alpha);
        for (const auto& cmd : impl.alpha_meshes) {
            if (!cmd.vertices || !cmd.indices || cmd.index_count == 0) continue;
            draw_mesh(cmd);
        }
    }

    // 6. Depth-sorted Gaussian splats
    if (!impl.sorted_splats.empty() && impl.splat_instance_buffer) {
        const std::uint32_t zero_offset = 0;
        pass.SetPipeline(impl.pipelines.splat);
        pass.SetBindGroup(1, impl.object_group, 1, &zero_offset);
        pass.SetVertexBuffer(0, impl.billboard_quad_buffer);
        pass.SetVertexBuffer(1, impl.splat_instance_buffer);
        const auto instances = static_cast<std::uint32_t>(impl.sorted_splats.size());
        pass.Draw(6, instances);
        if (stats) stats->points(impl.splat_instance_buffer.Get(), instances);
    }

    if (controls && (controls->grid || controls->axes || controls->orbit_origin())) {
        pass.SetPipeline(impl.pipelines.guide);
        const auto render = [&](const GpuLineSet& guide) {
            pass.SetVertexBuffer(0, guide.vertices);
            pass.Draw(4, guide.vertex_count / 2);
            if (stats) stats->triangles(guide.vertices.Get(), guide.vertex_count);
        };
        if (controls->grid || controls->axes) {
            pass.SetBindGroup(1, impl.object_group, 1, &impl.editor_offset);
            if (controls->grid) render(impl.grid);
            if (controls->axes) render(impl.axes);
        }
        if (controls->orbit_origin()) {
            pass.SetBindGroup(1, impl.object_group, 1, &impl.orbit_offset);
            render(impl.orbit_grid);
        }
    }

    // 7. Overlay labels (depth_test: false)
    draw_quads(impl.overlay_quads, impl.pipelines.quad_nodepth);

    if (controls && (!controls->lines.empty() || !controls->faces.empty())) {
        pass.SetBindGroup(1, impl.object_group, 1, &impl.editor_offset);
        pass.SetVertexBuffer(0, impl.handles);
        const auto lines = static_cast<std::uint32_t>(controls->lines.size());
        if (!controls->faces.empty()) {
            pass.SetPipeline(impl.pipelines.handle_face);
            const auto faces = static_cast<std::uint32_t>(controls->faces.size());
            pass.Draw(faces, 1, lines);
            if (stats) stats->triangles(impl.handles.Get(), faces / 3);
        }
        if (lines) {
            pass.SetPipeline(impl.pipelines.handle_line);
            pass.Draw(4, lines / 2);
            if (stats) stats->triangles(impl.handles.Get(), lines);
        }
    }

    pass.End();
    const auto commands = encoder.Finish();
    impl.queue.Submit(1, &commands);
}

std::uint64_t SceneRenderer::render_count() const { return impl_->frames; }

std::optional<std::string> SceneRenderer::pick(const ViewportCamera& camera, int width, int height, float x,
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

std::vector<std::string> SceneRenderer::pick_rect(const ViewportCamera& camera, int width, int height,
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
