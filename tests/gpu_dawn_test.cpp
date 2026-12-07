#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/workbench.hpp>

#include "check.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/SystemInterface.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <webgpu/webgpu.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

using Pixel = std::array<std::uint8_t, 4>;

std::string font_path;
const Rml::ColourbPremultiplied red{255, 0, 0, 255};
constexpr std::array<float, 4> black{0, 0, 0, 1}, white{1, 1, 1, 1};
// Half a pixel of translation puts the texel centers of a 2x2 texture across a 0..40 quad on the centers of pixels
// 10 and 30, or 5, 15, 25 and 35 when its UVs run to 2. There linear filtering returns each texel unblended.
const Rml::Vector2f on_texel_centers{0.5f, 0.5f};

bool near(const std::uint8_t* pixel, int r, int g, int b, int a, int tolerance) {
    const int expected[] = {r, g, b, a};
    for (int i = 0; i < 4; ++i)
        if (std::abs(pixel[i] - expected[i]) > tolerance) return false;
    return true;
}

bool near(const Pixel& pixel, int r, int g, int b, int a, int tolerance = 1) {
    return near(pixel.data(), r, g, b, a, tolerance);
}

bool near(const Pixel& pixel, const Pixel& expected, int tolerance) {
    return near(pixel.data(), expected[0], expected[1], expected[2], expected[3], tolerance);
}

ThemeColor active_color(const Workbench& workbench, const char* id) {
    const auto color = workbench.theme_color(id);
    check(color.has_value(), "A color the test reads has no value in the active theme");
    return *color;
}

Pixel opaque(const ThemeColor& color) {
    const auto channel = [](double value) { return static_cast<std::uint8_t>(std::lround(value)); };
    return {channel(color.r), channel(color.g), channel(color.b), 255};
}

// The pixel a theme color draws over an opaque pixel: straight alpha blending, so an opaque color hides beneath.
Pixel drawn_over(const ThemeColor& top, const Pixel& beneath) {
    const auto blend = [&](double above, int below) {
        return static_cast<std::uint8_t>(std::lround(below + (above - below) * top.a));
    };
    return {blend(top.r, beneath[0]), blend(top.g, beneath[1]), blend(top.b, beneath[2]), 255};
}

// Matches the exact type, because std::invalid_argument is also a std::logic_error.
template <typename Error, typename Function>
bool throws(Function function) {
    try {
        function();
    } catch (const Error& error) {
        return typeid(error) == typeid(Error);
    }
    return false;
}

GpuDevice& gpu() {
    static GpuDevice device;
    return device;
}

// A hidden window without a client API, so that Dawn can own its surface. It is undecorated because Windows
// widens a captioned window to a minimum width. Destruction terminates GLFW.
struct HiddenWindow {
    GLFWwindow* window = nullptr;

    HiddenWindow(int width, int height) {
        check(glfwInit() == GLFW_TRUE, "GLFW did not initialize");
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
        window = glfwCreateWindow(width, height, "gpu_dawn_test", nullptr, nullptr);
        if (!window) {
            glfwTerminate();
            throw std::runtime_error("The hidden window was not created");
        }
    }
    ~HiddenWindow() {
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    HiddenWindow(const HiddenWindow&) = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;
};

// Fails with the first device error since the last call.
void check_no_device_errors() {
    const auto errors = gpu().take_errors();
    if (!errors.empty()) throw std::runtime_error("Device error: " + errors.front());
}

// Reads one pixel of the current offscreen frame.
Pixel at(int x, int y) {
    const auto pixels = gpu().read_pixels(gpu().frame().texture, x, y, 1, 1);
    return {pixels[0], pixels[1], pixels[2], pixels[3]};
}

// Two triangles with UVs from 0 to repeats across the rectangle.
Rml::Mesh rect(float left, float top, float right, float bottom, Rml::ColourbPremultiplied colour, float repeats = 1) {
    Rml::Mesh mesh;
    Rml::MeshUtilities::GenerateQuad(mesh, {left, top}, {right - left, bottom - top}, colour, {0, 0},
        {repeats, repeats});
    return mesh;
}

Rml::CompiledGeometryHandle compile(DawnBackend& backend, const Rml::Mesh& mesh) {
    return backend.render_interface().CompileGeometry(mesh.vertices, mesh.indices);
}

// Draws one offscreen frame through the backend.
template <typename Body>
void draw(DawnBackend& backend, int width, int height, std::array<float, 4> clear, Body body) {
    check(gpu().begin_frame(width, height, clear), "No offscreen frame");
    backend.begin_frame(width, height);
    body();
    backend.end_frame();
    gpu().end_frame();
}

std::vector<unsigned char> read_font() {
    std::ifstream file(font_path, std::ios::binary);
    check(file.good(), "Pass the font file as the first argument");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A workbench that draws through a DawnBackend on gpu(). Its system interface needs a window, so this owns a
// hidden one, and with it GLFW. Members are destroyed in reverse order, so the workbench goes first.
struct DawnWorkbench {
    HiddenWindow hidden{900, 600};
    std::vector<unsigned char> font = read_font();
    DawnBackend* backend = nullptr;
    std::unique_ptr<Workbench> workbench;

    explicit DawnWorkbench(std::function<void(std::string_view)> log = {}) {
        Options options;
        options.controls = {{"reset", Section::Toolbar, 0, "R"}};
        options.fonts = {{font.data(), font.size(), "Workbench Sans"}};
        options.log = std::move(log);
        auto owned = std::make_unique<DawnBackend>(gpu());
        backend = owned.get();
        workbench = std::make_unique<Workbench>(hidden.window, std::move(options), std::move(owned));
    }
};

// A host document whose body fills the frame with the page color, #204060, beneath the given elements.
std::string host_document(std::string_view style, std::string_view elements) {
    return "<rml><head><style>body { display: block; width: 100%; height: 100%; background-color: #204060; }" +
        std::string(style) + "</style></head><body>" + std::string(elements) + "</body></rml>";
}

bool is_page(const Pixel& pixel) { return near(pixel, 0x20, 0x40, 0x60, 255); }

// A host document in its own context, drawn over a DawnWorkbench's workbench. A blocked frame draws host content
// last, so each render() leaves the document's pixels readable in gpu().frame(). Destroy it before the workbench.
struct HostDocument {
    Workbench& workbench;
    Rml::Context* context = nullptr;

    HostDocument(Workbench& owner, const std::string& rml) : workbench(owner) {
        Frame frame{900, 600};
        frame.blocked = true;
        workbench.update(frame, std::vector<ControlState>(1));
        context = Rml::CreateContext("host-content", {900, 600});
        check(context, "The host content context was not created");
        auto* document = context->LoadDocumentFromMemory(rml);
        check(document, "The host document did not load");
        document->Show();
    }
    ~HostDocument() { Rml::RemoveContext("host-content"); }
    HostDocument(const HostDocument&) = delete;
    HostDocument& operator=(const HostDocument&) = delete;

    void render() {
        context->Update();
        check(gpu().begin_frame(900, 600), "No offscreen frame");
        workbench.render(900, 600, *context);
        gpu().end_frame();
    }
};

std::ptrdiff_t count_containing(const std::vector<std::string>& messages, std::string_view text) {
    return std::count_if(messages.begin(), messages.end(), [&](const std::string& message) {
        return message.find(text) != std::string::npos;
    });
}

// Records RmlUi's log messages while it is the system interface. Destruction restores the previous interface.
struct RecordingLog final : Rml::SystemInterface {
    Rml::SystemInterface* previous = Rml::GetSystemInterface();
    std::vector<std::pair<Rml::Log::Type, std::string>> messages;

    RecordingLog() { Rml::SetSystemInterface(this); }
    ~RecordingLog() override { Rml::SetSystemInterface(previous); }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        messages.emplace_back(type, message);
        return true;
    }
};

}

int main(int argc, char** argv) {
    if (argc > 1) font_path = argv[1];
    try {
        gpu();
    } catch (const GpuUnavailable& error) {
        std::cout << "gpu_dawn_test: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << "gpu_dawn_test: " << error.what() << '\n';
        return 1;
    }
    return run_cases(__FILE__, {
        {"read_pixels_resolves_multisampled_color", [] {
            WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
            descriptor.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
            descriptor.dimension = WGPUTextureDimension_2D;
            descriptor.size = {4, 4, 1};
            descriptor.format = WGPUTextureFormat_RGBA8Unorm;
            descriptor.sampleCount = 4;
            const auto texture = wgpuDeviceCreateTexture(gpu().device(), &descriptor);
            const auto view = wgpuTextureCreateView(texture, nullptr);
            WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            color.view = view;
            color.loadOp = WGPULoadOp_Clear;
            color.storeOp = WGPUStoreOp_Store;
            color.clearValue = {1, 0, 0, 1};
            WGPURenderPassDescriptor pass = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            pass.colorAttachmentCount = 1;
            pass.colorAttachments = &color;
            const auto encoder = wgpuDeviceCreateCommandEncoder(gpu().device(), nullptr);
            const auto clear = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
            wgpuRenderPassEncoderEnd(clear);
            const auto commands = wgpuCommandEncoderFinish(encoder, nullptr);
            wgpuQueueSubmit(gpu().queue(), 1, &commands);
            const auto pixels = gpu().read_pixels(texture, 1, 2, 1, 1);
            wgpuCommandBufferRelease(commands);
            wgpuRenderPassEncoderRelease(clear);
            wgpuCommandEncoderRelease(encoder);
            wgpuTextureViewRelease(view);
            wgpuTextureRelease(texture);
            check(pixels == std::vector<std::uint8_t>{255, 0, 0, 255}, "Multisampled pixels were not resolved");
            check_no_device_errors();
        }},
        {"oversized_textures_are_rejected_before_submission", [] {
            WGPULimits limits = WGPU_LIMITS_INIT;
            check(wgpuDeviceGetLimits(gpu().device(), &limits) == WGPUStatus_Success, "No device limits");
            const int side = static_cast<int>(limits.maxTextureDimension2D) + 1;
            const bool acquired = gpu().begin_frame(side, 1);
            const bool empty = !gpu().frame().texture;
            gpu().end_frame();
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const std::vector<Rml::byte> pixels(static_cast<std::size_t>(side) * 4, 255);
            const auto texture = render.GenerateTexture(pixels, {side, 1});
            if (texture) render.ReleaseTexture(texture);
            const auto errors = gpu().take_errors();
            check(!acquired && empty && !texture, "An oversized texture was published as valid");
            check(errors.empty(), "An oversized texture reached the device");
            const auto quad = compile(backend, rect(0, 0, 16, 16, red));
            draw(backend, 16, 16, black, [&] { render.RenderGeometry(quad, {}, 0); });
            check(near(at(8, 8), 255, 0, 0, 255), "A valid frame did not recover after an oversized request");
            render.ReleaseGeometry(quad);
            check_no_device_errors();
        }},
        {"clip_intersection_preserves_geometric_coverage", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto full = compile(backend, rect(0, 0, 64, 32, red));
            const auto left = compile(backend, rect(0, 0, 32, 32, red));
            auto overlap = rect(0, 0, 64, 32, red);
            const auto indices = overlap.indices;
            overlap.indices.insert(overlap.indices.end(), indices.begin(), indices.end());
            const auto twice = compile(backend, overlap);
            bool overlapping_ok = false, repeated_ok = false;
            for (bool repeated : {false, true}) {
                draw(backend, 64, 32, black, [&] {
                    render.EnableClipMask(true);
                    render.RenderToClipMask(Rml::ClipMaskOperation::Set, repeated ? full : left, {});
                    if (repeated) {
                        for (int i = 0; i < 254; ++i)
                            render.RenderToClipMask(Rml::ClipMaskOperation::Intersect, full, {});
                    }
                    render.RenderToClipMask(Rml::ClipMaskOperation::Intersect, repeated ? left : twice, {});
                    render.RenderGeometry(full, {}, 0);
                });
                const bool correct = near(at(16, 8), 255, 0, 0, 255) && near(at(48, 8), 0, 0, 0, 255);
                if (repeated) repeated_ok = correct;
                else overlapping_ok = correct;
            }
            render.ReleaseGeometry(full);
            render.ReleaseGeometry(left);
            render.ReleaseGeometry(twice);
            check_no_device_errors();
            check(overlapping_ok, "Overlapping primitives changed clip intersection coverage");
            check(repeated_ok, "Repeated intersections saturated the clip mask");
        }},
        {"offscreen_frame_clears", [] {
            check(gpu().begin_frame(64, 32, {0.2f, 0.4f, 0.6f, 1}) && gpu().frame().width == 64, "No offscreen frame");
            gpu().end_frame();
            const auto pixels = gpu().read_pixels(gpu().frame().texture, 0, 0, 64, 32);
            check(pixels.size() == 64 * 32 * 4, "read_pixels returned the wrong size");
            for (std::size_t i = 0; i < pixels.size(); i += 4)
                check(near(&pixels[i], 51, 102, 153, 255, 1), "The clear color did not reach every pixel");
            check(gpu().take_errors().empty(), "Clearing an offscreen frame raised device errors");
        }},
        {"zero_size_frame_is_skipped", [] {
            check(!gpu().begin_frame(0, 10) && !gpu().frame().texture, "A zero-size frame was acquired");
            gpu().end_frame();
            check(gpu().take_errors().empty(), "A skipped frame raised device errors");
        }},
        {"read_pixels_checks_its_rectangle", [] {
            gpu().begin_frame(64, 32);
            gpu().end_frame();
            check(throws<std::invalid_argument>([] { gpu().read_pixels(gpu().frame().texture, 60, 0, 8, 8); }),
                "A rectangle past the texture edge was read");
        }},
        {"window_surface_presents_and_resizes", [] {
            // The device is declared after the window, so it is destroyed first.
            HiddenWindow hidden(64, 48);
            GpuDevice device({hidden.window});
            const auto present_three = [&](const char* mismatch) {
                int width = 0, height = 0;
                glfwGetFramebufferSize(hidden.window, &width, &height);
                for (int i = 0; i < 3; ++i) {
                    check(device.begin_frame(width, height), "A window frame was not acquired");
                    check(device.frame().width == width && device.frame().height == height, mismatch);
                    device.end_frame();
                }
                check(device.take_errors().empty(), "Presenting window frames raised device errors");
                return width;
            };
            const int before = present_three("The window frame does not match the framebuffer");
            glfwSetWindowSize(hidden.window, 96, 72);
            glfwPollEvents();
            const int after = present_three("The window frame did not follow the resized framebuffer");
            check(after != before, "The window framebuffer did not resize");
        }},
        {"geometry_draws_with_translation", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto quad = compile(backend, rect(0, 0, 20, 20, red));
            draw(backend, 64, 32, black, [&] { render.RenderGeometry(quad, {10, 4}, 0); });
            check(near(at(15, 10), 255, 0, 0, 255), "Geometry did not draw at its translation");
            check(near(at(5, 10), 0, 0, 0, 255), "Geometry drew outside its translated rectangle");
            // More draws than the first uniform buffer holds, so it grows during the frame. The first draw stays
            // in the old buffer, where the frame above left {10, 4}, and the last draw lands in the new one.
            draw(backend, 64, 32, black, [&] {
                render.RenderGeometry(quad, {40, 4}, 0);
                for (int i = 0; i < 1000; ++i) render.RenderGeometry(quad, {100, 4}, 0);
                render.RenderGeometry(quad, {0, 4}, 0);
            });
            check(near(at(50, 10), 255, 0, 0, 255) && near(at(5, 10), 255, 0, 0, 255),
                "Draws lost their translation when the uniform buffer grew");
            render.ReleaseGeometry(quad);
            check_no_device_errors();
        }},
        {"blending_is_premultiplied", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto quad = compile(backend, rect(0, 0, 10, 10, {128, 0, 0, 128}));
            draw(backend, 64, 32, white, [&] { render.RenderGeometry(quad, {}, 0); });
            check(near(at(5, 5), 255, 127, 127, 255), "Blending is not premultiplied source-over");
            render.ReleaseGeometry(quad);
            check_no_device_errors();
        }},
        {"generated_texture_samples", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const Rml::byte texels[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
            const auto texture = render.GenerateTexture({texels, sizeof texels}, {2, 2});
            const auto quad = compile(backend, rect(0, 0, 40, 40, {255, 255, 255, 255}));
            const auto tiled = compile(backend, rect(0, 0, 40, 40, {255, 255, 255, 255}, 2));
            draw(backend, 64, 64, black, [&] { render.RenderGeometry(quad, on_texel_centers, texture); });
            check(near(at(10, 10), 255, 0, 0, 255) && near(at(30, 10), 0, 255, 0, 255), "Top texels sampled wrongly");
            check(near(at(10, 30), 0, 0, 255, 255) && near(at(30, 30), 255, 255, 255, 255),
                "Bottom texels sampled wrongly");
            // RmlUi's tiled decorators run UVs past 1, so the first texel appears again in each repetition.
            draw(backend, 64, 64, black, [&] { render.RenderGeometry(tiled, on_texel_centers, texture); });
            check(near(at(5, 5), 255, 0, 0, 255) && near(at(25, 5), 255, 0, 0, 255) &&
                near(at(5, 25), 255, 0, 0, 255) && near(at(25, 25), 255, 0, 0, 255),
                "The texture did not repeat past UV 1");
            render.ReleaseGeometry(quad);
            render.ReleaseGeometry(tiled);
            render.ReleaseTexture(texture);
            check_no_device_errors();
        }},
        {"scissor_clips_and_clamps", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto quad = compile(backend, rect(0, 0, 64, 32, red));
            const auto scissored = [&](Rml::Rectanglei region) {
                draw(backend, 64, 32, black, [&] {
                    render.EnableScissorRegion(true);
                    render.SetScissorRegion(region);
                    render.RenderGeometry(quad, {}, 0);
                });
            };
            scissored(Rml::Rectanglei::FromPositionSize({56, 0}, {32, 16}));
            check(near(at(60, 8), 255, 0, 0, 255) && near(at(40, 8), 0, 0, 0, 255), "The scissor region was ignored");
            check(gpu().take_errors().empty(), "A scissor region past the frame edge raised device errors");
            scissored(Rml::Rectanglei::FromPositionSize({64, 0}, {16, 16}));
            check(near(at(60, 8), 0, 0, 0, 255), "A scissor region outside the frame drew");
            render.ReleaseGeometry(quad);
            check_no_device_errors();
        }},
        {"transform_moves_geometry", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto top = compile(backend, rect(0, 0, 10, 10, red));
            const auto bottom = compile(backend, rect(0, 20, 10, 30, red));
            const auto translate = Rml::Matrix4f::Translate(20, 0, 0);
            draw(backend, 64, 32, black, [&] {
                render.SetTransform(&translate);
                render.RenderGeometry(top, {}, 0);
                render.SetTransform(nullptr);
                render.RenderGeometry(bottom, {}, 0);
            });
            check(near(at(25, 5), 255, 0, 0, 255) && near(at(5, 5), 0, 0, 0, 255), "The transform was ignored");
            check(near(at(5, 25), 255, 0, 0, 255) && near(at(25, 25), 0, 0, 0, 255),
                "SetTransform(nullptr) did not restore identity");
            render.ReleaseGeometry(top);
            render.ReleaseGeometry(bottom);
            check_no_device_errors();
        }},
        {"clear_paints_opaque_black", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto quad = compile(backend, rect(0, 0, 10, 10, red));
            draw(backend, 64, 32, white, [&] {
                render.RenderGeometry(quad, {}, 0);
                backend.clear();
                render.RenderGeometry(quad, {20, 0}, 0);
            });
            check(near(at(5, 5), 0, 0, 0, 255), "clear() did not paint opaque black");
            check(near(at(25, 5), 255, 0, 0, 255), "Geometry after clear() did not draw");
            render.ReleaseGeometry(quad);
            check_no_device_errors();
        }},
        {"frame_size_must_match", [] {
            DawnBackend backend(gpu());
            const auto begin = [&] { backend.begin_frame(10, 10); };
            check(!gpu().begin_frame(0, 0) && !gpu().frame().texture, "A zero-size frame was acquired");
            check(throws<std::logic_error>(begin), "begin_frame without a GPU frame did not throw std::logic_error");
            check(gpu().begin_frame(64, 32), "No offscreen frame");
            check(throws<std::invalid_argument>(begin), "begin_frame accepted a size that differs from the GPU frame");
            gpu().end_frame();
            check_no_device_errors();
        }},
        {"workbench_toolbar_renders_on_dawn", [] {
            DawnWorkbench dawn;
            auto& workbench = *dawn.workbench;
            workbench.update(Frame{900, 600}, std::vector<ControlState>(1));
            workbench.place_rail(0, 0, 600);
            workbench.place_toolbar(240, 0, 660);
            check(gpu().begin_frame(900, 600, {1, 0, 1, 1}), "No offscreen frame");
            workbench.render(900, 600);
            gpu().end_frame();
            const auto reset = workbench.bounds("reset");
            const auto surface = opaque(active_color(workbench, "sideBar.background"));
            check(near(at(880, static_cast<int>(reset.y + reset.height * .5f)), surface, 2),
                "The dark toolbar is not the theme's sideBar.background");
            const auto pixels = gpu().read_pixels(gpu().frame().texture, static_cast<int>(reset.x),
                static_cast<int>(reset.y), static_cast<int>(reset.width), static_cast<int>(reset.height));
            // The glyph is drawn in icon.foreground, and the font atlas leaves partly covered pixels at its edges.
            // Untextured geometry would cover each pixel fully. A pixel is covered past halfway from the toolbar
            // color to the glyph color, and partly covered past a quarter. Green rules out the magenta clear color.
            const auto text = opaque(active_color(workbench, "icon.foreground"));
            const auto toward = [&](std::uint8_t value, int channel, int quarters) {
                const int from = surface[channel], to = text[channel];
                return 4 * (value - from) * (to - from) > quarters * (to - from) * (to - from);
            };
            int covered = 0, partly_covered = 0;
            for (std::size_t i = 0; i < pixels.size(); i += 4) {
                if (toward(pixels[i], 0, 2) && toward(pixels[i + 1], 1, 2)) ++covered;
                else if (toward(pixels[i + 1], 1, 1)) ++partly_covered;
            }
            check(covered > 0 && partly_covered > 0, "The toolbar glyph did not render through the font atlas");

            // A 2x2 32-bit uncompressed TGA with BGRA pixels, bottom row first: blue, half-transparent white,
            // then red, green.
            const unsigned char tga[] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 8,
                255, 0, 0, 255, 255, 255, 255, 128, 0, 0, 255, 255, 0, 255, 0, 255};
            const auto directory = std::filesystem::temp_directory_path() / "rmlui_visual_dawn_backend";
            std::filesystem::create_directories(directory);
            const auto file = directory / "texture.tga";
            std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(tga), sizeof tga);
            auto& render = dawn.backend->render_interface();
            Rml::Vector2i size;
            const auto texture = render.LoadTexture(size, file.string());
            std::filesystem::remove_all(directory);
            check(texture && size == Rml::Vector2i(2, 2), "LoadTexture did not read a 32-bit TGA file");
            const auto quad = compile(*dawn.backend, rect(0, 0, 40, 40, {255, 255, 255, 255}));
            draw(*dawn.backend, 64, 64, black, [&] { render.RenderGeometry(quad, on_texel_centers, texture); });
            check(near(at(10, 10), 255, 0, 0, 255) && near(at(30, 30), 128, 128, 128, 255),
                "LoadTexture did not flip, reorder and premultiply the TGA pixels");
            render.ReleaseGeometry(quad);
            render.ReleaseTexture(texture);
            check_no_device_errors();
        }},
        {"clip_mask_set_intersect_and_inverse", [] {
            using Rml::ClipMaskOperation;
            using Operations = std::vector<std::pair<ClipMaskOperation, Rml::CompiledGeometryHandle>>;
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            const auto full = compile(backend, rect(0, 0, 64, 32, red));
            const auto a = compile(backend, rect(0, 0, 32, 32, red));
            const auto b = compile(backend, rect(16, 0, 64, 32, red));
            // Each frame enables the clip mask, renders the operations into it and draws a full-frame red quad.
            const auto clip = [&](const Operations& operations) {
                draw(backend, 64, 32, black, [&] {
                    render.EnableClipMask(true);
                    for (const auto& [operation, geometry] : operations)
                        render.RenderToClipMask(operation, geometry, {});
                    render.RenderGeometry(full, {}, 0);
                });
            };
            clip({{ClipMaskOperation::Set, a}});
            check(near(at(16, 16), 255, 0, 0, 255) && near(at(48, 16), 0, 0, 0, 255),
                "Set did not clip to its geometry");
            clip({{ClipMaskOperation::Set, a}, {ClipMaskOperation::Intersect, b}});
            check(near(at(24, 8), 255, 0, 0, 255) && near(at(8, 8), 0, 0, 0, 255) && near(at(48, 8), 0, 0, 0, 255),
                "Intersect did not clip to both geometries");
            clip({{ClipMaskOperation::SetInverse, a}});
            check(near(at(48, 16), 255, 0, 0, 255) && near(at(16, 16), 0, 0, 0, 255),
                "SetInverse did not clip to the outside of its geometry");
            // A second Set within a frame replaces the first mask, and Intersect also narrows an inverse mask.
            clip({{ClipMaskOperation::Set, b}, {ClipMaskOperation::Set, a}});
            check(near(at(16, 16), 255, 0, 0, 255) && near(at(48, 16), 0, 0, 0, 255),
                "Set did not replace the earlier mask");
            clip({{ClipMaskOperation::SetInverse, a}, {ClipMaskOperation::Intersect, b}});
            check(near(at(48, 8), 255, 0, 0, 255) && near(at(8, 8), 0, 0, 0, 255) && near(at(24, 8), 0, 0, 0, 255),
                "Intersect did not narrow an inverse mask");
            draw(backend, 64, 32, black, [&] {
                render.EnableClipMask(true);
                render.RenderToClipMask(ClipMaskOperation::Set, a, {});
                render.EnableClipMask(false);
                render.RenderGeometry(full, {}, 0);
            });
            check(near(at(16, 16), 255, 0, 0, 255) && near(at(48, 16), 255, 0, 0, 255),
                "Geometry stayed clipped after EnableClipMask(false)");
            render.ReleaseGeometry(full);
            render.ReleaseGeometry(a);
            render.ReleaseGeometry(b);
            check_no_device_errors();
        }},
        {"registered_texture_draws_without_copy", [] {
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
            descriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
            descriptor.dimension = WGPUTextureDimension_2D;
            descriptor.size = {4, 4, 1};
            descriptor.format = WGPUTextureFormat_RGBA8Unorm;
            const auto texture = wgpuDeviceCreateTexture(gpu().device(), &descriptor);
            // Writes one color into each column of the 4x4 texture, from left to right.
            const auto fill = [&](const std::array<Pixel, 4>& columns) {
                std::vector<std::uint8_t> texels;
                for (int row = 0; row < 4; ++row)
                    for (const auto& color : columns) texels.insert(texels.end(), color.begin(), color.end());
                WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
                destination.texture = texture;
                WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
                layout.bytesPerRow = 16;
                layout.rowsPerImage = 4;
                wgpuQueueWriteTexture(gpu().queue(), &destination, texels.data(), texels.size(), &layout,
                    &descriptor.size);
            };
            const Pixel green_texel{0, 255, 0, 255}, red_texel{255, 0, 0, 255};
            fill({green_texel, green_texel, green_texel, green_texel});
            const auto handle = backend.register_texture(texture);
            const auto quad = compile(backend, rect(0, 0, 40, 40, {255, 255, 255, 255}));
            const auto draw_quad = [&] {
                draw(backend, 64, 64, black, [&] { render.RenderGeometry(quad, {}, handle); });
            };
            draw_quad();
            check(near(at(20, 20), 0, 255, 0, 255), "The registered texture did not draw");
            // Texels written after registration reach the next frame. The new right column stays out of the left
            // edge, where repeat addressing would blend it in.
            fill({green_texel, green_texel, green_texel, red_texel});
            draw_quad();
            check(near(at(0, 20), 0, 255, 0, 255), "The registered texture repeated past its edge");
            check(near(at(39, 20), 255, 0, 0, 255), "The registered texture was copied");
            check(backend.release_texture(handle) && !backend.release_texture(handle),
                "release_texture did not release the handle exactly once");
            descriptor.usage = WGPUTextureUsage_CopyDst;
            const auto unbindable = wgpuDeviceCreateTexture(gpu().device(), &descriptor);
            check(throws<std::invalid_argument>([&] { backend.register_texture(unbindable); }),
                "register_texture accepted a texture without TextureBinding usage");
            wgpuTextureRelease(unbindable);
            render.ReleaseGeometry(quad);
            wgpuTextureRelease(texture);
            check_no_device_errors();
        }},
        {"unsupported_features_warn_once", [] {
            RecordingLog recorded;
            DawnBackend backend(gpu());
            auto& render = backend.render_interface();
            // Whether the call returns 0 and logs exactly one warning that names the kind.
            const auto warns_once = [&](const char* kind, const auto& call) {
                const auto logged = recorded.messages.size();
                const bool zero = call() == 0;
                return zero && recorded.messages.size() == logged + 1 &&
                    recorded.messages.back().first == Rml::Log::LT_WARNING &&
                    recorded.messages.back().second.find(std::string("DawnBackend does not support ") + kind) !=
                        std::string::npos;
            };
            check(warns_once("layers", [&] { return render.PushLayer(); }), "PushLayer did not warn once about layers");
            check(warns_once("filters", [&] { return render.CompileFilter("blur", {}); }),
                "CompileFilter did not warn once about filters");
            check(warns_once("shaders", [&] { return render.CompileShader("linear-gradient", {}); }),
                "CompileShader did not warn once about shaders");
            const auto logged = recorded.messages.size();
            check(render.PushLayer() == 0 && recorded.messages.size() == logged, "A second PushLayer warned again");
            check_no_device_errors();
        }},
        {"collection_paints_its_part_background", [] {
            DawnWorkbench dawn;
            auto& workbench = *dawn.workbench;
            workbench.update(Frame{900, 600}, std::vector<ControlState>(1));
            const CollectionSnapshot snapshot{"probe", "Probe", CollectionState::Ready, {}, {{"a", "A"}, {"b", "B"}}};
            workbench.place_collection(snapshot, {40, 40, 300, 200}, "probe");
            check(workbench.select_collection_row("a", "probe"), "Row a of the probe collection was not selected");
            // A list selects with list.activeSelectionBackground while it has focus.
            check(workbench.focus_collection("probe"), "The probe collection did not take focus");
            workbench.update(Frame{900, 600}, std::vector<ControlState>(1));
            check(gpu().begin_frame(900, 600), "No offscreen frame");
            workbench.render(900, 600);
            gpu().end_frame();
            // .workbench-collection clips its rows with overflow-y: auto and paints sideBar.background, as VS Code's
            // side bar does beneath its lists. The selected row blends the translucent list.activeSelectionBackground
            // over it.
            const auto beneath = opaque(active_color(workbench, "sideBar.background"));
            check(near(at(320, 52), drawn_over(active_color(workbench, "list.activeSelectionBackground"), beneath), 2),
                "The selected row is not list.activeSelectionBackground over sideBar.background");
            check(near(at(320, 200), beneath, 2), "The list background is not sideBar.background");
            check_no_device_errors();
        }},
        {"workbench_log_receives_backend_warnings", [] {
            // Declared before the workbench, so that it outlives every message.
            std::vector<std::string> logged;
            DawnWorkbench dawn([&](std::string_view message) { logged.emplace_back(message); });
            // RmlUi compiles the blur filter when it first renders the host document's element.
            HostDocument document(*dawn.workbench,
                host_document("div { display: block; width: 64px; height: 64px; filter: blur(2px); }", "<div/>"));
            document.render();
            document.render();
            check(count_containing(logged, "DawnBackend does not support filters") == 1,
                "Options::log did not receive the filter warning exactly once");
            check_no_device_errors();
        }},
        {"box_shadow_draws_no_shadow", [] {
            std::vector<std::string> logged;
            DawnWorkbench dawn([&](std::string_view message) { logged.emplace_back(message); });
            // RmlUi draws a box-shadow element's background, border and shadow into a layer at the frame's origin,
            // saves the layer as a texture and draws that texture over the element and its shadow. It renders the
            // layer only while the texture is missing, so the first frame matters.
            HostDocument document(*dawn.workbench, host_document(
                "#card { position: absolute; left: 100px; top: 100px; width: 120px; height: 80px;"
                " background-color: #c82828; box-shadow: #000000 16px 16px 0px 8px; }"
                "#inner { position: absolute; left: 20px; top: 20px; width: 80px; height: 40px;"
                " background-color: #28c828; }",
                "<div id=\"card\"><div id=\"inner\"/></div>"));
            for (int frame = 0; frame < 2; ++frame) {
                document.render();
                check(is_page(at(10, 10)), "A layer drew into the frame's corner");
                check(is_page(at(230, 150)), "The box-shadow texture drew over the shadow");
                // The saved layer is transparent, and it holds the element's own background too.
                check(is_page(at(105, 105)), "The box-shadow texture drew over its element");
                check(near(at(160, 140), 0x28, 0xc8, 0x28, 255), "The box-shadow element's content did not draw");
            }
            check(count_containing(logged, "DawnBackend does not support layers") == 1,
                "The layers warning did not arrive exactly once");
            check_no_device_errors();
        }},
        {"layered_effects_draw_nothing", [] {
            std::vector<std::string> logged;
            DawnWorkbench dawn([&](std::string_view message) { logged.emplace_back(message); });
            // The rounded box clips its children with a mask, which the filtered child applies inside its layer. A
            // backdrop filter pops its layer before its element draws.
            HostDocument document(*dawn.workbench, host_document(
                "#box { position: absolute; left: 300px; top: 100px; width: 200px; height: 100px;"
                " border-radius: 8px; overflow: hidden; background-color: #c8c828; }"
                "#blurred { position: absolute; left: 0px; top: 0px; width: 100px; height: 100px;"
                " background-color: #c82828; filter: blur(2px); }"
                "#after { position: absolute; left: 100px; top: 0px; width: 100px; height: 100px;"
                " background-color: #28c828; }"
                "#masked { position: absolute; left: 300px; top: 250px; width: 100px; height: 100px;"
                " background-color: #c82828; mask-image: linear-gradient(#fff, #fff); }"
                "#backdrop { position: absolute; left: 450px; top: 250px; width: 100px; height: 100px;"
                " background-color: #2828c8; backdrop-filter: blur(2px); }",
                "<div id=\"box\"><div id=\"blurred\"/><div id=\"after\"/></div>"
                "<div id=\"masked\"/><div id=\"backdrop\"/>"));
            for (int frame = 0; frame < 2; ++frame) {
                document.render();
                check(near(at(350, 150), 0xc8, 0xc8, 0x28, 255), "The filtered element drew");
                // RmlUi does not reapply that mask after the layer, so the sibling draws through it, and the box's
                // rounded corner still clips the sibling.
                check(near(at(450, 150), 0x28, 0xc8, 0x28, 255) && is_page(at(499, 100)),
                    "The sibling after a filtered element lost its clip mask");
                check(is_page(at(350, 300)), "The masked element drew");
                check(near(at(500, 300), 0x28, 0x28, 0xc8, 255), "The element with a backdrop filter did not draw");
            }
            // The filter pushes a layer in every frame.
            check(count_containing(logged, "DawnBackend does not support layers") == 1,
                "The layers warning did not arrive exactly once");
            check_no_device_errors();
        }},
        {"popups_cast_no_shadow_without_layers", [] {
            std::vector<std::string> logged;
            DawnWorkbench dawn([&](std::string_view message) { logged.emplace_back(message); });
            auto& workbench = *dawn.workbench;
            check(!dawn.backend->supports_layers(), "DawnBackend reports layer support");
            const auto& sheet = workbench.theme_stylesheet();
            check(sheet.find("--vscode-shadow-lg: none;") != std::string::npos &&
                sheet.find("--vscode-shadow-xl: none;") != std::string::npos,
                "The theme sheet kept its shadows on a backend without layers");
            // A shadow filter would draw the popup into a layer, which draws nothing on Dawn.
            const auto popup_pixel = [&] {
                check(gpu().begin_frame(900, 600, {1, 0, 1, 1}), "No offscreen frame");
                workbench.render_quick_pick(900, 600);
                gpu().end_frame();
                const auto field = workbench.quick_pick_bounds();
                return at(static_cast<int>(field.x - 4), static_cast<int>(field.y + field.height * .5f));
            };
            workbench.update(Frame{900, 600}, std::vector<ControlState>(1));
            workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
            workbench.place_quick_pick({{"alpha", "Alpha", "", ""}}, {0, 0, 900, 600});
            const auto surface = opaque(active_color(workbench, "quickInput.background"));
            for (int frame = 0; frame < 2; ++frame)
                check(near(popup_pixel(), surface, 2), "The open Quick Pick is not quickInput.background on Dawn");
            workbench.close_quick_pick();
            check(count_containing(logged, "DawnBackend does not support layers") == 0,
                "The workbench's popups pushed a layer on Dawn");
            check(logged.empty(), "The workbench's own sheets logged a message on Dawn");
            check_no_device_errors();
        }},
    });
}
