#include <rmlui_visual/viewport2d.hpp>

#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include "viewport2d_vectors.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cmath>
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

void style_readout(Rml::Element& element) {
    element.SetProperty("color", "var(--vscode-editorWidget-foreground)");
    element.SetProperty("background-color", "var(--vscode-editorWidget-background)");
    element.SetProperty("pointer-events", "none");
}

void set_inline(Rml::Element& element, Rml::PropertyId id, const Rml::Property& value) {
    const auto* current = element.GetLocalProperty(id);
    if (!current || current->source || *current != value) element.SetProperty(id, value);
}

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
    Rml::ObserverPtr<Rml::Element> surface, document, bar, bar_line, marquee;
    Rml::ObserverPtr<Rml::Element> readout, scale_text, empty_text, measure_text, zoom_label, zoom_text,
        calibration_text;
    Rml::ObserverPtr<Rml::Element> tile_status_text;
    struct Label {
        Rml::ObserverPtr<Rml::Element> node;
        const Viewport2DVectorItem* item = nullptr;
    };
    std::vector<Label> labels;
    std::size_t visible_labels = 0;
    float label_line = 0;
    bool has_labels = false, labels_dirty = true;
    TextureViewport presenter;
    wgpu::Texture texture;
    std::uintptr_t handle = 0, custom_handle = 0;
    std::string id, edited_item_id;
    std::string last_cursor, last_tile_status;
    bool last_tile_failed = false;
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
    std::uint64_t language = 0;
    bool pressed = false, panning = false, last_was_pan = false, space = false, additive = false;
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
        readout.reset();
        labels.clear();
        visible_labels = 0;
        bar.reset();
        scale_text.reset();
        calibration_text.reset();
        empty_text.reset();
        tile_status_text.reset();
        zoom_label.reset();
        zoom_text.reset();
        marquee.reset();
        panes.clear();
        last_cursor.clear();
        last_tile_status.clear();
        last_tile_failed = false;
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
        state.fit_layer_id.clear();
        dirty = labels_dirty = true;
        if (const auto callback = callbacks.camera) callback(state.camera);
    }

    void show_status(Rml::ObserverPtr<Rml::Element>& text, const char* class_name, const std::string& label) {
        if (label.empty()) {
            if (text) surface->RemoveChild(text->GetParentNode());
            text.reset();
            return;
        }
        if (!text) {
            auto* doc = surface->GetOwnerDocument();
            auto message = doc->CreateElement("div");
            message->SetClass(class_name, true);
            message->SetAttribute("role", "status");
            message->SetAttribute("aria-live", "polite");
            message->SetProperty("text-align", "center");
            message->SetProperty("color", "var(--vscode-editor-foreground)");
            message->SetProperty("background-color", "var(--vscode-editor-background)");
            message->SetProperty("padding", "var(--space-3)");
            message->SetProperty("pointer-events", "none");
            text = message->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
            surface->AppendChild(std::move(message));
        }
        static_cast<Rml::ElementText*>(text.get())->SetText(label);
    }

    void fit_layer() {
        if (!state.fit_layer_id.empty() && state.empty_message.empty() && width && height) {
            const auto layer = std::find_if(state.layers.begin(), state.layers.end(),
                [&](const auto& item) { return item.id == state.fit_layer_id; });
            if (layer != state.layers.end()) {
                state.camera.fit_bounds({0, 0, layer->width * layer->pixel_size, layer->height * layer->pixel_size},
                    view_width(), view_height());
            }
        }
    }

    void hide_labels_from(std::size_t count) {
        while (visible_labels > count)
            labels[--visible_labels].node->SetProperty("display", "none");
    }

    void show_label(std::size_t index, const Viewport2DVectorItem& item, const Viewport2DLabelBox& box) {
        if (index == labels.size()) {
            auto* doc = surface->GetOwnerDocument();
            auto node = doc->CreateElement("div");
            node->SetClass("viewport2d-label", true);
            style_readout(*node);
            node->SetProperty("position", "absolute");
            node->SetProperty("box-sizing", "border-box");
            node->SetProperty("overflow", "hidden");
            node->SetProperty("white-space", "nowrap");
            node->SetProperty("font-weight", "normal");
            node->SetProperty("text-transform", "none");
            node->SetProperty("focus", "none");
            node->AppendChild(doc->CreateTextNode(""));
            labels.push_back({surface->InsertBefore(std::move(node), readout.get())->GetObserverPtr()});
        }
        auto& slot = labels[index];
        auto& node = *slot.node.get();
        if (index == visible_labels) {
            node.SetProperty("display", "block");
            ++visible_labels;
        }
        if (slot.item != &item) {
            slot.item = &item;
            auto* text = static_cast<Rml::ElementText*>(node.GetFirstChild());
            // RmlUi decodes entities even in a text node.
            if (item.label.find('&') == std::string::npos) text->SetText(item.label);
            else text->SetText(Rml::StringUtilities::EncodeRml(item.label));
            const auto color = item.selected ? item.selected_stroke : item.stroke;
            set_inline(node, Rml::PropertyId::BorderLeftColor,
                Rml::Property(Rml::Colourb(color.r, color.g, color.b, color.a), Rml::Unit::COLOUR));
        }
        const auto length = [&](Rml::PropertyId id, double pixels) {
            set_inline(node, id, Rml::Property(float(std::round(pixels)), Rml::Unit::PX));
        };
        const auto unit = label_line / 16;
        length(Rml::PropertyId::Left, box.x * dpr);
        length(Rml::PropertyId::Top, box.y * dpr);
        length(Rml::PropertyId::MaxWidth, box.width * dpr);
        length(Rml::PropertyId::Height, box.height * dpr);
        length(Rml::PropertyId::LineHeight, label_line);
        length(Rml::PropertyId::BorderLeftWidth, 2 * unit);
        length(Rml::PropertyId::PaddingLeft, 4 * unit);
        length(Rml::PropertyId::PaddingRight, 4 * unit);
        length(Rml::PropertyId::PaddingTop, 2 * unit);
    }

    void update_labels() {
        if (!has_labels || width <= 0 || height <= 0) {
            hide_labels_from(0);
            return;
        }
        const auto line = design_metric(*surface.get(), "--line-tight") *
            surface->GetContext()->GetDensityIndependentPixelRatio();
        if (!labels_dirty && line == label_line) return;
        labels_dirty = false;
        label_line = line;
        const auto w = view_width(), h = view_height();
        Viewport2DLabelLayout layout(w, h, line / dpr, dpr);
        std::size_t count = 0;
        for (bool selected : {true, false}) {
            for (const auto& item : state.vectors) {
                if (layout.full()) break;
                if (item.selected != selected || !item.label_anchor || item.label.empty() ||
                        !viewport2d_detail::vector_visible(state, item)) continue;
                const auto anchor = *item.label_anchor;
                if (auto box = layout.place(state.camera.world_to_view(anchor.x, anchor.y, w, h)))
                    show_label(count++, item, *box);
            }
        }
        hide_labels_from(count);
    }

    void update_empty() {
        if (!surface) return;
        const bool empty = !state.empty_message.empty();
        surface->SetProperty("tab-index", empty ? "none" : "auto");
        if (empty) {
            space = false;
            release_texture();
            readout->SetProperty("display", "none");
            show_status(tile_status_text, "viewport2d-status", {});
            hide_labels_from(0);
        }
        show_status(empty_text, "viewport2d-empty", state.empty_message);
    }

    bool has_vertex_near(Point2D at) const {
        const double tol = state.camera.zoom > 0 ? 8.0 / state.camera.zoom : 0.0;
        const double max_dist_sq = tol * tol;
        const auto layer_visible = [&](std::string_view layer_id) {
            for (const auto& layer : state.layers) {
                if (layer.id == layer_id) return layer.visible && layer.opacity > 0;
            }
            return true;
        };
        for (const auto& item : state.vectors) {
            if (!item.hit_testable || !item.editable ||
                    item.geometry.kind == Viewport2DGeometryKind::Rect ||
                    item.geometry.kind == Viewport2DGeometryKind::Ellipse ||
                    !layer_visible(item.layer_id)) continue;
            const auto check_ring = [&](const std::vector<Point2D>& ring) {
                for (const auto& pt : ring) {
                    const double dx = pt.x - at.x;
                    if (std::abs(dx) >= tol) continue;
                    const double dy = pt.y - at.y;
                    if (std::abs(dy) >= tol) continue;
                    if (dx * dx + dy * dy < max_dist_sq) return true;
                }
                return false;
            };
            if (check_ring(item.geometry.points)) return true;
            for (const auto& hole : item.geometry.holes)
                if (check_ring(hole)) return true;
        }
        return false;
    }

    void update_cursor() {
        if (!surface) return;
        const char* cursor = "auto";
        if (panning || space) cursor = "move";
        else if (state.active_tool == Viewport2DTool::VertexEdit)
            cursor = (vertex_editing || has_vertex_near(world(last))) ? "pointer" : "auto";
        else if (state.active_tool != Viewport2DTool::Select) cursor = "cross";
        if (last_cursor == cursor) return;
        last_cursor = cursor;
        surface->SetProperty("cursor", cursor);
    }

    void update_tile_status() {
        if (!surface) return;
        if (!state.empty_message.empty() || custom_handle || !renderer) {
            if (!last_tile_status.empty() || tile_status_text) {
                last_tile_status.clear();
                last_tile_failed = false;
                show_status(tile_status_text, "viewport2d-status", {});
            }
            return;
        }
        const bool failed = renderer->has_failed_tiles();
        const bool busy = renderer->loading();
        const std::string label(failed ? localize("Some tiles failed to load") :
            busy ? localize("Loading tiles...") : std::string_view());
        const bool created = !tile_status_text && !label.empty();
        if (!created && label == last_tile_status && failed == last_tile_failed) return;
        last_tile_status = label;
        last_tile_failed = failed;
        show_status(tile_status_text, "viewport2d-status", label);
        if (tile_status_text) {
            auto* el = tile_status_text->GetParentNode();
            if (created) {
                el->SetProperty("position", "absolute");
                el->SetProperty("top", "var(--space-3)");
                el->SetProperty("right", "var(--space-3)");
                el->SetProperty("padding", "var(--space-2) var(--space-3)");
                el->SetProperty("border-radius", "var(--radius)");
                el->SetProperty("font-size", "var(--font-caption)");
                el->SetProperty("border-width", "var(--border-width)");
            }
            el->SetProperty("color", failed ? "var(--vscode-errorForeground)" : "var(--vscode-editorWidget-foreground)");
            el->SetProperty("background-color", failed ?
                "var(--vscode-inputValidation-errorBackground)" : "var(--vscode-editorWidget-background)");
            el->SetProperty("border-color", failed ?
                "var(--vscode-inputValidation-errorBorder)" : "var(--vscode-editorWidget-border)");
        }
    }

    void name_readout() {
        language = language_revision();
        bar->SetAttribute("aria-label", std::string(localize("Horizontal scale")));
        static_cast<Rml::ElementText*>(zoom_label.get())->SetText(std::string(localize("Zoom")) + " ");
        zoom_text->GetParentNode()->SetAttribute("aria-label", std::string(localize("Digital zoom")));
        dirty = true;
    }

    void update_scale() {
        readout->SetProperty("display", "flex");
        const auto scale = state.scale();
        const auto& camera = state.camera;
        const auto source = std::find_if(state.layers.begin(), state.layers.end(), [](const auto& layer) {
            return layer.visible && layer.kind != Viewport2DLayerKind::Vector && layer.pixel_size > 0;
        });
        auto calibration = state.source_scale_caption;
        if (!calibration.empty()) calibration += " \xc2\xb7 ";
        calibration += scale.unit == "px" ? std::string(localize("Calibration unknown")) :
            scale.pixel_size(source == state.layers.end() ? 1. : source->pixel_size);
        static_cast<Rml::ElementText*>(zoom_text.get())->SetText(viewport2d_zoom_percent(camera.zoom));
        static_cast<Rml::ElementText*>(calibration_text.get())->SetText(calibration);
        const auto ruler = scale.unit == "px" ? Viewport2DRuler{} :
            scale.ruler(view_width(), camera.zoom, camera.rotation_deg);
        bar->SetProperty("display", ruler.pixels > 0 ? "flex" : "none");
        if (ruler.pixels > 0) {
            if (bar_line) bar_line->SetProperty("width", px(ruler.pixels * dpr));
            static_cast<Rml::ElementText*>(scale_text.get())->SetText(ruler.label);
        }
    }

    void cancel() {
        pressed = panning = vertex_editing = false;
        edited_item_id.clear();
        path.clear();
        preview.reset();
        if (marquee) marquee->SetProperty("display", "none");
        if (measure_text) show_status(measure_text, "viewport2d-measure", {});
        update_cursor();
        dirty = true;
    }

    void emit(bool finished) {
        dirty = true;
        if (preview && state.active_tool == Viewport2DTool::Measure) {
            const bool created = !measure_text;
            show_status(measure_text, "viewport2d-measure", preview->label);
            if (created && measure_text) {
                auto* el = measure_text->GetParentNode();
                style_readout(*el);
                el->SetProperty("position", "absolute");
                el->SetProperty("right", "var(--space-3)");
                el->SetProperty("bottom", "var(--space-3)");
                el->SetProperty("padding", "var(--space-2) var(--space-3)");
            }
        }
        if (state.read_only) return;
        if (preview) {
            const auto geometry = *preview;
            if (vertex_editing && !edited_item_id.empty() && callbacks.item_geometry) {
                const auto item_cb = callbacks.item_geometry;
                item_cb(edited_item_id, state.active_tool, geometry, finished);
            }
            if (callbacks.geometry) {
                const auto callback = callbacks.geometry;
                callback(state.active_tool, geometry, finished);
            }
        }
    }

    void set_path(Point2D at, bool finished, bool append_at = true) {
        if (path.empty()) return;
        auto points = path;
        const bool same = points.back().x == at.x && points.back().y == at.y;
        const bool micro = std::hypot((at.x - points.back().x) * state.camera.zoom,
            (at.y - points.back().y) * state.camera.zoom) < 2.0;
        if (append_at && !same && (!finished || !micro)) points.push_back(at);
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
        edited_item_id.clear();
        for (const auto& item : state.vectors) {
            if (!item.hit_testable || !item.editable ||
                    item.geometry.kind == Viewport2DGeometryKind::Rect ||
                    item.geometry.kind == Viewport2DGeometryKind::Ellipse ||
                    !viewport2d_detail::vector_visible(state, item)) continue;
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
            if (distance < old_distance) {
                preview = item.geometry;
                edited_item_id = item.id;
            }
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
                const bool same = !path.empty() && path.back().x == p.x && path.back().y == p.y;
                const bool micro = !path.empty() &&
                    std::hypot((p.x - path.back().x) * state.camera.zoom,
                        (p.y - path.back().y) * state.camera.zoom) < 2.0;
                if (path.empty() || (!same && !micro)) path.push_back(p);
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
                preview->label = state.scale().distance({p.x - from.x, p.y - from.y});
            }
            emit(finished);
            if (finished) preview.reset();
        }
        last = at;
    }

    void ProcessEvent(Rml::Event& event) override {
        const auto keep_alive = shared_from_this();
        if (!surface || !shown || !state.empty_message.empty() || width <= 0 || height <= 0) return;
        const auto type = event.GetId();
        const auto at = point(event);
        if (type == Rml::EventId::Mousedown) {
            const int btn = event.GetParameter<int>("button", 0);
            if (pressed) {
                if (btn == button) cancel();
                else return;
            }
            if (btn != 0 && btn != 1 && btn != 2) return;
            button = btn;
            surface->Focus();
            pressed = true;
            panning = button == 1 || button == 2 || space || modifier(event, "shift_key");
            last_was_pan = panning;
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
            update_cursor();
        } else if (type == Rml::EventId::Mousemove) {
            if (pressed) move(at, false);
            else {
                auto* target = event.GetTargetElement();
                while (target && target != surface) target = target->GetParentNode();
                if (target == surface) {
                    last = at;
                    if (!path.empty()) set_path(world(at), false);
                    update_cursor();
                }
                return;
            }
        } else if (type == Rml::EventId::Mouseup) {
            if (!pressed || button != event.GetParameter<int>("button", 0)) return;
            move(at, true);
            pressed = panning = vertex_editing = false;
            edited_item_id.clear();
            update_cursor();
        } else if (type == Rml::EventId::Dblclick) {
            if (!panning && !last_was_pan && path_tool(state.active_tool)) {
                pressed = false;
                set_path(world(at), true);
                update_cursor();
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
            if (key == Rml::Input::KI_SPACE) {
                space = down;
                update_cursor();
            }
            else if (!down) return;
            else if (key == Rml::Input::KI_ESCAPE) cancel();
            else if ((key == Rml::Input::KI_BACK || (key == Rml::Input::KI_Z && modifier(event, "ctrl_key"))) &&
                    path_tool(state.active_tool) && !path.empty()) {
                path.pop_back();
                if (path.empty()) {
                    preview.reset();
                    dirty = true;
                } else {
                    set_path(world(last), false);
                }
            }
            else if (key == Rml::Input::KI_RETURN) set_path(world(last), true, false);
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

    auto readout = doc->CreateElement("div");
    readout->SetClass("viewport2d-readout", true);
    readout->SetProperty("position", "absolute");
    readout->SetProperty("left", "var(--space-3)");
    readout->SetProperty("right", "var(--space-3)");
    readout->SetProperty("bottom", "var(--space-3)");
    readout->SetProperty("padding", "var(--space-2) var(--space-3)");
    readout->SetProperty("flex-wrap", "wrap");
    readout->SetProperty("align-items", "flex-end");
    readout->SetProperty("column-gap", "var(--space-4)");
    readout->SetProperty("row-gap", "var(--space-2)");
    style_readout(*readout);
    auto bar = doc->CreateElement("div");
    bar->SetClass("viewport2d-scale", true);
    bar->SetProperty("display", "flex");
    bar->SetProperty("flex-direction", "column");
    bar->SetProperty("align-items", "flex-start");
    bar->SetProperty("white-space", "nowrap");
    bar->SetProperty("flex-shrink", "0");
    impl.scale_text = bar->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
    auto bar_line = doc->CreateElement("div");
    bar_line->SetProperty("height", "var(--space-chip-y)");
    bar_line->SetProperty("margin-top", "var(--space-2)");
    bar_line->SetProperty("background-color", "var(--vscode-editorWidget-foreground)");
    impl.bar_line = bar->AppendChild(std::move(bar_line))->GetObserverPtr();
    impl.bar = readout->AppendChild(std::move(bar))->GetObserverPtr();
    auto values = doc->CreateElement("div");
    impl.zoom_label = values->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
    auto zoom = doc->CreateElement("span");
    zoom->SetClass("viewport2d-zoom", true);
    impl.zoom_text = zoom->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
    values->AppendChild(std::move(zoom));
    auto calibration = doc->CreateElement("div");
    calibration->SetClass("viewport2d-calibration", true);
    impl.calibration_text = calibration->AppendChild(doc->CreateTextNode(""))->GetObserverPtr();
    values->AppendChild(std::move(calibration));
    readout->AppendChild(std::move(values));
    impl.readout = added->AppendChild(std::move(readout))->GetObserverPtr();
    impl.name_readout();
    auto marquee = doc->CreateElement("div");
    marquee->SetProperty("position", "absolute");
    marquee->SetProperty("border", "var(--border-width) var(--vscode-focusBorder)");
    marquee->SetProperty("display", "none");
    marquee->SetProperty("pointer-events", "none");
    impl.marquee = added->AppendChild(std::move(marquee))->GetObserverPtr();
    if (!impl.state.empty_message.empty()) impl.update_empty();
}

void Viewport2DView::detach() { impl_->detach(); }

void Viewport2DView::place(Rect bounds, float dpr) {
    auto& impl = *impl_;
    if (!impl.surface || !(bounds.width > 0 && bounds.height > 0 && dpr > 0) || !std::isfinite(dpr)) {
        hide();
        return;
    }
    if (impl.panes.place(impl.id, bounds, dpr)) impl.panes.set_visible(impl.id, true);
    if (impl.language != language_revision()) impl.name_readout();
    impl.shown = true;
    const auto pixels = [&](float size) { return int(std::clamp(std::round(size * double(dpr)), 1.0, double(impl.max_side))); };
    const auto width = pixels(bounds.width), height = pixels(bounds.height);
    const bool resized = width != impl.width || height != impl.height;
    if (resized) {
        impl.release_texture();
        impl.width = width;
        impl.height = height;
    }
    if (!impl.state.empty_message.empty()) {
        impl.dpr = dpr;
        return;
    }
    if (impl.focus_pending) impl.focus_pending = !impl.surface->Focus();
    if (resized || impl.dpr != dpr) {
        impl.dpr = dpr;
        impl.fit_layer();
        impl.dirty = impl.labels_dirty = true;
    }
    impl.update_labels();
    impl.update_tile_status();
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
    impl.update_tile_status();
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
    if (state.read_only && state.active_tool != Viewport2DTool::Measure) state.active_tool = Viewport2DTool::Select;
    const bool empty_changed = impl_->state.empty_message != state.empty_message;
    const bool new_view = impl_->state.view_id != state.view_id;
    const auto& old = impl_->state;
    const auto spacing = state.microns_per_world.value_or(Point2D{});
    const auto previous = old.microns_per_world.value_or(Point2D{});
    const bool recalibrated = state.active_tool == Viewport2DTool::Measure &&
        (old.unit_name != state.unit_name || old.units_per_world != state.units_per_world ||
         spacing.x != previous.x || spacing.y != previous.y);
    bool cancel_edit = empty_changed || new_view || old.active_tool != state.active_tool || old.read_only != state.read_only || recalibrated;
    if (!cancel_edit && impl_->vertex_editing) {
        const auto item = std::find_if(state.vectors.begin(), state.vectors.end(),
            [&](const auto& entry) { return entry.id == impl_->edited_item_id; });
        const bool valid_target = item != state.vectors.end() && item->hit_testable && item->editable &&
            item->geometry.kind != Viewport2DGeometryKind::Rect &&
            item->geometry.kind != Viewport2DGeometryKind::Ellipse &&
            viewport2d_detail::vector_visible(state, *item) &&
            (impl_->vertex_ring == 0
                ? impl_->vertex_index < item->geometry.points.size()
                : (impl_->vertex_ring - 1 < item->geometry.holes.size() &&
                   impl_->vertex_index < item->geometry.holes[impl_->vertex_ring - 1].size()));
        if (!valid_target) cancel_edit = true;
    }
    if (cancel_edit)
        impl_->cancel();
    // Empty views skip render(), so the renderer never sees their layers disappear.
    if (impl_->renderer && !state.empty_message.empty() && (new_view || impl_->state.empty_message.empty()))
        impl_->renderer->reset_view();
    for (auto& label : impl_->labels) label.item = nullptr;
    impl_->has_labels = std::any_of(state.vectors.begin(), state.vectors.end(),
        [](const auto& item) { return item.label_anchor && !item.label.empty(); });
    impl_->labels_dirty = true;
    impl_->state = std::move(state);
    if (impl_->surface) impl_->fit_layer();
    if (empty_changed) impl_->update_empty();
    impl_->update_cursor();
    impl_->dirty = true;
}

const Viewport2DState& Viewport2DView::state() const { return impl_->state; }

void Viewport2DView::set_callbacks(Callbacks callbacks) { impl_->callbacks = std::move(callbacks); }

void Viewport2DView::set_custom_texture_hook(CustomTextureHook hook) {
    impl_->custom = std::move(hook);
    impl_->dirty = true;
}

bool Viewport2DView::needs_render() const {
    return impl_->shown && impl_->surface && impl_->state.empty_message.empty() && (impl_->dirty ||
        (!impl_->custom_handle && impl_->renderer && impl_->renderer->needs_render()));
}

}

