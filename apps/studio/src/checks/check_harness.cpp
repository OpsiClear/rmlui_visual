#include "check_harness.hpp"

namespace rmlui_visual::studio_check {

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void draw_once(Studio& studio, int width, int height, int framebuffer_scale) {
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
void draw(Studio& studio, int width, int height, int framebuffer_scale) {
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
void click(Studio& studio, float x, float y, bool ctrl, bool shift) {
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

void click(Studio& studio, const Rect& bounds, bool ctrl, bool shift) {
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
void click_row(Studio& studio, const Rect& bounds, bool ctrl, bool shift) {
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

std::string missing_quick_pick_row(std::string_view id) {
    return "The open Quick Pick does not show row: " + std::string(id);
}

// Chooses a row of the open Quick Pick with the pointer.
void choose(Studio& studio, const char* id) {
    const auto row = studio.workbench.quick_pick_bounds(id);
    if (!(row.height > 0)) throw std::runtime_error(missing_quick_pick_row(id));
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

std::string caption_text() {
    auto* search = workbench_document().GetElementById(command_center_control(CommandCenterAction::QuickOpen));
    check(search != nullptr, "Files: the command center has no search part");
    return shown_text(*search);
}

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


TemporaryDirectory::TemporaryDirectory(Studio& studio, std::function<std::filesystem::path()> candidate)
    : studio_(studio) {
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = candidate ? candidate() : std::filesystem::temp_directory_path() /
            ("rvis-studio-check-" + std::to_string(stamp) + "-" + std::to_string(std::random_device()()));
        if (std::filesystem::create_directory(path)) return;
    }
    throw std::runtime_error("Could not claim a temporary directory");
}

TemporaryDirectory::~TemporaryDirectory() {
    if (studio_.file_operation != FileOperation::None) studio_.file_job.wait();
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
}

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
void press_key(GLFWwindow* window, int code, int mods) {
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
void content_press(Studio& studio, const Position& at, int modifiers) {
    studio.content->ProcessMouseMove(at[0], at[1], modifiers);
    studio.workbench.clear_focus();
    studio.content->ProcessMouseButtonDown(0, modifiers);
}
void content_move(Studio& studio, const Position& at, int modifiers) {
    studio.content->ProcessMouseMove(at[0], at[1], modifiers);
}
void content_release(Studio& studio, int modifiers) { studio.content->ProcessMouseButtonUp(0, modifiers); }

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


} // namespace rmlui_visual::studio_check
