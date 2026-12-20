#pragma once

#include <rmlui_visual/workbench.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmlui_visual {

struct CanvasPoint {
    double x = 0, y = 0;
};

// Device pixels count from content 0, not from the view's origin. While |origin.x * scale_x * ratio| plus the content
// box's width and canvas_cull_margin, all in device pixels, reaches 2^52, or the same sum for y does, a double no
// longer holds whole pixels there: the canvas draws nothing, hit(), hit_rect() and item_bounds() find nothing, presses
// and wheels give no events, describe_accessibility() publishes nothing and only a focused widget container stays,
// until the view comes back. Within the limit, an item far from the view is culled and one reaching into it draws
// clipped to the visible tiles.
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
    // positive and finite, a view coordinate that is not finite, or one so large that the new origin is not finite,
    // changes nothing.
    void zoom_x_at(double view_x, double factor);
    void zoom_y_at(double view_y, double factor);
    // Moves the content by a view distance: a positive view_dx moves it right and a positive view_dy down, as a drag
    // does.
    void pan(double view_dx, double view_dy);
};

enum class CanvasShape { Rect, RoundedRect, Polyline, Bezier, Marker, Text, Polygon };
enum class CanvasTextAlign { Left, Center, Right };

// Colors are VS Code color IDs such as "charts.blue", read from the element's --vscode-* variables (the ID with '.'
// replaced by '-') on every rendered frame, so a theme change, a customization or a host's own value for a variable
// draws in the frame it takes effect. A change rebuilds every tile; a frame without one rebuilds none. An empty ID, an
// ID the theme leaves unset, a variable the element does not have and a value that is not a color draw nothing; a
// color's alpha is kept, premultiplied. A variable the element does not have, or one RmlUi cannot resolve (such as
// var() of an undefined variable, which RmlUi logs as an invalid substitution on each read), is read again only after
// the document's style sheets or the canvas element's own properties change, so it logs once per sheet and draws
// nothing meanwhile; a fix made with an inline property on an ancestor waits for one of those changes. The selected
// colors apply while the item is selected; empty keeps the plain ones. When the theme gives contrastBorder a color,
// as only high contrast themes do, a filled Rect, RoundedRect or Marker draws a 1 dp outline in it inside its edge; a
// selected one draws contrastActiveBorder instead when that has a color.
struct CanvasStyle {
    std::string fill, stroke, selected_fill, selected_stroke;
    float stroke_dp = 1;
    // Dash and gap lengths in dp for Polyline and Bezier strokes; nonpositive draws solid.
    float dash_dp = 0, gap_dp = 0;
    // Straight RGBA bytes. A set value overrides its corresponding theme color ID.
    std::optional<Color> fill_rgba, stroke_rgba, selected_fill_rgba, selected_stroke_rgba;
};

struct CanvasItem {
    std::string id;
    CanvasShape shape = CanvasShape::Rect;
    // Rect, RoundedRect and Text: two opposite corners. Polyline: two or more points. Bezier: start, two controls and
    // end. Marker: its centre. Polygon: its outer ring.
    std::vector<CanvasPoint> points;
    CanvasStyle style;
    float radius_dp = 0;
    // Marker: the diamond's width. Text: the font size, fixed under zoom, drawn at round(size_dp * ratio) px clamped to
    // 6 to 96.
    float size_dp = 0;
    // Text: one line of UTF-8 in the canvas element's font family (normal style and weight), in the fill color (the
    // selected fill while selected; the stroke is not used). The run starts at the inset left edge and its line,
    // ascent plus descent, is centred on the rectangle's height, both rounded to whole device pixels. A run wider than
    // the available width is elided with an ellipsis (U+2026) at a code point (never before a combining mark); if the
    // ellipsis does not fit, nothing draws. The workbench shapes each run with its registered faces.
    // A canvas keeps at most eight pixel sizes per dp ratio,
    // and an item needing a ninth uses the nearest kept size. A family without a face draws no text and logs one
    // warning.
    std::string text;
    // Published as a host control, and reachable with the arrow keys, when not empty.
    std::string accessible_name;
    bool hit_testable = true;
    // Asks the widget builder for a child element over the item while it is visible.
    bool widget = false;
    std::vector<std::vector<CanvasPoint>> holes;
    // Round a RoundedRect or Text box, or a Marker's centre, to whole device pixels, half up. Rounded corners and
    // diamond edges keep their feather, with positive strokes at least one device pixel wide. The text box is
    // snapped before centring and eliding the line.
    bool pixel_snap = false;
    // Text: reserve this finite, nonnegative distance on both left and right before elision, rounded to whole
    // device pixels and fixed under zoom. The item's bounds and hit rectangle keep the full width.
    float text_inset_dp = 0;
    CanvasTextAlign text_align = CanvasTextAlign::Left;
    bool text_bold = false;
};

using CanvasLayer = std::shared_ptr<const std::vector<CanvasItem>>;

inline constexpr std::size_t canvas_max_mesh_vertices = std::size_t(1) << 20;
inline constexpr float canvas_cull_margin = 64; // dp
inline constexpr float canvas_tile_px = 512;

// strings_generated counts the text runs generated in the frame's tile builds and text_sizes the pixel sizes the canvas
// keeps. text_size_fallbacks, like dropped_items, is summed over the drawn tiles: the text lookups each tile's build
// made that wanted a size past the bound and took the nearest. deferred_tiles counts visible tiles left undrawn because
// a font atlas changed while the frame built them; the canvas then asks its context for another update.
// colors_resolved counts the --vscode-* variables the frame read: every color ID in use and the two contrast borders.
// widgets counts the widget containers on the canvas.
struct CanvasStats {
    std::size_t visible_tiles = 0, tiles_built = 0, items_built = 0, vertices_built = 0, draws = 0;
    std::size_t strings_generated = 0, text_sizes = 0, text_size_fallbacks = 0, dropped_items = 0, widgets = 0;
    std::size_t deferred_tiles = 0, colors_resolved = 0;
};

inline constexpr float canvas_hit_slop = 3;   // dp, for markers, polylines and curves
inline constexpr float canvas_drag_slop = 3;  // dp

enum class CanvasEventType { Down, Drag, Up, Click, Wheel, Key, Focus, Activate, Move };
// Menu is the context menu key.
enum class CanvasKey { Other, Escape, Delete, Backspace, Enter, Space, Left, Right, Up, Down, Home, End, Menu, F10 };

// What the canvas saw, queued until take_events(). Points are computed with the view as it was when RmlUi dispatched
// the event. An event keeps the item ID it captured, even when the host replaces or removes that item before taking
// the event, so the host checks the ID against its own data when it acts on it.
struct CanvasEvent {
    CanvasEventType type = CanvasEventType::Down;
    // The pointer; for Key, Focus and Activate the focused item's centre, or 0 without a focused item.
    CanvasPoint view, content;
    // Drag, Up and Click: the view point of the Down.
    CanvasPoint start;
    // Down and Move: the topmost item under the pointer; Drag, Up and Click repeat the Down's; Key, Focus and
    // Activate: the focused item, except that an accessibility Invoke activates the item it names.
    std::string item;
    int button = 0;
    // Wheel: RmlUi's wheel deltas in lines, positive y scrolling down.
    double wheel_x = 0, wheel_y = 0;
    CanvasKey key = CanvasKey::Other;
    bool shift = false, ctrl = false, alt = false;
    // Up: the press ended without a release over the live canvas (see take_events()), so the host reverts what the
    // gesture changed instead of committing it.
    bool cancelled = false;
    // Click: 1, or 2 for the second click of a double click on the same item.
    int clicks = 0;
    // Move: the pointer left the canvas; the item is empty. Focus: keyboard focus left the canvas element.
    bool left = false;
};

}
