#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/workbench.hpp>

#include "check.hpp"

#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderInterface.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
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

    DawnWorkbench() {
        Options options;
        options.controls = {{"reset", Section::Toolbar, 0, "R"}};
        options.fonts = {{font.data(), font.size(), "Workbench Sans"}};
        auto owned = std::make_unique<DawnBackend>(gpu());
        backend = owned.get();
        workbench = std::make_unique<Workbench>(hidden.window, std::move(options), std::move(owned));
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
            check(near(at(880, static_cast<int>(reset.y + reset.height * .5f)), 0x25, 0x25, 0x26, 255, 2),
                "The dark toolbar is not --color-surface");
            const auto pixels = gpu().read_pixels(gpu().frame().texture, static_cast<int>(reset.x),
                static_cast<int>(reset.y), static_cast<int>(reset.width), static_cast<int>(reset.height));
            // The glyph is drawn in the light --color-fg, and the font atlas leaves partly covered pixels at its
            // edges. Untextured geometry would cover each pixel fully. Green rules out the magenta clear color.
            int covered = 0, partly_covered = 0;
            for (std::size_t i = 0; i < pixels.size(); i += 4) {
                if (pixels[i] > 0x80 && pixels[i + 1] > 0x80) ++covered;
                else if (pixels[i + 1] > 0x40) ++partly_covered;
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
    });
}
