#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include "viewport_stats.hpp"
#include "viewport_tools.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>
#include <webgpu/webgpu_cpp.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr double orbit_per_pixel = 0.4;  // degrees
constexpr double orbit_per_key = 15;     // degrees
// How far the pointer travels from the press before a drag engages. A shorter travel stays a click.
constexpr double click_slop = 3;         // dp
constexpr auto box_select_class = "box-select";
// WebGPU's default maxTextureDimension2D, for a device that does not report its limits.
constexpr int default_max_side = 8192;
constexpr auto surface_tag = "viewport-view";

// Pending until the pointer leaves the click slop.
enum class DragMode { None, Pending, Orbit, Pan, Object, Handle, Box };

struct Command {
    enum Kind { Mode, Box, Grid, Axes, Origin, Reset, Stats };
    Kind kind;
    const char* id;
    const char* title;
    int group, order;
    const char* keywords = "";
    const char* shortcut = "";
    Rml::Input::KeyIdentifier key = Rml::Input::KI_UNKNOWN;
    ViewportTool tool = ViewportTool::Select;
};

constexpr int palette_offsets[] = {0, 5, 8};
constexpr Command commands[] = {
    {Command::Mode, "viewport.select", message("Select"), 0, 0, message("pointer hide gizmo"),
        "Escape", Rml::Input::KI_ESCAPE},
    {Command::Mode, "viewport.translate", message("Translate"), 0, 1, message("move gizmo"),
        "W", Rml::Input::KI_W, ViewportTool::Translate},
    {Command::Mode, "viewport.rotate", message("Rotate"), 0, 2, message("gizmo"),
        "E", Rml::Input::KI_E, ViewportTool::Rotate},
    {Command::Mode, "viewport.scale", message("Scale"), 0, 3, message("resize gizmo"),
        "R", Rml::Input::KI_R, ViewportTool::Scale},
    {Command::Box, "viewport.boxSelect", message("Box Select"), 0, 4, message("marquee rectangle"),
        "B", Rml::Input::KI_B},
    {Command::Grid, "viewport.grid", message("Grid"), 1, 0},
    {Command::Axes, "viewport.axes", message("Axes"), 1, 1},
    {Command::Origin, "viewport.orbitOrigin", message("Edit Orbit Origin"), 1, 2, message("camera target")},
    {Command::Reset, "viewport.resetView", message("Reset View"), 2, 0, message("camera")},
    // The host's image export, when available, sits between Reset and Statistics.
    {Command::Stats, "viewport.stats", message("Rendering Statistics"), 2, 2, message("stats fps")},
};

// Fills its pane, draws the view's texture and forwards its own input events to the view, which clears both
// callbacks before it goes.
class SurfaceElement final : private Rml::EventListener, public Rml::Element {
public:
    std::function<void(Rml::Element&)> render;
    std::function<void(Rml::Event&)> input;

    explicit SurfaceElement(const Rml::String& tag) : Element(tag) {
        SetProperty("display", "block");
        // The focus ring and marquee sit over the texture without changing its content box.
        SetProperty("position", "relative");
        SetProperty("width", "100%");
        SetProperty("height", "100%");
        SetProperty("drag", "drag");
        SetProperty("tab-index", "auto");
        for (const char* type :
                {"mousedown", "mouseup", "mousemove", "mouseout", "dragstart", "drag", "dragend", "mousescroll",
                    "keydown", "textinput", "blur"})
            AddEventListener(type, this);
    }

private:
    void OnRender() override {
        const auto callback = render;
        if (callback) callback(*this);
    }
    void ProcessEvent(Rml::Event& event) override {
        const auto callback = input;
        if (callback) callback(event);
    }
};

Rml::Vector2f pointer(const Rml::Event& event, Rml::Vector2f fallback) {
    return {event.GetParameter<float>("mouse_x", fallback.x), event.GetParameter<float>("mouse_y", fallback.y)};
}

bool held(const Rml::Event& event, const char* modifier) { return event.GetParameter<int>(modifier, 0) != 0; }

bool primary_button(const Rml::Event& event) { return event.GetParameter<int>("button", 0) == 0; }

std::string px(float value) { return std::to_string(value) + "px"; }

}

struct ViewportView::Impl {
    wgpu::Device device;
    DawnBackend& backend;
    ViewportRenderer& renderer;
    ViewportCamera camera;
    SceneRenderer* editor = nullptr;
    const ModuleContext* host = nullptr;
    const std::function<bool(std::string_view)>* shortcut = nullptr;
    std::function<void(ViewportTool, const Vec3&, std::int64_t, bool)> transform;
    viewport_detail::ViewControls controls;
    viewport_detail::HandleDrag handle_drag;
    std::unique_ptr<viewport_detail::ViewportStats> stats;
    int pressed_handle = 0;
    std::uint64_t press_selection = 0;
    ObjectDrag object_drag;
    std::function<void(std::int64_t)> cancel_drag;
    std::function<void(const ViewportPointer&)> pointer_callback;
    RmlPanes panes;
    std::string id;
    Rml::ObserverPtr<Rml::Element> surface, marquee;
    TextureViewport viewport;
    wgpu::Texture texture;
    std::uintptr_t handle = 0;
    int width = 0, height = 0, max_side = 0;
    // The drag in progress. Its mode comes from an armed box or the modifiers held when it began, and positions are
    // framebuffer pixels in the content context. start is where the drag began, which is the press.
    DragMode mode = DragMode::None;
    Rml::Vector2f start, last;
    bool drag_ctrl = false, drag_shift = false;
    std::int64_t gesture = 0, next_gesture = 1;
    // The press of the primary button in progress, which becomes a click unless a drag engages before the release.
    bool pressed = false, press_engaged = false, press_ctrl = false, press_shift = false;
    Rml::Vector2f press_at;
    // end_object_drag() ended a press before it moved, so the drag that the press may still start does nothing.
    bool ignore_drag = false;
    // Whether the view is placed and not hidden since.
    bool shown = false;
    bool closed = false;
    // focus() asked for keyboard focus before the surface could take it, so the next place() gives it.
    bool focus_pending = false;
    // What the last render drew: whether there was one, and its camera and size. An invalidation forces the next.
    std::uint64_t render_revision = 0;
    bool invalid = false;
    ViewportCamera rendered_camera;
    int rendered_width = 0, rendered_height = 0;

    Impl(GpuDevice& gpu, DawnBackend& rml, ViewportRenderer& scene)
        : device(gpu.device()), backend(rml), renderer(scene) {
        wgpu::Limits limits;
        const bool known = device.GetLimits(&limits) == wgpu::Status::Success;
        max_side = known ? static_cast<int>(limits.maxTextureDimension2D) : default_max_side;
    }

    ~Impl() {
        unmount();
        viewport.reset();
        release_texture();
    }

    void unmount() {
        if (auto* element = static_cast<SurfaceElement*>(surface.get())) {
            element->render = nullptr;
            element->input = nullptr;
        }
        stats.reset();
        surface.reset();
        marquee.reset();
        panes.clear();
        id.clear();
        arm_box(false);
        controls.origin_preview.reset();
        highlight(0);
        mode = DragMode::None;
        pressed = ignore_drag = shown = false;
    }

    void arm_box(bool armed) {
        if (controls.box_select == armed) return;
        controls.box_select = armed;
        if (controls.edit_origin || controls.object_tool != ViewportTool::Select) {
            controls.clear();
            invalid = true;
        }
        if (!surface) return;
        surface->SetClass(box_select_class, armed);
        if (armed) surface->SetProperty("cursor", "cross");
        else surface->RemoveProperty("cursor");
    }

    void hide_marquee() {
        if (marquee) marquee->SetProperty("display", "none");
    }

    void end_press() {
        if (mode == DragMode::Box) hide_marquee();
        if (pressed && mode == DragMode::None) ignore_drag = true;
        pressed = false;
        mode = DragMode::None;
    }

    void cancel_box() {
        if (!controls.box_select) return;
        end_press();
        arm_box(false);
    }

    // The click slop in content pixels.
    double slop() const {
        const auto* context = surface ? surface->GetContext() : nullptr;
        return click_slop * (context ? context->GetDensityIndependentPixelRatio() : 1.f);
    }

    void release_texture() {
        if (handle) backend.release_texture(handle);
        handle = 0;
        if (texture) texture.Destroy();
        texture = nullptr;
        width = height = 0;
    }

    // At least one pixel, at most the device's texture limit.
    int pixels(float logical, float scale) const {
        const double value = std::round(logical * scale);
        if (!(value >= 1)) return 1;
        return value < max_side ? static_cast<int>(value) : max_side;
    }

    // Registers a new texture when the size changes. The old registration goes before the old texture.
    void resize(int w, int h) {
        if (texture && w == width && h == height) return;
        release_texture();
        wgpu::TextureDescriptor descriptor;
        descriptor.label = "ViewportView";
        descriptor.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
            wgpu::TextureUsage::CopySrc;
        descriptor.size = {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), 1};
        descriptor.format = wgpu::TextureFormat::RGBA8Unorm;
        texture = device.CreateTexture(&descriptor);
        handle = backend.register_texture(texture.Get());
        width = w;
        height = h;
    }

    // The content pixel that shows the texture's top-left texel. One texel covers one framebuffer pixel, on whole
    // pixels as RmlUi draws backgrounds.
    Rml::Vector2f texture_origin() const {
        if (!surface) return {};
        const auto offset = surface->GetAbsoluteOffset(Rml::BoxArea::Content);
        return {std::round(offset.x), std::round(offset.y)};
    }

    void draw(Rml::Element& element) {
        if (!handle) return;
        const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rect destination{std::round(offset.x) - offset.x, std::round(offset.y) - offset.y,
            static_cast<float>(width), static_cast<float>(height)};
        viewport.render(backend.render_interface(), element, handle, destination, destination);
    }

    bool needs_render() const {
        return !render_revision || invalid || camera != rendered_camera || width != rendered_width ||
            height != rendered_height || (!controls.edit_origin && controls.tool() != ViewportTool::Select &&
                controls.types_revision != (host->types ? host->types->revision() : 0));
    }

    void render() {
        if (editor && (controls.grid || controls.axes || controls.tool() != ViewportTool::Select || stats)) {
            controls.types = host->types;
            controls.active_drag = mode == DragMode::Handle ? &handle_drag : nullptr;
            controls.types_revision = host->types ? host->types->revision() : 0;
            if (!controls.orbit_origin() && controls.selection_revision != host->selection.revision())
                controls.highlight = 0;
            editor->render_editor(texture.Get(), camera, width, height, &controls, stats.get());
        } else {
            renderer.render(texture.Get(), camera, width, height);
        }
        static std::atomic<std::uint64_t> next{1};
        render_revision = next.fetch_add(1, std::memory_order_relaxed);
        invalid = false;
        rendered_camera = camera;
        rendered_width = width;
        rendered_height = height;
    }

    // The pixels from one content pixel to another, both included, relative to the texture.
    Rect box_between(Rml::Vector2f from, Rml::Vector2f to) const {
        const auto origin = texture_origin();
        return {std::min(from.x, to.x) - origin.x, std::min(from.y, to.y) - origin.y, std::abs(to.x - from.x) + 1,
            std::abs(to.y - from.y) + 1};
    }

    void show_marquee(Rml::Vector2f to) {
        if (!marquee || !surface) return;
        const auto box = box_between(start, to);
        // The marquee is placed in the surface's padding box, which the texture's origin rounds.
        const auto offset = surface->GetAbsoluteOffset(Rml::BoxArea::Padding);
        const auto origin = texture_origin();
        marquee->SetProperty("left", px(box.x + origin.x - offset.x));
        marquee->SetProperty("top", px(box.y + origin.y - offset.y));
        marquee->SetProperty("width", px(box.width));
        marquee->SetProperty("height", px(box.height));
        marquee->SetProperty("display", "block");
    }

    void report(const ViewportPointer& pointer) {
        if (pointer_callback) pointer_callback(pointer);
    }

    int hit(Rml::Vector2f cursor) const {
        if (controls.tool() == ViewportTool::Select ||
                (!controls.orbit_origin() && controls.selection_revision != host->selection.revision()))
            return 0;
        const auto local = cursor - texture_origin();
        return controls.hit(local.x, local.y, std::max(slop() * 1.5, height * .0135));
    }

    void highlight(int part) {
        if (controls.highlight == part) return;
        controls.highlight = part;
        invalid = true;
    }

    void press(const Rml::Event& event) {
        if (!primary_button(event)) return;
        pressed = true;
        press_engaged = ignore_drag = false;
        press_at = pointer(event, {});
        press_ctrl = !controls.orbit_origin() && held(event, "ctrl_key");
        press_shift = held(event, "shift_key");
        pressed_handle = press_ctrl || press_shift ? 0 : hit(press_at);
        press_selection = controls.selection_revision;
    }

    // A release on the surface before a drag engages is a click, and it ends the pending drag. A press that began on
    // another element never set pressed, and one released off the surface was ended by its drag's end.
    void release(const Rml::Event& event) {
        if (!primary_button(event)) return;
        ignore_drag = false;
        if (!std::exchange(pressed, false) || press_engaged) return;
        if (mode == DragMode::Pending) mode = DragMode::None;
        if (pressed_handle || controls.orbit_origin()) return;
        const auto origin = texture_origin();
        ViewportPointer click;
        click.x = press_at.x - origin.x;
        click.y = press_at.y - origin.y;
        click.ctrl = press_ctrl;
        click.shift = press_shift;
        report(click);
    }

    // RmlUi starts a drag on any move, from the press. It stays pending until the pointer leaves the click slop.
    void begin_drag(const Rml::Event& event) {
        if (std::exchange(ignore_drag, false)) {
            mode = DragMode::None;
            return;
        }
        start = last = pointer(event, {});
        drag_ctrl = !controls.orbit_origin() && held(event, "ctrl_key");
        drag_shift = held(event, "shift_key");
        if (!pressed) {
            pressed_handle = hit(start);
            press_selection = controls.selection_revision;
        }
        if (drag_ctrl || drag_shift) pressed_handle = 0;
        mode = DragMode::Pending;
    }

    // The gesture starts at the press, so its first step covers the travel through the slop.
    void engage() {
        press_engaged = true;
        if (controls.box_select) {
            mode = DragMode::Box;
            show_marquee(start);
        } else if (drag_ctrl) {
            mode = DragMode::Object;
            gesture = next_gesture++;
            // The engaging move starts the object drag, so whatever happens before it applies to the drag.
            if (object_drag) object_drag({}, gesture, false);
        } else if (pressed_handle) {
            if ((!controls.orbit_origin() && press_selection != host->selection.revision()) ||
                    (controls.lines.empty() && controls.faces.empty())) {
                mode = DragMode::None;
                return;
            }
            mode = DragMode::Handle;
            if (!controls.orbit_origin()) gesture = next_gesture++;
            const auto local = start - texture_origin();
            if (!handle_drag.begin(controls, pressed_handle, local.x, local.y)) {
                mode = DragMode::None;
                return;
            }
            highlight(pressed_handle);
        } else {
            mode = drag_shift ? DragMode::Pan : DragMode::Orbit;
        }
    }

    // Moves the scene with the pointer, or reports the object's offset since the drag began.
    void drag(const Rml::Event& event, bool finished) {
        if (mode == DragMode::None) return;
        const auto position = pointer(event, last);
        if (mode == DragMode::Pending) {
            if (!(std::hypot(position.x - start.x, position.y - start.y) > slop())) {
                if (finished) mode = DragMode::None;
                return;
            }
            engage();
            if (closed) return;
        }
        const double dx = position.x - last.x, dy = position.y - last.y;
        last = position;
        if (mode == DragMode::Box) {
            show_marquee(position);
            if (!finished) return;
            cancel_box();
            ViewportPointer box;
            box.kind = ViewportPointer::Kind::Box;
            box.box = box_between(start, position);
            box.ctrl = drag_ctrl;
            box.shift = drag_shift;
            return report(box);
        }
        if (mode == DragMode::Orbit) camera.orbit(-orbit_per_pixel * dx, orbit_per_pixel * dy);
        else if (mode == DragMode::Pan) camera.pan_pixels(dx, dy, height);
        if (mode == DragMode::Handle) {
            const auto local = position - texture_origin();
            if (controls.orbit_origin()) {
                handle_drag.move_origin(controls, camera, local.x, local.y, finished);
                invalid = true;
            } else {
                const auto delta = handle_drag.move(controls.object_tool, local.x, local.y);
                transform(controls.object_tool, delta, gesture, finished);
                if (closed) return;
            }
            if (finished) highlight(0);
        }
        if (mode == DragMode::Object && object_drag) {
            // Moving the object with the pointer is the inverse of moving the camera target.
            auto moved = camera;
            moved.pan_pixels(start.x - position.x, start.y - position.y, height);
            const auto& to = moved.target;
            const auto& from = camera.target;
            object_drag({to.x - from.x, to.y - from.y, to.z - from.z}, gesture, finished);
            if (closed) return;
        }
        if (finished) mode = DragMode::None;
    }

    bool moving_origin() const { return mode == DragMode::Handle && controls.orbit_origin(); }

    // Only object edits have a recorded gesture to take back.
    bool cancel_edit() {
        if (pressed_handle && (mode == DragMode::Pending || (mode == DragMode::None && pressed))) {
            ignore_drag = mode == DragMode::None;
            mode = DragMode::None;
            pressed = false;
            highlight(0);
            return true;
        }
        if (mode != DragMode::Object && mode != DragMode::Handle) return false;
        highlight(0);
        mode = DragMode::None;
        pressed = false;
        if (controls.orbit_origin()) controls.origin_preview.reset();
        else if (cancel_drag) cancel_drag(gesture);
        return true;
    }

    bool checked(const Command& command) const {
        switch (command.kind) {
        case Command::Mode: return !controls.box_select && !controls.edit_origin && controls.object_tool == command.tool;
        case Command::Box: return controls.box_select;
        case Command::Grid: return controls.grid;
        case Command::Axes: return controls.axes;
        case Command::Origin: return controls.orbit_origin();
        case Command::Reset: return false;
        case Command::Stats: return bool(stats);
        }
        return false;
    }

    void run(const Command& command) {
        if (command.kind == Command::Grid || command.kind == Command::Axes) {
            auto& flag = command.kind == Command::Grid ? controls.grid : controls.axes;
            flag = !flag;
            invalid = true;
            return;
        }
        if (command.kind == Command::Stats) {
            if (stats) stats.reset();
            else {
                stats = std::make_unique<viewport_detail::ViewportStats>(*surface.get());
                invalid = true;
            }
            return;
        }
        cancel_edit();
        if (closed) return;
        highlight(0);
        end_press();
        if (command.kind == Command::Box) return arm_box(!controls.box_select);
        const bool origin = command.kind == Command::Origin && !controls.orbit_origin();
        arm_box(false);
        if (command.kind == Command::Reset) {
            camera = {};
            return;
        }
        if (command.kind == Command::Mode && checked(command)) return;
        controls.edit_origin = origin;
        if (command.kind == Command::Mode) controls.object_tool = command.tool;
        controls.clear();
        invalid = true;
    }

    void consume_key(Rml::Event& event) {
        // RmlUi sets :focus-visible when focus moves, but not for a key following a click on the same surface.
        if (surface && event.GetTargetElement() == surface.get() && surface->IsPseudoClassSet("focus"))
            surface->SetPseudoClass("focus-visible", true);
        event.StopPropagation();
    }

    void key(Rml::Event& event) {
        const int key = event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN);
        // Ctrl is still held during a Ctrl+drag, so Escape cancels it with any modifier.
        if (key == Rml::Input::KI_ESCAPE && cancel_edit()) return consume_key(event);
        if (key == Rml::Input::KI_ESCAPE && controls.box_select) {
            cancel_box();
            return consume_key(event);
        }
        if (moving_origin() || held(event, "ctrl_key") || held(event, "alt_key") || held(event, "meta_key")) return;
        switch (key) {
        case Rml::Input::KI_LEFT: camera.orbit(-orbit_per_key, 0); break;
        case Rml::Input::KI_RIGHT: camera.orbit(orbit_per_key, 0); break;
        case Rml::Input::KI_UP: camera.orbit(0, orbit_per_key); break;
        case Rml::Input::KI_DOWN: camera.orbit(0, -orbit_per_key); break;
        default:
            if (key == Rml::Input::KI_UNKNOWN) return;
            for (const auto& command : commands) {
                if (key != command.key) continue;
                if (command.kind == Command::Mode && (!editor || held(event, "shift_key"))) return;
                if (key == Rml::Input::KI_ESCAPE && controls.tool() == ViewportTool::Select) return;
                if (shortcut && *shortcut && !(*shortcut)(command.id)) return;
                if (mode != DragMode::Handle) run(command);
                return consume_key(event);
            }
            return;
        }
        consume_key(event);
    }

    // + and - arrive as text, because RmlUi's GLFW backend reports the main keyboard's +/= and - keys as unknown.
    // The keypad's keys produce the same text.
    void text(Rml::Event& event) {
        if (moving_origin()) return;
        const auto typed = event.GetParameter<Rml::String>("text", "");
        if (typed == "+") camera.zoom(1);
        else if (typed == "-") camera.zoom(-1);
        else return;
        consume_key(event);
    }

    void process(Rml::Event& event) {
        switch (event.GetId()) {
        case Rml::EventId::Mousedown:
            surface->SetPseudoClass("focus-visible", false);
            press(event);
            break;
        case Rml::EventId::Mouseup: release(event); break;
        case Rml::EventId::Mousemove:
            if (mode == DragMode::None && controls.tool() != ViewportTool::Select)
                highlight(hit(pointer(event, {})));
            break;
        case Rml::EventId::Mouseout:
            if (mode == DragMode::None) highlight(0);
            break;
        case Rml::EventId::Dragstart: begin_drag(event); break;
        case Rml::EventId::Drag: drag(event, false); break;
        case Rml::EventId::Dragend:
            // RmlUi sends the mouseup before the drag's end, and to the element under the pointer, so a press whose
            // release missed the surface ends here.
            drag(event, true);
            if (closed) return;
            pressed = false;
            break;
        case Rml::EventId::Mousescroll: {
            // RmlUi reports scrolling up as a negative delta, which zooms in.
            const float wheel = event.GetParameter<float>("wheel_delta_y", 0.f);
            if (wheel == 0) return;
            if (!moving_origin()) camera.zoom(-wheel);
            event.StopPropagation();
            break;
        }
        case Rml::EventId::Keydown: key(event); break;
        case Rml::EventId::Blur:
            if (event.GetTargetElement() == surface.get()) {
                cancel_box();
                cancel_edit();
            }
            break;
        case Rml::EventId::Textinput: text(event); break;
        default: break;
        }
    }
};

void ViewportModule::install_tools(ViewportView& view) {
    auto& impl = *view.impl_;
    impl.editor = renderer_.get();
    impl.host = context_;
    impl.shortcut = &use_default_shortcut_;
    impl.transform = [this, &view](ViewportTool tool, const Vec3& delta, std::int64_t gesture, bool finished) {
        drag_object(view, delta, gesture, finished, tool);
    };
}

void ViewportModule::register_actions(ActionRegistry& actions) {
    const auto active = [this] { return find_view(context_->views.editors().active()); };
    const auto text = [this](std::string_view title) {
        const auto* translate = context_->translate;
        return translate && *translate ? (*translate)(title) : std::string(title);
    };
    const auto category = text(message("Viewport"));
    for (const auto& command : commands) {
        const auto role = command.kind == Command::Mode ? ToolbarRole::Choice :
            command.kind == Command::Reset ? ToolbarRole::Command : ToolbarRole::Toggle;
        ActionDefinition action{command.id, text(command.title), category, command.shortcut, command.keywords,
            {{"palette", 4, palette_offsets[command.group] + command.order},
                {"viewport.tools", command.group, command.order}}};
        action.toolbar = {role, role == ToolbarRole::Choice ? "viewport.mode" : ""};
        actions.add(std::move(action), [active, &command] {
            auto* view = active();
            const auto state = view->impl_;
            view->focus();
            if (!state->closed) state->run(command);
        }, [active, &command] {
            const auto* view = active();
            if (!view || !view->shown() || !view->element()) return ActionStatus{false, false};
            return ActionStatus{true, true, view->impl_->checked(command)};
        });
        ++registered_actions_;
    }
}

void ViewportModule::unregister_actions(ActionRegistry& actions) {
    while (registered_actions_) actions.remove(commands[--registered_actions_].id);
}

ViewportView::ViewportView(GpuDevice& gpu, DawnBackend& backend, ViewportRenderer& renderer)
    : impl_(std::make_shared<Impl>(gpu, backend, renderer)) {}

ViewportView::~ViewportView() {
    impl_->closed = true;
    impl_->unmount();
}

void ViewportView::mount(Rml::Element& parent, std::string id) {
    auto& impl = *impl_;
    impl.unmount();
    auto* pane = impl.panes.create_editor(id, parent);
    if (!pane) throw std::invalid_argument("The viewport view cannot mount under its parent: " + id);
    impl.panes.set_visible(id, false);
    impl.id = std::move(id);
    static Rml::ElementInstancerGeneric<SurfaceElement> instancer;
    auto element = instancer.InstanceElement(pane, surface_tag, {});
    element->SetInstancer(&instancer);
    auto& surface = static_cast<SurfaceElement&>(*element);
    const std::weak_ptr<Impl> state = impl_;
    surface.render = [state](Rml::Element& target) {
        if (const auto impl = state.lock(); impl && !impl->closed) impl->draw(target);
    };
    surface.input = [state](Rml::Event& event) {
        if (const auto impl = state.lock(); impl && !impl->closed) impl->process(event);
    };
    auto* added = pane->AppendChild(std::move(element));
    impl.surface = added->GetObserverPtr();
    auto marquee = added->GetOwnerDocument()->CreateElement("div");
    marquee->SetClass("viewport-marquee", true);
    marquee->SetProperty("position", "absolute");
    marquee->SetProperty("box-sizing", "border-box");
    marquee->SetProperty("display", "none");
    impl.marquee = added->AppendChild(std::move(marquee))->GetObserverPtr();
    auto ring = added->GetOwnerDocument()->CreateElement("div");
    ring->SetClass("viewport-focus-ring", true);
    ring->SetAttribute("aria-hidden", "true");
    ring->SetProperty("position", "absolute");
    ring->SetProperty("pointer-events", "none");
    added->AppendChild(std::move(ring));
}

void ViewportView::place(Rect bounds, float framebuffer_scale) {
    auto& impl = *impl_;
    if (!impl.id.empty() && impl.panes.place(impl.id, bounds, framebuffer_scale))
        impl.panes.set_visible(impl.id, true);
    impl.shown = !impl.id.empty();
    if (impl.focus_pending && impl.surface) impl.focus_pending = !impl.surface->Focus();
    impl.resize(impl.pixels(bounds.width, framebuffer_scale), impl.pixels(bounds.height, framebuffer_scale));
    if (impl.stats) impl.stats->fit(impl.width, impl.height);
    if (impl.needs_render()) impl.render();
}

void ViewportView::hide() {
    const auto state = impl_;
    if (!state->id.empty()) state->panes.set_visible(state->id, false);
    if (state->shown && state->stats) {
        state->stats->pause();
        state->invalid = true;
    }
    state->shown = false;
    state->cancel_box();
    state->highlight(0);
    state->cancel_edit();
}

void ViewportView::on_object_drag(ObjectDrag drag) { impl_->object_drag = std::move(drag); }

void ViewportView::on_object_drag_cancel(std::function<void(std::int64_t gesture)> cancel) {
    impl_->cancel_drag = std::move(cancel);
}

void ViewportView::on_pointer(std::function<void(const ViewportPointer&)> pointer) {
    impl_->pointer_callback = std::move(pointer);
}

void ViewportView::end_object_drag() {
    auto& impl = *impl_;
    if (impl.controls.box_select) return;
    const bool pending = impl.mode == DragMode::Pending && (impl.drag_ctrl || impl.pressed_handle);
    const bool unmoved = impl.mode == DragMode::None && impl.pressed && (impl.press_ctrl || impl.pressed_handle);
    if (impl.mode != DragMode::Object && impl.mode != DragMode::Handle && !pending && !unmoved) return;
    impl.controls.origin_preview.reset();
    impl.highlight(0);
    impl.ignore_drag = unmoved;
    impl.mode = DragMode::None;
    impl.pressed = false;
}

bool ViewportView::shown() const { return impl_->shown; }

void ViewportView::focus() {
    auto& impl = *impl_;
    impl.focus_pending = !impl.surface || !impl.surface->Focus();
}

void ViewportView::invalidate() { impl_->invalid = true; }

bool ViewportView::needs_render() const { return impl_->needs_render(); }

std::uint64_t ViewportView::render_revision() const { return impl_->render_revision; }

ViewportCamera& ViewportView::camera() { return impl_->camera; }

ViewportTool ViewportView::tool() const { return impl_->controls.tool(); }

bool ViewportView::grid_visible() const { return impl_->controls.grid; }

bool ViewportView::axes_visible() const { return impl_->controls.axes; }

Rml::Element* ViewportView::element() const { return impl_->surface.get(); }

WGPUTexture ViewportView::texture() const { return impl_->texture.Get(); }

int ViewportView::texture_width() const { return impl_->width; }

int ViewportView::texture_height() const { return impl_->height; }

}
