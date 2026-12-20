#pragma once

#include <rmlui_visual/scene_renderer.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/image_decode.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>

#include "scene_gpu_cache.hpp"
#include "scene_pipelines.hpp"
#include "scene_shaders.hpp"
#include "viewport_tools.hpp"

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rmlui_visual {

struct SceneRenderer::Impl {
    using ObjectUniforms = viewport_detail::ObjectUniforms;
    using GpuMesh = viewport_detail::GpuMesh;
    using GpuLineSet = viewport_detail::GpuLineSet;
    using GpuPointSet = viewport_detail::GpuPointSet;
    using GpuGlbAsset = viewport_detail::GpuGlbAsset;
    using GpuSplatSet = viewport_detail::GpuSplatSet;
    using GpuTextureQuad = viewport_detail::GpuTextureQuad;
    using Pipelines = viewport_detail::Pipelines;

    struct Drawn {
        std::string id;
        Matrix4 world;
        Aabb bounds;
    };

    struct MeshDrawCmd {
        wgpu::Buffer vertices;
        wgpu::Buffer indices;
        std::uint32_t index_count = 0;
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
        wgpu::Buffer instances;
        std::uint32_t instance_count = 0;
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
    bool labels_drawn = false, selection_drawn = false;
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
    GpuLineSet grid, axes, orbit_grid;
    wgpu::Buffer handles;
    std::uint32_t editor_offset = 0, orbit_offset = 0;

    struct TransparentStringHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view sv) const noexcept { return std::hash<std::string_view>{}(sv); }
        std::size_t operator()(const std::string& s) const noexcept { return std::hash<std::string_view>{}(s); }
    };
    template <typename Value>
    using StringCacheMap = std::unordered_map<std::string, Value, TransparentStringHash, std::equal_to<>>;

    mutable StringCacheMap<GpuMesh> mesh_cache;
    mutable StringCacheMap<GpuLineSet> line_cache;
    mutable StringCacheMap<GpuPointSet> point_cache;
    mutable StringCacheMap<GpuSplatSet> splat_cache;
    mutable StringCacheMap<GpuGlbAsset> glb_cache;
    StringCacheMap<GpuTextureQuad> texture_cache;
    std::size_t texture_cache_bytes = 0;
    mutable std::size_t gpu_cache_bytes = 0;
    std::uint32_t max_texture_dim_2d = 8192;
    std::uint64_t max_buffer_size = 256ull * 1024 * 1024;

    std::vector<ObjectUniforms> uniforms;
    std::vector<MeshDrawCmd> opaque_meshes;
    std::vector<MeshDrawCmd> alpha_meshes;
    std::vector<LineDrawCmd> line_draws;
    std::vector<PointDrawCmd> point_draws;
    std::vector<QuadDrawCmd> depth_quads;
    std::vector<QuadDrawCmd> overlay_quads;
    std::vector<SplatInstance> splat_scratch;
    std::vector<std::pair<float, std::uint32_t>> splat_order;
    std::vector<SplatInstance> sorted_splats;
    wgpu::Buffer splat_instance_buffer;
    std::size_t splat_instance_capacity = 0;

    struct DepthBuffer {
        wgpu::Texture texture;
        wgpu::TextureView view;
    };
    std::vector<DepthBuffer> depths;
    std::uint64_t frames = 0;
    std::uint64_t texture_frame = 0;
    std::uint64_t texture_sweep_frame = 0;


    Impl(GpuDevice& gpu, const EvaluatedView& scene, const Selection& selected, const std::array<double, 4>& clear);
    ~Impl();

    void clear_texture_cache();
    void create_object_uniform_buffer(std::size_t slots);
    GpuMesh upload_cpu_mesh(const CpuMesh& cpu, bool with_wireframe) const;
    GpuLineSet upload_cpu_lines(const std::vector<LineVertex>& lines, const Aabb& bounds) const;
    const GpuTextureQuad* get_or_upload_image(std::string_view key, const std::function<DecodedImage()>& decode);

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


    const wgpu::TextureView& depth_for(int width, int height);

    std::uint32_t push_uniforms(const ObjectUniforms& u) {
        const std::uint32_t offset = static_cast<std::uint32_t>(uniforms.size() * sizeof(ObjectUniforms));
        uniforms.push_back(u);
        return offset;
    }


    const GpuMesh* get_primitive_mesh(std::string_view type, bool flat_shading, bool wireframe) const;
    const GpuMesh* get_icosphere_mesh(int subdivisions, bool flat_shading, bool wireframe) const;
    const GpuMesh* get_cylinder_mesh(int radial_segments, bool flat_shading, bool wireframe) const;
    const GpuMesh* get_user_mesh(std::string_view id, bool flat_shading, bool wireframe) const;
    const GpuGlbAsset* get_glb_asset(std::string_view id) const;
    const GpuPointSet* get_point_cloud(std::string_view id) const;
    const GpuSplatSet* get_gaussian_splats(std::string_view id) const;
    const GpuLineSet* get_lines_for_object(std::string_view id, std::string_view type) const;
    Aabb fallback_bounds(std::string_view id, std::string_view type) const;
    std::unordered_map<std::string_view, Matrix4> compute_world_map() const;
    std::unordered_map<std::string_view, bool> compute_visibility_map() const;
    enum class Pass { Display, Capture, CleanCapture };
    void collect(const ViewportCamera& camera, int width, int height, Pass pass,
        viewport_detail::ViewControls* controls = nullptr);
    void prepare_controls(const viewport_detail::ViewControls& controls, const std::array<float, 16>& projection);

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
            if (viewport_detail::is_non_drawable_type(type)) continue;
            const auto& world = use_stream_world ?
                (stream_worlds.count(id) ? stream_worlds.at(id) : identity_matrix) : worlds->world(id);
            visit(std::string_view(id), world, fallback_bounds(id, type));
        }
    }
};

} // namespace rmlui_visual
