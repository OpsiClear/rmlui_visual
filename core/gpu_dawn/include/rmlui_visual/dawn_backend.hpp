#pragma once

#include <rmlui_visual/render_backend.hpp>
#include <webgpu/webgpu.h>

#include <cstdint>
#include <memory>

namespace rmlui_visual {

class GpuDevice;
class GpuSurface;

// Draws RmlUi with WebGPU into GpuDevice::frame(). It supports compiled geometry, generated, TGA file and registered
// textures, scissor regions, transforms and clip masks. Layers, filters and shaders are unsupported, and each kind
// logs one RmlUi warning per backend. Geometry drawn while a layer is pushed reaches nothing, a saved layer is a
// transparent texture, and filters, mask images and shaders are null handles. So an element with filter or
// mask-image draws nothing, backdrop-filter has no effect, gradient decorators draw nothing, and a box-shadow
// element loses its shadow along with its own background and border, which RmlUi draws into the shadow's layer.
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
    // Instead of begin_frame(), draw into an active frame on another surface of this backend's device.
    // Finish the pass with end_frame() before presenting the surface.
    void begin_surface(GpuSurface& surface);
    void end_frame() override;
    void clear() override;
    // False, so the workbench writes its shadow tokens as none.
    bool supports_layers() const override;

    // Wraps a plain 2D, single-sample texture created on the same device as an RmlUi texture handle, without
    // copying. The texture needs TextureBinding usage and an RGBA8Unorm or BGRA8Unorm format. Throws
    // std::invalid_argument for a null texture or one that lacks either. Release the handle before the texture.
    std::uintptr_t register_texture(WGPUTexture texture);
    // Returns false for a handle that register_texture() did not return or that was already released.
    bool release_texture(std::uintptr_t handle);
};

}
