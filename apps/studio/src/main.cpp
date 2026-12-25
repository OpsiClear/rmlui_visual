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
#include <rmlui_visual/viewport_image.hpp>

#include "studio.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
#include <lodepng.h>
#endif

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

struct CliOptions {
    std::filesystem::path font, capture_dir;
    int width = 1280, height = 800;
    bool check = false;
    bool offscreen = false;
    bool system_frame = false;
    bool print_port = false;
    std::optional<std::chrono::seconds> max_seconds;
    std::optional<StudioWebBridgeOptions> web_bridge;
    AgentDangerousAccess dangerous_access = AgentDangerousAccess::Disabled;
};

// --print-port normally drains stdin until EOF. Capture mode takes one local request at a time.
int read_stdin(bool capture) {
    unsigned char buffer[256];
    unsigned size = capture ? 1 : sizeof(buffer);
#ifdef _WIN32
    const auto input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || input == INVALID_HANDLE_VALUE) return EOF;
    switch (GetFileType(input)) {
    case FILE_TYPE_CHAR: {
        DWORD mode = 0;
        if (!GetConsoleMode(input, &mode)) break;
        if (!_kbhit()) return 0;
        const int key = _getch();
        return key == 26 ? EOF : key;
    }
    case FILE_TYPE_PIPE: {
        DWORD available = 0;
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) return EOF;
        if (available == 0) return 0;
        size = std::min(size, static_cast<unsigned>(available));
        break;
    }
    case FILE_TYPE_DISK: break;
    default: return EOF;
    }
    DWORD count = 0;
    if (!ReadFile(input, buffer, size, &count, nullptr) || count == 0) return EOF;
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) return 0;
    if (input.revents & (POLLNVAL | POLLERR)) return EOF;
    if (!(input.revents & (POLLIN | POLLHUP))) return 0;
    if (read(STDIN_FILENO, buffer, size) <= 0) return EOF;
#endif
    return buffer[0];
}

#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
void capture_frame(Studio& studio, const std::filesystem::path& directory, unsigned number) {
    const auto& frame = studio.gpu.frame();
    const auto pixels = studio.gpu.read_pixels(frame.texture, 0, 0, frame.width, frame.height);
    const auto errors = studio.gpu.take_errors();
    if (!errors.empty()) throw std::runtime_error("Studio capture: " + errors.front());
    std::vector<unsigned char> png;
    if (const auto error = lodepng::encode(png, pixels, frame.width, frame.height))
        throw std::runtime_error(std::string("Studio capture: ") + lodepng_error_text(error));

    std::filesystem::create_directories(directory);
    const auto path = directory / ("frame-" + std::to_string(number) + ".png");
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    file.close();
    if (!file) throw std::runtime_error("Cannot write Studio frame: " + path.u8string());
    std::printf("STUDIO_FRAME=%u\n", number);
    std::fflush(stdout);
}
#endif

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

std::vector<unsigned char> load_sibling_semibold(const std::filesystem::path& regular_path) {
    const auto stem = regular_path.stem().u8string();
    const auto pos = stem.find("-Regular");
    if (pos == std::string::npos) return {};
    auto bold_name = stem;
    bold_name.replace(pos, 8, "-Semibold");
    const auto bold_path = regular_path.parent_path() /
        (std::filesystem::u8path(bold_name).native() + regular_path.extension().native());
    std::ifstream file(bold_path, std::ios::binary);
    if (!file) return {};
    return {std::istreambuf_iterator<char>(file), {}};
}

// Draws a frame, then polls for events when another frame is needed, and otherwise waits for input, a job completion,
// a web bridge wake, or a window event, or until RmlUi's next update for a caret blink or a transition.
int run_studio(GLFWwindow* window, const std::vector<unsigned char>& font,
        const std::vector<unsigned char>& bold_font, const CliOptions& cli) {
    StudioOptions options;
    options.offscreen = cli.offscreen;
    if (cli.system_frame) options.title_bar = TitleBar::Native;
    options.web_bridge = cli.web_bridge;
    options.dangerous_access = cli.dangerous_access;
    if (!bold_font.empty()) options.bold_font = &bold_font;
    Studio studio(window, font, std::move(options));
    if (cli.print_port && studio.web_bridge_port() != 0) {
        std::printf("WEB_BRIDGE_PORT=%u\n", static_cast<unsigned>(studio.web_bridge_port()));
        std::fflush(stdout);
    }
    const auto started = Clock::now();
    const bool capture = !cli.capture_dir.empty();
    const bool poll_stdin = cli.print_port || capture;
    bool requested = false;
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
    unsigned captured = 0;
#endif
    for (;;) {
        if (cli.max_seconds && Clock::now() - started >= *cli.max_seconds) return 0;
        if (poll_stdin && !requested) {
            const int command = read_stdin(capture);
            if (command == EOF) return 0;
            if (capture && (command == 'd' || command == 'l')) {
                studio.frame.light = command == 'l';
                requested = true;
            }
        }
        int width = 0, height = 0, framebuffer_width = 0, framebuffer_height = 0;
        if (cli.offscreen) {
            width = framebuffer_width = cli.width;
            height = framebuffer_height = cli.height;
        } else {
            glfwGetWindowSize(window, &width, &height);
            glfwGetFramebufferSize(window, &framebuffer_width, &framebuffer_height);
        }
        const bool empty = width <= 0 || height <= 0 || framebuffer_width <= 0 || framebuffer_height <= 0;
        const bool drawn = studio.draw_frame(width, height, framebuffer_width, framebuffer_height);
        // Exit asks the window to close from inside the frame, which waiting would delay until the next event.
        const auto next = studio.next_step(drawn, empty);
        if (next.step == LoopStep::Close) return 0;
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
        // Only read back a completed composite after all immediate and scheduled UI updates have settled.
        if (requested && drawn && next.step == LoopStep::Wait) {
            capture_frame(studio, cli.capture_dir, ++captured);
            requested = false;
        }
#endif
        double wait = next.step == LoopStep::Poll ? 0.0 :
            (next.step == LoopStep::WaitTimeout ? next.timeout : std::numeric_limits<double>::infinity());
        if (poll_stdin) wait = std::min(wait, 0.05);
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
    const auto bold_font = load_sibling_semibold(cli.font);
    if (!glfwInit()) {
        std::fprintf(stderr, "Cannot initialize GLFW\n");
        return 1;
    }
    // Dawn owns the window's surface, so the window has no client API. Offscreen/check draws in a hidden window.
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, (cli.check || cli.offscreen) ? GLFW_FALSE : GLFW_TRUE);
    auto* window = glfwCreateWindow(cli.width, cli.height, "Studio", nullptr, nullptr);
    int status = 1;
    if (!window) {
        std::fprintf(stderr, "Cannot create the studio window\n");
    } else {
        try {
            status = cli.check ? run_studio_check(window, font) : run_studio(window, font, bold_font, cli);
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
std::filesystem::path cli_path(const Char* value) {
#ifdef _WIN32
    return std::filesystem::path(value);
#else
    return std::filesystem::u8path(value);
#endif
}

template <typename Char>
std::optional<CliOptions> parse_cli(int argc, Char** argv) {
    if (argc < 2) return std::nullopt;
    CliOptions cli;
    cli.font = cli_path(argv[1]);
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
        } else if (flag == "--system-frame") {
            cli.system_frame = true;
        } else if (flag == "--size") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            const auto size = ascii_flag(*arg);
            const auto split = size.find('x');
            if (split == std::string::npos) return std::nullopt;
            const std::string_view text(size);
            cli.width = read_number(text.substr(0, split), viewport_image_max_dimension);
            cli.height = read_number(text.substr(split + 1), viewport_image_max_dimension);
            if (!cli.width || !cli.height || cli.width > viewport_image_max_pixels / cli.height)
                throw std::invalid_argument("Invalid Studio frame size");
        } else if (flag == "--capture-dir") {
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
            const auto arg = next_raw();
            if (!arg || !**arg) return std::nullopt;
            cli.capture_dir = cli_path(*arg);
#else
            throw std::invalid_argument("--capture-dir requires a Studio build with RMLUI_VISUAL_BUILD_TESTS");
#endif
        } else if (flag == "--print-port") {
            cli.print_port = true;
        } else if (flag == "--max-seconds") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            cli.max_seconds = std::chrono::seconds(read_number(ascii_flag(*arg), std::numeric_limits<unsigned>::max()));
        } else if (flag == "--allow-dangerous-agent-access" || flag == "--dangerously-skip-permissions") {
            const auto access = flag == "--allow-dangerous-agent-access" ?
                AgentDangerousAccess::Available : AgentDangerousAccess::Enabled;
            if (cli.dangerous_access != AgentDangerousAccess::Disabled && cli.dangerous_access != access)
                throw std::invalid_argument(
                    "Cannot combine --allow-dangerous-agent-access and --dangerously-skip-permissions");
            cli.dangerous_access = access;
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
        } else if (flag == "--agent") {
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->share_agent = true;
        } else if (flag == "--agent-tools") {
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->share_agent_tools = true;
        } else if (flag == "--web-token") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->auth_token = ascii_flag(*arg);
        } else if (flag == "--web-static") {
            const auto arg = next_raw();
            if (!arg) return std::nullopt;
            if (!cli.web_bridge) cli.web_bridge.emplace();
            cli.web_bridge->static_dir = cli_path(*arg);
#endif
        } else {
            return std::nullopt;
        }
    }
    if (!cli.capture_dir.empty() && (!cli.offscreen || cli.check))
        throw std::invalid_argument("--capture-dir requires --offscreen without --check");
    if (cli.web_bridge && cli.web_bridge->share_agent_tools &&
        (!cli.web_bridge->share_agent || cli.web_bridge->auth_token.empty()))
        throw std::invalid_argument("--agent-tools requires --agent and --web-token");
    if (cli.web_bridge && cli.web_bridge->share_agent && cli.web_bridge->auth_token.empty())
        throw std::invalid_argument("--agent requires --web-token to share Assistant with web clients");
    return cli;
}

void print_usage(std::FILE* stream) {
    std::fprintf(stream, "Usage: rmlui_visual_studio font-file [--check] [--system-frame] [--size WIDTHxHEIGHT]"
        " [--offscreen] [--max-seconds n]"
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
        " [--capture-dir dir]"
#endif
        " [--allow-dangerous-agent-access | --dangerously-skip-permissions]"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        " [--web-bridge port] [--web-host host] [--web-token token [--agent [--agent-tools]]]"
        " [--web-static dir] [--print-port]\n"
        "  --agent-tools  Allow trusted, authenticated clients to register Assistant tools"
#endif
        "\n  --system-frame  Use OS window controls instead of a custom frame\n"
        "  --size  Set the initial window or offscreen frame size (default 1280x800)\n"
#ifdef RMLUI_VISUAL_STUDIO_SCREENSHOTS
        "  --capture-dir  Offscreen only: send d (dark) or l (light) on stdin to save each idle frame-N.png;"
        " EOF exits\n"
#endif
        "  --allow-dangerous-agent-access  Start with standard approvals; allow chat clients to skip them later\n"
        "  --dangerously-skip-permissions  Start without approval prompts for eligible Assistant tools\n"
        "  Warning: Either flag authorizes all trusted chat clients in this session, not just the local user.\n");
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
            print_usage(stderr);
            return 2;
        }
        if (argc == 2 && cli->font == "--help") {
            print_usage(stdout);
            return 0;
        }
        return run_with_font(*cli);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
