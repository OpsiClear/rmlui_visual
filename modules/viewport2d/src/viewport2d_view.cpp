#include <rmlui_visual/viewport2d.hpp>

#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include "viewport2d_vectors.hpp"

#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>

namespace rmlui_visual {
namespace {

class Surface final : private Rml::EventListener, public Rml::Element {
public:
    std::function<void(Rml::Element&)> paint;
    std::function<void(Rml::Event&)> input;
    std::function<void()> release;

    explicit Surface(const Rml::String& tag) : Element(tag) {
        SetProperty("position", "relative");
        SetProperty("display", "block");
        SetProperty("width", "100%");
        SetProperty("height", "100%");
        SetProperty("overflow", "hidden");
        SetProperty("tab-index", "auto");
        for (const auto* type : {"mousedown", "mousescroll", "keydown", "keyup", "blur", "dblclick"})
            AddEventListener(type, this);
    }
    ~Surface() override { if (release) release(); }

private:
    void OnRender() override { if (const auto callback = paint) callback(*this); }
    void ProcessEvent(Rml::Event& event) override { if (const auto callback = input) callback(event); }
};

std::string px(double size) { return std::to_string(size) + "px"; }

bool modifier(const Rml::Event& event, const char* key) { return event.GetParameter<int>(key, 0) != 0; }

bool path_tool(Viewport2DTool tool) {
    return tool == Viewport2DTool::Polygon || tool == Viewport2DTool::Polyline;
}

Viewport2DGeometryKind geometry_kind(Viewport2DTool tool) {
    switch (tool) {
    case Viewport2DTool::Rect: return Viewport2DGeometryKind::Rect;
    case Viewport2DTool::Ellipse: return Viewport2DGeometryKind::Ellipse;
    case Viewport2DTool::Polygon: return Viewport2DGeometryKind::Polygon;
    case Viewport2DTool::Points: return Viewport2DGeometryKind::Points;
    default: return Viewport2DGeometryKind::Polyline;
    }
}

}

struct Viewport2DView::Impl final : Rml::EventListener, std::enable_shared_from_this<Impl> {
    wgpu::Device device;
    Rml::RenderInterface& render_interface;
    DawnBackend* backend = nullptr;
    Viewport2DRenderer* renderer = nullptr;
    RmlPanes panes;
    Rml::ObserverPtr<Rml::Element> surface, document, bar, marquee;
    Rml::ObserverPtr<Rml::Element> scale_text;
    TextureViewport presenter;
    wgpu::Texture texture;
    std::uintptr_t handle = 0, custom_handle = 0;
    std::string id;
    Viewport2DState state;
    Callbacks callbacks;
    CustomTextureHook custom;
    std::optional<Viewport2DGeometry> preview;
    std::vector<Point2D> path;
    Point2D start, last;
    std::size_t vertex_ring = 0, vertex_index = 0;
    int width = 0, height = 0, max_side = 8192, button = 0;
    float dpr = 1;
    bool shown = false, dirty = true, focus_pending = false;
    bool pressed = false, panning = false, space = false, additive = false;
    bool vertex_editing = false;

    Impl(GpuDevice& gpu, DawnBackend& backend, Viewport2DRenderer& renderer)
        : device(gpu.device()), render_interface(backend.render_interface()), backend(&backend), renderer(&renderer) {
        wgpu::Limits limits;
        if (device.GetLimits(&limits) == wgpu::Status::Success) max_side = int(limits.maxTextureDimension2D);
    }
    explicit Impl(Rml::RenderInterface& interface) : render_interface(interface) {}

    void release_texture() {
        presenter.reset();
        if (handle) backend->release_texture(handle);
        handle = custom_handle = 0;
        texture = nullptr;
    }

    void detach() {
        if (document) {
            document->RemoveEventListener("mousemove", this, true);
            document->RemoveEventListener("mouseup", this, true);
        }
        if (auto* element = static_cast<Surface*>(surface.get())) {
            element->input = nullptr;
            element->paint = nullptr;
            element->release = nullptr;
        }
        cancel();
        shown = space = false;
        surface.reset();
        document.reset();
        bar.reset();
        scale_text.reset();
        marquee.reset();
        panes.clear();
        release_texture();
        id.clear();
        width = height = 0;
    }

    void resize() {
        if (texture) return;
        wgpu::TextureDescriptor desc;
        desc.size = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        desc.format = wgpu::TextureFormat::RGBA8Unorm;
        desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding |
            wgpu::TextureUsage::CopySrc;
        texture = device.CreateTexture(&desc);
        handle = backend->register_texture(texture.Get());
    }

    void draw(Rml::Element& element) {
        const auto chosen = custom_handle ? custom_handle : handle;
        if (!chosen) return;
        const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rect destination{std::round(offset.x) - offset.x, std::round(offset.y) - offset.y,
            float(width), float(height)};
        presenter.render(render_interface, element, chosen, destination, destination);
    }

    double view_width() const { return width / double(dpr); }
    double view_height() const { return height / double(dpr); }

    Point2D point(const Rml::Event& event) const {
        const auto offset = surface->GetAbsoluteOffset(Rml::BoxArea::Content);
        return {(event.GetParameter<float>("mouse_x", float(last.x * dpr + offset.x)) - std::round(offset.x)) / dpr,
            (event.GetParameter<float>("mouse_y", float(last.y * dpr + offset.y)) - std::round(offset.y)) / dpr};
    }

    Point2D world(Point2D p) const {
        return state.camera.view_to_world(p.x, p.y, view_width(), view_height());
    }

    void camera_changed() {
        dirty = true;
        if (const auto callback = callbacks.camera) callback(state.camera);
    }

    void update_scale() {
        const double per_pixel = state.units_per_world / state.camera.zoom;
        const double limit = std::min(100.0, view_width() / 3) * per_pixel;
        if (!(limit > 0) || !std::isfinite(limit)) {
            bar->SetProperty("display", "none");
            return;
        }
        const auto size = std::pow(10.0, std::floor(std::log10(limit)));
        if (!(size > 0)) { bar->SetProperty("display", "none"); return; }
        const auto value = limit / size >= 5 ? 5 * size : (limit / size >= 2 ? 2 * size : size);
        std::ostringstream label;
        label << value << ' ' << state.unit_name;
        bar->SetProperty("display", "block");
        bar->SetProperty("width", px(value / per_pixel * dpr));
        static_cast<Rml::ElementText*>(scale_text.get())->SetText(label.str());
    }

    void cancel() {
        pressed = panning = vertex_editing = false;
        path.clear();
        preview.reset();
        if (marquee) marquee->SetProperty("display", "none");
        dirty = true;
    }

    void emit(bool finished) {
        dirty = true;
        if (preview && callbacks.geometry) {
            const auto geometry = *preview;
            const auto callback = callbacks.geometry;
            callback(state.active_tool, geometry, finished);
        }
    }

    void set_path(Point2D at, bool finished) {
        if (path.empty()) return;
        auto points = path;
        if (!finished && (points.back().x != at.x || points.back().y != at.y)) points.push_back(at);
        const auto minimum = state.active_tool == Viewport2DTool::Polygon ? 3u : 2u;
        if (finished && points.size() < minimum) return;
        preview = Viewport2DGeometry{points.size() < minimum ? Viewport2DGeometryKind::Polyline :
            geometry_kind(state.active_tool), std::move(points), {}, {}};
        if (finished) path.clear();
        emit(finished);
        if (finished) preview.reset();
    }

    void begin_vertex_edit(Point2D at) {
        double distance = 8;
        for (const auto& item : state.vectors) {
            if (!item.hit_testable || !viewport2d_detail::vector_visible(state, item)) continue;
            const auto check = [&](const std::vector<Point2D>& ring, std::size_t ring_index) {
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const double next = std::hypot(ring[i].x - at.x, ring[i].y - at.y) * state.camera.zoom;
                    if (next >= distance) continue;
                    distance = next;
                    vertex_editing = true;
                    vertex_ring = ring_index;
                    vertex_index = i;
                }
            };
            const auto old_distance = distance;
            check(item.geometry.points, 0);
            for (std::size_t h = 0; h < item.geometry.holes.size(); ++h) check(item.geometry.holes[h], h + 1);
            if (distance < old_distance) preview = item.geometry;
        }
    }

    void select(Point2D at) {
        if (!callbacks.selection) return;
        std::vector<std::string> ids;
        if (std::hypot(at.x - start.x, at.y - start.y) < 3) {
            for (auto it = state.vectors.rbegin(); it != state.vectors.rend(); ++it) {
                if (it->hit_testable && viewport2d_detail::vector_visible(state, *it) &&
                        viewport2d_detail::vector_hit(*it, world(at), state.camera.zoom)) {
                    ids.push_back(it->id);
                    break;
                }
            }
        } else {
            for (const auto& item : state.vectors) {
                if (!item.hit_testable || !viewport2d_detail::vector_visible(state, item) ||
                        item.geometry.points.empty()) continue;
                const auto project = [&](Point2D p) {
                    return state.camera.world_to_view(p.x, p.y, view_width(), view_height());
                };
                const auto first = project(item.geometry.points.front());
                Point2D min = first, max = first;
                for (const auto p : item.geometry.points) {
                    const auto next = project(p);
                    min = {std::min(min.x, next.x), std::min(min.y, next.y)};
                    max = {std::max(max.x, next.x), std::max(max.y, next.y)};
                }
                if (min.x <= std::max(start.x, at.x) && max.x >= std::min(start.x, at.x) &&
                    min.y <= std::max(start.y, at.y) && max.y >= std::min(start.y, at.y)) ids.push_back(item.id);
            }
        }
        const auto callback = callbacks.selection;
        callback(ids, additive);
    }

    void move(Point2D at, bool finished) {
        const auto tool = state.active_tool;
        if (panning) {
            state.camera.pan(at.x - last.x, at.y - last.y);
            if (at.x != last.x || at.y != last.y) camera_changed();
        } else if (tool == Viewport2DTool::Select) {
            if (finished) {
                marquee->SetProperty("display", "none");
                select(at);
            } else {
                marquee->SetProperty("display", "block");
                marquee->SetProperty("left", px(std::min(at.x, start.x) * dpr));
                marquee->SetProperty("top", px(std::min(at.y, start.y) * dpr));
                marquee->SetProperty("width", px(std::abs(at.x - start.x) * dpr));
                marquee->SetProperty("height", px(std::abs(at.y - start.y) * dpr));
            }
        } else if (path_tool(tool)) {
            if (finished) {
                const auto p = world(at);
                if (path.empty() || path.back().x != p.x || path.back().y != p.y) path.push_back(p);
            }
            set_path(world(at), false);
        } else if (preview) {
            const auto p = world(at);
            if (vertex_editing) {
                auto& ring = vertex_ring ? preview->holes[vertex_ring - 1] : preview->points;
                ring[vertex_index] = p;
            } else if (tool == Viewport2DTool::Points || tool == Viewport2DTool::Brush) {
                if (std::hypot(at.x - last.x, at.y - last.y) >= 1) preview->points.push_back(p);
            } else {
                preview->points.back() = p;
            }
            if (tool == Viewport2DTool::Measure) {
                const auto from = preview->points.front();
                std::ostringstream value;
                value << std::hypot(p.x - from.x, p.y - from.y) * state.units_per_world << ' ' << state.unit_name;
                preview->label = value.str();
            }
            emit(finished);
            if (finished) preview.reset();
        }
        last = at;
    }

    void ProcessEvent(Rml::Event& event) override {
        const auto keep_alive = shared_from_this();
        if (!surface || !shown) return;
        const auto type = event.GetId();
        const auto at = point(event);
        if (type == Rml::EventId::Mousedown) {
            if (pressed) return;
            button = event.GetParameter<int>("button", 0);
            if (button != 0 && button != 1 && button != 2) return;
            surface->Focus();
            pressed = true;
            panning = button == 1 || button == 2 || space || modifier(event, "shift_key");
            additive = modifier(event, "ctrl_key");
            last = start = at;
            const auto tool = state.active_tool;
            if (!panning && tool == Viewport2DTool::VertexEdit) begin_vertex_edit(world(at));
            else if (!panning && tool != Viewport2DTool::Select && !path_tool(tool)) {
                const auto p = world(at);
                preview = Viewport2DGeometry{geometry_kind(tool), {p}, {}, {}};
                if (tool != Viewport2DTool::Points && tool != Viewport2DTool::Brush) preview->points.push_back(p);
                emit(false);
            }
        } else if (type == Rml::EventId::Mousemove) {
            if (pressed) move(at, false);
            else if (!path.empty()) set_path(world(at), false);
            else return;
        } else if (type == Rml::EventId::Mouseup) {
            if (!pressed || button != event.GetParameter<int>("button", 0)) return;
            move(at, true);
            pressed = panning = vertex_editing = false;
        } else if (type == Rml::EventId::Dblclick) {
            if (!panning && path_tool(state.active_tool)) {
                pressed = false;
                set_path(world(at), true);
            }
        } else if (type == Rml::EventId::Mousescroll) {
            const auto delta = event.GetParameter<float>("wheel_delta_y", 0.f);
            state.camera.zoom_at(at.x, at.y, view_width(), view_height(), std::exp(-delta * 0.2));
            camera_changed();
        } else if (type == Rml::EventId::Blur) {
            space = false;
            cancel();
        } else {
            const auto key = event.GetParameter<int>("key_identifier", 0);
            const bool down = type == Rml::EventId::Keydown;
            if (key == Rml::Input::KI_SPACE) space = down;
            else if (!down) return;
            else if (key == Rml::Input::KI_ESCAPE) cancel();
            else if (key == Rml::Input::KI_RETURN) set_path(world(last), true);
            else if (key == Rml::Input::KI_LEFT) { state.camera.pan(32, 0); camera_changed(); }
            else if (key == Rml::Input::KI_RIGHT) { state.camera.pan(-32, 0); camera_changed(); }
            else if (key == Rml::Input::KI_UP) { state.camera.pan(0, 32); camera_changed(); }
            else if (key == Rml::Input::KI_DOWN) { state.camera.pan(0, -32); camera_changed(); }
            else {
                double factor = 1;
                if (key == Rml::Input::KI_ADD || key == Rml::Input::KI_OEM_PLUS) factor = 1.25;
                else if (key == Rml::Input::KI_SUBTRACT || key == Rml::Input::KI_OEM_MINUS) factor = 0.8;
                else if (key == Rml::Input::KI_1) {
                    const auto base = std::find_if(state.layers.begin(), state.layers.end(), [](const auto& layer) {
                        return layer.visible && layer.kind != Viewport2DLayerKind::Vector && layer.pixel_size > 0;
                    });
                    const auto pixel = base != state.layers.end() ? base->pixel_size : 1.0;
                    factor = 1 / (pixel * state.camera.zoom * dpr);
                } else return;
                state.camera.zoom_at(view_width() / 2, view_height() / 2, view_width(), view_height(), factor);
                camera_changed();
            }
        }
        event.StopPropagation();
    }
};

Viewport2DView::Viewport2DView(GpuDevice& gpu, DawnBackend& backend, Viewport2DRenderer& renderer)
    : impl_(std::make_shared<Impl>(gpu, backend, renderer)) {}

Viewport2DView::Viewport2DView(Rml::RenderInterface& renderer) : impl_(std::make_shared<Impl>(renderer)) {}

Viewport2DView::~Viewport2DView() { detach(); }

void Viewport2DView::mount(Rml::Element& parent, std::string id) {
    detach();
    auto& impl = *impl_;
    auto* pane = impl.panes.create(id, parent);
    if (!pane) throw std::invalid_argument("Cannot mount viewport under parent: " + id);
    impl.id = std::move(id);
    impl.panes.set_visible(impl.id, false);
    auto* doc = pane->GetOwnerDocument();
    static Rml::ElementInstancerGeneric<Surface> instancer;
    auto element = instancer.InstanceElement(pane, "viewport2d-view", {});
    element->SetInstancer(&instancer);
    auto& surface = static_cast<Surface&>(*element);
    const std::weak_ptr<Impl> weak = impl_;
    surface.paint = [weak](Rml::Element& target) { if (const auto state = weak.lock()) state->draw(target); };
    surface.input = [weak](Rml::Event& event) { if (const auto state = weak.lock()) state->ProcessEvent(event); };
    surface.release = [weak] { if (const auto state = weak.lock()) state->release_texture(); };
    auto* added = pane->AppendChild(std::move(element));
    impl.surface = added->GetObserverPtr();
    impl.document = doc->GetObserverPtr();
    doc->AddEventListener("mousemove", &impl, true);
    doc->AddEventListener("mouseup", &impl, true);

    auto bar = doc->CreateElement("div");
    bar->SetProperty("position", "absolute");
    bar->SetProperty("left", "var(--space-3)");
    bar->SetProperty("bottom", "var(--space-3)");
    bar->SetProperty("text-align", "center");
    bar->SetProperty("white-space", "nowrap");
    bar->SetProperty("color", "var(--vscode-editor-foreground)");
    bar->SetProperty("border-bottom", "var(--border-width) var(--vscode-editor-foreground)");
    bar->SetProperty("background-color", "var(--vscode-editor-background)");
    bar->SetProperty("pointer-events", "none");
    impl.scale_text = bar->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
    impl.bar = added->AppendChild(std::move(bar))->GetObserverPtr();
    auto marquee = doc->CreateElement("div");
    marquee->SetProperty("position", "absolute");
    marquee->SetProperty("border", "var(--border-width) var(--vscode-focusBorder)");
    marquee->SetProperty("display", "none");
    marquee->SetProperty("pointer-events", "none");
    impl.marquee = added->AppendChild(std::move(marquee))->GetObserverPtr();
}

void Viewport2DView::detach() { impl_->detach(); }

void Viewport2DView::place(Rect bounds, float dpr) {
    auto& impl = *impl_;
    if (!impl.surface || !(bounds.width > 0 && bounds.height > 0 && dpr > 0) || !std::isfinite(dpr)) {
        hide();
        return;
    }
    if (impl.panes.place(impl.id, bounds, dpr)) impl.panes.set_visible(impl.id, true);
    impl.shown = true;
    if (impl.focus_pending) impl.focus_pending = !impl.surface->Focus();
    const auto pixels = [&](float size) { return int(std::clamp(std::round(size * double(dpr)), 1.0, double(impl.max_side))); };
    const auto width = pixels(bounds.width), height = pixels(bounds.height);
    if (width != impl.width || height != impl.height) {
        impl.release_texture();
        impl.width = width;
        impl.height = height;
        impl.dirty = true;
    }
    if (impl.dpr != dpr) impl.dirty = true;
    impl.dpr = dpr;
    if (!needs_render()) return;
    impl.custom_handle = impl.custom ? impl.custom(impl.state, width, height, dpr) : 0;
    if (impl.custom_handle) {
        if (impl.handle) {
            const auto custom = impl.custom_handle;
            impl.release_texture();
            impl.custom_handle = custom;
        }
    } else if (impl.renderer) {
        impl.resize();
        impl.renderer->render_with_preview(impl.texture.Get(), impl.state, width, height, dpr,
            impl.preview ? &*impl.preview : nullptr);
    }
    impl.update_scale();
    impl.dirty = false;
}

void Viewport2DView::hide() {
    if (!impl_->id.empty()) impl_->panes.set_visible(impl_->id, false);
    impl_->shown = false;
    impl_->space = false;
    impl_->cancel();
}

void Viewport2DView::focus() { impl_->focus_pending = !impl_->surface || !impl_->surface->Focus(); }

void Viewport2DView::set_state(Viewport2DState state) {
    if (impl_->state.active_tool != state.active_tool || impl_->state.view_id != state.view_id) impl_->cancel();
    impl_->state = std::move(state);
    impl_->dirty = true;
}

const Viewport2DState& Viewport2DView::state() const { return impl_->state; }

void Viewport2DView::set_callbacks(Callbacks callbacks) { impl_->callbacks = std::move(callbacks); }

void Viewport2DView::set_custom_texture_hook(CustomTextureHook hook) {
    impl_->custom = std::move(hook);
    impl_->dirty = true;
}

bool Viewport2DView::needs_render() const {
    return impl_->shown && impl_->surface && (impl_->dirty ||
        (!impl_->custom_handle && impl_->renderer && impl_->renderer->needs_render()));
}

}

