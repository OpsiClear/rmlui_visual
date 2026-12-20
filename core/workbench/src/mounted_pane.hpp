#pragma once

#include <rmlui_visual/rml_panes.hpp>

#include <optional>

namespace rmlui_visual {

class Workbench;
struct QuickPickInput;

// A pane can live in a host document or share the persistent workbench layer. Only the latter routes input here.
class MountedPane {
    RmlPanes panes_;
    Rml::Element* editor_ = nullptr;
    bool pressed_ = false;

protected:
    MountedPane(Rml::Element& parent, PaneOverflow overflow);
    virtual ~MountedPane() = default;
    void attach(Workbench& host, Rml::Element* editor);
    virtual void scroll_wheel(float wheel, int modifiers);
    char suppress_input = 0;

public:
    Workbench* workbench = nullptr;
    bool visible = false;
    static Rml::Element& document(Workbench& host);
    Rml::Element* root() const;
    void detach();
    bool place(Rect bounds, float framebuffer_scale);
    void set_visible(bool show);
    void focus(Rml::Element* target);
    void cancel_press();
    virtual void blur();
    bool interactive() const;
    bool keyboard_active() const;
    bool input(const QuickPickInput& input);
    std::optional<Rect> caret() const;
    virtual bool dropdown_open() const { return false; }
    virtual void describe_accessibility(AccessibilityFrame& frame, float ratio) const = 0;
    virtual bool accessibility_request(const AccessibilityRequest& request) = 0;
};

}
