#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/dialog.hpp>

#include <functional>
#include <memory>

namespace Rml { class Element; }

namespace rmlui_visual {

class DialogOverlay {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    using Respond = std::function<void(const DialogResponse&)>;
    DialogOverlay(Rml::Element& parent, Respond on_response);
    // Supply a monotonic millisecond clock when the host controls UI time.
    DialogOverlay(Rml::Element& parent, Respond on_response, std::function<double()> now_ms);
    ~DialogOverlay();
    void update(const DialogState& state);
    // An open modal replaces the controls behind it in the host frame.
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
