#include "rounded_box.hpp"

#include <rmlui_visual/corner_coverage.hpp>

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/PropertyDefinition.h>
#include <RmlUi/Core/RenderManager.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace rmlui_visual {
namespace {

using Pixel = Rml::ColourbPremultiplied;

Pixel over(Rml::Colourb ink, Pixel base) {
    const auto channel = [&](int value, int background) {
        return static_cast<Rml::byte>((value * ink.alpha + background * (255 - ink.alpha) + 127) / 255);
    };
    return {channel(ink.red, base.red), channel(ink.green, base.green), channel(ink.blue, base.blue),
        channel(255, base.alpha)};
}

Pixel sample(Pixel back, Pixel edge, Pixel fill, int outer, int inner) {
    if (inner == 64) return fill;
    if (outer == 64 && inner == 0) return edge;
    const auto channel = [&](int b, int e, int f) {
        return static_cast<Rml::byte>(corner_channel(b, e, f, outer, inner));
    };
    return {channel(back.red, edge.red, fill.red), channel(back.green, edge.green, fill.green),
        channel(back.blue, edge.blue, fill.blue), channel(back.alpha, edge.alpha, fill.alpha)};
}

class RoundedBox final : public Rml::Decorator {
    struct Data {
        Rml::Geometry geometry;
        Rml::BoxArea area;
        Rml::Colourb paint;
    };

    std::optional<Rml::Colourb> fill_;
    Rml::Colourb edge_;
    std::optional<Rml::Colourb> back_, track_;

    Rml::Geometry make_geometry(Rml::Element* element, Rml::BoxArea area, Rml::Colourb paint, Rml::Mesh mesh) const {
        const auto box = element->GetRenderBox(area);
        const auto size = box.GetFillSize();
        const int width = static_cast<int>(size.x), height = static_cast<int>(size.y);
        if (width <= 0 || height <= 0) return {};
        const auto origin = box.GetFillOffset();
        const auto& style = element->GetComputedValues();
        const float opacity = style.opacity();
        auto paper = back_.value_or(Rml::Colourb(0, 0));
        if (!back_) {
            // Surface frames overlay real CSS borders and backgrounds. Keep that
            // rendering intact when there is no flat, opaque backing to sample.
            auto* parent = element->GetParentNode();
            if (track_ && parent) parent = parent->GetParentNode();
            for (; parent; parent = parent->GetParentNode()) {
                paper = parent->GetComputedValues().background_color();
                if (paper.alpha) break;
            }
            if (paper.alpha != 255 || opacity != 1) return {};
        }
        // RmlUi truncates computed radii. Snap the resolved lengths instead, like its border widths.
        const auto radius_for = [&](Rml::PropertyId id) {
            return static_cast<int>(std::round(element->ResolveLength(element->GetProperty(id)->GetNumericValue())));
        };
        const int left = radius_for(Rml::PropertyId::BorderTopLeftRadius);
        const int right = radius_for(Rml::PropertyId::BorderTopRightRadius);
        const int radius = std::min(std::max(left, right), std::min(width, height) / 2);
        const auto end = [](int r, float side_width) {
            if (r > 0) return RoundedBoxEnd::Rounded;
            return side_width > 0 ? RoundedBoxEnd::Square : RoundedBoxEnd::Open;
        };

        // An opaque backing can participate directly in the coverage sum. Otherwise
        // let the renderer composite the premultiplied box over the actual surface.
        const Pixel back = paper.alpha == 255 && opacity == 1 ? paper.ToPremultiplied() : Pixel(0, 0);
        // A partial fill shares the leading curve of its track. Only the trailing
        // cap has track rather than the surrounding surface outside its curve.
        const Pixel track = track_ && back.alpha ? over(*track_, back) : back;
        Pixel fill = over(paint, track);
        Pixel edge = over(edge_, fill);
        if (opacity != 1) {
            fill *= opacity;
            edge *= opacity;
        }
        const int border = fill == edge ? 0 : static_cast<int>(style.border_top_width());
        const int rounded_ends = (left > 0) + (right > 0);
        const auto quads = 3u + 2u * radius * (1 + rounded_ends * (2 + 2 * border));
        mesh.vertices.reserve(4 * quads);
        mesh.indices.reserve(6 * quads);
        rounded_box_spans(width, height, radius, border,
            [&](int x, int y, int w, int h, int outer, int inner) {
                Rml::MeshUtilities::GenerateQuad(mesh, {origin.x + x, origin.y + y},
                    {static_cast<float>(w), static_cast<float>(h)},
                    sample(x >= width - radius ? track : back, edge, fill, outer, inner));
            }, end(left, style.border_left_width()), end(right, style.border_right_width()));
        return element->GetRenderManager()->MakeGeometry(std::move(mesh));
    }

public:
    RoundedBox(std::optional<Rml::Colourb> fill, Rml::Colourb edge, std::optional<Rml::Colourb> back,
            std::optional<Rml::Colourb> track)
        : fill_(fill), edge_(edge), back_(back), track_(track) {}

    Rml::DecoratorDataHandle GenerateElementData(Rml::Element* element, Rml::BoxArea area) const override {
        const auto paint = fill_ ? *fill_ : element->GetComputedValues().background_color();
        auto geometry = make_geometry(element, area, paint, {});
        if (!geometry) return INVALID_DECORATORDATAHANDLE;
        return reinterpret_cast<Rml::DecoratorDataHandle>(new Data{std::move(geometry), area, paint});
    }

    void ReleaseElementData(Rml::DecoratorDataHandle data) const override {
        delete reinterpret_cast<Data*>(data);
    }

    void RenderElement(Rml::Element* element, Rml::DecoratorDataHandle data) const override {
        auto& box = *reinterpret_cast<Data*>(data);
        // A live swatch updates background-color without invalidating RmlUi's decorator data.
        if (!fill_ && box.paint != element->GetComputedValues().background_color()) {
            box.paint = element->GetComputedValues().background_color();
            box.geometry = make_geometry(element, box.area, box.paint,
                box.geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh));
        }
        box.geometry.Render(element->GetAbsoluteOffset(Rml::BoxArea::Border));
    }
};

}

RoundedBoxInstancer::RoundedBoxInstancer() {
    fill_ = RegisterProperty("fill", "transparent").AddParser("keyword", "background").AddParser("color").GetId();
    edge_ = RegisterProperty("edge", "transparent").AddParser("color").GetId();
    back_ = RegisterProperty("back", "transparent").AddParser("keyword", "surface").AddParser("color").GetId();
    track_ = RegisterProperty("track", "none").AddParser("keyword", "none").AddParser("color").GetId();
    RegisterShorthand("decorator", "fill, edge, back, track", Rml::ShorthandType::FallThrough);
}

Rml::SharedPtr<Rml::Decorator> RoundedBoxInstancer::InstanceDecorator(const Rml::String&,
        const Rml::PropertyDictionary& properties, const Rml::DecoratorInstancerInterface&) {
    const auto color = [&](Rml::PropertyId id) { return properties.GetProperty(id)->Get<Rml::Colourb>(); };
    const auto paint = [&](Rml::PropertyId id) -> std::optional<Rml::Colourb> {
        const auto* value = properties.GetProperty(id);
        if (value->unit == Rml::Unit::KEYWORD) return std::nullopt;
        return value->Get<Rml::Colourb>();
    };
    return Rml::MakeShared<RoundedBox>(paint(fill_), color(edge_), paint(back_), paint(track_));
}

}
