#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace Rml { class Element; }

namespace rmlui_visual {

class CanvasElement;

struct CanvasPoint {
    double x = 0, y = 0;
};

inline constexpr double canvas_min_scale = 1e-6, canvas_max_scale = 1e6;

// Content (x, y) appears at view ((x - origin.x) * scale_x, (y - origin.y) * scale_y). View coordinates are dp from
// the top-left of the canvas's content box.
struct CanvasView {
    CanvasPoint origin;
    double scale_x = 1, scale_y = 1;

    CanvasPoint to_view(CanvasPoint content) const;
    CanvasPoint to_content(CanvasPoint view) const;
    // Multiplies the scale, clamped to the limits, keeping the content under the view coordinate in place. A product
    // that underflows to 0 clamps to the minimum and one that overflows clamps to the maximum. A factor that is not
    // positive and finite, or a view coordinate that is not finite, changes nothing.
    void zoom_x_at(double view_x, double factor);
    void zoom_y_at(double view_y, double factor);
    // Moves the content by a view distance: a positive view_dx moves it right and a positive view_dy down, as a drag
    // does.
    void pan(double view_dx, double view_dy);
};

struct CanvasStats {
    std::size_t visible_tiles = 0, tiles_built = 0, items_built = 0, vertices_built = 0, draws = 0;
    std::size_t strings_generated = 0, text_sizes = 0, text_size_fallbacks = 0, dropped_items = 0, widgets = 0;
};

class Canvas {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend class CanvasElement;

public:
    // Appends the canvas element to parent; the destructor removes it. The ID names the accessibility controls.
    // Throws std::invalid_argument for an empty ID or a parent outside a document.
    Canvas(Rml::Element& parent, std::string id);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    // A canvas is detached once RmlUi destroyed its element, with the parent, the document or the context. A detached
    // canvas stays safe to use and to destroy: element() is null, view_size() is empty, the view keeps working on the
    // stored state, and nothing draws.
    bool attached() const;
    Rml::Element* element() const;
    // The content box in dp, as of the last layout.
    CanvasPoint view_size() const;
    // Throws std::invalid_argument for a non-finite origin or a scale outside the limits.
    void set_view(const CanvasView& view);
    const CanvasView& view() const;
    // The last rendered frame.
    const CanvasStats& stats() const;
};

}
