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
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/test_scene_renderer.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/workbench.hpp>

#include "studio.hpp"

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

namespace rmlui_visual {
namespace {

using Pixel = std::array<int, 4>;
using Position = std::array<int, 2>;

// The logical size of the check's frames, which have framebuffer scale 1 except in the high-DPI pass.
constexpr int check_width = 1200, check_height = 800;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void draw_once(Studio& studio, int width = check_width, int height = check_height, int framebuffer_scale = 1) {
    check(studio.draw_frame(width, height, width * framebuffer_scale, height * framebuffer_scale),
        "The studio drew no frame");
}

// Whether the loop would wait for input alone: no frame is needed and no RmlUi context asks for an update.
bool idles(const Studio& studio) { return !studio.frame_needed() && std::isinf(studio.idle_timeout()); }

// The pixels of the last frame.
std::vector<std::uint8_t> frame_image(Studio& studio) {
    const auto& frame = studio.gpu.frame();
    return studio.gpu.read_pixels(frame.texture, 0, 0, frame.width, frame.height);
}

// When the loop would wait for input alone, the last frame must already show everything, so one more frame at the
// same size changes no pixel. A studio that does not idle is left alone: a focused field blinks its caret and a
// transition moves, and the loop draws again for them anyway.
void idle_frame_is_stable(Studio& studio) {
    if (!idles(studio)) return;
    const auto before = frame_image(studio);
    const int width = studio.frame.width, height = studio.frame.height;
    draw_once(studio, width, height, studio.gpu.frame().width / width);
    const auto after = frame_image(studio);
    if (after == before) return;
    std::size_t first = 0;
    while (first < after.size() && first < before.size() && after[first] == before[first]) ++first;
    const auto pixel = first / 4, row_width = static_cast<std::size_t>(studio.gpu.frame().width);
    throw std::runtime_error("An idle frame was stale: the next frame differs first at (" +
        std::to_string(pixel % row_width) + ", " + std::to_string(pixel / row_width) + ")");
}

// Draws a frame, and when the studio then idles, checks that the frame was not stale.
void draw(Studio& studio, int width = check_width, int height = check_height, int framebuffer_scale = 1) {
    draw_once(studio, width, height, framebuffer_scale);
    idle_frame_is_stable(studio);
}

// Checks that the studio idles after a step, and that its last frame was not stale.
void expect_idle(Studio& studio, const char* failure) {
    check(idles(studio), failure);
    idle_frame_is_stable(studio);
}

// Draws the frames that a step still asks for, at most two, as when a Quick Pick closes or a tick publishes context
// keys after the frame recorded what it shows, and then checks that the studio idles.
void expect_settles(Studio& studio, const char* failure) {
    for (int frames = 0; frames < 2 && studio.frame_needed(); ++frames) draw(studio);
    expect_idle(studio, failure);
}

// A primary-button click through the workbench: down on one frame and up on the next, with Ctrl or Shift held when
// asked.
void click(Studio& studio, float x, float y, bool ctrl = false, bool shift = false) {
    Input pointer{x, y};
    pointer.ctrl = ctrl;
    pointer.shift = shift;
    pointer.down = true;
    studio.workbench.input(pointer, &studio.layout);
    draw(studio);
    pointer.down = false;
    pointer.up = true;
    studio.workbench.input(pointer, &studio.layout);
    draw(studio);
}

void click(Studio& studio, const Rect& bounds, bool ctrl = false, bool shift = false) {
    click(studio, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2, ctrl, shift);
}

Pixel read(Studio& studio, WGPUTexture texture, const Position& at) {
    const auto pixels = studio.gpu.read_pixels(texture, at[0], at[1], 1, 1);
    return {pixels[0], pixels[1], pixels[2], pixels[3]};
}

bool near(const Pixel& pixel, const Pixel& expected, int tolerance) {
    for (std::size_t i = 0; i < pixel.size(); ++i)
        if (std::abs(pixel[i] - expected[i]) > tolerance) return false;
    return true;
}

// The view's opaque clear color, the theme's editor.background, with the pixel thresholds: within 1 is background,
// and a difference of more than 8 in some channel shows an object.
Pixel clear_color(const Studio& studio) {
    const auto color = studio.workbench.theme_color("editor.background");
    check(color.has_value(), "The theme has no editor.background");
    return {static_cast<int>(std::lround(color->r)), static_cast<int>(std::lround(color->g)),
        static_cast<int>(std::lround(color->b)), 255};
}
bool background(const Studio& studio, const Pixel& pixel) { return near(pixel, clear_color(studio), 1); }
bool shows_object(const Studio& studio, const Pixel& pixel) {
    auto clear = clear_color(studio);
    clear[3] = pixel[3];
    return !near(pixel, clear, 8);
}

// A selected cube's tint, which is bluer than the grey of an unselected one.
bool tinted(const Pixel& pixel) { return pixel[2] > pixel[0] + 30; }

// The texel of the view's texture, counted from its top-left corner, where a world point projects.
Position project(ViewportView& view, const Vec3& point) {
    const double width = view.texture_width(), height = view.texture_height();
    const auto m = view.camera().view_projection(width / height);
    double clip[4];
    for (int row = 0; row < 4; ++row)
        clip[row] = m[row] * point.x + m[4 + row] * point.y + m[8 + row] * point.z + m[12 + row];
    return {static_cast<int>(std::floor((clip[0] / clip[3] + 1) / 2 * width)),
        static_cast<int>(std::floor((1 - clip[1] / clip[3]) / 2 * height))};
}

bool inside(const ViewportView& view, const Position& texel) {
    return texel[0] >= 0 && texel[1] >= 0 && texel[0] < view.texture_width() && texel[1] < view.texture_height();
}

// The frame pixel that shows a texel of a view: its surface's content origin, rounded to whole framebuffer pixels as
// the view draws its texture, plus the texel.
Position composited(const ViewportView& view, const Position& texel) {
    const auto offset = view.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {static_cast<int>(std::lround(offset.x)) + texel[0], static_cast<int>(std::lround(offset.y)) + texel[1]};
}

// The same for the first view.
Position composited(Studio& studio, const Position& texel) { return composited(*studio.viewport.view(), texel); }

Pixel frame_pixel(Studio& studio, const Position& at) { return read(studio, studio.gpu.frame().texture, at); }

// The frame's pixels inside a logical rectangle of a frame with framebuffer scale 1.
std::vector<std::uint8_t> frame_pixels(Studio& studio, const Rect& bounds) {
    return studio.gpu.read_pixels(studio.gpu.frame().texture, static_cast<int>(bounds.x), static_cast<int>(bounds.y),
        static_cast<int>(bounds.width), static_cast<int>(bounds.height));
}

// Whether the frame shows a row or a column of the view's texture texel for texel, apart from 8 texels at each end,
// and the line crosses an object. A shifted, flipped, blurred or smaller texture fails.
bool composited_line(Studio& studio, ViewportView& view, int at, bool row) {
    constexpr int edge = 8;
    const int length = (row ? view.texture_width() : view.texture_height()) - 2 * edge;
    if (length <= 0 || at < 0 || at >= (row ? view.texture_height() : view.texture_width())) return false;
    const Position start{row ? edge : at, row ? at : edge};
    const int width = row ? length : 1, height = row ? 1 : length;
    const auto texels = studio.gpu.read_pixels(view.texture(), start[0], start[1], width, height);
    const auto origin = composited(view, start);
    const auto shown = studio.gpu.read_pixels(studio.gpu.frame().texture, origin[0], origin[1], width, height);
    bool crosses_object = false;
    for (std::size_t i = 0; i < texels.size(); i += 4) {
        const Pixel texel{texels[i], texels[i + 1], texels[i + 2], texels[i + 3]};
        if (!near({shown[i], shown[i + 1], shown[i + 2], shown[i + 3]}, texel, 2)) return false;
        crosses_object = crosses_object || shows_object(studio, texel);
    }
    return crosses_object;
}

// Ctrl+drags the view element from a frame pixel along x: dragstart there, drag two thirds of the distance, drag the
// whole distance, dragend.
void ctrl_drag(Rml::Element& element, const Position& from, int distance) {
    Rml::Dictionary parameters;
    parameters["ctrl_key"] = 1;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    element.DispatchEvent("dragstart", parameters);
    parameters["mouse_x"] = from[0] + distance * 2 / 3;
    element.DispatchEvent("drag", parameters);
    parameters["mouse_x"] = from[0] + distance;
    element.DispatchEvent("drag", parameters);
    element.DispatchEvent("dragend", parameters);
}

Rml::ElementDocument& content_document(Studio& studio) { return *studio.context.content->GetOwnerDocument(); }

Rml::ElementFormControl* field(Studio& studio, const char* id) {
    return dynamic_cast<Rml::ElementFormControl*>(content_document(studio).GetElementById(id));
}

bool visible_field(Studio& studio, const char* id, std::string_view value) {
    auto* control = field(studio, id);
    return control && control->IsVisible(true) && control->GetValue() == value;
}

// The text that the Properties form for one object gives one of its controls, through the view the studio lends.
std::string draft_of(const Studio& studio, std::string_view object, std::string_view id) {
    Selection one;
    one.select(std::string(object));
    const EvaluatedView stored(studio.document);
    const auto* lent = studio.context.evaluated;
    for (const auto& candidate : property_fields(lent ? *lent : stored, one)) {
        if (candidate.id == id) return candidate.draft;
        for (const auto& component : candidate.components)
            if (candidate.id + "-" + component.suffix == id) return component.draft;
    }
    return {};
}

// Commits a field's text as Enter does.
void press_enter(Rml::ElementFormControl& control, const char* text) {
    control.SetValue(text);
    Rml::Dictionary enter;
    enter["value"] = Rml::String(text);
    enter["linebreak"] = true;
    control.DispatchEvent("change", enter);
}

// Whether the Properties pane shows its empty message.
bool shows_empty_message(Studio& studio) {
    Rml::ElementList found;
    content_document(studio).GetElementsByClassName(found, "properties-empty");
    return found.size() == 1 && found.front()->IsVisible(true);
}

Transform transform_of(const Studio& studio, std::string_view object) {
    const auto* value = studio.document.get(object, object_transform_property);
    check(value && std::holds_alternative<Transform>(*value), "An object has no transform");
    return std::get<Transform>(*value);
}

std::string name_of(const Studio& studio, std::string_view object) {
    const auto* value = studio.document.get(object, object_name_property);
    check(value && std::holds_alternative<std::string>(*value), "An object has no name");
    return std::get<std::string>(*value);
}

bool palette_lists(const std::vector<ActionPresentation>& actions, std::string_view id) {
    return std::any_of(actions.begin(), actions.end(),
        [&](const ActionPresentation& action) { return action.definition.id == id; });
}

constexpr std::array<const char*, 8> palette_actions{"edit.undo", "edit.redo", add_object_operator,
    delete_object_operator, set_parent_operator, clear_parent_operator, select_all_action, clear_selection_action};

// The active theme's color for a registered ID.
ThemeColor theme_color(const Studio& studio, const char* id) {
    const auto color = studio.workbench.theme_color(id);
    if (!color) throw std::runtime_error(std::string("The theme has no color for ") + id);
    return *color;
}

// The opaque color that a theme color shows over an opaque one, with straight alpha blending.
ThemeColor over(const ThemeColor& top, const ThemeColor& beneath) {
    const auto blend = [&](double above, double below) { return below + (above - below) * top.a; };
    return {blend(top.r, beneath.r), blend(top.g, beneath.g), blend(top.b, beneath.b), 1};
}

bool shows(const Pixel& pixel, const ThemeColor& color) {
    return near(pixel, {static_cast<int>(std::lround(color.r)), static_cast<int>(std::lround(color.g)),
        static_cast<int>(std::lround(color.b)), 255}, 2);
}

Position centre_of(const Rect& bounds) {
    return {static_cast<int>(bounds.x + bounds.width / 2), static_cast<int>(bounds.y + bounds.height / 2)};
}

Rml::ElementDocument& workbench_document() {
    auto* context = Rml::GetContext("rmlui-visual-workbench");
    check(context && context->GetDocument(0), "The workbench document is missing");
    return *context->GetDocument(0);
}

// The accessible labels of the Outliner rows that show as selected, in row order.
std::vector<std::string> selected_rows() {
    auto* root = workbench_document().GetElementById("rmlui-collection-" + std::string(outliner_view));
    check(root, "The Outliner's collection element is missing");
    Rml::ElementList rows;
    root->GetElementsByClassName(rows, "collection-row");
    std::vector<std::string> labels;
    for (auto* row : rows)
        if (row->IsClassSet("selected")) labels.push_back(row->GetAttribute<Rml::String>("aria-label", ""));
    return labels;
}

// The accessible labels of the Outliner rows whose objects are selected, in row order.
std::vector<std::string> rows_of_selection(const Studio& studio) {
    std::vector<std::string> labels;
    for (const auto& row : outliner_snapshot(studio.document).rows)
        if (studio.selection.contains(row.id))
            labels.push_back(row.detail.empty() ? row.title : row.title + ", " + row.detail);
    return labels;
}

// A click on an Outliner row, like click(). The frame that changes the selection also highlights it.
void click_row(Studio& studio, const Rect& bounds, bool ctrl = false, bool shift = false) {
    Input pointer{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    pointer.ctrl = ctrl;
    pointer.shift = shift;
    for (const bool down : {true, false}) {
        pointer.down = down;
        pointer.up = !down;
        const auto before = studio.selection.revision();
        studio.workbench.input(pointer, &studio.layout);
        draw(studio);
        if (studio.selection.revision() != before)
            check(selected_rows() == rows_of_selection(studio),
                "Outliner: the frame that handled a click did not highlight the new selection");
    }
}

// Whether a button shows one icon from a $(name) glyph instead of text.
bool shows_icon(const std::string& id) {
    auto* button = workbench_document().GetElementById(id);
    if (!button) return false;
    Rml::ElementList icons;
    button->GetElementsByClassName(icons, "icon");
    return icons.size() == 1 && button->GetInnerRML().find('$') == std::string::npos;
}

// 10. Title bar. The custom title bar is --size-header tall and paints titleBar.activeBackground. It holds the app
// icon, the menu bar, the command center and the side bar toggles, and the workbench's parts start below it. The
// toolbar and title bar buttons show icons.
void check_title_bar(Studio& studio) {
    auto& workbench = studio.workbench;
    draw(studio);
    const auto scale = studio.frame.scale;
    const auto header = design_metric(content_document(studio), "--size-header") * scale;
    check(std::abs(studio.title_height - header) <= .5f, "Title bar: the bar is not --size-header tall");
    const auto center = workbench.view_header_bounds(command_center_mount);
    check(center.width > 0 && center.y >= 0 && center.y + center.height <= studio.title_height + .5f,
        "Title bar: the command center is not in the title bar");
    check(studio.view_bounds.y >= studio.title_height, "Title bar: the editor area starts inside the title bar");
    const auto view = workbench.bounds(menu_bar_title("view"));
    check(workbench.bounds(menu_bar_title("file")).width > 0 && workbench.bounds(menu_bar_title("edit")).width > 0 &&
        view.width > 0 && view.x + view.width < center.x - 4,
        "Title bar: the menu bar does not show File, Edit and View before the command center");
    for (const char* toggle : {"studio.toggle-primary-side-bar", "studio.toggle-secondary-side-bar"}) {
        check(workbench.bounds(title_bar_control(toggle)).width > 0 && workbench.bounds(toggle).width == 0,
            "Title bar: a side bar toggle is not a title bar layout control only");
        check(shows_icon(title_bar_control(toggle)), "Title bar: a side bar toggle does not show its icon");
    }
#ifdef _WIN32
    check(workbench.bounds(window_close_id).width > 0, "Title bar: the custom title bar has no window controls");
    check(studio.undo.modified(), "Custom close: the document has no unsaved changes");
    const auto before_close = write_project(studio.document);
    click(studio, workbench.bounds(window_close_id));
    check(!glfwWindowShouldClose(studio.window) && studio.prompt.active(),
        "Custom close: unsaved work did not keep the window open and ask to save");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!glfwWindowShouldClose(studio.window) && !studio.prompt.active() &&
        write_project(studio.document) == before_close, "Custom close: cancel changed the document or closed");
#endif
    for (const char* tool : {add_object_operator, "edit.undo", "edit.redo"})
        check(shows_icon(tool), "Title bar: a toolbar button does not show its icon");
    const Position gap{static_cast<int>((view.x + view.width + center.x) / 2), static_cast<int>(header / 2)};
    check(shows(frame_pixel(studio, gap), over(theme_color(studio, "titleBar.activeBackground"),
        theme_color(studio, "editor.background"))), "Title bar: the bar does not paint titleBar.activeBackground");
}

// 11. Menus. A title opens its menu, which lists the actions on its menubar.* surface. Right moves to the next menu,
// a chosen row runs its action, and a narrow bar collapses its titles into one menu that opens the chosen menu.
void check_menus(Studio& studio, GLFWwindow* window) {
    auto& workbench = studio.workbench;
    const auto& undo = studio.undo;
    const auto pick = [&](const char* id) {
        const auto row = workbench.quick_pick_bounds(id);
        check(row.height > 0, "Menus: the open menu does not show a row it should");
        const auto at = centre_of(row);
        const float x = static_cast<float>(at[0]), y = static_cast<float>(at[1]);
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        draw(studio);
    };

    const auto file = workbench.bounds(menu_bar_title("file"));
    click(studio, file);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->menu == "file" &&
        workbench.quick_pick_bounds("studio.exit").height > 0 && workbench.quick_pick_bounds("edit.undo").height == 0,
        "Menus: clicking File did not open the File menu with Exit");
    QuickPickInput right;
    right.pointer = {file.x + file.width / 2, file.y + file.height / 2};
    right.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(right);
    draw(studio);
    check(studio.menu && studio.menu->menu == "edit" && workbench.quick_pick_bounds("edit.undo").height > 0 &&
        workbench.quick_pick_bounds("edit.redo").height > 0 && workbench.quick_pick_bounds("studio.exit").height == 0,
        "Menus: Right in the File menu did not open the Edit menu with Undo and Redo");
    const std::string undone(undo.undo_label());
    check(!undone.empty(), "Menus: there is no step for the Edit menu to undo");
    pick("edit.undo");
    check(!workbench.quick_pick_open() && !studio.menu && undo.redo_label() == undone,
        "Menus: Undo in the Edit menu did not undo the last step");
    check(studio.actions.invoke("edit.redo") && undo.undo_label() == undone,
        "Menus: redo after the menu's undo failed");

    // The View menu's side bar toggles are checked while their side bars show, and the title bar's layout control
    // toggles the same side bar.
    click(studio, workbench.bounds(menu_bar_title("view")));
    const auto toggle = studio.actions.describe("studio.toggle-primary-side-bar");
    check(studio.menu && studio.menu->menu == "view" && workbench.quick_pick_bounds("studio.commands").height > 0 &&
        toggle && toggle->status.checked, "Menus: the View menu does not list its actions with the side bar checked");
    pick("studio.toggle-primary-side-bar");
    draw(studio);
    check(studio.layout.collapsed(ViewArea::PrimarySideBar) &&
        workbench.collection_bounds(outliner_view).width == 0,
        "Menus: Toggle Primary Side Bar in the View menu did not hide the Outliner");
    click(studio, workbench.bounds(title_bar_control("studio.toggle-primary-side-bar")));
    draw(studio);
    check(!studio.layout.collapsed(ViewArea::PrimarySideBar) && workbench.collection_bounds(outliner_view).width > 0,
        "Menus: the title bar's side bar toggle did not show the Outliner again");

    // The View menu opens the Command Palette in its place.
    click(studio, workbench.bounds(menu_bar_title("view")));
    pick("studio.commands");
    check(workbench.quick_pick_open() && !studio.menu && workbench.quick_pick_bounds("edit.undo").height > 0,
        "Menus: Command Palette in the View menu did not open the Command Palette");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open(), "Menus: Escape did not close the Command Palette");

    // Exit asks about the unsaved changes first, and Don't Save asks the window to close.
    check(studio.undo.modified(), "Menus: the document has no unsaved changes");
    click(studio, workbench.bounds(menu_bar_title("file")));
    pick("studio.exit");
    check(!glfwWindowShouldClose(window) && studio.prompt.active(), "Menus: Exit with unsaved changes did not ask");
    pick("Don't Save");
    check(glfwWindowShouldClose(window), "Menus: Don't Save did not ask the window to close");
    glfwSetWindowShouldClose(window, GLFW_FALSE);

    // A narrow bar collapses the titles into one menu, which opens the chosen menu in its place.
    constexpr int narrow = 400;
    draw(studio, narrow, check_height);
    const auto collapsed = workbench.bounds(application_menu_id);
    check(collapsed.width > 0 && workbench.bounds(menu_bar_title("file")).width == 0,
        "Menus: a narrow title bar did not collapse its menu titles");
    Input pointer{collapsed.x + collapsed.width / 2, collapsed.y + collapsed.height / 2};
    pointer.down = true;
    workbench.input(pointer, &studio.layout);
    draw(studio, narrow, check_height);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer, &studio.layout);
    draw(studio, narrow, check_height);
    check(studio.menu && studio.menu->surface == menu_bar_surface && workbench.quick_pick_bounds("edit").height > 0,
        "Menus: the collapsed menu does not list the menus");
    const auto edit = centre_of(workbench.quick_pick_bounds("edit"));
    const float x = static_cast<float>(edit[0]), y = static_cast<float>(edit[1]);
    workbench.input_quick_pick({{x, y, 0, true}});
    workbench.input_quick_pick({{x, y, 0, false, true}});
    draw(studio, narrow, check_height);
    check(studio.menu && studio.menu->menu == "edit" && workbench.quick_pick_bounds("edit.undo").height > 0,
        "Menus: choosing Edit in the collapsed menu did not open the Edit menu");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Menus: Escape did not close the Edit menu");
    expect_settles(studio, "Menus: the studio did not idle after the menu bar's menus closed");
}

// The opaque color of a content pane's pixel well inside the pane that holds an element, away from its text.
Pixel pane_pixel(Studio& studio, Rml::Element& inside) {
    auto* pane = &inside;
    while (pane->GetParentNode() && pane->GetParentNode() != studio.context.content) pane = pane->GetParentNode();
    const auto offset = pane->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = pane->GetBox().GetSize(Rml::BoxArea::Border);
    check(size.x > 8 && size.y > 8, "Theme: the Properties pane is not placed");
    return frame_pixel(studio, {static_cast<int>(offset.x + 4), static_cast<int>(offset.y + size.y - 4)});
}

// 12. Theme. The content document follows the workbench's theme: the Properties pane paints sideBar.background and
// its fields input.background, and both change with the theme.
void check_theme(Studio& studio) {
    auto& workbench = studio.workbench;
    const auto outliner = workbench.collection_bounds(outliner_view);
    click(studio, outliner.x + 20, outliner.y + 12);
    draw(studio);
    check(visible_field(studio, "inspector-name", "Box"), "Theme: selecting cube-1 did not show its fields");
    const auto expect = [&](const char* when) {
        const auto pane = over(theme_color(studio, "sideBar.background"), theme_color(studio, "editor.background"));
        auto* name = field(studio, "inspector-name");
        check(name != nullptr, "Theme: the Properties pane has no name field");
        check(shows(pane_pixel(studio, *name), pane), when);
        const auto offset = name->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto height = name->GetBox().GetSize(Rml::BoxArea::Border).y;
        const Position inside{static_cast<int>(offset.x + 2), static_cast<int>(offset.y + height / 2)};
        check(shows(frame_pixel(studio, inside), over(theme_color(studio, "input.background"), pane)), when);
        // The viewport clears to editor.background, so a corner texel away from the cube shows it.
        check(shows(frame_pixel(studio, composited(studio, {2, 2})), theme_color(studio, "editor.background")),
            "Theme: the viewport does not clear to editor.background");
    };
    // The content document's body carries VS Code's theme-type class, as the workbench's does, so module sheets can
    // scope rules by theme type.
    const auto theme_class = [&](const char* type) {
        auto& body = content_document(studio);
        int set = 0;
        for (const char* name : {"vs", "vs-dark", "hc-black", "hc-light"}) set += body.IsClassSet(name) ? 1 : 0;
        return set == 1 && body.IsClassSet(type);
    };
    expect("Theme: the Properties pane or its field does not paint the dark theme's colors");
    check(theme_class("vs-dark"), "Theme: the content body does not carry vs-dark alone in the dark theme");
    const auto dark = theme_color(studio, "sideBar.background");
    studio.frame.light = true;
    check(studio.frame_needed(), "Theme: a theme change did not ask for a frame");
    draw(studio);
    check(theme_color(studio, "sideBar.background") != dark, "Theme: the light theme has the dark side bar color");
    expect("Theme: the Properties pane or its field did not follow the light theme");
    check(theme_class("vs"), "Theme: the content body does not carry vs alone in the light theme");
    studio.frame.contrast = ContrastColors{0x000000, 0xffffff, 0x1aebff, 0x000000, 0x3ff23f};
    draw(studio);
    check(theme_class("hc-black"), "Theme: the content body does not carry hc-black alone in a dark high contrast");
    studio.frame.contrast.reset();
    studio.frame.light = false;
    draw(studio);
    expect("Theme: the Properties pane or its field did not return to the dark theme");
    check(theme_class("vs-dark"), "Theme: the content body does not carry vs-dark again");
}

// The Outliner row with an accessible label, or null.
Rml::Element* outliner_row(const std::string& label) {
    auto* root = workbench_document().GetElementById("rmlui-collection-" + std::string(outliner_view));
    check(root, "The Outliner's collection element is missing");
    Rml::ElementList rows;
    root->GetElementsByClassName(rows, "collection-row");
    for (auto* row : rows)
        if (row->GetAttribute<Rml::String>("aria-label", "") == label) return row;
    return nullptr;
}

// Where an Outliner row's title starts, in workbench document pixels.
float title_left(Rml::Element& row) {
    Rml::ElementList titles;
    row.GetElementsByClassName(titles, "collection-title");
    check(titles.size() == 1, "An Outliner row has no title");
    return titles.front()->GetAbsoluteLeft();
}

Rect outliner_bounds(Studio& studio, const char* object) {
    return studio.workbench.bounds(collection_control_id(outliner_view, object, outliner_view));
}

// The accessible labels of the Outliner's rows, in row order.
std::vector<std::string> outliner_labels() {
    auto* root = workbench_document().GetElementById("rmlui-collection-" + std::string(outliner_view));
    check(root, "The Outliner's collection element is missing");
    Rml::ElementList rows;
    root->GetElementsByClassName(rows, "collection-row");
    std::vector<std::string> labels;
    for (auto* row : rows) labels.push_back(row->GetAttribute<Rml::String>("aria-label", ""));
    return labels;
}

// Empties the document and adds cube-1 to cube-4 with Add Cube.
void add_four_cubes(Studio& studio, const char* failure) {
    auto& actions = studio.actions;
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) &&
        studio.document.objects().empty(), failure);
    for (int i = 0; i < 4; ++i) check(actions.invoke(add_object_operator), failure);
    check(studio.document.objects() == std::vector<std::string>{"cube-1", "cube-2", "cube-3", "cube-4"}, failure);
    draw(studio);
}

// Pruned anchor. The scene drops removed objects from the selection, and the Outliner drops them from the selection
// its last click left, so the pruned selection still counts as the Outliner's and keeps the Shift anchor.
void check_anchor_after_undo(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Pruned anchor: the document did not hold cube-1 to cube-4");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-2", "cube-3", "cube-4"},
        "Pruned anchor: the Shift+click did not select cube-1 to cube-4");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, GLFW_MOD_CONTROL) && !studio.document.contains("cube-4") &&
        studio.selection.objects() == Objects{"cube-1", "cube-2", "cube-3"},
        "Pruned anchor: Ctrl+Z did not remove cube-4 from the document and the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-2"} && studio.selection.primary() == "cube-2",
        "Pruned anchor: a Shift+click after an undo did not range from the anchor cube-1");
}

// A Ctrl+click moves the anchor to the row it deselects, which a Delete of the selection leaves in the document.
void check_anchor_after_delete(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Pruned anchor: the document did not hold cube-1 to cube-4 again");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click_row(studio, outliner_bounds(studio, "cube-3"), false, true);
    click_row(studio, outliner_bounds(studio, "cube-2"), true);
    check(studio.selection.objects() == Objects{"cube-1", "cube-3"},
        "Pruned anchor: the Ctrl+click did not leave cube-1 and cube-3 selected");
    check(studio.actions.invoke(delete_object_operator) && studio.selection.empty() &&
        studio.document.objects() == Objects{"cube-2", "cube-4"}, "Pruned anchor: Delete did not empty the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-4"} && studio.selection.primary() == "cube-4",
        "Pruned anchor: a Shift+click after a delete did not range from the anchor cube-2");
}

// Foreign ID. A host may select an ID the document never held. Only a change that removes an object prunes the
// selection and the Outliner's copy of it, and only of the objects it removed, so the two stay equal across a transform
// change and across a removal of another object, and a Shift+click still ranges from the anchor rather than from the
// primary.
void check_anchor_with_a_foreign_id(Studio& studio) {
    using Objects = std::vector<std::string>;
    add_four_cubes(studio, "Foreign ID: the document did not hold cube-1 to cube-4");
    // The anchor goes to cube-2, which the last Ctrl+click deselects, so the primary is cube-1.
    const auto anchor_on_cube_2 = [&](const char* failure) {
        studio.selection.replace({"ghost"});
        draw(studio);
        click_row(studio, outliner_bounds(studio, "cube-1"), true);
        click_row(studio, outliner_bounds(studio, "cube-2"), true);
        click_row(studio, outliner_bounds(studio, "cube-2"), true);
        check(studio.selection.objects() == Objects{"ghost", "cube-1"} && studio.selection.primary() == "cube-1",
            failure);
    };
    anchor_on_cube_2("Foreign ID: the Ctrl+clicks did not leave ghost and cube-1 selected");
    Transform moved;
    moved.translation.x = 3;
    check(bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-3")}, {"transform", moved}})) &&
        studio.selection.objects() == Objects{"ghost", "cube-1"},
        "Foreign ID: the transform change did not run or pruned the selection");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-4"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-3", "cube-4"},
        "Foreign ID: a Shift+click after a transform change did not range from the anchor cube-2");
    anchor_on_cube_2("Foreign ID: the Ctrl+clicks did not leave ghost and cube-1 selected again");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-4")}})) &&
        studio.selection.objects() == Objects{"ghost", "cube-1"},
        "Foreign ID: the removal of cube-4 did not run or pruned more than the removed objects");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-3"), false, true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-3"},
        "Foreign ID: a Shift+click after a removal did not range from the anchor cube-2");
}

// Unchanged selection. A selection changed and changed back between frames selects what the form shows, so a focused
// draft stays in its field uncommitted.
void check_unchanged_selection_keeps_the_draft(Studio& studio) {
    add_four_cubes(studio, "Unchanged selection: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Unchanged selection: Location X did not take focus");
    location->SetValue("5");
    const auto state = studio.undo.state();
    const auto before = transform_of(studio, "cube-1");
    studio.selection.clear();
    studio.selection.add("cube-1");
    draw(studio);
    auto* focused = content_document(studio).GetContext()->GetFocusElement();
    check(field(studio, "inspector-location-x") == location && focused == location && location->GetValue() == "5",
        "Unchanged selection: the pane rebuilt the form or dropped the focused draft");
    check(studio.undo.state() == state && transform_of(studio, "cube-1") == before,
        "Unchanged selection: the pane committed the draft");
    location->SetValue(draft_of(studio, "cube-1", "inspector-location-x"));
    location->Blur();
    draw(studio);
    check(studio.undo.state() == state, "Unchanged selection: the blur of the restored text committed it");
}

bool shows_alert(Studio& studio, std::string_view reason);
bool shows_object_at(Studio& studio, ViewportView& view, const Vec3& point);

// Lends another view to the studio's modules for one step and lends the studio's own view again, even when the step
// fails.
struct LentView {
    Studio& studio;
    LentView(Studio& studio, EvaluatedView& view) : studio(studio) { studio.context.evaluated = &view; }
    ~LentView() { studio.context.evaluated = &studio.evaluated; }
};

// Evaluated values. With a view lent through the context, Properties shows the view's values at its time. A time
// change alone refreshes them in the same fields, and one that comes after the pane was placed asks for one frame
// through the inspector's tick, after which the studio idles. A focused field without an edit follows the values and
// keeps its focus and caret; one with an edit keeps the user's text. A driven draft is refused whatever the time, and
// a stored draft commits the stored value. Without the view, the same fields show the stored values again.
void check_evaluated_properties(Studio& studio) {
    add_four_cubes(studio, "Evaluated: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "0", "Evaluated: Location X does not show cube-1's stored x");
    double x = 3;
    EvaluatedView view(studio.document);
    EvaluationProvider provider;
    provider.id = "check.drive";
    provider.evaluate = [&x](const Document& document, Time, OverrideSink& sink) {
        const auto* stored = document.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = x;
        sink.set("cube-1", object_transform_property, transform);
    };
    view.add_provider(provider);
    const LentView lent(studio, view);
    const auto showing = [&](const char* value) {
        return field(studio, "inspector-location-x") == location_x && location_x->GetValue() == value;
    };
    draw(studio);
    // The studio's view keys through the timeline and the lent one keys nothing, so the form lost its key buttons and
    // was built again.
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(!content_document(studio).GetElementById("inspector-location-x-key") && showing("3"),
        "Evaluated: the lent view's value is not shown, or a view without a keyer shows key buttons");
    expect_idle(studio, "Evaluated: the frame that showed the lent view left another frame to draw");

    x = 10;
    view.set_time(Time{10});
    // The inspector's tick shows a time change made after the pane was placed in the same field, asking no frame.
    check(!studio.inspector.tick(studio.context) && showing("10"),
        "Evaluated: the inspector's tick did not show a time change in place without asking for a frame");
    draw(studio);
    check(showing("10"), "Evaluated: a time change did not refresh the value in the same field");
    expect_idle(studio, "Evaluated: the frame after the time change left another frame to draw");

    auto& context = *content_document(studio).GetContext();
    check(location_x->Focus(), "Evaluated: Location X did not take focus");
    location_x->SetSelectionRange(1, 1);
    x = 20;
    view.set_time(Time{20});
    draw(studio);
    int start = -1, end = -1;
    location_x->GetSelection(&start, &end, nullptr);
    check(showing("20") && context.GetFocusElement() == location_x && start == 1 && end == 1,
        "Evaluated: a focused field without an edit did not follow the time with its focus and caret");
    // A selected range, here the whole text as select-all leaves it, survives a time change too.
    location_x->Select();
    x = 125;
    view.set_time(Time{125});
    draw(studio);
    location_x->GetSelection(&start, &end, nullptr);
    check(showing("125") && context.GetFocusElement() == location_x && start == 0 && end == 3,
        "Evaluated: a focused field without an edit lost its selected range when it followed the time");
    location_x->SetSelectionRange(1, 1);

    location_x->SetValue("8");
    x = 30;
    view.set_time(Time{30});
    draw(studio);
    check(showing("8") && context.GetFocusElement() == location_x,
        "Evaluated: a time change replaced the focused field's edit");
    const auto state = studio.undo.state();
    press_enter(*location_x, "8");
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "The property is animated. Edit its keys instead.") && studio.undo.state() == state &&
        transform_of(studio, "cube-1").translation.x == 0, "Evaluated: a driven draft was not refused unchanged");
    // Leaving the field with its draft is refused the same way, and the field then shows the time's value.
    location_x->Blur();
    for (int frames = 0; frames < 3; ++frames) draw(studio);
    check(showing("30") && studio.undo.state() == state, "Evaluated: the refused field did not show the value again");

    studio.selection.select("cube-2");
    draw(studio);
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "0" && location_x->Focus(),
        "Evaluated: cube-2's Location X does not show its stored x or take focus");
    location_x->SetValue("2");
    view.set_time(Time{40});
    draw(studio);
    press_enter(*location_x, "2");
    check(transform_of(studio, "cube-2").translation.x == 2 && studio.undo.undo_label() == "Set Transform",
        "Evaluated: a stored draft did not commit after the time changed");
    location_x->Blur();

    studio.selection.select("cube-1");
    draw(studio);
    location_x = dynamic_cast<Rml::ElementFormControlInput*>(field(studio, "inspector-location-x"));
    check(location_x && location_x->GetValue() == "30", "Evaluated: cube-1 does not show the view's x");
    studio.context.evaluated = nullptr;
    draw(studio);
    check(showing("0"), "Evaluated: without the view, the same field does not show the stored x");
    expect_idle(studio, "Evaluated: the frame without the view left another frame to draw");
}

// Time redraws. The studio lends its own view, whose time the timeline owns, so the timeline's actions change it. A
// time change between frames asks for one frame, after which the studio idles, with no provider and with one that moves
// cube-1 to its frame number, which the viewport then shows where the time puts it. An unchanged view renders nothing.
void check_time_redraws(Studio& studio) {
    auto& actions = studio.actions;
    add_four_cubes(studio, "Time redraws: the document did not hold cube-1 to cube-4");
    studio.selection.clear();
    check(bool(studio.operators.run(add_sequence_operator, {})) && !studio.timeline.sequence().empty(),
        "Time redraws: Add Sequence did not give the timeline a sequence");
    expect_settles(studio, "Time redraws: the studio did not idle before the time changed");
    check(studio.context.evaluated == &studio.evaluated, "Time redraws: the studio does not lend its own view");
    auto& evaluated = studio.evaluated;
    const auto time = evaluated.time();
    check(actions.invoke(next_frame_action) && evaluated.time() != time,
        "Time redraws: Next Frame did not change the view's time");
    check(studio.frame_needed(), "Time redraws: a time change did not ask for a frame");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after a time change left another frame to draw");

    auto* view = studio.viewport.view();
    check(view && view->texture(), "Time redraws: the viewport has no view");
    EvaluationProvider provider;
    provider.id = "check.time";
    provider.evaluate = [](const Document& document, Time at, OverrideSink& sink) {
        const auto* stored = document.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = double(at.flicks / frame_time(1, {24, 1})->flicks % 4);
        sink.set("cube-1", object_transform_property, transform);
    };
    check(actions.invoke(first_frame_action) && evaluated.time() == frame_time(1, {24, 1}),
        "Time redraws: First Frame did not go to frame 1");
    evaluated.add_provider(provider);
    check(studio.frame_needed(), "Time redraws: an added provider did not ask for a frame");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after the provider was added left another frame to draw");
    const auto renders = studio.viewport.renderer()->render_count();
    draw(studio);
    check(studio.viewport.renderer()->render_count() == renders && idles(studio),
        "Time redraws: a frame with an unchanged view rendered the viewport or left another frame to draw");
    check(background(studio, read(studio, view->texture(), project(*view, {2, 0, 0}))),
        "Time redraws: the viewport shows an object where the time will put cube-1");
    check(actions.invoke(next_frame_action), "Time redraws: Next Frame did not run");
    check(studio.frame_needed(), "Time redraws: a time change with a provider did not ask for a frame");
    draw(studio);
    // The first frame after the time change renders and shows the new place; any later frame renders nothing.
    check(studio.viewport.renderer()->render_count() == renders + 1 && shows_object_at(studio, *view, {2, 0, 0}),
        "Time redraws: the first frame after the time change did not render and show cube-1 where the time puts it");
    expect_idle(studio, "Time redraws: the frame after the time change left another frame to draw");
    check(studio.viewport.renderer()->render_count() == renders + 1,
        "Time redraws: the viewport rendered again after the frame that showed the time");
    check(evaluated.remove_provider("check.time"), "Time redraws: the provider was not removed");
    check(actions.invoke(first_frame_action), "Time redraws: First Frame did not run");
    draw(studio);
    expect_idle(studio, "Time redraws: the frame after the provider went left another frame to draw");
}

// Driven drag. A provider drives cube-1 to its stored transform, which keeps it in place but makes it driven, and it
// names no commit operator. A Ctrl+drag over cube-1 and cube-2 moves cube-2 alone in one undo step and shows the
// refusal once.
void check_driven_drag(Studio& studio) {
    add_four_cubes(studio, "Driven drag: the document did not hold cube-1 to cube-4");
    Transform beside;
    beside.translation = {2, 0, 0};
    check(bool(studio.operators.run(set_transform_operator,
        {{"object", std::string("cube-2")}, {"transform", beside}})),
        "Driven drag: cube-2 was not moved beside cube-1");
    EvaluationProvider provider;
    provider.id = "check.drive";
    provider.evaluate = [](const Document& document, Time, OverrideSink& sink) {
        if (const auto* stored = document.get("cube-1", object_transform_property))
            sink.set("cube-1", object_transform_property, *stored);
    };
    studio.evaluated.add_provider(provider);
    studio.selection.select("cube-1");
    studio.selection.add("cube-2");
    draw(studio);
    expect_settles(studio, "Driven drag: the studio did not idle before the drag");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Driven drag: the viewport has no view");
    const auto state = studio.undo.state();
    const auto reports = studio.reports;
    ctrl_drag(*view->element(), composited(studio, project(*view, beside.translation)), 120);
    draw(studio);
    const auto moved = transform_of(studio, "cube-2");
    check(transform_of(studio, "cube-1") == Transform{} && moved.translation.x > 2,
        "Driven drag: the drag moved the driven cube-1 or did not move cube-2");
    // The status bar shows the alert in the frame after the one whose dispatch took the refusal.
    expect_settles(studio, "Driven drag: the studio did not idle after the drag");
    check(shows_alert(studio, "The property is animated. Edit its keys instead.") && studio.reports == reports + 1,
        "Driven drag: the refusal was not shown once");
    check(studio.actions.invoke("edit.undo") && studio.undo.state() == state &&
        transform_of(studio, "cube-2") == beside,
        "Driven drag: the drag was not one undo step");
    studio.selection.select("cube-2");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location != nullptr, "Mixed refusals: Location X is missing");
    const auto mixed_reports = studio.reports;
    press_enter(*location, "abc");
    studio.selection.add("cube-1");
    ctrl_drag(*view->element(), composited(studio, project(*view, beside.translation)), 120);
    draw_once(studio);
    check(studio.alert == "Enter a finite number.",
        "Mixed refusals: the viewport overwrote the inspector's refusal before it could be displayed");
    const auto displays = [&](std::string_view reason) {
        auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
        return item && item->GetInnerRML().find(reason) != std::string::npos;
    };
    draw_once(studio);
    check(displays("Enter a finite number."), "Mixed refusals: the inspector's reason never reached the status item");
    draw_once(studio);
    check(displays("The property is animated. Edit its keys instead.") && studio.reports == mixed_reports + 2,
        "Mixed refusals: the viewport's reason did not follow the inspector's exactly once");
    check(studio.actions.invoke("edit.undo") && studio.undo.state() == state &&
        transform_of(studio, "cube-2") == beside, "Mixed refusals: the second drag did not undo");
    check(studio.evaluated.remove_provider("check.drive"), "Driven drag: the provider was not removed");
    expect_settles(studio, "Driven drag: the studio did not idle after the provider went");
}

// Hierarchy. Set Parent from the palette parents the other selected cube to the primary. The Outliner shows the
// child indented under its parent, a Ctrl+drag of both moves the parent, which carries the child, and the
// parent's disclosure collapses its row.
void check_hierarchy(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    using Objects = std::vector<std::string>;
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Hierarchy: deleting every selected object did not empty the document");
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        document.objects() == Objects{"cube-1", "cube-2"}, "Hierarchy: Add Cube did not add cube-1 and cube-2");
    Transform above;
    above.translation = {0, 2, 0};
    check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-2")}, {"transform", above}})),
        "Hierarchy: cube-2 did not move above cube-1");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"));
    click_row(studio, outliner_bounds(studio, "cube-1"), true);
    check(studio.selection.objects() == Objects{"cube-2", "cube-1"} && studio.selection.primary() == "cube-1",
        "Hierarchy: the clicks did not select both cubes with cube-1 as the primary");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Hierarchy: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Set Parent"});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(document.parent("cube-2") == "cube-1" && document.roots() == Objects{"cube-1"} &&
        studio.undo.undo_label() == "Set Parent", "Hierarchy: Set Parent from the palette did not parent cube-2");
    draw(studio);
    auto* parent_row = outliner_row("Cube 1, cube");
    auto* child_row = outliner_row("Cube 2, cube");
    check(parent_row && child_row && parent_row->GetAttribute<Rml::String>("aria-level", "") == "1" &&
        child_row->GetAttribute<Rml::String>("aria-level", "") == "2" &&
        parent_row->GetAttribute<Rml::String>("aria-expanded", "") == "true",
        "Hierarchy: the Outliner rows do not show cube-2 one level under the expanded cube-1");
    check(title_left(*child_row) > title_left(*parent_row), "Hierarchy: the Outliner does not indent cube-2");

    // Ctrl+drag moves cube-1 alone in the document, and cube-2 moves with it in the viewport.
    auto* view = studio.viewport.view();
    const auto parent_at = project(*view, {}), child_at = project(*view, above.translation);
    check(inside(*view, parent_at) && inside(*view, child_at) &&
        shows_object(studio, read(studio, view->texture(), child_at)), "Hierarchy: cube-2 is not drawn in the view");
    ctrl_drag(*view->element(), composited(studio, parent_at), 120);
    const auto offset = transform_of(studio, "cube-1").translation;
    check(offset.x > 0 && transform_of(studio, "cube-2") == above,
        "Hierarchy: Ctrl+drag did not move cube-1 alone in the document");
    draw(studio);
    const auto moved_parent = project(*view, offset), moved_child = project(*view, {offset.x, offset.y + 2, offset.z});
    check(inside(*view, moved_parent) && inside(*view, moved_child), "Hierarchy: a moved cube left the view");
    check(shows_object(studio, read(studio, view->texture(), moved_parent)) &&
        background(studio, read(studio, view->texture(), parent_at)), "Hierarchy: cube-1 is not drawn where it moved");
    check(shows_object(studio, read(studio, view->texture(), moved_child)) &&
        background(studio, read(studio, view->texture(), child_at)), "Hierarchy: cube-2 did not move with cube-1");
    check(actions.invoke("edit.undo") && transform_of(studio, "cube-1") == Transform{},
        "Hierarchy: undo did not bring cube-1 back");
    // The undo rebuilt the Outliner's rows, so a frame shows them before the next click presses one.
    draw(studio);

    // The disclosure collapses cube-1's row, which hides cube-2's row, and expands it again.
    const auto disclosure = workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view));
    check(disclosure.width > 0 && disclosure.height > 0, "Hierarchy: cube-1's row has no disclosure");
    click(studio, disclosure);
    check(studio.frame_requested && studio.frame_needed(),
        "Hierarchy: the collapsed Outliner did not ask for a frame to show it");
    draw(studio);
    check(!outliner_row("Cube 2, cube") && outliner_row("Cube 1, cube")->GetAttribute<Rml::String>(
        "aria-expanded", "") == "false", "Hierarchy: collapsing cube-1 did not hide cube-2's row");
    click(studio, workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view)));
    draw(studio);
    check(outliner_row("Cube 2, cube") != nullptr, "Hierarchy: expanding cube-1 did not show cube-2's row again");
    check(studio.selection.objects() == Objects{"cube-2", "cube-1"}, "Hierarchy: the disclosure changed the selection");

    // Left collapses the focused row and Right expands it, through the collection's keyboard path.
    const auto press = [&](CollectionNavigation navigation) {
        Input input;
        input.collection_navigation = navigation;
        workbench.input(input, &studio.layout);
        draw(studio);
        draw(studio);
    };
    const auto collapsed = [&] {
        auto* row = outliner_row("Cube 1, cube");
        check(row != nullptr, "Hierarchy: cube-1's row is missing");
        return !outliner_row("Cube 2, cube") && row->GetAttribute<Rml::String>("aria-expanded", "") == "false";
    };
    click_row(studio, outliner_bounds(studio, "cube-1"));
    press(CollectionNavigation::Left);
    check(collapsed(), "Hierarchy: Left did not collapse cube-1's row");
    press(CollectionNavigation::Right);
    check(!collapsed() && outliner_row("Cube 2, cube"), "Hierarchy: Right did not expand cube-1's row");

    // A row that loses its last child forgets that it was collapsed, so it opens when it has children again.
    press(CollectionNavigation::Left);
    check(collapsed(), "Hierarchy: Left did not collapse cube-1's row again");
    check(bool(studio.operators.run(clear_parent_operator, {{"object", std::string("cube-2")}})) &&
        bool(studio.operators.run(set_parent_operator,
            {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})),
        "Hierarchy: cube-2 did not leave cube-1 and come back");
    draw(studio);
    check(!collapsed() && outliner_row("Cube 2, cube"), "Hierarchy: cube-1 stayed collapsed after losing its child");

    // Under a parent turned 90 degrees about Z, Ctrl+drag still moves cube-2 with the pointer. cube-2 starts at the
    // parent's origin, where the camera's target is, so the drop point is where its centre lands.
    Transform turned;
    turned.rotation_degrees = {0, 0, 90};
    check(bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-1")}, {"transform", turned}})) &&
        bool(studio.operators.run(set_transform_operator,
            {{"object", std::string("cube-2")}, {"transform", Transform{}}})),
        "Hierarchy: cube-1 did not turn or cube-2 did not move to its origin");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"));
    check(studio.selection.objects() == Objects{"cube-2"}, "Hierarchy: cube-2 is not selected alone");
    const auto start = project(*view, {});
    ctrl_drag(*view->element(), composited(studio, start), 120);
    draw(studio);
    const auto world = object_world_matrix(studio.evaluated, "cube-2");
    const auto landed = project(*view, {world[12], world[13], world[14]});
    check(std::abs(landed[0] - (start[0] + 120)) <= 2 && std::abs(landed[1] - start[1]) <= 2,
        "Hierarchy: Ctrl+drag under a turned parent did not move cube-2 with the pointer");
    check(inside(*view, landed) && shows_object(studio, read(studio, view->texture(), landed)),
        "Hierarchy: cube-2 is not drawn where the pointer dropped it");
}

// A press and release of the primary button on the view element at a frame pixel, as RmlUi sends them.
void view_click(Rml::Element& element, const Position& at) {
    Rml::Dictionary parameters;
    parameters["button"] = 0;
    parameters["mouse_x"] = at[0];
    parameters["mouse_y"] = at[1];
    element.DispatchEvent("mousedown", parameters);
    element.DispatchEvent("mouseup", parameters);
}

void view_key(Rml::Element& element, Rml::Input::KeyIdentifier key) {
    Rml::Dictionary parameters;
    parameters["key_identifier"] = static_cast<int>(key);
    element.DispatchEvent("keydown", parameters);
}

// Click select, Box select and Render on change. cube-1 and cube-2 show at the given world positions, and nothing is
// selected.
void check_viewport_selection(Studio& studio, const Vec3& first_at, const Vec3& second_at) {
    using Objects = std::vector<std::string>;
    auto& selection = studio.selection;
    auto* view = studio.viewport.view();
    auto& surface = *view->element();
    draw(studio);
    const auto first = project(*view, first_at), second = project(*view, second_at);
    const Position empty{8, 8};
    check(inside(*view, first) && inside(*view, second) && shows_object(studio, read(studio, view->texture(), first)) &&
        shows_object(studio, read(studio, view->texture(), second)) &&
        background(studio, read(studio, view->texture(), empty)), "Click select: the cubes are not where expected");

    // Click select. A click on cube-1's pixel selects it, and the frame that follows tints it. The Outliner's anchor
    // moves to cube-1, so a Shift+click on cube-2's row ranges from cube-1.
    click_row(studio, outliner_bounds(studio, "cube-2"));
    // The frame after the click shows the new selection in the Outliner's rows, although it highlights them after its
    // last placement, and the loop then waits on that frame.
    const auto outliner = studio.workbench.collection_bounds(outliner_view);
    const auto rows_before = frame_pixels(studio, outliner);
    view_click(surface, composited(studio, first));
    check(selection.objects() == Objects{"cube-1"} && selection.primary() == "cube-1",
        "Click select: a click on cube-1's pixel did not select cube-1");
    draw_once(studio);
    const auto rows_after = frame_pixels(studio, outliner);
    check(idles(studio), "Click select: the frame after the click did not idle");
    check(rows_after != rows_before, "Click select: the frame after the click did not change the Outliner's pixels");
    draw_once(studio);
    check(frame_pixels(studio, outliner) == rows_after,
        "Click select: the Outliner's rows showed the viewport click's selection only in a later frame");
    check(tinted(read(studio, view->texture(), first)) && !tinted(read(studio, view->texture(), second)),
        "Click select: the frame after the click does not tint cube-1 alone");
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(selection.objects() == Objects{"cube-1", "cube-2"} && selection.primary() == "cube-2",
        "Click select: a Shift+click in the Outliner did not range from the cube clicked in the viewport");
    view_click(surface, composited(studio, empty));
    check(selection.empty(), "Click select: a click on empty space did not clear the selection");
    draw(studio);
    check(!tinted(read(studio, view->texture(), first)) && !tinted(read(studio, view->texture(), second)),
        "Click select: the frame after the click on empty space still tints a cube");

    // Box select. B arms a box, and the drag shows the marquee in the focus border's color instead of orbiting.
    const auto camera = view->camera();
    view_key(surface, Rml::Input::KI_B);
    draw(studio);
    check(surface.IsClassSet("box-select"), "Box select: B did not arm a box");
    expect_settles(studio, "Box select: the studio did not idle with a box armed");
    const auto from = composited(studio, {std::min(first[0], second[0]) - 12, std::min(first[1], second[1]) - 12});
    const auto to = composited(studio, {std::max(first[0], second[0]) + 12, std::max(first[1], second[1]) + 12});
    Rml::Dictionary parameters;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    surface.DispatchEvent("dragstart", parameters);
    parameters["mouse_x"] = to[0];
    parameters["mouse_y"] = to[1];
    surface.DispatchEvent("drag", parameters);
    draw(studio);
    Rml::ElementList marquees;
    surface.GetElementsByClassName(marquees, "viewport-marquee");
    check(marquees.size() == 1 && marquees.front()->IsVisible(true), "Box select: the drag shows no marquee");
    auto& marquee = *marquees.front();
    const auto border = marquee.GetProperty<Rml::Colourb>("border-left-color");
    check(shows({border.red, border.green, border.blue, 255}, theme_color(studio, "focusBorder")) &&
        marquee.GetAbsoluteLeft() == from[0] && marquee.GetAbsoluteTop() == from[1] &&
        marquee.GetOffsetWidth() == to[0] - from[0] + 1, "Box select: the marquee is not the focus border's box");
    // The fill is the editor's translucent selection color, so the cubes show through it.
    const auto fill = marquee.GetProperty<Rml::Colourb>("background-color");
    const auto selection_fill = theme_color(studio, "editor.inactiveSelectionBackground");
    check(selection_fill.a < 1 && shows({fill.red, fill.green, fill.blue, 255}, selection_fill) &&
        std::abs(fill.alpha - std::lround(selection_fill.a * 255)) <= 1,
        "Box select: the marquee is not filled with editor.inactiveSelectionBackground");
    surface.DispatchEvent("dragend", parameters);
    check(selection.objects() == Objects{"cube-1", "cube-2"} && selection.primary() == "cube-2",
        "Box select: a box over both cubes did not select both");
    draw(studio);
    check(!marquee.IsVisible(true) && view->camera() == camera, "Box select: the box left its marquee or orbited");
    check(tinted(read(studio, view->texture(), first)) && tinted(read(studio, view->texture(), second)),
        "Box select: the frame after the box does not tint both cubes");

    // Render on change. Frames without input draw the viewport's last texture without rendering it again, and a
    // change renders in the frame that follows it.
    const auto& renderer = *studio.viewport.renderer();
    draw(studio);
    const auto rendered = renderer.render_count();
    draw(studio);
    draw(studio);
    check(renderer.render_count() == rendered && !studio.frame_requested,
        "Render on change: two frames with no input rendered the viewport again");
    check(studio.actions.invoke(clear_selection_action), "Render on change: Clear Selection did not run");
    draw(studio);
    check(renderer.render_count() == rendered + 1 && !tinted(read(studio, view->texture(), first)),
        "Render on change: the frame after a selection change did not render it");
    view_key(surface, Rml::Input::KI_LEFT);
    draw(studio);
    draw(studio);
    check(renderer.render_count() == rendered + 2, "Render on change: an orbit did not render exactly once");
    view_key(surface, Rml::Input::KI_RIGHT);
    draw(studio);
}

// Replace. A draft left in a field when Document::replace() brings in a document that reuses the object's ID is
// dropped with the old form, never committed to the new document's object. The replace clears the undo history, so
// this step runs last.
void check_replace(Studio& studio) {
    const auto& undo = studio.undo;
    check(!studio.document.objects().empty(), "Replace: the document has no object");
    const auto object = studio.document.objects().front();
    // A collapsed row expands again, because the replaced document's objects can reuse the IDs.
    check(studio.document.children(object).size() == 1, "Replace: the first object has no child");
    const auto child = studio.document.children(object).front();
    const auto child_bounds = [&] { return outliner_bounds(studio, child.c_str()); };
    click(studio, studio.workbench.bounds(collection_disclosure_id(outliner_view, object, outliner_view)));
    draw(studio);
    check(child_bounds().height == 0, "Replace: the disclosure did not collapse the first object's row");
    studio.selection.select(object);
    draw(studio);
    const auto before = transform_of(studio, object);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Replace: Location X did not take focus");
    pending->SetValue(before.translation.x == 7 ? "8" : "7");
    Document reopened(studio.document);
    studio.document.replace(std::move(reopened));
    draw(studio);
    check(studio.selection.objects() == std::vector<std::string>{object} && !undo.can_undo(),
        "Replace: the selection or the undo history did not follow the replaced document");
    check(child_bounds().height > 0, "Replace: the Outliner kept the replaced document's collapse state");
    auto* replaced = field(studio, "inspector-location-x");
    check(replaced != nullptr, "Replace: the pane has no Location X field");
    Rml::Dictionary enter;
    enter["value"] = replaced->GetValue();
    enter["linebreak"] = true;
    replaced->DispatchEvent("change", enter);
    replaced->Blur();
    check(transform_of(studio, object) == before && !undo.can_undo(),
        "Replace: a draft typed before the replace was committed to the new document's object");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, object, "inspector-location-x")),
        "Replace: Location X does not show the new document's value");
}

// The text that an element shows, from its text descendants in document order.
std::string shown_text(Rml::Element& element) {
    if (auto* text = dynamic_cast<Rml::ElementText*>(&element)) return text->GetText();
    std::string out;
    for (int i = 0; i < element.GetNumChildren(); ++i) out += shown_text(*element.GetChild(i));
    return out;
}

// Consumes the entries of the check's RmlUi log that a step provoked on purpose, and fails without one of them or
// with another entry, so a step that logs twice cannot hide a later step that logs nothing.
void expect_logged(std::vector<std::string>& logged, const std::vector<std::string>& messages, const char* failure) {
    for (const auto& message : messages) {
        const auto found = std::find(logged.begin(), logged.end(), message);
        check(found != logged.end(), failure);
        logged.erase(found);
    }
    check(logged.empty(), failure);
}

void expect_logged(std::vector<std::string>& logged, const std::string& message, const char* failure) {
    expect_logged(logged, std::vector<std::string>{message}, failure);
}

// Opens the Command Palette with Ctrl+Shift+P and runs the command whose title is typed, as Enter does.
void run_from_palette(Studio& studio, const char32_t* title) {
    auto& workbench = studio.workbench;
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Prompt: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, title});
    draw(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
}

// Types an answer into the open question, and presses Enter in the frame after the rows show it.
void answer(Studio& studio, const char32_t* text) {
    studio.workbench.input_quick_pick({{}, text});
    draw(studio);
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
}

// Whether the status bar shows the alert with the reason.
bool shows_alert(Studio& studio, std::string_view reason) {
    const auto bounds = studio.workbench.bounds(status_control_id("studio.alert"));
    return studio.alert == reason && bounds.width > 0 && bounds.height > 0;
}

// Prompt. Rename Object and Set Color from the palette ask for the name and the color in the Quick Pick. Escape on the
// question runs nothing. A refusal, an exception and a rejected Properties draft show in the status bar's alert.
void check_prompt(Studio& studio, std::vector<std::string>& logged) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) &&
        actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Prompt: the document does not hold cube-1 alone");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(studio.selection.primary() == "cube-1", "Prompt: the click did not select cube-1");

    // Rename Object asks for the name, and Enter renames cube-1.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active() && workbench.quick_pick_open() && workbench.quick_pick_bounds("accept").height > 0,
        "Prompt: Rename Object from the palette did not ask for the name");
    answer(studio, U"Box");
    check(name_of(studio, "cube-1") == "Box" && undo.undo_label() == "Rename Object" && !studio.prompt.active() &&
        !workbench.quick_pick_open(), "Prompt: the answer did not rename cube-1 as one step");
    draw(studio);
    check(outliner_row("Box, cube") != nullptr, "Prompt: the Outliner does not show Box");

    // Set Color asks for the color, and the cube draws red once it is no longer selected.
    run_from_palette(studio, U"Set Color");
    answer(studio, U"#FF0000");
    check(undo.undo_label() == "Set Color" && !studio.prompt.active(), "Prompt: Set Color did not run");
    check(actions.invoke(clear_selection_action), "Prompt: Clear Selection did not run");
    draw(studio);
    draw(studio);
    auto* view = studio.viewport.view();
    check(view != nullptr, "Prompt: the viewport has no view");
    const auto centre = project(*view, transform_of(studio, "cube-1").translation);
    const auto pixel = read(studio, view->texture(), centre);
    check(inside(*view, centre) && pixel[0] > pixel[1] + 30 && pixel[0] > pixel[2] + 30,
        "Prompt: the viewport does not draw cube-1 red");

    // Escape on the question runs nothing.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    const auto state = undo.state();
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Prompt: Rename Object did not ask again");
    workbench.input_quick_pick({{}, U"Crate"});
    draw(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && undo.state() == state &&
        undo.undo_label() == "Set Color" && name_of(studio, "cube-1") == "Box",
        "Prompt: Escape on the question ran the operator or changed the undo label");

    // Another picker that opens over the question drops the prompt, and the palette shows its commands.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Prompt: Rename Object did not ask again");
    studio.open_palette();
    draw(studio);
    check(!studio.prompt.active() && workbench.quick_pick_open() &&
        workbench.quick_pick_bounds(add_object_operator).height > 0,
        "Prompt: the Command Palette that replaced the question does not show its commands");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open() && undo.state() == state, "Prompt: the replaced question ran");

    // A replaced document ends the prompt and closes its question.
    run_from_palette(studio, U"Rename Object");
    Document reopened(studio.document);
    studio.document.replace(std::move(reopened));
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && name_of(studio, "cube-1") == "Box",
        "Prompt: a replace did not end the prompt and close its question");

    // A target removed while the question is open makes the run refuse, and the alert shows the reason until a click
    // dismisses it.
    run_from_palette(studio, U"Rename Object");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})),
        "Prompt: cube-1 was not deleted");
    answer(studio, U"Crate");
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && shows_alert(studio, "Select an object."),
        "Prompt: the refused run did not show its reason in the status bar");
    click(studio, workbench.bounds(status_control_id("studio.alert")));
    draw(studio);
    check(studio.alert.empty() && workbench.bounds(status_control_id("studio.alert")).width == 0,
        "Prompt: a click did not dismiss the alert");
    check(actions.invoke("edit.undo") && document.contains("cube-1"), "Prompt: undo did not restore cube-1");

    // An operator that throws from the palette is a refusal with the exception's message, and the studio goes on.
    studio.operators.add({"check.throw", "Throw in the Check", "Check", "", "", {{"palette", 9, 0}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
            throw std::runtime_error("The check operator failed");
        });
    run_from_palette(studio, U"Throw in the Check");
    draw(studio);
    studio.operators.remove("check.throw");
    check(shows_alert(studio, "The check operator failed."), "Prompt: the exception did not show as the alert");
    expect_logged(logged, "A command failed: The check operator failed", "Prompt: the exception was not logged");

    // An operator whose poll throws shows as unavailable, and the frames that ask for its status log nothing. A run
    // that finds it unavailable shows the reason and logs the poll's message once.
    bool poll_throws = true;
    studio.operators.add({"check.poll", "Poll in the Check", "Check", "", "", {{"palette", 9, 1}}},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); },
        [&poll_throws](const Document&, const OperatorParams&, const ActionContext&) -> ActionStatus {
            if (poll_throws) throw std::runtime_error("The check poll failed");
            return {};
        });
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Prompt: Ctrl+Shift+P did not open the Command Palette");
    workbench.input_quick_pick({{}, U"Poll in the Check"});
    for (int i = 0; i < 3; ++i) draw(studio);
    const auto unavailable = studio.actions.status("check.poll");
    check(logged.empty() && !unavailable.enabled && unavailable.disabled_reason == "The operator is not available.",
        "Prompt: a throwing poll was not unavailable, or its frames logged it");
    poll_throws = false;
    draw(studio);
    // The poll throws again between the frame that showed the row enabled and the run.
    poll_throws = true;
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    draw(studio);
    studio.operators.remove("check.poll");
    check(shows_alert(studio, "The operator is not available."), "Prompt: the throwing poll did not show as the alert");
    expect_logged(logged, "A command failed: The check poll failed", "Prompt: the poll's exception was not logged once");

    // A rejected Properties draft shows its reason in the same alert, and an edit that applies outdates it.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(studio.selection.primary() == "cube-1", "Prompt: the click did not select cube-1 again");
    // The pane builds the form for the new selection in the frame after the click.
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x != nullptr, "Prompt: the Properties pane has no Location X field");
    press_enter(*location_x, "abc");
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "Enter a finite number."), "Prompt: the rejected draft did not show its reason");
    location_x = field(studio, "inspector-location-x");
    press_enter(*location_x, "0.5");
    draw(studio);
    draw(studio);
    check(transform_of(studio, "cube-1").translation.x == 0.5 && studio.alert.empty() &&
        workbench.bounds(status_control_id("studio.alert")).width == 0,
        "Prompt: an applied commit did not dismiss the alert");
}

// The ID of an editor view's tab in the group that holds it, or empty.
std::string editor_tab(const Studio& studio, std::string_view view) {
    const auto group = studio.controller.editors().location(std::string(view));
    return group ? view_mount_control_id("workbench.editors." + std::to_string(*group),
        view_header_id(ViewHeaderAction::View, view)) : std::string();
}

// A secondary-button click through the workbench, which asks a tab for its context menu.
void context_click(Studio& studio, const Rect& bounds) {
    Input pointer{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
    pointer.context_click = true;
    studio.workbench.input(pointer, &studio.layout);
    draw(studio);
}

// Chooses a row of the open Quick Pick with the pointer.
void choose(Studio& studio, const char* id) {
    const auto row = studio.workbench.quick_pick_bounds(id);
    check(row.height > 0, "The open Quick Pick does not show a row it should");
    const auto at = centre_of(row);
    const float x = static_cast<float>(at[0]), y = static_cast<float>(at[1]);
    studio.workbench.input_quick_pick({{x, y, 0, true}});
    studio.workbench.input_quick_pick({{x, y, 0, false, true}});
    draw(studio);
}

// The frame's pixels where a view shows its whole texture.
std::vector<std::uint8_t> shown_pixels(Studio& studio, const ViewportView& view) {
    const auto origin = composited(view, {0, 0});
    return studio.gpu.read_pixels(studio.gpu.frame().texture, origin[0], origin[1], view.texture_width(),
        view.texture_height());
}

// Whether a view's texture shows an object where a world point projects, and the frame shows that texel.
bool shows_object_at(Studio& studio, ViewportView& view, const Vec3& point) {
    const auto texel = project(view, point);
    if (!inside(view, texel)) return false;
    const auto pixel = read(studio, view.texture(), texel);
    return shows_object(studio, pixel) && near(frame_pixel(studio, composited(view, texel)), pixel, 2);
}

// 13. Editor tab. The viewport is the editor area's Viewport tab. Its tab menu stays over the frame, and Split Right
// copies the view into a group of its own, with its own camera over the same document. Keys act on the focused view,
// and closing the copy gives the first view the whole editor area again.
void check_editor_tab(Studio& studio, GLFWwindow* window) {
    auto& workbench = studio.workbench;
    const auto& controller = studio.controller;
    draw(studio);
    auto* first = studio.viewport.view();
    const auto cube = transform_of(studio, "cube-1").translation;
    const auto tab = workbench.bounds(editor_tab(studio, viewport_view));
    auto* tab_element = workbench_document().GetElementById(editor_tab(studio, viewport_view));
    check(tab.width > 0 && tab.height > 0 && tab_element &&
        tab_element->GetInnerRML().find("Viewport") != std::string::npos,
        "Editor tab: the editor area shows no Viewport tab");
    check(first->element()->GetAbsoluteTop() >= tab.y + tab.height - .5f &&
        first->texture_width() == std::lround(studio.view_bounds.width),
        "Editor tab: the view is not the whole editor area below its tab");

    // The tab menu survives a frame without the palette over it, and its Split Right copies the view.
    context_click(studio, tab);
    check(controller.editor_menu_open() && workbench.quick_pick_bounds("split-right").height > 0,
        "Editor tab: the tab's context menu did not open with Split Right");
    draw(studio);
    check(controller.editor_menu_open() && workbench.quick_pick_bounds("split-right").height > 0 &&
        workbench.quick_pick_bounds(add_object_operator).height == 0,
        "Editor tab: the tab menu did not survive a frame, or the palette was placed over it");
    expect_settles(studio, "Editor tab: the studio did not idle with the tab menu open");
    choose(studio, "split-right");
    draw(studio);
    const auto views = studio.viewport.views();
    check(!controller.editor_menu_open() && !workbench.quick_pick_open() && views.size() == 2 &&
        views.front() == first && controller.editors().active_groups().size() == 2,
        "Editor tab: Split Right did not copy the viewport into a second group");
    auto& copy = *views.back();
    const auto left = workbench.bounds(editor_tab(studio, viewport_view));
    const auto right = workbench.bounds(editor_tab(studio, "viewport.2"));
    check(left.width > 0 && right.width > 0 && right.x >= left.x + left.width && std::abs(right.y - left.y) < 1 &&
        composited(copy, {0, 0})[0] >= composited(*first, {0, 0})[0] + first->texture_width(),
        "Editor tab: the two tabs and their views are not side by side");
    check(shows_object_at(studio, *first, cube) && shows_object_at(studio, copy, cube),
        "Editor tab: the two views do not both show the cube");
    expect_settles(studio, "Editor tab: the studio did not idle with two split views");

    // A drag in the right view orbits its camera alone and leaves the left view's pixels unchanged.
    const auto camera = first->camera();
    const auto left_pixels = shown_pixels(studio, *first), right_pixels = shown_pixels(studio, copy);
    const auto from = composited(copy, {copy.texture_width() / 2, copy.texture_height() / 2});
    Rml::Dictionary parameters;
    parameters["mouse_x"] = from[0];
    parameters["mouse_y"] = from[1];
    copy.element()->DispatchEvent("dragstart", parameters);
    parameters["mouse_x"] = from[0] + 60;
    copy.element()->DispatchEvent("drag", parameters);
    copy.element()->DispatchEvent("dragend", parameters);
    draw(studio);
    check(first->camera() == camera && copy.camera() != camera && shown_pixels(studio, *first) == left_pixels &&
        shown_pixels(studio, copy) != right_pixels,
        "Editor tab: a drag in the right view changed the left view, or did not orbit the right one");

    // Split Right focused the copy's surface, so the window's keys reach it alone. An armed box disarms when its view
    // loses focus.
    const auto key = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, key);
    const auto press = [&](int code) {
        key(window, code, 0, GLFW_PRESS, 0);
        key(window, code, 0, GLFW_RELEASE, 0);
    };
    check(key && studio.content->GetFocusElement() == copy.element(), "Editor tab: Split Right did not focus the copy");
    const auto turned = copy.camera();
    press(GLFW_KEY_LEFT);
    press(GLFW_KEY_B);
    check(first->camera() == camera && copy.camera() != turned && copy.element()->IsClassSet("box-select") &&
        !first->element()->IsClassSet("box-select"), "Editor tab: a key acted on the view without focus");
    press(GLFW_KEY_ESCAPE);
    check(!copy.element()->IsClassSet("box-select"), "Editor tab: Escape did not disarm the focused view");
    press(GLFW_KEY_B);
    draw(studio);

    // A click on the left tab selects it and focuses its view's surface, which disarms the copy's box, and an arrow
    // key then orbits the left view.
    click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    draw(studio);
    check(controller.editors().active() == viewport_view && studio.content->GetFocusElement() == first->element() &&
        !copy.element()->IsClassSet("box-select"),
        "Editor tab: a click on the Viewport tab did not select it and focus its view, or left the copy armed");
    press(GLFW_KEY_RIGHT);
    check(first->camera() != camera, "Editor tab: an arrow key after the tab click did not orbit the left view");
    first->camera() = camera;
    draw(studio);

    // A frame that does not present the editors closes the tab menu that the controller holds.
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    check(controller.editor_menu_open(), "Editor tab: the tab menu did not open again");
    studio.present_editors = false;
    draw(studio);
    draw(studio);
    studio.present_editors = true;
    check(!controller.editor_menu_open() && !workbench.quick_pick_open() && !first->shown() && !copy.shown(),
        "Editor tab: frames without the editors kept the tab menu or showed a view");
    draw(studio);
    check(first->shown() && copy.shown(), "Editor tab: the views did not show again with the editors");

    // Closing the copy from its tab menu destroys it, and the first view fills the editor area again.
    context_click(studio, workbench.bounds(editor_tab(studio, "viewport.2")));
    choose(studio, "close");
    draw(studio);
    check(studio.viewport.views() == std::vector<ViewportView*>{first} &&
        controller.editors().active_groups().size() == 1 && editor_tab(studio, "viewport.2").empty() &&
        first->texture_width() == std::lround(studio.view_bounds.width) && shows_object_at(studio, *first, cube),
        "Editor tab: closing the copy did not restore one view at full width");
    expect_settles(studio, "Editor tab: the studio did not idle after the tab menu closed the copy");

    // Closing the last Viewport tab empties the editor area, and Viewport in the View menu opens it again.
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    choose(studio, "close");
    draw(studio);
    check(editor_tab(studio, viewport_view).empty() && !first->shown() && studio.viewport.views().size() == 1,
        "Editor tab: closing the Viewport tab did not empty the editor area");
    click(studio, workbench.bounds(menu_bar_title("view")));
    choose(studio, "studio.viewport");
    draw(studio);
    check(!editor_tab(studio, viewport_view).empty() && first->shown() &&
        studio.content->GetFocusElement() == first->element() && shows_object_at(studio, *first, cube),
        "Editor tab: Viewport in the View menu did not bring the viewport back, focused and drawn");

    // The editor tabs are part of what a frame shows, so a tab closed between frames asks for the frame that shows the
    // editor area without it.
    expect_settles(studio, "Editor tab: the studio did not idle with the viewport back");
    check(studio.controller.close_editor(viewport_view) && studio.frame_needed(),
        "Editor tab: closing the Viewport tab between frames did not ask for a frame");
    draw(studio);
    check(!first->shown(), "Editor tab: the frame after the tab closed still shows the viewport");
    check(studio.actions.invoke("studio.viewport"), "Editor tab: Viewport did not run");
    expect_settles(studio, "Editor tab: the studio did not idle after the viewport came back");
    check(first->shown(), "Editor tab: Viewport did not bring the closed tab back");
}

// 14. Failures. An exception from an operator or a document listener never reaches the frame loop or RmlUi's and
// GLFW's callbacks: the toolbar, the shortcuts, the status bar's last-operator item, the Properties pane, the
// Outliner's Add Cube, a Ctrl+drag and Split Right show it as the alert, which says when the change was made and the
// undo history cleared, and the exception's message goes to the log as an error. The alert shows a reason's $( as text.
void with_unmounted_content(Studio& studio, const std::function<void()>& run) {
    auto* panes = studio.context.content;
    auto outside = panes->GetOwnerDocument()->CreateElement("div");
    struct Restore {
        Rml::Element*& target;
        Rml::Element* previous;
        ~Restore() { target = previous; }
    } restore{studio.context.content, panes};
    studio.context.content = outside.get();
    run();
}

void check_failures(Studio& studio, std::vector<std::string>& logged) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const std::string made = " The change was made, and the undo history was cleared.";
    const std::string listener = "The check listener failed";
    const std::string failed = "A command failed: " + listener;
    const auto rejecting = [&] {
        return document.subscribe([](const DocumentChange&) { throw std::runtime_error("The check listener failed"); });
    };
    studio.alert.clear();
    draw(studio);

    // The toolbar's Add Cube.
    const auto before = document.objects().size();
    auto token = rejecting();
    click(studio, workbench.bounds(add_object_operator));
    document.unsubscribe(token);
    draw(studio);
    check(document.objects().size() == before + 1 && !undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw after the toolbar's Add Cube did not show as the alert");
    expect_logged(logged, failed, "Failures: the toolbar's exception was not logged");

    // Ctrl+Z.
    check(actions.invoke(add_object_operator) && undo.can_undo(), "Failures: Add Cube did not run");
    token = rejecting();
    const bool handled = studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, GLFW_MOD_CONTROL);
    document.unsubscribe(token);
    draw(studio);
    check(handled && !undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during Ctrl+Z did not show as the alert");
    expect_logged(logged, failed, "Failures: the exception of Ctrl+Z was not logged");

    // The status bar's last-operator item.
    check(actions.invoke(add_object_operator) && undo.can_undo(), "Failures: Add Cube did not run again");
    draw(studio);
    token = rejecting();
    click(studio, workbench.bounds(status_control_id("studio.last-operator")));
    document.unsubscribe(token);
    draw(studio);
    check(!undo.can_undo() && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during the status bar's undo did not show as the alert");
    expect_logged(logged, failed, "Failures: the status bar's exception was not logged");

    // The Properties pane catches what is not a std::exception too.
    const auto object = document.objects().front();
    studio.selection.select(object);
    draw(studio);
    auto* location = field(studio, "inspector-location-z");
    check(location != nullptr, "Failures: the Properties pane has no Location Z field");
    token = document.subscribe([](const DocumentChange&) { throw 7; });
    press_enter(*location, "0.25");
    document.unsubscribe(token);
    draw(studio);
    draw(studio);
    check(transform_of(studio, object).translation.z == .25 && shows_alert(studio, "The command failed." + made),
        "Failures: a listener that threw during a Properties commit did not show as the alert");
    expect_logged(logged, "A command failed: An exception that is not a std::exception",
        "Failures: the Properties pane's exception was not logged");

    // Two failed commits before a frame both reach the log, and the alert shows each in turn.
    int failures = 0;
    token = document.subscribe([&failures](const DocumentChange&) {
        throw std::runtime_error(++failures == 1 ? "The first commit failed" : "The second commit failed");
    });
    auto* location_x = field(studio, "inspector-location-x");
    location = field(studio, "inspector-location-y");
    check(location_x && location, "Failures: the Properties pane has no Location X or Y field");
    press_enter(*location_x, "1.5");
    press_enter(*location, "1.75");
    document.unsubscribe(token);
    // Each frame takes one refusal after placing the status bar, which shows it in the frame after.
    const auto shown_alert = [&] {
        auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
        return item ? shown_text(*item) : std::string();
    };
    draw(studio);
    check(failures == 2 && studio.alert == "The first commit failed." + made && studio.frame_needed(),
        "Failures: the first of two failed commits was not taken, or did not ask for a frame");
    draw(studio);
    check(shown_alert().find("The first commit failed.") != std::string::npos &&
        studio.alert == "The second commit failed." + made && studio.frame_needed(),
        "Failures: the first of two failed commits did not show as the alert, or the second did not follow");
    draw(studio);
    check(shows_alert(studio, "The second commit failed." + made) &&
        shown_alert().find("The second commit failed.") != std::string::npos && !studio.frame_needed(),
        "Failures: the second of two failed commits did not show as the alert");
    expect_idle(studio, "Failures: the studio did not idle once the alerts settled");
    expect_logged(logged, std::vector<std::string>{"A command failed: The first commit failed",
        "A command failed: The second commit failed"}, "Failures: the two failed commits were not both logged");

    // A Ctrl+drag commits inside RmlUi's event dispatch. The failed commit ends the drag, which alerts once.
    auto* view = studio.viewport.view();
    const auto start = transform_of(studio, object).translation;
    const auto at = project(*view, start);
    check(inside(*view, at), "Failures: the selected object is not in the view");
    token = rejecting();
    try {
        ctrl_drag(*view->element(), composited(*view, at), 90);
    } catch (const std::exception&) {
        document.unsubscribe(token);
        check(false, "Failures: a listener's exception left the viewport's event dispatch");
    }
    document.unsubscribe(token);
    // The frame after the drag takes the refusal after placing the status bar, so it asks for the frame that shows it.
    draw(studio);
    check(studio.frame_needed(), "Failures: the alert of a Ctrl+drag did not ask for the frame that shows it");
    draw(studio);
    check(transform_of(studio, object).translation != start && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw during a Ctrl+drag did not show as the alert");
    expect_logged(logged, failed, "Failures: the Ctrl+drag's exception was not logged");
    check(std::find(logged.begin(), logged.end(), failed) == logged.end(),
        "Failures: the ended Ctrl+drag failed again on a later move");
    expect_settles(studio, "Failures: the studio did not idle with the Ctrl+drag's alert");

    // The Outliner's Add Cube, which its empty state offers.
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Failures: deleting every object did not empty the document");
    draw(studio);
    token = rejecting();
    click(studio, workbench.bounds(collection_empty_action_id(outliner_view, outliner_view)));
    document.unsubscribe(token);
    draw(studio);
    check(document.objects().size() == 1 && shows_alert(studio, listener + "." + made),
        "Failures: a listener that threw after the Outliner's Add Cube did not show as the alert");
    expect_logged(logged, failed, "Failures: the Outliner's exception was not logged");

    // A Split Right whose copy cannot mount is refused, with the alert and the log.
    auto* panes = studio.context.content;
    bool threw = false, restored = false;
    try {
        with_unmounted_content(studio, [&] {
            context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
            choose(studio, "check-missing-row");
        });
    } catch (const std::runtime_error& error) {
        threw = std::string_view(error.what()) == "The open Quick Pick does not show a row it should";
        restored = studio.context.content == panes;
    }
    studio.context.content = panes;
    check(threw && restored, "Failed split: an exception left the content parent pointing at a destroyed substitute");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    with_unmounted_content(studio, [&] {
        context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
        choose(studio, "split-right");
    });
    draw(studio);
    check(studio.viewport.views().size() == 1 && studio.controller.editors().active_groups().size() == 1 &&
        shows_alert(studio, "The view could not be copied."), "Failures: a failed Split Right did not show the alert");
    expect_logged(logged, "A command failed: The viewport view cannot mount under its parent: viewport.2",
        "Failures: the failed Split Right was not logged");

    // A reason's $( shows as text, after the one warning icon.
    studio.operators.add({"check.refuse", "Refuse in the Check", "Check", "", "", {{"palette", 9, 0}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
            throw std::runtime_error("The name $(add) is taken");
        });
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Failures: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Refuse in the Check"});
    draw(studio);
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    studio.operators.remove("check.refuse");
    draw(studio);
    expect_logged(logged, "A command failed: The name $(add) is taken",
        "Failures: the refusing operator was not logged");
    auto* item = workbench_document().GetElementById(status_control_id("studio.alert"));
    Rml::ElementList icons;
    if (item) item->GetElementsByClassName(icons, "icon");
    // The escaped form shows "$(add)" after "name ", where an icon or a stray backslash would differ.
    check(shows_alert(studio, "The name $(add) is taken.") && item && icons.size() == 1 &&
        shown_text(*item).find("The name $(add) is taken.") != std::string::npos,
        "Failures: the alert did not show the reason's $( as text after the one warning icon");
    studio.alert.clear();
    draw(studio);
    expect_settles(studio, "Failures: the studio did not idle after the alert was dismissed");
}

// Whether the loop would wait at most until the next caret blink, which RmlUi toggles every 0.7 s.
bool waits_for_blink(const Studio& studio) {
    const auto timeout = studio.idle_timeout();
    return !studio.frame_needed() && 0 < timeout && timeout <= .7;
}

// Draws a frame that publishes context keys and so asks for a second frame, which asks for none.
void settles_in_two_frames(Studio& studio, const char* failure) {
    const auto keys = studio.keys.revision();
    draw(studio);
    check(studio.frame_needed() && studio.keys.revision() != keys, failure);
    draw(studio);
    check(!studio.frame_needed(), failure);
}

// The window callback that GLFW holds.
template <class Callback>
Callback installed(GLFWwindow* window, Callback (*set)(GLFWwindow*, Callback)) {
    const auto callback = set(window, nullptr);
    set(window, callback);
    return callback;
}

// 0. Idle. Frames without input leave nothing to draw, so the loop waits for input alone. An edit, a job completion
// and a window event each ask for one frame, which leaves nothing to draw again, and a focused text field makes the
// loop wait only until its caret blinks.
void check_module_ticks(Studio& studio) {
    struct TickModule final : Module {
        Studio& studio;
        int ticks = 0;
        std::function<void()> during_tick;

        explicit TickModule(Studio& studio) : studio(studio) {}
        ~TickModule() override { studio.detach(*this); }
        std::string_view id() const override { return "check-tick"; }
        void attach(ModuleContext&) override {}
        void detach(ModuleContext&) override {}
        bool tick(ModuleContext&) override {
            ++ticks;
            if (during_tick) during_tick();
            return false;
        }
    } first(studio), second(studio);
    studio.attach(first);
    studio.attach(second);
    first.during_tick = [&] { studio.detach(second); };
    draw(studio);
    check(second.ticks == 0, "Module ticks: a detached module was ticked later in the same frame");
    studio.attach(second);
    first.during_tick = [&] {
        studio.detach(second);
        studio.attach(second);
    };
    draw(studio);
    check(second.ticks == 0, "Module ticks: a new registration was ticked through an old snapshot");
    first.during_tick = {};
    draw_once(studio);
    check(second.ticks == 1, "Module ticks: the new registration did not tick in the next frame");
}

void check_idle(Studio& studio, GLFWwindow* window) {
    check_module_ticks(studio);
    auto& actions = studio.actions;
    // The loop's wait: a needed frame and a delay of 0 draw at once, a positive delay is the wait, and a NaN or
    // negative delay draws at once only once in a row and then waits for input alone.
    const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
    check(loop_wait(true, inf, false) == 0 && loop_wait(true, .5, true) == 0, "Loop wait: a needed frame waited");
    check(loop_wait(false, 0, false) == 0 && loop_wait(false, 0, true) == 0, "Loop wait: a delay of 0 waited");
    check(loop_wait(false, 1e-9, false) == 1e-9 && loop_wait(false, .7, true) == .7,
        "Loop wait: a positive delay was not the wait");
    check(std::isinf(loop_wait(false, inf, false)), "Loop wait: an infinite delay did not wait for input alone");
    check(loop_wait(false, nan, false) == 0 && std::isinf(loop_wait(false, nan, true)),
        "Loop wait: a NaN delay did not draw once and then wait for input alone");
    check(loop_wait(false, -1, false) == 0 && std::isinf(loop_wait(false, -1, true)),
        "Loop wait: a negative delay did not draw once and then wait for input alone");
    for (int frames = 0; frames < 3; ++frames) draw(studio);
    check(idles(studio), "Idle: three frames without input left a frame to draw or an update to wait for");
    check(studio.next_step(true, false).step == LoopStep::Wait && studio.next_step(false, true).step == LoopStep::Wait,
        "Loop: an idle studio or an empty size did not wait for events");
    const auto retry = studio.next_step(false, false);
    check(retry.step == LoopStep::WaitTimeout && retry.timeout > 0 && retry.timeout < 1,
        "Loop: a frame the surface could not take was not retried shortly");

    check(actions.invoke(add_object_operator), "Edit wakes: Add Cube did not run");
    check(studio.frame_needed() && studio.idle_timeout() == 0 && studio.next_step(true, false).step == LoopStep::Poll,
        "Edit wakes: the edit did not ask for a frame");
    draw(studio);
    check(idles(studio), "Edit wakes: the frame after the edit left another frame to draw");

    // The object-type registry decides what the Outliner lists, so a module that registers or removes a type between
    // frames asks for the frame that shows it.
    studio.types.add("check-hidden", {"Check", false});
    check(studio.frame_needed(), "Type wakes: a registered type did not ask for a frame");
    draw(studio);
    check(idles(studio), "Type wakes: the frame after the registration left another frame to draw");
    check(studio.types.remove("check-hidden") && studio.frame_needed(),
        "Type wakes: a removed type did not ask for a frame");
    draw(studio);
    check(idles(studio), "Type wakes: the frame after the removal left another frame to draw");

    const auto background = studio.workbench.theme_color("editor.background");
    check(background.has_value(), "Theme wakes: the theme has no editor background");
    studio.workbench.set_color_customizations({{"editor.background",
        ThemeColor{255 - background->r, 255 - background->g, 255 - background->b, 1}}});
    check(studio.frame_needed(), "Theme wakes: a stylesheet change left the studio asleep");
    draw(studio);
    check(shows(frame_pixel(studio, composited(studio, {2, 2})), theme_color(studio, "editor.background")),
        "Theme wakes: the viewport did not follow the new editor background");
    expect_settles(studio, "Theme wakes: the customized frame did not settle");
    studio.workbench.set_color_customizations({});
    check(studio.frame_needed(), "Theme wakes: removing a customization left the studio asleep");
    draw(studio);
    expect_settles(studio, "Theme wakes: the restored frame did not settle");

    bool completed = false;
    auto job = studio.jobs.submit<int>([](JobProgress&) { return 7; },
        [&completed](JobResult<int> result) { completed = result.value == 7; });
    job.wait();
    check(studio.frame_needed() && !completed, "Job wakes: a ready completion did not ask for a frame, or ran early");
    draw(studio);
    check(completed && idles(studio), "Job wakes: the next frame did not drain the completion and settle");

    // The studio's window callbacks ask for a frame and post an empty event, so a loop that waits for events returns
    // at once. The wait is bounded, and the event queue is empty before the callback runs.
    const auto refresh = installed(window, glfwSetWindowRefreshCallback);
    const auto size = installed(window, glfwSetWindowSizeCallback);
    const auto framebuffer = installed(window, glfwSetFramebufferSizeCallback);
    const auto scale = installed(window, glfwSetWindowContentScaleCallback);
    const auto focus = installed(window, glfwSetWindowFocusCallback);
    const auto close = installed(window, glfwSetWindowCloseCallback);
    check(refresh && size && framebuffer && scale && focus && close,
        "Window events: the studio installed no window callbacks");
    glfwPollEvents();
    draw(studio);
    check(idles(studio), "Window events: the frame after the polled events left another frame to draw");
    refresh(window);
    const auto waited = std::chrono::steady_clock::now();
    glfwWaitEventsTimeout(5);
    check(std::chrono::steady_clock::now() - waited < std::chrono::seconds(2),
        "Window events: a refresh did not wake a loop that waits for events");
    const auto wakes = [&](const char* failure, const std::function<void()>& event) {
        event();
        check(studio.frame_needed(), failure);
        draw(studio);
        check(idles(studio), failure);
    };
    wakes("Window events: a refresh did not ask for one frame", [&] { refresh(window); });
    wakes("Window events: a resize did not ask for one frame", [&] { size(window, check_width, check_height); });
    wakes("Window events: a framebuffer resize did not ask for one frame",
        [&] { framebuffer(window, check_width, check_height); });
    wakes("Window events: a content scale change did not ask for one frame", [&] { scale(window, 1, 1); });
    wakes("Window events: a focus change did not ask for one frame", [&] { focus(window, GLFW_TRUE); });
    // A close request wakes the loop, which then closes instead of waiting. GLFW sets the flag before the callback.
    close(window);
    glfwSetWindowShouldClose(window, GLFW_TRUE);
    check(studio.frame_needed() && studio.next_step(true, false).step == LoopStep::Close &&
        studio.next_step(false, true).step == LoopStep::Close, "Window events: a close request did not end the loop");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    glfwPollEvents();
    draw(studio);
    check(idles(studio), "Window events: the frames after the window events did not idle");

    // A focused Properties field and the open Command Palette blink their carets.
    studio.selection.select("cube-1");
    draw(studio);
    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Caret: the name field did not take focus");
    draw(studio);
    check(waits_for_blink(studio), "Caret: a focused Properties field did not wait for its caret blink");
    const auto blink = studio.next_step(true, false);
    check(blink.step == LoopStep::WaitTimeout && blink.timeout == studio.idle_timeout(),
        "Caret: the loop does not wait for the caret's blink");
    name->Blur();
    draw(studio);
    check(idles(studio), "Caret: leaving the field left an update to wait for");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT), "Caret: no Command Palette");
    // The frame that shows the palette publishes the context keys of an open Quick Pick before the studio records what
    // it shows, so it needs no second frame.
    draw(studio);
    check(waits_for_blink(studio), "Caret: the Command Palette's field did not wait for its caret blink");
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    // The frame that takes the dismissed palette's result closes it after its placements, so it asks for one more.
    draw(studio);
    check(!studio.workbench.quick_pick_open() && studio.frame_needed(),
        "Caret: closing the palette did not ask for the frame that shows the workbench without it");
    draw(studio);
    check(idles(studio), "Caret: the closed palette left an update to wait for");

    // The document is empty again for the steps that follow.
    check(actions.invoke("edit.undo") && studio.document.objects().empty(), "Idle: undo did not remove cube-1");
    // The undo empties the selection, and the frame's tick publishes the new selection count after the frame recorded
    // what it shows, so it asks for one more frame.
    settles_in_two_frames(studio, "Idle: the frame after the undo did not ask for one more frame");
    check(idles(studio), "Idle: the frames after the undo left another frame to draw");
}

// Toolbar keys. A title bar control whose enablement reads a context key that present() sets follows the key, so the
// loop never idles on the control's state from before present() synced the keys.
void check_toolbar_keys(Studio& studio) {
    auto& actions = studio.actions;
    constexpr auto toggle = "studio.toggle-secondary-side-bar";
    const auto described = actions.describe(toggle);
    check(described.has_value(), "Toolbar keys: the secondary side bar toggle is not registered");
    const auto definition = described->definition;
    const auto invoke = [&studio] {
        studio.layout.set_collapsed(ViewArea::SecondarySideBar, !studio.layout.collapsed(ViewArea::SecondarySideBar));
    };
    const auto disabled = [&] {
        auto* button = workbench_document().GetElementById(title_bar_control(toggle));
        check(button != nullptr, "Toolbar keys: the title bar has no secondary side bar toggle");
        return button->HasAttribute("disabled");
    };
    auto keyed = definition;
    keyed.enablement = std::string(ctx_sidebar_visible);
    check(actions.remove(toggle), "Toolbar keys: the toggle was not removed");
    actions.add(keyed, invoke);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the keyed toggle");
    check(!disabled(), "Toolbar keys: the toggle is disabled while the primary side bar shows");
    studio.layout.set_collapsed(ViewArea::PrimarySideBar, true);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the primary side bar hidden");
    check(disabled(), "Toolbar keys: the studio idled with the toggle enabled after present() hid the side bar");
    studio.layout.set_collapsed(ViewArea::PrimarySideBar, false);
    expect_settles(studio, "Toolbar keys: the studio did not idle with the primary side bar shown again");
    check(!disabled(), "Toolbar keys: the studio idled with the toggle disabled after present() showed the side bar");
    check(actions.remove(toggle), "Toolbar keys: the keyed toggle was not removed");
    actions.add(definition, invoke, [&studio] {
        ActionStatus status;
        status.checked = !studio.layout.collapsed(ViewArea::SecondarySideBar);
        return status;
    });
    expect_settles(studio, "Toolbar keys: the studio did not idle with the toggle restored");
}

// Detach. A refusal of the Outliner that no frame has taken yet goes with the detached inspector. Three rejected
// Properties drafts come first: the frames before the Outliner's Add Cube and the frame that runs it each take one of
// them, so the Add Cube's refusal is still queued when the inspector detaches.
void check_detached_refusals(Studio& studio) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    check(actions.invoke(add_object_operator) && !document.objects().empty(), "Detach: Add Cube did not run");
    studio.selection.select(document.objects().front());
    draw(studio);
    for (int draft = 0; draft < 3; ++draft) {
        auto* location = field(studio, "inspector-location-x");
        check(location != nullptr, "Detach: the Properties pane has no Location X field");
        press_enter(*location, "abc");
    }
    check(actions.invoke(select_all_action) && actions.invoke(delete_object_operator) && document.objects().empty(),
        "Detach: deleting every object did not empty the document");
    const auto token = document.subscribe([](const DocumentChange&) { throw std::runtime_error("Queued"); });
    draw_once(studio);
    const auto add = workbench.bounds(collection_empty_action_id(outliner_view, outliner_view));
    Input pointer{add.x + add.width / 2, add.y + add.height / 2};
    pointer.down = true;
    workbench.input(pointer, &studio.layout);
    draw_once(studio);
    pointer.down = false;
    pointer.up = true;
    workbench.input(pointer, &studio.layout);
    draw_once(studio);
    document.unsubscribe(token);
    check(add.width > 0 && document.objects().size() == 1 && studio.alert == "Enter a finite number.",
        "Detach: the Outliner's Add Cube did not run after the rejected drafts");
    studio.detach(studio.inspector);
    studio.attach(studio.inspector);
    check(!studio.inspector.take_refusal(), "Detach: the attached inspector gave a refusal queued before the detach");
    studio.alert.clear();
    expect_settles(studio, "Detach: the studio did not idle after the inspector came back");
}

// The text of the command center's search part, after its search icon.
std::string caption_text() {
    auto* search = workbench_document().GetElementById(command_center_control(CommandCenterAction::QuickOpen));
    check(search != nullptr, "Files: the command center has no search part");
    return shown_text(*search);
}

constexpr auto unsaved_marker = "● ";

// Whether the document title, the command center's caption and the window title all read the title. Without the
// unsaved marker in the title, the caption has none either.
bool shows_title(Studio& studio, GLFWwindow* window, const std::string& title) {
    const auto caption = caption_text();
    const char* shown = glfwGetWindowTitle(window);
    const bool marked = title.rfind(unsaved_marker, 0) == 0;
    return studio.document_title() == title && caption.size() >= title.size() &&
        caption.compare(caption.size() - title.size(), title.size(), title) == 0 &&
        (marked || caption.find(unsaved_marker) == std::string::npos) && shown && title == shown;
}

// Holds the job system's only worker until it is released, so a file job queued behind it still runs when the check
// looks. It is released when it goes at the latest, so the studio's JobSystem can join its worker.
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

// Waits for the running file job's work, then draws the frame whose drain runs its completion. A completion may start
// the next file job, as a save before an Open does.
void finish_file_job(Studio& studio, const char* failure) {
    check(studio.file_operation != FileOperation::None, failure);
    const auto job = studio.file_job.id();
    studio.file_job.wait();
    check(studio.frame_needed(), failure);
    draw(studio);
    check(studio.file_operation == FileOperation::None || studio.file_job.id() != job, failure);
}

bool file_actions_disabled(const Studio& studio) {
    for (const char* id : {new_action, open_action, save_action, save_as_action}) {
        const auto status = studio.actions.status(id);
        if (status.enabled || status.disabled_reason != "A file operation is in progress.") return false;
    }
    return true;
}

void write_file(const std::filesystem::path& file, std::string_view text) {
    std::ofstream stream(file, std::ios::binary);
    stream << text;
    check(bool(stream), "Files: a fixture file was not written");
}

// Changes the working directory, and changes it back when it goes.
struct WorkingDirectory {
    std::filesystem::path previous = std::filesystem::current_path();
    explicit WorkingDirectory(const std::filesystem::path& directory) { std::filesystem::current_path(directory); }
    ~WorkingDirectory() {
        std::error_code ignored;
        std::filesystem::current_path(previous, ignored);
    }
};

// A new directory under the system's temporary directory. When it goes, it waits for the studio's running file job,
// so no job writes into it afterwards, and then removes it with everything in it.
class TemporaryDirectory {
    Studio& studio_;

public:
    std::filesystem::path path;

    explicit TemporaryDirectory(Studio& studio, std::function<std::filesystem::path()> candidate = {}) : studio_(studio) {
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            path = candidate ? candidate() : std::filesystem::temp_directory_path() /
                ("rvis-studio-check-" + std::to_string(stamp) + "-" + std::to_string(std::random_device()()));
            if (std::filesystem::create_directory(path)) return;
        }
        throw std::runtime_error("Could not claim a temporary directory");
    }
    ~TemporaryDirectory() {
        if (studio_.file_operation != FileOperation::None) studio_.file_job.wait();
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
};

void check_temporary_directory(Studio& studio) {
    TemporaryDirectory parent(studio);
    const auto occupied = parent.path / "occupied", available = parent.path / "available";
    std::filesystem::create_directory(occupied);
    const auto sentinel = occupied / "sentinel";
    write_file(sentinel, "keep");
    unsigned candidates = 0;
    {
        TemporaryDirectory directory(studio, [&] { return candidates++ == 0 ? occupied : available; });
        check(std::filesystem::exists(sentinel) && directory.path == available && candidates == 2,
            "Temporary directory: an occupied candidate was erased instead of retried");
    }
    std::ifstream stream(sentinel);
    std::string text;
    stream >> text;
    check(text == "keep" && !std::filesystem::exists(available),
        "Temporary directory: teardown removed an unowned directory or left the owned one");
}

// Opens a question with a shortcut, and draws the frame that shows its rows.
void ask_with(Studio& studio, int key, int mods, const char* failure) {
    check(studio.shortcut(key, GLFW_PRESS, mods) && studio.prompt.active() && studio.workbench.quick_pick_open(),
        failure);
    draw(studio);
}

// Replaces the open question's query with a text, as Ctrl+A and typing do, and draws the frame that shows its rows.
void replace_query(Studio& studio, const char32_t* text) {
    QuickPickInput select;
    select.pointer.ctrl = true;
    select.keys = {QuickPickKey::A};
    studio.workbench.input_quick_pick(select);
    studio.workbench.input_quick_pick({{}, text});
    draw(studio);
}

// The same, then Enter in the frame after.
void retype(Studio& studio, const char32_t* text) {
    replace_query(studio, text);
    studio.workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
}

// The reason that disables the open question's accept row for its query, or empty while it is enabled.
std::string accept_refusal(Studio& studio) {
    const auto rows = studio.prompt.items(studio.workbench.quick_pick_query());
    check(rows.size() == 1 && rows[0].id == "accept", "Files: the path question has no accept row");
    return rows[0].enabled ? std::string() : std::string(rows[0].disabled_reason);
}

// Asks the window to close as GLFW does: it sets the flag, then calls the close callback.
void request_close(GLFWwindow* window) {
    const auto close = installed(window, glfwSetWindowCloseCallback);
    glfwSetWindowShouldClose(window, GLFW_TRUE);
    close(window);
}

bool has_temporary_file(const std::filesystem::path& directory) {
    for (const auto& entry : std::filesystem::directory_iterator(directory))
        if (entry.path().extension() == ".tmp") return true;
    return false;
}

// Turns a saved file into a folder of the same name, so the next save to it fails.
void block(const std::filesystem::path& file) {
    std::filesystem::remove(file);
    std::filesystem::create_directory(file);
}

// Exit. Exit and a request to close the window close an unmodified document at once. With unsaved changes they ask
// Save, Don't Save or Cancel, once while the question is open: Save closes after the save succeeded, a failed save
// keeps the window open, Don't Save closes, and Cancel or Escape keep it open. A request made while a file job runs
// waits for the job's completion.
void check_exit(Studio& studio, GLFWwindow* window, const std::filesystem::path& dir) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    const auto closing = [&] { return glfwWindowShouldClose(window) == GLFW_TRUE; };
    const auto keep_open = [&] { glfwSetWindowShouldClose(window, GLFW_FALSE); };
    check(!undo.modified() && !closing(), "Exit: the document has unsaved changes");
    request_close(window);
    check(closing() && !studio.prompt.active(), "Exit: closing an unmodified document asked or did not close");
    keep_open();
    check(actions.invoke("studio.exit") && closing() && !studio.prompt.active(),
        "Exit: Exit of an unmodified document asked or did not close");
    keep_open();
    draw(studio);

    check(actions.invoke(add_object_operator) && undo.modified(), "Exit: Add Cube did not run");
    request_close(window);
    check(!closing() && studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to draft?",
        "Exit: closing with unsaved changes did not ask about the named document");
    draw(studio);
    const auto session = workbench.quick_pick_session();
    request_close(window);
    draw(studio);
    check(!closing() && studio.prompt.active() && workbench.quick_pick_session() == session,
        "Exit: a second close request asked again or closed");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!closing() && !studio.prompt.active() && undo.modified(), "Exit: Escape closed or changed the document");
    request_close(window);
    draw(studio);
    choose(studio, "Cancel");
    check(!closing() && !studio.prompt.active() && undo.modified(), "Exit: Cancel closed");
    check(actions.invoke("studio.exit") && studio.prompt.active() && !closing(),
        "Exit: Exit with unsaved changes did not ask");
    draw(studio);
    choose(studio, "Don't Save");
    check(closing() && undo.modified(), "Exit: Don't Save did not close");
    keep_open();
    request_close(window);
    draw(studio);
    choose(studio, "Save");
    check(!closing() && studio.file_operation == FileOperation::Save, "Exit: Save closed before the save completed");
    finish_file_job(studio, "Exit: the save did not complete");
    check(closing() && !undo.modified(), "Exit: the completed save did not close");
    keep_open();
    draw(studio);

    // A failed save keeps the window open and says why.
    const auto doomed = dir / "doomed-exit.rvis-project";
    check(studio.save_as(doomed), "Exit: save_as() did not start");
    finish_file_job(studio, "Exit: the save to doomed-exit did not complete");
    block(doomed);
    check(actions.invoke(add_object_operator) && undo.modified(), "Exit: Add Cube did not run again");
    request_close(window);
    draw(studio);
    choose(studio, "Save");
    finish_file_job(studio, "Exit: the failing save did not complete");
    check(!closing() && undo.modified() && studio.alert.rfind("Could not save doomed-exit.rvis-project: ", 0) == 0,
        "Exit: a failed save closed or did not say why");

    // A close request while a save runs waits for its completion, which closes the saved document.
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(dir / "waiting"), "Exit: save_as() did not start the waiting save");
        request_close(window);
        check(!closing() && !studio.prompt.active() && studio.close_pending,
            "Exit: a close during a save did not wait");
        gate.release();
        finish_file_job(studio, "Exit: the waiting save did not complete");
    }
    check(closing() && !undo.modified() && !studio.close_pending,
        "Exit: the close that waited for the save did not close");
    keep_open();
    studio.alert.clear();
    draw(studio);

    // Exit commits a focused field's draft before it tests for unsaved changes, so a draft typed on a clean document
    // asks instead of being lost. A refused draft keeps the window open and says why.
    check(studio.document.contains("cube-1"), "Exit: cube-1 is missing");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus() && !undo.modified(), "Exit: Location X did not take focus");
    location->SetValue("9");
    check(actions.invoke("studio.exit") && !closing() && studio.prompt.active() &&
        transform_of(studio, "cube-1").translation.x == 9, "Exit: Exit did not commit the draft and ask");
    draw(studio);
    choose(studio, "Cancel");
    check(!closing() && undo.modified() && actions.invoke("edit.undo") && !undo.modified(),
        "Exit: Cancel closed, or the committed draft did not undo");
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Exit: Location X did not take focus again");
    location->SetValue("abc");
    check(actions.invoke("studio.exit") && !closing() && !studio.prompt.active() &&
        studio.alert == "Enter a finite number.", "Exit: a refused draft closed or did not say why");
    studio.alert.clear();
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Refused blur: Location X did not take focus");
    location->SetValue("abc");
    content_document(studio).Focus();
    request_close(window);
    check(!closing() && !studio.prompt.active() && studio.alert == "Enter a finite number.",
        "Refused blur: a close before drawing lost a queued validation refusal");
    studio.alert.clear();
    draw(studio);
}

void check_cancelled_jobs(Studio& studio, GLFWwindow* window, const std::filesystem::path& saved,
        const std::filesystem::path& directory) {
    const auto before = write_project(studio.document);
    const auto generation = studio.generation;
    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Cancelled jobs: the load did not start");
        request_close(window);
        studio.file_job.cancel();
        gate.release();
        finish_file_job(studio, "Cancelled jobs: the cancelled load did not complete");
    }
    check(!studio.close_pending && glfwWindowShouldClose(window) && studio.generation == generation &&
        write_project(studio.document) == before,
        "Cancelled jobs: the cancelled load stranded a deferred close or changed the document");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    draw(studio);
    check(studio.actions.invoke(add_object_operator), "Cancelled jobs: Add Cube did not run");
    const auto snapshot = write_project(studio.document);
    const auto target = directory / "cancelled-save.rvis-project";
    check(studio.save_as(target), "Cancelled jobs: Save As did not start");
    studio.file_job.wait();
    studio.file_job.cancel();
    request_close(window);
    finish_file_job(studio, "Cancelled jobs: the cancelled save did not complete");
    check(studio.path == target && !studio.undo.modified() && !studio.close_pending &&
        glfwWindowShouldClose(window) && write_project(load_project(target)) == snapshot,
        "Cancelled jobs: a committed cancelled save did not reconcile its path, saved state and close");
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    draw(studio);
    check(studio.open(saved), "Cancelled jobs: the subsequent load did not start");
    finish_file_job(studio, "Cancelled jobs: the subsequent load did not complete");
    check(!glfwWindowShouldClose(window) && !studio.close_pending,
        "Cancelled jobs: a later completion replayed the deferred close");
}

// Loads that land while the user works. A load applies when the undo state did not change while the file loaded, and
// nothing left over from before it then edits the new document. It is refused when the document changed meanwhile.
void check_loads(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& saved,
        const std::string& saved_text) {
    auto& workbench = studio.workbench;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const std::string refused = "Could not open Sz\xC3\xA8ne \xE9\x9B\xAA.rvis-project because the document changed "
        "while it was loading.";
    auto* view = studio.viewport.view();
    check(view && view->shown(), "Load: the viewport does not show");
    const auto load = [&](const char* failure) {
        check(studio.open(saved), failure);
        finish_file_job(studio, failure);
    };
    load("Load: the first load did not complete");
    draw(studio);

    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Stale load: the load before a clean replace did not start");
        studio.document.replace(Document{});
        const auto replaced = studio.generation;
        gate.release();
        finish_file_job(studio, "Stale load: the load after a clean replace did not complete");
        check(document.objects().empty() && studio.generation == replaced && shows_alert(studio, refused),
            "Stale load: a load overwrote a clean replacement");
    }
    load("Stale load: restoring the saved file did not complete");
    check(bool(operators.run(rename_object_operator,
        {{"object", std::string("cube-1")}, {"name", std::string("Changed")}})),
        "Stale load: the rename did not run");
    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Stale load: the load before undo did not start");
        check(studio.actions.invoke("edit.undo") && !undo.modified(),
            "Stale load: undo did not reach the saved state");
        const auto replaced = studio.generation;
        gate.release();
        finish_file_job(studio, "Stale load: the load after undo did not complete");
        check(studio.generation == replaced && undo.can_redo() && shows_alert(studio, refused),
            "Stale load: a load overwrote an undo to the saved state");
    }
    load("Stale load: restoring the saved file after undo did not complete");

    // The opened file reuses the IDs of the open document, so an Open clears the selection, and the Outliner's anchor
    // and collapse state start over: Properties shows no object, cube-1's row is expanded again, and a Shift+click
    // selects the clicked row alone.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    click(studio, workbench.bounds(collection_disclosure_id(outliner_view, "cube-1", outliner_view)));
    draw(studio);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} &&
        field(studio, "inspector-location-x") != nullptr && outliner_bounds(studio, "cube-2").height == 0,
        "Load: cube-1 is not selected in Properties with its row collapsed");
    load("Load: the load after a selection did not complete");
    draw(studio);
    check(studio.selection.empty() && workbench.collection_selection(outliner_view).empty() &&
        field(studio, "inspector-location-x") == nullptr,
        "Load: the selection or its Properties survived an Open of a file that reuses the IDs");
    check(outliner_bounds(studio, "cube-2").height > 0, "Load: the Outliner kept the collapse state after an Open");
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"},
        "Load: a Shift+click after an Open ranged from the anchor of the replaced document");
    studio.selection.select("cube-1");
    draw(studio);

    // A Ctrl+press that has not passed the click slop changed nothing, so the load applies and ends it: the drag that
    // follows neither moves the loaded cube-1 nor records a step.
    const auto at = composited(studio, project(*view, {}));
    Rml::Dictionary parameters;
    parameters["ctrl_key"] = 1;
    parameters["mouse_x"] = at[0];
    parameters["mouse_y"] = at[1];
    view->element()->DispatchEvent("dragstart", parameters);
    const auto generation = studio.generation;
    load("Load: the load during a Ctrl+press did not complete");
    check(studio.generation == generation + 1, "Load: the load during a Ctrl+press was refused");
    parameters["mouse_x"] = at[0] + 120;
    view->element()->DispatchEvent("drag", parameters);
    view->element()->DispatchEvent("dragend", parameters);
    check(transform_of(studio, "cube-1") == Transform{} && !undo.can_undo() && !undo.modified() &&
        studio.selection.empty(), "Load: the Ctrl+drag moved the loaded cube-1 after the load");
    studio.selection.select("cube-1");
    draw(studio);
    // A Ctrl+drag that moved cube-1 while the file loaded recorded a step, so the load is refused and the moved cube
    // stays.
    parameters["mouse_x"] = at[0];
    view->element()->DispatchEvent("dragstart", parameters);
    check(studio.open(saved), "Load: open() during a Ctrl+drag did not start");
    parameters["mouse_x"] = at[0] + 60;
    view->element()->DispatchEvent("drag", parameters);
    const auto moved = transform_of(studio, "cube-1");
    check(moved.translation.x > 0, "Load: the Ctrl+drag did not move cube-1");
    finish_file_job(studio, "Load: the load during a Ctrl+drag did not complete");
    view->element()->DispatchEvent("dragend", parameters);
    check(studio.generation == generation + 1 && transform_of(studio, "cube-1") == moved &&
        shows_alert(studio, refused),
        "Load: a load that a Ctrl+drag overtook replaced the document or did not say why");
    check(studio.actions.invoke("edit.undo") && transform_of(studio, "cube-1") == Transform{} && !undo.modified(),
        "Load: undo did not bring cube-1 back");
    draw(studio);

    // A group opened before the load started has not changed the undo state since, so the load applies and discards
    // the group.
    operators.begin_group("Check group");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("G")}})),
        "Load: the rename in the group did not run");
    load("Load: the load in the group did not complete");
    operators.end_group();
    check(name_of(studio, "cube-1") == "W\xC3\xBCrfel" && !undo.can_undo() && !undo.modified(),
        "Load: the open undo group survived the load");
    // A group opened while the file loads changed the undo state, so the load is refused.
    const auto replaced = studio.generation;
    check(studio.open(saved), "Load: open() before the group did not start");
    operators.begin_group("Check group");
    finish_file_job(studio, "Load: the load overtaken by a group did not complete");
    check(studio.generation == replaced && shows_alert(studio, refused),
        "Load: a load overtaken by a group replaced the document or did not say why");
    operators.end_group();
    check(!undo.can_undo() && !undo.modified(), "Load: the empty group left a step");
    draw(studio);

    // With a pending Properties draft, which the load drops.
    studio.selection.select("cube-1");
    draw(studio);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Load: Location X did not take focus");
    pending->SetValue("7");
    load("Load: the load with a draft did not complete");
    draw(studio);
    check(studio.selection.empty() && field(studio, "inspector-location-x") == nullptr,
        "Load: the load with a draft kept the selection or its form");
    studio.selection.select("cube-1");
    draw(studio);
    auto* field_after = field(studio, "inspector-location-x");
    check(field_after != nullptr, "Load: the pane has no Location X field");
    Rml::Dictionary enter;
    enter["value"] = field_after->GetValue();
    enter["linebreak"] = true;
    field_after->DispatchEvent("change", enter);
    field_after->Blur();
    check(transform_of(studio, "cube-1") == Transform{} && !undo.can_undo(),
        "Load: the draft was committed after the load");
    // With a parameter prompt open, which the load cancels.
    run_from_palette(studio, U"Rename Object");
    check(studio.prompt.active(), "Load: Rename Object did not ask");
    load("Load: the load with a prompt did not complete");
    check(!studio.prompt.active() && !workbench.quick_pick_open(), "Load: the prompt survived the load");
    // A listener that throws during the load's replace shows as the alert and the log, and the frame goes on.
    const auto token = document.subscribe([](const DocumentChange&) {
        throw std::runtime_error("The check listener failed");
    });
    const auto loaded = studio.generation;
    check(studio.open(saved), "Load: open() with a throwing listener did not start");
    try {
        finish_file_job(studio, "Load: the load with a throwing listener did not complete");
    } catch (const std::exception&) {
        document.unsubscribe(token);
        throw;
    }
    document.unsubscribe(token);
    check(write_project(document) == saved_text && studio.path == saved && studio.generation == loaded + 1 &&
        shows_alert(studio, "The check listener failed. The change was made, and the undo history was cleared."),
        "Load: a listener that threw during the load did not show as the alert");
    expect_logged(logged, "A command failed: The check listener failed",
        "Load: the listener's exception was not logged");
    studio.alert.clear();

    {
        JobGate gate(studio.jobs);
        check(studio.open(saved), "Captured Delete: the load did not start");
        studio.selection.select("cube-1");
        studio.open_palette();
        draw(studio);
        replace_query(studio, U"Delete Object");
        check(workbench.quick_pick_bounds(delete_object_operator).height > 0,
            "Captured Delete: Delete Object was not offered");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
        gate.release();
        finish_file_job(studio, "Captured Delete: the load did not complete");
        check(write_project(document) == saved_text && !undo.can_undo() && !workbench.quick_pick_open(),
            "Captured Delete: an old palette acceptance edited the loaded document");
    }
}

// Drafts that a selection change commits. The pane commits while the frame places the side bars, after the title bar
// and the Outliner were placed, so the next frame shows the commit: the title gains the unsaved marker and the
// Outliner a new name, and the studio then idles on a frame that is not stale. A draft whose objects all went is
// dropped without an alert, because nothing the user did was refused.
void check_draft_frames(Studio& studio, GLFWwindow* window, const std::string& title) {
    const auto& undo = studio.undo;
    check(!undo.modified() && shows_title(studio, window, title), "Draft frames: the document is not clean");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft frames: Location X did not take focus");
    location->SetValue("7");
    click_row(studio, outliner_bounds(studio, "cube-2"));
    expect_settles(studio, "Draft frames: the studio did not settle after a click committed a draft");
    check(transform_of(studio, "cube-1").translation.x == 7 && undo.undo_label() == "Set Transform",
        "Draft frames: the click did not commit the draft to cube-1");
    check(shows_title(studio, window, unsaved_marker + title),
        "Draft frames: the title does not show the unsaved marker after a click committed a draft");

    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Draft frames: the name field did not take focus");
    name->SetValue("Lid");
    click_row(studio, outliner_bounds(studio, "cube-1"));
    expect_settles(studio, "Draft frames: the studio did not settle after a click committed a rename");
    check(name_of(studio, "cube-2") == "Lid" && outliner_row("Lid, cube") != nullptr,
        "Draft frames: the Outliner does not show the name that a click committed");

    studio.alert.clear();
    studio.selection.select("cube-2");
    draw(studio);
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft frames: Location X did not take focus for cube-2");
    location->SetValue("9");
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-2")}})),
        "Draft frames: cube-2 was not deleted");
    expect_settles(studio, "Draft frames: the studio did not settle after the draft's object was deleted");
    check(studio.alert.empty() && studio.selection.empty() && undo.undo_label() == "Delete Object",
        "Draft frames: a draft whose object was deleted showed an alert or was committed");

    for (int step = 0; step < 3; ++step) check(studio.actions.invoke("edit.undo"), "Draft frames: undo did not run");
    draw(studio);
    check(!undo.modified() && studio.document.contains("cube-2") && name_of(studio, "cube-2") != "Lid" &&
        transform_of(studio, "cube-1") == Transform{}, "Draft frames: undo did not bring the clean document back");
    expect_settles(studio, "Draft frames: the studio did not settle after the undos");
}

// The version 2 fixture, copied into the check's directory: a camera of a type nobody registered, and a sequence with a
// track, a clip, a channel and a key, whose types the studio's animation registers, holding references and times at
// the limits of int64. It opens without an alert or a log line. The Outliner lists the camera, the cube and the
// sequence, and none of the sequence's hidden descendants. The studio follows the sequence, whose channel drives
// nothing because its component does not fit the transform. Selecting each object, through the Outliner where it has a
// row and through the selection otherwise, shows it in Properties and changes nothing, and the file saves back to the
// same bytes. The clean document at `back` is opened again afterwards.
void check_version2_fixture(Studio& studio, std::vector<std::string>& logged, const std::filesystem::path& dir,
        const std::filesystem::path& back) {
    namespace fs = std::filesystem;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    check(!undo.modified() && studio.file_operation == FileOperation::None, "Version 2: the document is not clean");
    const auto restored = write_project(document);
    const auto logged_before = logged.size();
    const auto copy = dir / "version2.rvis-project";
    fs::copy_file(fs::u8path(RMLUI_VISUAL_PROJECT_FIXTURES) / "version2.rvis-project", copy);
    std::ifstream stream(copy, std::ios::binary);
    // The fixture is what the writer produced, and .gitattributes keeps a checkout from converting it, so the three
    // comparisons below are byte for byte. A format version bump regenerates the fixture with the new writer.
    const std::string fixture{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();

    studio.alert.clear();
    check(studio.open(copy), "Version 2: open() did not start");
    finish_file_job(studio, "Version 2: the load did not complete");
    draw(studio);
    check(studio.path == copy && studio.alert.empty() && !undo.modified() && document.size() == 7 &&
        write_project(document) == fixture, "Version 2: the fixture did not open as it is");
    check(!studio.types.find("camera") && studio.types.shown("camera") && studio.types.shown(sequence_type),
        "Version 2: the camera or the sequence is hidden");
    for (const char* type : {track_type, clip_type, channel_type, key_type})
        check(studio.types.find(type) && !studio.types.shown(type), "Version 2: a type under the sequence is shown");
    for (const char* object : {"camera-1", "cube-1", "sequence-1"})
        check(outliner_bounds(studio, object).height > 0, "Version 2: the Outliner does not show a shown object");
    for (const char* object : {"track-1", "clip-1", "channel-1", "key-1"})
        check(outliner_bounds(studio, object).height == 0, "Version 2: the Outliner shows a hidden object");
    check(outliner_labels().size() == 3, "Version 2: the Outliner does not list three rows");
    check(studio.timeline.sequence() == "sequence-1" && !studio.evaluated.driver("cube-1", object_transform_property),
        "Version 2: the timeline does not follow the sequence, or its channel drives the cube");
    // The timeline's types are not spatial, so Properties shows their names alone, and the camera, whose type nobody
    // registered, counts as spatial.
    for (const char* object : {"key-1", "camera-1", "channel-1", "sequence-1", "clip-1", "track-1"}) {
        if (studio.types.shown(document.type(object))) click_row(studio, outliner_bounds(studio, object));
        else studio.selection.select(object);
        draw(studio);
        const bool spatial = std::string_view(object) == "camera-1";
        check(studio.selection.objects() == std::vector<std::string>{object} &&
            (field(studio, "inspector-location-x") != nullptr) == spatial &&
            (field(studio, "inspector-color") != nullptr) == spatial && field(studio, "inspector-name") != nullptr,
            "Version 2: Properties does not show a fixture object's name alone, or the camera's whole form");
        check(studio.alert.empty() && !undo.modified() && write_project(document) == fixture,
            "Version 2: selecting a fixture object showed an alert or changed the document");
    }
    check(logged.size() == logged_before, "Version 2: the fixture logged a message");

    const auto saved = dir / "version2-saved.rvis-project";
    check(studio.save_as(saved), "Version 2: save_as() did not start");
    finish_file_job(studio, "Version 2: the save did not complete");
    std::ifstream written(saved, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(written), std::istreambuf_iterator<char>()};
    check(studio.alert.empty() && !undo.modified() && bytes == fixture,
        "Version 2: the fixture did not save back to the same bytes");

    check(studio.open(back), "Version 2: open() of the clean document did not start");
    finish_file_job(studio, "Version 2: the load of the clean document did not complete");
    draw(studio);
    check(studio.path == back && !undo.modified() && write_project(document) == restored && studio.selection.empty(),
        "Version 2: the clean document did not open again");
    check(logged.size() == logged_before, "Version 2: the fixture logged a message");
}

// The centroid of the selected tint in the view's texture, in texels, or nothing when no texel shows it.
std::optional<std::array<double, 2>> tint_centroid(Studio& studio, ViewportView& view) {
    const int width = view.texture_width(), height = view.texture_height();
    const auto texels = studio.gpu.read_pixels(view.texture(), 0, 0, width, height);
    double x = 0, y = 0, count = 0;
    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column) {
            const auto at = (static_cast<std::size_t>(row) * width + column) * 4;
            if (!tinted({texels[at], texels[at + 1], texels[at + 2], texels[at + 3]})) continue;
            x += column;
            y += row;
            ++count;
        }
    if (count == 0) return {};
    return std::array<double, 2>{x / count, y / count};
}

// Presses and releases a key through the window's key callback, as GLFW reports it.
void press_key(GLFWwindow* window, int code, int mods = 0) {
    const auto key = installed(window, glfwSetKeyCallback);
    check(key != nullptr, "Keys: the window has no key callback");
    key(window, code, 0, GLFW_PRESS, mods);
    key(window, code, 0, GLFW_RELEASE, mods);
}

// A frame of 24 fps, the rate of the timeline's new sequences.
Time frame_at_24(std::int64_t number) { return *frame_time(number, {24, 1}); }

// Moves the playhead to a frame of the current sequence through the timeline's actions, as its buttons do: First
// Frame, then Next Frame until the playhead holds the frame.
void go_to_frame(Studio& studio, std::int64_t number) {
    const auto& transport = studio.timeline.transport();
    check(transport.range().has_value(), "Time: the timeline has no range to move in");
    const auto target = frame_time(number, transport.range()->rate);
    check(target && studio.actions.invoke(first_frame_action), "Time: First Frame did not run");
    for (int steps = 0; transport.playhead() < *target && steps < 100000; ++steps)
        check(studio.actions.invoke(next_frame_action), "Time: Next Frame did not run");
    check(transport.playhead() == *target && studio.evaluated.time() == *target,
        "Time: the playhead and the view did not reach the frame");
}

// The value the studio's view shows for a component of cube-1's transform.
double shown_component(const Studio& studio, const char* component) {
    const auto* value = studio.evaluated.get("cube-1", object_transform_property);
    check(value && std::holds_alternative<Transform>(*value), "cube-1 shows no transform");
    return component_value(*value, component).value_or(std::numeric_limits<double>::quiet_NaN());
}

// Animation. The timeline drives the studio's view from the document's current sequence through the animation core,
// and owns the view's time: an empty document rests on frame 1. I, through the window's key callback, keys cube-1's
// transform through Key Transform at the playhead and creates a sequence of frames 1 to 250, and K keys nothing. A
// Properties edit of the driven transform at frame 49 keys through the commit operator. The Outliner lists the cube and
// the sequence alone, the viewport draws the cube where the time puts it, and the studio idles between time changes.
// A driven Properties edit and a driven Ctrl+drag key at the frame shown, while an undriven object still stores its
// edits. Undo reaches the empty document and redo brings the keys back. A save writes format 2 with references and
// times, and Open shows the animation again, while a document without one shows the stored values. With two sequences
// the first drives, and deleting it falls back to the next. Delete takes cube-1's channels with it, and undo brings
// them back. Where the cube is drawn is measured by the centroid of its selected tint, against the centroid of the cube
// stored at that x, so perspective does not count.
void check_animation(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    namespace fs = std::filesystem;
    auto& operators = studio.operators;
    auto& actions = studio.actions;
    const auto& evaluated = studio.evaluated;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& timeline = studio.timeline;
    const auto declared = operators.list();
    const auto logged_before = logged.size();
    TemporaryDirectory directory(studio);
    const auto& dir = directory.path;

    // An empty document with no undo steps rests on frame 1, and the timeline's types are registered: the sequence
    // shown, the rest hidden, none of them spatial.
    studio.document.replace(Document());
    studio.selection.clear();
    studio.alert.clear();
    check(!undo.can_undo() && timeline.sequence().empty() && timeline.transport().playhead() == frame_at_24(1) &&
        evaluated.time() == frame_at_24(1), "Animation: the empty document does not rest on frame 1");
    const auto* sequence_info = studio.types.find(sequence_type);
    check(sequence_info && sequence_info->outliner && !studio.types.spatial(sequence_type),
        "Animation: the studio does not show sequences, or counts them as spatial");
    for (const char* type : {track_type, clip_type, channel_type, key_type}) {
        const auto* info = studio.types.find(type);
        check(info && !info->outliner && !studio.types.spatial(type),
            "Animation: the studio does not hide tracks, clips, channels and keys, or counts them as spatial");
    }

    // cube-1, selected, drawn stored at x = 0, 2 and 4 for the references; each move is undone.
    check(actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Animation: Add Cube did not add cube-1");
    const Document plain(document);
    studio.selection.select("cube-1");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Animation: the viewport has no view");
    const auto camera = view->camera();
    // The camera backs off, so x = 4 stays in the view.
    view->camera().zoom(-6);
    draw(studio);
    std::map<int, std::array<double, 2>> stored_at;
    for (const int x : {0, 2, 4}) {
        if (x != 0)
            check(bool(operators.run(set_transform_operator, {{"object", std::string("cube-1")},
                {"transform", Transform{{double(x), 0, 0}}}})), "Animation: cube-1 did not move for a reference");
        draw(studio);
        const auto centroid = tint_centroid(studio, *view);
        check(centroid && inside(*view, project(*view, {double(x), 0, 0})),
            "Animation: the selected cube-1 is not drawn in the view");
        stored_at[x] = *centroid;
        if (x != 0) check(actions.invoke("edit.undo"), "Animation: the reference move was not undone");
    }
    draw(studio);
    const auto shows_at = [&](int x) {
        const auto centroid = tint_centroid(studio, *view);
        const auto& expected = stored_at.at(x);
        return centroid && std::abs((*centroid)[0] - expected[0]) <= 1 && std::abs((*centroid)[1] - expected[1]) <= 1;
    };

    // K is no key shortcut, and I keys nothing while a form field holds the keyboard.
    const auto steps = undo.state();
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_K);
    auto* name = field(studio, "inspector-name");
    check(name && name->Focus(), "Animation: the name field did not take focus");
    press_key(window, GLFW_KEY_I);
    name->Blur();
    check(undo.state() == steps && timeline.sequence().empty(),
        "Animation: K keyed, or I keyed while a field held the keyboard");
    // I keys every component of the transform at frame 1 in one step, and the key made the sequence, frames 1 to 250,
    // that the timeline follows.
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    check(undo.undo_label() == "Key Property" && !sequence.empty() &&
        document.roots() == std::vector<std::string>{"cube-1", sequence} && document.type(sequence) == sequence_type,
        "Animation: I did not key cube-1 through Key Transform into a sequence the timeline follows");
    const auto* start = document.get(sequence, start_property);
    const auto* duration = document.get(sequence, duration_property);
    check(start && duration && std::get<Time>(*start) == frame_at_24(1) &&
        std::get<Time>(*duration) == frame_at_24(250), "Animation: the new sequence does not cover frames 1 to 250");
    // At frame 49 a Properties edit of the driven Location X keys it through the commit operator, and I keys the rest.
    go_to_frame(studio, 49);
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x != nullptr, "Animation: Properties shows no Location X");
    press_enter(*location_x, "4");
    check(undo.undo_label() == "Set Transform at Time" && shown_component(studio, "translation.x") == 4 &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed,
        "Animation: a driven Properties edit at frame 49 did not key Location X through the commit operator");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    check(undo.undo_label() == "Key Property" &&
        evaluated.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed,
        "Animation: I at frame 49 did not key the transform");
    check(actions.invoke("edit.undo") && actions.invoke("edit.undo") && actions.invoke("edit.undo") &&
        undo.state() == steps && timeline.sequence().empty() && actions.invoke("edit.redo") &&
        actions.invoke("edit.redo") && actions.invoke("edit.redo") && timeline.sequence() == sequence,
        "Animation: the two keys and the edit were not three undo steps");
    const auto keyed_text = write_project(document);
    // Set Parent refuses the track as a parent, as a palette run would meet it, and changes nothing.
    const auto tracks = document.children(sequence);
    check(tracks.size() == 1 && document.type(tracks[0]) == track_type,
        "Animation: the sequence does not hold one track");
    const auto parented =
        operators.run(set_parent_operator, {{"object", std::string("cube-1")}, {"parent", tracks[0]}});
    check(!parented && parented.reason == "Only scene objects can be parents." &&
        undo.undo_label() == "Key Property" && write_project(document) == keyed_text,
        "Animation: Set Parent did not refuse the track with \"Only scene objects can be parents.\" unchanged");
    expect_settles(studio, "Animation: the studio did not idle with the animation attached");
    check(outliner_labels().size() == 2 && outliner_bounds(studio, "cube-1").height > 0 &&
        outliner_bounds(studio, sequence.c_str()).height > 0,
        "Animation: the Outliner does not list cube-1 and the sequence alone");

    // Each time asks for one frame, which draws the cube where the keys put it, and the studio then idles. The keys are
    // Bezier with flat handles, so the middle frame shows exactly the middle value.
    const std::pair<int, const char*> times[] = {{0, "Animation: the cube is not at x = 0 at frame 1"},
        {2, "Animation: the cube is not at x = 2 at frame 25"}, {4, "Animation: the cube is not at x = 4 at frame 49"}};
    for (const auto& [x, failure] : times) {
        go_to_frame(studio, 1 + x * 12);
        check(studio.frame_needed(), "Animation: a time change did not ask for a frame");
        draw(studio);
        check(shown_component(studio, "translation.x") == x && shows_at(x), failure);
        expect_idle(studio, "Animation: the frame after a time change left another frame to draw");
    }

    // A Properties edit of the driven Location Y at frame 25 keys it there through the commit operator, in one step.
    go_to_frame(studio, 25);
    draw(studio);
    auto* location_y = field(studio, "inspector-location-y");
    check(location_y && location_y->Focus(), "Animation: Location Y did not take focus");
    auto state = undo.state();
    press_enter(*location_y, "7");
    location_y->Blur();
    check(undo.undo_label() == "Set Transform at Time" && shown_component(studio, "translation.y") == 7 &&
        shown_component(studio, "translation.x") == 2 && studio.alert.empty(),
        "Animation: a driven Properties edit at frame 25 did not key Location Y through the commit operator");
    check(actions.invoke("edit.undo") && undo.state() == state && write_project(document) == keyed_text,
        "Animation: the driven Properties edit was not one undo step");
    draw(studio);
    // The undriven name still commits.
    name = field(studio, "inspector-name");
    check(name, "Animation: the Properties pane has no name field");
    press_enter(*name, "Animated");
    check(name_of(studio, "cube-1") == "Animated" && undo.undo_label() == "Rename Object" &&
        actions.invoke("edit.undo") && write_project(document) == keyed_text,
        "Animation: the undriven name did not commit");
    // A Ctrl+drag of the driven cube at frame 25 keys its new place there through the commit operator, in one step.
    draw(studio);
    expect_settles(studio, "Animation: the studio did not idle before the driven drag");
    state = undo.state();
    auto reports = studio.reports;
    ctrl_drag(*view->element(), composited(studio, project(*view, {2, 0, 0})), 60);
    draw(studio);
    expect_settles(studio, "Animation: the studio did not idle after the driven drag");
    check(studio.reports == reports && studio.alert.empty() && undo.undo_label() == "Set Transform at Time" &&
        shown_component(studio, "translation.x") > 2 &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed,
        "Animation: the driven Ctrl+drag did not key cube-1 at frame 25 through the commit operator");
    check(actions.invoke("edit.undo") && undo.state() == state && write_project(document) == keyed_text,
        "Animation: the driven Ctrl+drag was not one undo step");
    // An undriven cube-2 stores a Properties edit and a Ctrl+drag.
    check(actions.invoke(add_object_operator) && document.contains("cube-2"), "Animation: Add Cube did not add cube-2");
    studio.selection.select("cube-2");
    draw(studio);
    location_y = field(studio, "inspector-location-y");
    check(location_y, "Animation: cube-2 shows no Location Y");
    press_enter(*location_y, "2");
    check(transform_of(studio, "cube-2").translation.y == 2 && undo.undo_label() == "Set Transform",
        "Animation: an undriven object did not store a Properties edit");
    draw(studio);
    ctrl_drag(*view->element(), composited(studio, project(*view, {0, 2, 0})), 60);
    check(transform_of(studio, "cube-2").translation.x > 0 && undo.undo_label() == "Set Transform",
        "Animation: an undriven object did not move with a Ctrl+drag");
    for (int step = 0; step < 3; ++step) check(actions.invoke("edit.undo"), "Animation: undo did not run");
    check(write_project(document) == keyed_text, "Animation: undo did not take cube-2 away");
    studio.selection.select("cube-1");
    expect_settles(studio, "Animation: the studio did not idle after cube-2 went");

    // Undo reaches the empty document: the sequence goes and the timeline follows none. Redo brings the cube and the
    // keys back, and the timeline follows the sequence again.
    int undone = 0;
    while (undo.can_undo() && undone < 8 && actions.invoke("edit.undo")) ++undone;
    check(undone == 4 && document.objects().empty() && timeline.sequence().empty(),
        "Animation: undo did not reach the empty document in four steps");
    draw(studio);
    for (int step = 0; step < 4; ++step) check(actions.invoke("edit.redo"), "Animation: redo did not run");
    studio.selection.select("cube-1");
    go_to_frame(studio, 49);
    draw(studio);
    check(write_project(document) == keyed_text && timeline.sequence() == sequence && shows_at(4),
        "Animation: redo did not bring the keys back");
    expect_settles(studio, "Animation: the studio did not idle after the redo");

    // Save writes format 2 with references and times. Open rests on the first frame of the new document's sequence,
    // or on frame 1 without one: a document without animation shows the stored x, and the saved one shows the
    // animation again.
    const auto saved = dir / "animated.rvis-project";
    check(studio.save_as(saved), "Animation: save_as() did not start");
    finish_file_job(studio, "Animation: the save did not complete");
    std::ifstream stream(saved, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();
    check(text.find("\"version\": 2") != std::string::npos && text.find("\"ref\"") != std::string::npos &&
        text.find("\"time\"") != std::string::npos, "Animation: the saved file does not hold format 2");
    const auto plain_file = dir / "plain.rvis-project";
    save_project(plain, plain_file);
    for (const auto& [file, x] : {std::make_pair(plain_file, 0), std::make_pair(saved, 2)}) {
        check(studio.open(file), "Animation: open() did not start");
        finish_file_job(studio, "Animation: the load did not complete");
        check(timeline.transport().playhead() == frame_at_24(1) && !timeline.transport().playing(),
            "Animation: an opened document does not rest on frame 1");
        if (x != 0) go_to_frame(studio, 25);
        studio.selection.select("cube-1");
        draw(studio);
        check(studio.path == file && !undo.modified() && timeline.sequence() == (x == 0 ? std::string() : sequence) &&
            shows_at(x), x == 0 ? "Animation: a document without animation showed the old document's animation" :
            "Animation: the opened file does not show the cube at x = 2 at frame 25");
        expect_settles(studio, "Animation: the studio did not idle after the load");
    }

    // Delete takes cube-1's channels in the same step, and undo brings them back with the animation.
    const auto channels = [&] {
        std::vector<std::string> found;
        for (const auto& id : document.objects())
            if (document.type(id) == channel_type) found.push_back(id);
        return found;
    };
    const auto channel = channels();
    check(channel.size() == 9, "Animation: the opened document does not hold a channel per transform component");
    state = undo.state();
    check(actions.invoke(delete_object_operator) && !document.contains("cube-1") && channels().empty() &&
        timeline.sequence() == sequence && undo.undo_label() == "Delete Object",
        "Animation: Delete did not take cube-1 and its channels in one step");
    check(actions.invoke("edit.undo") && undo.state() == state && channels() == channel &&
        write_project(document) == keyed_text, "Animation: undo did not bring cube-1 and its channels back");
    studio.selection.select("cube-1");
    go_to_frame(studio, 49);
    draw(studio);
    check(shows_at(4), "Animation: undo did not bring the animation back");

    // Two sequences: the first drives. Deleting it falls back to the next, which holds x at 4, and the timeline stays
    // on it when undo brings the first back, because a new root sequence never takes its place.
    Document two(document);
    two.apply(Change().create("sequence-9", sequence_type, {{start_property, Time{}},
        {duration_property, frame_at_24(240)}, {frame_rate_numerator_property, std::int64_t(24)},
        {frame_rate_denominator_property, std::int64_t(1)}}));
    const auto second = key_property(two, {"cube-1", object_transform_property, {"translation.x"},
        Transform{{4, 0, 0}}, frame_at_24(24), "sequence-9"});
    check(second.refusal.empty(), "Animation: the second sequence was not keyed");
    two.apply(second.change);
    const auto two_file = dir / "two.rvis-project";
    save_project(two, two_file);
    check(studio.open(two_file), "Animation: open() of two sequences did not start");
    finish_file_job(studio, "Animation: the load of two sequences did not complete");
    studio.selection.select("cube-1");
    go_to_frame(studio, 25);
    draw(studio);
    check(timeline.sequence() == sequence && shows_at(2), "Animation: the first of two sequences does not drive");
    click_row(studio, outliner_bounds(studio, sequence.c_str()));
    check(studio.selection.objects() == std::vector<std::string>{sequence} && actions.invoke(delete_object_operator) &&
        !document.contains(sequence) && timeline.sequence() == "sequence-9" &&
        timeline.transport().playhead() == frame_at_24(25),
        "Animation: deleting the first sequence did not fall back to the next on the same frame");
    studio.selection.select("cube-1");
    draw(studio);
    check(shows_at(4), "Animation: the next sequence does not drive after the first was deleted");
    check(actions.invoke("edit.undo") && document.contains(sequence) && timeline.sequence() == "sequence-9",
        "Animation: undo of the delete moved the timeline off the sequence it followed");
    draw(studio);
    check(shows_at(4), "Animation: the sequence the timeline follows does not drive after the undo");
    expect_settles(studio, "Animation: the studio did not idle with two sequences");

    // The step added no operator, and New leaves the timeline without a sequence on frame 1.
    const auto listed = operators.list();
    check(listed.size() == declared.size() && std::equal(listed.begin(), listed.end(), declared.begin(),
        [](const OperatorDescription& a, const OperatorDescription& b) { return a.id == b.id; }),
        "Animation: the operator list differs from the one before the step");
    view->camera() = camera;
    check(actions.invoke(new_action) && document.objects().empty() && studio.path.empty() &&
        timeline.sequence().empty() && evaluated.time() == frame_at_24(1),
        "Animation: New did not empty the document or left the timeline on a sequence");
    check(logged.size() == logged_before, "Animation: the step logged a message");
    expect_settles(studio, "Animation: the studio did not idle after the step");
}

// 15. Files. New, Open, Save and Save As, from Studio::open() and Studio::save_as(), the shortcuts, the palette, the
// File menu and their Quick Pick questions. Files go to a new temporary directory.
void check_files(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    check_temporary_directory(studio);
    namespace fs = std::filesystem;
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_shift = GLFW_MOD_CONTROL | GLFW_MOD_SHIFT;
    using Objects = std::vector<std::string>;
    TemporaryDirectory directory(studio);
    const auto& dir = directory.path;
    studio.alert.clear();
    draw(studio);

    // The commands are actions in the palette and the File menu. None of them, and none of their questions, is an
    // operator.
    const auto palette = actions.actions_at("palette");
    const auto file_menu = actions.actions_at("menubar.file");
    for (const char* id : {new_action, open_action, save_action, save_as_action})
        check(palette_lists(palette, id) && palette_lists(file_menu, id),
            "Files: New, Open, Save and Save As are not all in the palette and the File menu");
    for (const auto& described : operators.list())
        check(described.id.rfind("studio.", 0) != 0, "Files: the studio registered an operator");
    click(studio, workbench.bounds(menu_bar_title("file")));
    check(studio.menu && workbench.quick_pick_bounds(open_action).height > 0 &&
        workbench.quick_pick_bounds(save_as_action).height > 0 && workbench.quick_pick_bounds("studio.exit").height > 0,
        "Files: the File menu does not show Open, Save As and Exit");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);

    // New with unsaved changes asks Save, Don't Save or Cancel about the named document. Escape and Cancel change
    // nothing, and Don't Save empties the document.
    check(actions.invoke(add_object_operator) && undo.modified(), "Files: the document has no unsaved change");
    const auto objects = document.objects();
    const auto generation = studio.generation;
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N with unsaved changes did not ask");
    check(studio.prompt.prompt().placeholder == "Save changes to Untitled?" &&
        workbench.quick_pick_bounds("Save").height > 0 && workbench.quick_pick_bounds("Don't Save").height > 0 &&
        workbench.quick_pick_bounds("Cancel").height > 0,
        "Files: the question does not name the document or offer Save, Don't Save and Cancel");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!studio.prompt.active() && !workbench.quick_pick_open() && document.objects() == objects &&
        undo.modified() && studio.generation == generation, "Files: Escape on the question changed the document");
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N did not ask again");
    choose(studio, "Cancel");
    check(!studio.prompt.active() && document.objects() == objects && undo.modified() &&
        studio.generation == generation, "Files: Cancel changed the document");
    ask_with(studio, GLFW_KEY_N, ctrl, "Files: Ctrl+N did not ask a third time");
    choose(studio, "Don't Save");
    check(document.objects().empty() && !undo.modified() && !undo.can_undo() && studio.path.empty() &&
        studio.generation == generation + 1, "Files: Don't Save did not start an empty untitled document");
    draw(studio);
    check(shows_title(studio, window, "Untitled"), "Files: the new document's title is not Untitled");

    // Save and reopen. A parent and a child with a color and a non-ASCII name go through save_as(), which appends the
    // extension, and come back from open() after New.
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        bool(operators.run(set_parent_operator,
            {{"object", std::string("cube-2")}, {"parent", std::string("cube-1")}})) &&
        bool(operators.run(set_color_operator, {{"object", std::string("cube-2")},
            {"color", DocumentColor{.1, .2, .3, .4}}})) &&
        bool(operators.run(rename_object_operator, {{"object", std::string("cube-1")},
            {"name", std::string("W\xC3\xBCrfel")}})), "Files: the parent and child were not built");
    const auto saved_text = write_project(document);
    const auto saved = dir / fs::u8path("Sz\xC3\xA8ne \xE9\x9B\xAA.rvis-project");
    const std::string saved_title = "Sz\xC3\xA8ne \xE9\x9B\xAA";
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(dir / fs::u8path("Sz\xC3\xA8ne \xE9\x9B\xAA")) &&
            studio.file_operation == FileOperation::Save, "Files: save_as() did not start a save");
        check(file_actions_disabled(studio), "Files: the file commands are not disabled while a save runs");
        check(!studio.open(saved) && !studio.save_as(saved), "Files: a second file job started while a save runs");
        // Ctrl+S while the save runs says why it waits.
        check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.alert == "A file operation is in progress.",
            "Files: Ctrl+S during a save did not say why it waits");
        draw(studio);
        check(workbench.bounds(status_control_id("studio.file-job")).width > 0,
            "Files: the status bar does not show the running save");
        gate.release();
        finish_file_job(studio, "Files: the save did not complete");
    }
    check(studio.path == saved && fs::is_regular_file(saved) && !undo.modified() &&
        workbench.bounds(status_control_id("studio.file-job")).width == 0,
        "Files: the save did not set the path, write the file and mark the document saved");
    check(shows_alert(studio, "A file operation is in progress."),
        "Files: the completed save cleared an alert that was not its own");
    studio.alert.clear();
    draw(studio);
    check(shows_title(studio, window, saved_title), "Files: the title does not show the saved file's name");
    check(studio.shortcut(GLFW_KEY_N, GLFW_PRESS, ctrl) && !studio.prompt.active() && document.objects().empty() &&
        studio.path.empty() && !undo.modified(), "Files: Ctrl+N without unsaved changes asked or did not run");
    draw(studio);
    check(shows_title(studio, window, "Untitled"), "Files: New did not show Untitled");
    check(studio.open(saved), "Files: open() did not start a load");
    finish_file_job(studio, "Files: the load did not complete");
    const auto* color = document.get("cube-2", object_color_property);
    check(write_project(document) == saved_text && document.parent("cube-2") == "cube-1" &&
        document.roots() == Objects{"cube-1"} && name_of(studio, "cube-1") == "W\xC3\xBCrfel" && color &&
        std::get<DocumentColor>(*color) == DocumentColor{.1, .2, .3, .4},
        "Files: the reopened document lost its hierarchy, color or names");
    check(!undo.can_undo() && !undo.modified() && studio.path == saved && shows_title(studio, window, saved_title),
        "Files: the reopened document has undo steps or a wrong title");

    // Unsaved marker. An edit puts the marker in the title, and undo takes it away again.
    check(bool(operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Lid")}})),
        "Unsaved marker: the rename did not run");
    check(studio.frame_needed(), "Unsaved marker: an edit did not ask for the frame that shows the marker");
    draw(studio);
    check(shows_title(studio, window, unsaved_marker + saved_title), "Unsaved marker: an edit did not show the marker");
    check(actions.invoke("edit.undo"), "Unsaved marker: undo did not run");
    draw(studio);
    check(shows_title(studio, window, saved_title), "Unsaved marker: undo did not take the marker away");
    check_draft_frames(studio, window, saved_title);

    // Stale save. An edit made while the save runs stays unsaved, and Open is refused until the save completes.
    const auto stale = dir / "stale.rvis-project";
    {
        JobGate gate(studio.jobs);
        check(studio.save_as(stale), "Stale save: save_as() did not start");
        check(actions.invoke(add_object_operator) && document.contains("cube-3"), "Stale save: Add Cube did not run");
        const auto before = write_project(document);
        check(!studio.open(saved) && studio.file_operation == FileOperation::Save &&
            write_project(document) == before &&
            studio.path == saved && studio.generation == generation + 3,
            "Stale save: open() during the save started or changed something");
        gate.release();
        finish_file_job(studio, "Stale save: the save did not complete");
    }
    check(studio.path == stale && undo.modified() && shows_title(studio, window, std::string(unsaved_marker) + "stale"),
        "Stale save: the save marked the edit made while it ran as saved");
    check(write_project(load_project(stale)) == saved_text, "Stale save: the file does not hold the copied state");
    check(actions.invoke("edit.undo") && !undo.modified(),
        "Stale save: undoing the later edit did not reach the saved state");
    draw(studio);
    // Behind that rule, a replace made elsewhere while a save runs keeps the save from taking the document's path or
    // marking it saved.
    {
        JobGate gate(studio.jobs);
        const auto replaced = studio.generation;
        check(studio.save_as(dir / "guarded"), "Stale save: save_as() did not start before the replace");
        Document copy(document);
        studio.document.replace(std::move(copy));
        check(studio.generation == replaced + 1 && actions.invoke(add_object_operator) && undo.modified(),
            "Stale save: the replace did not count, or Add Cube did not run");
        gate.release();
        finish_file_job(studio, "Stale save: the save across the replace did not complete");
    }
    check(fs::is_regular_file(dir / "guarded.rvis-project") && studio.path == stale && undo.modified(),
        "Stale save: a save that a replace overtook took the path or marked the document saved");
    check(actions.invoke("edit.undo") && !undo.modified(), "Stale save: undo did not remove the cube");
    draw(studio);

    // Open a newer file, or a damaged one, with the marker showing and both undo and redo available. The alert says
    // why, and the document, its undo and redo steps, its path and its title stay.
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) && actions.invoke("edit.undo") &&
        undo.can_undo() && undo.can_redo() && undo.modified(), "Open a newer file: no undo and redo steps");
    const auto newer = std::to_string(project_version + 1);
    write_file(dir / "newer.rvis-project",
        R"({"format": "rmlui-visual-project", "version": )" + newer + R"(, "objects": []})");
    write_file(dir / "damaged.rvis-project", R"({"format": "rmlui-visual-project", "version": )");
    write_file(dir / "dangling.rvis-project", R"({"format":"rmlui-visual-project","version":2,"objects":[{"id":"c",)"
        R"("type":"x","properties":{"to":{"ref":"gone"}},"children":[]}]})");
    for (const char* name : {"newer.rvis-project", "dangling.rvis-project", "damaged.rvis-project"}) {
        const auto text = write_project(document);
        const auto state = undo.state();
        const std::string undo_label(undo.undo_label()), redo_label(undo.redo_label());
        const auto title = studio.document_title();
        const auto replaced = studio.generation;
        check(studio.open(dir / name), "Open a newer file: open() did not start");
        finish_file_job(studio, "Open a newer file: the load did not complete");
        check(write_project(document) == text && undo.state() == state && undo.undo_label() == undo_label &&
            undo.redo_label() == redo_label && undo.can_redo() && studio.document_title() == title &&
            title.rfind(unsaved_marker, 0) == 0 && studio.generation == replaced && studio.path == stale,
            "Open a newer file: the refused load changed the document, its steps, its path or its title");
        draw(studio);
        check(shows_title(studio, window, title), "Open a newer file: the title changed");
    }
    check(studio.alert.rfind("Could not open damaged.rvis-project: Damaged project file at byte ", 0) == 0 &&
        studio.alert.back() == '.', "Open a newer file: the damaged file's alert does not say why");
    check(studio.open(dir / "newer.rvis-project"), "Open a newer file: open() did not start again");
    finish_file_job(studio, "Open a newer file: the load did not complete again");
    draw(studio);
    check(shows_alert(studio, "Could not open newer.rvis-project: The project needs a newer version: " + newer + "."),
        "Open a newer file: the alert does not say that the file needs a newer version");
    check(studio.open(dir / "dangling.rvis-project"), "Open a newer file: open() of the dangling file did not start");
    finish_file_job(studio, "Open a newer file: the load of the dangling file did not complete");
    draw(studio);
    check(shows_alert(studio, "Could not open dangling.rvis-project: Dangling reference: c.to."),
        "Open a newer file: the alert does not name the dangling reference");
    check(actions.invoke("edit.undo") && !undo.modified(), "Open a newer file: undo did not reach the saved state");
    check_version2_fixture(studio, logged, dir, stale);

    // A save that fails leaves the path and the saved state, says why and leaves no temporary file. The next save
    // that succeeds takes its alert away.
    fs::create_directories(dir / "blocked.rvis-project");
    check(actions.invoke(add_object_operator) && undo.modified(),
        "Files: Add Cube did not run before the failing save");
    check(studio.save_as(dir / "blocked"), "Files: save_as() did not start the failing save");
    finish_file_job(studio, "Files: the failing save did not complete");
    check(studio.path == stale && undo.modified() &&
        studio.alert.rfind("Could not save blocked.rvis-project: Cannot write the project file: ", 0) == 0,
        "Files: a failed save changed the path or the saved state, or did not say why");
    check(!has_temporary_file(dir), "Files: a failed save left a temporary file");
    draw(studio);

    {
        WorkingDirectory working(dir);
        // Save As starts from the document's path. A relative path resolves against the working directory, and the
        // extension is appended.
        ask_with(studio, GLFW_KEY_S, ctrl_shift, "Save As: Ctrl+Shift+S did not ask for a path");
        check(workbench.quick_pick_query() == stale.u8string(), "Save As: the question does not start from the path");
        retype(studio, U"relative");
        check(studio.file_operation == FileOperation::Save, "Save As: the answer did not start a save");
        finish_file_job(studio, "Save As: the save did not complete");
        check(studio.path == dir / "relative.rvis-project" && fs::is_regular_file(studio.path) && !undo.modified(),
            "Save As: the relative path did not resolve against the working directory");
        check(studio.alert.empty(), "Save As: the successful save left the failed save's alert");

        // A folder or a path without a file name keeps the question open with the reason on its accept row.
        ask_with(studio, GLFW_KEY_S, ctrl_shift, "Save As: Ctrl+Shift+S did not ask again");
        replace_query(studio, U"blocked");
        check(accept_refusal(studio) == "blocked.rvis-project is a folder.", "Save As: a folder was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
        draw(studio);
        check(studio.prompt.active() && studio.file_operation == FileOperation::None,
            "Save As: Enter on a refused path ended the question or saved");
        replace_query(studio, U"sub/");
        check(accept_refusal(studio) == "Type a file name.", "Save As: a path without a file name was not refused");
        replace_query(studio, U"\"\"");
        check(accept_refusal(studio) == "Type a file name.", "Save As: an empty quoted path was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);

        // An existing file asks Replace or Cancel, naming it. Escape, Cancel and another picker write nothing, and
        // Replace writes it.
        const auto relative = studio.path;
        const auto ask_replace = [&](const char* failure) {
            ask_with(studio, GLFW_KEY_S, ctrl_shift, failure);
            retype(studio, U"stale");
            check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Do you want to replace "
                "stale.rvis-project?" && workbench.quick_pick_bounds("Replace").height > 0 &&
                workbench.quick_pick_bounds("Cancel").height > 0 && studio.file_operation == FileOperation::None,
                failure);
        };
        ask_replace("Save As: an existing file did not ask Replace or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: Escape on Replace or Cancel saved");
        ask_replace("Save As: an existing file did not ask again");
        choose(studio, "Cancel");
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: Cancel saved");
        ask_replace("Save As: an existing file did not ask a third time");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active(), "Save As: the palette did not replace Replace or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None && studio.path == relative,
            "Save As: the replaced question saved");
        ask_replace("Save As: an existing file did not ask a fourth time");
        choose(studio, "Replace");
        finish_file_job(studio, "Save As: Replace did not save");
        check(studio.path == stale && write_project(load_project(stale)) == write_project(document),
            "Save As: Replace did not write the existing file");

        // Escape on the path question, or another picker over it, opens nothing.
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask for a path");
        replace_query(studio, U"blocked.rvis-project");
        check(accept_refusal(studio) == "blocked.rvis-project is a folder.", "Open: a folder was not refused");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None, "Open: Escape started a load");
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask again");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active() && workbench.quick_pick_bounds(add_object_operator).height > 0,
            "Open: the palette did not replace the path question");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None, "Open: the replaced question started a load");

        // Open with unsaved changes asks after the path. Another picker over the question opens nothing.
        check(actions.invoke(add_object_operator) && undo.modified(), "Open: Add Cube did not run");
        const auto changed = write_project(document);
        const auto open_saved = [&](const char* failure) {
            ask_with(studio, GLFW_KEY_O, ctrl, failure);
            answer(studio, U"Szène 雪.rvis-project");
            check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to stale?" &&
                workbench.quick_pick_bounds("Don't Save").height > 0, failure);
        };
        open_saved("Open: unsaved changes did not ask about the named document after the path");
        studio.open_palette();
        draw(studio);
        check(!studio.prompt.active(), "Open: the palette did not replace Save, Don't Save or Cancel");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(studio.file_operation == FileOperation::None && write_project(document) == changed,
            "Open: the replaced question saved or opened");
        // The path resolved when it was answered, so a later change of the working directory does not move it. Save
        // saves the open document first, then opens the file.
        open_saved("Open: unsaved changes did not ask again");
        fs::create_directories(dir / "sub");
        fs::current_path(dir / "sub");
        choose(studio, "Save");
        check(studio.file_operation == FileOperation::Save, "Open: Save did not start a save");
        finish_file_job(studio, "Open: the save before the load did not complete");
        check(studio.file_operation == FileOperation::Open, "Open: the completed save did not start the load");
        finish_file_job(studio, "Open: the load did not complete");
        check(write_project(load_project(stale)) == changed && studio.path == saved &&
            write_project(document) == saved_text && !undo.modified(),
            "Open: Save did not save the changes and then open the chosen file");
        fs::current_path(dir);

        // A failed save aborts the Open that waited for it.
        const auto doomed = dir / "doomed.rvis-project";
        check(studio.save_as(doomed), "Open: save_as() did not start");
        finish_file_job(studio, "Open: the save to doomed did not complete");
        block(doomed);
        check(actions.invoke(add_object_operator) && undo.modified(), "Open: Add Cube did not run again");
        const auto kept = write_project(document);
        ask_with(studio, GLFW_KEY_O, ctrl, "Open: Ctrl+O did not ask a fourth time");
        answer(studio, U"Szène 雪.rvis-project");
        choose(studio, "Save");
        finish_file_job(studio, "Open: the failing save did not complete");
        check(studio.file_operation == FileOperation::None && studio.path == doomed && undo.modified() &&
            write_project(document) == kept && studio.alert.rfind("Could not save doomed.rvis-project: ", 0) == 0,
            "Open: a failed save did not abort the Open, or did not say why");
        check(studio.open(saved), "Open: open() did not start after the failed save");
        finish_file_job(studio, "Open: the load after the failed save did not complete");

        // New → Save → Save As: an untitled document asks for a path, saves, and then starts the new document.
        check(actions.invoke(new_action) && studio.path.empty() && actions.invoke(add_object_operator),
            "New: New or Add Cube did not run");
        ask_with(studio, GLFW_KEY_N, ctrl, "New: Ctrl+N with unsaved changes did not ask");
        choose(studio, "Save");
        check(studio.prompt.active() && workbench.quick_pick_query().empty() &&
            workbench.quick_pick_bounds("accept").height > 0,
            "New: Save of an untitled document did not ask for a path");
        answer(studio, U"chain");
        finish_file_job(studio, "New: the save before New did not complete");
        check(document.objects().empty() && studio.path.empty() && !undo.modified() &&
            load_project(dir / "chain.rvis-project").objects().size() == 1,
            "New: the save did not continue with an empty untitled document");
    }

    // Save of an untitled document asks for a path, as Save As does.
    check(actions.invoke(add_object_operator), "Save: Add Cube did not run");
    draw(studio);
    ask_with(studio, GLFW_KEY_S, ctrl, "Save: Ctrl+S on an untitled document did not ask for a path");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(studio.file_operation == FileOperation::None && studio.path.empty() && undo.modified(),
        "Save: Escape on the path question saved");

    // A file name with $( shows as text, also in the compact command center.
    check(studio.save_as(dir / "$(add) box"), "Files: save_as() did not start");
    finish_file_job(studio, "Files: the save of $(add) box did not complete");
    check(shows_title(studio, window, "$(add) box"), "Files: a file name with $( does not show as text");
    draw(studio, 650, check_height);
    check(caption_text().find("$(add) box") != std::string::npos,
        "Files: the compact command center does not show a file name with $( as text");
    draw(studio);

    // Ctrl+S through the window's key callback saves the titled document.
    const auto key = installed(window, glfwSetKeyCallback);
    check(actions.invoke(add_object_operator) && undo.modified(), "Save: Add Cube did not run");
    key(window, GLFW_KEY_S, 0, GLFW_PRESS, ctrl);
    key(window, GLFW_KEY_S, 0, GLFW_RELEASE, ctrl);
    check(studio.file_operation == FileOperation::Save, "Save: Ctrl+S from the window did not start a save");
    finish_file_job(studio, "Save: the save did not complete");
    check(!undo.modified() && shows_title(studio, window, "$(add) box"), "Save: Ctrl+S did not save");

    // Save commits a focused field's draft first, and a refused draft aborts the save with its reason.
    const auto draft = dir / "draft.rvis-project";
    check(studio.open(saved), "Draft: open() did not start");
    finish_file_job(studio, "Draft: the load did not complete");
    check(studio.save_as(draft), "Draft: save_as() did not start");
    finish_file_job(studio, "Draft: the save did not complete");
    studio.selection.select("cube-1");
    draw(studio);
    auto* location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft: Location X did not take focus");
    location->SetValue("7");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.file_operation == FileOperation::Save &&
        transform_of(studio, "cube-1").translation.x == 7, "Draft: Ctrl+S did not commit the draft and save");
    finish_file_job(studio, "Draft: the save with the draft did not complete");
    const auto drafted = load_project(draft);
    check(std::get<Transform>(*drafted.get("cube-1", object_transform_property)).translation.x == 7 &&
        !undo.modified(), "Draft: the file does not hold the committed draft");
    location = field(studio, "inspector-location-x");
    check(location && location->Focus(), "Draft: Location X did not take focus again");
    location->SetValue("abc");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, ctrl) && studio.file_operation == FileOperation::None &&
        studio.alert == "Enter a finite number." && write_project(load_project(draft)) == write_project(drafted),
        "Draft: a refused draft did not abort the save with its reason");
    studio.alert.clear();
    draw(studio);

    // Open commits a focused field's draft before it tests for unsaved changes, so a draft typed on a clean document
    // asks Save, Don't Save or Cancel instead of being lost. A refused draft aborts the Open with its reason.
    {
        WorkingDirectory working(dir);
        location = field(studio, "inspector-location-x");
        check(location && location->Focus() && !undo.modified(), "Draft: Location X did not take focus before Open");
        location->SetValue("8");
        ask_with(studio, GLFW_KEY_O, ctrl, "Draft: Ctrl+O with a draft did not ask for a path");
        answer(studio, U"draft.rvis-project");
        check(studio.prompt.active() && studio.prompt.prompt().placeholder == "Save changes to draft?" &&
            transform_of(studio, "cube-1").translation.x == 8 && studio.file_operation == FileOperation::None,
            "Draft: Open did not commit the draft and ask about the unsaved change");
        choose(studio, "Don't Save");
        finish_file_job(studio, "Draft: the Open after Don't Save did not complete");
        check(transform_of(studio, "cube-1").translation.x == 7 && !undo.modified(),
            "Draft: Don't Save did not open the file");
        studio.selection.select("cube-1");
        draw(studio);
        location = field(studio, "inspector-location-x");
        check(location && location->Focus(), "Draft: Location X did not take focus before the refused Open");
        location->SetValue("abc");
        ask_with(studio, GLFW_KEY_O, ctrl, "Draft: Ctrl+O with a refused draft did not ask for a path");
        answer(studio, U"draft.rvis-project");
        check(!studio.prompt.active() && studio.file_operation == FileOperation::None &&
            studio.alert == "Enter a finite number.", "Draft: a refused draft did not abort the Open with its reason");
        studio.alert.clear();
        draw(studio);
    }

    check_exit(studio, window, dir);
    check_loads(studio, logged, saved, saved_text);
    check_cancelled_jobs(studio, window, saved, dir);
    expect_settles(studio, "Files: the studio did not idle after the file steps");
}

void expect_no_device_errors(Studio& studio, const char* step) {
    const auto errors = studio.gpu.take_errors();
    if (!errors.empty()) throw std::runtime_error(std::string(step) + ": the device reported " + errors.front());
}

// The frame pixel at a view point of the canvas, in dp from its content box's top-left.
Position canvas_pixel(Studio& studio, Canvas& canvas, CanvasPoint view) {
    const auto offset = canvas.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const double ratio = studio.frame.scale * studio.frame.framebuffer_scale;
    return {static_cast<int>(std::floor(offset.x + view.x * ratio)),
        static_cast<int>(std::floor(offset.y + view.y * ratio))};
}

// Moves the content's pointer to a view point of the canvas, as GlfwInput does.
void canvas_pointer(Studio& studio, Canvas& canvas, CanvasPoint view) {
    const auto at = canvas_pixel(studio, canvas, view);
    studio.content->ProcessMouseMove(at[0], at[1], 0);
}

// A primary-button click on the canvas through the content context. GlfwInput clears the workbench's focus on a press
// in the content, so this does too.
void canvas_click(Studio& studio, Canvas& canvas, CanvasPoint view) {
    canvas_pointer(studio, canvas, view);
    studio.workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    studio.content->ProcessMouseButtonUp(0, 0);
}

bool canvas_controls(const AccessibilityFrame& frame) {
    return frame.focused.rfind("host/canvas/", 0) == 0;
}

// The key buttons of the Properties form.
std::vector<Rml::Element*> key_buttons(Studio& studio) {
    Rml::ElementList found;
    content_document(studio).GetElementsByClassName(found, "property-key");
    return {found.begin(), found.end()};
}

Rml::Element* content_element(Studio& studio, const char* id) { return content_document(studio).GetElementById(id); }

Rml::ElementFormControlInput* text_field(Studio& studio, const char* id) {
    return dynamic_cast<Rml::ElementFormControlInput*>(field(studio, id));
}

// A primary-button click at an element's centre through the content context. GlfwInput clears the workbench's focus on
// a press in the content, so this does too.
void content_click(Studio& studio, Rml::Element& target) {
    const auto offset = target.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = target.GetBox().GetSize(Rml::BoxArea::Border);
    studio.content->ProcessMouseMove(static_cast<int>(offset.x + size.x / 2), static_cast<int>(offset.y + size.y / 2),
        0);
    studio.workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    studio.content->ProcessMouseButtonUp(0, 0);
}

// Types into a field as the user does: it takes focus, its whole text is selected and replaced by the typed text, and
// Home and Right leave the caret after the first character.
void type_into(Studio& studio, Rml::ElementFormControlInput& input, const char* text) {
    studio.workbench.clear_focus();
    check(input.Focus(), "Typing: the field did not take focus");
    input.Select();
    studio.content->ProcessTextInput(text);
    studio.content->ProcessKeyDown(Rml::Input::KI_HOME, 0);
    studio.content->ProcessKeyDown(Rml::Input::KI_RIGHT, 0);
}

bool selects(Rml::ElementFormControlInput& input, int start, int end) {
    int from = -1, to = -1;
    input.GetSelection(&from, &to, nullptr);
    return from == start && to == end;
}

// Marks an element, so a check can tell it from one built in its place: RmlUi reuses element addresses.
void mark(Rml::Element& element) { element.SetAttribute("data-check", "kept"); }
bool marked(Rml::Element* element) { return element && element->HasAttribute("data-check"); }

bool focused(Studio& studio, Rml::Element* element) {
    return element && studio.content->GetFocusElement() == element;
}

// Draws a number of frames, for steps whose focused field blinks its caret, so the studio never idles on them.
void draw_frames(Studio& studio, int frames) {
    for (int i = 0; i < frames; ++i) draw(studio);
}

// Type registry. A type registered again as not spatial between frames leaves Properties the name alone one frame
// later, and the whole form comes back when the type is spatial again. A registry change that leaves the form's shape
// as it is rebuilds nothing.
void check_registry_change(Studio& studio) {
    auto& types = studio.types;
    add_four_cubes(studio, "Type registry: the document did not hold cube-1 to cube-4");
    studio.selection.select("cube-1");
    expect_settles(studio, "Type registry: the studio did not idle with cube-1 selected");
    check(field(studio, "inspector-location-x") && field(studio, "inspector-color") &&
        visible_field(studio, "inspector-name", "Cube 1"), "Type registry: Properties does not show cube-1's form");
    const auto* found = types.find(cube_object_type);
    check(found && found->spatial, "Type registry: the scene did not register the cube as spatial");
    const auto spatial = *found;
    auto flat = spatial;
    flat.spatial = false;
    check(types.remove(cube_object_type), "Type registry: the cube type was not removed");
    types.add(cube_object_type, flat);
    check(studio.frame_needed(), "Type registry: a registry change did not ask for a frame");
    draw(studio);
    check(!field(studio, "inspector-location-x") && !field(studio, "inspector-color") && key_buttons(studio).empty() &&
        visible_field(studio, "inspector-name", "Cube 1"),
        "Type registry: a cube that is not spatial does not show its name alone one frame later");
    expect_settles(studio, "Type registry: the studio did not idle with the name alone");
    check(types.remove(cube_object_type), "Type registry: the cube type was not removed again");
    types.add(cube_object_type, spatial);
    draw(studio);
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x && location_x->IsVisible(true) && field(studio, "inspector-color") &&
        location_x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x"),
        "Type registry: the spatial cube did not get its whole form back one frame later");
    expect_settles(studio, "Type registry: the studio did not idle with the whole form back");
    mark(*location_x);
    types.add("check-other", {"Other", true});
    check(studio.frame_needed(), "Type registry: a registered type did not ask for a frame");
    draw(studio);
    check(marked(field(studio, "inspector-location-x")) && types.remove("check-other"),
        "Type registry: a registry change that keeps the form's shape rebuilt the form");
    expect_settles(studio, "Type registry: the studio did not idle after the registry changes");

    ObjectTypes lent = types;
    auto hidden = spatial;
    hidden.outliner = false;
    check(lent.remove(cube_object_type), "Lent types: the cube type was not removed");
    lent.add(cube_object_type, hidden);
    struct Restore {
        ModuleContext& context;
        ObjectTypes* previous;
        ~Restore() { context.types = previous; }
    } restore{studio.context, studio.context.types};
    studio.context.types = &lent;
    check(studio.frame_needed(), "Lent types: changing the registry that drives the UI did not wake the studio");
    draw(studio);
    check(outliner_bounds(studio, "cube-1").height == 0, "Lent types: the Outliner still shows a hidden cube");
    expect_settles(studio, "Lent types: the hidden cubes did not settle");
    check(lent.remove(cube_object_type), "Lent types: the hidden cube type was not removed");
    lent.add(cube_object_type, spatial);
    check(studio.frame_needed(), "Lent types: a mutation of the lent registry did not wake the studio");
    draw(studio);
    check(outliner_bounds(studio, "cube-1").height > 0, "Lent types: the Outliner did not show the cube again");
    studio.context.types = &types;
    expect_settles(studio, "Lent types: restoring the original registry did not settle");
}

// Key buttons. The timeline's provider keys through animation.key_property, so Properties shows a key button for each
// transform component and the color, none for the name, and none while the timeline is detached. A time change across
// a key flips a button's class in place in one frame. A focused, half-typed field keeps its text, focus and caret
// through that and through the rebuilds that detaching and attaching the timeline make. A click on a button commits a
// pending draft first and then keys at the view's time, a click on the glyph of the color's button keys the color, and
// Enter and Space on a focused button key, because the studio's own shortcuts leave them to the content.
void check_key_buttons(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged) {
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto logged_before = logged.size();
    const auto keyed = [&](const char* property, const char* component) {
        return evaluated.state("cube-1", property, component) == PropertyState::Keyed;
    };
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Key buttons: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    expect_settles(studio, "Key buttons: the studio did not idle with cube-1 selected");

    // (a) Detached, the timeline keys nothing, so the form has no buttons. Attached again, it ticks after the scene and
    // before the viewport and the inspector, and the form has ten.
    studio.detach(studio.timeline);
    expect_settles(studio, "Key buttons: the studio did not idle with the timeline detached");
    check(key_buttons(studio).empty() && field(studio, "inspector-location-x"),
        "Key buttons: Properties shows key buttons without the timeline");
    studio.attach(studio.timeline);
    check(studio.attached ==
        std::vector<Module*>{&studio.scene, &studio.timeline, &studio.viewport, &studio.inspector},
        "Key buttons: the timeline attached again does not tick after the scene and before the viewport");
    expect_settles(studio, "Key buttons: the studio did not idle with the timeline attached again");
    check(key_buttons(studio).size() == 10 && content_element(studio, "inspector-location-x-key") &&
        content_element(studio, "inspector-color-key") && !content_element(studio, "inspector-name-key"),
        "Key buttons: Properties does not show ten key buttons, one per transform component and the color");

    // (b) I keys the transform at frame 1. Next Frame flips Location X's button from keyed to animated in place: the
    // same elements, one frame, then idle.
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    expect_settles(studio, "Key buttons: the studio did not idle after the key");
    auto* x_key = content_element(studio, "inspector-location-x-key");
    auto* x_field = text_field(studio, "inspector-location-x");
    check(x_key && x_field && x_key->IsClassSet("property-keyed") && !x_key->IsClassSet("property-animated"),
        "Key buttons: Location X's button is not keyed on the frame of its key");
    mark(*x_key);
    mark(*x_field);
    check(actions.invoke(next_frame_action) && studio.frame_needed(),
        "Key buttons: a time change did not ask for a frame");
    draw(studio);
    check(marked(content_element(studio, "inspector-location-x-key")) &&
        marked(text_field(studio, "inspector-location-x")) && x_key->IsClassSet("property-animated") &&
        !x_key->IsClassSet("property-keyed"), "Key buttons: a time change did not flip the button's class in place");
    expect_idle(studio, "Key buttons: the frame after the time change left another frame to draw");

    // (c) A half-typed Location X keeps its text, focus and caret through an in-place state change, and through the
    // rebuilds of a detach and an attach of the timeline.
    type_into(studio, *x_field, "12");
    check(x_field->GetValue() == "12" && selects(*x_field, 1, 1), "Key buttons: typing did not leave 12 and the caret");
    check(actions.invoke(previous_frame_action), "Key buttons: Previous Frame did not run");
    draw(studio);
    check(text_field(studio, "inspector-location-x") == x_field && marked(x_field) && focused(studio, x_field) &&
        x_field->GetValue() == "12" && selects(*x_field, 1, 1) && x_key->IsClassSet("property-keyed"),
        "Key buttons: an in-place state change touched the focused draft");
    const auto typed = undo.state();
    studio.detach(studio.timeline);
    draw(studio);
    auto* rebuilt = text_field(studio, "inspector-location-x");
    check(!content_element(studio, "inspector-location-x-key") && rebuilt && !marked(rebuilt) &&
        focused(studio, rebuilt) && rebuilt->GetValue() == "12" && selects(*rebuilt, 1, 1),
        "Key buttons: the rebuild of a detach did not keep the focused draft and its caret");
    studio.attach(studio.timeline);
    draw(studio);
    rebuilt = text_field(studio, "inspector-location-x");
    check(content_element(studio, "inspector-location-x-key") && rebuilt && focused(studio, rebuilt) &&
        rebuilt->GetValue() == "12" && selects(*rebuilt, 1, 1) && undo.state() == typed,
        "Key buttons: the rebuild of an attach did not keep the focused draft and its caret");
    // Leaving the field with the text it showed commits nothing.
    rebuilt->SetValue(draft_of(studio, "cube-1", "inspector-location-x"));
    rebuilt->Blur();
    check(undo.state() == typed, "Key buttons: leaving the field with its shown text committed");

    // (d) At frame 13, where nothing is keyed, a click on Location Y's button with a draft pending in Location Z
    // commits the draft first, keying Z, and then keys Y: two undo steps in that order.
    go_to_frame(studio, 13);
    draw_frames(studio, 2);
    auto* z_field = text_field(studio, "inspector-location-z");
    auto* y_key = content_element(studio, "inspector-location-y-key");
    check(z_field && y_key, "Key buttons: Properties shows no Location Z or no key button for Location Y");
    const auto before = undo.state();
    type_into(studio, *z_field, "44");
    content_click(studio, *y_key);
    check(focused(studio, y_key) && undo.undo_label() == "Key Property" &&
        keyed(object_transform_property, "translation.y") && shown_component(studio, "translation.z") == 44,
        "Key buttons: a click did not commit the pending draft and then key Location Y at the view's time");
    check(actions.invoke("edit.undo") && undo.undo_label() == "Set Transform at Time" &&
        !keyed(object_transform_property, "translation.y") && shown_component(studio, "translation.z") == 44 &&
        actions.invoke("edit.undo") && undo.state() == before && shown_component(studio, "translation.z") == 0,
        "Key buttons: the draft's commit and the key were not two undo steps in order");
    draw_frames(studio, 2);
    // A click on the glyph of the color's button keys all four color components.
    auto* color_key = content_element(studio, "inspector-color-key");
    check(color_key && color_key->GetNumChildren() > 0, "Key buttons: the color's button shows no glyph");
    content_click(studio, *color_key->GetChild(0));
    check(undo.undo_label() == "Key Property" && keyed(object_color_property, "r") &&
        keyed(object_color_property, "g") && keyed(object_color_property, "b") && keyed(object_color_property, "a"),
        "Key buttons: a click on the color's glyph did not key the four color components");
    check(actions.invoke("edit.undo") && undo.state() == before, "Key buttons: undo did not take the color key back");
    draw_frames(studio, 2);

    // (e) Enter, and Space, on a focused button key through the window's keys: the studio maps neither.
    for (const int code : {GLFW_KEY_ENTER, GLFW_KEY_SPACE}) {
        auto* scale_key = content_element(studio, "inspector-scale-z-key");
        studio.workbench.clear_focus();
        check(scale_key && scale_key->Focus() && focused(studio, scale_key),
            "Key buttons: Scale Z's button did not take focus");
        press_key(window, code);
        check(undo.undo_label() == "Key Property" && undo.state() != before &&
            keyed(object_transform_property, "scale.z") && !studio.timeline.transport().playing(),
            "Key buttons: Enter or Space on a focused key button did not key Scale Z, or played");
        check(actions.invoke("edit.undo") && undo.state() == before, "Key buttons: undo did not take the key back");
        draw_frames(studio, 2);
    }

    // (f) A disabled field's button does nothing to a click, Enter or Space. The inspector disables only the name,
    // which has no button, so the field and its button are disabled here as property_field_markup() writes a field
    // that is not enabled.
    auto* rotation = field(studio, "inspector-rotation-y");
    auto* rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation && rotation_key, "Key buttons: Properties shows no Rotation Y or no button for it");
    rotation->SetAttribute("disabled", "disabled");
    rotation_key->SetAttribute("disabled", "disabled");
    const auto untouched = undo.state();
    content_click(studio, *rotation_key);
    rotation_key->Focus();
    press_key(window, GLFW_KEY_ENTER);
    press_key(window, GLFW_KEY_SPACE);
    check(undo.state() == untouched && !keyed(object_transform_property, "rotation.y") &&
        !studio.inspector.take_refusal() && !studio.timeline.transport().playing(),
        "Key buttons: a disabled field's button keyed or refused");
    rotation->RemoveAttribute("disabled");
    rotation_key->RemoveAttribute("disabled");
    draw_frames(studio, 2);

    // (g) Nothing logged.
    check(logged.size() == logged_before, "Key buttons: the step logged a message");
    studio.selection.clear();
    studio.document.replace(Document());
    expect_settles(studio, "Key buttons: the studio did not idle after the step");
}

// The Properties pane against a keyer the check controls, on a lent view. The provider "check.state" drives cube-1's
// Location X to 5, says it is keyed at time 7 and animated at other times, and keys through the check-only operator
// "check.record", which records each run, sets the object's "keyed" to the component it keys, "all" without one, and
// refuses an object named "Locked". A refused key reaches the status bar, and a disabled button does nothing.
void check_key_pane(Studio& studio, std::vector<std::string>& logged) {
    auto& actions = studio.actions;
    auto& operators = studio.operators;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto logged_before = logged.size();
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator) && actions.invoke(add_object_operator) &&
        document.objects() == std::vector<std::string>{"cube-1", "cube-2"}, "Key pane: Add Cube did not add two cubes");

    std::vector<OperatorParams> runs;
    operators.add(OperatorDefinition({"check.record", "Record Key", "Check"}, "Records a key request.",
            {{"object", "The object to key.", ParameterType::String, true},
                {"property", "The property to key.", ParameterType::String, true},
                {"time", "The time to key at.", ParameterType::Time, true},
                {"component", "The component to key.", ParameterType::String, false}}),
        [&runs](const Document&, const OperatorParams& params, const ActionContext&) {
            runs.push_back(params);
            const auto component = params.find("component");
            return Change().set(std::get<std::string>(params.at("object")), "keyed",
                component == params.end() ? std::string("all") : std::get<std::string>(component->second));
        },
        [](const Document& keyed, const OperatorParams& params, const ActionContext&) {
            ActionStatus status;
            const auto object = params.find("object");
            const auto* name = object == params.end() ? nullptr :
                keyed.get(std::get<std::string>(object->second), object_name_property);
            if (name && std::get<std::string>(*name) == "Locked") {
                status.enabled = false;
                status.disabled_reason = "The object is locked.";
            }
            return status;
        });
    EvaluationProvider keys;
    keys.id = "check.state";
    keys.order = 100;
    keys.evaluate = [](const Document& keyed, Time, OverrideSink& sink) {
        const auto* stored = keyed.get("cube-1", object_transform_property);
        auto transform = stored && std::holds_alternative<Transform>(*stored) ? std::get<Transform>(*stored) :
            Transform();
        transform.translation.x = 5;
        sink.set("cube-1", object_transform_property, transform);
    };
    keys.state = [](const Document&, Time time, std::string_view object, std::string_view property,
            std::string_view component) {
        if (object != "cube-1" || property != object_transform_property || component != "translation.x")
            return PropertyState::Stored;
        return time == Time{7} ? PropertyState::Keyed : PropertyState::Animated;
    };
    keys.key_operator = "check.record";
    EvaluatedView view(studio.document);
    const LentView lent(studio, view);
    const auto has_class = [&](const char* id, const char* name) {
        auto* element = content_element(studio, id);
        return element && element->IsClassSet(name);
    };

    // A. The buttons follow the key states.
    studio.selection.select("cube-1");
    draw_frames(studio, 2);
    check(key_buttons(studio).empty(), "Key pane: Properties shows key buttons without a keyer");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame without a keyer asked");
    }
    view.add_provider(keys);
    check(studio.frame_needed(), "Key pane: adding a keyer did not ask for a frame");
    draw(studio);
    check(key_buttons(studio).size() == 10 && has_class("inspector-location-x-key", "property-animated") &&
        !has_class("inspector-location-x-key", "property-keyed") &&
        !has_class("inspector-location-y-key", "property-animated") &&
        !has_class("inspector-location-y-key", "property-keyed") && content_element(studio, "inspector-color-key") &&
        !content_element(studio, "inspector-name-key"), "Key pane: the buttons do not show the keyer's states");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame with a keyer asked");
    }
    mark(*content_element(studio, "inspector-location-x"));
    mark(*content_element(studio, "inspector-location-x-key"));
    view.set_time(Time{7});
    check(studio.frame_needed(), "Key pane: a time change did not ask for a frame");
    draw(studio);
    check(marked(content_element(studio, "inspector-location-x")) &&
        marked(content_element(studio, "inspector-location-x-key")) &&
        has_class("inspector-location-x-key", "property-keyed") &&
        !has_class("inspector-location-x-key", "property-animated"),
        "Key pane: the time of a key did not make the button keyed in place");
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Key pane: an idle frame after the time asked");
    }
    view.set_time(Time{8});
    draw(studio);
    check(has_class("inspector-location-x-key", "property-animated") &&
        !has_class("inspector-location-x-key", "property-keyed") &&
        marked(content_element(studio, "inspector-location-x")),
        "Key pane: another time did not make the button animated in place");

    // Hover. A button built under a still pointer shows its hover fill in the frame that shows it, so the studio idles
    // on a frame that a fresh draw repeats.
    auto* hovered = content_element(studio, "inspector-location-x-key");
    check(hovered != nullptr, "Key pane: no button for Location X");
    const auto hover_offset = hovered->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto hover_size = hovered->GetBox().GetSize(Rml::BoxArea::Border);
    const Position hover_at{static_cast<int>(hover_offset.x + hover_size.x / 2), static_cast<int>(hover_offset.y + 2)};
    const auto hover_fill = over(theme_color(studio, "toolbar.hoverBackground"),
        over(theme_color(studio, "sideBar.background"), theme_color(studio, "editor.background")));
    studio.content->ProcessMouseMove(hover_at[0], static_cast<int>(hover_offset.y + hover_size.y / 2), 0);
    draw(studio);
    check(hovered->IsPseudoClassSet("hover") && shows(frame_pixel(studio, hover_at), hover_fill),
        "Key pane: the button under the pointer does not show its hover fill");
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed for the hover");
    draw(studio);
    check(!content_element(studio, "inspector-location-x-key"), "Key pane: the buttons stayed without the keyer");
    view.add_provider(keys);
    draw(studio);
    hovered = content_element(studio, "inspector-location-x-key");
    check(hovered && hovered->IsPseudoClassSet("hover") && shows(frame_pixel(studio, hover_at), hover_fill),
        "Key pane: a button built under the still pointer does not show its hover fill in the frame that shows it");
    expect_idle(studio, "Key pane: the frame that showed the hover left another frame to draw");
    studio.content->ProcessMouseMove(0, 0, 0);
    draw(studio);

    // B. A focused edit survives state changes and the rebuilds of a keyer that goes and comes back.
    studio.selection.select("cube-2");
    draw_frames(studio, 2);
    auto* y_field = text_field(studio, "inspector-location-y");
    check(y_field != nullptr, "Key pane: cube-2 shows no Location Y");
    type_into(studio, *y_field, "123");
    check(y_field->GetValue() == "123" && selects(*y_field, 1, 1), "Key pane: typing did not leave 123 and the caret");
    mark(*y_field);
    view.set_time(Time{7});
    draw(studio);
    check(marked(text_field(studio, "inspector-location-y")) && focused(studio, y_field) &&
        y_field->GetValue() == "123" && selects(*y_field, 1, 1) &&
        content_element(studio, "inspector-location-x-key") &&
        !has_class("inspector-location-x-key", "property-keyed"),
        "Key pane: a time change touched the focused draft, or keyed cube-2");
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed");
    draw(studio);
    y_field = text_field(studio, "inspector-location-y");
    check(!content_element(studio, "inspector-location-x-key") && y_field && !marked(y_field) &&
        focused(studio, y_field) && y_field->GetValue() == "123" && selects(*y_field, 1, 1),
        "Key pane: the rebuild without the keyer did not keep the focused draft and its caret");
    view.add_provider(keys);
    draw(studio);
    y_field = text_field(studio, "inspector-location-y");
    check(content_element(studio, "inspector-location-y-key") && y_field && focused(studio, y_field) &&
        y_field->GetValue() == "123" && selects(*y_field, 1, 1),
        "Key pane: the rebuild with the keyer did not keep the focused draft and its caret");
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    check(transform_of(studio, "cube-2").translation.y == 123, "Key pane: Enter did not commit the kept draft");
    draw(studio);
    auto* z_field = text_field(studio, "inspector-location-z");
    check(z_field && z_field->Focus(), "Key pane: Location Z did not take focus");
    z_field->SetSelectionRange(0, 1);
    check(view.remove_provider("check.state"), "Key pane: the keyer was not removed again");
    draw(studio);
    z_field = text_field(studio, "inspector-location-z");
    check(z_field && focused(studio, z_field) && selects(*z_field, 0, 1),
        "Key pane: the rebuild did not keep an unedited field's focus and selected range");
    z_field->Blur();
    view.add_provider(keys);

    // C. A click keys after committing the draft, the glyph keys the color without a component, Enter and Space key,
    // a refusal reaches the status bar, a disabled button does nothing, and a view of another document is refused.
    view.set_time(Time{7});
    draw_frames(studio, 2);
    z_field = text_field(studio, "inspector-location-z");
    auto* x_key = content_element(studio, "inspector-location-x-key");
    check(z_field && x_key, "Key pane: cube-2 shows no Location Z or no button for Location X");
    runs.clear();
    type_into(studio, *z_field, "44");
    mark(*z_field);
    content_click(studio, *x_key);
    const auto* keyed_value = document.get("cube-2", "keyed");
    check(focused(studio, x_key) && transform_of(studio, "cube-2").translation.z == 44 && runs.size() == 1 &&
        keyed_value && std::get<std::string>(*keyed_value) == "translation.x" &&
        std::get<Time>(runs.front().at("time")) == Time{7} && undo.undo_label() == "Record Key",
        "Key pane: a click did not commit the draft and then key Location X at the view's time");
    check(actions.invoke("edit.undo") && !document.get("cube-2", "keyed") &&
        transform_of(studio, "cube-2").translation.z == 44 && actions.invoke("edit.undo") &&
        transform_of(studio, "cube-2").translation.z == 0 && actions.invoke("edit.redo") &&
        actions.invoke("edit.redo"), "Key pane: the commit and the key were not two undo steps in order");
    draw(studio);
    check(marked(text_field(studio, "inspector-location-z")), "Key pane: the key rebuilt the form");
    studio.selection.replace({"cube-1", "cube-2"}, "cube-1");
    draw_frames(studio, 2);
    runs.clear();
    auto* color_key = content_element(studio, "inspector-color-key");
    check(color_key && color_key->GetNumChildren() > 0, "Key pane: the color's button shows no glyph");
    content_click(studio, *color_key->GetChild(0));
    keyed_value = document.get("cube-1", "keyed");
    check(runs.size() == 2 && keyed_value && std::get<std::string>(*keyed_value) == "all" &&
        runs.front().count("component") == 0, "Key pane: the color's glyph did not key both objects' colors whole");
    draw(studio);
    runs.clear();
    auto* scale_key = content_element(studio, "inspector-scale-z-key");
    studio.workbench.clear_focus();
    check(scale_key && scale_key->Focus() && focused(studio, scale_key), "Key pane: Scale Z's button took no focus");
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    keyed_value = document.get("cube-2", "keyed");
    check(runs.size() == 2 && keyed_value && std::get<std::string>(*keyed_value) == "scale.z",
        "Key pane: Enter on a focused button did not key");
    studio.content->ProcessKeyDown(Rml::Input::KI_SPACE, 0);
    check(runs.size() == 4, "Key pane: Space on a focused button did not key");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-2")},
        {"name", std::string("Locked")}})), "Key pane: cube-2 was not renamed Locked");
    draw_frames(studio, 2);
    runs.clear();
    studio.alert.clear();
    const auto revision = document.revision();
    auto* rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation_key != nullptr, "Key pane: Properties shows no button for Rotation Y");
    content_click(studio, *rotation_key);
    draw_frames(studio, 2);
    check(runs.empty() && document.revision() == revision && shows_alert(studio, "The object is locked."),
        "Key pane: a refused key changed the document or did not reach the status bar");
    studio.alert.clear();
    draw(studio);
    rotation_key = content_element(studio, "inspector-rotation-y-key");
    check(rotation_key != nullptr, "Key pane: Properties lost the button for Rotation Y");
    rotation_key->SetAttribute("disabled", "disabled");
    check(bool(operators.run(rename_object_operator, {{"object", std::string("cube-2")},
        {"name", std::string("Cube 2")}})), "Key pane: cube-2 did not get its name back");
    content_click(studio, *rotation_key);
    check(runs.empty() && !studio.inspector.take_refusal(), "Key pane: a disabled button keyed or refused");
    Document stray;
    EvaluatedView elsewhere(stray);
    studio.context.evaluated = &elsewhere;
    auto* y_key = content_element(studio, "inspector-location-y-key");
    if (y_key) content_click(studio, *y_key);
    const auto refusal = studio.inspector.take_refusal();
    studio.context.evaluated = &view;
    check(y_key && refusal && !*refusal && !refusal->error.empty() && runs.empty(),
        "Key pane: a key through a view of another document was not refused with an error");
    draw_frames(studio, 2);

    // D. A field that a rebuild disables takes no draft: the name of two objects, one of which comes into being.
    studio.selection.replace({"cube-1", "cube-3"}, "cube-1");
    draw_frames(studio, 2);
    auto* name = text_field(studio, "inspector-name");
    check(name && !name->HasAttribute("disabled"), "Key pane: the name of one existing object is disabled");
    type_into(studio, *name, "Box");
    check(name->GetValue() == "Box", "Key pane: typing did not leave Box");
    check(actions.invoke(add_object_operator) && document.contains("cube-3"), "Key pane: Add Cube did not add cube-3");
    draw(studio);
    name = text_field(studio, "inspector-name");
    check(name && name->HasAttribute("disabled") && name->GetValue() != "Box" && !focused(studio, name),
        "Key pane: the disabled name took the draft or the focus");
    draw(studio);
    check(name_of(studio, "cube-1") == "Cube 1", "Key pane: the dropped draft renamed cube-1");

    check(view.remove_provider("check.state") && operators.remove("check.record"),
        "Key pane: the keyer or its operator was not removed");
    studio.selection.clear();
    studio.document.replace(Document());
    check(logged.size() == logged_before, "Key pane: the step logged a message");
}

// Select All with a sequence. Select All selects the shown sequence beside the cubes, and a Ctrl+drag with the sequence
// as the primary moves the cubes as a drag of the cubes alone does: the viewport reads the selection's spatial members.
void check_select_all_drag(Studio& studio) {
    auto& actions = studio.actions;
    const auto& undo = studio.undo;
    studio.document.replace(Document());
    for (int i = 0; i < 4; ++i) check(actions.invoke(add_object_operator), "Select All drag: Add Cube did not run");
    check(studio.document.objects() == std::vector<std::string>{"cube-1", "cube-2", "cube-3", "cube-4"},
        "Select All drag: the document did not hold cube-1 to cube-4");
    Transform beside;
    beside.translation = {2, 0, 0};
    check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-2")},
        {"transform", beside}})), "Select All drag: cube-2 was not moved beside cube-1");
    check(bool(studio.operators.run(add_sequence_operator, {})) && !studio.timeline.sequence().empty(),
        "Select All drag: Add Sequence did not add a sequence");
    const auto sequence = studio.timeline.sequence();
    check(actions.invoke(select_all_action) && studio.selection.size() == 5 && studio.selection.contains(sequence),
        "Select All drag: Select All did not select the cubes and the sequence");
    studio.selection.replace(studio.selection.objects(), sequence);
    expect_settles(studio, "Select All drag: the studio did not idle before the drag");
    auto* view = studio.viewport.view();
    check(view && view->element(), "Select All drag: the viewport has no view");
    const auto from = composited(studio, project(*view, beside.translation));
    const std::vector<std::string> cubes{"cube-1", "cube-2", "cube-3", "cube-4"};
    const auto transforms = [&] {
        std::vector<Transform> found;
        for (const auto& cube : cubes) found.push_back(transform_of(studio, cube));
        return found;
    };
    const auto start = transforms();
    const auto state = undo.state();
    ctrl_drag(*view->element(), from, 120);
    const auto with_sequence = transforms();
    check(with_sequence[1].translation.x > 2 && with_sequence != start && undo.undo_label() == "Set Transform",
        "Select All drag: a Ctrl+drag with the sequence as the primary did not move the cubes");
    check(actions.invoke("edit.undo") && undo.state() == state, "Select All drag: the drag was not one undo step");
    studio.selection.replace(cubes, "cube-4");
    expect_settles(studio, "Select All drag: the studio did not idle with the cubes alone selected");
    ctrl_drag(*view->element(), from, 120);
    check(transforms() == with_sequence,
        "Select All drag: the cubes moved otherwise than when they were selected alone");
    check(actions.invoke("edit.undo") && undo.state() == state, "Select All drag: the second drag was not undone");
    studio.selection.clear();
    expect_settles(studio, "Select All drag: the studio did not idle after the step");
}

// Whether the open menu's rows lie at an anchor point, in logical coordinates, as a menu opened there does.
bool menu_at(Studio& studio, const std::array<float, 2>& anchor) {
    float left = std::numeric_limits<float>::max(), top = left, right = -left, bottom = -left;
    for (const char* id : {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action,
            delete_timeline_items_operator, insert_key_here_action}) {
        const auto row = studio.workbench.quick_pick_bounds(id);
        if (row.height <= 0) return false;
        left = std::min(left, row.x);
        top = std::min(top, row.y);
        right = std::max(right, row.x + row.width);
        bottom = std::max(bottom, row.y + row.height);
    }
    // The rows sit inside the popup's border and padding, a few logical pixels from where the menu opened. The bound
    // is a tolerance, not a size: a wrong conversion, such as a missing framebuffer scale, moves the menu by hundreds.
    constexpr float reach = 16;
    const float dx = std::max({left - anchor[0], anchor[0] - right, 0.f});
    const float dy = std::max({top - anchor[1], anchor[1] - bottom, 0.f});
    return dx <= reach && dy <= reach;
}

// Timeline view. The timeline is the studio's panel view: Timeline in the View menu reveals the panel and focuses the
// rows. It draws a cube's clip, the playhead and the ruler's ticks in theme colors over the panel's background, idles
// while paused, selects on a click, zooms at the pointer, moves item focus with Ctrl and the arrows and selects with
// Enter, publishes its controls and takes their requests, loses keyboard focus to the workbench and gets it back,
// follows a theme switch in one frame, opens its context menu at the pointer through the studio at framebuffer scales 1
// and 2, and from the keyboard, and plays on the studio's clock, asking for frames only while it plays.
void check_timeline_view(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& published = studio.accessibility;
    const auto focus_key = [&] { return studio.keys.get(timeline_focus_key) == ContextValue{true}; };

    // cube-1 keyed at frames 1 and 49: a track with one clip, and the cube's rows below it.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Timeline view: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    check(!sequence.empty() && document.children(sequence).size() == 1, "Timeline view: the keys made no one track");
    std::string clip;
    for (const auto& child : document.children(document.children(sequence).front()))
        if (document.type(child) == clip_type) clip = child;
    check(!clip.empty(), "Timeline view: the track holds no clip");
    const auto clip_item = "clip/" + clip;

    // Timeline, in the palette and the View menu, reveals the collapsed panel and focuses the rows.
    check(palette_lists(actions.actions_at("palette"), timeline_action) &&
        palette_lists(actions.actions_at("menubar.view"), timeline_action),
        "Timeline view: Timeline is not in the palette and the View menu");
    studio.layout.set_collapsed(ViewArea::Panel, true);
    expect_settles(studio, "Timeline view: the studio did not idle with the panel collapsed");
    check(!timeline.canvas() || !timeline.canvas()->element()->IsVisible(true),
        "Timeline view: the collapsed panel still shows the timeline");
    click(studio, workbench.bounds(menu_bar_title("view")));
    choose(studio, timeline_action);
    expect_settles(studio, "Timeline view: revealing the timeline left frames to draw");
    check(!studio.layout.collapsed(ViewArea::Panel) && timeline.canvas() &&
        timeline.canvas()->element()->IsVisible(true) && focused(studio, timeline.canvas()->element()) && focus_key(),
        "Timeline view: Timeline did not reveal the panel and focus the rows");
    auto& rows = *timeline.canvas();
    auto& ruler = *timeline.ruler();
    expect_no_device_errors(studio, "Timeline view: reveal");

    // An open, paused, unchanged timeline draws no frame.
    for (int frames = 0; frames < 3; ++frames) {
        draw(studio);
        check(idles(studio), "Timeline view: an open, paused, unchanged timeline asked for a frame");
    }

    // The clip, the playhead and a major tick of the ruler draw their theme colors over the panel's background.
    const auto ratio = [&] { return double(studio.frame.scale * studio.frame.framebuffer_scale); };
    const auto size_of = [&](Canvas& canvas) {
        const auto size = canvas.element()->GetBox().GetSize(Rml::BoxArea::Content);
        return CanvasPoint{size.x / ratio(), size.y / ratio()};
    };
    const auto clip_point = [&] {
        const auto bounds = rows.item_bounds(clip_item);
        check(bounds.has_value(), "Timeline view: the clip is not drawn");
        const double left = std::max<double>(bounds->x, 0), right = std::min<double>(bounds->x + bounds->width,
            size_of(rows).x);
        return CanvasPoint{left + (right - left) * 3 / 4, bounds->y + bounds->height / 2};
    };
    // Below the rows of the track, the cube and its transform.
    const auto empty_point = [&] {
        check(size_of(rows).y > timeline_track_height + 2 * timeline_row_height + 8,
            "Timeline view: the rows canvas has no room below the rows");
        return CanvasPoint{size_of(rows).x / 2 + 0.5, size_of(rows).y - 3};
    };
    const auto major_tick = [&]() -> CanvasPoint {
        for (int number = 0; number <= 250; ++number) {
            const auto tick = ruler.item_bounds("ruler.tick/" + std::to_string(number));
            if (tick && tick->height >= timeline_ruler_height - 1 && tick->x > 4 && tick->x < size_of(ruler).x - 4)
                return {tick->x + tick->width / 2, 3};
        }
        check(false, "Timeline view: the ruler shows no major tick");
        return {};
    };
    const auto expect_colors = [&](const char* failure) {
        const auto base = theme_color(studio, "panel.background");
        const auto playhead = rows.item_bounds("playhead");
        check(playhead.has_value(), failure);
        const auto tick = major_tick();
        check(shows(frame_pixel(studio, canvas_pixel(studio, rows, empty_point())), base) &&
            shows(frame_pixel(studio, canvas_pixel(studio, rows, clip_point())),
                over(theme_color(studio, "charts.blue"), base)) &&
            shows(frame_pixel(studio, canvas_pixel(studio, rows, {playhead->x + playhead->width / 2,
                empty_point().y})), over(theme_color(studio, "focusBorder"), base)) &&
            shows(frame_pixel(studio, canvas_pixel(studio, ruler, tick)),
                over(theme_color(studio, "editorRuler.foreground"), base)), failure);
    };
    expect_colors("Timeline view: the panel, the clip, the playhead or a tick does not draw its theme color");
    // The pane paints panel.background, not the side bars' color, which the built-in themes happen to share.
    const auto side_bar = theme_color(studio, "sideBar.background");
    workbench.set_color_customizations({{"panel.background",
        ThemeColor{255 - side_bar.r, 255 - side_bar.g, 255 - side_bar.b, 1}}});
    draw(studio);
    expect_colors("Timeline view: the timeline does not paint a customized panel.background in one frame");
    workbench.set_color_customizations({});
    draw(studio);
    expect_colors("Timeline view: the timeline did not follow the customization's removal");

    // A click selects the clip, which draws the selected fill in that frame.
    canvas_click(studio, rows, clip_point());
    draw(studio);
    check(timeline.selection().objects() == std::vector<std::string>{clip} &&
        shows(frame_pixel(studio, canvas_pixel(studio, rows, clip_point())),
            over(theme_color(studio, "list.activeSelectionBackground"), theme_color(studio, "panel.background"))),
        "Timeline view: a click did not select the clip under it");
    expect_idle(studio, "Timeline view: the frame after a click left another frame to draw");

    // Ctrl+wheel zooms the frames and keeps the clip under the pointer within a pixel.
    const auto anchor = clip_point();
    const auto under = rows.view().to_content(anchor);
    const auto scale_x = rows.view().scale_x;
    const auto hit = rows.hit(anchor);
    canvas_pointer(studio, rows, anchor);
    studio.content->ProcessMouseWheel(Rml::Vector2f(0, -2), Rml::Input::KM_CTRL);
    draw(studio);
    check(hit == clip_item && rows.view().scale_x > scale_x && rows.view().scale_y == 1 &&
        std::abs(rows.view().to_view(under).x - anchor.x) * ratio() < 1 && rows.hit(anchor) == hit,
        "Timeline view: Ctrl+wheel did not zoom the frames about the pointer");
    expect_idle(studio, "Timeline view: the frame after a zoom left another frame to draw");
    studio.content->ProcessMouseWheel(Rml::Vector2f(0, 2), Rml::Input::KM_CTRL);
    draw(studio);
    expect_settles(studio, "Timeline view: the frame after the zoom back left another frame to draw");

    // The published frame holds the rows' list and the selected clip, in logical pixels.
    const auto offset = rows.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const auto control = std::string("host/canvas/timeline/item/") + clip_item;
    check(!published.controls.empty() && published.controls.front().id == "host/canvas/timeline" &&
        published.controls.front().role == AccessibleRole::List &&
        std::abs(published.controls.front().bounds.x - offset.x / studio.frame.framebuffer_scale) < 1 &&
        std::any_of(published.controls.begin(), published.controls.end(), [&](const AccessibleControl& item) {
            return item.id == control && item.selected == true;
        }) && canvas_controls(published),
        "Timeline view: the published frame does not hold the focused rows and the selected clip");

    // Ctrl with Home and End moves item focus, and Enter selects the focused item.
    const auto key = [&](Rml::Input::KeyIdentifier code, int modifiers) {
        studio.content->ProcessKeyDown(code, modifiers);
        studio.content->ProcessKeyUp(code, modifiers);
        draw(studio);
    };
    key(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string last(rows.focused_item());
    key(Rml::Input::KI_RETURN, 0);
    const auto chosen = timeline.selection().objects();
    check(!last.empty() && last != clip_item && !chosen.empty() &&
        std::all_of(chosen.begin(), chosen.end(),
            [&](const std::string& id) { return document.type(id) == key_type; }) &&
        published.focused == "host/canvas/timeline/item/" + last,
        "Timeline view: Ctrl+End and Enter did not focus and select the last diamond");
    // A refused edit in the key strip reaches the status bar through the timeline's refusals and changes nothing.
    draw(studio);
    auto* value = field(studio, "timeline-key-value");
    check(value != nullptr, "Timeline view: the key strip shows no value for the selected key");
    const auto unchanged = undo.state();
    studio.alert.clear();
    press_enter(*value, "abc");
    // The frame that applies the strip's draft takes its refusal and asks for the frame that shows it; then nothing
    // is left to draw, the field's caret aside, which asks for no frame.
    draw(studio);
    check(studio.alert == "Enter a finite number." && studio.frame_needed(),
        "Timeline view: the frame that refused the strip's draft did not ask for the frame that shows it");
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && undo.state() == unchanged,
        "Timeline view: a refused edit in the key strip did not reach the status bar, or changed the document");
    expect_idle(studio, "Timeline view: the studio did not idle after the strip's refusal showed");
    studio.alert.clear();
    draw(studio);
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_RETURN, 0);
    check(rows.focused_item() == clip_item && timeline.selection().objects() == std::vector<std::string>{clip},
        "Timeline view: Ctrl+Home and Enter did not focus and select the clip");
    // Ctrl with an arrow moves item focus to the neighbour in that direction: down from the clip to the summary
    // diamond below it, left to the summary at frame 1, right back, and up to the clip.
    key(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    const std::string below(rows.focused_item());
    key(Rml::Input::KI_LEFT, Rml::Input::KM_CTRL);
    const std::string left(rows.focused_item());
    key(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    const std::string back(rows.focused_item());
    key(Rml::Input::KI_UP, Rml::Input::KM_CTRL);
    check(below.rfind("summary/", 0) == 0 && left.rfind("summary/", 0) == 0 && left != below &&
        rows.item_bounds(left)->x < rows.item_bounds(below)->x && back == below && rows.focused_item() == clip_item,
        "Timeline view: Ctrl with the arrows did not move item focus to the neighbours");
    key(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_RETURN, 0);
    const auto summary = timeline.selection().objects();
    check(rows.focused_item() == below && !summary.empty() && std::all_of(summary.begin(), summary.end(),
        [&](const std::string& id) { return document.type(id) == key_type; }),
        "Timeline view: Enter did not select the keys of the focused diamond");
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    expect_no_device_errors(studio, "Timeline view: keys");

    // Keyboard input that moves to the workbench takes the rows' focus, and a click on empty space gives it back. The
    // Command Palette takes it too, and closing it gives it back.
    check(workbench.focus_control(add_object_operator), "Timeline view: the toolbar's Add Cube took no focus");
    draw(studio);
    check(!focused(studio, rows.element()) && !focus_key() && !canvas_controls(published),
        "Timeline view: the rows kept keyboard focus while the workbench took it");
    canvas_click(studio, rows, empty_point());
    draw(studio);
    check(focused(studio, rows.element()) && canvas_controls(published),
        "Timeline view: a click on empty space did not focus the rows");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT), "Timeline view: no palette");
    draw(studio);
    check(!focused(studio, rows.element()) && !canvas_controls(published),
        "Timeline view: the rows kept keyboard focus under the palette");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    expect_settles(studio, "Timeline view: closing the palette left frames to draw");
    check(focused(studio, rows.element()) && focus_key(), "Timeline view: closing the palette did not give the rows "
        "their focus back");

    // Requests for the rows' controls reach the timeline alone: Focus moves item focus, and Invoke selects.
    check(workbench.focus_control(add_object_operator), "Timeline view: the toolbar's Add Cube took no focus again");
    draw(studio);
    check(studio.route_accessibility({AccessibleAction::Focus, control, ""}) &&
        studio.route_accessibility({AccessibleAction::Invoke, "host/canvas/timeline/item/" + last, ""}) &&
        !studio.route_accessibility({AccessibleAction::Focus, "host/canvas/timeline-ruler", ""}) &&
        !studio.route_accessibility({AccessibleAction::Focus, "host/other", ""}),
        "Timeline view: the studio did not route the rows' requests to the timeline alone");
    draw(studio);
    check(rows.focused_item() == clip_item && focused(studio, rows.element()) &&
        workbench.focused_control().empty() && timeline.selection().objects() == chosen,
        "Timeline view: a Focus request did not focus the clip and the rows, or Invoke did not select the diamond");
    expect_settles(studio, "Timeline view: the requests left frames to draw");

    for (int part = 0; part < 3; ++part) {
        press_key(window, GLFW_KEY_F6);
        draw(studio);
    }
    check(focused(studio, rows.element()) && !workbench.keyboard_active(),
        "F6 return: cycling through toolbar and status bar did not restore the canvas focus");
    press_key(window, GLFW_KEY_DOWN, GLFW_MOD_CONTROL);
    draw(studio);
    check(rows.focused_item() != clip_item, "F6 return: the next arrow did not reach the canvas");
    press_key(window, GLFW_KEY_UP, GLFW_MOD_CONTROL);
    draw(studio);
    check(rows.focused_item() == clip_item, "F6 return: the canvas focus did not return to the clip");

    const std::string focus_before(rows.focused_item());
    const auto selection_before = timeline.selection().objects();
    studio.open_palette();
    check(!studio.route_accessibility({AccessibleAction::Focus, "host/canvas/timeline/item/" + last, ""}) &&
        !studio.route_accessibility({AccessibleAction::Invoke, control, ""}) &&
        rows.focused_item() == focus_before && timeline.selection().objects() == selection_before,
        "Modal accessibility: background canvas requests were accepted while the picker owned input");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    studio.frame.blocked = true;
    check(!studio.route_accessibility({AccessibleAction::Focus, control, ""}) &&
        !studio.route_accessibility({AccessibleAction::Invoke, control, ""}),
        "Modal accessibility: background canvas requests were accepted while the frame was blocked");
    studio.frame.blocked = false;

    // A theme switch recolors the timeline in the frame it takes effect.
    studio.frame.light = true;
    draw(studio);
    expect_colors("Timeline view: the light theme did not recolor the timeline in one frame");
    studio.frame.light = false;
    draw(studio);
    expect_colors("Timeline view: the dark theme did not recolor the timeline in one frame");
    expect_no_device_errors(studio, "Timeline view: themes");

    // A right click on the clip opens the timeline's menu at the pointer, through the studio's menu path with the
    // request's context, and Delete Timeline Items deletes the clip in one undo step.
    const auto right_click = [&](CanvasPoint at, int framebuffer_scale) {
        canvas_pointer(studio, rows, at);
        workbench.clear_focus();
        studio.content->ProcessMouseButtonDown(1, 0);
        studio.content->ProcessMouseButtonUp(1, 0);
        draw(studio, check_width, check_height, framebuffer_scale);
        const auto pixel = canvas_pixel(studio, rows, at);
        const float scale = studio.frame.framebuffer_scale;
        return std::array<float, 2>{pixel[0] / scale, pixel[1] / scale};
    };
    auto pointer = right_click(clip_point(), 1);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
        menu_at(studio, pointer), "Timeline view: a right click did not open the timeline's menu at the pointer");
    const auto state = undo.state();
    choose(studio, delete_timeline_items_operator);
    draw(studio);
    check(!document.contains(clip) && undo.undo_label() == "Delete Timeline Items" && !workbench.quick_pick_open(),
        "Timeline view: Delete Timeline Items in the menu did not delete the clip");
    check(actions.invoke("edit.undo") && undo.state() == state && document.contains(clip),
        "Timeline view: undo did not bring the clip back");
    expect_settles(studio, "Timeline view: the studio did not idle after the menu");
    // The Menu key opens it for the focused item, and Escape closes it and gives the rows their focus back.
    canvas_click(studio, rows, empty_point());
    draw(studio);
    key(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    key(Rml::Input::KI_APPS, 0);
    draw(studio);
    check(workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
        workbench.quick_pick_bounds(delete_timeline_items_operator).height > 0,
        "Timeline view: the Menu key did not open the timeline's menu");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    expect_settles(studio, "Timeline view: closing the menu left frames to draw");
    check(!workbench.quick_pick_open() && !studio.menu && focused(studio, rows.element()),
        "Timeline view: closing the menu did not give the rows their focus back");
    // At framebuffer scale 2 the menu still opens at the pointer, in logical coordinates.
    draw(studio, check_width, check_height, 2);
    draw(studio, check_width, check_height, 2);
    pointer = right_click(clip_point(), 2);
    draw(studio, check_width, check_height, 2);
    check(workbench.quick_pick_open() && studio.menu && menu_at(studio, pointer),
        "Timeline view: at framebuffer scale 2 the menu did not open at the pointer");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio, check_width, check_height, 2);
    draw(studio);
    expect_settles(studio, "Timeline view: the studio did not idle after the menu at scale 2");

    // With the rows focused, I keys the selection, and Space plays on the studio's clock: every frame asks for the
    // next while it plays, and none once Space pauses it.
    go_to_frame(studio, 13);
    canvas_click(studio, rows, empty_point());
    draw(studio);
    expect_settles(studio, "Timeline view: the studio did not idle with the rows focused");
    check(focused(studio, rows.element()), "Timeline view: a click on empty space did not focus the rows");
    const auto keyed = undo.state();
    press_key(window, GLFW_KEY_I);
    check(undo.undo_label() == "Key Property" && undo.state() != keyed && actions.invoke("edit.undo") &&
        undo.state() == keyed, "Timeline view: I with the rows focused did not key the selection");
    const auto playhead_at = timeline.transport().playhead();
    press_key(window, GLFW_KEY_K);
    draw(studio);
    check(undo.state() == keyed && timeline.transport().playhead() == playhead_at &&
        !timeline.transport().playing() && focused(studio, rows.element()),
        "Timeline view: K with the rows focused did something");
    expect_settles(studio, "Timeline view: the studio did not idle after the key");
    go_to_frame(studio, 1);
    expect_settles(studio, "Timeline view: the studio did not idle on frame 1");
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(timeline.transport().playing() && studio.frame_needed(),
        "Timeline view: Space did not play, or playback asked for no frame");
    // Each played frame renders the viewport once and moves the playhead's item.
    auto renders = studio.viewport.renderer()->render_count();
    auto playhead_x = rows.item_bounds("playhead")->x;
    for (int frames = 2; frames <= 4; ++frames) {
        seconds += 1.0 / 24;
        draw(studio);
        check(timeline.transport().playhead() == frame_at_24(frames) &&
            studio.evaluated.time() == frame_at_24(frames) && studio.frame_needed(),
            "Timeline view: playback did not show the clock's frame and ask for the next");
        check(studio.viewport.renderer()->render_count() == renders + 1 && rows.item_bounds("playhead")->x > playhead_x,
            "Timeline view: a played frame did not render the viewport once or move the playhead");
        renders = studio.viewport.renderer()->render_count();
        playhead_x = rows.item_bounds("playhead")->x;
        // A display faster than the sequence's rate draws frames where the clock has not reached the next frame:
        // nothing new shows, and playback still asks for the next frame, which only the timeline knows.
        seconds += .1 / 24;
        draw(studio);
        check(timeline.transport().playhead() == frame_at_24(frames) && studio.frame_needed() &&
            studio.viewport.renderer()->render_count() == renders,
            "Timeline view: a playing frame that showed no new time stopped asking for frames, or rendered");
    }
    // Space while frame 4 shows pauses on frame 4, though the clock passed frame 5 before the frame that applies it.
    seconds += 1.25 / 24;
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    expect_settles(studio, "Timeline view: a paused timeline asked for frames");
    check(!timeline.transport().playing() && timeline.transport().playhead() == frame_at_24(4),
        "Timeline view: Space did not pause on the frame shown");
    seconds += 1.0 / 24;
    check(idles(studio), "Timeline view: the clock moved a paused timeline");
    draw(studio);
    check(timeline.transport().playhead() == frame_at_24(4), "Timeline view: the clock moved a paused timeline");

    // A clip drag that the release refuses, in the timeline's tick, shows the alert in the next frame and then idles:
    // c, dragged 40 frames left onto a, would overlap b.
    studio.selection.clear();
    {
        Document clips;
        clips.apply(Change().create("seq", sequence_type, {{start_property, frame_at_24(0)},
                {duration_property, frame_at_24(100)}})
            .create_child("seq", "track-1", track_type)
            .create_child("track-1", "a", clip_type, {{start_property, frame_at_24(0)},
                {duration_property, frame_at_24(10)}})
            .create_child("track-1", "b", clip_type, {{start_property, frame_at_24(20)},
                {duration_property, frame_at_24(20)}})
            .create_child("track-1", "c", clip_type, {{start_property, frame_at_24(30)},
                {duration_property, frame_at_24(20)}}));
        studio.document.replace(std::move(clips));
    }
    studio.alert.clear();
    expect_settles(studio, "Timeline view: the studio did not idle with three clips");
    const auto c_bounds = timeline.canvas()->item_bounds("clip/c");
    check(c_bounds.has_value(), "Timeline view: clip c is not drawn");
    const CanvasPoint grip{c_bounds->x + c_bounds->width / 2, c_bounds->y + c_bounds->height / 2};
    const double step = 40 * timeline.canvas()->view().scale_x / 3;
    canvas_pointer(studio, *timeline.canvas(), grip);
    workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    for (int move = 1; move <= 3; ++move) {
        canvas_pointer(studio, *timeline.canvas(), {grip.x - step * move, grip.y});
        draw(studio);
    }
    studio.content->ProcessMouseButtonUp(0, 0);
    draw(studio);
    check(studio.alert == "Clips on one track cannot overlap." && studio.frame_needed(),
        "Timeline view: the frame that refused a clip drag did not ask for the frame that shows the alert");
    draw(studio);
    check(shows_alert(studio, "Clips on one track cannot overlap.") && !undo.can_undo(),
        "Timeline view: the refused clip drag did not show its alert, or changed the document");
    expect_idle(studio, "Timeline view: the studio did not idle after the refused drag's alert");
    studio.alert.clear();

    studio.selection.clear();
    studio.document.replace(Document());
    expect_settles(studio, "Timeline view: the studio did not idle after the step");
    expect_no_device_errors(studio, "Timeline view: end");
}

// Timeline menus. The timeline's menu carries the context of the request that raised it: a right click on the
// transform's property row at frame 25 offers Insert Key Here, which keys the row's components there in one undo step
// and selects the new keys. A menu raised from the keyboard activates its first row on Enter. It replaces a palette or
// a tab menu that was open, and it closes when the pane hides, the timeline detaches or the document is replaced. A
// press on content that takes no focus cancels the rows' focus return, as for any content element.
void check_timeline_menus(Studio& studio, GLFWwindow* window) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;

    // cube-1 keyed at frames 1 and 49, with the timeline's rows focused.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Timeline menus: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 1);
    expect_settles(studio, "Timeline menus: the studio did not idle with the keys");
    // The rows canvas, which a detach destroys and an attach makes again.
    const auto rows = [&]() -> Canvas& {
        check(timeline.canvas() != nullptr, "Timeline menus: the timeline shows no rows");
        return *timeline.canvas();
    };
    const auto track = document.children(timeline.sequence()).front();
    const auto row_middle = [&] {
        const auto diamond = rows().item_bounds("keys/property/" + track + "/cube-1/transform/" +
            std::to_string(frame_at_24(49).flicks));
        check(diamond.has_value(), "Timeline menus: the transform's row shows no diamond at frame 49");
        return diamond->y + diamond->height / 2;
    };
    const auto at_frame = [&](double number) {
        return CanvasPoint{(number - rows().view().origin.x) * rows().view().scale_x, row_middle()};
    };
    const auto right_click = [&](CanvasPoint at) {
        canvas_pointer(studio, rows(), at);
        workbench.clear_focus();
        studio.content->ProcessMouseButtonDown(1, 0);
        studio.content->ProcessMouseButtonUp(1, 0);
        draw(studio);
    };
    const auto timeline_menu = [&] {
        return workbench.quick_pick_open() && studio.menu && studio.menu->surface == timeline_context_surface &&
            workbench.quick_pick_bounds(insert_key_here_action).height > 0;
    };
    const auto dismiss = [&](const char* failure) {
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        expect_settles(studio, failure);
        check(!workbench.quick_pick_open() && !studio.menu, failure);
    };

    // Insert Key Here keys the transform's components at the pointer's frame in one undo step.
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: a right click on the property row did not open the menu");
    const auto state = undo.state();
    choose(studio, insert_key_here_action);
    draw(studio);
    const auto inserted = timeline.selection().objects();
    check(undo.state() != state && undo.undo_label() == "Insert Key Here" && inserted.size() == 9 &&
        std::all_of(inserted.begin(), inserted.end(), [&](const std::string& id) {
            return document.type(id) == key_type;
        }), "Timeline menus: Insert Key Here did not key the row in one step and select the new keys");
    go_to_frame(studio, 25);
    check(evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed &&
        evaluated.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed,
        "Timeline menus: Insert Key Here did not key the transform at the pointer's frame");
    check(actions.invoke("edit.undo") && undo.state() == state &&
        evaluated.state("cube-1", object_transform_property, "translation.x") != PropertyState::Keyed,
        "Timeline menus: undo did not take the inserted keys back in one step");
    expect_settles(studio, "Timeline menus: the studio did not idle after the insert");

    // Shift+F10 on the focused diamond opens the menu, whose first row Enter activates: Constant Interpolation.
    canvas_click(studio, rows(), {rows().view().origin.x, row_middle()});
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
    draw(studio);
    check(timeline_menu(), "Timeline menus: Shift+F10 did not open the menu for the focused diamond");
    const auto keys = timeline.selection().objects();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    draw(studio);
    check(!keys.empty() && std::all_of(keys.begin(), keys.end(), [&](const std::string& id) {
            const auto* value = document.get(id, interpolation_property);
            return value && std::get<std::string>(*value) == "constant";
        }) && undo.undo_label() == "Set Interpolation" && !workbench.quick_pick_open(),
        "Timeline menus: Enter in a menu raised from the keyboard did not run its first row");
    check(actions.invoke("edit.undo"), "Timeline menus: undo did not run");
    expect_settles(studio, "Timeline menus: the studio did not idle after the keyboard menu");

    // The timeline's menu replaces an open palette, and an open tab menu.
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Timeline menus: no palette");
    draw(studio);
    right_click(at_frame(25));
    check(timeline_menu() && workbench.quick_pick_bounds("edit.undo").height == 0,
        "Timeline menus: the menu did not replace the palette");
    dismiss("Timeline menus: the menu that replaced the palette did not close cleanly");
    context_click(studio, workbench.bounds(editor_tab(studio, viewport_view)));
    check(studio.controller.editor_menu_open(), "Timeline menus: the tab menu did not open");
    right_click(at_frame(25));
    draw(studio);
    check(timeline_menu() && !studio.controller.editor_menu_open() &&
        workbench.quick_pick_bounds("split-right").height == 0,
        "Timeline menus: the menu did not replace the tab menu");
    dismiss("Timeline menus: the menu that replaced the tab menu did not close cleanly");

    // The menu closes when the panel hides, the timeline detaches or the document is replaced.
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the hide");
    studio.layout.set_collapsed(ViewArea::Panel, true);
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Timeline menus: the menu stayed open over a hidden pane");
    studio.layout.set_collapsed(ViewArea::Panel, false);
    expect_settles(studio, "Timeline menus: the studio did not idle with the panel back");
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the detach");
    studio.detach(studio.timeline);
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu && studio.offered.empty(),
        "Timeline menus: the menu stayed open after the timeline detached");
    studio.attach(studio.timeline);
    expect_settles(studio, "Timeline menus: the studio did not idle with the timeline back");
    right_click(at_frame(25));
    check(timeline_menu(), "Timeline menus: the menu did not open before the replace");
    studio.document.replace(Document(document));
    draw(studio);
    check(!workbench.quick_pick_open() && !studio.menu, "Timeline menus: the menu stayed open over a new document");
    expect_settles(studio, "Timeline menus: the studio did not idle after the replace");

    // A press on content that takes no focus, while the workbench holds the keyboard, cancels the rows' focus return.
    auto& canvas = rows();
    canvas_click(studio, canvas, {canvas.view().origin.x, row_middle()});
    draw(studio);
    check(focused(studio, canvas.element()), "Timeline menus: a click did not focus the rows");
    check(workbench.focus_control(add_object_operator), "Timeline menus: the toolbar's Add Cube took no focus");
    auto* content = studio.context.content->GetOwnerDocument();
    auto* decoration = content->AppendChild(content->CreateElement("div"));
    for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"}, {"left", "0px"},
            {"top", "0px"}, {"width", "4px"}, {"height", "4px"}, {"z-index", "1"}, {"focus", "none"}})
        decoration->SetProperty(name, value);
    draw(studio);
    check(!focused(studio, canvas.element()), "Timeline menus: the rows kept focus while the workbench took it");
    studio.content->ProcessMouseMove(1, 1, 0);
    check(studio.content->GetHoverElement() == decoration, "Timeline menus: the press missed the decoration");
    workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, 0);
    studio.content->ProcessMouseButtonUp(0, 0);
    draw(studio);
    check(!focused(studio, canvas.element()) && studio.content->GetFocusElement() == content &&
        workbench.focused_control().empty(), "Timeline menus: a press on empty content did not cancel the rows' focus "
        "return");
    content->RemoveChild(decoration);
    studio.content->ProcessMouseMove(0, 0, 0);
    studio.selection.clear();
    check(actions.invoke(new_action) && document.objects().empty(), "Timeline menus: New did not empty the document");
    expect_settles(studio, "Timeline menus: the studio did not idle after the step");
}

// Strip drafts. A file command commits the key strip's pending draft first, as it commits a Properties draft: Save
// writes it and leaves the document saved, a refused draft stops the save with its reason, and Exit and New count a
// draft as an unsaved change and ask.
void check_strip_drafts(Studio& studio, GLFWwindow* window) {
    auto& actions = studio.actions;
    auto& workbench = studio.workbench;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    TemporaryDirectory directory(studio);
    const auto file = directory.path / "strip.rvis-project";
    const auto sevens = [](const Document& keys) {
        int count = 0;
        for (const auto& id : keys.objects()) {
            const auto* value = keys.type(id) == key_type ? keys.get(id, value_property) : nullptr;
            count += value && std::get<double>(*value) == 7 ? 1 : 0;
        }
        return count;
    };

    // cube-1 keyed at frames 1 and 49 and saved, and the strip showing a key of the last diamond.
    studio.document.replace(Document());
    check(actions.invoke(add_object_operator), "Strip drafts: Add Cube did not add cube-1");
    studio.selection.select("cube-1");
    draw(studio);
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    go_to_frame(studio, 49);
    press_key(window, GLFW_KEY_I);
    check(studio.save_as(file), "Strip drafts: save_as() did not start");
    finish_file_job(studio, "Strip drafts: the save did not complete");
    expect_settles(studio, "Strip drafts: the studio did not idle after the save");
    auto* rows = studio.timeline.canvas();
    check(rows && !undo.modified(), "Strip drafts: the timeline shows no rows, or the save left the document modified");
    const auto size = rows->element()->GetBox().GetSize(Rml::BoxArea::Content);
    const double ratio = studio.frame.scale * studio.frame.framebuffer_scale;
    canvas_click(studio, *rows, {size.x / ratio / 2 + .5, size.y / ratio - 3});
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    draw(studio);
    studio.content->ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    draw(studio);
    expect_settles(studio, "Strip drafts: the studio did not idle with a key selected");
    auto* value = field(studio, "timeline-key-value");
    check(value && sevens(document) == 0, "Strip drafts: the strip shows no value for the selected key");

    // Ctrl+S with 7 typed and no Enter saves the 7, and the document is saved after it.
    check(value->Focus(), "Strip drafts: the value took no focus");
    value->SetValue("7");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, GLFW_MOD_CONTROL) && studio.file_operation == FileOperation::Save,
        "Strip drafts: Ctrl+S did not start a save");
    finish_file_job(studio, "Strip drafts: the save of the draft did not complete");
    draw(studio);
    check(sevens(document) == 1 && sevens(load_project(file)) == 1 && !undo.modified() &&
        shows_title(studio, window, "strip"), "Strip drafts: the save did not hold the strip's draft, or left the "
        "document modified");

    // A refused draft stops the save with its reason and changes nothing.
    auto state = undo.state();
    check(value->Focus(), "Strip drafts: the value took no focus again");
    value->SetValue("abc");
    check(studio.shortcut(GLFW_KEY_S, GLFW_PRESS, GLFW_MOD_CONTROL) && studio.file_operation == FileOperation::None &&
        undo.state() == state, "Strip drafts: a refused draft did not stop the save");
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && value->GetValue() == "7",
        "Strip drafts: the refused draft's reason is not the alert, or the field does not show 7 again");
    studio.alert.clear();
    value->Blur();
    draw(studio);
    expect_settles(studio, "Strip drafts: the studio did not idle after the refused draft");
    check(undo.state() == state && studio.alert.empty(), "Strip drafts: leaving the refused field changed something");

    // Exit and New with a draft on a saved document ask about the unsaved change, and Cancel keeps it.
    for (const char* command : {"studio.exit", new_action}) {
        check(value->Focus(), "Strip drafts: the value took no focus for a command");
        value->SetValue("5");
        check(actions.invoke(command), "Strip drafts: the command did not run");
        draw(studio);
        check(studio.prompt.active() && workbench.quick_pick_open() && !glfwWindowShouldClose(window) &&
            undo.modified() && document.contains("cube-1"), "Strip drafts: a command with a draft did not ask");
        workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
        draw(studio);
        check(!studio.prompt.active() && actions.invoke("edit.undo") && !undo.modified(),
            "Strip drafts: Cancel did not keep the document, or the draft was not one undo step");
        expect_settles(studio, "Strip drafts: the studio did not idle after the question");
    }
    studio.selection.clear();
    check(actions.invoke(new_action) && document.objects().empty(), "Strip drafts: New did not empty the document");
    expect_settles(studio, "Strip drafts: the studio did not idle after the step");
}

// Where a world point projects in a view's texture, in texels from its top-left corner, unrounded.
std::array<double, 2> projected(ViewportView& view, const Vec3& point) {
    const double width = view.texture_width(), height = view.texture_height();
    const auto m = view.camera().view_projection(width / height);
    double clip[4];
    for (int row = 0; row < 4; ++row)
        clip[row] = m[row] * point.x + m[4 + row] * point.y + m[8 + row] * point.z + m[12 + row];
    return {(clip[0] / clip[3] + 1) / 2 * width, (1 - clip[1] / clip[3]) / 2 * height};
}

// The content's pointer as GlfwInput routes the window's pointer over the content: a press clears the workbench's
// focus, and the modifiers go with every move and button.
void content_press(Studio& studio, const Position& at, int modifiers = 0) {
    studio.content->ProcessMouseMove(at[0], at[1], modifiers);
    studio.workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, modifiers);
}
void content_move(Studio& studio, const Position& at, int modifiers = 0) {
    studio.content->ProcessMouseMove(at[0], at[1], modifiers);
}
void content_release(Studio& studio, int modifiers = 0) { studio.content->ProcessMouseButtonUp(0, modifiers); }

// Whether Properties shows cube-1's Location X as the lent view has it now.
bool properties_show_x(Studio& studio) {
    auto* x = field(studio, "inspector-location-x");
    return x && x->IsVisible(true) && x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x");
}

// A module's tick can publish a context key (the timeline's focus and play state, the scene's selection count) or make
// an edit (a drag on the timeline's rows) after the frame placed the toolbar, the menus and the status bar, which read
// the keys and the undo label; they follow in the next frame. Properties, which the inspector refreshes in its tick
// after the others, is never behind, and nothing else may be: the studio then idles.
void expect_workbench_follows(Studio& studio, const char* failure) {
    if (studio.frame_needed()) {
        const auto& shown = studio.shown;
        const auto* lent = studio.context.evaluated;
        check(!studio.frame_requested && shown.evaluated == (lent ? lent->revision() : 0) &&
            shown.selection_revision == studio.selection.revision() && shown.alert == studio.alert &&
            shown.layout == studio.layout.serialize() && shown.title == studio.document_title() &&
            (shown.keys != studio.keys.revision() || shown.undo_state != studio.undo.state()), failure);
        draw(studio);
    }
    expect_idle(studio, failure);
}

// The objects of a type, in document order.
std::vector<std::string> objects_of(const Document& document, std::string_view type) {
    std::vector<std::string> found;
    for (const auto& id : document.objects())
        if (document.type(id) == type) found.push_back(id);
    return found;
}

// The sequence times of the keys of cube-1's channel for a component, in frames of 24 fps, sorted.
std::vector<double> key_frames(const Document& document, std::string_view component) {
    std::vector<double> frames;
    for (const auto& channel : objects_of(document, channel_type)) {
        const auto* named = document.get(channel, component_property);
        if (!named || std::get<std::string>(*named) != component) continue;
        const auto clip = document.parent(channel);
        const auto* start = document.get(clip, start_property);
        const auto* offset = document.get(clip, offset_property);
        for (const auto& key : document.children(channel)) {
            const auto* time = document.get(key, time_property);
            if (!time || !start) continue;
            const auto at = std::get<Time>(*time) + std::get<Time>(*start) -
                (offset ? std::get<Time>(*offset) : Time{});
            frames.push_back(frame_at(at, {24, 1}));
        }
    }
    std::sort(frames.begin(), frames.end());
    return frames;
}

// The timeline's published item controls, as "<item>\t<name>" in the order the frame published them.
std::vector<std::string> timeline_items(const AccessibilityFrame& frame) {
    const std::string prefix = std::string("host/canvas/") + timeline_canvas_id + "/item/";
    std::vector<std::string> items;
    for (const auto& control : frame.controls)
        if (control.id.compare(0, prefix.size(), prefix) == 0)
            items.push_back(control.id.substr(prefix.size()) + "\t" + control.name);
    return items;
}

// Whether two documents hold the same objects in the same order, with the same types, parents and values, compared
// without the project writer, so a value the writer drops shows.
bool same_document(const Document& a, const Document& b) {
    const auto objects = a.objects();
    if (objects != b.objects()) return false;
    return std::all_of(objects.begin(), objects.end(), [&](const std::string& id) {
        return a.type(id) == b.type(id) && a.parent(id) == b.parent(id) && a.properties(id) == b.properties(id);
    });
}

// Timeline. The spec's done-when, on an empty document with cube-1 added and selected, through the window's keys, the
// content's pointer and the timeline's canvases, with the clock the check lends: I at frame 1 keys x = 0 and makes
// Sequence 1; at frame 49, reached with Right on the focused rows, a Ctrl+drag to x = 4 keys through the commit
// operator; a Ctrl+drag during playback records each frame it moves at from the curve it began with, and Escape takes
// one back; play draws every frame and pause idles on a stable frame; ruler clicks seek to frames 1, 25 and 49, where
// the cube's tint lies where the cube stored at x = 0, 2 and 4 draws it; loop wraps and Loop off stops; playback moves
// the cube with the panel collapsed; a key drag and a clip drag are one step each; the rows publish every clip and
// diamond and take their requests; Delete takes cube-1's channels in its step; and every edit undoes to the empty
// document and redoes, byte for byte. Each change shows in the first frame drawn after it, and the studio then idles,
// except while it plays. Expected poses come from the view the drag began with, never from numbers written here.
void check_timeline(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& timeline = studio.timeline;
    auto& workbench = studio.workbench;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto& transport = timeline.transport();
    constexpr double frame_seconds = 1.0 / 24;
    constexpr int ctrl = Rml::Input::KM_CTRL;
    const auto playhead_at = [&](std::int64_t number) {
        return transport.playhead() == frame_at_24(number) && evaluated.time() == frame_at_24(number);
    };
    const auto shown_pose = [&](std::string_view object) {
        const auto* value = evaluated.get(object, object_transform_property);
        check(value && std::holds_alternative<Transform>(*value), "Timeline: cube-1 shows no transform");
        return std::get<Transform>(*value);
    };

    // An empty document, paused on frame 1, and the document at each edit the scenario keeps, for the undo and redo
    // at the end.
    studio.document.replace(Document());
    studio.selection.clear();
    studio.alert.clear();
    studio.layout.set_collapsed(ViewArea::Panel, false);
    check(!undo.can_undo() && !undo.can_redo() && timeline.sequence().empty() && !transport.playing() &&
        transport.loop() && playhead_at(1), "Timeline: the empty document does not rest paused on frame 1");
    std::vector<std::string> points{write_project(document)};
    const auto keep = [&] { points.push_back(write_project(document)); };
    check(actions.invoke(add_object_operator) && document.objects() == std::vector<std::string>{"cube-1"},
        "Timeline: Add Cube did not add cube-1");
    keep();
    studio.selection.select("cube-1");

    // The camera looks along -z from in front, so its right axis is x and a horizontal Ctrl+drag moves x alone, and it
    // backs off, so x = 4 stays in view. The cube stored at x = 0, 2 and 4 gives the tint centroids that the animated cube must match.
    auto* view = studio.viewport.view();
    check(view && view->element(), "Timeline: the viewport has no view");
    const auto camera = view->camera();
    view->camera().yaw_degrees = 0;
    view->camera().zoom(-6);
    draw(studio);
    std::map<int, std::array<double, 2>> stored_at;
    for (const int x : {0, 2, 4}) {
        if (x != 0)
            check(bool(studio.operators.run(set_transform_operator, {{"object", std::string("cube-1")},
                {"transform", Transform{{double(x), 0, 0}}}})), "Timeline: cube-1 did not move for a reference");
        draw(studio);
        const auto centroid = tint_centroid(studio, *view);
        check(centroid && inside(*view, project(*view, {double(x), 0, 0})),
            "Timeline: the selected cube-1 is not drawn in the view");
        stored_at[x] = *centroid;
        if (x != 0) check(actions.invoke("edit.undo"), "Timeline: the reference move was not undone");
    }
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle before the first key");
    check(write_project(document) == points.back(), "Timeline: the references changed the document");
    const auto shows_at = [&](int x) {
        const auto centroid = tint_centroid(studio, *view);
        const auto& expected = stored_at.at(x);
        return centroid && std::abs((*centroid)[0] - expected[0]) <= 1 && std::abs((*centroid)[1] - expected[1]) <= 1;
    };

    // 1. I at frame 1 keys every component of cube-1's transform in one undo step, which makes Sequence 1 (24 fps,
    // frames 1 to 250) with one track, one clip and nine channels, each holding one Bezier key. The frame after it
    // shows the clip in the rows and the cube and the sequence in the Outliner, and the studio idles.
    studio.workbench.clear_focus();
    press_key(window, GLFW_KEY_I);
    const auto sequence = timeline.sequence();
    const auto rate_part = [&](const char* property) {
        const auto* value = document.get(sequence, property);
        return value && std::holds_alternative<std::int64_t>(*value) ? std::get<std::int64_t>(*value) : 0;
    };
    const auto time_of = [&](std::string_view object, const char* property) {
        const auto* value = document.get(object, property);
        return value && std::holds_alternative<Time>(*value) ? std::get<Time>(*value) : Time{-1};
    };
    const auto tracks = objects_of(document, track_type), clips = objects_of(document, clip_type);
    const auto channels = objects_of(document, channel_type), keys = objects_of(document, key_type);
    check(undo.undo_label() == "Key Property" && !sequence.empty() && document.type(sequence) == sequence_type &&
        name_of(studio, sequence) == "Sequence 1" && rate_part(frame_rate_numerator_property) == 24 &&
        rate_part(frame_rate_denominator_property) == 1 && time_of(sequence, start_property) == frame_at_24(1) &&
        time_of(sequence, duration_property) == frame_at_24(250),
        "Timeline: I at frame 1 did not make Sequence 1 at 24 fps over frames 1 to 250");
    check(tracks.size() == 1 && clips.size() == 1 && channels.size() == 9 && keys.size() == 9 &&
        std::all_of(channels.begin(), channels.end(), [&](const std::string& channel) {
            const auto* target = document.get(channel, target_property);
            return target && std::get<Ref>(*target) == Ref{"cube-1"} && document.children(channel).size() == 1;
        }) && std::all_of(keys.begin(), keys.end(), [&](const std::string& key) {
            const auto* interpolation = document.get(key, interpolation_property);
            return interpolation && std::get<std::string>(*interpolation) == "bezier";
        }), "Timeline: I at frame 1 did not make one track, one clip and nine channels of one Bezier key each");
    check(shown_component(studio, "translation.x") == 0 && key_frames(document, "translation.x") ==
        std::vector<double>{1}, "Timeline: I at frame 1 did not key x = 0 there");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && timeline.sequence().empty() &&
        actions.invoke("edit.redo") && timeline.sequence() == sequence, "Timeline: the first key was not one step");
    keep();
    const auto clip = clips.front(), track = tracks.front();
    draw(studio);
    auto* rows = timeline.canvas();
    check(rows && rows->item_bounds("clip/" + clip) && outliner_labels().size() == 2 &&
        outliner_bounds(studio, "cube-1").height > 0 && outliner_bounds(studio, sequence.c_str()).height > 0,
        "Timeline: the frame after the first key does not show its clip and the Outliner's cube and sequence");
    expect_idle(studio, "Timeline: the frame after the first key left another frame to draw");

    // 2. A click on empty space focuses the rows, where Right steps one frame, each shown in the frame after it, 48
    // times. At frame 49 a Ctrl+drag of cube-1 to x = 4, through the content's pointer, keys x there through the
    // commit operator in one undo step: the pointer moves by the pixels between x = 0 and x = 4, so x lands within
    // half a pixel's width of 4, and y and z stay.
    const double ratio = studio.frame.scale * studio.frame.framebuffer_scale;
    const auto size_of = [&](Canvas& canvas) {
        const auto size = canvas.element()->GetBox().GetSize(Rml::BoxArea::Content);
        return CanvasPoint{size.x / ratio, size.y / ratio};
    };
    const auto empty_point = [&] {
        auto& canvas = *timeline.canvas();
        check(size_of(canvas).y > timeline_track_height + 2 * timeline_row_height + 8,
            "Timeline: the rows canvas has no room below the rows");
        return CanvasPoint{size_of(canvas).x / 2 + 0.5, size_of(canvas).y - 3};
    };
    canvas_click(studio, *rows, empty_point());
    draw(studio);
    check(focused(studio, rows->element()) && studio.keys.get(timeline_focus_key) == ContextValue{true},
        "Timeline: a click on empty space did not focus the rows");
    expect_workbench_follows(studio, "Timeline: the studio did not idle with the rows focused");
    for (std::int64_t number = 2; number <= 49; ++number) {
        const auto before = rows->item_bounds("playhead");
        press_key(window, GLFW_KEY_RIGHT);
        draw(studio);
        const auto after = rows->item_bounds("playhead");
        check(playhead_at(number) && before && after && after->x > before->x && properties_show_x(studio),
            "Timeline: Right on the focused rows did not step one frame, in the rows and Properties, in the frame "
            "after it");
        expect_idle(studio, "Timeline: a frame step left another frame to draw");
    }
    const auto origin = projected(*view, {}), four = projected(*view, {4, 0, 0});
    check(std::abs(four[1] - origin[1]) < 0.01 && four[0] > origin[0] + 40,
        "Timeline: x = 0 and x = 4 do not lie on one row of the view, far enough apart");
    const double world_per_pixel = 4 / (four[0] - origin[0]);
    const int distance = static_cast<int>(std::lround(four[0] - origin[0]));
    const auto press_at = composited(*view, project(*view, {}));
    const auto unmoved = shown_pose("cube-1");
    content_press(studio, press_at, ctrl);
    content_move(studio, {press_at[0] + distance * 2 / 3, press_at[1]}, ctrl);
    draw(studio);
    content_move(studio, {press_at[0] + distance, press_at[1]}, ctrl);
    draw(studio);
    content_release(studio, ctrl);
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the Ctrl+drag");
    auto pose = shown_pose("cube-1");
    check(undo.undo_label() == "Set Transform at Time" && std::abs(pose.translation.x - 4) <= world_per_pixel / 2 &&
        pose.translation.y == unmoved.translation.y && pose.translation.z == unmoved.translation.z &&
        evaluated.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed &&
        evaluated.state("cube-1", object_transform_property, "translation.y") != PropertyState::Keyed &&
        key_frames(document, "translation.x") == std::vector<double>{1, 49} && shows_at(4),
        "Timeline: a Ctrl+drag at frame 49 did not key x = 4 there alone through the commit operator");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the Ctrl+drag at frame 49 was not one step");
    keep();
    const double x_at_49 = pose.translation.x;
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the redo of the Ctrl+drag");

    // 2b. A Ctrl+drag while playing records. It begins at frame 13 and moves there, then the clock passes two frames
    // under a still pointer and the pointer moves again: frames 13 and 15 are keyed, each with the pose the animation
    // showed there when the drag began plus the drag's offset, which puts the cube where the pointer is, and with the
    // untouched components as the animation showed them. Playback goes on through it all, the drag is one undo step
    // and the studio idles after a pause.
    check(actions.invoke(first_frame_action) && playhead_at(1), "Timeline: First Frame did not go to frame 1");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle on frame 1");
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play");
    draw(studio);
    for (std::int64_t number = 2; number <= 13; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number) && transport.playing(), "Timeline: playback did not reach frame 13");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
    }
    const Document began(document);
    const auto base = evaluated.bound_to(began);
    const auto base_pose = [&](std::int64_t number) {
        base->set_time(frame_at_24(number));
        const auto* value = base->get("cube-1", object_transform_property);
        check(value && std::holds_alternative<Transform>(*value), "Timeline: the drag's base shows no transform");
        return std::get<Transform>(*value);
    };
    // Where the pointer put the cube: the pose's projection lies a number of pixels right of the base pose's, on the
    // same row, and every other component is the base's.
    const auto recorded = [&](std::int64_t number, double pixels) {
        const auto at = base_pose(number);
        const auto& moved = shown_pose("cube-1");
        const auto from = projected(*view, at.translation), to = projected(*view, moved.translation);
        auto rest = moved;
        rest.translation.x = at.translation.x;
        return playhead_at(number) && std::abs(to[0] - from[0] - pixels) < 0.05 && std::abs(to[1] - from[1]) < 0.05 &&
            rest == at;
    };
    const auto before_recording = write_project(document);
    const auto recording_state = undo.state();
    const auto start_at = composited(*view, project(*view, base_pose(13).translation));
    content_press(studio, start_at, ctrl);
    content_move(studio, {start_at[0] + 40, start_at[1]}, ctrl);
    check(recorded(13, 40) && undo.undo_label() == "Set Transform at Time",
        "Timeline: the first move of a Ctrl+drag at frame 13 while playing did not key the pointer's place there");
    // Properties shows the recorded value of Location X in each frame the drag plays through.
    const auto shows_location_x = [&](const char* failure) {
        auto* x = field(studio, "inspector-location-x");
        check(x && x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x") &&
            std::abs(std::stod(x->GetValue()) - shown_pose("cube-1").translation.x) < 1e-3, failure);
    };
    draw(studio);
    check(transport.playing(), "Timeline: the Ctrl+drag stopped playback");
    shows_location_x("Timeline: Properties did not show the value recorded at frame 13 in its frame");
    seconds += 2 * frame_seconds;
    draw(studio);
    check(playhead_at(15) && transport.playing() && recorded(15, 40),
        "Timeline: a still pointer did not key the frame that playback showed");
    shows_location_x("Timeline: Properties did not show the value a still pointer recorded at frame 15 in its frame");
    content_move(studio, {start_at[0] + 60, start_at[1]}, ctrl);
    check(recorded(15, 60), "Timeline: the second move at frame 15 did not key the pointer's place there");
    draw(studio);
    shows_location_x("Timeline: Properties did not show the second move's value in its frame");
    content_release(studio, ctrl);
    draw(studio);
    seconds += frame_seconds;
    draw(studio);
    shows_location_x("Timeline: Properties did not show Location X in the frame after the drag");
    const auto recorded_text = write_project(document);
    check(playhead_at(16) && transport.playing() && key_frames(document, "translation.x") ==
        std::vector<double>{1, 13, 15, 49}, "Timeline: the recording drag did not key frames 13 and 15 alone, or "
        "playback did not go on after it");
    check(actions.invoke(play_pause_action) && !transport.playing(), "Timeline: Play/Pause did not pause");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after a pause");
    go_to_frame(studio, 13);
    draw(studio);
    check(recorded(13, 40), "Timeline: frame 13 does not show the recorded pose after the drag");
    check(actions.invoke("edit.undo") && undo.state() == recording_state && write_project(document) ==
        before_recording && actions.invoke("edit.redo") && write_project(document) == recorded_text &&
        actions.invoke("edit.undo"), "Timeline: the recording drag was not one undo step");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the recording drag's undo");

    // Opening the palette and the Properties pane while playing asks for the commit operator, which leaves playback
    // running.
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play again");
    draw(studio);
    auto playing_frame = frame_at(transport.playhead(), {24, 1});
    const auto plays_on = [&](const char* failure) {
        seconds += frame_seconds;
        draw(studio);
        const auto now = frame_at(transport.playhead(), {24, 1});
        check(transport.playing() && now == playing_frame + 1, failure);
        playing_frame = now;
    };
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT) && workbench.quick_pick_open(),
        "Timeline: Ctrl+Shift+P did not open the palette while playing");
    plays_on("Timeline: the palette opened while playing stopped playback");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    plays_on("Timeline: closing the palette stopped playback");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, true);
    plays_on("Timeline: hiding Properties stopped playback");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, false);
    plays_on("Timeline: showing Properties stopped playback");
    plays_on("Timeline: Properties shown while playing stopped playback");
    auto* shown_x = field(studio, "inspector-location-x");
    check(shown_x && shown_x->IsVisible(true), "Timeline: Properties shown while playing shows no Location X");

    // Escape during a Ctrl+drag while playing takes back everything the drag recorded and leaves the history as it was:
    // the recording drag's undone step is still there to redo.
    const auto cancel_text = write_project(document);
    const auto cancel_state = undo.state();
    check(undo.can_redo() && undo.redo_label() == "Set Transform at Time",
        "Timeline: the recording drag's undo left no redo step");
    const auto cancel_at = composited(*view, project(*view, shown_pose("cube-1").translation));
    content_press(studio, cancel_at, ctrl);
    content_move(studio, {cancel_at[0] + 40, cancel_at[1]}, ctrl);
    plays_on("Timeline: the Ctrl+drag to cancel stopped playback");
    check(write_project(document) != cancel_text, "Timeline: the Ctrl+drag to cancel recorded nothing");
    press_key(window, GLFW_KEY_ESCAPE, GLFW_MOD_CONTROL);
    check(write_project(document) == cancel_text && undo.state() == cancel_state && undo.can_redo() &&
        undo.redo_label() == "Set Transform at Time",
        "Timeline: Escape during a Ctrl+drag did not take back what it recorded and leave the redo step");
    plays_on("Timeline: Escape during a Ctrl+drag stopped playback");
    content_move(studio, {cancel_at[0] + 60, cancel_at[1]}, ctrl);
    content_release(studio, ctrl);
    plays_on("Timeline: the release after Escape stopped playback");
    check(write_project(document) == cancel_text && undo.state() == cancel_state,
        "Timeline: the moves after Escape changed the document");
    check(actions.invoke(play_pause_action) && !transport.playing(), "Timeline: Play/Pause did not pause again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the cancelled drag");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, "cube-1", "inspector-location-x")),
        "Timeline: Properties does not show cube-1's Location X at the frame playback paused on");
    // Ctrl+Shift+Z and Ctrl+Z through the window redo the recording drag and undo it again.
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
    check(write_project(document) == recorded_text, "Timeline: redo after the cancelled drag did not record again");
    press_key(window, GLFW_KEY_Z, GLFW_MOD_CONTROL);
    check(write_project(document) == cancel_text && undo.state() == cancel_state,
        "Timeline: Ctrl+Z did not undo the recording drag again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the redo and undo");

    // 3. Space on the focused rows, through the window, plays from frame 1 on the lent clock: each of 24 frames asks
    // for itself, shows the playhead one frame further, renders the viewport once and shows the same Location X in
    // Properties, and a frame drawn before the clock reaches the next frame still asks for one. Space pauses, and the
    // studio idles on a frame that a fresh draw repeats.
    check(actions.invoke(first_frame_action), "Timeline: First Frame did not run");
    canvas_click(studio, *rows, empty_point());
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle on frame 1 before playing");
    check(focused(studio, rows->element()), "Timeline: a click on empty space did not focus the rows again");
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(transport.playing(), "Timeline: Space on the rows did not play from frame 1");
    check(studio.frame_needed(), "Timeline: playback did not ask for a frame");
    auto renders = studio.viewport.renderer()->render_count();
    const double played = seconds;
    for (std::int64_t number = 2; number <= 25; ++number) {
        seconds = played + double(number - 1) * frame_seconds;
        check(studio.frame_needed(), "Timeline: playback did not ask for a frame");
        draw(studio);
        check(playhead_at(number) && studio.viewport.renderer()->render_count() == renders + 1,
            "Timeline: a played frame did not show the playhead one frame further, or did not render the viewport once");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
        renders = studio.viewport.renderer()->render_count();
        seconds = played + (double(number - 1) + 0.5) * frame_seconds;
        draw(studio);
        check(studio.frame_needed() && playhead_at(number) && studio.viewport.renderer()->render_count() == renders,
            "Timeline: playback did not ask for a frame");
        check(properties_show_x(studio), "Timeline: Properties did not show Location X in a played frame");
    }
    press_key(window, GLFW_KEY_SPACE);
    draw(studio);
    check(!transport.playing() && playhead_at(25) && properties_show_x(studio),
        "Timeline: Space on the rows did not pause on frame 25");
    expect_workbench_follows(studio, "Timeline: the paused studio did not idle on a stable frame");
    seconds += frame_seconds;
    check(idles(studio) && playhead_at(25), "Timeline: the clock moved a paused timeline");

    // 4. A click on the ruler seeks to the frame under it, shown in the frame after it with the cube where the stored
    // cube at x = 0, 2 and 4 is drawn, and the studio then idles.
    auto& ruler = *timeline.ruler();
    for (const auto& [number, x] : {std::pair<std::int64_t, int>{1, 0}, {25, 2}, {49, 4}}) {
        canvas_click(studio, ruler, {(double(number) - ruler.view().origin.x) * ruler.view().scale_x,
            timeline_ruler_height / 2});
        draw(studio);
        check(playhead_at(number) && shows_at(x), number == 1 ? "Timeline: a ruler click at frame 1 does not show "
            "the cube at x = 0" : number == 25 ? "Timeline: a ruler click at frame 25 does not show the cube at x = 2" :
            "Timeline: a ruler click at frame 49 does not show the cube at x = 4");
        check(properties_show_x(studio), "Timeline: Properties did not show a seek in the frame after it");
        expect_workbench_follows(studio, "Timeline: a seek left frames to draw");
    }
    check(shown_component(studio, "translation.x") == x_at_49, "Timeline: frame 49 does not show the key's x");

    // 5. Loop: one more frame of clock after frame 250 shows frame 1, still playing. With Loop off, playback stops on
    // frame 250 and the studio idles.
    check(actions.invoke(last_frame_action) && playhead_at(250), "Timeline: Last Frame did not go to frame 250");
    draw(studio);
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play from 250");
    draw(studio);
    seconds += frame_seconds;
    draw(studio);
    check(playhead_at(1) && transport.playing() && shows_at(0),
        "Timeline: one frame after frame 250 did not loop to frame 1");
    check(actions.invoke(play_pause_action) && actions.invoke(loop_action) && !transport.loop(),
        "Timeline: Loop Playback did not turn the loop off");
    check(actions.invoke(last_frame_action) && actions.invoke(previous_frame_action) &&
        actions.invoke(previous_frame_action) && playhead_at(248), "Timeline: the frame steps did not reach 248");
    draw(studio);
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline: Play/Pause did not play from 248");
    draw(studio);
    for (std::int64_t number = 249; number <= 250; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number), "Timeline: playback without a loop did not reach frame 250");
    }
    seconds += frame_seconds;
    draw(studio);
    check(playhead_at(250) && !transport.playing(), "Timeline: playback without a loop did not stop on frame 250");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after playback stopped on frame 250");
    check(actions.invoke(loop_action) && transport.loop(), "Timeline: Loop Playback did not turn the loop on again");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle with the loop on again");

    // 6. With the panel collapsed, the timeline shows nothing and playback still moves the cube: each played frame
    // renders the viewport, which is larger now, and from frame 1 to 25 the cube's tint moves as far as its evaluated
    // position projects.
    studio.layout.set_collapsed(ViewArea::Panel, true);
    check(actions.invoke(first_frame_action), "Timeline: First Frame did not run with the panel collapsed");
    draw(studio);
    check(!timeline.canvas() || !timeline.canvas()->element()->IsVisible(true),
        "Timeline: the collapsed panel shows the timeline");
    expect_idle(studio, "Timeline: the studio did not idle with the panel collapsed");
    const auto tint_at_1 = tint_centroid(studio, *view);
    const auto projected_at_1 = projected(*view, shown_pose("cube-1").translation);
    check(actions.invoke(play_pause_action) && transport.playing(),
        "Timeline: Play/Pause did not play with the panel collapsed");
    draw(studio);
    renders = studio.viewport.renderer()->render_count();
    for (std::int64_t number = 2; number <= 25; ++number) {
        seconds += frame_seconds;
        draw(studio);
        check(playhead_at(number) && studio.frame_needed() &&
            studio.viewport.renderer()->render_count() == renders + 1,
            "Timeline: playback with the panel collapsed did not render each frame");
        renders = studio.viewport.renderer()->render_count();
    }
    const auto tint_at_25 = tint_centroid(studio, *view);
    const auto projected_at_25 = projected(*view, shown_pose("cube-1").translation);
    check(tint_at_1 && tint_at_25 && (*tint_at_25)[0] > (*tint_at_1)[0] + 10 &&
        std::abs((*tint_at_25)[0] - (*tint_at_1)[0] - (projected_at_25[0] - projected_at_1[0])) <= 1 &&
        std::abs((*tint_at_25)[1] - (*tint_at_1)[1] - (projected_at_25[1] - projected_at_1[1])) <= 1,
        "Timeline: playback with the panel collapsed did not move the cube as far as its pose projects");
    check(actions.invoke(play_pause_action), "Timeline: Play/Pause did not pause with the panel collapsed");
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after playback with the panel collapsed");
    studio.layout.set_collapsed(ViewArea::Panel, false);
    draw(studio);
    rows = timeline.canvas();
    check(rows && rows->element()->IsVisible(true), "Timeline: the panel did not show the timeline again");
    expect_idle(studio, "Timeline: the studio did not idle with the panel back");

    // 7. A key drag from frame 49 to 61 and a clip drag by 12 frames on the rows, through the content's pointer: each
    // previews while it moves, changes the document once on release, in one undo step, shown in the frame after it.
    const auto x_row = [&](double frame) { return (frame - rows->view().origin.x) * rows->view().scale_x; };
    const auto rows_drag = [&](CanvasPoint from, double frames) {
        const auto item = rows->hit(from);
        check(item.has_value(), "Timeline: a drag starts on no item");
        content_press(studio, canvas_pixel(studio, *rows, from));
        for (int step = 1; step <= 3; ++step) {
            content_move(studio, canvas_pixel(studio, *rows, {from.x + x_row(frames * step / 3) - x_row(0), from.y}));
            draw(studio);
            check(rows->item_bounds("drag/" + *item) && !rows->item_bounds(*item) &&
                write_project(document) == points.back(),
                "Timeline: a drag on the rows did not preview its item without changing the document");
        }
        content_release(studio);
        draw(studio);
    };
    const auto diamond = "keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(49).flicks);
    const auto diamond_bounds = rows->item_bounds(diamond);
    check(diamond_bounds.has_value(), "Timeline: the transform's row shows no diamond at frame 49");
    rows_drag({diamond_bounds->x + diamond_bounds->width / 2, diamond_bounds->y + diamond_bounds->height / 2}, 12);
    check(undo.undo_label() == "Move Keys" && key_frames(document, "translation.x") == std::vector<double>{1, 61} &&
        rows->item_bounds("keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(61).flicks)) &&
        !rows->item_bounds(diamond), "Timeline: a key drag from frame 49 to 61 did not move the key and show it there");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the key drag");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the key drag was not one undo step");
    keep();
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the key drag's redo");
    const auto clip_start = time_of(clip, start_property);
    const auto clip_bounds = rows->item_bounds("clip/" + clip);
    check(clip_bounds.has_value(), "Timeline: the rows show no clip");
    const double clip_left = std::max<double>(clip_bounds->x, 0), clip_right = std::min<double>(clip_bounds->x +
        clip_bounds->width, size_of(*rows).x);
    rows_drag({(clip_left + clip_right) / 2, clip_bounds->y + clip_bounds->height / 2}, 12);
    check(undo.undo_label() == "Move Clips" && time_of(clip, start_property) == clip_start + frame_at_24(12) -
        frame_at_24(0) && key_frames(document, "translation.x") == std::vector<double>{13, 73},
        "Timeline: a clip drag by 12 frames did not move the clip with its keys");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the clip drag");
    check(actions.invoke("edit.undo") && write_project(document) == points.back() && actions.invoke("edit.redo"),
        "Timeline: the clip drag was not one undo step");
    keep();
    draw(studio);
    expect_idle(studio, "Timeline: the studio did not idle after the clip drag's redo");

    // The window's pointer callback routes a move by where it lands, as GlfwInput does, in frames the size of the
    // window: within timeline_clip_edge of the clip's left edge the rows show the horizontal resize cursor, and over the
    // title bar the content loses the pointer. Presses cannot go through the window, because GlfwInput reads a
    // button's place from the system's cursor, which a check must not move.
    int window_width = 0, window_height = 0;
    glfwGetWindowSize(window, &window_width, &window_height);
    const auto window_frame = [&] {
        draw(studio, window_width, window_height);
        for (int frames = 0; frames < 2 && studio.frame_needed(); ++frames) draw(studio, window_width, window_height);
    };
    window_frame();
    rows = timeline.canvas();
    check(rows != nullptr, "Timeline: the timeline shows no rows at the window's size");
    const auto edge = rows->item_bounds("clip/" + clip);
    check(edge && edge->x > 0, "Timeline: the clip's left edge is not in the rows at the window's size");
    const auto near_edge = canvas_pixel(studio, *rows, {edge->x + 1, edge->y + edge->height / 2});
    const auto move = installed(window, glfwSetCursorPosCallback);
    check(move != nullptr, "Timeline: the window has no cursor position callback");
    const auto cursor = [&] {
        const auto* property = rows->element()->GetLocalProperty(Rml::PropertyId::Cursor);
        return property ? property->Get<Rml::String>() : Rml::String();
    };
    move(window, near_edge[0], near_edge[1]);
    window_frame();
    check(cursor() == "ew-resize" && studio.content->GetHoverElement() != nullptr,
        "Timeline: a move through the window to the clip's edge did not reach the rows and show the resize cursor");
    move(window, near_edge[0], 2);
    window_frame();
    check(studio.content->GetHoverElement() == nullptr && write_project(document) == points.back(),
        "Timeline: a move through the window to the title bar left the content under the pointer");
    draw(studio);
    for (int frames = 0; frames < 2 && studio.frame_needed(); ++frames) draw(studio);
    rows = timeline.canvas();
    expect_idle(studio, "Timeline: the studio did not idle back at the check's size");

    // The rows publish the clip and every diamond under their accessible names, and the studio routes their requests
    // to the timeline: Select selects a diamond's keys, and Focus moves item focus to the clip.
    const auto published = timeline_items(studio.accessibility);
    const auto listed = [&](const std::string& item, const std::string& name) {
        return std::find(published.begin(), published.end(), item + "\t" + name) != published.end();
    };
    const auto key_item = "keys/property/" + track + "/cube-1/transform/" + std::to_string(frame_at_24(73).flicks);
    check(listed("clip/" + clip, name_of(studio, clip)) && listed(key_item, "Key at frame 73"),
        "Timeline: the rows do not publish the clip and the diamond at frame 73 under their names");
    const std::string item_prefix = std::string("host/canvas/") + timeline_canvas_id + "/item/";
    check(studio.route_accessibility({AccessibleAction::Select, item_prefix + key_item, ""}),
        "Timeline: the studio did not route Select on a diamond to the timeline");
    draw(studio);
    const auto selected = timeline.selection().objects();
    check(!selected.empty() && std::all_of(selected.begin(), selected.end(), [&](const std::string& id) {
            return document.type(id) == key_type;
        }) && rows->focused_item() == key_item, "Timeline: Select on a diamond did not select its keys");
    check(studio.route_accessibility({AccessibleAction::Focus, item_prefix + "clip/" + clip, ""}),
        "Timeline: the studio did not route Focus on the clip to the timeline");
    draw(studio);
    check(rows->focused_item() == "clip/" + clip && studio.accessibility.focused == item_prefix + "clip/" + clip,
        "Timeline: Focus on the clip did not move item focus to it");
    timeline.selection().clear();
    draw(studio);
    expect_settles(studio, "Timeline: the studio did not idle after the requests");

    // 10. Delete cube-1 takes its channels and keys in the same undo step, and undo brings them back with the frame
    // at 49 as it was.
    go_to_frame(studio, 49);
    draw(studio);
    const auto before_delete = shown_pixels(studio, *view);
    check(actions.invoke(delete_object_operator) && !document.contains("cube-1") &&
        objects_of(document, channel_type).empty() && objects_of(document, key_type).empty() &&
        document.contains(clip) && undo.undo_label() == "Delete Object",
        "Timeline: Delete did not take cube-1 with its channels and keys in one step");
    const auto deleted_text = write_project(document);
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the delete");
    check(actions.invoke("edit.undo") && write_project(document) == points.back(),
        "Timeline: undo did not bring cube-1 and its channels back");
    studio.selection.select("cube-1");
    draw(studio);
    check(shown_pixels(studio, *view) == before_delete, "Timeline: undo did not bring frame 49's pixels back");
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the delete's undo");

    // 11. Undo walks back through every kept edit to the empty document, and redo forward again, each document byte
    // for byte as it was, each shown in the frame after it; the delete is redone last and undone. The undo that takes
    // cube-1 away drops it from the selection, whose count the scene's tick publishes.
    for (auto at = points.size() - 1; at > 0; --at) {
        const auto selected = studio.selection.revision();
        check(actions.invoke("edit.undo") && write_project(document) == points[at - 1],
            "Timeline: undo did not return to the document before an edit");
        draw(studio);
        if (studio.selection.revision() != selected) expect_workbench_follows(studio, "Timeline: an undo left frames to draw");
        else expect_idle(studio, "Timeline: an undo left another frame to draw");
    }
    check(!undo.can_undo() && document.objects().empty() && timeline.sequence().empty(),
        "Timeline: undo did not reach the empty document");
    for (std::size_t at = 1; at < points.size(); ++at) {
        check(actions.invoke("edit.redo") && write_project(document) == points[at],
            "Timeline: redo did not return to the document after an edit");
        draw(studio);
        expect_idle(studio, "Timeline: a redo left another frame to draw");
    }
    check(timeline.sequence() == sequence && actions.invoke("edit.redo") && write_project(document) == deleted_text &&
        !undo.can_redo() && actions.invoke("edit.undo") && write_project(document) == points.back(),
        "Timeline: redo did not reach the delete, or its undo the last edit");
    studio.selection.select("cube-1");
    view->camera() = camera;
    draw(studio);
    expect_workbench_follows(studio, "Timeline: the studio did not idle after the step");
}

// Timeline files. The scenario's document saves, through Ctrl+S's question, as format 2 with the sequence, its
// references and its times, and Ctrl+O's question opens it again while the timeline plays: the same bytes, the same
// poses at the same frames, the same clips and keys in the rows and the same pixels at frame 25, with the timeline on
// the first sequence at its start, paused. The title's unsaved mark follows each step. New while the timeline plays,
// holds a selection and drags a clip leaves no sequence, "No sequence yet.", a paused timeline, an empty timeline
// selection, no undo step and an idle studio.
void check_timeline_files(Studio& studio, GLFWwindow* window, double& seconds) {
    auto& actions = studio.actions;
    auto& timeline = studio.timeline;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    const auto& evaluated = studio.evaluated;
    const auto& transport = timeline.transport();
    constexpr int ctrl = GLFW_MOD_CONTROL;
    TemporaryDirectory directory(studio);
    const WorkingDirectory working(directory.path);
    const auto sequence = timeline.sequence();
    auto* view = studio.viewport.view();
    check(!sequence.empty() && view && studio.path.empty() && undo.modified() &&
        shows_title(studio, window, std::string(unsaved_marker) + "Untitled"),
        "Timeline files: the scenario's document is not an unsaved, untitled one with a sequence");

    // What the document shows: poses at frames across the keys and the clip's ends, the rows' published items and
    // the viewport's pixels at frame 25.
    const auto poses = [&] {
        std::vector<Transform> found;
        for (const std::int64_t number : {1, 13, 25, 49, 61, 73, 100, 250}) {
            go_to_frame(studio, number);
            const auto* value = evaluated.get("cube-1", object_transform_property);
            check(value && std::holds_alternative<Transform>(*value), "Timeline files: cube-1 shows no transform");
            found.push_back(std::get<Transform>(*value));
        }
        return found;
    };
    const auto picture = [&] {
        studio.selection.select("cube-1");
        go_to_frame(studio, 25);
        draw(studio);
        expect_workbench_follows(studio, "Timeline files: the studio did not idle on frame 25");
        return std::make_pair(timeline_items(studio.accessibility), shown_pixels(studio, *view));
    };
    const auto saved_poses = poses();
    const auto saved_picture = picture();
    const auto saved_text = write_project(document);
    const Document saved_document(document);

    // Ctrl+S on an untitled document asks for a path, and the answer saves format 2 with references and times.
    ask_with(studio, GLFW_KEY_S, ctrl, "Timeline files: Ctrl+S did not ask for a path");
    retype(studio, U"timeline");
    finish_file_job(studio, "Timeline files: the save did not complete");
    const auto file = directory.path / "timeline.rvis-project";
    std::ifstream stream(file, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    stream.close();
    check(text == saved_text && text.find("\"version\": 2") != std::string::npos &&
        text.find("\"ref\"") != std::string::npos && text.find("\"time\"") != std::string::npos,
        "Timeline files: the saved file does not hold the document in format 2 with references and times");
    draw(studio);
    check(!undo.modified() && studio.path == file && shows_title(studio, window, "timeline"),
        "Timeline files: the title after the save does not show the file without the unsaved mark");
    expect_idle(studio, "Timeline files: the studio did not idle after the save");

    // An edit marks the title, and its undo takes the mark away.
    check(bool(studio.operators.run(rename_object_operator, {{"object", sequence}, {"name", std::string("Shot")}})),
        "Timeline files: the sequence was not renamed");
    draw(studio);
    check(shows_title(studio, window, std::string(unsaved_marker) + "timeline"),
        "Timeline files: an edit did not put the unsaved mark in the title");
    check(actions.invoke("edit.undo"), "Timeline files: undo did not run");
    draw(studio);
    check(shows_title(studio, window, "timeline"), "Timeline files: undo did not take the unsaved mark away");

    // Ctrl+O while the timeline plays opens the file: the same document, on the first sequence at its start, paused.
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline files: Play/Pause did not play");
    draw(studio);
    seconds += 1.0 / 24;
    draw(studio);
    ask_with(studio, GLFW_KEY_O, ctrl, "Timeline files: Ctrl+O did not ask for a path");
    retype(studio, U"timeline.rvis-project");
    finish_file_job(studio, "Timeline files: the load did not complete");
    check(same_document(document, saved_document),
        "Timeline files: the opened file does not hold every object and value of the saved document");
    check(write_project(document) == saved_text && studio.path == file && !undo.can_undo() && !undo.modified() &&
        timeline.sequence() == sequence && !transport.playing() &&
        transport.playhead() == frame_at_24(1) && evaluated.time() == frame_at_24(1) && timeline.selection().empty(),
        "Timeline files: the opened file is not the saved document on its first sequence's start, paused");
    draw(studio);
    check(shows_title(studio, window, "timeline"), "Timeline files: the opened file's title is not its name");
    expect_settles(studio, "Timeline files: the studio did not idle after the load");
    check(poses() == saved_poses, "Timeline files: the opened file does not show the saved poses at the same frames");
    const auto opened_picture = picture();
    check(opened_picture.first == saved_picture.first,
        "Timeline files: the rows of the opened file do not show the saved clips and keys");
    check(opened_picture.second == saved_picture.second,
        "Timeline files: the opened file does not draw frame 25 as the saved document did");

    // New while the timeline plays, with the clip selected and dragged: the empty document, without a sequence.
    auto* rows = timeline.canvas();
    check(rows != nullptr, "Timeline files: the timeline shows no rows");
    std::string clip;
    for (const auto& id : document.objects())
        if (document.type(id) == clip_type) clip = id;
    const auto clip_bounds = rows->item_bounds("clip/" + clip);
    check(clip_bounds.has_value(), "Timeline files: the rows show no clip");
    const CanvasPoint on_clip{std::max<double>(clip_bounds->x, 0) + 40, clip_bounds->y + clip_bounds->height / 2};
    check(actions.invoke(play_pause_action) && transport.playing(), "Timeline files: Play/Pause did not play");
    draw(studio);
    canvas_click(studio, *rows, on_clip);
    seconds += 1.0 / 24;
    draw(studio);
    check(timeline.selection().objects() == std::vector<std::string>{clip} && transport.playing(),
        "Timeline files: a click on the clip did not select it while playing");
    content_press(studio, canvas_pixel(studio, *rows, on_clip));
    for (const double moved : {10.0, 30.0}) {
        content_move(studio, canvas_pixel(studio, *rows, {on_clip.x + moved, on_clip.y}));
        seconds += 1.0 / 24;
        draw(studio);
    }
    const auto dragged = rows->item_bounds("drag/clip/" + clip);
    check(dragged && dragged->x > clip_bounds->x + 20 && !rows->item_bounds("clip/" + clip) &&
        write_project(document) == saved_text && transport.playing(),
        "Timeline files: the clip drag did not preview its move without a change while playing");
    check(studio.shortcut(GLFW_KEY_N, GLFW_PRESS, ctrl) && document.objects().empty() && studio.path.empty(),
        "Timeline files: Ctrl+N on the saved document did not empty it");
    content_release(studio);
    draw(studio);
    auto* empty = content_document(studio).GetElementById("timeline-empty");
    check(timeline.sequence().empty() && !transport.playing() && timeline.selection().empty() && !undo.can_undo() &&
        transport.playhead() == frame_at_24(1) && empty && empty->IsVisible(true) &&
        shown_text(*empty).find("No sequence yet.") != std::string::npos,
        "Timeline files: New while playing, selecting and dragging left a sequence, playback, a selection or a step");
    check(shows_title(studio, window, "Untitled"), "Timeline files: New did not show Untitled");
    expect_settles(studio, "Timeline files: the studio did not idle after New");
    seconds += 1.0 / 24;
    check(idles(studio), "Timeline files: the clock moved the new document's timeline");
    studio.selection.clear();
}

void run_steps(Studio& studio, GLFWwindow* window, std::vector<std::string>& logged, double& seconds) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_shift = GLFW_MOD_CONTROL | GLFW_MOD_SHIFT;

    check_idle(studio, window);

    // 1. Empty. The empty Outliner's Add Cube action runs object.add, which is then undone.
    draw(studio);
    check(outliner_snapshot(document).state == CollectionState::Empty, "Empty: the Outliner is not empty");
    check(shows_empty_message(studio), "Empty: the Properties pane does not show its empty message");
    const auto add_cube = workbench.bounds(collection_empty_action_id(outliner_view, outliner_view));
    check(add_cube.width > 0 && add_cube.height > 0, "Empty: the Outliner shows no Add Cube action");
    click(studio, add_cube);
    check(document.contains("cube-1"), "Empty: the Outliner's Add Cube action added no cube");
    check(actions.invoke("edit.undo") && document.objects().empty(), "Empty: undo did not remove the added cube");

    // 2. Add and select. The Properties pane rebuilds for the new selection.
    check(actions.invoke(add_object_operator) && document.contains("cube-1"),
        "Add and select: object.add did not create cube-1");
    draw(studio);
    const auto outliner = workbench.collection_bounds(outliner_view);
    check(outliner.width > 0 && outliner.height > 0, "Add and select: the Outliner is not placed");
    click(studio, outliner.x + 20, outliner.y + 12);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} && studio.selection.primary() == "cube-1",
        "Add and select: clicking the first Outliner row did not select cube-1");
    // The click's frame placed the Properties pane before its dispatch changed the selection, so it asks for the
    // frame that rebuilds the pane.
    check(studio.frame_needed(), "Add and select: the selection change did not ask for the frame that shows it");
    draw(studio);
    check(visible_field(studio, "inspector-name", "Cube 1"),
        "Add and select: the Properties pane did not rebuild for cube-1");

    // 3. Viewport pixels. The frame shows the view's texture where the view is, without a copy.
    auto* view = studio.viewport.view();
    check(view && view->element() && view->texture(), "Viewport pixels: the viewport has no view");
    const auto centre = project(*view, {});
    const auto texel = read(studio, view->texture(), centre);
    check(shows_object(studio, texel), "Viewport pixels: cube-1's projected centre is background");
    check(near(frame_pixel(studio, composited(studio, centre)), texel, 2),
        "Viewport pixels: the frame does not show the view's texel at the view's origin plus the texel");
    check(composited_line(studio, *view, centre[1], true) && composited_line(studio, *view, centre[0], false),
        "Viewport pixels: the frame does not show the row and column through cube-1 texel for texel");

    // 4. Drag. Each Ctrl+drag is one undo step.
    auto& surface = *view->element();
    ctrl_drag(surface, composited(studio, centre), 120);
    const auto moved = transform_of(studio, "cube-1");
    check(moved.translation.x > 0 && undo.undo_label() == "Set Transform",
        "Drag: Ctrl+drag did not move cube-1 through object.set_transform");
    draw(studio);
    check(background(studio, read(studio, view->texture(), centre)), "Drag: the old centre pixel is not background");
    check(shows_object(studio, read(studio, view->texture(), project(*view, moved.translation))),
        "Drag: the new projected centre is background");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == Transform{},
        "Drag: Ctrl+Z (edit.undo) did not restore Transform{}");
    draw(studio);
    check(near(read(studio, view->texture(), centre), texel, 2), "Drag: undo did not restore the old centre pixel");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl_shift) && transform_of(studio, "cube-1") == moved,
        "Drag: Ctrl+Shift+Z (edit.redo) did not move cube-1 again");
    draw(studio);
    // The second drag brings the cube back, so it stays in view at every frame size below.
    ctrl_drag(surface, composited(studio, project(*view, moved.translation)), -120);
    const auto twice = transform_of(studio, "cube-1");
    // The toolbar's Undo and Redo buttons run edit.undo and edit.redo. A button takes its state from the frame's
    // update.
    click(studio, workbench.bounds("edit.undo"));
    check(twice != moved && transform_of(studio, "cube-1") == moved,
        "Drag: a second Ctrl+drag did not add a second undo step, or the toolbar's Undo did not undo it");
    draw(studio);
    click(studio, workbench.bounds("edit.redo"));
    check(transform_of(studio, "cube-1") == twice, "Drag: the toolbar's Redo did not redo the second Ctrl+drag");

    // 5. Rename through Properties. Enter commits the name, and the Outliner draws its row again.
    workbench.input({-1, -1}, &studio.layout);
    draw(studio);
    const auto row = workbench.bounds(collection_control_id(outliner_view, "cube-1", outliner_view));
    check(row.width > 0 && row.height > 0, "Rename: the Outliner shows no row for cube-1");
    const auto row_before = frame_pixels(studio, row);
    auto* name = field(studio, "inspector-name");
    check(name, "Rename: the Properties pane has no name field");
    press_enter(*name, "Box");
    check(name_of(studio, "cube-1") == "Box" && undo.undo_label() == "Rename Object",
        "Rename: Enter in the name field did not rename cube-1");
    draw(studio);
    const auto rows = outliner_snapshot(document).rows;
    check(rows.size() == 1 && rows.front().title == "Box" && frame_pixels(studio, row) != row_before,
        "Rename: the Outliner row title does not read Box");

    // The pane commits an edited field when it loses focus, as one undo step.
    auto* location = field(studio, "inspector-location-y");
    check(location && location->Focus(), "Properties pane: the Location Y field did not take focus");
    location->SetValue("0.5");
    location->Blur();
    check(transform_of(studio, "cube-1").translation.y == 0.5 && undo.undo_label() == "Set Transform",
        "Properties pane: leaving the edited Location Y field did not commit it");
    // The status bar's last-operator item runs edit.undo.
    draw(studio);
    click(studio, workbench.bounds(status_control_id("studio.last-operator")));
    check(transform_of(studio, "cube-1") == twice && undo.undo_label() == "Rename Object",
        "Properties pane: the committed field was not one undo step, or the status bar item did not undo it");

    // Ctrl+Z while a field has focus. The focused field shows the undone value, so leaving it commits nothing and the
    // redo step stays.
    auto* location_x = field(studio, "inspector-location-x");
    check(location_x && location_x->Focus(), "Undo with focus: the Location X field did not take focus");
    press_enter(*location_x, "2.5");
    check(transform_of(studio, "cube-1").translation.x == 2.5, "Undo with focus: Enter did not commit Location X");
    draw(studio);
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice,
        "Undo with focus: Ctrl+Z did not undo the committed Location X");
    draw(studio);
    location_x->Blur();
    check(transform_of(studio, "cube-1") == twice && undo.can_redo(),
        "Undo with focus: leaving the field committed its old text again and dropped the redo step");
    check(location_x->GetValue() == draft_of(studio, "cube-1", "inspector-location-x"),
        "Undo with focus: the field does not show the undone Location X");
    // The window's key callback reaches the same shortcuts through the input router.
    const auto key = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, key);
    check(key != nullptr, "Keys: the window has no key callback");
    key(window, GLFW_KEY_Z, 0, GLFW_PRESS, ctrl_shift);
    key(window, GLFW_KEY_Z, 0, GLFW_RELEASE, ctrl_shift);
    check(transform_of(studio, "cube-1").translation.x == 2.5, "Keys: Ctrl+Shift+Z from the window did not redo");
    key(window, GLFW_KEY_Z, 0, GLFW_PRESS, ctrl);
    key(window, GLFW_KEY_Z, 0, GLFW_RELEASE, ctrl);
    check(transform_of(studio, "cube-1") == twice, "Keys: Ctrl+Z from the window did not undo");
    draw(studio);

    // Collapsing the secondary side bar hides the pane, and showing it again shows the same form.
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, true);
    draw(studio);
    name = field(studio, "inspector-name");
    check(name && !name->IsVisible(true), "Properties pane: collapsing its side bar did not hide the pane");
    studio.layout.set_collapsed(ViewArea::SecondarySideBar, false);
    draw(studio);
    check(visible_field(studio, "inspector-name", "Box"),
        "Properties pane: showing its side bar did not show the pane");

    // 6. Palette. The command center opens it over the palette surface.
    const auto listed = actions.actions_at("palette");
    check(std::all_of(palette_actions.begin(), palette_actions.end(),
        [&](const char* id) { return palette_lists(listed, id); }),
        "Palette: the palette surface lacks an edit, object or selection action");
    const auto palette_button = workbench.bounds(command_center_control(CommandCenterAction::CommandPalette));
    check(palette_button.width > 0 && palette_button.height > 0, "Palette: the command center has no palette button");
    click(studio, palette_button);
    check(workbench.quick_pick_open(), "Palette: the command center did not open the Command Palette");
    check(std::all_of(palette_actions.begin(), palette_actions.end(),
        [&](const char* id) { return workbench.quick_pick_bounds(id).height > 0; }),
        "Palette: the Command Palette does not show every edit, object and selection action");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open(), "Palette: Escape did not close the Command Palette");

    // 7. High-DPI pass. The view texture has one texel per framebuffer pixel of its body, which is sized in framebuffer
    // pixels, and the frame shows it texel for texel across the whole view.
    draw(studio, 800, 600, 2);
    // The view's body is the editor area below its tab strip.
    const auto strip = workbench.view_header_bounds("workbench.editors.0");
    check(strip.height > 0 && view->texture_width() == std::lround(studio.view_bounds.width * 2) &&
        view->texture_height() == std::lround((studio.view_bounds.height - strip.height) * 2),
        "High-DPI: the view texture is not round(body x 2), the editor area below the tab strip at scale 2");
    check(studio.content->GetDensityIndependentPixelRatio() == 2,
        "High-DPI: the content document does not measure dp at the framebuffer scale");
    const auto sharp_centre = project(*view, twice.translation);
    check(composited_line(studio, *view, sharp_centre[1], true) &&
        composited_line(studio, *view, sharp_centre[0], false),
        "High-DPI: the frame does not show the row and column through cube-1 texel for texel");
    draw(studio);

    // 8. Delete, from the Command Palette that Ctrl+Shift+P opens with the selected object as its item.
    const auto last = project(*view, twice.translation);
    check(inside(*view, last) && shows_object(studio, read(studio, view->texture(), last)),
        "Delete: cube-1 is not drawn before the delete");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, ctrl_shift) && workbench.quick_pick_open(),
        "Delete: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Delete"});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(!document.contains("cube-1") && studio.selection.empty() && !workbench.quick_pick_open(),
        "Delete: Delete Object from the palette did not delete cube-1 and clear the selection");
    draw(studio);
    check(shows_empty_message(studio), "Delete: the Properties pane does not show its empty message");
    check(background(studio, read(studio, view->texture(), last)), "Delete: cube-1's centre pixel is not background");
    check(actions.invoke("edit.undo") && document.contains("cube-1") && name_of(studio, "cube-1") == "Box",
        "Delete: undo did not restore cube-1");
    draw(studio);
    check(shows_object(studio, read(studio, view->texture(), last)), "Delete: the restored cube-1 is not drawn");
    // Selection is view state, so undo does not restore it, and the Outliner follows the empty selection.
    check(studio.selection.empty() && workbench.collection_selection(outliner_view).empty() && selected_rows().empty(),
        "Delete: the Outliner highlights a row without a selection");

    // Detaching the inspector removes its views and its pane, and attaching it again restores them.
    // Only attached modules are ticked.
    studio.detach(studio.inspector);
    check(!studio.layout.has_view(outliner_view) && !studio.layout.has_view(properties_view) &&
        !field(studio, "inspector-name") && !shows_empty_message(studio),
        "Detach: the inspector left its views or its pane behind");
    check(std::find(studio.attached.begin(), studio.attached.end(), &studio.inspector) == studio.attached.end(),
        "Detach: the studio still ticks the detached inspector");
    draw(studio);
    studio.attach(studio.inspector);
    draw(studio);
    check(studio.layout.has_view(properties_view) && shows_empty_message(studio),
        "Detach: attaching the inspector again did not restore its pane");

    // 9. Multi-select. A Ctrl+click on the second Outliner row adds cube-2 to the selection, both rows show as
    // selected in the frame that handles the click and both cubes show the selected tint. A plain click on the first
    // row selects only cube-1 again.
    check(actions.invoke(add_object_operator) && document.contains("cube-2"),
        "Multi-select: object.add did not create cube-2");
    Transform beside;
    beside.translation = {twice.translation.x + 2, twice.translation.y, twice.translation.z};
    const OperatorParams params{{"object", std::string("cube-2")}, {"transform", beside}};
    check(bool(studio.operators.run(set_transform_operator, params)),
        "Multi-select: cube-2 did not move beside cube-1");
    draw(studio);
    const auto first_row = workbench.bounds(collection_control_id(outliner_view, "cube-1", outliner_view));
    const auto second_row = workbench.bounds(collection_control_id(outliner_view, "cube-2", outliner_view));
    check(first_row.height > 0 && second_row.height > 0, "Multi-select: the Outliner does not show both rows");
    click_row(studio, first_row);
    click_row(studio, second_row, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2", "Multi-select: a Ctrl+click on the second row did not add cube-2");
    draw(studio);
    check(selected_rows() == std::vector<std::string>{"Box, cube", "Cube 2, cube"},
        "Multi-select: the Outliner does not show both rows as selected");
    const auto first_cube = project(*view, twice.translation), second_cube = project(*view, beside.translation);
    check(inside(*view, first_cube) && inside(*view, second_cube), "Multi-select: a cube is outside the view");
    check(tinted(read(studio, view->texture(), first_cube)) && tinted(read(studio, view->texture(), second_cube)),
        "Multi-select: the two selected cubes do not both show the selected tint");
    click_row(studio, first_row);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"} && studio.selection.primary() == "cube-1",
        "Multi-select: a plain click on the first row did not select cube-1 alone");
    draw(studio);
    check(selected_rows() == std::vector<std::string>{"Box, cube"} &&
        tinted(read(studio, view->texture(), first_cube)) && !tinted(read(studio, view->texture(), second_cube)),
        "Multi-select: the Outliner or the viewport still shows cube-2 as selected");
    // Shift selects the rows from the anchor, the row of the last plain or Ctrl click, to the clicked one, which
    // becomes the primary.
    click_row(studio, second_row, false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2", "Multi-select: a Shift+click on the second row did not select both");
    click_row(studio, first_row);
    check(studio.selection.objects() == std::vector<std::string>{"cube-1"},
        "Multi-select: a plain click after a Shift+click did not select cube-1 alone");
    // Select All and Clear Selection come from the scene module. Clear Selection follows scene.selectionCount, which
    // the scene's tick publishes, and no module asks for another frame.
    check(actions.invoke(select_all_action) &&
        studio.selection.objects() == std::vector<std::string>{"cube-1", "cube-2"} &&
        studio.selection.primary() == "cube-2",
        "Multi-select: Select All did not select both cubes with cube-2 as the primary");
    draw(studio);
    check(!studio.frame_requested && studio.keys.get(selection_count_key) == ContextValue{2.0} &&
        actions.status(clear_selection_action).enabled,
        "Multi-select: the scene's tick did not publish a count of 2 or asked for another frame");
    // A document change with both selected rebuilds the Outliner's rows, and the frame that shows it highlights both
    // rows in its own pixels, so the loop can wait on it.
    const auto outliner_rows = workbench.collection_bounds(outliner_view);
    check(bool(studio.operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Cube Two")}})),
        "Multi-select: cube-2 was not renamed");
    draw_once(studio);
    const auto settled = frame_pixels(studio, outliner_rows);
    check(selected_rows() == std::vector<std::string>{"Box, cube", "Cube Two, cube"} && idles(studio),
        "Multi-select: the renamed rows do not both show as selected, or the frame did not idle");
    draw_once(studio);
    check(frame_pixels(studio, outliner_rows) == settled,
        "Multi-select: the Outliner's rows after a document change showed the selection only in a later frame");
    check(bool(studio.operators.run(rename_object_operator,
        {{"object", std::string("cube-2")}, {"name", std::string("Cube 2")}})),
        "Multi-select: cube-2 did not get its name back");
    draw(studio);
    expect_idle(studio, "Multi-select: the studio did not idle with both cubes selected");
    check(actions.invoke(clear_selection_action) && studio.selection.empty(),
        "Multi-select: Clear Selection did not clear the selection");
    draw(studio);
    check(selected_rows().empty() && !actions.status(clear_selection_action).enabled,
        "Multi-select: an empty selection left a highlighted row or Clear Selection enabled");

    // Color. object.set_color colors every selected object in one undo step, and the viewport draws each object's
    // own color once it is no longer selected.
    const auto red = [](const Pixel& pixel) { return pixel[0] > pixel[1] + 30 && pixel[0] > pixel[2] + 30; };
    const auto grey = [](const Pixel& pixel) { return pixel[0] == pixel[1] && pixel[1] == pixel[2]; };
    check(actions.invoke(select_all_action) &&
        bool(studio.operators.run(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}})) &&
        undo.undo_label() == "Set Color", "Color: object.set_color did not color the selection as one step");
    // Clear Selection follows scene.selectionCount, which the frame's tick publishes.
    draw(studio);
    check(actions.invoke(clear_selection_action), "Color: Clear Selection did not run");
    draw(studio);
    check(red(read(studio, view->texture(), first_cube)) && red(read(studio, view->texture(), second_cube)),
        "Color: the viewport does not draw both cubes red");
    check(actions.invoke("edit.undo"), "Color: undo did not run");
    draw(studio);
    check(grey(read(studio, view->texture(), first_cube)) && grey(read(studio, view->texture(), second_cube)),
        "Color: undo did not draw both cubes in the default color again");

    // Multi-edit. With both cubes selected, Properties shows Mixed for their differing Location X and disables the
    // name. Enter on 3 moves both cubes in one undo step, and one Ctrl+Z moves both back.
    check(actions.invoke(select_all_action), "Multi-edit: Select All did not run");
    draw(studio);
    auto* shared_x = field(studio, "inspector-location-x");
    auto* shared_name = field(studio, "inspector-name");
    check(shared_x && shared_x->IsVisible(true) && shared_x->GetValue().empty() &&
        shared_x->GetAttribute<Rml::String>("placeholder", "") == "Mixed",
        "Multi-edit: the differing Location X of two cubes does not show Mixed");
    check(shared_name && shared_name->IsDisabled(), "Multi-edit: the name field is enabled for two objects");
    // The camera backs off for this step, so x = 3 stays in the narrow view.
    const auto camera = view->camera();
    view->camera().zoom(-6);
    draw(studio);
    const Vec3 first_moved{3, twice.translation.y, twice.translation.z};
    const Vec3 second_moved{3, beside.translation.y, beside.translation.z};
    const auto first_from = project(*view, twice.translation), second_from = project(*view, beside.translation);
    const auto moved_to = project(*view, first_moved);
    check(inside(*view, first_from) && inside(*view, second_from) && inside(*view, moved_to) &&
        shows_object(studio, read(studio, view->texture(), first_from)) &&
        shows_object(studio, read(studio, view->texture(), second_from)) &&
        background(studio, read(studio, view->texture(), moved_to)),
        "Multi-edit: the view does not show both cubes and x = 3 empty before the edit");
    press_enter(*shared_x, "3");
    check(transform_of(studio, "cube-1").translation == first_moved &&
        transform_of(studio, "cube-2").translation == second_moved && undo.undo_label() == "Set Transform",
        "Multi-edit: Enter on Location X did not set x = 3 on both cubes through object.set_transform");
    draw(studio);
    check(background(studio, read(studio, view->texture(), first_from)) &&
        background(studio, read(studio, view->texture(), second_from)) &&
        shows_object(studio, read(studio, view->texture(), moved_to)),
        "Multi-edit: the viewport does not show both cubes moved to x = 3");
    check(shared_x->GetValue() == "3" && shared_x->GetAttribute<Rml::String>("placeholder", "").empty(),
        "Multi-edit: Location X does not show the shared 3");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice &&
        transform_of(studio, "cube-2").translation == beside.translation,
        "Multi-edit: one Ctrl+Z did not move both cubes back");
    draw(studio);
    check(shows_object(studio, read(studio, view->texture(), first_from)) &&
        shows_object(studio, read(studio, view->texture(), second_from)) &&
        background(studio, read(studio, view->texture(), moved_to)) && shared_x->GetValue().empty() &&
        shared_x->GetAttribute<Rml::String>("placeholder", "") == "Mixed",
        "Multi-edit: after the undo the viewport or Location X does not show both cubes back in place");
    view->camera() = camera;
    // A draft left in a field when another Outliner row is clicked commits to the objects it was typed for, as leaving
    // the field does, never to the new selection, and the pane then shows the new selection.
    studio.selection.select("cube-1");
    draw(studio);
    auto* pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Multi-edit: Location X did not take focus");
    pending->SetValue("7");
    const auto steps_label = std::string(undo.undo_label());
    click_row(studio, outliner_bounds(studio, "cube-2"));
    expect_settles(studio, "Multi-edit: the studio did not settle after a click committed a draft");
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"} &&
        transform_of(studio, "cube-1").translation == Vec3{7, twice.translation.y, twice.translation.z} &&
        transform_of(studio, "cube-2").translation == beside.translation && undo.undo_label() == "Set Transform",
        "Multi-edit: a draft typed for cube-1 was not committed to cube-1 when another Outliner row was clicked");
    check(visible_field(studio, "inspector-location-x", draft_of(studio, "cube-2", "inspector-location-x")) &&
        visible_field(studio, "inspector-name", "Cube 2"), "Multi-edit: the pane does not show cube-2 alone");
    check(studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, ctrl) && transform_of(studio, "cube-1") == twice &&
        undo.undo_label() == steps_label && undo.can_redo(), "Multi-edit: one Ctrl+Z did not undo the draft's commit");
    draw(studio);
    // A refused draft shows its reason as the alert and changes nothing, and the pane still shows the new selection.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    draw(studio);
    pending = field(studio, "inspector-location-x");
    check(pending && pending->Focus(), "Multi-edit: Location X did not take focus again");
    pending->SetValue("abc");
    click_row(studio, outliner_bounds(studio, "cube-2"));
    draw(studio);
    draw(studio);
    check(shows_alert(studio, "Enter a finite number.") && transform_of(studio, "cube-1") == twice &&
        undo.undo_label() == steps_label && undo.can_redo(),
        "Multi-edit: a refused draft did not show its reason, or changed the document");
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"} &&
        visible_field(studio, "inspector-location-x", draft_of(studio, "cube-2", "inspector-location-x")),
        "Multi-edit: the pane does not show cube-2 after a refused draft");
    studio.alert.clear();
    // Leaving an unchanged color field commits nothing, so the stored color is not rounded to its text.
    auto* color = field(studio, "inspector-color");
    check(color && color->Focus(), "Multi-edit: the color field did not take focus");
    color->Blur();
    const auto* stored = studio.document.get("cube-2", object_color_property);
    check(stored && std::get<DocumentColor>(*stored) == default_object_color && undo.undo_label() == steps_label &&
        undo.can_redo(), "Multi-edit: leaving the unchanged color field committed it");
    check(actions.invoke(clear_selection_action), "Multi-edit: Clear Selection did not run");
    draw(studio);

    check_viewport_selection(studio, twice.translation, beside.translation);
    check_title_bar(studio);
    check_menus(studio, window);
    check_theme(studio);

    // Anchor. Deleting the anchor's object forgets the anchor, so a new object that reuses its ID is no anchor and
    // a Shift+click after it selects the clicked row alone.
    click_row(studio, outliner_bounds(studio, "cube-1"));
    check(bool(studio.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})) &&
        actions.invoke(add_object_operator) && document.contains("cube-1"),
        "Anchor: cube-1 was not deleted and added again");
    draw(studio);
    click_row(studio, outliner_bounds(studio, "cube-2"), false, true);
    check(studio.selection.objects() == std::vector<std::string>{"cube-2"},
        "Anchor: a Shift+click ranged from the anchor of a deleted object whose ID came back");

    check_editor_tab(studio, window);
    check_anchor_after_undo(studio);
    check_anchor_after_delete(studio);
    check_anchor_with_a_foreign_id(studio);
    check_unchanged_selection_keeps_the_draft(studio);
    check_registry_change(studio);
    check_evaluated_properties(studio);
    expect_settles(studio, "Evaluated: lending the studio's own view again left frames to draw");
    check_time_redraws(studio);
    check_driven_drag(studio);
    check_hierarchy(studio);
    check_replace(studio);
    check_prompt(studio, logged);
    check_failures(studio, logged);
    check_toolbar_keys(studio);
    check_detached_refusals(studio);
    check_animation(studio, window, logged);
    check_timeline(studio, window, seconds);
    check_timeline_files(studio, window, seconds);
    check_key_buttons(studio, window, logged);
    check_key_pane(studio, logged);
    check_select_all_drag(studio);
    check_files(studio, window, logged);
    check_timeline_view(studio, window, seconds);
    check_strip_drafts(studio, window);
    check_timeline_menus(studio, window);

    // Canonical types & ephemeral live stream rendering inside Studio's Dawn viewport.
    {
        auto* view = studio.viewport.view();
        check(view && view->element(), "Canonical: viewport view missing");
        const auto saved_camera = view->camera();
        ViewportCamera cam;
        cam.target = {100.0, 0.0, 0.0};
        cam.yaw_degrees = 0.0;
        cam.pitch_degrees = 0.0;
        cam.distance = 8.0;
        view->camera() = cam;

        const auto make_blob = [](const auto& vec, BlobDType dtype, std::vector<std::uint64_t> shape) {
            std::vector<std::uint8_t> bytes(vec.size() * sizeof(vec[0]));
            if (!bytes.empty()) std::memcpy(bytes.data(), vec.data(), bytes.size());
            return Blob::from_bytes(std::move(bytes), dtype, std::move(shape));
        };

        const auto verts = make_blob(std::vector<float>{
            -1.f, -1.f, 0.f,  1.f, -1.f, 0.f,  1.f, 1.f, 0.f,  -1.f, 1.f, 0.f,
        }, BlobDType::Float32, {4, 3});
        const auto faces = make_blob(std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3}, BlobDType::UInt32, {2, 3});
        const auto pc_pts = make_blob(std::vector<float>{2.5f, 0.f, 0.f}, BlobDType::Float32, {1, 3});
        const auto sp_center = make_blob(std::vector<float>{-2.5f, 0.f, 0.f}, BlobDType::Float32, {1, 3});
        const auto sp_rgb = make_blob(std::vector<float>{0.1f, 0.9f, 0.2f}, BlobDType::Float32, {1, 3});
        const auto sp_op = make_blob(std::vector<float>{0.9f}, BlobDType::Float32, {1});
        const auto sp_cov = make_blob(std::vector<float>{0.1f, 0.f, 0.f, 0.1f, 0.f, 0.1f},
            BlobDType::Float32, {1, 6});

        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-mesh")},
            {"type", std::string(mesh_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"vertices", verts},
            {"faces", faces},
            {object_color_property, DocumentColor{0.9, 0.2, 0.2, 1.0}},
        })), "Canonical: scene.add_object failed for mesh");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-pc")},
            {"type", std::string(point_cloud_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"points", pc_pts},
            {"point_size", 0.5},
        })), "Canonical: scene.add_object failed for point_cloud");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-splat")},
            {"type", std::string(gaussian_splats_object_type)},
            {"transform", Transform{{100.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}},
            {"centers", sp_center},
            {"rgbs", sp_rgb},
            {"opacities", sp_op},
            {"covariances", sp_cov},
        })), "Canonical: scene.add_object failed for gaussian_splats");
        check(bool(studio.operators.run(scene_add_object_operator, {
            {"id", std::string("check-light")},
            {"type", std::string(light_directional_type)},
            {"transform", Transform{{0.0, 0.0, 5.0}, {0, 0, 0}, {1, 1, 1}}},
            {object_color_property, DocumentColor{1.0, 1.0, 1.0, 1.0}},
            {"intensity", 1.0},
        })), "Canonical: scene.add_object failed for light_directional");

        draw(studio);
        const Position mesh_px = project(*view, {100.0, 0.0, 0.0});
        const Pixel before = read(studio, view->texture(), mesh_px);
        check(before[0] > before[1] + 50, "Canonical: red mesh did not render in Studio viewport");

        const auto undo_before = studio.undo.state();
        check(studio.set_stream_override("check-mesh", object_transform_property,
            Transform{{103.0, 0.0, 0.0}, {0, 0, 0}, {1, 1, 1}}), "Canonical: stream override failed");
        draw(studio);
        const Position moved_px = project(*view, {103.0, 0.0, 0.0});
        check(background(studio, read(studio, view->texture(), mesh_px)),
            "Canonical: streamed transform did not move mesh away from old center");
        const Pixel after = read(studio, view->texture(), moved_px);
        check(after[0] > after[1] + 50, "Canonical: streamed mesh did not render at new position");
        check(studio.undo.state() == undo_before, "Canonical: stream override touched UndoStack");

        studio.clear_all_stream_overrides();
        for (const char* oid : {"check-light", "check-splat", "check-pc", "check-mesh"}) {
            check(bool(studio.operators.run(delete_object_operator, {{"object", std::string(oid)}})),
                "Canonical: cleanup delete failed");
        }
        view->camera() = saved_camera;
        draw(studio);
    }

    // 16. Errors.
    const auto errors = studio.gpu.take_errors();
    if (!errors.empty()) throw std::runtime_error("Errors: the device reported " + errors.front());
}

// Records, for a check after the studio is gone, the order in which its teardown destroys the panes that its modules
// put in the content and the content context itself. Each module's detach removes its pane while the content it
// borrows still exists, and the modules go in the reverse order of their ticks.
class TeardownProbe final : public Rml::Plugin {
    std::map<const Rml::Element*, std::string> panes_;
    const Rml::Context* content_ = nullptr;

public:
    std::vector<std::string> destroyed;

    ~TeardownProbe() override { Rml::UnregisterPlugin(this); }

    // Watches the children of the content element that hold the viewport's view, the timeline and the Properties
    // pane, and the content context.
    void watch(Studio& studio) {
        auto* content = studio.context.content;
        auto* view = studio.viewport.view();
        check(content && view && view->element(), "Teardown: the studio has no content or no viewport");
        auto& document = *content->GetOwnerDocument();
        const auto pane_of = [&](Rml::Element* inside) -> Rml::Element* {
            for (auto* at = inside; at; at = at->GetParentNode())
                if (at->GetParentNode() == content) return at;
            return nullptr;
        };
        Rml::ElementList empty;
        document.GetElementsByClassName(empty, "properties-empty");
        auto* properties = document.GetElementById("inspector-name");
        if (!properties && !empty.empty()) properties = empty.front();
        for (const auto& [name, inside] : {std::pair<const char*, Rml::Element*>{"viewport", view->element()},
                {"timeline", document.GetElementById("timeline-empty")}, {"inspector", properties}}) {
            auto* pane = inside ? pane_of(inside) : nullptr;
            check(pane && !panes_.count(pane), "Teardown: a module's pane is not a child of the content element");
            panes_[pane] = name;
        }
        content_ = studio.content;
    }

    int GetEventClasses() override { return EVT_BASIC | EVT_ELEMENT; }
    void OnContextDestroy(Rml::Context* context) override {
        if (context == content_) destroyed.emplace_back("content");
    }
    void OnElementDestroy(Rml::Element* element) override {
        const auto found = panes_.find(element);
        if (found == panes_.end()) return;
        destroyed.push_back(found->second);
        panes_.erase(found);
    }
};

void check_window_density(GLFWwindow* window, const std::vector<unsigned char>& font, std::vector<std::string>& logged) {
    StudioOptions options;
    options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
    Studio studio(window, font, std::move(options));
    draw_once(studio);
    const auto scale = installed(window, glfwSetWindowContentScaleCallback);
    scale(window, 1.5f, 1.5f);
    draw_once(studio);
    const auto ratio = [&] {
        return studio.content->GetDensityIndependentPixelRatio() == 1.5f &&
            workbench_document().GetContext()->GetDensityIndependentPixelRatio() == 1.5f;
    };
    check(ratio() && std::abs(studio.title_height -
        design_metric(content_document(studio), "--size-header") * 1.5f) < .5f,
        "Window density: content scale did not enlarge token-sized controls with equal framebuffer and window sizes");
    draw_once(studio, check_width, check_height, 2);
    check(ratio() && studio.frame.scale == .75f,
        "Window density: framebuffer scale counted the monitor density twice");
    const auto errors = studio.gpu.take_errors();
    check(errors.empty(), "Window density: the device reported an error");
}

void check_callback_teardown(GLFWwindow* window, const std::vector<unsigned char>& font,
        std::vector<std::string>& logged) {
    const auto refresh = +[](GLFWwindow*) {};
    const auto size = +[](GLFWwindow*, int, int) {};
    const auto scale = +[](GLFWwindow*, float, float) {};
    const auto focus = +[](GLFWwindow*, int) {};
    const auto old_refresh = installed(window, glfwSetWindowRefreshCallback);
    const auto old_size = installed(window, glfwSetWindowSizeCallback);
    const auto old_framebuffer = installed(window, glfwSetFramebufferSizeCallback);
    const auto old_scale = installed(window, glfwSetWindowContentScaleCallback);
    const auto old_focus = installed(window, glfwSetWindowFocusCallback);
    const auto old_close = installed(window, glfwSetWindowCloseCallback);
    {
        StudioOptions options;
        options.offscreen = true;
        options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
        Studio studio(window, font, std::move(options));
        glfwSetWindowRefreshCallback(window, refresh);
        glfwSetWindowSizeCallback(window, size);
        glfwSetFramebufferSizeCallback(window, size);
        glfwSetWindowContentScaleCallback(window, scale);
        glfwSetWindowFocusCallback(window, focus);
        glfwSetWindowCloseCallback(window, refresh);
    }
    const auto saved_refresh = glfwSetWindowRefreshCallback(window, old_refresh);
    const auto saved_size = glfwSetWindowSizeCallback(window, old_size);
    const auto saved_framebuffer = glfwSetFramebufferSizeCallback(window, old_framebuffer);
    const auto saved_scale = glfwSetWindowContentScaleCallback(window, old_scale);
    const auto saved_focus = glfwSetWindowFocusCallback(window, old_focus);
    const auto saved_close = glfwSetWindowCloseCallback(window, old_close);
    check(saved_refresh == refresh && saved_size == size && saved_framebuffer == size && saved_scale == scale &&
        saved_focus == focus && saved_close == refresh,
        "Callback teardown: destroying Studio replaced a callback installed by a newer owner");
}

}

int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font) {
    // RmlUi messages logged outside the workbench's own document loading, including the content document's. The check
    // expects none. The log can run until the workbench is gone, so this outlives the studio.
    std::vector<std::string> logged;
    // The studio's clock, which the check moves by hand, so playback is exact.
    double seconds = 0;
    // Watches the studio's teardown, so it outlives the studio.
    TeardownProbe teardown;
    try {
        check_window_density(window, font, logged);
        check_callback_teardown(window, font, logged);
        StudioOptions options;
        options.offscreen = true;
        options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
        options.clock = [&seconds] { return seconds; };
        Studio studio(window, font, std::move(options));
        run_steps(studio, window, logged, seconds);
        teardown.watch(studio);
        Rml::RegisterPlugin(&teardown);
    } catch (const GpuUnavailable& error) {
        std::cout << "rmlui_visual_studio: skipped: " << error.what() << '\n';
        return 77;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        for (const auto& message : logged) std::cerr << "RmlUi logged: " << message << '\n';
        return 1;
    }
    if (!logged.empty()) {
        std::cerr << "RmlUi logged an unexpected message: " << logged.front() << '\n';
        return 1;
    }
    const std::vector<std::string> order{"inspector", "viewport", "timeline", "content"};
    if (teardown.destroyed != order) {
        std::cerr << "Teardown: the modules did not remove their panes in reverse order before the content went:";
        for (const auto& part : teardown.destroyed) std::cerr << ' ' << part;
        std::cerr << '\n';
        return 1;
    }
    std::cout << "Studio check passed\n";
    return 0;
}

}
