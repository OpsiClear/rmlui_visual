#pragma once

#include <rmlui_visual/render_backend.hpp>

#include <memory>

namespace rmlui_visual {

class GpuDevice;

// Draws RmlUi with WebGPU into GpuDevice::frame(). It supports compiled geometry, generated and TGA file
// textures, scissor regions, transforms and clip masks. Layers, filters and shaders are unsupported: each kind
// logs one RmlUi warning and draws nothing.
class DawnBackend final : public RenderBackend {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    // The device outlives the backend.
    explicit DawnBackend(GpuDevice& gpu);
    ~DawnBackend() override;
    DawnBackend(const DawnBackend&) = delete;
    DawnBackend& operator=(const DawnBackend&) = delete;

    Rml::RenderInterface& render_interface() override;
    // Throws std::logic_error without an active GpuDevice frame, and std::invalid_argument when the size
    // differs from GpuDevice::frame().
    void begin_frame(int width, int height) override;
    void end_frame() override;
    void clear() override;
};

}
