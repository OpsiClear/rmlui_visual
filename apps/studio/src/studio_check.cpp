#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/workbench.hpp>

#include "studio.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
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

void draw(Studio& studio, int width = check_width, int height = check_height, int framebuffer_scale = 1) {
    check(studio.draw_frame(width, height, width * framebuffer_scale, height * framebuffer_scale),
        "The studio drew no frame");
}

// A primary-button click through the workbench: down on one frame and up on the next.
void click(Studio& studio, float x, float y) {
    Input pointer{x, y};
    pointer.down = true;
    studio.workbench.input(pointer, &studio.layout);
    draw(studio);
    pointer.down = false;
    pointer.up = true;
    studio.workbench.input(pointer, &studio.layout);
    draw(studio);
}

void click(Studio& studio, const Rect& bounds) {
    click(studio, bounds.x + bounds.width / 2, bounds.y + bounds.height / 2);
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

// The view's opaque clear color, (31, 31, 31), with Task 8's thresholds: within 1 is background, and a difference of
// more than 8 in some channel shows an object.
bool background(const Pixel& pixel) { return near(pixel, {31, 31, 31, 255}, 1); }
bool shows_object(const Pixel& pixel) { return !near(pixel, {31, 31, 31, pixel[3]}, 8); }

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

// The frame pixel that shows a texel: the view bounds' origin in framebuffer pixels, plus the texel.
Position composited(const Studio& studio, const Position& texel) {
    const auto scale = studio.frame.framebuffer_scale;
    return {static_cast<int>(std::lround(studio.view_bounds.x * scale)) + texel[0],
        static_cast<int>(std::lround(studio.view_bounds.y * scale)) + texel[1]};
}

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
    const auto origin = composited(studio, start);
    const auto shown = studio.gpu.read_pixels(studio.gpu.frame().texture, origin[0], origin[1], width, height);
    bool crosses_object = false;
    for (std::size_t i = 0; i < texels.size(); i += 4) {
        const Pixel texel{texels[i], texels[i + 1], texels[i + 2], texels[i + 3]};
        if (!near({shown[i], shown[i + 1], shown[i + 2], shown[i + 3]}, texel, 2)) return false;
        crosses_object = crosses_object || shows_object(texel);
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

// The text that the Properties form gives one of an object's fields.
std::string draft_of(const Studio& studio, std::string_view object, std::string_view id) {
    for (const auto& candidate : property_fields(studio.document, object))
        if (candidate.id == id) return candidate.draft;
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

constexpr std::array<const char*, 4> palette_actions{"edit.undo", "edit.redo", add_object_operator,
    delete_object_operator};

void run_steps(Studio& studio, GLFWwindow* window) {
    auto& workbench = studio.workbench;
    auto& actions = studio.actions;
    const auto& document = studio.document;
    const auto& undo = studio.undo;
    constexpr int ctrl = GLFW_MOD_CONTROL, ctrl_shift = GLFW_MOD_CONTROL | GLFW_MOD_SHIFT;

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
    check(studio.selection.object == "cube-1", "Add and select: clicking the first Outliner row did not select cube-1");
    draw(studio);
    check(visible_field(studio, "inspector-name", "Cube 1"),
        "Add and select: the Properties pane did not rebuild for cube-1");

    // 3. Viewport pixels. The frame shows the view's texture where the view is, without a copy.
    auto* view = studio.viewport.view();
    check(view && view->element() && view->texture(), "Viewport pixels: the viewport has no view");
    const auto centre = project(*view, {});
    const auto texel = read(studio, view->texture(), centre);
    check(shows_object(texel), "Viewport pixels: cube-1's projected centre is background");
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
    check(background(read(studio, view->texture(), centre)), "Drag: the old centre pixel is not background");
    check(shows_object(read(studio, view->texture(), project(*view, moved.translation))),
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
    // The toolbar's U and R buttons run edit.undo and edit.redo. A button takes its state from the frame's update.
    click(studio, workbench.bounds("edit.undo"));
    check(twice != moved && transform_of(studio, "cube-1") == moved,
        "Drag: a second Ctrl+drag did not add a second undo step, or the toolbar's U did not undo it");
    draw(studio);
    click(studio, workbench.bounds("edit.redo"));
    check(transform_of(studio, "cube-1") == twice, "Drag: the toolbar's R did not redo the second Ctrl+drag");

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
        "Palette: the palette surface lacks edit.undo, edit.redo, object.add or object.delete");
    const auto palette_button = workbench.bounds(command_center_control(CommandCenterAction::CommandPalette));
    check(palette_button.width > 0 && palette_button.height > 0, "Palette: the command center has no palette button");
    click(studio, palette_button);
    check(workbench.quick_pick_open(), "Palette: the command center did not open the Command Palette");
    check(std::all_of(palette_actions.begin(), palette_actions.end(),
        [&](const char* id) { return workbench.quick_pick_bounds(id).height > 0; }),
        "Palette: the Command Palette does not show Undo, Redo, Add Cube and Delete Object");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw(studio);
    check(!workbench.quick_pick_open(), "Palette: Escape did not close the Command Palette");

    // 7. High-DPI pass. The view texture has one texel per framebuffer pixel of its bounds, and the frame shows it
    // texel for texel across the whole view.
    draw(studio, 800, 600, 2);
    const auto bounds = studio.view_bounds;
    check(view->texture_width() == std::lround(bounds.width * 2) &&
        view->texture_height() == std::lround(bounds.height * 2),
        "High-DPI: the view texture is not round(bounds x 2)");
    check(studio.content->GetDensityIndependentPixelRatio() == 2,
        "High-DPI: the content document does not measure dp at the framebuffer scale");
    const auto sharp_centre = project(*view, twice.translation);
    check(composited_line(studio, *view, sharp_centre[1], true) &&
        composited_line(studio, *view, sharp_centre[0], false),
        "High-DPI: the frame does not show the row and column through cube-1 texel for texel");
    draw(studio);

    // 8. Delete, from the Command Palette that Ctrl+Shift+P opens with the selected object as its item.
    const auto last = project(*view, twice.translation);
    check(inside(*view, last) && shows_object(read(studio, view->texture(), last)),
        "Delete: cube-1 is not drawn before the delete");
    check(studio.shortcut(GLFW_KEY_P, GLFW_PRESS, ctrl_shift) && workbench.quick_pick_open(),
        "Delete: Ctrl+Shift+P did not open the Command Palette");
    draw(studio);
    workbench.input_quick_pick({{}, U"Delete"});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw(studio);
    check(!document.contains("cube-1") && studio.selection.object.empty() && !workbench.quick_pick_open(),
        "Delete: Delete Object from the palette did not delete cube-1 and clear the selection");
    draw(studio);
    check(shows_empty_message(studio), "Delete: the Properties pane does not show its empty message");
    check(background(read(studio, view->texture(), last)), "Delete: cube-1's centre pixel is not background");
    check(actions.invoke("edit.undo") && document.contains("cube-1") && name_of(studio, "cube-1") == "Box",
        "Delete: undo did not restore cube-1");
    draw(studio);
    check(shows_object(read(studio, view->texture(), last)), "Delete: the restored cube-1 is not drawn");
    // Selection is view state, so undo does not restore it, and the Outliner follows the empty selection.
    check(studio.selection.object.empty() && workbench.collection_selection(outliner_view).empty(),
        "Delete: the Outliner highlights a row without a selection");

    // Detaching the inspector removes its views and its pane, and attaching it again restores them.
    studio.inspector.detach(studio.context);
    check(!studio.layout.has_view(outliner_view) && !studio.layout.has_view(properties_view) &&
        !field(studio, "inspector-name") && !shows_empty_message(studio),
        "Detach: the inspector left its views or its pane behind");
    draw(studio);
    studio.inspector.attach(studio.context);
    draw(studio);
    check(studio.layout.has_view(properties_view) && shows_empty_message(studio),
        "Detach: attaching the inspector again did not restore its pane");

    // 9. Errors.
    const auto errors = studio.gpu.take_errors();
    if (!errors.empty()) throw std::runtime_error("Errors: the device reported " + errors.front());
}

}

int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font) {
    // RmlUi messages logged outside the workbench's own document loading, including the content document's. The check
    // expects none. The log can run until the workbench is gone, so this outlives the studio.
    std::vector<std::string> logged;
    try {
        StudioOptions options;
        options.offscreen = true;
        options.log = [&logged](std::string_view message) { logged.emplace_back(message); };
        Studio studio(window, font, std::move(options));
        run_steps(studio, window);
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
    std::cout << "Studio check passed\n";
    return 0;
}

}
