#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/EventListener.h>

namespace Rml { class Event; }

namespace rmlui_visual {

struct CanvasElementHost {
    virtual ~CanvasElementHost() = default;
    virtual void on_detach() = 0;
    virtual void on_event(Rml::Event& event) = 0;
    virtual void on_update_widgets() = 0;
    virtual void on_styles_changed() = 0;
    virtual void on_fonts_changed() = 0;
    virtual void on_check_visibility() = 0;
    virtual void on_cancel_press() = 0;
    virtual void on_render() = 0;
};

// The <rvis-canvas> element. It draws for the Canvas that owns it and clips its own drawing, because RmlUi clips an
// element only by its overflowing ancestors. It listens to its own input events and removes the listeners before it
// goes, so RmlUi never calls into a destroyed listener.
class CanvasElement final : public Rml::Element, private Rml::EventListener {
    CanvasElementHost* owner_ = nullptr;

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
    void set_owner(CanvasElementHost* owner);
};

// Creates an <rvis-canvas> element for parent.
Rml::ElementPtr create_canvas_element(Rml::Element& parent);

}
