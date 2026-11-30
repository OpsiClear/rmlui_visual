#pragma once

#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/EventListener.h>

#include <string>

namespace rmlui_visual {

// The Properties form for the selected object, mounted under the host's content element.
class InspectorModule::PropertiesPane final : private Rml::EventListener {
    ModuleContext& context_;
    RmlPanes panes_;
    Rml::Element* element_ = nullptr;
    std::string rendered_object_;
    bool built_ = false, dirty_ = true, updating_ = false;

    void rebuild();
    void refresh_values();
    void ProcessEvent(Rml::Event& event) override;

public:
    explicit PropertiesPane(ModuleContext& context);
    ~PropertiesPane() override;
    void place(const Rect& box);
    void hide();
    void mark_dirty() { dirty_ = true; }
    void clear();
};

}
