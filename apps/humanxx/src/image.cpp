#include "studio.hpp"

#include <rmlui_visual/media_widgets.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/RenderManager.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace hx {
namespace {

constexpr float drag_threshold = 4;  // dp

// Four arms around the origin. The dark casing keeps them visible over bright tissue.
Rml::Mesh crosshair_mesh(float density, Rml::Colourb color) {
    const float line = std::max(1.f, std::round(density));
    const float gap = std::round(4 * density), length = std::round(9 * density);
    const float low = -std::floor(line / 2);
    Rml::Mesh mesh;
    const auto add_arms = [&](float casing, Rml::ColourbPremultiplied fill) {
        const float across = low - casing, width = line + 2 * casing, reach = length + 2 * casing;
        for (const float along : {low - gap - length - casing, low + line + gap - casing}) {
            Rml::MeshUtilities::GenerateQuad(mesh, {along, across}, {reach, width}, fill);
            Rml::MeshUtilities::GenerateQuad(mesh, {across, along}, {width, reach}, fill);
        }
    };
    add_arms(line, {0, 0, 0, 160});
    add_arms(0, color.ToPremultiplied());
    return mesh;
}

// Draws one of the session's images letterboxed in its well. Layout, events and drawing share context pixels, so the
// same rectangle serves hit testing at any density. EventListener is the first base because RmlUi still calls the
// listener while it destroys the element.
class ImageElement final : private Rml::EventListener, public Rml::Element {
    Session* session_ = nullptr;
    bool reference_ = false, dragging_ = false;
    // Owning the image keeps its address from being reused, so every new frame compares unequal.
    std::shared_ptr<const Image> image_;
    Rml::Vector2i extent_;
    Rml::TextureHandle texture_ = 0;
    rmlui_visual::TextureViewport viewport_;
    Rml::Geometry crosshair_;
    Rml::Colourb crosshair_color_;
    float crosshair_density_ = 0;
    Rml::Vector2f last_;

    float density() { return Rml::ElementUtilities::GetDensityIndependentPixelRatio(this); }

    // Relative to the content box, and empty without an image.
    rmlui_visual::Rect fitted() {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        return rmlui_visual::aspect_fit({0, 0, size.x, size.y}, extent_.x, extent_.y);
    }

    void release_texture() {
        if (texture_) Rml::GetRenderInterface()->ReleaseTexture(texture_);
        texture_ = 0;
    }

    void update_cursor() { SetProperty("cursor", !image_ ? "arrow" : dragging_ ? "move" : "cross"); }

    void OnUpdate() override {
        Rml::Element::OnUpdate();
        const auto& display = session_->display();
        const auto& next = reference_ ? display.reference : display.live;
        if (image_ == next) return;
        image_ = next;
        release_texture();
        extent_ = {};
        if (image_) {
            // Sections report a pixel pitch for each axis. Camera frames have square pixels and report none.
            const auto& data = image_->data;
            const double aspect = data.metadata.value("pixelHeightUm", 1.) / data.metadata.value("pixelSizeUm", 1.);
            extent_ = {data.width, static_cast<int>(std::lround(data.height * aspect))};
        }
        if (!reference_) update_cursor();
    }

    void OnRender() override {
        const auto fit = fitted();
        if (fit.width <= 0) return;
        const auto& data = image_->data;
        // Studio's frames are opaque, so their straight alpha is already premultiplied.
        if (!texture_) texture_ = Rml::GetRenderInterface()->GenerateTexture(data.pixels, {data.width, data.height});
        // RmlUi's textures repeat. Linear filtering would blend the opposite edge into the outer half of each border
        // texel, so that half is left out.
        const float inset_x = fit.width / data.width / 2, inset_y = fit.height / data.height / 2;
        viewport_.render(*this, texture_, fit,
            {fit.x + inset_x, fit.y + inset_y, fit.width - 2 * inset_x, fit.height - 2 * inset_y});

        const auto& display = session_->display();
        if (reference_ || display.probe.empty()) return;
        const auto color = GetComputedValues().color();
        if (!crosshair_ || crosshair_density_ != density() || crosshair_color_ != color) {
            crosshair_density_ = density();
            crosshair_color_ = color;
            crosshair_ = GetRenderManager()->MakeGeometry(crosshair_mesh(crosshair_density_, color));
        }
        Rml::ElementUtilities::SetClippingRegion(this, true);
        crosshair_.Render(GetAbsoluteOffset(Rml::BoxArea::Content) + Rml::Vector2f(
            fit.x + static_cast<float>(display.u) * fit.width, fit.y + static_cast<float>(display.v) * fit.height));
    }

    void ProcessEvent(Rml::Event& event) override {
        const Rml::Vector2f at(event.GetParameter("mouse_x", 0.f), event.GetParameter("mouse_y", 0.f));
        if (event == Rml::EventId::Dragstart) {
            last_ = at;  // The press point, although the pointer has already moved.
            return;
        }
        if (event == Rml::EventId::Dragend) {
            dragging_ = false;
            update_cursor();
            return;
        }
        const auto fit = fitted();
        if (fit.width <= 0) return;
        switch (event.GetId()) {
        case Rml::EventId::Drag: {
            const auto moved = at - last_;
            if (!dragging_) {
                if (moved.Magnitude() < drag_threshold * density()) return;
                dragging_ = true;
                update_cursor();
            }
            last_ = at;
            session_->command("drag", moved.x / fit.width, moved.y / fit.height);
            break;
        }
        case Rml::EventId::Click: {
            // The release of a drag also clicks, before its dragend. A click is also dropped when a newer frame has
            // replaced the one on screen, which is where the point was chosen.
            if (dragging_ || image_ != session_->display().live) return;
            const auto origin = GetAbsoluteOffset(Rml::BoxArea::Content) + Rml::Vector2f(fit.x, fit.y);
            const float u = (at.x - origin.x) / fit.width, v = (at.y - origin.y) / fit.height;
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) session_->command("point", u, v);
            break;
        }
        case Rml::EventId::Mousescroll: {
            // Also declines the autoscroll that a middle press offers, which has no wheel delta.
            event.StopPropagation();
            const float down = event.GetParameter("wheel_delta_y", 0.f);
            if (down != 0) session_->command("wheel", -down);
            break;
        }
        default: break;
        }
    }

public:
    explicit ImageElement(const Rml::String& tag) : Rml::Element(tag) {
        // Left unpositioned so that a well's positioned labels draw over the image in any markup order.
        SetProperty("display", "block");
        SetProperty("width", "100%");
        SetProperty("height", "100%");
    }
    ~ImageElement() override { release_texture(); }

    void bind(Session& session, bool reference) {
        session_ = &session;
        reference_ = reference;
        if (reference) return;
        SetProperty("drag", "drag");  // RmlUi then sends every move here until release, even outside the well.
        for (const auto id : {Rml::EventId::Click, Rml::EventId::Dragstart, Rml::EventId::Drag, Rml::EventId::Dragend,
                Rml::EventId::Mousescroll})
            AddEventListener(id, this);
    }
};

}

void bind_image(Rml::Element& element, Session& session, bool reference) {
    // Kept out of RmlUi's factory, so markup cannot create an element without a session.
    static Rml::ElementInstancerGeneric<ImageElement> instancer;
    auto image = instancer.InstanceElement(&element, "hx-image", {});
    image->SetInstancer(&instancer);
    static_cast<ImageElement&>(*image).bind(session, reference);
    element.AppendChild(std::move(image));
}

}
