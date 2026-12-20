#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/timeline_model.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

class Canvas;

// The ViewArea::Panel view, titled "Timeline", and its canvases, whose controls are "host/canvas/timeline/..." and
// "host/canvas/timeline-ruler".
inline constexpr auto timeline_view = "timeline";
inline constexpr auto timeline_canvas_id = "timeline";
inline constexpr auto timeline_ruler_id = "timeline-ruler";

struct TimelineOptions {
    // Seconds on a monotonic clock, read only while playing. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
    // A host that rebinds keys can disable a transport action's default canvas shortcuts by its action ID.
    // Empty: use the built-in shortcuts. Toolbar buttons and programmatic actions are unaffected.
    std::function<bool(std::string_view)> use_default_shortcut = {};
};

// A right click on the rows canvas, or the Menu key or Shift+F10 while it has focus, asks the host for the menu of
// timeline_context_surface. The host opens it at the anchor as it opens a menu bar menu, with the actions
// ActionRegistry::capture_actions(surface, context) lists, and invokes the one chosen with that context.
struct TimelineMenuRequest {
    std::string surface;
    // The pointer as an empty rectangle, or the focused item's bounds for a key: the content context's pixels divided
    // by the framebuffer scale, which are the window's logical coordinates, as MenuBarRequest's anchor, when the
    // content context's origin is the window's (as the canvas assumes too).
    Rect anchor;
    // The view timeline_view, and the item under the pointer: a clip's ID, the first key of a diamond, or empty over
    // empty space.
    ActionContext context;
};

class TimelineModule final : public Module {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    explicit TimelineModule(TimelineOptions options = {});
    ~TimelineModule() override;
    TimelineModule(const TimelineModule&) = delete;
    TimelineModule& operator=(const TimelineModule&) = delete;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
    // For hosts sharing the pane's controller. The module owns its attachment and lifetime.
    TimelineController& controller();
    // The current sequence; empty without one, and while the module is detached.
    const std::string& sequence() const;
    // Keys, clips and tracks chosen in the timeline: view state, pruned from each change and cleared on a replace and
    // on detach. Its revision tells a view when to draw it again.
    Selection& selection();
    const Selection& selection() const;
    // The playhead and play state of the current sequence. Detach pauses it and forgets the range.
    const Transport& transport() const;
    bool seek(Time time, bool snap = true);
    bool set_playing(bool playing);
    void set_loop(bool loop);
    // The next refused or failed run of the timeline's own input, once, oldest first.
    std::optional<OperatorResult> take_refusal();
    // Commits the key strip's pending draft now, as leaving its field would in the next tick: the focused field's edit,
    // a draft that a blur or Enter queued, or one that a hide held. A host calls it before a command that must see
    // what the strip shows, such as a save. Returns the refusal's sentence, through translate, which it does not also
    // queue for take_refusal(), or empty when the draft committed, when nothing was pending, and for a draft whose key
    // is gone, which is dropped. The refused field shows the key's value again after the next tick.
    std::string commit_draft();
    // The menu the last right click asked for, once.
    std::optional<TimelineMenuRequest> take_menu_request();
    // The accessibility controls of the rows canvas while the view shows; the host passes the frame on to
    // Workbench::publish_accessibility(). They are the only part of the pane that reaches UI Automation: the toolbar,
    // the header rows, the sequence picker and the key strip's fields carry names in aria-label attributes, which
    // nothing publishes yet, as for Properties' fields.
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    // Handles a request for one of the rows canvas's controls: Select, AddSelection and RemoveSelection change the
    // timeline selection by the item's members as the canvas moves item focus to it, mapped through the document as it
    // is, so a member deleted since the last frame is never selected; Invoke activates. False for any other control.
    bool handle_accessibility(const AccessibilityRequest& request);
    // The canvases while the view shows, else null; hosts and checks read them.
    Canvas* canvas();
    Canvas* ruler();
};

} // namespace rmlui_visual
