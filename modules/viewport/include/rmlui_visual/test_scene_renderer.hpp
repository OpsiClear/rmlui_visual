#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/viewport.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

class GpuDevice;

// Draws every object of type cube_object_type as a lit unit cube (corners at -0.5 and 0.5) with its transform,
// composed with the transforms of its ancestors, whatever their type, in its object_color_property, or in
// default_object_color without one. A selected object is drawn in the selection tint instead of its color. Cubes are
// opaque: a color's alpha is stored but not drawn.
// pick() casts a ray through the pixel's centre and tests each cube as an oriented box in world space, so it finds
// the cube the frame shows there. A cube whose world matrix is singular has no volume and is never picked.
// This is a pipeline fixture; the future vispy_vulkan adapter is another renderer.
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
    std::optional<std::string> pick(const ViewportCamera& camera, int width, int height, float x, float y)
        const override;
    std::vector<std::string> pick_rect(const ViewportCamera& camera, int width, int height, const Rect& rect)
        const override;
    // How many frames render() has drawn.
    std::uint64_t render_count() const;
    // The color each frame clears to, as opaque straight-alpha RGBA with channels from 0 to 1.
    void set_clear_color(const std::array<double, 4>& color);
};

}
