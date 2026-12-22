#include "intents.hpp"
#include "shell.hpp"
#include "studio.hpp"

#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/viewport_image.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <RmlUi/Core.h>
// Socket headers come before GLFW's, which then keeps their APIENTRY.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace rmlui_visual;
using Clock = std::chrono::steady_clock;
using Fonts = std::array<std::vector<unsigned char>, 2>;  // Regular, then semibold.
using ImagePtr = std::shared_ptr<const hx::Image>;
using Log = std::function<void(std::string_view)>;

constexpr auto font_family = "IBM Plex Sans";
constexpr auto content_name = "humanxx";
// The smallest layout that the interface supports, in dp.
constexpr int minimum_width = 980, minimum_height = 650;
// What an arrow key moves by, as shares of the subject and of the view. The latter turns the 3D view by about 5°.
constexpr double slice_step = .01, orbit_step = .0125;
// The commands of the keys 1 to 4, which are also the toolbar's controls.
constexpr std::array modes{"explore", "scan", "compare", "inspect"};
// Borders between the workbench's regions, and rounding them to pixels, take up to this many window coordinates.
constexpr float layout_slack = 4;
constexpr double busy_interval = 1. / 60, idle_interval = .1;
// Longer than the transport gives an acquisition, so a stalled server is reported by the session's own error.
constexpr auto step_timeout = std::chrono::seconds(200);

struct CliOptions {
    unsigned short port = 8765;
    int width = 1440, height = 900;
    bool check = false;
    std::filesystem::path screenshot;

    bool automated() const { return check || !screenshot.empty(); }
};

void check(bool passed, const std::string& message) {
    if (!passed) throw std::runtime_error(message);
}

void log_to_stderr(std::string_view message) {
    std::fprintf(stderr, "RmlUi: %.*s\n", static_cast<int>(message.size()), message.data());
}

std::string glfw_failure(std::string message) {
    const char* detail = nullptr;
    if (glfwGetError(&detail) != GLFW_NO_ERROR && detail) message.append(": ").append(detail);
    return message;
}

std::vector<unsigned char> read_font(const char* name) {
    const auto path = std::filesystem::u8path(HUMANXX_FONT_DIR) / name;
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file), {}};
    check(!bytes.empty(), "Cannot read the interface font " + path.u8string());
    return bytes;
}

struct Glfw {
    Glfw() {
        if (!glfwInit()) throw std::runtime_error(glfw_failure("Cannot initialize GLFW"));
    }
    ~Glfw() { glfwTerminate(); }
    Glfw(const Glfw&) = delete;
    Glfw& operator=(const Glfw&) = delete;
};

// Window coordinates are those of GLFW's pointer: pixels on Windows and X11, dp on macOS.
struct Surface {
    int width = 0, height = 0;
    int pixel_width = 0, pixel_height = 0;
    float content_scale = 1;  // Framebuffer pixels per dp.

    bool empty() const { return width <= 0 || height <= 0 || pixel_width <= 0 || pixel_height <= 0; }
    float framebuffer_scale() const { return static_cast<float>(pixel_width) / static_cast<float>(width); }
};

Surface measure(GLFWwindow* window) {
    Surface surface;
    glfwGetWindowSize(window, &surface.width, &surface.height);
    glfwGetFramebufferSize(window, &surface.pixel_width, &surface.pixel_height);
    float x = 1, y = 1;
    glfwGetWindowContentScale(window, &x, &y);
    if (std::isfinite(x) && x > 0) surface.content_scale = x;
    return surface;
}

// The scaled default size can exceed a laptop's display.
void fit_to_display(GLFWwindow* window) {
    auto* monitor = glfwGetPrimaryMonitor();
    if (!monitor) return;
    int x = 0, y = 0, across = 0, down = 0, left = 0, top = 0, right = 0, bottom = 0, width = 0, height = 0;
    glfwGetMonitorWorkarea(monitor, &x, &y, &across, &down);
    glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
    glfwGetWindowSize(window, &width, &height);
    across -= left + right;
    down -= top + bottom;
    if (across <= 0 || down <= 0) return;
    width = std::min(width, across);
    height = std::min(height, down);
    glfwSetWindowSize(window, width, height);
    glfwSetWindowPos(window, x + left + (across - width) / 2, y + top + (down - height) / 2);
}

using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;

// Opens the window hidden. Automation leaves it so, and the interactive loop shows it with a frame already drawn.
Window open_window(const CliOptions& cli) {
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
#ifdef __APPLE__
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    Window window(glfwCreateWindow(cli.width, cli.height, "HumanXX", nullptr, nullptr), glfwDestroyWindow);
    if (!window) throw std::runtime_error(glfw_failure("Cannot open an OpenGL 3.3 window"));
    glfwMakeContextCurrent(window.get());
    glfwSwapInterval(cli.automated() ? 0 : 1);
    if (cli.automated()) {
        // The system otherwise limits a window to the desktop's size, and a capture must have the size it asks for.
        // GLFW adds a caption to a lower limit. The workbench draws its title bar in that space, so such a limit would
        // stretch the window.
        const auto surface = measure(window.get());
        check(!surface.empty(), "The window has no drawable area");
        const float unit = surface.content_scale / surface.framebuffer_scale();
        const int width = static_cast<int>(std::lround(cli.width * unit));
        const int height = static_cast<int>(std::lround(cli.height * unit));
        glfwSetWindowSizeLimits(window.get(), GLFW_DONT_CARE, GLFW_DONT_CARE, width, height);
        glfwSetWindowSize(window.get(), width, height);
    } else {
        glfwSetWindowSizeLimits(window.get(), minimum_width, minimum_height, GLFW_DONT_CARE, GLFW_DONT_CARE);
        fit_to_display(window.get());
    }
    return window;
}

// The interface's own RmlUi context beside the workbench's.
class Content {
    Rml::Context* context_ = Rml::CreateContext(content_name, {1, 1});

public:
    Content() { check(context_ != nullptr, "Cannot create the interface context"); }
    ~Content() { Rml::RemoveContext(content_name); }
    Content(const Content&) = delete;
    Content& operator=(const Content&) = delete;
    Rml::Context& operator*() const { return *context_; }
    Rml::Context* operator->() const { return context_; }
};

// Whether the focused form control uses the key itself, so that it is not a shortcut.
bool control_takes(const Rml::Element* focused, int key) {
    if (!focused) return false;
    const auto& tag = focused->GetTagName();
    if (tag == "textarea" || tag == "select") return true;
    if (tag != "input") return false;
    const auto type = focused->GetAttribute<Rml::String>("type", "text");
    if (type == "range") return key == GLFW_KEY_LEFT || key == GLFW_KEY_RIGHT;
    return type == "text" || type == "password";
}

Options workbench_options(hx::Shell& shell, const Fonts& fonts, Log log) {
    Options options;
    options.fonts = {{fonts[0].data(), fonts[0].size(), font_family},
        {fonts[1].data(), fonts[1].size(), font_family, false, true}};
    options.log = std::move(log);
    shell.configure(options);
    return options;
}

// Members are destroyed in reverse. The interface's elements refer to the session and draw with the workbench's
// renderer, so both outlive the content context. The shell registers what the workbench shows, so it comes first.
struct App {
    GLFWwindow* window;
    hx::Session session;
    hx::Shell shell;
    Workbench workbench;
    Content content;
    hx::View view;
    GlfwInput input;

    // Without a settings file, a changed setting lasts as long as the app.
    App(GLFWwindow* target, const Fonts& fonts, unsigned short port, Log log, std::filesystem::path settings = {})
        : window(target), session(port), shell(session, std::move(settings)),
          workbench(target, workbench_options(shell, fonts, std::move(log))), view(*content, session),
          input(target, workbench, *content, routing()) {}

    // Draws a frame into the back buffer. False while the window has no pixels, as when it is minimized.
    bool draw() {
        session.tick();
        const auto surface = measure(window);
        if (surface.empty()) return false;
        // A window smaller than the layout's minimum scales the interface down instead of clipping it.
        const float ratio = std::min({surface.content_scale, surface.pixel_width / static_cast<float>(minimum_width),
            surface.pixel_height / static_cast<float>(minimum_height)});
        Frame frame;
        frame.width = surface.width;
        frame.height = surface.height;
        frame.framebuffer_scale = surface.framebuffer_scale();
        frame.scale = ratio / frame.framebuffer_scale;
        frame.contrast = system_contrast_colors();
        content->SetDimensions({surface.pixel_width, surface.pixel_height});
        // Requests from assistive technology act on the chrome like clicks, which the shell then dispatches.
        workbench.take_accessibility_requests();
        shell.present(workbench, frame, *content);
        view.theme(workbench.theme_stylesheet(), workbench.theme_type());
        // The shell gives the content its density, which the zoom setting changes.
        const float density = content->GetDensityIndependentPixelRatio();
        view.update(static_cast<int>(std::lround(surface.pixel_width / density)),
            static_cast<int>(std::lround(surface.pixel_height / density)), density);
        content->Update();
        workbench.publish_accessibility();
        workbench.render(surface.pixel_width, surface.pixel_height, *content);
        workbench.render_quick_pick(surface.pixel_width, surface.pixel_height);
        return true;
    }

    // A click on the chrome leaves the keyboard with the images, as a click on them does. Follows a button's release.
    void keep_keyboard() {
        if (workbench.keyboard_active() && workbench.focus_origin() == FocusOrigin::Pointer) workbench.clear_focus();
    }

    // Seconds until the next frame without input. The session has no wake-up, so its replies are polled for.
    double delay() const {
        if (session.display().busy) return busy_interval;
        const double wanted = std::min(content->GetNextUpdateDelay(), workbench.next_update_delay());
        return wanted < idle_interval ? std::max(wanted, busy_interval) : idle_interval;
    }

private:
    GlfwInputOptions routing() {
        GlfwInputOptions options;
        options.controller = &shell.controller();
        options.key = [this](int key, int action, int mods) {
            return shell.key(workbench, key, action, mods) || shortcut(key, action, mods);
        };
        options.pointer_release = [this] { keep_keyboard(); };
        return options;
    }

    // The bare keys of the images, while no menu, picker or settings panel is open. Tab, Enter, Space and unclaimed
    // keys go on to the workbench or the interface, whichever has the focus.
    bool shortcut(int key, int action, int mods) {
        if (action == GLFW_RELEASE || (mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER))) return false;
        const bool pressed = action == GLFW_PRESS;
        const auto& display = session.display();
        if (key == GLFW_KEY_ESCAPE) {
            // First leaves the menu bar, takes back a resize or hides a tooltip, which the workbench does.
            if (workbench.menu_bar_focused() || workbench.sash_active() || workbench.bounds("tooltip").width > 0)
                return false;
            if (pressed) session.command(display.confirmation.empty() ? "clear" : "cancel");
            return true;
        }
        // The confirmation covers the controls that the other shortcuts stand for.
        if (!display.confirmation.empty() || control_takes(content->GetFocusElement(), key)) return false;

        // Digits keep their position, which some layouts shift. Letters and signs follow the user's layout.
        for (int i = 0; i < static_cast<int>(modes.size()); ++i) {
            if (key != GLFW_KEY_1 + i && key != GLFW_KEY_KP_1 + i) continue;
            if (pressed) session.command(modes[i]);
            return true;
        }
        const auto move = [&](int x, int y) {
            if (workbench.keyboard_active()) return false;  // The arrows walk the chrome that the keyboard has entered.
            if (hx::targets_volume(display)) session.command("drag", x * orbit_step, -y * orbit_step);
            else session.command("adjust:slice", (x + y) * slice_step);
            return true;
        };
        switch (key) {
        case GLFW_KEY_LEFT: return move(-1, 0);
        case GLFW_KEY_RIGHT: return move(1, 0);
        case GLFW_KEY_DOWN: return move(0, -1);
        case GLFW_KEY_UP: return move(0, 1);
        default: break;
        }
        const char* name = key == GLFW_KEY_UNKNOWN ? nullptr : glfwGetKeyName(key, 0);
        const char typed = name && name[0] && !name[1] ? name[0] : '\0';
        if (typed == '+' || typed == '=' || key == GLFW_KEY_KP_ADD) {
            session.command("wheel", 1);
        } else if (typed == '-' || key == GLFW_KEY_KP_SUBTRACT) {
            session.command("wheel", -1);
        } else if (typed ? typed == 'r' : key == GLFW_KEY_R) {
            if (pressed) session.command("fit");
        } else {
            return false;
        }
        return true;
    }
};

void run(GLFWwindow* window, const Fonts& fonts, unsigned short port) {
    App app(window, fonts, port, log_to_stderr, user_settings_file("humanxx"));
    // Resizing holds this loop on Windows and macOS, which only ask for repaints meanwhile.
    glfwSetWindowUserPointer(window, &app);
    glfwSetWindowRefreshCallback(window, [](GLFWwindow* resized) {
        if (static_cast<App*>(glfwGetWindowUserPointer(resized))->draw()) glfwSwapBuffers(resized);
    });
    bool shown = false;
    while (!glfwWindowShouldClose(window)) {
        if (app.draw()) glfwSwapBuffers(window);
        if (!std::exchange(shown, true)) glfwShowWindow(window);
        glfwWaitEventsTimeout(app.delay());
    }
    glfwSetWindowRefreshCallback(window, nullptr);
    glfwHideWindow(window);  // The session may still be cancelling its request.
}

struct Capture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;  // RGBA8, bottom row first.
};

// Draws a frame and reads it before a swap leaves the back buffer undefined.
Capture capture_frame(App& app) {
    check(app.draw(), "The window has no drawable area");
    Capture capture;
    glfwGetFramebufferSize(app.window, &capture.width, &capture.height);
    check(valid_viewport_image_dimensions(capture.width, capture.height), "The window is too large to capture");
    capture.pixels.resize(static_cast<std::size_t>(capture.width) * capture.height * 4);
    glReadPixels(0, 0, capture.width, capture.height, GL_RGBA, GL_UNSIGNED_BYTE, capture.pixels.data());
    // The window is opaque, whatever alpha blending left in its buffer.
    for (std::size_t i = 3; i < capture.pixels.size(); i += 4) capture.pixels[i] = 255;
    return capture;
}

void save(const Capture& capture, const std::filesystem::path& path) {
    const auto png = encode_full_viewport_png(capture.pixels, capture.width, capture.height, true);
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file.write(png.data(), static_cast<std::streamsize>(png.size()));
    file.close();
    check(!file.fail(), "Cannot write " + path.u8string());
    std::printf("Saved %s (%dx%d)\n", path.u8string().c_str(), capture.width, capture.height);
}

// Saves what the app shows after a failure, which the caller still reports.
void save_failure(App& app, const std::filesystem::path& path) {
    try {
        save(capture_frame(app), path);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "The failure was not captured: %s\n", error.what());
    }
}

// Presents a frame of the hidden window, which no display paces.
void present(App& app) {
    glfwWaitEventsTimeout(.01);
    check(app.draw(), "The window has no drawable area");
    glfwSwapBuffers(app.window);
}

// Draws until the condition holds, and fails as soon as the interface shows an error instead.
template <typename Condition>
void wait_for(App& app, const std::string& outcome, Condition condition) {
    const auto deadline = Clock::now() + step_timeout;
    for (;;) {
        present(app);
        const auto& display = app.session.display();
        if (condition(display)) return;
        if (!display.busy && !display.error.empty()) throw std::runtime_error(outcome + ": " + display.error);
        if (Clock::now() >= deadline) throw std::runtime_error(outcome + " took too long. " + display.status);
    }
}

bool settled(const hx::Display& display) {
    return display.connected && !display.busy && display.error.empty() && display.live;
}

Rml::Element* find(App& app, const std::string& id) {
    for (int i = 0; i < app.content->GetNumDocuments(); ++i)
        if (auto* found = app.content->GetDocument(i)->GetElementById(id)) return found;
    return nullptr;
}

bool shows(App& app, const std::string& id) {
    const auto* found = find(app, id);
    return found && found->IsVisible(true);
}

Rml::Element& shown_element(App& app, const std::string& id) {
    check(shows(app, id), "The interface shows no element " + id);
    return *find(app, id);
}

// Where a pane of the interface is, in the workbench's coordinates. Empty while it is hidden.
Rect pane_bounds(App& app, const std::string& id) {
    if (!shows(app, id)) return {};
    auto* pane = find(app, id);
    const auto offset = pane->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = pane->GetBox().GetSize(Rml::BoxArea::Border);
    const float unit = measure(app.window).framebuffer_scale();
    return {offset.x / unit, offset.y / unit, size.x / unit, size.y / unit};
}

// The panes fill the regions that the workbench gives them, and its status bar keeps to one line. A pane that kept an
// old place, or a status that wrapped one character per line and crowded out both wells, fails.
void expect_layout(App& app) {
    const auto within = [](const Rect& part, const Rect& whole) {
        return part.width > 0 && part.height > 0 && part.x >= whole.x - layout_slack &&
            part.y >= whole.y - layout_slack && part.x + part.width <= whole.x + whole.width + layout_slack &&
            part.y + part.height <= whole.y + whole.height + layout_slack;
    };
    // A header can take the top of a region, but nothing else in it.
    const auto fills = [&](const Rect& pane, const Rect& region) {
        return within(pane, region) && pane.y + pane.height >= region.y + region.height - layout_slack;
    };
    const auto& regions = app.shell.controller().last_layout();
    for (const auto& [id, region] : {std::pair("hx-subject", regions.primary_sidebar),
            std::pair("hx-details", regions.secondary_sidebar)}) {
        const auto pane = pane_bounds(app, id);
        check(region.width <= 0 ? pane.width <= 0 :
            fills(pane, region) && pane.width >= region.width - layout_slack,
            std::string("The pane ") + id + " does not fill its side bar");
    }
    const auto live = pane_bounds(app, "hx-live"), reference = pane_bounds(app, "hx-reference");
    check(fills(live, regions.editor) && live.width + reference.width >= .95f * regions.editor.width &&
        (reference.width <= 0 || (fills(reference, regions.editor) &&
            reference.x + reference.width <= live.x + layout_slack)), "The images do not fill the editor area");
    const auto status = app.workbench.bounds(status_control_id("status"));
    check(within(status, regions.status_bar) && status.width > status.height &&
        regions.status_bar.height < .1f * static_cast<float>(measure(app.window).height),
        "The acquisition status has collapsed");
}

// Where a well draws an image, in framebuffer pixels from the top left.
Rect image_bounds(App& app, const std::string& well, const hx::Reply& image) {
    auto* drawn = shown_element(app, well).QuerySelector("hx-image");
    check(drawn != nullptr, "The well " + well + " has no image element");
    const auto offset = drawn->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto size = drawn->GetBox().GetSize(Rml::BoxArea::Content);
    const auto bounds = aspect_fit({offset.x, offset.y, size.x, size.y}, image.width, image.height);
    check(bounds.width >= 1 && bounds.height >= 1, "The well " + well + " has no room for its image");
    return bounds;
}

// The color that linear filtering gives a point, in texels from the image's top left.
std::array<float, 3> filtered(const hx::Reply& image, float x, float y) {
    const int left = std::clamp(static_cast<int>(x - .5f), 0, std::max(0, image.width - 2));
    const int top = std::clamp(static_cast<int>(y - .5f), 0, std::max(0, image.height - 2));
    const float across = std::clamp(x - .5f - left, 0.f, 1.f), down = std::clamp(y - .5f - top, 0.f, 1.f);
    std::array<float, 3> color{};
    for (int i = 0; i < 4; ++i) {
        const int column = std::min(left + i % 2, image.width - 1), row = std::min(top + i / 2, image.height - 1);
        const auto* texel = image.pixels.data() + (static_cast<std::size_t>(row) * image.width + column) * 4;
        const float weight = (i % 2 ? across : 1 - across) * (i / 2 ? down : 1 - down);
        for (std::size_t channel = 0; channel < color.size(); ++channel) color[channel] += weight * texel[channel];
    }
    return color;
}

// Compares a well's lit pixels with the image they should show, so a black, stale, flipped or misplaced image fails.
// The median ignores the crosshair and the labels over the image.
void expect_drawn(App& app, const std::string& well, ImagePtr image) {
    const auto& data = image->data;
    const auto frame = capture_frame(app);
    expect_layout(app);
    const auto bounds = image_bounds(app, well, data);
    check(bounds.x >= 0 && bounds.y >= 0 && bounds.x + bounds.width <= frame.width &&
        bounds.y + bounds.height <= frame.height, "The well " + well + " extends outside the window");
    constexpr int samples = 128;
    std::vector<float> differences;
    for (int i = 0; i < samples * samples; ++i) {
        const int column = static_cast<int>(bounds.x + (i % samples + .5f) * bounds.width / samples);
        const int row = static_cast<int>(bounds.y + (i / samples + .5f) * bounds.height / samples);
        const auto expected = filtered(data, (column + .5f - bounds.x) * data.width / bounds.width,
            (row + .5f - bounds.y) * data.height / bounds.height);
        if (*std::max_element(expected.begin(), expected.end()) < 48) continue;
        const auto* pixel = frame.pixels.data() +
            (static_cast<std::size_t>(frame.height - 1 - row) * frame.width + column) * 4;
        float difference = 0;
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
            difference = std::max(difference, std::abs(expected[channel] - pixel[channel]));
        differences.push_back(difference);
    }
    check(!differences.empty(), "The image for " + well + " is blank");
    const auto median = differences.begin() + static_cast<std::ptrdiff_t>(differences.size() / 2);
    std::nth_element(differences.begin(), median, differences.end());
    check(*median <= 10, "The well " + well + " does not show its image");
}

void take_screenshot(GLFWwindow* window, const Fonts& fonts, const CliOptions& cli) {
    App app(window, fonts, cli.port, log_to_stderr);
    try {
        wait_for(app, "Loading the first image", settled);
        expect_drawn(app, "live", app.session.display().live);
    } catch (...) {
        save_failure(app, cli.screenshot);
        throw;
    }
    save(capture_frame(app), cli.screenshot);
}

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket no_socket = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
int poll_readable(pollfd* sockets, unsigned count) { return WSAPoll(sockets, count, 100); }
#else
using Socket = int;
constexpr Socket no_socket = -1;
void close_socket(Socket socket) { close(socket); }
int poll_readable(pollfd* sockets, unsigned count) { return poll(sockets, count, 100); }
#endif

struct Network {
#ifdef _WIN32
    Network() {
        WSADATA data{};
        check(WSAStartup(MAKEWORD(2, 2), &data) == 0, "Winsock initialization failed");
    }
    ~Network() { WSACleanup(); }
#else
    Network() { std::signal(SIGPIPE, SIG_IGN); }
#endif
};

struct Connection {
    Socket socket;
    explicit Connection(Socket owned) : socket(owned) {}
    ~Connection() {
        if (socket != no_socket) close_socket(socket);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
};

sockaddr_in loopback(unsigned short port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
}

// Lets the check start the app before its server. The reserved port refuses connections until open(), which forwards
// it to the real server.
class Relay {
    Network network_;
    unsigned short target_;
    Connection listener_{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
    std::atomic_bool stopping_{false};
    std::thread thread_;

    // Carries one connection until either side closes it. The session makes one request at a time.
    void serve() const {
        pollfd waiting{listener_.socket, POLLIN, 0};
        if (poll_readable(&waiting, 1) <= 0) return;
        const Connection client(accept(listener_.socket, nullptr, nullptr));
        const Connection server(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        const auto address = loopback(target_);
        if (client.socket == no_socket || server.socket == no_socket ||
            connect(server.socket, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) return;
        std::array<pollfd, 2> ends{{{client.socket, POLLIN, 0}, {server.socket, POLLIN, 0}}};
        std::vector<char> buffer(1 << 16);
        while (!stopping_ && poll_readable(ends.data(), 2) >= 0) {
            for (std::size_t from = 0; from < ends.size(); ++from) {
                if (!ends[from].revents) continue;
                auto left = recv(ends[from].fd, buffer.data(), static_cast<int>(buffer.size()), 0);
                if (left <= 0) return;
                for (const char* data = buffer.data(); left > 0;) {
                    const auto sent = send(ends[1 - from].fd, data, static_cast<int>(left), 0);
                    if (sent <= 0) return;
                    data += sent;
                    left -= sent;
                }
            }
        }
    }

public:
    explicit Relay(unsigned short target) : target_(target) {
        const auto any = loopback(0);
        check(listener_.socket != no_socket &&
            bind(listener_.socket, reinterpret_cast<const sockaddr*>(&any), sizeof any) == 0,
            "Cannot reserve a loopback port");
    }
    ~Relay() {
        stopping_ = true;
        if (thread_.joinable()) thread_.join();
    }

    unsigned short port() const {
        sockaddr_in address{};
        socklen_t size = sizeof address;
        check(getsockname(listener_.socket, reinterpret_cast<sockaddr*>(&address), &size) == 0,
            "Cannot read the reserved port");
        return ntohs(address.sin_port);
    }

    void open() {
        check(listen(listener_.socket, 8) == 0, "Cannot open the reserved port");
        thread_ = std::thread([this] {
            while (!stopping_) serve();
        });
    }
};

// The lit texel nearest the middle of the anatomy, which is tissue wherever the subject lies. Air is black on MRI.
std::array<int, 2> tissue_texel(const hx::Reply& image) {
    const auto level = [&](int x, int y) { return image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 4]; };
    int brightest = 1;
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) brightest = std::max<int>(brightest, image.pixels[i]);
    std::vector<std::array<int, 2>> lit;
    double middle_x = 0, middle_y = 0;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x)
            if (2 * level(x, y) >= brightest) {
                lit.push_back({x, y});
                middle_x += x;
                middle_y += y;
            }
    check(!lit.empty(), "The image is blank");
    middle_x /= static_cast<double>(lit.size());
    middle_y /= static_cast<double>(lit.size());
    const auto distance = [&](const auto& texel) { return std::hypot(texel[0] - middle_x, texel[1] - middle_y); };
    return *std::min_element(lit.begin(), lit.end(),
        [&](const auto& a, const auto& b) { return distance(a) < distance(b); });
}

auto position(const hx::Controls& c) { return std::tie(c.plane, c.slice, c.zoom, c.panX, c.panY); }

std::array<double, 3> world_position(const hx::Json& reading) {
    return reading.at("worldPos").get<std::array<double, 3>>();
}

// The server numbers its sections and its 3D views separately, and reads points only from the newest of each.
const char* number_key(const hx::Image& image) { return image.volume ? "captureId" : "frameId"; }

double image_number(const hx::Image& image) { return image.data.metadata.at(number_key(image)).get<double>(); }

// The callback that an event of the window goes to.
template <typename Callback>
Callback installed(GLFWwindow* window, Callback (*set)(GLFWwindow*, Callback)) {
    const auto callback = set(window, nullptr);
    set(window, callback);
    return callback;
}

// Works the interface as a user would, against the running server. Keys and pointer moves go through the window's
// callbacks. GlfwInput reads where a button or the wheel acts from the desktop's cursor, which the check leaves alone,
// so these go straight to where GlfwInput delivers them.
class Smoke {
    std::vector<std::string> logged_;  // Outlives the workbench, which can still log while it closes.
    unsigned short port_;
    Relay relay_;
    std::optional<App> app_;
    Rml::Vector2f pointer_;   // In window coordinates
    bool on_chrome_ = false;  // Whether the workbench, not the interface, holds the button

    const hx::Display& display() const { return app_->session.display(); }

    // Asks the server beside the app, to compare its answer with what the app shows.
    hx::Json ask(const std::string& path, const hx::Json& body) const {
        const std::atomic_bool cancelled{false};
        return hx::request(port_, path, body, cancelled).metadata;
    }

    // What tells the server's subject apart. Rendering leaves it alone, while replacing or operating on it does not.
    hx::Json subject() const {
        const auto state = ask("/api/state", nullptr);
        return {{"region", state.at("region")}, {"canonical", state.value("canonical", "")},
            {"fieldRevision", state.at("fieldRevision")}};
    }

    template <typename Step>
    void step(const char* name, Step run) {
        const auto started = Clock::now();
        try {
            run();
            if (!logged_.empty()) throw std::runtime_error("RmlUi logged: " + logged_.front());
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string(name) + ": " + error.what());
        }
        std::printf("ok  %s (%.1f s)\n", name, std::chrono::duration<double>(Clock::now() - started).count());
        std::fflush(stdout);
    }

    template <typename Condition>
    void wait(const std::string& outcome, Condition condition) { wait_for(*app_, outcome, condition); }

    static Rml::Vector2f centre(Rml::Element& element) {
        return element.GetAbsoluteOffset(Rml::BoxArea::Border) +
            element.GetBox().GetSize(Rml::BoxArea::Border) * .5f;
    }

    // Framebuffer pixels per window coordinate, which the workbench uses.
    float unit() const { return measure(app_->window).framebuffer_scale(); }

    bool under_chrome(Rml::Vector2f at) const {
        at = at / unit();
        return app_->workbench.modal_open() || app_->workbench.contains(at.x, at.y);
    }

    bool exposed(Rml::Element& element) const {
        if (under_chrome(centre(element))) return false;
        const auto* hit = app_->content->GetElementAtPoint(centre(element));
        while (hit && hit != &element) hit = hit->GetParentNode();
        return hit != nullptr;
    }

    void send_chrome(bool down, bool up) {
        const Input event{pointer_.x, pointer_.y, 0, down, up};
        if (app_->workbench.quick_pick_open()) app_->workbench.input_quick_pick({event});
        else app_->shell.controller().input(app_->workbench, event);
    }

    // Moves to a framebuffer pixel. The window's callback knows nothing of a press that did not come through it.
    void move_pointer(Rml::Vector2f at) {
        pointer_ = at / unit();
        if (on_chrome_) send_chrome(false, false);
        else installed(app_->window, glfwSetCursorPosCallback)(app_->window, pointer_.x, pointer_.y);
    }

    void hold_at(Rml::Vector2f at) {
        check(!under_chrome(at), "The workbench covers the interface where the pointer presses it");
        move_pointer(at);
        app_->workbench.set_focus_origin(FocusOrigin::Pointer);
        app_->workbench.clear_focus();
        app_->shell.controller().activate_editor_at(pointer_.x, pointer_.y);
        app_->content->ProcessMouseButtonDown(0, 0);
    }

    void hold_chrome(Rml::Vector2f at) {
        check(under_chrome(at), "The workbench has nothing where the pointer presses it");
        move_pointer(at);
        app_->content->GetDocument(0)->Focus();
        on_chrome_ = true;
        send_chrome(true, false);
    }

    void release() {
        if (std::exchange(on_chrome_, false)) send_chrome(false, true);
        else app_->content->ProcessMouseButtonUp(0, 0);
        app_->keep_keyboard();
    }

    // Clicks something that the workbench draws. The press spans a frame, as a user's does. Whatever it did, the arrows
    // must then still move the images.
    void click_chrome(const Rect& box) {
        check(box.width > 0 && box.height > 0, "The workbench does not show what the pointer should click");
        hold_chrome(Rml::Vector2f(box.x + box.width / 2, box.y + box.height / 2) * unit());
        present(*app_);
        release();
        present(*app_);
        check(!app_->workbench.keyboard_active(), "A click on the workbench took the keyboard from the images");
    }

    // A control of the workbench as assistive technology finds it.
    AccessibleControl native(const std::string& id) const {
        AccessibilityFrame shown;
        app_->workbench.describe_accessibility(shown);
        for (auto& control : shown.controls)
            if (control.id == "control/" + id) return std::move(control);
        throw std::runtime_error("The workbench shows no control " + id);
    }

    void click_native(const std::string& id) {
        const auto control = native(id);
        check(control.enabled, "The workbench's control " + id + " is disabled");
        click_chrome(control.bounds);
    }

    // A part of a view's tab in the editor area.
    std::string editor_control(ViewHeaderAction part, const std::string& view) {
        const auto group = app_->shell.controller().editors().location(view);
        check(group.has_value(), "No editor shows " + view);
        return view_mount_control_id("workbench.editors." + std::to_string(*group), view_header_id(part, view));
    }

    void expect_mode(std::string_view mode) const {
        for (const char* choice : modes)
            check(native(choice).checked.value_or(false) == (choice == mode),
                "The toolbar does not show the mode " + std::string(mode));
    }

    // Drags the border between two neighbouring panes, where the workbench has a sash.
    void drag_border(const std::string& left, const std::string& right, float across) {
        const auto a = pane_bounds(*app_, left), b = pane_bounds(*app_, right);
        const Rml::Vector2f from((a.x + a.width + b.x) / 2, std::max(a.y, b.y) + std::min(a.height, b.height) / 2);
        hold_chrome(from * unit());
        check(app_->workbench.sash_active(), "There is no sash between " + left + " and " + right);
        for (const float share : {.5f, 1.f}) {
            move_pointer((from + Rml::Vector2f(share * across, 0)) * unit());
            present(*app_);
        }
        release();
    }

    // A pane has this width, the live pane beside it has the rest, and both show what they did before.
    void expect_split(const std::string& pane, float width, float total) {
        for (int i = 0; i < 2; ++i) present(*app_);
        const float shown = pane_bounds(*app_, pane).width, live = pane_bounds(*app_, "hx-live").width;
        check(std::abs(shown - width) <= layout_slack && std::abs(shown + live - total) <= layout_slack,
            "The pane " + pane + " is " + std::to_string(shown) + " wide beside " + std::to_string(live) +
                ", not " + std::to_string(width) + " of " + std::to_string(total));
        expect_drawn(*app_, "live", display().live);
        if (display().reference) expect_drawn(*app_, "reference", display().reference);
    }

    // Hides a side bar with its button in the title bar and brings it back with its shortcut.
    void toggle_pane(const std::string& pane, const std::string& toggle, int mods) {
        const float width = pane_bounds(*app_, pane).width, total = width + pane_bounds(*app_, "hx-live").width;
        click_native(title_bar_control(toggle));
        expect_split(pane, 0, total);
        press(GLFW_KEY_B, mods);
        expect_split(pane, width, total);
    }

    // Narrows a pane by its border with the live one, and widens it again.
    void resize_pane(const std::string& pane) {
        const auto before = pane_bounds(*app_, pane), live = pane_bounds(*app_, "hx-live");
        const float step = 24 * app_->content->GetDensityIndependentPixelRatio() / unit();
        for (const float wider : {-step, step}) {
            if (before.x < live.x) drag_border(pane, "hx-live", wider);
            else drag_border("hx-live", pane, -wider);
            expect_split(pane, wider < 0 ? before.width - step : before.width, before.width + live.width);
        }
    }

    // Resizes the window's client area. GLFW counts in a caption that the workbench's title bar takes over.
    void resize_window(int width, int height) {
        glfwSetWindowSize(app_->window, width, height);
        const auto got = measure(app_->window);
        glfwSetWindowSize(app_->window, 2 * width - got.width, 2 * height - got.height);
        for (int i = 0; i < 2; ++i) present(*app_);
    }

    // Clicks a control in the middle, after turning the wheel over its panel if it is scrolled out of view.
    void click(const std::string& id) {
        for (int turn = 0; turn < 50 && !exposed(shown_element(*app_, id)); ++turn) {
            auto* panel = shown_element(*app_, id).GetClosestScrollableContainer();
            if (!panel) break;
            const bool below = centre(shown_element(*app_, id)).y > centre(*panel).y;
            move_pointer(centre(*panel));
            app_->content->ProcessMouseWheel(Rml::Vector2f(0, below ? 1.f : -1.f), 0);
            for (int i = 0; i < 20; ++i) present(*app_);
        }
        auto& target = shown_element(*app_, id);
        check(exposed(target) && !target.HasAttribute("disabled"), "The control " + id + " cannot be clicked");
        hold_at(centre(target));
        release();
    }

    void press(int key, int mods = 0) {
        const auto callback = installed(app_->window, glfwSetKeyCallback);
        for (const int action : {GLFW_PRESS, GLFW_RELEASE}) callback(app_->window, key, 0, action, mods);
    }

    // Opens and leaves a menu and the settings from the keyboard. The image behind them must not get these keys.
    void visit_popups() {
        const auto& workbench = app_->workbench;
        press(GLFW_KEY_LEFT_ALT, GLFW_MOD_ALT);
        check(workbench.menu_bar_focused(), "Alt did not focus the menu bar");
        press(GLFW_KEY_DOWN);
        present(*app_);
        check(workbench.quick_pick_open(), "The down arrow did not open a menu");
        press(GLFW_KEY_ESCAPE);
        present(*app_);
        check(!workbench.quick_pick_open() && workbench.menu_bar_focused(), "Escape did not close just the menu");
        press(GLFW_KEY_ESCAPE);
        check(!workbench.keyboard_active(), "Escape did not leave the menu bar");
        press(GLFW_KEY_COMMA, GLFW_MOD_CONTROL);
        present(*app_);
        check(workbench.modal_open(), "Ctrl+, did not open the settings");
        press(GLFW_KEY_3);
        press(GLFW_KEY_ESCAPE);
        present(*app_);
        check(!workbench.modal_open(), "Escape did not close the settings");
    }

    // Runs the Command Palette's first match, which the caller tells by its effect.
    void run_from_palette(std::string_view query, const std::string& command) {
        const auto& workbench = app_->workbench;
        press(GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
        present(*app_);
        check(workbench.quick_pick_open(), "Ctrl+Shift+P did not open the Command Palette");
        const auto type = installed(app_->window, glfwSetCharCallback);
        for (const char letter : query) type(app_->window, static_cast<unsigned char>(letter));
        present(*app_);
        check(workbench.quick_pick_bounds(command).height > 0, "The Command Palette does not find " + command);
        press(GLFW_KEY_ENTER);
        present(*app_);
        check(!workbench.quick_pick_open(), "The Command Palette stayed open");
    }

    // The selected point can follow to a new image, so the reading on display must be the server's for this image.
    void expect_reading() {
        const auto& image = *display().live;
        const char* number = number_key(image);
        const auto direct = ask(image.volume ? "/api/pick3d" : "/api/inspect",
            {{"u", display().u}, {"v", display().v}, {number, image.data.metadata.at(number)}});
        for (const auto& [key, value] : direct.items())
            check(key == "elapsedMs" || display().probe.value(key, hx::Json()) == value,
                "The reading's " + key + " is not the server's for this image and point");
    }

    // Acts, then waits for the image that this asks for.
    template <typename Act, typename Condition>
    void expect_image(const std::string& outcome, Act act, Condition condition) {
        const auto before = display().live;
        act();
        wait(outcome, [&](const hx::Display& now) { return settled(now) && now.live != before && condition(now); });
        const auto image = display().live;
        check(image->volume != before->volume || image_number(*image) > image_number(*before),
            outcome + " showed an older image");
        if (!display().probe.empty()) expect_reading();
        expect_drawn(*app_, "live", image);
    }

    // Chooses a sequence, which must keep the position.
    void acquire(const std::string& mode) {
        const auto before = display().live;
        expect_image("Choosing " + mode, [&] { click("mode-" + mode); },
            [&](const hx::Display& now) { return now.live->controls.mode == mode; });
        const auto image = display().live;
        check(position(image->controls) == position(before->controls), "Choosing " + mode + " moved the slice");
        check(image->data.pixels != before->data.pixels, "Choosing " + mode + " left the image unchanged");
    }

    // Clicks a normalized point of the live image and waits for its reading.
    const hx::Json& read_point(double u, double v) {
        const auto image = display().live;
        const auto bounds = image_bounds(*app_, "live", image->data);
        hold_at({static_cast<float>(bounds.x + u * bounds.width), static_cast<float>(bounds.y + v * bounds.height)});
        release();
        wait("Reading a point", [&](const hx::Display& now) {
            return settled(now) && !now.probe.empty() && std::abs(now.u - u) * bounds.width <= 1 &&
                std::abs(now.v - v) * bounds.height <= 1;
        });
        check(display().live == image, "Reading a point replaced the image");
        expect_reading();
        return display().probe;
    }

    void read_tissue() {
        const auto image = display().live;
        const auto texel = tissue_texel(image->data);
        const auto& reading = read_point((texel[0] + .5) / image->data.width, (texel[1] + .5) / image->data.height);
        check(reading.value("inside", false) && !reading.value("tissue", "").empty(), "A lit point reads as air");
    }

    // Clicks outward from the middle until something is hit. The middle itself can be air, as between the legs.
    void read_structure() {
        std::vector<std::array<double, 2>> points;
        for (int i = 0; i < 81; ++i) points.push_back({(i % 9 + 1) / 10., (i / 9 + 1) / 10.});
        const auto distance = [](const auto& point) { return std::hypot(point[0] - .5, point[1] - .5); };
        std::stable_sort(points.begin(), points.end(),
            [&](const auto& a, const auto& b) { return distance(a) < distance(b); });
        for (const auto& point : points) {
            const auto& reading = read_point(point[0], point[1]);
            if (reading.value("hit", false) && !reading.value("auxiliary", false)) return;
        }
        throw std::runtime_error("No click on the 3D view hit the anatomy");
    }

    // Scans across the point just read. The new section is centred on it, so its middle must read the same position.
    void scan_here() {
        const auto target = world_position(display().probe);
        expect_image("Scan here", [&] { click("focus"); }, [](const hx::Display& now) {
            return now.intent == hx::Intent::Scan && !now.live->volume && now.live->controls.plane == "axial";
        });
        const double pixel = 1e-6 * display().live->data.metadata.at("pixelSizeUm").get<double>();
        const auto middle = world_position(read_point(.5, .5));
        for (std::size_t axis = 0; axis < target.size(); ++axis)
            check(std::abs(middle[axis] - target[axis]) <= 2 * pixel, "Scan here missed the selected point");
    }

    // Leaves the other modes by the toolbar or, given a way of its own, Compare.
    void return_to_scan(const std::string& control = "scan") {
        click_native(control);
        wait("Returning to Scan", [&](const hx::Display& now) {
            return settled(now) && now.intent == hx::Intent::Scan && !now.live->volume && !shows(*app_, "reference");
        });
        expect_mode("scan");
    }

    // The window opens with every region of the workbench around the empty well.
    void start_disconnected() {
        wait("Reporting the missing server", [](const hx::Display& now) {
            return !now.connected && !now.busy && !now.error.empty();
        });
        check(!display().live, "An image is shown without a server");
        check(shows(*app_, "reconnect"), "The interface does not offer to reconnect");
        const auto& regions = app_->shell.controller().last_layout();
        for (const auto& region : {regions.command_bar, regions.activity_bar, regions.primary_sidebar, regions.editor,
                regions.secondary_sidebar, regions.status_bar})
            check(region.width > 0 && region.height > 0, "The window did not open with the workbench's layout");
        expect_layout(*app_);
        for (const char* mode : modes) check(!native(mode).enabled, "A mode can be chosen without a server");
    }

    void reconnect() {
        relay_.open();
        click("reconnect");
        wait("Loading the first image", settled);
        const auto image = display().live;
        check(image->controls.mode == "mri_t1w" && !image->volume, "The app did not open on a T1 slice");
        expect_drawn(*app_, "live", image);
        expect_mode("scan");
        expect_image("Refresh", [&] { click_chrome(app_->workbench.bounds(status_control_id("refresh"))); },
            [&](const hx::Display& now) { return position(now.live->controls) == position(image->controls); });
    }

    void rearrange() {
        const auto image = display().live;
        toggle_pane("hx-subject", "workbench.action.toggleSidebarVisibility", GLFW_MOD_CONTROL);
        toggle_pane("hx-details", "workbench.action.toggleAuxiliaryBar", GLFW_MOD_CONTROL | GLFW_MOD_ALT);
        for (const char* pane : {"hx-subject", "hx-details"}) resize_pane(pane);
        check(display().live == image, "Arranging the panes replaced the image");
    }

    void navigate() {
        const auto start = display().live->controls;
        const auto slice_is = [](double slice) {
            return [=](const hx::Display& now) { return std::abs(now.live->controls.slice - slice) < slice_step / 10; };
        };
        // The icon in the activity bar hides and shows the subject between the keys.
        click_native("hx-subject");
        check(!shows(*app_, "hx-subject"), "The activity bar did not hide the subject");
        expect_image("The up arrow", [&] { press(GLFW_KEY_UP); }, slice_is(start.slice + slice_step));
        click_native("hx-subject");
        check(shows(*app_, "hx-subject"), "The activity bar did not show the subject again");
        expect_image("The down arrow", [&] { press(GLFW_KEY_DOWN); }, slice_is(start.slice));
        expect_image("The plus key", [&] { press(GLFW_KEY_KP_ADD); },
            [&](const hx::Display& now) { return now.live->controls.zoom > start.zoom; });
        expect_image("Fit", [&] { click("fit"); }, [](const hx::Display& now) {
            const auto& shown = now.live->controls;
            return shown.zoom == 1 && shown.panX == 0 && shown.panY == 0;
        });
    }

    // Inspect brings back a hidden reading. Escape belongs to an open menu first, and then to the point.
    void inspect() {
        read_tissue();
        const auto image = display().live;
        press(GLFW_KEY_B, GLFW_MOD_CONTROL | GLFW_MOD_ALT);
        wait("Hiding the reading", [&](const hx::Display&) { return !shows(*app_, "hx-details"); });
        press(GLFW_KEY_4);
        wait("Opening Inspect", [&](const hx::Display& now) {
            return settled(now) && now.intent == hx::Intent::Inspect && !now.probe.empty() &&
                shows(*app_, "hx-details");
        });
        check(display().live == image, "Inspect replaced the image");
        visit_popups();
        expect_mode("inspect");
        check(!display().probe.empty() && position(display().controls) == position(image->controls),
            "A key for a menu or the settings reached the image");
        press(GLFW_KEY_ESCAPE);
        wait("Clearing the point", [](const hx::Display& now) { return settled(now) && now.probe.empty(); });
        read_tissue();
        scan_here();
    }

    // Two editors share the area, down to the smallest window. A capture shows T1 beside T2 at the focused position,
    // with a reading on the live side.
    void compare(const std::filesystem::path& screenshot) {
        const auto before = display().live;
        expect_image("Compare", [&] { click_native("compare"); }, [](const hx::Display& now) {
            return now.intent == hx::Intent::Compare && now.reference && now.live->controls.mode == "mri_t2w";
        });
        expect_mode("compare");
        const auto reference = display().reference;
        check(reference->controls.mode == "mri_t1w" && image_number(*reference) == image_number(*before),
            "Compare did not keep the slice as its reference");
        check(reference->region == display().live->region &&
            position(reference->controls) == position(display().live->controls), "Compare shows two positions");
        expect_drawn(*app_, "reference", reference);
        for (const char* view : {"hx-reference", "hx-live"})
            check(native(editor_control(ViewHeaderAction::View, view)).selected.value_or(false),
                std::string("Compare does not show the editor ") + view);
        resize_pane("hx-reference");
        read_tissue();
        if (!screenshot.empty()) {
            installed(app_->window, glfwSetCursorEnterCallback)(app_->window, GLFW_FALSE);
            save(capture_frame(*app_), screenshot);
        }
        // The smallest layout, in a window that has only two thirds of a pixel for each of its dp.
        const auto window = measure(app_->window);
        resize_window(minimum_width * 2 / 3, minimum_height * 2 / 3);
        acquire("ct_vmi");
        check(display().reference == reference, "A new sequence replaced the frozen reference");
        expect_drawn(*app_, "reference", reference);
        resize_window(window.width, window.height);
        expect_drawn(*app_, "reference", reference);
        return_to_scan(editor_control(ViewHeaderAction::EditorClose, "hx-reference"));
        acquire("mri_t1w");
    }

    void explore() {
        const auto slice = display().live;
        const auto open = [&](auto choose) {
            expect_image("Explore", choose, [](const hx::Display& now) {
                return now.intent == hx::Intent::Explore && now.live->volume;
            });
            expect_mode("explore");
        };
        open([&] { click_native("explore"); });
        const auto view = display().live;
        const auto bounds = image_bounds(*app_, "live", view->data);
        expect_image("Orbiting", [&] {
            const Rml::Vector2f from(bounds.x + bounds.width * .4f, bounds.y + bounds.height * .5f);
            hold_at(from);
            for (const float turned : {.1f, .2f}) move_pointer(from + Rml::Vector2f(turned * bounds.width, 0));
            release();
        }, [&](const hx::Display& now) { return now.live->data.pixels != view->data.pixels; });
        check(display().probe.empty(), "Orbiting also picked a point");
        return_to_scan();
        check(display().live->controls.mode == slice->controls.mode &&
            position(display().live->controls) == position(slice->controls), "Explore lost the slice");
        expect_drawn(*app_, "live", display().live);
        open([&] { run_from_palette("explore", "explore"); });
        read_structure();
        scan_here();
    }

    // Asks for another region and backs out both ways. Nothing here ever confirms, so the server keeps its subject.
    void keep_subject() {
        const auto region = display().region;
        const auto image = display().live;
        for (const bool by_key : {false, true}) {
            click(region == "HeadBrainEye" ? "region-Forearm" : "region-HeadBrainEye");
            wait("Asking before a replacement", [&](const hx::Display& now) {
                return !now.confirmation.empty() && shows(*app_, "confirm") && shows(*app_, "cancel");
            });
            for (const char* mode : modes) check(!native(mode).enabled, "A mode can be chosen during the question");
            if (by_key) press(GLFW_KEY_ESCAPE);
            else click("cancel");
            wait("Withdrawing the replacement", [&](const hx::Display& now) {
                return settled(now) && now.confirmation.empty() && !shows(*app_, "confirm");
            });
            check(display().region == region && display().live == image, "Cancel changed the subject");
        }
    }

    // Closing must not wait for the server to finish an image that nobody will see.
    void close() {
        click("mode-ct_vmi");
        for (int i = 0; i < 10; ++i) present(*app_);
        const auto started = Clock::now();
        app_.reset();
        check(Clock::now() - started < std::chrono::seconds(2), "Closing waited for the server");
    }

public:
    Smoke(GLFWwindow* window, const Fonts& fonts, unsigned short port) : port_(port), relay_(port) {
        app_.emplace(window, fonts, relay_.port(), [this](std::string_view message) { logged_.emplace_back(message); });
    }

    void run(const std::filesystem::path& screenshot) {
        try {
            const auto before = subject();
            step("starts without a server", [&] { start_disconnected(); });
            step("reconnects and shows a slice", [&] { reconnect(); });
            step("hides, shows and resizes the side bars", [&] { rearrange(); });
            step("changes sequence in place", [&] {
                for (const char* mode : {"mri_t2w", "ct_vmi", "ultrasound", "mri_t1w"}) acquire(mode);
            });
            step("navigates by keyboard", [&] { navigate(); });
            step("inspects a point and scans across it", [&] { inspect(); });
            step("compares with a frozen reference", [&] { compare(screenshot); });
            step("explores in 3D and scans a structure", [&] { explore(); });
            step("keeps the subject on cancel", [&] { keep_subject(); });
            check(subject() == before, "The server's subject changed during the check");
            step("closes during an acquisition", [&] { close(); });
        } catch (...) {
            if (app_ && !screenshot.empty()) save_failure(*app_, screenshot);
            throw;
        }
    }
};

int read_number(const std::string& flag, const std::string& text, int minimum, int maximum) {
    int value = 0;
    const auto* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value < minimum || value > maximum)
        throw std::invalid_argument(flag + " needs a number from " + std::to_string(minimum) + " to " +
            std::to_string(maximum));
    return value;
}

CliOptions parse_cli(const std::vector<std::string>& arguments) {
    CliOptions cli;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto& flag = arguments[i];
        if (flag == "--check") {
            cli.check = true;
            continue;
        }
        if (flag != "--port" && flag != "--screenshot" && flag != "--width" && flag != "--height")
            throw std::invalid_argument("Unknown option " + flag);
        if (++i == arguments.size() || arguments[i].empty()) throw std::invalid_argument(flag + " needs a value");
        const auto& value = arguments[i];
        if (flag == "--port") cli.port = static_cast<unsigned short>(read_number(flag, value, 1, 65535));
        else if (flag == "--screenshot") cli.screenshot = std::filesystem::u8path(value);
        else if (flag == "--width") cli.width = read_number(flag, value, minimum_width, viewport_image_max_dimension);
        else cli.height = read_number(flag, value, minimum_height, viewport_image_max_dimension);
    }
    return cli;
}

void print_usage(std::FILE* stream) {
    std::fprintf(stream, "Usage: rmlui_visual_humanxx [--port n] [--width dp] [--height dp] [--screenshot file.png]"
        " [--check]\n"
        "  --port             The loopback port of a running humanxx_studio (default 8765)\n"
        "  --width, --height  The window's size in dp (default 1440x900, at least %dx%d)\n"
        "  --screenshot       Save the window with its first image without showing it, then exit\n"
        "  --check            Work the hidden interface against the server without replacing its subject, then exit.\n"
        "                     With --screenshot, save Compare\n", minimum_width, minimum_height);
}

void launch(const CliOptions& cli) {
    const Fonts fonts{read_font("IBMPlexSans-Regular.ttf"), read_font("IBMPlexSans-Semibold.ttf")};
    const Glfw glfw;
    const auto window = open_window(cli);
    if (cli.check) Smoke(window.get(), fonts, cli.port).run(cli.screenshot);
    else if (cli.automated()) take_screenshot(window.get(), fonts, cli);
    else run(window.get(), fonts, cli.port);
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    std::vector<std::string> arguments;
    for (int i = 1; i < argc; ++i) arguments.push_back(std::filesystem::path(argv[i]).u8string());
    if (arguments.size() == 1 && arguments.front() == "--help") {
        print_usage(stdout);
        return 0;
    }
    CliOptions cli;
    try {
        cli = parse_cli(arguments);
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "%s\n", error.what());
        print_usage(stderr);
        return 2;
    }
    try {
        launch(cli);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
