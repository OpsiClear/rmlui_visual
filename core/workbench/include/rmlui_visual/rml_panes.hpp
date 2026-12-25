#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <memory>
#include <string>
#include <string_view>

namespace Rml {
class Context;
class Element;
class ElementDocument;
}

namespace rmlui_visual {

class Workbench;
struct Frame;
struct ViewPaneDescriptor;

enum class PaneOverflow { Clip, Visible, Auto };

// Manage absolute pane layout in a host RML document. Use on the RmlUi thread.
// Keep the containing element positioned to define the pane coordinate origin.
class RmlPanes {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    RmlPanes();
    ~RmlPanes();
    RmlPanes(const RmlPanes&) = delete;
    RmlPanes& operator=(const RmlPanes&) = delete;

    // Borrow an existing element. Unmounting restores its managed inline styles.
    bool mount(std::string id, Rml::Element& element, PaneOverflow overflow = PaneOverflow::Clip);

    // Append a managed div and populate it with app-supplied RML.
    // Unmounting removes the created subtree and releases its resources.
    Rml::Element* create(std::string id, Rml::Element& parent, std::string_view markup = {},
        PaneOverflow overflow = PaneOverflow::Clip);

    // Keep editors adjacent in keyboard traversal, even across independently managed panes. The
    // editor ID is available as data-editor on the div. Moving it retains its owner and children.
    Rml::Element* create_editor(std::string_view id, Rml::Element& parent);
    static void reparent_editor(Rml::Element& pane, Rml::Element& parent, Rml::Element* before = nullptr);

    // Bounds use logical coordinates relative to the CSS positioning container.
    // The framebuffer scale converts the bounds to the active context's pixels.
    bool place(std::string_view id, Rect bounds, float framebuffer_scale = 1.f);
    // Showing a pane restores the host's display style from before it was hidden.
    bool set_visible(std::string_view id, bool visible);

    // Wire on_layout, on_visibility_changed, and on_focus for a mounted pane matching view.id.
    // The workbench and framebuffer_scale reference must outlive the view callbacks.
    void bind(ViewPaneDescriptor& view, const Workbench& workbench, const float& framebuffer_scale);

    // The host retains ownership of borrowed nodes and may unload its document.
    // An ID with an expired element can be reused.
    Rml::Element* element(std::string_view id) const;
    bool unmount(std::string_view id);
    void clear();
};

// Synchronize a host RML context and document with the active workbench theme, DPI scale,
// and reduced motion policy. Returns true when the stylesheet changed and was reapplied.
bool sync_host_document(const Workbench& workbench, const Frame& frame,
    Rml::Context& content, Rml::ElementDocument& document,
    std::string_view host_rcss, std::string& applied_theme,
    int pixel_width = 0, int pixel_height = 0,
    bool include_views_stylesheet = true);

}
