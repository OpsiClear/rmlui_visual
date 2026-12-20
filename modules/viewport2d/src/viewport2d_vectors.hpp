#pragma once

#include <rmlui_visual/viewport2d_model.hpp>

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <cstdint>
#include <vector>

namespace rmlui_visual::viewport2d_detail {

struct VectorVertex {
    float x, y;
    std::array<float, 4> color;
};

struct MarkerInstance {
    VectorVertex center;
    float rx, ry, diamond;
};

struct VectorDraw {
    bool marker;
    std::uint32_t first, count;
};

struct VectorMesh {
    std::vector<VectorVertex> vertices;
    std::vector<MarkerInstance> markers;
    std::vector<VectorDraw> draws;
};

struct VectorBuffers {
    wgpu::Buffer geometry, markers;
    std::size_t geometry_capacity = 0, marker_capacity = 0;
};

std::array<float, 4> rgba(Rgba8 color);
wgpu::RenderPipeline vector_pipeline(const wgpu::Device& device, bool markers);
void draw_vectors(const wgpu::Device& device, const wgpu::RenderPassEncoder& pass,
    const wgpu::RenderPipeline& geometry, const wgpu::RenderPipeline& markers, const VectorMesh& mesh,
    VectorBuffers& buffers);
VectorMesh vector_mesh(const Viewport2DState& state, int width, int height, float dpr,
    const Viewport2DGeometry* preview = nullptr);
bool same_overlay(const Viewport2DState& a, const Viewport2DState& b);
bool vector_hit(const Viewport2DVectorItem& item, Point2D p, double zoom);
bool vector_visible(const Viewport2DState& state, const Viewport2DVectorItem& item);

}

