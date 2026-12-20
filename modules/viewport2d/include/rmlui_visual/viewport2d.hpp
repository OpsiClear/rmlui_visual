#pragma once

#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/viewport2d_model.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class Element; class RenderInterface; }

namespace rmlui_visual {

class TileSource2D {
public:
    virtual ~TileSource2D() = default;
    // Multiple worker threads can call the source simultaneously.
    virtual std::optional<TileData2D> fetch_tile(std::string_view layer_id, const TileCoord2D& coord) = 0;
};

struct Viewport2DRenderStats {
    // Byte count for resident tiles, excluding viewport and overlay targets.
    std::size_t cached_tiles = 0, gpu_bytes = 0, uploads_this_frame = 0, in_flight = 0;
    std::size_t evictions = 0, parent_fallbacks = 0, overlay_rebuilds = 0;
};

class Viewport2DRenderer {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class Viewport2DView;
    void reset_view();

public:
    struct Limits {
        std::size_t max_gpu_bytes = 128 * 1024 * 1024;
        std::size_t max_pending_jobs = 32;
        std::size_t max_uploads_per_frame = 8;
    };
    using FetchTile = std::function<std::optional<TileData2D>(std::string_view, const TileCoord2D&)>;
    using FindOverview = std::function<std::shared_ptr<const TileData2D>(std::string_view view_id,
        std::string_view layer_id, std::uint64_t revision, int plane_z, int plane_t)>;

    // The optional wake callback runs on a worker thread. All renderer methods run on the owner thread.
    // A borrowed JobSystem must outlive the renderer. The host owns draining it.
    explicit Viewport2DRenderer(GpuDevice& gpu, JobSystem* jobs = nullptr, std::function<void()> on_wake = {});
    ~Viewport2DRenderer();
    void set_limits(Limits limits);
    void set_tile_source(std::shared_ptr<TileSource2D> source);
    void set_tile_callback(FetchTile fetch);
    // Owner-thread lookup only: return a precomputed full-layer RGBA8 image with the requested
    // revision and plane, or null. Reinstall to refresh cached overviews; pass {} to disable.
    // Replacing the lookup or invalidating the cache during lookup discards its result.
    void set_overview_callback(FindOverview find);
    void invalidate_layer(std::string_view layer_id, std::uint64_t revision);
    void invalidate_all();
    // The caller supplies a single-sample RGBA8Unorm target. Width and height are device pixels.
    // Rendering is non-reentrant: recursive calls on the same renderer are ignored.
    void render(WGPUTexture target, const Viewport2DState& state, int width, int height, float dpr = 1.0f);
    void render_with_preview(WGPUTexture target, const Viewport2DState& state, int width, int height, float dpr,
        const Viewport2DGeometry* preview);
    const Viewport2DRenderStats& stats() const;
    bool needs_render() const;
    bool has_failed_tiles() const;
    bool loading() const;
};

class Viewport2DView {
    struct Impl;
    std::shared_ptr<Impl> impl_;

public:
    struct Callbacks {
        std::function<void(const Viewport2DCamera&)> camera;
        std::function<void(Viewport2DTool, const Viewport2DGeometry&, bool finished)> geometry;
        std::function<void(std::string_view, Viewport2DTool, const Viewport2DGeometry&, bool finished)> item_geometry;
        std::function<void(const std::vector<std::string>&, bool additive)> selection;
    };
    // A host-owned texture registration valid until the next hook call or the view's detachment.
    using CustomTextureHook = std::function<std::uintptr_t(const Viewport2DState&, int, int, float)>;

    Viewport2DView(GpuDevice& gpu, DawnBackend& backend, Viewport2DRenderer& renderer);
    explicit Viewport2DView(Rml::RenderInterface& renderer);
    ~Viewport2DView();
    Viewport2DView(const Viewport2DView&) = delete;
    Viewport2DView& operator=(const Viewport2DView&) = delete;
    void mount(Rml::Element& parent, std::string id);
    void detach();
    void place(Rect bounds, float dpr = 1.0f);
    void hide();
    void focus();
    void set_state(Viewport2DState state);
    const Viewport2DState& state() const;
    void set_callbacks(Callbacks callbacks);
    void set_custom_texture_hook(CustomTextureHook hook);
    bool needs_render() const;
};

class Viewport2DModule final : public Module {
public:
    explicit Viewport2DModule(std::function<void()> on_wake = {});
    ~Viewport2DModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
    Viewport2DView* view();
    Viewport2DRenderer* renderer();

private:
    std::function<void()> wake_;
    ModuleContext* context_ = nullptr;
    std::unique_ptr<Viewport2DRenderer> renderer_;
    std::unique_ptr<Viewport2DView> view_;
};

}

