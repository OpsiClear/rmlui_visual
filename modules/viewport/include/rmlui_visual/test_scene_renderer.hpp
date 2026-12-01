#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/viewport.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <memory>

namespace rmlui_visual {

class GpuDevice;

// Draws every object of type cube_object_type as a lit unit cube (corners at -0.5 and 0.5) with its transform,
// composed with the transforms of its ancestors, whatever their type.
// The selected object is tinted. This is a pipeline fixture; the future vispy_vulkan adapter is another renderer.
// The device, the document and the selection outlive the renderer.
class TestSceneRenderer final : public ViewportRenderer {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    TestSceneRenderer(GpuDevice& gpu, const Document& document, const Selection& selection,
        const std::array<double, 4>& clear_color = test_scene_clear_color);
    ~TestSceneRenderer() override;
    TestSceneRenderer(const TestSceneRenderer&) = delete;
    TestSceneRenderer& operator=(const TestSceneRenderer&) = delete;
    void render(WGPUTexture target, const ViewportCamera& camera, int width, int height) override;
    // The color each frame clears to, as opaque straight-alpha RGBA with channels from 0 to 1.
    void set_clear_color(const std::array<double, 4>& color);
};

}
