#pragma once

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/workbench.hpp>
#ifdef RMLUI_VISUAL_CANVAS_DAWN
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#endif
#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// A hidden OpenGL 3.3 window with a workbench and a content context, whose document starts with the workbench's theme
// sheet as the studio's does. The canvas tests put their canvases in body(). Built with RMLUI_VISUAL_CANVAS_DAWN, a
// harness made with a GpuDevice draws through a DawnBackend into the device's offscreen frame instead, with a hidden
// window without a client API for the workbench's system interface.
class CanvasHarness {
    static constexpr const char* content_name = "canvas-test";
    static constexpr const char* font_family = "Canvas Test Sans";

    std::vector<unsigned char> font_;
    GLFWwindow* window_ = nullptr;
    std::unique_ptr<rmlui_visual::Workbench> workbench_;
    Rml::Context* context_ = nullptr;
    Rml::ElementDocument* document_ = nullptr;
    std::string theme_sheet_, extra_sheet_;
    rmlui_visual::Frame frame_;
#ifdef RMLUI_VISUAL_CANVAS_DAWN
    rmlui_visual::GpuDevice* gpu_ = nullptr;
#endif

    static std::vector<unsigned char> read_font() {
        std::ifstream input(RMLUI_VISUAL_TEST_FONT, std::ios::binary);
        std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), {}};
        if (bytes.empty()) throw std::runtime_error("The test font did not load");
        return bytes;
    }

    // Swaps the content sheet when the workbench's theme sheet changed, as the studio's follow_theme does.
    void follow_theme(bool force = false) {
        const auto& sheet = workbench_->theme_stylesheet();
        if (sheet == theme_sheet_ && !force) return;
        auto styles = Rml::Factory::InstanceStyleSheetString(sheet + extra_sheet_);
        if (!styles) throw std::runtime_error("The content style sheet did not load");
        document_->SetStyleSheetContainer(std::move(styles));
        theme_sheet_ = sheet;
    }

    void tear_down() {
        if (context_) Rml::RemoveContext(content_name);
        context_ = nullptr;
        document_ = nullptr;
        workbench_.reset();
        if (window_) glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
    }

    void open(float dp_ratio, std::unique_ptr<rmlui_visual::RenderBackend> backend, rmlui_visual::Options options = {}) {
        int framebuffer_width = 0, framebuffer_height = 0;
        glfwGetFramebufferSize(window_, &framebuffer_width, &framebuffer_height);
        frame_.width = framebuffer_width;
        frame_.height = framebuffer_height;
        frame_.scale = dp_ratio;
        options.fonts = {{font_.data(), font_.size(), font_family}};
        options.log = [this](std::string_view message) { log.emplace_back(message); };
        if (backend)
            workbench_ = std::make_unique<rmlui_visual::Workbench>(window_, std::move(options), std::move(backend));
        else workbench_ = std::make_unique<rmlui_visual::Workbench>(window_, std::move(options));
        workbench_->update(frame_, {});
        context_ = Rml::CreateContext(content_name, {framebuffer_width, framebuffer_height});
        if (!context_) throw std::runtime_error("The content context was not created");
        context_->SetDensityIndependentPixelRatio(dp_ratio);
        theme_sheet_ = workbench_->theme_stylesheet();
        document_ = context_->LoadDocumentFromMemory("<rml><head><style>" + theme_sheet_ +
            "</style></head><body style=\"font-family: " + font_family + "; margin: 0;\"></body></rml>");
        if (!document_) throw std::runtime_error("The content document did not load");
        document_->Show();
    }

public:
    // Errors and warnings that RmlUi logged.
    std::vector<std::string> log;

    CanvasHarness(float dp_ratio, int width, int height, rmlui_visual::Options options = {}) : font_(read_font()) {
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW");
        try {
            glfwDefaultWindowHints();
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            window_ = glfwCreateWindow(width, height, "Canvas test", nullptr, nullptr);
            if (!window_) throw std::runtime_error("Cannot create an OpenGL window");
            glfwMakeContextCurrent(window_);
            open(dp_ratio, nullptr, std::move(options));
        } catch (...) {
            tear_down();
            throw;
        }
    }

#ifdef RMLUI_VISUAL_CANVAS_DAWN
    // Draws through a DawnBackend on the device, which outlives the harness. The window is undecorated, because
    // Windows widens a captioned window to a minimum width.
    CanvasHarness(float dp_ratio, int width, int height, rmlui_visual::GpuDevice& gpu)
            : font_(read_font()), gpu_(&gpu) {
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW");
        try {
            glfwDefaultWindowHints();
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
            window_ = glfwCreateWindow(width, height, "Canvas test", nullptr, nullptr);
            if (!window_) throw std::runtime_error("Cannot create a window for Dawn");
            open(dp_ratio, std::make_unique<rmlui_visual::DawnBackend>(gpu));
        } catch (...) {
            tear_down();
            throw;
        }
    }
#endif

    ~CanvasHarness() { tear_down(); }
    CanvasHarness(const CanvasHarness&) = delete;
    CanvasHarness& operator=(const CanvasHarness&) = delete;

    // Removes the content context, destroys the workbench, which shuts RmlUi down, and closes the window, so a test
    // can read the log after teardown. Call nothing else afterwards.
    void close() { tear_down(); }

    rmlui_visual::Workbench& workbench() { return *workbench_; }
    Rml::Context& context() { return *context_; }
    Rml::Element& body() { return *document_; }
    // The frame the workbench draws, which a controller presents.
    const rmlui_visual::Frame& workbench_frame() const { return frame_; }

    // Appends a sheet to the content document's theme sheet, now and after every theme change, as a host appends a
    // module's sheet to its own.
    void add_content_sheet(std::string_view sheet) {
        extra_sheet_ += sheet;
        follow_theme(true);
    }

    // Updates and renders the workbench and the content context, without presenting. A Dawn harness draws into a new
    // offscreen frame, which stays readable until the next frame. Before the content's update, present runs: a test
    // presents its controller and ticks its modules there, as a host does in its frame.
    void frame(const std::function<void()>& present = {}) {
        workbench_->update(frame_, {});
        follow_theme();
        if (present) present();
        context_->Update();
#ifdef RMLUI_VISUAL_CANVAS_DAWN
        if (gpu_) {
            if (!gpu_->begin_frame(frame_.width, frame_.height)) throw std::runtime_error("No offscreen frame");
            workbench_->render(frame_.width, frame_.height, *context_);
            gpu_->end_frame();
            return;
        }
#endif
        workbench_->render(frame_.width, frame_.height, *context_);
    }

    // The last frame as RGBA rows, top row first.
    std::vector<std::uint8_t> pixels() const {
#ifdef RMLUI_VISUAL_CANVAS_DAWN
        if (gpu_) return gpu_->read_pixels(gpu_->frame().texture, 0, 0, frame_.width, frame_.height);
#endif
        const auto row = static_cast<std::size_t>(frame_.width) * 4;
        std::vector<std::uint8_t> bottom_up(row * static_cast<std::size_t>(frame_.height));
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, frame_.width, frame_.height, GL_RGBA, GL_UNSIGNED_BYTE, bottom_up.data());
        std::vector<std::uint8_t> top_down(bottom_up.size());
        for (int y = 0; y < frame_.height; ++y)
            std::copy_n(bottom_up.begin() + static_cast<std::ptrdiff_t>(row * (frame_.height - 1 - y)), row,
                top_down.begin() + static_cast<std::ptrdiff_t>(row * y));
        return top_down;
    }

    // One pixel of the last frame, from the top-left.
    std::array<std::uint8_t, 4> pixel(int x, int y) const {
        std::array<std::uint8_t, 4> rgba{};
#ifdef RMLUI_VISUAL_CANVAS_DAWN
        if (gpu_) {
            const auto read = gpu_->read_pixels(gpu_->frame().texture, x, y, 1, 1);
            std::copy_n(read.begin(), 4, rgba.begin());
            return rgba;
        }
#endif
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(x, frame_.height - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        return rgba;
    }

    // The workbench's color for the ID as RGBA bytes, transparent when it has none.
    std::array<std::uint8_t, 4> theme_color(std::string_view id) const {
        const auto color = workbench_->theme_color(id);
        if (!color) return {};
        const auto byte = [](double value) {
            return static_cast<std::uint8_t>(std::lround(std::min(255.0, std::max(0.0, value))));
        };
        return {byte(color->r), byte(color->g), byte(color->b), byte(color->a * 255)};
    }

    void set_theme(rmlui_visual::BuiltinTheme theme) {
        workbench_->set_color_theme(
            std::make_shared<const rmlui_visual::ColorTheme>(rmlui_visual::builtin_color_theme(theme)));
        workbench_->update(frame_, {});
        follow_theme();
    }

    // Lays the workbench and the content out at another size, from the next frame. Pixels stay readable only within
    // the window's size.
    void set_size(int width, int height) {
        frame_.width = width;
        frame_.height = height;
        context_->SetDimensions({width, height});
    }

    void set_dp_ratio(float ratio) {
        frame_.scale = ratio;
        context_->SetDensityIndependentPixelRatio(ratio);
        rmlui_visual::refresh_design_metrics(*document_);
    }
};
