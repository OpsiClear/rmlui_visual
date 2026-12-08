#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#else
#include <poll.h>
#include <unistd.h>
#endif

#include <rmlui_visual/gpu_device.hpp>

#include "studio.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace rmlui_visual;
using Clock = std::chrono::steady_clock;

constexpr int window_width = 1280, window_height = 800;

struct CliOptions {
    std::filesystem::path font;
    bool check = false;
    bool offscreen = false;
    bool print_port = false;
    std::optional<std::chrono::seconds> max_seconds;
    std::optional<StudioWebBridgeOptions> web_bridge;
};

bool stdin_closed() {
    char buffer[256];
#ifdef _WIN32
    const auto input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || input == INVALID_HANDLE_VALUE) return true;
    switch (GetFileType(input)) {
    case FILE_TYPE_CHAR: {
        DWORD mode = 0;
        if (GetConsoleMode(input, &mode)) return _kbhit() && _getch() == 26;
        DWORD count = 0;
        return !ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0;
    }
    case FILE_TYPE_PIPE: {
        DWORD available = 0;
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) return true;
        if (available == 0) return false;
        DWORD count = 0;
        return !ReadFile(input, buffer, std::min(available, DWORD(sizeof(buffer))), &count, nullptr) || count == 0;
    }
    case FILE_TYPE_DISK: {
        DWORD count = 0;
        return !ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0;
    }
    default:
        return true;
    }
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) return false;
    if (input.revents & (POLLNVAL | POLLERR)) return true;
    return (input.revents & (POLLIN | POLLHUP)) && read(STDIN_FILENO, buffer, sizeof(buffer)) == 0;
#endif
}

unsigned read_number(std::string_view text, unsigned maximum) {
    unsigned result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || result > maximum)
        throw std::invalid_argument("Invalid number: " + std::string(text));
    return result;
}

std::string ascii_flag(std::string_view text) { return std::string(text); }
#ifdef _WIN32
std::string ascii_flag(std::wstring_view text) {
    std::string out;
    out.reserve(text.size());
    for (wchar_t ch : text) {
        if (ch < 0 || ch > 0x7f) throw std::invalid_argument("Invalid ASCII CLI argument");
        out.push_back(static_cast<char>(ch));
    }
    return out;
}
#endif

// Draws a frame, then polls for events when another frame is needed, and otherwise waits for input, a job completion,
// a web bridge wake, or a window event, or until RmlUi's next update for a caret blink or a transition.
int run_studio(GLFWwindow* window, const std::vector<unsigned char>& font, const CliOptions& cli) {
    StudioOptions options;
    options.offscreen = cli.offscreen;
    options.web_bridge = cli.web_bridge;
    Studio studio(window, font, std::move(options));
    if (cli.print_port && studio.web_bridge_port() != 0) {
        std::printf("WEB_BRIDGE_PORT=%u\n", static_cast<unsigned>(studio.web_bridge_port()));
        std::fflush(stdout);
    }
    const auto started = Clock::now();
    for (;;) {
        if (cli.max_seconds && Clock::now() - started >= *cli.max_seconds) return 0;
        if (cli.print_port && stdin_closed()) return 0;
        int width = 0, height = 0, framebuffer_width = 0, framebuffer_height = 0;
        if (cli.offscreen) {
            width = framebuffer_width = window_width;
            height = framebuffer_height = window_height;
        } else {
            glfwGetWindowSize(window, &width, &height);
            glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
        }
        const bool empty = width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0;
        const bool drawn = studio.draw_frame(width, height, framebuffer_width, framebuffer_height);
        // Exit asks the window to close from inside the frame, which waiting would delay until the next event.
        const auto next = studio.next_step(drawn, empty);
        if (next.step == LoopStep::Close) return 0;
        double wait = next.step == LoopStep::Poll ? 0.0 :
            (next.step == LoopStep::WaitTimeout ? next.timeout : std::numeric_limits<double>::infinity());
        if (cli.print_port) wait = std::min(wait, 0.05);
        if (cli.max_seconds) {
            const auto remaining = std::chrono::duration<double>(*cli.max_seconds - (Clock::now() - started)).count();
            if (remaining <= 0) return 0;
            wait = std::min(wait, remaining);
        }
        if (wait <= 0) glfwPollEvents();
        else if (std::isinf(wait)) glfwWaitEvents();
        else glfwWaitEventsTimeout(wait);
    }
    return 0;
}

int run_with_font(const CliOptions& cli) {
    std::ifstream file(cli.font, std::ios::binary);
    const std::vector<unsigned char> font{std::istreambuf_iterator<char>(file), {}};
    if (font.empty()) {
        std::fprintf(stderr, "Supply a readable TTF or OTF font file\n");
        return 1;
    }
    if (!glfwInit()) {
        std::fprintf(stderr, "Cannot initialize GLFW\n");
        return 1;
    }
    // Dawn owns the window's surface, so the window has no client API. Offscreen/check draws in a hidden window.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, (cli.check || cli.offscreen) ? GLFW_FALSE : GLFW_TRUE);
    auto* window = glfwCreateWindow(window_width, window_height, "Studio", nullptr, nullptr);
    int status = 1;
    if (!window) {
        std::fprintf(stderr, "Cannot create the studio window\n");
    } else {
        try {
            status = cli.check ? run_studio_check(window, font) : run_studio(window, font, cli);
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

template <typename Char>
std::optional<CliOptions> parse_cli(int argc, Char** argv) {
    if (argc < 2) return std::nullopt;
    CliOptions cli;
    cli.font = std::filesystem::path(argv[1]);
#ifndef _WIN32
    cli.font = std::filesystem::u8path(argv[1]);
#endif
    for (int i = 2; i < argc; ++i) {
        const auto flag = ascii_flag(argv[i]);
        auto next_raw = [&]() -> std::optional<Char*> {
            if (++i >= argc) return std::nullopt;
            return argv[i];
        };
        if (flag == "--check") {
            cli.check = true;
        } else if (flag == "--offscreen") {
            cli.offscreen = true;
        } else if (flag == "--print-port") {
            cli.print_port = true;
        } else if (flag == "--max-seconds") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            cli.max_seconds = std::chrono::seconds(read_number(ascii_flag(*arg), std::numeric_limits<unsigned>::max()));
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        } else if (flag == "--web-bridge") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->port = static_cast<std::uint16_t>(read_number(ascii_flag(*arg), 65535));
        } else if (flag == "--web-host") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->host = ascii_flag(*arg);
        } else if (flag == "--web-token") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->auth_token = ascii_flag(*arg);
        } else if (flag == "--web-static") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
#ifdef _WIN32
            cli.web_bridge->static_dir = std::filesystem::path(*arg);
#else
            cli.web_bridge->static_dir = std::filesystem::u8path(*arg);
#endif
#endif
        } else {
            return std::nullopt;
        }
    }
    return cli;
}

void print_usage() {
    std::fprintf(stderr, "Usage: rmlui_visual_studio font-file [--check] [--offscreen] [--max-seconds n]"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        " [--web-bridge port] [--web-host host] [--web-token token] [--web-static dir] [--print-port]"
#endif
        "\n");
}

}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        const auto cli = parse_cli(argc, argv);
        if (!cli) {
            print_usage();
            return 2;
        }
        return run_with_font(*cli);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
