#pragma once

#include <rmlui_visual/canvas.hpp>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/EventListener.h>

#include <string>

namespace rmlui_visual {

// The <rvis-canvas> element. It draws for the Canvas that owns it and clips its own drawing, because RmlUi clips an
// element only by its overflowing ancestors.
class CanvasElement final : public Rml::Element, private Rml::EventListener {
    Canvas::Impl* owner_ = nullptr;

    void ProcessEvent(Rml::Event& event) override;

protected:
    void OnRender() override;

public:
    explicit CanvasElement(const Rml::String& tag);
    ~CanvasElement() override;

    // Null detaches the element from its canvas, which then stops drawing it.
    void set_owner(Canvas::Impl* owner);
};

inline constexpr const char* canvas_tag = "rvis-canvas";

// Registers the element's instancer with the running RmlUi (again after a restart) and creates an element.
Rml::ElementPtr create_canvas_element(Rml::Element& parent);

// The canvas's state, shared by Canvas and its element.
struct Canvas::Impl {
    std::string id;
    // Null once RmlUi destroyed the element, such as with its document.
    CanvasElement* element = nullptr;
    CanvasView view;
    CanvasStats stats;

    void render();
};

}
