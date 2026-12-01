#include <rmlui_visual/gpu_device.hpp>

#include "studio.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

namespace {

using namespace rmlui_visual;

constexpr int window_width = 1280, window_height = 800;
// Seconds before a frame that the window surface could not take is tried again.
constexpr double redraw_retry = .05;

// Draws a frame, then polls for events when another frame is needed, and otherwise waits for input, a job completion
// or a window event, or until RmlUi's next update for a caret blink or a transition. A minimized window has no
// framebuffer, so the loop waits for events, and a frame that the surface could not take is tried again shortly.
int run_studio(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Studio studio(window, font);
    while (!glfwWindowShouldClose(window)) {
        int width = 0, height = 0, framebuffer_width = 0, framebuffer_height = 0;
        glfwGetWindowSize(window, &width, &height);
        glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
        const bool empty = width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0;
        const bool drawn = studio.draw_frame(width, height, framebuffer_width, framebuffer_height);
        // Exit asks the window to close from inside the frame, which waiting would delay until the next event.
        if (glfwWindowShouldClose(window)) break;
        if (!drawn) {
            if (empty) glfwWaitEvents();
            else glfwWaitEventsTimeout(redraw_retry);
        } else if (studio.frame_needed()) {
            glfwPollEvents();
        } else if (const double timeout = studio.idle_timeout(); std::isinf(timeout)) {
            glfwWaitEvents();
        } else {
            glfwWaitEventsTimeout(timeout);
        }
    }
    return 0;
}

}

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3 || (argc == 3 && std::string_view(argv[2]) != "--check")) {
        std::fprintf(stderr, "Usage: rmlui_visual_studio font-file [--check]\n");
        return 2;
    }
    const bool check = argc == 3;
    std::ifstream file(std::filesystem::u8path(argv[1]), std::ios::binary);
    const std::vector<unsigned char> font{std::istreambuf_iterator<char>(file), {}};
    if (font.empty()) {
        std::fprintf(stderr, "Supply a readable TTF or OTF font file\n");
        return 1;
    }
    if (!glfwInit()) {
        std::fprintf(stderr, "Cannot initialize GLFW\n");
        return 1;
    }
    // Dawn owns the window's surface, so the window has no client API. The check draws offscreen in a hidden window.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, check ? GLFW_FALSE : GLFW_TRUE);
    auto* window = glfwCreateWindow(window_width, window_height, "Studio", nullptr, nullptr);
    int status = 1;
    if (!window) {
        std::fprintf(stderr, "Cannot create the studio window\n");
    } else {
        try {
            status = check ? run_studio_check(window, font) : run_studio(window, font);
        } catch (const GpuUnavailable& error) {
            std::fprintf(stderr, "The studio needs a Vulkan GPU: %s\n", error.what());
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
        }
        glfwDestroyWindow(window);
    }
    glfwTerminate();
    return status;
}
