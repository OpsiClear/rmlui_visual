#pragma once

#include <rmlui_visual/scene_types.hpp>

#include "scene_geometry.hpp"

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <cstdint>
#include <vector>

namespace rmlui_visual::viewport_detail {

struct GpuMesh {
    wgpu::Buffer vertices;
    wgpu::Buffer indices;
    std::uint32_t index_count = 0;
    wgpu::Buffer wireframe_vertices;
    std::uint32_t wireframe_count = 0;
    Aabb bounds;
    std::size_t bytes = 0;
    std::uint64_t last_used_frame = 0;
};

struct GpuLineSet {
    wgpu::Buffer vertices;
    std::uint32_t vertex_count = 0;
    Aabb bounds;
    std::size_t bytes = 0;
    std::uint64_t last_used_frame = 0;
};

struct GpuPointSet {
    wgpu::Buffer instances;
    std::uint32_t instance_count = 0;
    bool has_colors = false;
    Aabb bounds;
    std::size_t bytes = 0;
    std::uint64_t last_used_frame = 0;
};

struct GpuGlbAsset {
    struct Part {
        Matrix4 node_matrix;
        std::array<float, 4> base_color;
        GpuMesh mesh;
    };
    std::vector<Part> parts;
    Aabb bounds;
    std::size_t bytes = 0;
    std::uint64_t last_used_frame = 0;
};

struct GpuSplatSet {
    std::vector<SplatInstance> cpu_splats;
    Aabb bounds;
    std::size_t bytes = 0;
    std::uint64_t last_used_frame = 0;
};

struct GpuTextureQuad {
    wgpu::Texture texture;
    wgpu::BindGroup bind_group;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t last_used_frame = 0;
};

} // namespace rmlui_visual::viewport_detail
