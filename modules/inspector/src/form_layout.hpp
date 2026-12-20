#pragma once

#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Element.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace rmlui_visual::inspector_detail {

// Both inspector panes keep their inputs mounted during reflow. Each group uses
// the pane's content width, minus any folder indentation and its own key slots.
class FormLayout {
    struct Vector {
        Rml::Element* controls;
        bool keyed;
        int depth;
    };
    std::vector<Vector> vectors_;
    const Rml::StyleSheet* sheet_ = nullptr;
    float density_ = 0;
    double width_ = 0, gutter_ = 0, indent_ = 0, gap_ = 0, target_ = 0, field_ = 0;

    void fit(const Vector& row) const {
        const double available = width_ - row.depth * indent_;
        const double required = field_ + (row.keyed ? target_ : 0);
        row.controls->SetClass("axes-stacked",
            !design::vector_fits(available, row.controls->GetNumChildren(), required, gap_));
    }

public:
    void clear() { vectors_.clear(); }

    void add(Rml::Element& controls, bool keyed, int depth = 0) {
        vectors_.push_back({&controls, keyed, depth});
        fit(vectors_.back());
    }

    void place(Rml::Element& pane, float width, float density, bool inline_axes) {
        const auto* sheet = pane.GetStyleSheet();
        const bool changed = sheet != sheet_ || density_ != density;
        if (changed) {
            // Overrides are already resolved logical lengths. Convert them once,
            // snapping the repeated boxes rather than their accumulated offsets.
            const auto pixels = [&](const char* token) { return std::lround(design_metric(pane, token) * density); };
            const auto set = [&](const char* name, long value) { pane.SetProperty(name, std::to_string(value) + "px"); };
            const auto row = std::max(pixels("--size-row"), pixels("--size-pointer-target"));
            const auto gutter = pixels("--space-4");
            const auto inset = pixels("--space-2");
            const auto gap = inline_axes ? pixels("--space-1") : inset;
            const auto axis = inline_axes ? pixels("--font-caption") : 0L;
            const auto edge = std::max(1L, pixels("--border-width"));
            set("--property-row", row);
            set("--property-inset", inset);
            set("--property-gap", gap);
            set("--property-line", row - 2 * edge);
            if (inline_axes) {
                const auto focus = std::max(1L, pixels("--border-indicator"));
                set("--property-label-height", pixels("--line-tight"));
                set("--property-gutter", gutter);
                set("--property-axis-width", axis);
                set("--property-icon", pixels("--size-icon-s"));
                set("--property-focus-line", row - 2 * focus);
                set("--property-focus-inset", inset + edge - focus);
            }
            gutter_ = gutter;
            indent_ = inline_axes ? 0 : pixels("--space-3");
            target_ = row;
            gap_ = gap;
            field_ = design::field_width(axis, inline_axes ? gap : 0, inset, edge, row);
            sheet_ = sheet;
            density_ = density;
        }
        const float scrollbar = std::max(0.f, pane.GetBox().GetSize(Rml::BoxArea::Border).x - pane.GetClientWidth());
        const double available = width - scrollbar - 2 * gutter_;
        if (!changed && width_ == available) return;
        width_ = available;
        for (const auto& row : vectors_) fit(row);
    }
};

} // namespace rmlui_visual::inspector_detail
