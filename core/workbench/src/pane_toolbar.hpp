#pragma once

#include <rmlui_visual/widgets.hpp>

#include <RmlUi/Core/EventListener.h>

#include <functional>

namespace Rml { class ElementText; }

namespace rmlui_visual {

// Retains buttons across selection and enablement changes, including while a keyboard user has focus.
class PaneToolbar final : Rml::EventListener {
    struct Button {
        Rml::Element* node;
        ActionBarItem item;
    };
    Rml::Element* row_;
    Rml::ElementText* summary_;
    std::vector<Button> buttons_;
    std::size_t sources_ = 0;
    std::function<void(std::string_view)> invoke_;
    void ProcessEvent(Rml::Event& event) override;

public:
    PaneToolbar(Rml::Element& parent, std::function<void(std::string_view)> invoke);
    bool update(const std::vector<ActionBarItem>& sources, const std::vector<ActionBarItem>& actions,
        std::string_view summary);
    void describe_accessibility(AccessibilityFrame& frame, float ratio, const std::string& owner, Rect clip) const;
    bool accessibility_request(const AccessibilityRequest& request, const std::string& owner);
};

}
