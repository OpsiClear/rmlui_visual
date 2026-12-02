#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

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
#include <cmath>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double orbit_per_pixel = 0.4;  // degrees
constexpr double orbit_per_key = 15;     // degrees
// How far the pointer travels from the press before a drag engages. A shorter travel stays a click.
constexpr double click_slop = 3;         // dp
constexpr auto box_select_class = "box-select";
// WebGPU's default maxTextureDimension2D, for a device that does not report its limits.
constexpr int default_max_side = 8192;
constexpr auto surface_tag = "viewport-view";

// Pending until the pointer leaves the click slop.
enum class DragMode { None, Pending, Orbit, Pan, Object, Box };

// Fills its pane, draws the view's texture and forwards its own input events to the view, which clears both
// callbacks before it goes.
class SurfaceElement final : private Rml::EventListener, public Rml::Element {
public:
    std::function<void(Rml::Element&)> render;
    std::function<void(Rml::Event&)> input;

    explicit SurfaceElement(const Rml::String& tag) : Element(tag) {
        SetProperty("display", "block");
        // The marquee child is placed relative to the surface.
        SetProperty("position", "relative");
        SetProperty("width", "100%");
        SetProperty("height", "100%");
        SetProperty("drag", "drag");
        SetProperty("tab-index", "auto");
        for (const char* type :
                {"mousedown", "mouseup", "dragstart", "drag", "dragend", "mousescroll", "keydown", "textinput", "blur"})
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
    // B arms a box for the next drag.
    bool box_armed = false;
    // What the last render drew: whether there was one, and its camera and size. An invalidation forces the next.
    bool rendered = false, invalid = false;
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
        surface.reset();
        marquee.reset();
        panes.clear();
        id.clear();
        mode = DragMode::None;
        pressed = box_armed = ignore_drag = shown = false;
    }

    // The surface shows box selection while it is armed or dragged.
    void show_box_state() {
        if (!surface) return;
        const bool on = box_armed || mode == DragMode::Box;
        surface->SetClass(box_select_class, on);
        if (on) surface->SetProperty("cursor", "cross");
        else surface->RemoveProperty("cursor");
    }

    void arm_box(bool armed) {
        box_armed = armed;
        show_box_state();
    }

    void hide_marquee() {
        if (marquee) marquee->SetProperty("display", "none");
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

    // World units per framebuffer pixel on the view plane through the target.
    double world_per_pixel() const {
        return 2 * camera.distance * std::tan(camera.fov_y_degrees * pi / 360) / std::max(height, 1);
    }

    bool needs_render() const {
        return !rendered || invalid || camera != rendered_camera || width != rendered_width ||
            height != rendered_height;
    }

    void render() {
        renderer.render(texture.Get(), camera, width, height);
        rendered = true;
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

    void press(const Rml::Event& event) {
        if (!primary_button(event)) return;
        pressed = true;
        press_engaged = ignore_drag = false;
        press_at = pointer(event, {});
        press_ctrl = held(event, "ctrl_key");
        press_shift = held(event, "shift_key");
    }

    // A release on the surface before a drag engages is a click, and it ends the pending drag. A press that began on
    // another element never set pressed, and one released off the surface was ended by its drag's end.
    void release(const Rml::Event& event) {
        if (!primary_button(event)) return;
        ignore_drag = false;
        if (!std::exchange(pressed, false) || press_engaged) return;
        if (mode == DragMode::Pending) mode = DragMode::None;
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
        drag_ctrl = held(event, "ctrl_key");
        drag_shift = held(event, "shift_key");
        mode = DragMode::Pending;
    }

    // The gesture starts at the press, so its first step covers the travel through the slop.
    void engage() {
        press_engaged = true;
        if (box_armed) {
            mode = DragMode::Box;
            arm_box(false);
            show_marquee(start);
        } else if (drag_ctrl) {
            mode = DragMode::Object;
            gesture = next_gesture++;
            // The engaging move starts the object drag, so whatever happens before it applies to the drag.
            if (object_drag) object_drag({}, gesture, false);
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
            hide_marquee();
            mode = DragMode::None;
            show_box_state();
            ViewportPointer box;
            box.kind = ViewportPointer::Kind::Box;
            box.box = box_between(start, position);
            box.ctrl = drag_ctrl;
            box.shift = drag_shift;
            return report(box);
        }
        if (mode == DragMode::Orbit) camera.orbit(-orbit_per_pixel * dx, orbit_per_pixel * dy);
        else if (mode == DragMode::Pan) camera.pan(-world_per_pixel() * dx, world_per_pixel() * dy);
        if (mode == DragMode::Object && object_drag) {
            // Where pan() would move the target, which is along the camera's right and up vectors.
            auto moved = camera;
            moved.pan(world_per_pixel() * (position.x - start.x), -world_per_pixel() * (position.y - start.y));
            const auto& to = moved.target;
            const auto& from = camera.target;
            object_drag({to.x - from.x, to.y - from.y, to.z - from.z}, gesture, finished);
            if (closed) return;
        }
        if (finished) mode = DragMode::None;
    }

    // Ends an object drag in progress and reports its gesture, so the module takes back what it recorded.
    bool cancel_object_drag() {
        if (mode != DragMode::Object) return false;
        mode = DragMode::None;
        pressed = false;
        if (cancel_drag) cancel_drag(gesture);
        return true;
    }

    void key(Rml::Event& event) {
        // Ctrl is still held during a Ctrl+drag, so Escape cancels it with any modifier.
        if (event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN) == Rml::Input::KI_ESCAPE &&
                cancel_object_drag())
            return event.StopPropagation();
        if (held(event, "ctrl_key") || held(event, "alt_key") || held(event, "meta_key")) return;
        switch (event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN)) {
        case Rml::Input::KI_B: arm_box(true); break;
        case Rml::Input::KI_ESCAPE:
            if (!box_armed && mode != DragMode::Box) return;
            // A box being dragged, or a press that would become one, ends without a click or a selection.
            if (mode == DragMode::Box || mode == DragMode::Pending) {
                mode = DragMode::None;
                pressed = false;
                hide_marquee();
            }
            arm_box(false);
            break;
        case Rml::Input::KI_LEFT: camera.orbit(-orbit_per_key, 0); break;
        case Rml::Input::KI_RIGHT: camera.orbit(orbit_per_key, 0); break;
        case Rml::Input::KI_UP: camera.orbit(0, orbit_per_key); break;
        case Rml::Input::KI_DOWN: camera.orbit(0, -orbit_per_key); break;
        default: return;
        }
        event.StopPropagation();
    }

    // + and - arrive as text, because RmlUi's GLFW backend reports the main keyboard's +/= and - keys as unknown.
    // The keypad's keys produce the same text.
    void text(Rml::Event& event) {
        const auto typed = event.GetParameter<Rml::String>("text", "");
        if (typed == "+") camera.zoom(1);
        else if (typed == "-") camera.zoom(-1);
        else return;
        event.StopPropagation();
    }

    void process(Rml::Event& event) {
        switch (event.GetId()) {
        case Rml::EventId::Mousedown: press(event); break;
        case Rml::EventId::Mouseup: release(event); break;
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
            camera.zoom(-wheel);
            event.StopPropagation();
            break;
        }
        case Rml::EventId::Keydown: key(event); break;
        case Rml::EventId::Blur:
            // An armed box belongs to the view with focus, so it disarms when the view loses it.
            if (event.GetTargetElement() == surface.get() && box_armed) arm_box(false);
            // An object drag belongs to the view with focus too, and a lost focus cancels it.
            if (event.GetTargetElement() == surface.get()) cancel_object_drag();
            break;
        case Rml::EventId::Textinput: text(event); break;
        default: break;
        }
    }
};

ViewportView::ViewportView(GpuDevice& gpu, DawnBackend& backend, ViewportRenderer& renderer)
    : impl_(std::make_shared<Impl>(gpu, backend, renderer)) {}

ViewportView::~ViewportView() {
    impl_->closed = true;
    impl_->unmount();
}

void ViewportView::mount(Rml::Element& parent, std::string id) {
    auto& impl = *impl_;
    impl.unmount();
    auto* pane = impl.panes.create(id, parent);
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
}

void ViewportView::place(Rect bounds, float framebuffer_scale) {
    auto& impl = *impl_;
    if (!impl.id.empty() && impl.panes.place(impl.id, bounds, framebuffer_scale))
        impl.panes.set_visible(impl.id, true);
    impl.shown = !impl.id.empty();
    if (impl.focus_pending && impl.surface) impl.focus_pending = !impl.surface->Focus();
    impl.resize(impl.pixels(bounds.width, framebuffer_scale), impl.pixels(bounds.height, framebuffer_scale));
    if (impl.needs_render()) impl.render();
}

void ViewportView::hide() {
    auto& impl = *impl_;
    if (!impl.id.empty()) impl.panes.set_visible(impl.id, false);
    impl.shown = false;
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
    const bool pending = impl.mode == DragMode::Pending && impl.drag_ctrl && !impl.box_armed;
    // A Ctrl+press that has not moved yet, whose drag may still begin.
    const bool unmoved = impl.mode == DragMode::None && impl.pressed && impl.press_ctrl && !impl.box_armed;
    if (impl.mode != DragMode::Object && !pending && !unmoved) return;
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

ViewportCamera& ViewportView::camera() { return impl_->camera; }

Rml::Element* ViewportView::element() const { return impl_->surface.get(); }

WGPUTexture ViewportView::texture() const { return impl_->texture.Get(); }

int ViewportView::texture_width() const { return impl_->width; }

int ViewportView::texture_height() const { return impl_->height; }

}
