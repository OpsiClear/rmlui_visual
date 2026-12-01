#pragma once

#include <rmlui_visual/canvas.hpp>

#include "canvas_scene.hpp"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/EventListener.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class Event; }

namespace rmlui_visual {

// The <rvis-canvas> element. It draws for the Canvas that owns it and clips its own drawing, because RmlUi clips an
// element only by its overflowing ancestors. It listens to its own input events and removes the listeners before it
// goes, so RmlUi never calls into a destroyed listener.
class CanvasElement final : public Rml::Element, private Rml::EventListener {
    Canvas::Impl* owner_ = nullptr;

    void ProcessEvent(Rml::Event& event) override;

protected:
    void OnUpdate() override;
    void OnRender() override;
    void OnPropertyChange(const Rml::PropertyIdSet& changed) override;
    void OnStyleSheetChange() override;
    void OnChildAdd(Rml::Element* child) override;
    void OnChildRemove(Rml::Element* child) override;

public:
    explicit CanvasElement(const Rml::String& tag);
    ~CanvasElement() override;

    // Null detaches the element from its canvas, which then stops drawing it.
    void set_owner(Canvas::Impl* owner);
};

// Creates an <rvis-canvas> element for parent.
Rml::ElementPtr create_canvas_element(Rml::Element& parent);

// The canvas's content box offset and size in framebuffer pixels, and its context's dp ratio.
struct CanvasLayoutBox {
    Rml::Vector2f offset, size;
    float ratio = 0;

    bool operator==(const CanvasLayoutBox& other) const {
        return offset == other.offset && size == other.size && ratio == other.ratio;
    }
    bool operator!=(const CanvasLayoutBox& other) const { return !(*this == other); }
};

CanvasLayoutBox canvas_layout_box(Rml::Element& element);

// The press in progress, from its Down to its Up.
struct CanvasPress {
    bool active = false;
    // Whether a Drag was reported, so the release is no Click.
    bool dragging = false;
    // Whether RmlUi reported the press as the second of a double click on the previous Click's item.
    bool double_click = false;
    int button = 0;
    std::string item;
    // View points of the Down and of the latest pointer position.
    CanvasPoint start, last;
    // The Down in framebuffer pixels, for the slop.
    CanvasPoint start_px;
};

// The canvas's state, shared by Canvas and its element.
struct Canvas::Impl {
    std::string id;
    // Null once RmlUi destroyed the element, such as with its document.
    CanvasElement* element = nullptr;
    CanvasView view;
    CanvasStats stats;
    CanvasScene scene;
    std::vector<CanvasEvent> events;
    std::string focused;
    CanvasPress press;
    std::function<void(const CanvasItem&, Rml::Element&)> widget_builder;
    // The widget containers by item ID.
    std::map<std::string, Rml::ObserverPtr<Rml::Element>, std::less<>> widgets;
    // The items whose build threw, with the layer that held them, built again once their layer or the builder changes.
    std::map<std::string, CanvasLayer, std::less<>> failed_widgets;
    // The layout update_widgets() last placed the containers with.
    CanvasLayoutBox widgets_placed;
    // Set while the widget builder runs, which may not change the canvas.
    bool building = false;
    // The item of the last single Click, which a double click must repeat.
    std::optional<std::string> last_click;
    // Whether a Move over the canvas was reported since the last leave, and whether the pointer left during a press.
    bool hovering = false, pending_leave = false;
    // Where the pointer left, and the last view point the canvas saw it at, where a hide leaves.
    CanvasPoint leave_point, last_pointer;
    // Whether the element is the context's focus element, as last reported with a Focus event.
    bool element_focused = false;

    void render();
    // The element was destroyed: drop what belongs to it.
    void detach();

    // canvas_input.cpp
    // None while the canvas is detached, hidden or without layout.
    std::optional<CanvasPlacement> placement() const;
    void process(Rml::Event& event);
    // Ends the press in progress with Up and no Click.
    void cancel_press();
    // While the canvas or an ancestor is hidden: ends the press and reports the leave.
    void check_visibility();
    const CanvasItem* focused_target() const;
    // An event at the item's centre, or at 0 without an item.
    CanvasEvent item_event(CanvasEventType type, const CanvasItem* item) const;
    // Reports a change of the element's keyboard focus with a Focus event.
    void set_element_focused(bool focused);
    // Reports a change of the element's keyboard focus since the last check.
    void sync_focus();

    // canvas_widgets.cpp
    // Adds, removes and places the widget containers for this frame's view, before the context's layout.
    void update_widgets();
    // After drawing: asks the context for another update when the layout moved or resized the canvas, or the dp ratio
    // changed, since update_widgets() placed the containers.
    void follow_layout();
    CanvasPoint view_point(CanvasPoint framebuffer) const;
    double slop_px() const;
    CanvasEvent pointer_event(CanvasEventType type, CanvasPoint point, const Rml::Event& event) const;
    void begin_press(Rml::Event& event);
    void move(Rml::Event& event);
    void release(Rml::Event& event);
    void wheel(Rml::Event& event);
    void key(Rml::Event& event);
    void double_click(Rml::Event& event);
    void hover(Rml::Event& event);
    void leave(Rml::Event& event);
    // Reports the leave that waited for the press to end.
    void leave_after_press();
    // Throws std::logic_error while the widget builder runs.
    void check_not_building() const;
    // Queues a Move, in place of the last queued event when that is a Move other than a leave.
    void queue_move(CanvasEvent move);
    // Builds one widget container; false when the builder threw, which is logged and leaves no container.
    bool build_widget(const CanvasItem& item, const CanvasPlacement& at);
};

}
