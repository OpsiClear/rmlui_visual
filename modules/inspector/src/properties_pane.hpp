#pragma once

#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/EventListener.h>

#include <string>
#include <unordered_map>

namespace Rml { class ElementFormControl; }

namespace rmlui_visual {

// The Properties form for the selection's primary object, mounted under the host's content element. A field commits
// on Enter or when it loses focus, and only when its text differs from what the pane last showed in it. Fields
// follow the document, except a focused field while it holds an edit.
class InspectorModule::PropertiesPane final : private Rml::EventListener {
    ModuleContext& context_;
    RmlPanes panes_;
    Rml::Element* element_ = nullptr;
    std::string rendered_object_;
    // The text that each field showed when the pane last set it.
    std::unordered_map<std::string, std::string> shown_;
    bool built_ = false, dirty_ = true, updating_ = false;

    void rebuild();
    void refresh_values();
    void show(Rml::ElementFormControl& control, const PropertyField& field);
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
