#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/contrast.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_renderer.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/workbench.hpp>

#include "../studio.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Plugin.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual::studio_check {

using Pixel = std::array<int, 4>;
using Position = std::array<int, 2>;

inline constexpr int check_width = 1200, check_height = 800;
inline constexpr std::array<const char*, 8> palette_actions{"edit.undo", "edit.redo", add_object_operator,
    delete_object_operator, set_parent_operator, clear_parent_operator, select_all_action, clear_selection_action};
inline constexpr auto unsaved_marker = "• ";

struct LentView {
    Studio& studio;
    LentView(Studio& studio, EvaluatedView& view) : studio(studio) { studio.context.evaluated = &view; }
    ~LentView() { studio.context.evaluated = &studio.evaluated; }
};

class JobGate {
    std::promise<void> release_;
    bool released_ = false;

public:
    explicit JobGate(JobSystem& jobs) {
        auto gate = release_.get_future().share();
        jobs.submit<int>([gate](JobProgress&) {
            gate.wait();
            return 0;
        }, {});
    }
    ~JobGate() { release(); }
    JobGate(const JobGate&) = delete;
    JobGate& operator=(const JobGate&) = delete;
    void release() {
        if (!std::exchange(released_, true)) release_.set_value();
    }
};

struct WorkingDirectory {
    std::filesystem::path previous = std::filesystem::current_path();
    explicit WorkingDirectory(const std::filesystem::path& directory) { std::filesystem::current_path(directory); }
    ~WorkingDirectory() {
        std::error_code ignored;
        std::filesystem::current_path(previous, ignored);
    }
};

class TemporaryDirectory {
    Studio& studio_;

public:
    std::filesystem::path path;

    explicit TemporaryDirectory(Studio& studio, std::function<std::filesystem::path()> candidate = {});
    ~TemporaryDirectory();
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
};

template <class Callback>
Callback installed(GLFWwindow* window, Callback (*set)(GLFWwindow*, Callback)) {
    const auto callback = set(window, nullptr);
    set(window, callback);
    return callback;
}

void check(bool condition, const char* message);
void draw_once(Studio& studio, int width = check_width, int height = check_height, int framebuffer_scale = 1);
bool idles(const Studio& studio);
std::vector<std::uint8_t> frame_image(Studio& studio);
void idle_frame_is_stable(Studio& studio);
void draw(Studio& studio, int width = check_width, int height = check_height, int framebuffer_scale = 1);
void expect_idle(Studio& studio, const char* failure);
void expect_settles(Studio& studio, const char* failure);
void click(Studio& studio, float x, float y, bool ctrl = false, bool shift = false);
void click(Studio& studio, const Rect& bounds, bool ctrl = false, bool shift = false);
Pixel read(Studio& studio, WGPUTexture texture, const Position& at);
bool near(const Pixel& pixel, const Pixel& expected, int tolerance);
Pixel clear_color(const Studio& studio);
bool background(const Studio& studio, const Pixel& pixel);
bool shows_object(const Studio& studio, const Pixel& pixel);
bool tinted(const Pixel& pixel);
Position project(ViewportView& view, const Vec3& point);
bool inside(const ViewportView& view, const Position& texel);
Position composited(const ViewportView& view, const Position& texel);
Position composited(Studio& studio, const Position& texel);
Pixel frame_pixel(Studio& studio, const Position& at);
std::vector<std::uint8_t> frame_pixels(Studio& studio, const Rect& bounds);
bool composited_line(Studio& studio, ViewportView& view, int at, bool row);
void ctrl_drag(Rml::Element& element, const Position& from, int distance);
Rml::ElementDocument& content_document(Studio& studio);
Rml::ElementFormControl* field(Studio& studio, const char* id);
bool visible_field(Studio& studio, const char* id, std::string_view value);
std::string draft_of(const Studio& studio, std::string_view object, std::string_view id);
void press_enter(Rml::ElementFormControl& control, const char* text);
bool shows_empty_message(Studio& studio);
Transform transform_of(const Studio& studio, std::string_view object);
std::string name_of(const Studio& studio, std::string_view object);
bool palette_lists(const std::vector<ActionPresentation>& actions, std::string_view id);
ThemeColor theme_color(const Studio& studio, const char* id);
ThemeColor over(const ThemeColor& top, const ThemeColor& beneath);
bool shows(const Pixel& pixel, const ThemeColor& color);
Position centre_of(const Rect& bounds);
Rml::ElementDocument& workbench_document();
std::vector<std::string> selected_rows();
std::vector<std::string> rows_of_selection(const Studio& studio);
void click_row(Studio& studio, const Rect& bounds, bool ctrl = false, bool shift = false);
bool shows_icon(const std::string& id);
Pixel pane_pixel(Studio& studio, Rml::Element& inside);
Rml::Element* outliner_row(const std::string& label);
float title_left(Rml::Element& row);
Rect outliner_bounds(Studio& studio, const char* object);
std::vector<std::string> outliner_labels();
void add_four_cubes(Studio& studio, const char* failure);
bool shows_alert(Studio& studio, std::string_view reason);
bool shows_object_at(Studio& studio, ViewportView& view, const Vec3& point);
void view_click(Rml::Element& element, const Position& at);
void view_key(Rml::Element& element, Rml::Input::KeyIdentifier key);
std::string shown_text(Rml::Element& element);
void expect_logged(std::vector<std::string>& logged, const std::vector<std::string>& messages, const char* failure);
void expect_logged(std::vector<std::string>& logged, const std::string& message, const char* failure);
void run_from_palette(Studio& studio, const char32_t* title);
void answer(Studio& studio, const char32_t* text);
std::string editor_tab(const Studio& studio, std::string_view view);
void context_click(Studio& studio, const Rect& bounds);
std::string missing_quick_pick_row(std::string_view id);
void choose(Studio& studio, const char* id);
std::vector<std::uint8_t> shown_pixels(Studio& studio, const ViewportView& view);
void with_unmounted_content(Studio& studio, const std::function<void()>& run);
bool waits_for_blink(const Studio& studio);
void settles_in_two_frames(Studio& studio, const char* failure);
std::string caption_text();
bool shows_title(Studio& studio, GLFWwindow* window, const std::string& title);
void finish_file_job(Studio& studio, const char* failure);
bool file_actions_disabled(const Studio& studio);
void write_file(const std::filesystem::path& file, std::string_view text);
void ask_with(Studio& studio, int key, int mods, const char* failure);
void replace_query(Studio& studio, const char32_t* text);
void retype(Studio& studio, const char32_t* text);
std::string accept_refusal(Studio& studio);
void request_close(GLFWwindow* window);
bool has_temporary_file(const std::filesystem::path& directory);
void block(const std::filesystem::path& file);
std::optional<std::array<double, 2>> tint_centroid(Studio& studio, ViewportView& view);
void press_key(GLFWwindow* window, int code, int mods = 0);
Time frame_at_24(std::int64_t number);
void go_to_frame(Studio& studio, std::int64_t number);
double shown_component(const Studio& studio, const char* component);
void expect_no_device_errors(Studio& studio, const char* step);
Position canvas_pixel(Studio& studio, Canvas& canvas, CanvasPoint view);
void canvas_pointer(Studio& studio, Canvas& canvas, CanvasPoint view);
void canvas_click(Studio& studio, Canvas& canvas, CanvasPoint view);
bool canvas_controls(const AccessibilityFrame& frame);
std::vector<Rml::Element*> key_buttons(Studio& studio);
Rml::Element* content_element(Studio& studio, const char* id);
Rml::ElementFormControlInput* text_field(Studio& studio, const char* id);
void content_click(Studio& studio, Rml::Element& target);
void type_into(Studio& studio, Rml::ElementFormControlInput& input, const char* text);
bool selects(Rml::ElementFormControlInput& input, int start, int end);
void mark(Rml::Element& element);
bool marked(Rml::Element* element);
bool focused(Studio& studio, Rml::Element* element);
void draw_frames(Studio& studio, int frames);
bool menu_at(Studio& studio, const std::array<float, 2>& anchor);
std::array<double, 2> projected(ViewportView& view, const Vec3& point);
void content_press(Studio& studio, const Position& at, int modifiers = 0);
void content_move(Studio& studio, const Position& at, int modifiers = 0);
void content_release(Studio& studio, int modifiers = 0);
bool properties_show_x(Studio& studio);
void expect_workbench_follows(Studio& studio, const char* failure);
std::vector<std::string> objects_of(const Document& document, std::string_view type);
std::vector<double> key_frames(const Document& document, std::string_view component);
std::vector<std::string> timeline_items(const AccessibilityFrame& frame);
bool same_document(const Document& a, const Document& b);

// Domain check suites.
void check_title_bar(Studio& studio);
void check_ui_navigation(Studio& studio);
void check_menus(Studio& studio, GLFWwindow* window);
void check_theme(Studio& studio);
void check_anchor_after_undo(Studio& studio);
void check_anchor_after_delete(Studio& studio);
void check_anchor_with_a_foreign_id(Studio& studio);
void check_unchanged_selection_keeps_the_draft(Studio& studio);
void check_prompt(Studio& studio, std::vector<std::string>& logged);
void check_editor_tab(Studio& studio, GLFWwindow* window);
void check_failures(Studio& studio, std::vector<std::string>& logged);
void check_module_ticks(Studio& studio);
void check_idle(Studio& studio, GLFWwindow* window);
void check_toolbar_keys(Studio& studio);
void check_detached_refusals(Studio& studio);

void check_evaluated_properties(Studio& studio);
void check_time_redraws(Studio& studio);
void check_driven_drag(Studio& studio);
void check_hierarchy(Studio& studio);
void check_viewport_selection(Studio& studio, const Vec3& first_at, const Vec3& second_at);
void check_replace(Studio& studio);
void check_registry_change(Studio& studio);
void check_select_all_drag(Studio& studio);

void check_temporary_directory(Studio& studio);
void check_exit(Studio& studio, GLFWwindow* window, const std::filesystem::path& dir);
void check_cancelled_jobs(Studio& studio, GLFWwindow* window, const std::filesystem::path& saved,
    const std::filesystem::path& directory);
void check_loads(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& saved,
    const std::string& saved_text);
void check_draft_frames(Studio& studio, GLFWwindow* window, const std::string& title);
void check_version2_fixture(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& dir,
    const std::filesystem::path& back);
void check_files(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged);

void check_animation(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged);
void check_key_buttons(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged);
void check_key_pane(Studio& studio, std::vector<std::string>& logged);
void check_timeline_view(Studio& studio, GLFWwindow* window, double& seconds);
void check_timeline_menus(Studio& studio, GLFWwindow* window);
void check_strip_drafts(Studio& studio, GLFWwindow* window);
void check_timeline(Studio& studio, GLFWwindow* window, double& seconds);
void check_timeline_files(Studio& studio, GLFWwindow* window, double& seconds);

} // namespace rmlui_visual::studio_check
