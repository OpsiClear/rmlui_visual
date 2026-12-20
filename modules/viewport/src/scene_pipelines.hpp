#pragma once

#include <webgpu/webgpu_cpp.h>

namespace rmlui_visual::viewport_detail {

struct Pipelines {
    wgpu::RenderPipeline mesh_ccw;
    wgpu::RenderPipeline mesh_cw;
    wgpu::RenderPipeline mesh_double_opaque;
    wgpu::RenderPipeline mesh_double_alpha;
    wgpu::RenderPipeline line;
    wgpu::RenderPipeline guide, handle_line, handle_face;
    wgpu::RenderPipeline point;
    wgpu::RenderPipeline splat;
    wgpu::RenderPipeline quad_depth;
    wgpu::RenderPipeline quad_nodepth;
};

Pipelines create_pipelines(const wgpu::Device& device, const wgpu::BindGroupLayout& scene_layout,
    const wgpu::BindGroupLayout& object_layout, const wgpu::BindGroupLayout& texture_layout);

} // namespace rmlui_visual::viewport_detail
