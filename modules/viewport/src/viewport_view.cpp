#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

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
// WebGPU's default maxTextureDimension2D, for a device that does not report its limits.
constexpr int default_max_side = 8192;
constexpr auto surface_tag = "viewport-view";

enum class DragMode { None, Orbit, Pan, Object, Box };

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
                {"mousedown", "mouseup", "dragstart", "drag", "dragend", "mousescroll", "keydown", "textinput"})
            AddEventListener(type, this);
    }

private:
    void OnRender() override {
        if (render) render(*this);
    }
    void ProcessEvent(Rml::Event& event) override {
        if (input) input(event);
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
    std::function<void(const ViewportPointer&)> pointer_callback;
    RmlPanes panes;
    std::string id;
    Rml::ObserverPtr<Rml::Element> surface, marquee;
    TextureViewport viewport;
    wgpu::Texture texture;
    std::uintptr_t handle = 0;
    int width = 0, height = 0, max_side = 0;
    // The drag in progress. Its mode comes from the modifiers held when it began, and positions are framebuffer
    // pixels in the content context.
    DragMode mode = DragMode::None;
    Rml::Vector2f start, last;
    std::int64_t gesture = 0, next_gesture = 1;
    // The press of the primary button in progress, which becomes a click unless a drag starts before the release.
    bool pressed = false, press_dragged = false, press_ctrl = false, press_shift = false;
    Rml::Vector2f press_at;
    // B arms a box for the next drag. A box drag keeps the modifiers held when it began.
    bool box_armed = false, box_ctrl = false, box_shift = false;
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
        pressed = box_armed = false;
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
        press_dragged = false;
        press_at = pointer(event, {});
        press_ctrl = held(event, "ctrl_key");
        press_shift = held(event, "shift_key");
    }

    void release(const Rml::Event& event) {
        if (!primary_button(event) || !std::exchange(pressed, false) || press_dragged) return;
        const auto origin = texture_origin();
        ViewportPointer click;
        click.x = press_at.x - origin.x;
        click.y = press_at.y - origin.y;
        click.ctrl = press_ctrl;
        click.shift = press_shift;
        report(click);
    }

    void begin_drag(const Rml::Event& event) {
        press_dragged = true;
        start = last = pointer(event, {});
        if (std::exchange(box_armed, false)) {
            mode = DragMode::Box;
            box_ctrl = held(event, "ctrl_key");
            box_shift = held(event, "shift_key");
            show_marquee(start);
        } else if (held(event, "ctrl_key")) {
            mode = DragMode::Object;
            gesture = next_gesture++;
            // The press starts the object drag, so whatever happens before the first move applies to it.
            if (object_drag) object_drag({}, gesture, false);
        } else {
            mode = held(event, "shift_key") ? DragMode::Pan : DragMode::Orbit;
        }
    }

    // Moves the scene with the pointer, or reports the object's offset since the drag began.
    void drag(const Rml::Event& event, bool finished) {
        if (mode == DragMode::None) return;
        const auto position = pointer(event, last);
        const double dx = position.x - last.x, dy = position.y - last.y;
        last = position;
        if (mode == DragMode::Box) {
            show_marquee(position);
            if (!finished) return;
            if (marquee) marquee->SetProperty("display", "none");
            mode = DragMode::None;
            ViewportPointer box;
            box.kind = ViewportPointer::Kind::Box;
            box.box = box_between(start, position);
            box.ctrl = box_ctrl;
            box.shift = box_shift;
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
        }
        if (finished) mode = DragMode::None;
    }

    void key(Rml::Event& event) {
        if (held(event, "ctrl_key") || held(event, "alt_key") || held(event, "meta_key")) return;
        switch (event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN)) {
        case Rml::Input::KI_B: box_armed = true; break;
        case Rml::Input::KI_ESCAPE:
            if (!std::exchange(box_armed, false)) return;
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
        case Rml::EventId::Dragend: drag(event, true); break;
        case Rml::EventId::Mousescroll: {
            // RmlUi reports scrolling up as a negative delta, which zooms in.
            const float wheel = event.GetParameter<float>("wheel_delta_y", 0.f);
            if (wheel == 0) return;
            camera.zoom(-wheel);
            event.StopPropagation();
            break;
        }
        case Rml::EventId::Keydown: key(event); break;
        case Rml::EventId::Textinput: text(event); break;
        default: break;
        }
    }
};

ViewportView::ViewportView(GpuDevice& gpu, DawnBackend& backend, ViewportRenderer& renderer)
    : impl_(std::make_unique<Impl>(gpu, backend, renderer)) {}

ViewportView::~ViewportView() = default;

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
    surface.render = [&impl](Rml::Element& target) { impl.draw(target); };
    surface.input = [&impl](Rml::Event& event) { impl.process(event); };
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
    impl.resize(impl.pixels(bounds.width, framebuffer_scale), impl.pixels(bounds.height, framebuffer_scale));
    if (impl.needs_render()) impl.render();
}

void ViewportView::hide() {
    auto& impl = *impl_;
    if (!impl.id.empty()) impl.panes.set_visible(impl.id, false);
}

void ViewportView::on_object_drag(ObjectDrag drag) { impl_->object_drag = std::move(drag); }

void ViewportView::on_pointer(std::function<void(const ViewportPointer&)> pointer) {
    impl_->pointer_callback = std::move(pointer);
}

void ViewportView::invalidate() { impl_->invalid = true; }

bool ViewportView::needs_render() const { return impl_->needs_render(); }

ViewportCamera& ViewportView::camera() { return impl_->camera; }

Rml::Element* ViewportView::element() const { return impl_->surface.get(); }

WGPUTexture ViewportView::texture() const { return impl_->texture.Get(); }

int ViewportView::texture_width() const { return impl_->width; }

int ViewportView::texture_height() const { return impl_->height; }

}
