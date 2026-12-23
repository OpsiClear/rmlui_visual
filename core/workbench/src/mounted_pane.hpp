#pragma once

#include <rmlui_visual/rml_panes.hpp>

#include <optional>

namespace rmlui_visual {

class Workbench;
struct QuickPickInput;

// A pane can live in a host document or share the persistent workbench layer. Only the latter routes input here.
class MountedPane {
    RmlPanes panes_;
    bool pressed_ = false;
    // Another surface owns the input, so this pane keeps its state and takes none.
    bool covered() const;

protected:
    MountedPane(Rml::Element& parent, PaneOverflow overflow);
    virtual ~MountedPane() = default;
    void attach(Workbench& host);
    virtual void scroll_wheel(float wheel, int modifiers);
    // Text typed while no text field has the focus.
    virtual void type(std::u32string_view) {}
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
    // The focused text field or text area of this pane.
    Rml::Element* focused_text() const;
    virtual bool dropdown_open() const { return false; }
    // While visible, a modal pane covers the window and takes all of its input. The focus below it stays in place, and
    // is active again when the pane closes.
    virtual bool modal() const { return false; }
    virtual void describe_accessibility(AccessibilityFrame& frame, float ratio) const = 0;
    virtual bool accessibility_request(const AccessibilityRequest& request) = 0;
};

}
