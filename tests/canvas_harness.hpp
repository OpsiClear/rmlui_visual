#pragma once

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/workbench.hpp>
#include <RmlUi/Core.h>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// A hidden OpenGL 3.3 window with a workbench and a content context, whose document starts with the workbench's theme
// sheet as the studio's does. The canvas tests put their canvases in body().
class CanvasHarness {
    static constexpr const char* content_name = "canvas-test";
    static constexpr const char* font_family = "Canvas Test Sans";

    std::vector<unsigned char> font_;
    GLFWwindow* window_ = nullptr;
    std::unique_ptr<rmlui_visual::Workbench> workbench_;
    Rml::Context* context_ = nullptr;
    Rml::ElementDocument* document_ = nullptr;
    std::string theme_sheet_;
    rmlui_visual::Frame frame_;

    static std::vector<unsigned char> read_font() {
        std::ifstream input(RMLUI_VISUAL_TEST_FONT, std::ios::binary);
        std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), {}};
        if (bytes.empty()) throw std::runtime_error("The test font did not load");
        return bytes;
    }

    // Swaps the content sheet when the workbench's theme sheet changed, as the studio's follow_theme does.
    void follow_theme() {
        const auto& sheet = workbench_->theme_stylesheet();
        if (sheet == theme_sheet_) return;
        auto styles = Rml::Factory::InstanceStyleSheetString(sheet);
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

public:
    // Errors and warnings that RmlUi logged.
    std::vector<std::string> log;

    CanvasHarness(float dp_ratio, int width, int height) : font_(read_font()) {
        if (!glfwInit()) throw std::runtime_error("Cannot initialize GLFW");
        try {
            glfwDefaultWindowHints();
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            window_ = glfwCreateWindow(width, height, "Canvas test", nullptr, nullptr);
            if (!window_) throw std::runtime_error("Cannot create an OpenGL window");
            glfwMakeContextCurrent(window_);
            int framebuffer_width = 0, framebuffer_height = 0;
            glfwGetFramebufferSize(window_, &framebuffer_width, &framebuffer_height);
            frame_.width = framebuffer_width;
            frame_.height = framebuffer_height;
            frame_.scale = dp_ratio;
            rmlui_visual::Options options;
            options.fonts = {{font_.data(), font_.size(), font_family}};
            options.log = [this](std::string_view message) { log.emplace_back(message); };
            workbench_ = std::make_unique<rmlui_visual::Workbench>(window_, std::move(options));
            workbench_->update(frame_, {});
            context_ = Rml::CreateContext(content_name, {framebuffer_width, framebuffer_height});
            if (!context_) throw std::runtime_error("The content context was not created");
            context_->SetDensityIndependentPixelRatio(dp_ratio);
            theme_sheet_ = workbench_->theme_stylesheet();
            document_ = context_->LoadDocumentFromMemory("<rml><head><style>" + theme_sheet_ +
                "</style></head><body style=\"font-family: " + font_family + "; margin: 0;\"></body></rml>");
            if (!document_) throw std::runtime_error("The content document did not load");
            document_->Show();
        } catch (...) {
            tear_down();
            throw;
        }
    }

    ~CanvasHarness() { tear_down(); }
    CanvasHarness(const CanvasHarness&) = delete;
    CanvasHarness& operator=(const CanvasHarness&) = delete;

    // Removes the content context, destroys the workbench, which shuts RmlUi down, and closes the window, so a test
    // can read the log after teardown. Call nothing else afterwards.
    void close() { tear_down(); }

    rmlui_visual::Workbench& workbench() { return *workbench_; }
    Rml::Context& context() { return *context_; }
    Rml::Element& body() { return *document_; }

    // Updates and renders the workbench and the content context, without presenting.
    void frame() {
        workbench_->update(frame_, {});
        follow_theme();
        context_->Update();
        workbench_->render(frame_.width, frame_.height, *context_);
    }

    // The last frame as RGBA rows, top row first.
    std::vector<std::uint8_t> pixels() const {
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

    void set_dp_ratio(float ratio) {
        frame_.scale = ratio;
        context_->SetDensityIndependentPixelRatio(ratio);
        rmlui_visual::refresh_design_metrics(*document_);
    }
};
