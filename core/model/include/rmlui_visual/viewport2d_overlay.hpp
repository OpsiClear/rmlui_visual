#pragma once

#include <rmlui_visual/viewport2d_model.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace rmlui_visual {

struct Viewport2DRasterOverlay {
    // Top-down, tightly packed straight RGBA8 over a half-open world rectangle.
    std::shared_ptr<const std::vector<std::uint8_t>> rgba;
    int width = 0, height = 0;
    Viewport2DBounds bounds;
    double opacity = 1;
    bool above_vectors = false;
};

struct Viewport2DOverlays {
    std::vector<Viewport2DVectorItem> vectors;
    std::vector<Viewport2DRasterOverlay> rasters;
};

// Copies visible vectors without IDs, labels or label anchors, folding layer opacity
// into their colors. Undeclared layers are visible. Attach host-provided rasters separately.
// Throws std::invalid_argument if the snapshot exceeds geometry or item limits.
Viewport2DOverlays snapshot_viewport2d_overlays(const Viewport2DState& state);

// Supply visible items only, with layer opacity applied to vector colors. Composites
// nearest-sampled rasters, vectors, then above_vectors rasters, preserving order
// within each group. No text or UI. The camera projects directly to the target;
// pixel_scale scales only strokes and markers.
// Target: top-down straight RGBA8, distinct from the sources, up to 8192 per axis
// and 16 Mi pixels. Throws std::invalid_argument on invalid input or excessive
// geometry or painting work. Discard the target on failure.
void composite_viewport2d_overlays(std::vector<std::uint8_t>& rgba, int width, int height,
    const Viewport2DCamera& camera, const Viewport2DOverlays& overlays, double pixel_scale = 1);

} // namespace rmlui_visual
