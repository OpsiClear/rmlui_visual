#pragma once

#include <rmlui_visual/canvas_types.hpp>
#include <rmlui_visual/workbench.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

struct CanvasImpl;

// The canvas draws its tiles under scissors in framebuffer pixels, so a CSS transform on the canvas or an ancestor is
// not supported, and CSS opacity on the canvas or an ancestor does not apply to its drawing. visibility and display
// hide it as usual. The element is position: relative, overflow: hidden and clip: always, so widget containers are
// placed in it and clipped by it at every edge.
class Canvas {
    std::unique_ptr<CanvasImpl> impl_;

public:
    // Appends the canvas element to parent; the destructor removes it. The ID names the accessibility controls.
    // Throws std::invalid_argument for an empty ID ("Empty canvas ID"), an ID containing '/' ("Invalid canvas ID: " +
    // id), or a parent outside a document.
    Canvas(Rml::Element& parent, std::string id);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    // A canvas is detached once RmlUi destroyed its element, with the parent, the document or the context. A detached
    // canvas stays safe to use and to destroy: element() is null, view_size() is empty, the view keeps working on the
    // stored state, and nothing draws.
    bool attached() const;
    Rml::Element* element() const;
    // The content box in dp, as of the last layout; empty while the element is outside a context.
    CanvasPoint view_size() const;
    // Throws std::invalid_argument for a non-finite origin or a scale outside the limits.
    void set_view(const CanvasView& view);
    const CanvasView& view() const;
    // Replaces a layer's items. Layers draw in ascending order, then by name. Within a layer the shapes draw in vector
    // order and the layer's Text items above all of them, those that share a glyph texture in vector order, so a shape
    // that must cover text goes in a higher layer. Hit testing still takes the later item of a layer as the topmost.
    // The same pointer again changes nothing but the order. Throws std::invalid_argument for an empty layer name, a
    // null layer, an empty or duplicate item ID ("Duplicate canvas item ID: " + id, across all layers), a wrong point
    // count ("Wrong point count for canvas item: " + id), a non-finite point or size, a negative size, or an unknown
    // color ID ("Unknown color ID: " + id), and then keeps the previous items.
    void set_layer(std::string_view layer, int order, CanvasLayer items);
    bool remove_layer(std::string_view layer);
    // The IDs of the selected items, which draw with their selected colors. IDs of no item are kept and ignored. The
    // canvas keeps the selection sorted without duplicates: the same selection in that order returns after a size check
    // and at most one string comparison per ID, copying and sorting nothing; any other input is copied, sorted and
    // deduplicated, and only the tiles of the items whose selection changed are rebuilt.
    void set_selection(const std::vector<std::string>& ids);
    // The last rendered frame.
    const CanvasStats& stats() const;

    // Hit testing uses the geometry the canvas draws with the current view and layout: a point hits an item where the
    // item's pixels are, with Rect and Text rectangles snapped to whole device pixels as drawn and marker sizes fixed
    // in dp. Points outside the canvas's visible content box (its content box clipped by its ancestors) hit nothing,
    // as does a hidden or detached canvas. Fill and stroke colors do not matter; hit_testable does.
    // The topmost hit-testable item, by layer order then item order: inside a Rect, RoundedRect or Text rectangle,
    // or within canvas_hit_slop of a marker's diamond or a polyline or curve.
    std::optional<std::string> hit(CanvasPoint view) const;
    // Every hit-testable item whose bounds meet the rectangle, clipped to the visible content box, in drawing order.
    std::vector<std::string> hit_rect(Rect view) const;
    // The item's bounds in view dp, slop excluded; none for an unknown ID or a canvas without layout.
    std::optional<Rect> item_bounds(std::string_view id) const;
    // Pointer and key input arrives through RmlUi, which targets the topmost element under the pointer, so a point
    // covered by another element, a widget included, never reaches the canvas. A press of any button on the visible
    // content box gives Down; the primary button's Drag follows once the pointer leaves canvas_drag_slop, and goes on
    // outside the canvas until the release, which gives Up, and Click when no Drag came and the release is within the
    // slop. Another button pressed during a primary press is ignored. Every Down gets exactly one Up. The Up is
    // cancelled, with no Click, when the press ends because:
    // - the canvas loses keyboard focus, to a widget on the canvas too (the Up comes before the Focus with left set);
    // - the canvas, or an ancestor, is hidden, or the release arrives while it is hidden;
    // - the canvas element leaves its parent;
    // - RmlUi destroys the canvas element, with the parent, the document or the context: a canvas whose element had
    //   keyboard focus queues one Focus with left set after that Up, and nothing is queued once the element is gone;
    //   take_events() still returns what the canvas queued;
    // - a press of a button other than the primary one, whose release RmlUi sends to the element under the pointer,
    //   ends when the pointer leaves the canvas, or at the next press on the canvas.
    // Escape is a Key like any other: the host decides whether it cancels its gesture.
    // A Click counts 2 when RmlUi reports the press as a double click (dblclick: the primary button pressed within
    // 0.5 s and 3 dp of the previous primary press on the canvas) and the previous press was a single Click on the same
    // item; a third press counts 1 again. Other buttons always count 1.
    // With no press in progress, pointer moves over the canvas give Move with the item under the pointer. A Move
    // replaces the last queued event when that is a Move without left set, so the queue keeps the order of what
    // happened. Leaving the canvas gives one Move with left set, after the Up when a press ends outside; hiding the
    // canvas, or an ancestor, under the pointer gives it in the frame of the hide, at the last pointer position the
    // canvas saw, and RmlUi's own leave then gives no second one. Moves over a widget are the widget's. A change of
    // the view under a still pointer gives no Move: the host calls hit() after changing the view.
    // A wheel over the canvas gives Wheel and does not scroll anything; the canvas never changes its view. Keys reach
    // the canvas while its element has keyboard focus: Enter on a focused item gives Activate, and every other key
    // gives Key.
    // Focus reports that the canvas element gained keyboard focus, or lost it with left set, from anywhere, a widget
    // on the canvas included, or with the element when RmlUi destroys it (a press gains it before its Down), and that
    // an accessibility request moved item focus (see handle_accessibility()). Neither focus_item() nor a key queues
    // Focus: item focus moves only when the host moves it, so the host already knows.
    std::vector<CanvasEvent> take_events();
    // Empty when no item is focused or the focused item is gone. Item focus is state the host sets and the canvas does
    // not draw: the host draws its own highlight at item_bounds(), in the theme's focusBorder color.
    std::string_view focused_item() const;
    // Moves keyboard focus to an item with an accessible name; false for any other ID. It queues no Focus event.
    bool focus_item(std::string_view id);
    // Forgets the focused item, so an item that a new document draws under the same ID is not focused. It queues no
    // Focus event.
    void clear_item_focus();
    // The accessible item next to `from` in a direction (Left, Right, Up, Down, Home, End); nothing at the ends or
    // for another key. An item's place is its points' bounds in content space, a Marker's grown by half its size at the
    // current view. Left and Right step through the row, the items whose vertical extent meets that of `from`, in
    // order of centre x, then top, then drawing order. Up and Down pick the nearest item whose centre is above or
    // below, by vertical, then horizontal distance, then drawing order, from any row. Home and End take the first and
    // last item by the top, then the left of its points' bounds, then drawing order. A step costs the items of its row
    // or of the adjacent one; the order is rebuilt after a layer changes.
    std::optional<std::string> neighbor(std::string_view from, CanvasKey direction) const;
    // Called when an item whose widget flag is set becomes visible: fill the container, a positioned child of the
    // canvas kept over the item's bounds each frame. The canvas removes the container when the item leaves the
    // visible area unless the container holds focus, and when the item goes. The visible area is the one tiles use,
    // the visible content box grown by canvas_cull_margin. The container is a div with position: absolute and drag:
    // block, whose border box the canvas puts on the item's pixels rounded to whole device pixels during the
    // context's update, before its layout, so the host calls nothing per frame. A replaced item keeps its container and
    // is not built again. The builder may not call set_layer(), remove_layer() or set_widget_builder(), which then
    // throw std::logic_error ("Canvas changed from its widget builder"), and may not destroy the canvas. An exception
    // that leaves the builder, that one included, stays in the canvas: it removes the container it was building, logs
    // one RmlUi error "Canvas widget builder failed: <item id>: <what>" ("unknown exception" for one that is not a
    // std::exception), places the other widgets, and builds that item again only after the layer holding it is
    // replaced or the builder changes. The update places containers with the content box of the last layout, so when
    // a frame's layout moves or resizes the canvas, or the dp ratio changes, the canvas asks its context for another
    // update (RequestNextUpdate(0)) as it draws, and the next frame puts them on their items.
    void set_widget_builder(std::function<void(const CanvasItem& item, Rml::Element& container)> builder);

    // Publishes the canvas in the host's AccessibilityFrame, which the host passes to
    // Workbench::publish_accessibility(): the list "host/canvas/<id>" (AccessibleRole::List, multiple, focusable)
    // under parent, with the visible content box as bounds, then one ListItem per item with an accessible name whose
    // drawn pixels meet the visible content box, in drawing order: "host/canvas/<id>/item/<item id>", named with
    // accessible_name passed through verbatim (the canvas renders no $(icon) tokens), selected as set_selection()
    // says, focusable and invokable, with the drawn pixels clipped to the visible content box as bounds. Bounds are in
    // the frame's logical pixels: framebuffer pixels divided by framebuffer_scale, the Frame's. The canvas measures
    // them in its own RmlUi context's pixels, so a canvas in a host's content context publishes window bounds only
    // when that context's origin is the window framebuffer's origin. An item out of view is not published, the focused
    // one included; the cost follows the items near the visible content box, not the layers. While the canvas element
    // has keyboard focus, frame.focused names the focused item, or the list when the focused item is not published or
    // there is none.
    // RmlUi keeps one focus element per context, so a host with a content context beside the workbench's blurs the
    // content context's focus when keyboard input moves to the workbench; otherwise the canvas keeps reporting focus.
    // A detached or hidden canvas, one without layout, and a framebuffer_scale that is not positive and finite
    // describe nothing. Item IDs are unique within a canvas (set_layer() refuses a duplicate across layers) and canvas
    // IDs contain no '/', so a canvas never publishes an ID twice and canvases with distinct IDs never collide.
    void describe_accessibility(AccessibilityFrame& frame, std::string_view parent, float framebuffer_scale) const;
    // Handles a request from Workbench::take_accessibility_requests() for one of this canvas's item controls, against
    // the current items. Focus, Select, AddSelection and RemoveSelection move item focus to the item and keyboard focus
    // to the canvas element, and queue one Focus event that names the item and carries no action. The host owns the
    // selection: when this returns true, the host applies request.action to its own selection for the item the Focus
    // event names (Select replaces the selection with it, AddSelection adds it, RemoveSelection removes it, and Focus
    // leaves the selection as it is) and passes the result to set_selection(). Invoke queues Activate for the item and
    // moves no focus. Focus on the list moves keyboard focus to the canvas element and keeps the focused item; it
    // queues one Focus event when the element gains focus and none when it had it. False, with nothing changed, for
    // another action on the list or an item, any other control, an item that is gone or has no accessible name, and a
    // detached or hidden canvas.
    bool handle_accessibility(const AccessibilityRequest& request);
};

}
