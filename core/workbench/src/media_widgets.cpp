#include <rmlui_visual/media_widgets.hpp>
#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

bool has_area(Rect rect) {
    return rect.width > 0 && rect.height > 0 &&
        std::isfinite(rect.x) && std::isfinite(rect.y) &&
        std::isfinite(rect.x + rect.width) && std::isfinite(rect.y + rect.height);
}

void add_quad(Rml::Mesh& mesh, float left, float top, float right, float bottom,
        Rml::ColourbPremultiplied color, float u0 = 0.f, float v0 = 0.f, float u1 = 1.f, float v1 = 1.f) {
    if (right <= left || bottom <= top) return;
    const int base = static_cast<int>(mesh.vertices.size());
    mesh.vertices.insert(mesh.vertices.end(), {
        {{left, top}, color, {u0, v0}},
        {{right, top}, color, {u1, v0}},
        {{right, bottom}, color, {u1, v1}},
        {{left, bottom}, color, {u0, v1}}
    });
    mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

// The color of a --vscode-* variable on the element, transparent when its value is not a color, or none when the
// element has no such variable or RmlUi cannot resolve it.
std::optional<Rml::ColourbPremultiplied> variable_color(Rml::Element& element, const Rml::String& variable) {
    const Rml::ColourbPremultiplied transparent(0, 0);
    const auto* property = element.GetProperty(variable);
    if (!property) return {};
    Rml::PropertyDictionary dictionary;
    if (!Rml::StyleSheetSpecification::ParsePropertyDeclaration(dictionary, "color", property->ToString()))
        return transparent;
    const auto* color = dictionary.GetProperty(Rml::PropertyId::Color);
    if (!color || color->unit != Rml::Unit::COLOUR) return transparent;
    return color->Get<Rml::Colourb>().ToPremultiplied();
}

// The track's outline under high contrast.
constexpr float scrubber_outline = 1; // dp

struct ScrubberColors {
    Rml::ColourbPremultiplied track, range, handle, outline;

    bool operator==(const ScrubberColors& other) const {
        return track == other.track && range == other.range && handle == other.handle && outline == other.outline;
    }
};

class ScrubberElement final : private Rml::EventListener, public Rml::Element {
    TimelineScrubber scrubber_;
    Rml::Geometry geometry_;
    Rml::Vector2f previous_size_{};
    float previous_scale_ = 0;
    ScrubberColors previous_colors_{};
    // Variables that did not resolve. RmlUi logs an error on every read of one, so it is read again only after the
    // document's style sheet or the element's properties change.
    std::vector<Rml::String> missing_;
    int count_ = 0;
    bool enabled_ = false, dragging_ = false, dirty_ = true;

    Rml::ColourbPremultiplied color(const Rml::String& variable) {
        const Rml::ColourbPremultiplied transparent(0, 0);
        if (std::find(missing_.begin(), missing_.end(), variable) != missing_.end()) return transparent;
        const auto read = variable_color(*this, variable);
        if (!read) missing_.push_back(variable);
        return read.value_or(transparent);
    }

    // Read when the scrubber renders, so a theme, a customization or a host's own variable shows in the next frame.
    ScrubberColors colors() {
        const bool focused = IsPseudoClassSet("focus");
        return {color("--vscode-input-background"),
            color(enabled_ ? "--vscode-scrollbarSlider-activeBackground" : "--vscode-scrollbarSlider-background"),
            color(!enabled_ ? "--vscode-disabledForeground" : focused ? "--vscode-focusBorder" : "--vscode-foreground"),
            color("--vscode-contrastBorder")};
    }

    float scale() {
        const auto* context = GetContext();
        return context ? context->GetDensityIndependentPixelRatio() : 1.f;
    }

    TimelineAxis axis(float width, float density) const {
        const float padding = std::min(8 * density, width / 2);
        return {padding, width - padding, count_};
    }

    void set_accessible_position() {
        SetAttribute("aria-valuenow", scrubber_.position());
    }

    void seek(int position) {
        if (!scrubber_.set_position(position)) return;
        set_accessible_position();
        dirty_ = true;
        Rml::Dictionary parameters;
        parameters["position"] = scrubber_.position();
        DispatchEvent("timeline-seek", parameters);
    }

    void seek_pointer(Rml::Event& event) {
        const auto bounds = GetBox().GetSize(Rml::BoxArea::Content);
        const float x = event.GetParameter<float>("mouse_x", 0.f) - GetAbsoluteOffset(Rml::BoxArea::Content).x;
        seek(axis(bounds.x, scale()).frameAt(x));
    }

public:
    explicit ScrubberElement(const Rml::String& tag) : Element(tag) {
        SetProperty("display", "block");
        SetProperty("min-height", "var(--size-row)");
        SetAttribute("role", "slider");
        for (const char* type : {"mousedown", "mouseup", "drag", "dragend", "focus", "blur"})
            AddEventListener(type, this);
        AddEventListener("keydown", this, true);
    }

    void present(const TimelineScrubberOptions& options) {
        const int count = std::max(0, options.count);
        const int final_frame = std::max(0, count - 1);
        const int first = std::clamp(options.first, 0, final_frame);
        const int last = options.last < 0 ? final_frame : std::clamp(options.last, first, final_frame);
        const int position = std::clamp(options.position, first, last);
        const bool enabled = options.enabled && count > 0;
        if (const auto label = localize(options.label); GetAttribute<Rml::String>("aria-label", "") != label)
            SetAttribute("aria-label", std::string(label));
        if (count == count_ && first == scrubber_.first() && last == scrubber_.last() &&
                position == scrubber_.position() && enabled == enabled_ && !dirty_) return;
        count_ = count;
        scrubber_.set_range(first, last);
        scrubber_.set_position(position);
        enabled_ = enabled;
        if (!enabled_) dragging_ = false;
        SetAttribute("aria-valuemin", first);
        SetAttribute("aria-valuemax", last);
        SetAttribute("aria-disabled", enabled_ ? "false" : "true");
        set_accessible_position();
        SetPseudoClass("disabled", !enabled_);
        SetProperty("drag", enabled_ ? "drag" : "none");
        SetProperty("tab-index", enabled_ ? "auto" : "none");
        SetProperty("cursor", enabled_ ? "ew-resize" : "arrow");
        dirty_ = true;
    }

    void OnPropertyChange(const Rml::PropertyIdSet& changed) override {
        Element::OnPropertyChange(changed);
        missing_.clear();
    }

    // RmlUi calls this when the document's compiled style sheet changes, as SetStyleSheetContainer() does.
    void OnStyleSheetChange() override {
        Element::OnStyleSheetChange();
        missing_.clear();
    }

    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x <= 0 || size.y <= 0) return;
        const auto density = scale();
        const auto palette = colors();
        if (dirty_ || size != previous_size_ || density != previous_scale_ || !(palette == previous_colors_)) {
            const auto track = axis(size.x, density);
            // The track covers whole pixel rows, so an odd height does not blur it and its outline.
            const float top = std::floor(size.y / 2 - 2 * density), bottom = top + std::round(4 * density);
            const float center = (top + bottom) / 2;
            Rml::Mesh mesh;
            // Only high-contrast themes give contrastBorder a color, so other themes draw no outline.
            if (palette.outline.alpha > 0) {
                const float line = scrubber_outline * density;
                add_quad(mesh, track.left - line, top - line, track.right + line, top, palette.outline);
                add_quad(mesh, track.left - line, bottom, track.right + line, bottom + line, palette.outline);
                add_quad(mesh, track.left - line, top, track.left, bottom, palette.outline);
                add_quad(mesh, track.right, top, track.right + line, bottom, palette.outline);
            }
            add_quad(mesh, track.left, top, track.right, bottom, palette.track);
            if (count_ > 0) {
                add_quad(mesh, track.x(scrubber_.first()), top, track.x(scrubber_.last() + 1), bottom, palette.range);
                const float at = track.x(scrubber_.position());
                const float handle_height = std::min(center, 7 * density);
                add_quad(mesh, std::max(0.f, at - 2 * density), center - handle_height,
                    std::min(size.x, at + 2 * density), center + handle_height, palette.handle);
            }
            geometry_ = GetRenderManager()->MakeGeometry(std::move(mesh));
            previous_size_ = size;
            previous_scale_ = density;
            previous_colors_ = palette;
            dirty_ = false;
        }
        if (geometry_) geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
    }

    void ProcessEvent(Rml::Event& event) override {
        const auto& type = event.GetType();
        if (type == "focus" || type == "blur") dirty_ = true;
        if (type == "blur" || type == "dragend" || type == "mouseup") dragging_ = false;
        if (!enabled_) return;
        if (type == "mousedown" && event.GetParameter<int>("button", -1) == 0) {
            Focus();
            dragging_ = true;
            seek_pointer(event);
            return;
        }
        if (type == "drag" && dragging_) {
            seek_pointer(event);
            return;
        }
        if (type == "keydown" && !event.GetParameter<bool>("ctrl_key", false) &&
                !event.GetParameter<bool>("alt_key", false)) {
            const int position = scrubber_.position();
            int next = position;
            switch (event.GetParameter<int>("key_identifier", 0)) {
            case Rml::Input::KI_LEFT:
            case Rml::Input::KI_DOWN: if (position > scrubber_.first()) --next; break;
            case Rml::Input::KI_RIGHT:
            case Rml::Input::KI_UP: if (position < scrubber_.last()) ++next; break;
            case Rml::Input::KI_HOME: next = scrubber_.first(); break;
            case Rml::Input::KI_END: next = scrubber_.last(); break;
            default: return;
            }
            event.StopPropagation();
            seek(next);
            return;
        }
    }
};

}

struct TextureViewport::State {
    Rml::RenderInterface* renderer = nullptr;
    Rml::CompiledGeometryHandle geometry = 0;
    std::array<float, 8> quad{};
    Rml::Mesh mesh;

    ~State() { release_geometry(); }

    void release_geometry() {
        if (geometry) renderer->ReleaseGeometry(geometry);
        geometry = 0;
    }
};

Rect aspect_fit(Rect slot, int texture_width, int texture_height) {
    if (!has_area(slot) || texture_width <= 0 || texture_height <= 0) return {};
    const double scale = std::min(double(slot.width) / texture_width, double(slot.height) / texture_height);
    const auto width = static_cast<float>(scale * texture_width);
    const auto height = static_cast<float>(scale * texture_height);
    return {slot.x + (slot.width - width) / 2, slot.y + (slot.height - height) / 2, width, height};
}

TextureViewport::TextureViewport() = default;
TextureViewport::~TextureViewport() = default;

void TextureViewport::reset() { state_.reset(); }

bool TextureViewport::render(Rml::Element& element, std::uintptr_t texture, Rect destination, Rect clip,
        bool flip_y) {
    auto* renderer = Rml::GetRenderInterface();
    return renderer && render(*renderer, element, texture, destination, clip, flip_y);
}

bool TextureViewport::render(Rml::RenderInterface& renderer, Rml::Element& element, std::uintptr_t texture,
        Rect destination, Rect clip, bool flip_y) {
    if (!texture || !has_area(destination) || !has_area(clip)) return false;
    const float left = std::max(destination.x, clip.x);
    const float top = std::max(destination.y, clip.y);
    const float right = std::min(destination.x + destination.width, clip.x + clip.width);
    const float bottom = std::min(destination.y + destination.height, clip.y + clip.height);
    if (right <= left || bottom <= top) return false;

    const float u0 = (left - destination.x) / destination.width;
    const float v0 = (top - destination.y) / destination.height;
    const float u1 = (right - destination.x) / destination.width;
    const float v1 = (bottom - destination.y) / destination.height;
    const std::array<float, 8> quad{left, top, right, bottom, u0, flip_y ? 1 - v0 : v0,
        u1, flip_y ? 1 - v1 : v1};

    if (!state_) state_ = std::make_unique<State>();
    auto& state = *state_;
    if (!state.geometry || state.renderer != &renderer || state.quad != quad) {
        state.release_geometry();
        state.mesh.vertices.clear();
        state.mesh.indices.clear();
        add_quad(state.mesh, left, top, right, bottom, {255, 255, 255, 255}, quad[4], quad[5], quad[6], quad[7]);
        state.geometry = renderer.CompileGeometry(state.mesh.vertices, state.mesh.indices);
        if (!state.geometry) return false;
        state.renderer = &renderer;
        state.quad = quad;
    }
    renderer.RenderGeometry(state.geometry, element.GetAbsoluteOffset(Rml::BoxArea::Content), texture);
    return true;
}

bool TextureViewport::render_fitted(Rml::Element& element, std::uintptr_t texture, int texture_width,
        int texture_height, bool flip_y) {
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Content);
    const Rect slot{0, 0, size.x, size.y};
    return render(element, texture, aspect_fit(slot, texture_width, texture_height), slot, flip_y);
}

float TimelineAxis::x(int slot) const {
    if (!(right > left) || !std::isfinite(left) || !std::isfinite(right)) return left;
    const int slots = std::max(1, count);
    const double unit = double(std::clamp(slot, 0, slots)) / slots;
    return static_cast<float>(left + (double(right) - left) * unit);
}

int TimelineAxis::frameAt(float position) const {
    return std::min(boundaryAt(position), std::max(1, count) - 1);
}

int TimelineAxis::boundaryAt(float position) const {
    if (!(right > left) || !std::isfinite(left) || !std::isfinite(right) || std::isnan(position)) return 0;
    const double unit = std::clamp((double(position) - left) / (double(right) - left), 0., 1.);
    return static_cast<int>(std::lround(unit * std::max(1, count)));
}

bool TimelineScrubber::set_range(int first, int last) {
    first_ = first;
    last_ = std::max(first, last);
    return set_position(position_);
}

bool TimelineScrubber::set_position(int position) {
    const int old = position_;
    position_ = std::clamp(position, first_, last_);
    return position_ != old;
}

bool TimelineScrubber::seek_fraction(double fraction) {
    if (std::isnan(fraction)) return false;
    const double unit = std::clamp(fraction, 0., 1.);
    return set_position(static_cast<int>(std::lround(first_ + (double(last_) - first_) * unit)));
}

bool TimelineScrubber::move(int steps) {
    const auto next = std::clamp(std::int64_t(position_) + steps, std::int64_t(first_), std::int64_t(last_));
    return set_position(static_cast<int>(next));
}

Rml::Element* append_timeline_scrubber(Rml::Element& parent, TimelineScrubberOptions options) {
    static Rml::ElementInstancerGeneric<ScrubberElement> instancer;
    Rml::ElementPtr scrubber = instancer.InstanceElement(&parent, "timeline-scrubber", {});
    scrubber->SetInstancer(&instancer);
    static_cast<ScrubberElement&>(*scrubber).present(options);
    return parent.AppendChild(std::move(scrubber));
}

bool update_timeline_scrubber(Rml::Element& element, TimelineScrubberOptions options) {
    auto* scrubber = dynamic_cast<ScrubberElement*>(&element);
    if (!scrubber) return false;
    scrubber->present(options);
    return true;
}

}
