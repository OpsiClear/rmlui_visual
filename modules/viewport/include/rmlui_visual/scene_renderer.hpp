#pragma once

#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/viewport.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

class GpuDevice;
namespace viewport_detail { struct ViewControls; class ViewportStats; }

using StreamOverrides = std::map<std::string, Properties, std::less<>>;

// Draws canonical spatial scene objects (primitives, meshes, GLB assets, point clouds, gaussian splats, lines,
// splines, grids, frames, frustums, images, labels) with hierarchical transforms, hierarchical visibility, and dynamic
// scene lights (falling back to the default key light when no visible light exists). A selected object is tinted in
// selected_color. Cubes remain opaque and back-face culled.
// Optional ephemeral stream overrides overlay properties at render and pick time without touching Document.
// pick() and pick_rect() test against the visible scene using the last drawn state while unchanged since.
// The device, the view, its document, the selection, and any active stream override map outlive the renderer.
class SceneRenderer final : public ViewportRenderer {
    struct Impl;
    std::unique_ptr<Impl> impl_;

    friend class ViewportModule;
    friend class ViewportView;
    void render_editor(WGPUTexture target, const ViewportCamera& camera, int width, int height,
        viewport_detail::ViewControls* controls, viewport_detail::ViewportStats* stats = nullptr);
    std::vector<std::uint8_t> capture(GpuDevice& gpu, ViewportView& view, bool include_selection);
    void draw(WGPUTexture target, int width, int height, const viewport_detail::ViewControls* controls = nullptr,
        viewport_detail::ViewportStats* stats = nullptr);

public:
    SceneRenderer(GpuDevice& gpu, const EvaluatedView& view, const Selection& selection,
        const std::array<double, 4>& clear_color = default_scene_clear_color);
    ~SceneRenderer() override;
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;
    void render(WGPUTexture target, const ViewportCamera& camera, int width, int height) override;
    std::optional<std::string> pick(const ViewportCamera& camera, int width, int height, float x, float y)
        const override;
    std::vector<std::string> pick_rect(const ViewportCamera& camera, int width, int height, const Rect& rect)
        const override;
    // Draws and picks through another view from now on, as when the host lends another one. The view outlives the
    // renderer or the next use_view().
    void use_view(const EvaluatedView& view);
    // Applies optional ephemeral stream overrides (the pointed map must outlive render/pick calls or be cleared first).
    void set_stream_overrides(const StreamOverrides* overrides, std::uint64_t revision = 0);
    // How many frames render() has drawn.
    std::uint64_t render_count() const;
    // The color each frame clears to, as opaque straight-alpha RGBA with channels from 0 to 1.
    void set_clear_color(const std::array<double, 4>& color);
};

}
