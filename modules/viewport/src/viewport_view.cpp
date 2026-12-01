#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/Element.h>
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

enum class DragMode { None, Orbit, Pan, Object };

// Fills its pane, draws the view's texture and forwards its own input events to the view, which clears both
// callbacks before it goes.
class SurfaceElement final : private Rml::EventListener, public Rml::Element {
public:
    std::function<void(Rml::Element&)> render;
    std::function<void(Rml::Event&)> input;

    explicit SurfaceElement(const Rml::String& tag) : Element(tag) {
        SetProperty("display", "block");
        SetProperty("width", "100%");
        SetProperty("height", "100%");
        SetProperty("drag", "drag");
        SetProperty("tab-index", "auto");
        for (const char* type : {"dragstart", "drag", "dragend", "mousescroll", "keydown", "textinput"})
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

}

struct ViewportView::Impl {
    wgpu::Device device;
    DawnBackend& backend;
    ViewportRenderer& renderer;
    ViewportCamera camera;
    ObjectDrag object_drag;
    RmlPanes panes;
    std::string id;
    Rml::ObserverPtr<Rml::Element> surface;
    TextureViewport viewport;
    wgpu::Texture texture;
    std::uintptr_t handle = 0;
    int width = 0, height = 0, max_side = 0;
    // The drag in progress. Its mode comes from the modifiers held when it began, and positions are framebuffer
    // pixels in the content context.
    DragMode mode = DragMode::None;
    Rml::Vector2f start, last;
    std::int64_t gesture = 0, next_gesture = 1;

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
        panes.clear();
        id.clear();
        mode = DragMode::None;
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

    void draw(Rml::Element& element) {
        if (!handle) return;
        // One texel per framebuffer pixel, on whole pixels as RmlUi draws backgrounds.
        const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rect destination{std::round(offset.x) - offset.x, std::round(offset.y) - offset.y,
            static_cast<float>(width), static_cast<float>(height)};
        viewport.render(backend.render_interface(), element, handle, destination, destination);
    }

    // World units per framebuffer pixel on the view plane through the target.
    double world_per_pixel() const {
        return 2 * camera.distance * std::tan(camera.fov_y_degrees * pi / 360) / std::max(height, 1);
    }

    void begin_drag(const Rml::Event& event) {
        start = last = pointer(event, {});
        if (held(event, "ctrl_key")) {
            mode = DragMode::Object;
            gesture = next_gesture++;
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
    impl.surface = pane->AppendChild(std::move(element))->GetObserverPtr();
}

void ViewportView::place(Rect bounds, float framebuffer_scale) {
    auto& impl = *impl_;
    if (!impl.id.empty() && impl.panes.place(impl.id, bounds, framebuffer_scale))
        impl.panes.set_visible(impl.id, true);
    impl.resize(impl.pixels(bounds.width, framebuffer_scale), impl.pixels(bounds.height, framebuffer_scale));
    impl.renderer.render(impl.texture.Get(), impl.camera, impl.width, impl.height);
}

void ViewportView::hide() {
    auto& impl = *impl_;
    if (!impl.id.empty()) impl.panes.set_visible(impl.id, false);
}

void ViewportView::on_object_drag(ObjectDrag drag) { impl_->object_drag = std::move(drag); }

ViewportCamera& ViewportView::camera() { return impl_->camera; }

Rml::Element* ViewportView::element() const { return impl_->surface.get(); }

WGPUTexture ViewportView::texture() const { return impl_->texture.Get(); }

int ViewportView::texture_width() const { return impl_->width; }

int ViewportView::texture_height() const { return impl_->height; }

}
