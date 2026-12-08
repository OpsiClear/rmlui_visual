#include "scene_renderer_impl.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace viewport_detail;

SceneRenderer::Impl::GpuMesh SceneRenderer::Impl::upload_cpu_mesh(const CpuMesh& cpu, bool with_wireframe) const {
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

SceneRenderer::Impl::GpuLineSet SceneRenderer::Impl::upload_cpu_lines(const std::vector<LineVertex>& lines, const Aabb& bounds) const {
    GpuLineSet gpu;
    gpu.bounds = bounds;
    if (lines.empty()) return gpu;
    gpu.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, lines.data(),
        lines.size() * sizeof(LineVertex));
    gpu.vertex_count = static_cast<std::uint32_t>(lines.size());
    return gpu;
}

const SceneRenderer::Impl::GpuTextureQuad* SceneRenderer::Impl::get_or_upload_image(std::string_view key, const std::function<DecodedImage()>& decode) {
    if (const auto found = texture_cache.find(std::string(key)); found != texture_cache.end()) return &found->second;
    if (texture_cache.size() >= max_gpu_cache_entries) clear_texture_cache();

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

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_primitive_mesh(std::string_view type, bool flat_shading, bool wireframe) const {
    const std::string key = std::string(type) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
    if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
    CpuMesh cpu;
    if (type == cube_object_type || type == box_object_type) cpu = build_unit_cube_mesh();
    else return nullptr;
    auto [inserted, _] = mesh_cache.emplace(key, upload_cpu_mesh(cpu, wireframe));
    return &inserted->second;
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_icosphere_mesh(int subdivisions, bool flat_shading, bool wireframe) const {
    const int clamped = std::max(0, std::min(5, subdivisions));
    const std::string key = "ico:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
    if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
    auto [inserted, _] = mesh_cache.emplace(key,
        upload_cpu_mesh(build_icosphere_mesh(clamped, flat_shading), wireframe));
    return &inserted->second;
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_cylinder_mesh(int radial_segments, bool flat_shading, bool wireframe) const {
    const int clamped = std::max(3, std::min(128, radial_segments));
    const std::string key = "cyl:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
    if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
    auto [inserted, _] = mesh_cache.emplace(key,
        upload_cpu_mesh(build_cylinder_mesh(clamped, flat_shading), wireframe));
    return &inserted->second;
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_user_mesh(std::string_view id, bool flat_shading, bool wireframe) const {
    const auto* v_blob = get_blob(effective_get(id, "vertices"));
    const auto* f_blob = get_blob(effective_get(id, "faces"));
    if (!v_blob || !f_blob) return nullptr;
    const auto* n_blob = get_blob(effective_get(id, "normals"));
    const auto* c_blob = get_blob(effective_get(id, "colors"));
    const std::string key = "mesh:" + v_blob->hash + ":" + f_blob->hash + ":" +
        (n_blob ? n_blob->hash : "") + ":" + (c_blob ? c_blob->hash : "") + ":" +
        (flat_shading ? "1" : "0") + ":" + (wireframe ? "1" : "0");
    if (const auto it = mesh_cache.find(key); it != mesh_cache.end()) return &it->second;
    if (mesh_cache.size() >= max_gpu_cache_entries) mesh_cache.clear();
    const CpuMesh cpu = build_user_mesh(*v_blob, *f_blob, n_blob, c_blob, flat_shading);
    auto [inserted, _] = mesh_cache.emplace(key, upload_cpu_mesh(cpu, wireframe));
    return &inserted->second;
}

const SceneRenderer::Impl::GpuGlbAsset* SceneRenderer::Impl::get_glb_asset(std::string_view id) const {
    const auto* data_blob = get_blob(effective_get(id, "data"));
    if (!data_blob) return nullptr;
    const std::string key = "glb:" + data_blob->hash;
    if (const auto it = glb_cache.find(key); it != glb_cache.end()) return &it->second;
    if (glb_cache.size() >= max_gpu_cache_entries) glb_cache.clear();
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

const SceneRenderer::Impl::GpuPointSet* SceneRenderer::Impl::get_point_cloud(std::string_view id) const {
    const auto* p_blob = get_blob(effective_get(id, "points"));
    if (!p_blob) return nullptr;
    const auto* c_blob = get_blob(effective_get(id, "colors"));
    const std::string key = "pc:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
    if (const auto it = point_cache.find(key); it != point_cache.end()) return &it->second;
    if (point_cache.size() >= max_gpu_cache_entries) point_cache.clear();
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

const SceneRenderer::Impl::GpuSplatSet* SceneRenderer::Impl::get_gaussian_splats(std::string_view id) const {
    const auto* centers = get_blob(effective_get(id, "centers"));
    const auto* rgbs = get_blob(effective_get(id, "rgbs"));
    const auto* opacities = get_blob(effective_get(id, "opacities"));
    const auto* covariances = get_blob(effective_get(id, "covariances"));
    if (!centers || !rgbs || !opacities || !covariances) return nullptr;
    const std::string key = "splats:" + centers->hash + ":" + rgbs->hash + ":" + opacities->hash + ":" +
        covariances->hash;
    if (const auto it = splat_cache.find(key); it != splat_cache.end()) return &it->second;
    if (splat_cache.size() >= max_gpu_cache_entries) splat_cache.clear();
    if (const auto it = splat_cache.find(key); it != splat_cache.end()) return &it->second;
    GpuSplatSet gpu;
    gpu.cpu_splats = extract_gaussian_splats(*centers, *rgbs, *opacities, *covariances, gpu.bounds);
    auto [inserted, _] = splat_cache.emplace(key, std::move(gpu));
    return &inserted->second;
}

const SceneRenderer::Impl::GpuLineSet* SceneRenderer::Impl::get_lines_for_object(std::string_view id, std::string_view type) const {
    if (type == line_segments_object_type) {
        const auto* p_blob = get_blob(effective_get(id, "points"));
        if (!p_blob) return nullptr;
        const auto* c_blob = get_blob(effective_get(id, "colors"));
        const std::string key = "ls:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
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
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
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
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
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
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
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
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
        Aabb bounds;
        const auto lines = build_camera_frustum_lines(fov, aspect, scale, {1.f, 1.f, 1.f, 1.f}, bounds);
        auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
        return &inserted->second;
    }
    if (type == frame_object_type) {
        const double axes_length = get_real(effective_get(id, "axes_length"), 0.5);
        const std::string key = "frame:" + std::to_string(axes_length);
        if (const auto it = line_cache.find(key); it != line_cache.end()) return &it->second;
        if (line_cache.size() >= max_gpu_cache_entries) line_cache.clear();
        Aabb bounds{{-axes_length, -axes_length, -axes_length}, {axes_length, axes_length, axes_length}, true};
        const auto lines = build_frame_axes_lines(axes_length);
        auto [inserted, _] = line_cache.emplace(key, upload_cpu_lines(lines, bounds));
        return &inserted->second;
    }
    return nullptr;
}

} // namespace rmlui_visual
