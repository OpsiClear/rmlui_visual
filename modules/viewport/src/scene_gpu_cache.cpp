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
    const std::size_t vert_bytes = cpu.vertices.size() * sizeof(MeshVertex);
    const std::size_t idx_bytes = cpu.indices.size() * sizeof(std::uint32_t);
    gpu.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, cpu.vertices.data(), vert_bytes,
        max_buffer_size);
    gpu.indices = upload_buffer(device, queue, wgpu::BufferUsage::Index, cpu.indices.data(), idx_bytes,
        max_buffer_size);
    if (!gpu.vertices || !gpu.indices) return {};
    gpu.index_count = static_cast<std::uint32_t>(cpu.indices.size());
    gpu.bytes = vert_bytes + idx_bytes;
    if (with_wireframe) {
        const auto wire = build_wireframe_lines(cpu);
        if (!wire.empty()) {
            const std::size_t wire_bytes = wire.size() * sizeof(LineVertex);
            gpu.wireframe_vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, wire.data(), wire_bytes,
                max_buffer_size);
            if (gpu.wireframe_vertices) {
                gpu.wireframe_count = static_cast<std::uint32_t>(wire.size());
                gpu.bytes += wire_bytes;
            }
        }
    }
    return gpu;
}

SceneRenderer::Impl::GpuLineSet SceneRenderer::Impl::upload_cpu_lines(const std::vector<LineVertex>& lines, const Aabb& bounds) const {
    GpuLineSet gpu;
    gpu.bounds = bounds;
    if (lines.empty()) return gpu;
    const std::size_t line_bytes = lines.size() * sizeof(LineVertex);
    gpu.vertices = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, lines.data(), line_bytes, max_buffer_size);
    if (!gpu.vertices) return {};
    gpu.vertex_count = static_cast<std::uint32_t>(lines.size());
    gpu.bytes = line_bytes;
    return gpu;
}

namespace {

constexpr std::size_t max_gpu_cache_bytes = 512u * 1024 * 1024;

template <typename Cache>
const typename Cache::mapped_type* find_cached(Cache& cache, std::string_view key, std::uint64_t frame) {
    const auto it = cache.find(key);
    if (it == cache.end()) return nullptr;
    it->second.last_used_frame = frame;
    return &it->second;
}

template <typename Cache>
const typename Cache::mapped_type* insert_cached(
        Cache& cache, std::string key, typename Cache::mapped_type value, std::uint64_t frame,
        std::size_t& cache_bytes) {
    const std::size_t incoming = value.bytes;
    while (cache.size() >= max_gpu_cache_entries ||
            (!cache.empty() && cache_bytes + incoming > max_gpu_cache_bytes)) {
        auto victim = cache.end();
        for (auto it = cache.begin(); it != cache.end(); ++it) {
            if (it->second.last_used_frame < frame &&
                    (victim == cache.end() || it->second.last_used_frame < victim->second.last_used_frame))
                victim = it;
        }
        if (victim == cache.end()) break;
        cache_bytes -= std::min(cache_bytes, victim->second.bytes);
        cache.erase(victim);
    }
    value.last_used_frame = frame;
    cache_bytes += incoming;
    auto [inserted, _] = cache.emplace(std::move(key), std::move(value));
    return &inserted->second;
}

} // namespace

const SceneRenderer::Impl::GpuTextureQuad* SceneRenderer::Impl::get_or_upload_image(std::string_view key, const std::function<DecodedImage()>& decode) {
    if (const auto found = texture_cache.find(key); found != texture_cache.end()) {
        found->second.last_used_frame = texture_frame;
        return &found->second;
    }
    constexpr std::size_t max_texture_cache_bytes = 256u * 1024 * 1024;
    const auto erase_tex = [&](auto it) {
        texture_cache_bytes -= std::min(texture_cache_bytes, std::size_t(it->second.width) * it->second.height * 4);
        if (it->second.texture) it->second.texture.Destroy();
        return texture_cache.erase(it);
    };
    if ((texture_cache.size() >= max_gpu_cache_entries || texture_cache_bytes >= max_texture_cache_bytes) &&
            texture_sweep_frame != texture_frame) {
        texture_sweep_frame = texture_frame;
        for (auto it = texture_cache.begin(); it != texture_cache.end();) {
            if (it->second.last_used_frame < texture_frame) it = erase_tex(it);
            else ++it;
        }
    }
    while (texture_cache.size() >= max_gpu_cache_entries * 2 || texture_cache_bytes >= max_texture_cache_bytes) {
        auto victim = texture_cache.end();
        for (auto it = texture_cache.begin(); it != texture_cache.end(); ++it) {
            if (it->second.last_used_frame < texture_frame &&
                    (victim == texture_cache.end() || it->second.last_used_frame < victim->second.last_used_frame))
                victim = it;
        }
        if (victim == texture_cache.end()) break;
        erase_tex(victim);
    }

    const DecodedImage img = decode();
    if (img.width == 0 || img.height == 0 || img.width > max_texture_dim_2d || img.height > max_texture_dim_2d ||
            img.rgba.size() < std::size_t(img.width) * img.height * 4)
        return nullptr;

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
    quad.last_used_frame = texture_frame;
    texture_cache_bytes += std::size_t(img.width) * img.height * 4;
    const auto [it, _] = texture_cache.emplace(std::string(key), std::move(quad));
    return &it->second;
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_primitive_mesh(std::string_view type, bool flat_shading, bool wireframe) const {
    const std::string key = std::string(type) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto* hit = find_cached(mesh_cache, key, texture_frame)) return hit;
    CpuMesh cpu;
    if (type == cube_object_type || type == box_object_type) cpu = build_unit_cube_mesh();
    else return nullptr;
    return insert_cached(mesh_cache, key, upload_cpu_mesh(cpu, wireframe), texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_icosphere_mesh(int subdivisions, bool flat_shading, bool wireframe) const {
    const int clamped = std::max(0, std::min(5, subdivisions));
    const std::string key = "ico:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto* hit = find_cached(mesh_cache, key, texture_frame)) return hit;
    return insert_cached(mesh_cache, key, upload_cpu_mesh(build_icosphere_mesh(clamped, flat_shading), wireframe),
        texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuMesh* SceneRenderer::Impl::get_cylinder_mesh(int radial_segments, bool flat_shading, bool wireframe) const {
    const int clamped = std::max(3, std::min(128, radial_segments));
    const std::string key = "cyl:" + std::to_string(clamped) + ":" + (flat_shading ? "1" : "0") + ":" +
        (wireframe ? "1" : "0");
    if (const auto* hit = find_cached(mesh_cache, key, texture_frame)) return hit;
    return insert_cached(mesh_cache, key, upload_cpu_mesh(build_cylinder_mesh(clamped, flat_shading), wireframe),
        texture_frame, gpu_cache_bytes);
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
    if (const auto* hit = find_cached(mesh_cache, key, texture_frame)) return hit;
    const CpuMesh cpu = build_user_mesh(*v_blob, *f_blob, n_blob, c_blob, flat_shading);
    return insert_cached(mesh_cache, key, upload_cpu_mesh(cpu, wireframe), texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuGlbAsset* SceneRenderer::Impl::get_glb_asset(std::string_view id) const {
    const auto* data_blob = get_blob(effective_get(id, "data"));
    if (!data_blob) return nullptr;
    const std::string key = "glb:" + data_blob->hash;
    if (const auto* hit = find_cached(glb_cache, key, texture_frame)) return hit;
    Aabb bounds;
    const auto cpu_parts = parse_glb_v2(*data_blob, bounds);
    GpuGlbAsset asset;
    asset.bounds = bounds;
    asset.parts.reserve(cpu_parts.size());
    for (const auto& part : cpu_parts) {
        auto uploaded = upload_cpu_mesh(part.mesh, false);
        asset.bytes += uploaded.bytes;
        asset.parts.push_back({part.node_matrix, part.base_color, std::move(uploaded)});
    }
    return insert_cached(glb_cache, key, std::move(asset), texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuPointSet* SceneRenderer::Impl::get_point_cloud(std::string_view id) const {
    const auto* p_blob = get_blob(effective_get(id, "points"));
    if (!p_blob) return nullptr;
    const auto* c_blob = get_blob(effective_get(id, "colors"));
    const std::string key = "pc:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
    if (const auto* hit = find_cached(point_cache, key, texture_frame)) return hit;
    Aabb bounds;
    const auto instances = build_point_cloud_instances(*p_blob, c_blob, {1.f, 1.f, 1.f, 1.f}, bounds);
    GpuPointSet gpu;
    gpu.bounds = bounds;
    gpu.has_colors = c_blob && !c_blob->empty();
    if (!instances.empty()) {
        const std::size_t bytes = instances.size() * sizeof(PointInstance);
        gpu.instances = upload_buffer(device, queue, wgpu::BufferUsage::Vertex, instances.data(), bytes,
            max_buffer_size);
        if (gpu.instances) {
            gpu.instance_count = static_cast<std::uint32_t>(instances.size());
            gpu.bytes = bytes;
        }
    }
    return insert_cached(point_cache, key, std::move(gpu), texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuSplatSet* SceneRenderer::Impl::get_gaussian_splats(std::string_view id) const {
    const auto* centers = get_blob(effective_get(id, "centers"));
    const auto* rgbs = get_blob(effective_get(id, "rgbs"));
    const auto* opacities = get_blob(effective_get(id, "opacities"));
    const auto* covariances = get_blob(effective_get(id, "covariances"));
    if (!centers || !rgbs || !opacities || !covariances) return nullptr;
    const std::string key = "splats:" + centers->hash + ":" + rgbs->hash + ":" + opacities->hash + ":" +
        covariances->hash;
    if (const auto* hit = find_cached(splat_cache, key, texture_frame)) return hit;
    GpuSplatSet gpu;
    gpu.cpu_splats = extract_gaussian_splats(*centers, *rgbs, *opacities, *covariances, gpu.bounds);
    gpu.bytes = gpu.cpu_splats.size() * sizeof(SplatInstance);
    return insert_cached(splat_cache, key, std::move(gpu), texture_frame, gpu_cache_bytes);
}

const SceneRenderer::Impl::GpuLineSet* SceneRenderer::Impl::get_lines_for_object(std::string_view id, std::string_view type) const {
    if (type == line_segments_object_type) {
        const auto* p_blob = get_blob(effective_get(id, "points"));
        if (!p_blob) return nullptr;
        const auto* c_blob = get_blob(effective_get(id, "colors"));
        const std::string key = "ls:" + p_blob->hash + ":" + (c_blob ? c_blob->hash : "");
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds;
        const auto lines = build_line_segments(*p_blob, c_blob, {1.f, 1.f, 1.f, 1.f}, bounds);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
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
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds;
        const auto lines = build_catmull_rom_lines(*p_blob, curve_type, tension, closed, segments,
            {1.f, 1.f, 1.f, 1.f}, bounds);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
    }
    if (type == spline_cubic_bezier_type) {
        const auto* p_blob = get_blob(effective_get(id, "points"));
        const auto* c_blob = get_blob(effective_get(id, "control_points"));
        if (!p_blob || !c_blob) return nullptr;
        const int segments = get_int(effective_get(id, "segments"), 64);
        const std::string key = "cb:" + p_blob->hash + ":" + c_blob->hash + ":" + std::to_string(segments);
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds;
        const auto lines = build_cubic_bezier_lines(*p_blob, *c_blob, segments, {1.f, 1.f, 1.f, 1.f}, bounds);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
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
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds;
        const auto lines = build_grid_lines(width, height, plane, cell_color, cell_size, sec_color, sec_size,
            bounds);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
    }
    if (type == camera_frustum_type) {
        const double fov = get_real(effective_get(id, "fov"), 1.04719755);
        const double aspect = get_real(effective_get(id, "aspect"), 1.77777778);
        const double scale = get_real(effective_get(id, "scale"), 0.3);
        const std::string key = "frustum:" + std::to_string(fov) + ":" + std::to_string(aspect) + ":" +
            std::to_string(scale);
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds;
        const auto lines = build_camera_frustum_lines(fov, aspect, scale, {1.f, 1.f, 1.f, 1.f}, bounds);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
    }
    if (type == frame_object_type) {
        const double axes_length = get_real(effective_get(id, "axes_length"), 0.5);
        const std::string key = "frame:" + std::to_string(axes_length);
        if (const auto* hit = find_cached(line_cache, key, texture_frame)) return hit;
        Aabb bounds{{-axes_length, -axes_length, -axes_length}, {axes_length, axes_length, axes_length}, true};
        const auto lines = build_frame_axes_lines(axes_length);
        return insert_cached(line_cache, key, upload_cpu_lines(lines, bounds), texture_frame, gpu_cache_bytes);
    }
    return nullptr;
}

} // namespace rmlui_visual
