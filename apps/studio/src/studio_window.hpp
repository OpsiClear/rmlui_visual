#pragma once

#include <rmlui_visual/editor_tabs.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct GLFWwindow;

namespace rmlui_visual {

struct GpuFrame;
struct Studio;
struct StudioHost;

// The detached tab still belongs to the controller and its module. Only its live pane, input and presentation move.
class StudioWindow {
    struct Impl;
    std::vector<std::unique_ptr<Impl>> windows_;
    Impl* current_ = nullptr;
    std::string requested_;
    EditorWindowRequest operation_;
    std::size_t serial_ = 0;

    void dock(StudioHost& studio, std::size_t index, bool focus);
    void request(StudioHost& studio, std::string_view view, EditorWindowRequest operation);

public:
    StudioWindow();
    ~StudioWindow();
    StudioWindow(const StudioWindow&) = delete;
    StudioWindow& operator=(const StudioWindow&) = delete;

    void register_actions(StudioHost& studio);
    void update(StudioHost& studio);
    void render(StudioHost& studio);
    void draw_without_main(StudioHost& studio);
    void shutdown(StudioHost& studio);
    void dock_containing(std::string_view editor);
    std::size_t count() const { return windows_.size(); }
    double next_update_delay() const;

    std::string_view editor() const;
    GLFWwindow* window() const;
    const GpuFrame* frame() const;
};

namespace studio_check {
void check_floating_window(Studio& studio);
}

}
