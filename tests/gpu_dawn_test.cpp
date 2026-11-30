#include <rmlui_visual/gpu_device.hpp>

#include "check.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

std::string font_path;

bool near(const std::uint8_t* pixel, int r, int g, int b, int a, int tolerance) {
    const int expected[] = {r, g, b, a};
    for (int i = 0; i < 4; ++i)
        if (std::abs(pixel[i] - expected[i]) > tolerance) return false;
    return true;
}

template <typename Error, typename Function>
bool throws(Function function) {
    try {
        function();
    } catch (const Error&) {
        return true;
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
    });
}
