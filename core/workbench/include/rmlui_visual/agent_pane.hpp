#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/agent.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Rml { class Element; }

namespace rmlui_visual {

class Workbench;
struct QuickPickInput;

// Starts hidden. A host with a content document supplies workbench_views_stylesheet and routes input there.
class AgentPane {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    using Command = std::function<void(const AgentCommand&)>;
    using PickImage = std::function<void()>;

    // Dispatch synchronously; throw on refusal to keep the draft and show the reason inline.
    AgentPane(Rml::Element& parent, Command on_command, PickImage pick_image = {});
    // Without a host document, Workbench renders, themes and exposes the pane to accessibility clients.
    // Place it in logical window coordinates using the Frame's framebuffer scale.
    AgentPane(Workbench& workbench, Command on_command, PickImage pick_image = {});
    ~AgentPane();
    void place(Rect bounds, float framebuffer_scale = 1.f);
    void set_visible(bool visible);
    void focus();
    void blur();
    bool keyboard_active() const;
    // Workbench mount only. Send logical pointer events including outside presses and releases, committed text,
    // QuickPickKey navigation and editing keys, and pointer.space for activating controls. Returns true over the
    // pane or a dropdown, or while the pane owns a press up through its release. The caret is logical.
    bool input(const QuickPickInput& input);
    std::optional<Rect> caret() const;
    void update(const AgentSnapshot& snapshot);
    // The displayed draft's conversation, for hosts whose session may advance before the next update.
    std::string_view conversation() const;
    // Complete one host picker at a time on the UI thread with a PNG or JPEG base64 data URL.
    void attach_image(std::string data_url);
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool accessibility_request(const AccessibilityRequest& request);
};

}
