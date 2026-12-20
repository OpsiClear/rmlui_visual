#include <rmlui_visual/gpu_device.hpp>

#define NOMINMAX
#include <windows.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <dawn/native/DawnNative.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string_view>
#include <utility>

namespace rmlui_visual {
namespace {

// The error list keeps the first messages since the last take_errors(), because they usually name the cause.
constexpr std::size_t max_errors = 32;
// Bounds every blocking wait: adapter and device requests, and pixel reads.
constexpr std::uint64_t wait_timeout_ns = 5'000'000'000;

// Dawn's error callbacks write here, and they may run on any thread.
struct ErrorLog {
    std::mutex mutex;
    std::vector<std::string> messages;

    void add(std::string message) {
        std::lock_guard<std::mutex> lock(mutex);
        if (messages.size() < max_errors) messages.push_back(std::move(message));
    }
};

std::string text(wgpu::StringView view) { return std::string(std::string_view(view)); }

const char* error_kind(wgpu::ErrorType type) {
    switch (type) {
    case wgpu::ErrorType::Validation: return "Validation error";
    case wgpu::ErrorType::OutOfMemory: return "Out of memory";
    case wgpu::ErrorType::Internal: return "Internal error";
    default: return "Unknown error";
    }
}

template <typename T>
bool contains(const T* values, std::size_t count, T value) {
    return std::find(values, values + count, value) != values + count;
}

wgpu::Instance create_instance() {
    // Dawn's default search for vulkan-1.dll ends with the bare file name, which its LoadLibraryExA flags reject,
    // so the system directory is searched first.
    char directory[MAX_PATH];
    const auto length = GetSystemDirectoryA(directory, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) throw std::runtime_error("The Windows system directory is unavailable");
    const auto loader_directory = std::string(directory, length) + "\\";
    std::string_view search_paths[] = {loader_directory};
    dawn::native::DawnInstanceDescriptor paths;
    paths.additionalRuntimeSearchPaths = search_paths;
    const auto feature = wgpu::InstanceFeatureName::TimedWaitAny;
    wgpu::InstanceDescriptor descriptor;
    descriptor.nextInChain = &paths;
    descriptor.requiredFeatureCount = 1;
    descriptor.requiredFeatures = &feature;
    auto instance = wgpu::CreateInstance(&descriptor);
    if (!instance) throw std::runtime_error("Dawn instance creation failed");
    return instance;
}

wgpu::Surface create_surface(const wgpu::Instance& instance, GLFWwindow* window) {
    wgpu::SurfaceSourceWindowsHWND source;
    source.hwnd = glfwGetWin32Window(window);
    source.hinstance = GetModuleHandleW(nullptr);
    wgpu::SurfaceDescriptor descriptor;
    descriptor.nextInChain = &source;
    auto surface = instance.CreateSurface(&descriptor);
    if (!surface) throw std::runtime_error("Dawn surface creation failed");
    return surface;
}

// The callbacks below hold their results through shared pointers, because a callback that misses the wait runs
// later, when the instance shuts down.
wgpu::Adapter request_adapter(const wgpu::Instance& instance, const wgpu::Surface& surface) {
    wgpu::RequestAdapterOptions options;
    options.powerPreference = wgpu::PowerPreference::HighPerformance;
    options.backendType = wgpu::BackendType::Vulkan;
    options.compatibleSurface = surface;
    auto adapter = std::make_shared<wgpu::Adapter>();
    const auto future = instance.RequestAdapter(&options, wgpu::CallbackMode::WaitAnyOnly,
            [adapter](wgpu::RequestAdapterStatus status, wgpu::Adapter result, wgpu::StringView) {
                if (status == wgpu::RequestAdapterStatus::Success) *adapter = std::move(result);
            });
    instance.WaitAny(future, wait_timeout_ns);
    if (!*adapter) throw GpuUnavailable("No Vulkan adapter is available");
    return *adapter;
}

wgpu::Device request_device(const wgpu::Instance& instance, const wgpu::Adapter& adapter, ErrorLog& errors) {
    wgpu::DeviceDescriptor descriptor;
    descriptor.SetUncapturedErrorCallback(
            [](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView message, ErrorLog* log) {
                log->add(error_kind(type) + std::string(": ") + text(message));
            }, &errors);
    descriptor.SetDeviceLostCallback(wgpu::CallbackMode::AllowProcessEvents,
            [](const wgpu::Device&, wgpu::DeviceLostReason reason, wgpu::StringView message, ErrorLog* log) {
                // Releasing the device or the instance reports these two reasons. Neither is a fault.
                if (reason == wgpu::DeviceLostReason::Destroyed ||
                        reason == wgpu::DeviceLostReason::CallbackCancelled) return;
                log->add("Device lost: " + text(message));
            }, &errors);
    struct DeviceRequest {
        wgpu::Device device;
        std::string message;
    };
    auto request = std::make_shared<DeviceRequest>();
    const auto future = adapter.RequestDevice(&descriptor, wgpu::CallbackMode::WaitAnyOnly,
            [request](wgpu::RequestDeviceStatus status, wgpu::Device device, wgpu::StringView message) {
                if (status == wgpu::RequestDeviceStatus::Success) request->device = std::move(device);
                else request->message = text(message);
            });
    instance.WaitAny(future, wait_timeout_ns);
    if (!request->device) throw std::runtime_error("Dawn device creation failed: " + request->message);
    return request->device;
}

wgpu::TextureFormat surface_format(const wgpu::SurfaceCapabilities& capabilities) {
    for (const auto format : {wgpu::TextureFormat::BGRA8Unorm, wgpu::TextureFormat::RGBA8Unorm})
        if (contains(capabilities.formats, capabilities.formatCount, format)) return format;
    throw std::runtime_error("The window surface has no BGRA8Unorm or RGBA8Unorm format");
}

wgpu::PresentMode present_mode(const wgpu::SurfaceCapabilities& capabilities, bool vsync) {
    if (vsync) return wgpu::PresentMode::Fifo;
    for (const auto mode : {wgpu::PresentMode::Immediate, wgpu::PresentMode::Mailbox})
        if (contains(capabilities.presentModes, capabilities.presentModeCount, mode)) return mode;
    return wgpu::PresentMode::Fifo;
}

struct FrameTarget {
    wgpu::Surface surface;
    wgpu::TextureFormat format = wgpu::TextureFormat::BGRA8Unorm;
    wgpu::PresentMode present_mode = wgpu::PresentMode::Fifo;
    int surface_width = 0, surface_height = 0;
    wgpu::Texture offscreen;
    // The frame's texture: the offscreen texture, or the surface texture until it is presented.
    wgpu::Texture current;
    GpuFrame frame;
    wgpu::Texture stencil;
    wgpu::TextureView stencil_view;

    void initialize(const wgpu::Adapter& adapter, bool vsync,
            wgpu::TextureFormat shared_format = wgpu::TextureFormat::Undefined) {
        if (shared_format != wgpu::TextureFormat::Undefined) format = shared_format;
        if (!surface) return;
        wgpu::SurfaceCapabilities capabilities;
        if (surface.GetCapabilities(adapter, &capabilities) != wgpu::Status::Success)
            throw std::runtime_error("Dawn surface capability query failed");
        if (shared_format == wgpu::TextureFormat::Undefined) format = surface_format(capabilities);
        else if (!contains(capabilities.formats, capabilities.formatCount, format))
            throw std::runtime_error("The window does not support the device's frame format");
        present_mode = rmlui_visual::present_mode(capabilities, vsync);
    }

    // Keep a clip mask with each target, so alternating windows of different sizes never resize each other's mask.
    WGPUTextureView mask(const wgpu::Device& device) {
        const auto w = static_cast<std::uint32_t>(frame.width), h = static_cast<std::uint32_t>(frame.height);
        if (!stencil || stencil.GetWidth() != w || stencil.GetHeight() != h) {
            wgpu::TextureDescriptor descriptor;
            descriptor.usage = wgpu::TextureUsage::RenderAttachment;
            descriptor.size = {w, h, 1};
            descriptor.format = wgpu::TextureFormat::Stencil8;
            stencil = device.CreateTexture(&descriptor);
            stencil_view = stencil.CreateView();
        }
        return stencil_view.Get();
    }

    void configure(const wgpu::Device& device, int width, int height) {
        wgpu::SurfaceConfiguration configuration;
        configuration.device = device;
        configuration.format = format;
        configuration.width = static_cast<std::uint32_t>(width);
        configuration.height = static_cast<std::uint32_t>(height);
        configuration.presentMode = present_mode;
        surface.Configure(&configuration);
        surface_width = width;
        surface_height = height;
    }

    wgpu::Texture acquire(const wgpu::Device& device, int width, int height) {
        if (width != surface_width || height != surface_height) configure(device, width, height);
        wgpu::SurfaceTexture acquired;
        surface.GetCurrentTexture(&acquired);
        if (acquired.status == wgpu::SurfaceGetCurrentTextureStatus::Outdated ||
                acquired.status == wgpu::SurfaceGetCurrentTextureStatus::Lost) {
            configure(device, width, height);
            acquired = {};
            surface.GetCurrentTexture(&acquired);
        }
        // Timeout, Error, or a surface that stays outdated leaves nothing to draw this frame.
        if (acquired.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
                acquired.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal) return {};
        return acquired.texture;
    }

    wgpu::Texture offscreen_texture(const wgpu::Device& device, int width, int height) {
        const auto w = static_cast<std::uint32_t>(width), h = static_cast<std::uint32_t>(height);
        if (!offscreen || offscreen.GetWidth() != w || offscreen.GetHeight() != h) {
            wgpu::TextureDescriptor descriptor;
            descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
                    wgpu::TextureUsage::CopySrc;
            descriptor.size = {w, h, 1};
            descriptor.format = format;
            offscreen = device.CreateTexture(&descriptor);
        }
        return offscreen;
    }
};

}

struct GpuDevice::Impl {
    // Declared first, so it outlives the device and the instance whose callbacks write to it.
    ErrorLog errors;
    wgpu::Instance instance;
    wgpu::Adapter adapter;
    wgpu::Device device;
    wgpu::Queue queue;
    std::uint32_t max_texture_dimension = 0;
    FrameTarget primary;

    bool begin(FrameTarget& target, int width, int height, const std::array<float, 4>& clear) {
        instance.ProcessEvents();
        target.frame = {};
        target.current = nullptr;
        if (width <= 0 || height <= 0 || static_cast<std::uint32_t>(width) > max_texture_dimension ||
                static_cast<std::uint32_t>(height) > max_texture_dimension) return false;
        target.current = target.surface ? target.acquire(device, width, height) :
            target.offscreen_texture(device, width, height);
        if (!target.current) return false;
        submit_clear(target.current, clear);
        target.frame = {target.current.Get(), static_cast<WGPUTextureFormat>(target.current.GetFormat()),
            static_cast<int>(target.current.GetWidth()), static_cast<int>(target.current.GetHeight())};
        return true;
    }

    void end(FrameTarget& target) {
        if (!target.frame.texture) return;
        if (target.surface) {
            target.surface.Present();
            target.frame = {};
            target.current = nullptr;
        }
        instance.ProcessEvents();
    }

    void submit_clear(const wgpu::Texture& texture, const std::array<float, 4>& color) {
        wgpu::RenderPassColorAttachment attachment;
        attachment.view = texture.CreateView();
        attachment.loadOp = wgpu::LoadOp::Clear;
        attachment.storeOp = wgpu::StoreOp::Store;
        attachment.clearValue = {color[0], color[1], color[2], color[3]};
        wgpu::RenderPassDescriptor pass;
        pass.colorAttachmentCount = 1;
        pass.colorAttachments = &attachment;
        const auto encoder = device.CreateCommandEncoder();
        encoder.BeginRenderPass(&pass).End();
        const auto commands = encoder.Finish();
        queue.Submit(1, &commands);
    }
};

GpuDevice::GpuDevice(GpuDeviceOptions options) : impl_(std::make_unique<Impl>()) {
    auto& impl = *impl_;
    impl.instance = create_instance();
    if (options.window) impl.primary.surface = create_surface(impl.instance, options.window);
    impl.adapter = request_adapter(impl.instance, impl.primary.surface);
    impl.device = request_device(impl.instance, impl.adapter, impl.errors);
    wgpu::Limits limits;
    if (impl.device.GetLimits(&limits) != wgpu::Status::Success)
        throw std::runtime_error("Dawn device limit query failed");
    impl.max_texture_dimension = limits.maxTextureDimension2D;
    impl.queue = impl.device.GetQueue();
    impl.primary.initialize(impl.adapter, options.vsync);
}

GpuDevice::~GpuDevice() = default;

WGPUInstance GpuDevice::instance() const { return impl_->instance.Get(); }
WGPUDevice GpuDevice::device() const { return impl_->device.Get(); }
WGPUQueue GpuDevice::queue() const { return impl_->queue.Get(); }
WGPUTextureFormat GpuDevice::frame_format() const { return static_cast<WGPUTextureFormat>(impl_->primary.format); }
WGPUTextureView GpuDevice::stencil_view() { return impl_->primary.mask(impl_->device); }

bool GpuDevice::begin_frame(int width, int height, std::array<float, 4> clear) {
    return impl_->begin(impl_->primary, width, height, clear);
}

const GpuFrame& GpuDevice::frame() const { return impl_->primary.frame; }

void GpuDevice::end_frame() { impl_->end(impl_->primary); }

struct GpuSurface::Impl {
    GpuDevice::Impl& gpu;
    FrameTarget target;

    explicit Impl(GpuDevice::Impl& gpu) : gpu(gpu) {}
};

GpuSurface::GpuSurface(GpuDevice& gpu, GpuDeviceOptions options) : impl_(std::make_unique<Impl>(*gpu.impl_)) {
    auto& owner = impl_->gpu;
    auto& target = impl_->target;
    if (options.window) target.surface = create_surface(owner.instance, options.window);
    target.initialize(owner.adapter, options.vsync, owner.primary.format);
}

GpuSurface::~GpuSurface() = default;

WGPUDevice GpuSurface::device() const { return impl_->gpu.device.Get(); }
WGPUTextureView GpuSurface::stencil_view() { return impl_->target.mask(impl_->gpu.device); }

bool GpuSurface::begin_frame(int width, int height, std::array<float, 4> clear) {
    return impl_->gpu.begin(impl_->target, width, height, clear);
}

const GpuFrame& GpuSurface::frame() const { return impl_->target.frame; }

void GpuSurface::end_frame() { impl_->gpu.end(impl_->target); }

std::vector<std::uint8_t> GpuDevice::read_pixels(WGPUTexture texture, int x, int y, int width, int height) {
    auto& impl = *impl_;
    const wgpu::Texture source(texture);
    const auto format = source ? source.GetFormat() : wgpu::TextureFormat::Undefined;
    if ((format != wgpu::TextureFormat::RGBA8Unorm && format != wgpu::TextureFormat::BGRA8Unorm) ||
            !(source.GetUsage() & wgpu::TextureUsage::CopySrc))
        throw std::invalid_argument("read_pixels needs an RGBA8Unorm or BGRA8Unorm texture with CopySrc usage");
    if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
            static_cast<std::int64_t>(x) + width > source.GetWidth() ||
            static_cast<std::int64_t>(y) + height > source.GetHeight())
        throw std::invalid_argument("The pixel rectangle lies outside the texture");

    // Texture-to-buffer copies need rows aligned to 256 bytes.
    const auto rows = static_cast<std::size_t>(height);
    const auto row_bytes = static_cast<std::size_t>(width) * 4;
    const auto stride = (row_bytes + 255) & ~static_cast<std::size_t>(255);
    const auto bytes = stride * rows;
    wgpu::BufferDescriptor buffer_descriptor;
    buffer_descriptor.usage = wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::MapRead;
    buffer_descriptor.size = bytes;
    const auto buffer = impl.device.CreateBuffer(&buffer_descriptor);
    wgpu::TexelCopyTextureInfo from;
    from.texture = source;
    from.origin = {static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), 0};
    wgpu::TexelCopyBufferInfo to;
    to.buffer = buffer;
    to.layout.bytesPerRow = static_cast<std::uint32_t>(stride);
    to.layout.rowsPerImage = static_cast<std::uint32_t>(height);
    const wgpu::Extent3D size{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
    const auto encoder = impl.device.CreateCommandEncoder();
    if (source.GetSampleCount() > 1) {
        wgpu::TextureDescriptor resolved;
        resolved.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
        resolved.size = {source.GetWidth(), source.GetHeight(), 1};
        resolved.format = format;
        from.texture = impl.device.CreateTexture(&resolved);
        wgpu::RenderPassColorAttachment color;
        color.view = source.CreateView();
        color.resolveTarget = from.texture.CreateView();
        color.loadOp = wgpu::LoadOp::Load;
        color.storeOp = wgpu::StoreOp::Store;
        wgpu::RenderPassDescriptor pass;
        pass.colorAttachmentCount = 1;
        pass.colorAttachments = &color;
        encoder.BeginRenderPass(&pass).End();
    }
    encoder.CopyTextureToBuffer(&from, &to, &size);
    const auto commands = encoder.Finish();
    impl.queue.Submit(1, &commands);

    struct MapResult {
        bool mapped = false;
        std::string message;
    };
    auto result = std::make_shared<MapResult>();
    const auto future = buffer.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
            [result](wgpu::MapAsyncStatus status, wgpu::StringView message) {
                result->mapped = status == wgpu::MapAsyncStatus::Success;
                result->message = text(message);
            });
    if (impl.instance.WaitAny(future, wait_timeout_ns) == wgpu::WaitStatus::TimedOut)
        throw std::runtime_error("Timed out reading pixels");
    if (!result->mapped) throw std::runtime_error("Reading pixels failed: " + result->message);

    struct UnmapGuard {
        const wgpu::Buffer& buffer;
        ~UnmapGuard() { buffer.Unmap(); }
    } unmap{buffer};

    const auto* mapped = static_cast<const std::uint8_t*>(buffer.GetConstMappedRange(0, bytes));
    if (!mapped) throw std::runtime_error("Mapped pixel range unavailable");
    std::vector<std::uint8_t> pixels(row_bytes * rows);
    const bool bgra = format == wgpu::TextureFormat::BGRA8Unorm;
    for (std::size_t row = 0; row < rows; ++row) {
        auto* out = pixels.data() + row * row_bytes;
        std::memcpy(out, mapped + row * stride, row_bytes);
        if (bgra)
            for (std::size_t i = 0; i < row_bytes; i += 4) std::swap(out[i], out[i + 2]);
    }
    return pixels;
}

std::vector<std::string> GpuDevice::take_errors() {
    std::lock_guard<std::mutex> lock(impl_->errors.mutex);
    return std::exchange(impl_->errors.messages, {});
}

}
