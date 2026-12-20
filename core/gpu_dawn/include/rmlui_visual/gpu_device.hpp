#pragma once

#include <webgpu/webgpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct GLFWwindow;

namespace rmlui_visual {

// No Vulkan adapter is available. Checks exit with 77, which CTest reports as skipped.
class GpuUnavailable : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct GpuDeviceOptions {
    // Frames go to this window's surface. Create the window with GLFW_CLIENT_API set to GLFW_NO_API, because Dawn
    // owns its surface. Without a window frames go to an offscreen texture.
    GLFWwindow* window = nullptr;
    bool vsync = true;
};

// The texture a frame draws into, borrowed until the next begin_frame().
struct GpuFrame {
    WGPUTexture texture = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_Undefined;
    int width = 0, height = 0;
};

// The application's one GPU device. Create it on the UI thread before every backend and module that uses it,
// and destroy it after them.
class GpuDevice {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class GpuSurface;
    friend class DawnBackend;
    WGPUTextureView stencil_view();

public:
    explicit GpuDevice(GpuDeviceOptions options = {});
    ~GpuDevice();
    GpuDevice(const GpuDevice&) = delete;
    GpuDevice& operator=(const GpuDevice&) = delete;

    WGPUInstance instance() const;
    WGPUDevice device() const;
    WGPUQueue queue() const;
    // BGRA8Unorm or RGBA8Unorm, never sRGB, so colors match the OpenGL renderer.
    WGPUTextureFormat frame_format() const;

    // Acquires the frame texture at this framebuffer size and clears it to the premultiplied color. Returns
    // false and leaves frame() empty when a size is zero or the window surface has nothing to draw.
    bool begin_frame(int width, int height, std::array<float, 4> clear = {0, 0, 0, 1});
    const GpuFrame& frame() const;
    // Presents a window frame. An offscreen frame stays in frame() for read_pixels(). Does nothing after a
    // begin_frame() that returned false.
    void end_frame();

    // Waits for submitted work and returns RGBA8 rows, top row first. The texture needs CopySrc usage and an
    // RGBA8Unorm or BGRA8Unorm format, and the rectangle must lie inside it.
    std::vector<std::uint8_t> read_pixels(WGPUTexture texture, int x, int y, int width, int height);
    // Validation errors and device loss reported since the last call.
    std::vector<std::string> take_errors();
};

// Another presentation target on the same device, with the same frame format. Its frames are independent of
// GpuDevice::frame(), including when both targets are offscreen. The device and any window outlive the surface.
class GpuSurface {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class DawnBackend;
    WGPUTextureView stencil_view();

public:
    explicit GpuSurface(GpuDevice& gpu, GpuDeviceOptions options = {});
    ~GpuSurface();
    GpuSurface(const GpuSurface&) = delete;
    GpuSurface& operator=(const GpuSurface&) = delete;

    WGPUDevice device() const;
    bool begin_frame(int width, int height, std::array<float, 4> clear = {0, 0, 0, 1});
    const GpuFrame& frame() const;
    void end_frame();
};

}
