#pragma once

#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/canvas_navigation.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/transport.hpp>

#include <RmlUi/Core/EventListener.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

// The rows' frames per dp before the view first fits the current sequence's range.
inline constexpr double timeline_initial_scale = 4;   // dp per frame

// Row height metrics in density-independent units. Defaults match timeline_track_height (28) and
// timeline_row_height (20) to preserve existing layout and test expectations. Callers opting into
// integer-pixel rows (with view_.scale_y = 1.0) can pass TimelineRowMetrics::integer_rows().
struct TimelineRowMetrics {
    float track_dp = timeline_track_height;
    float row_dp = timeline_row_height;

    static constexpr TimelineRowMetrics integer_rows() noexcept { return {36.0f, 26.0f}; }
};

// What Insert Key Here keys for the menu the last right click raised: the components that the row under the pointer
// animates, at the frame under it, for the context the menu was raised with.
struct TimelineMenuTarget {
    struct Component {
        std::string object, property, component;
    };
    ActionContext context;
    std::vector<Component> components;
    Time time;
    // The channels the components come from and the item's members: a change that removes one drops the menu.
    std::vector<std::string> watched;
};

// What the view asks of the module that owns it.
class TimelineViewHost {
public:
    virtual ~TimelineViewHost() = default;
    virtual const std::string& current_sequence() const = 0;
    // Makes a root sequence of the document current; another ID changes nothing.
    virtual void choose_sequence(const std::string& sequence) = 0;
    virtual const Transport& playback() const = 0;
    // Seeks the playhead and shows it in the lent view.
    virtual void seek(Time time, bool snap) = 0;
    // Runs a transport or key action as the action registry would, when its status is enabled.
    virtual bool run_action(std::string_view id) = 0;
    virtual void run_shortcut(std::string_view id) = 0;
    virtual ActionStatus action_status(std::string_view id) const = 0;
    virtual Selection& timeline_selection() = 0;
    // A refused or failed run of the view's input, or an applied one, which outdates the refusals.
    virtual void report(OperatorResult result) = 0;
    // Whether the rows canvas has keyboard focus, published as timeline.focus.
    virtual void set_focused(bool focused) = 0;
};

// The timeline pane in the host's content document: a toolbar with the transport, the frame readout, the sequence
// picker and the Add Sequence, Add Track and Add Clip buttons; an empty state with Add Sequence; and below the toolbar
// a header column of RmlUi rows beside a ruler canvas over a rows canvas, with the key strip below them. The rows
// canvas's view is the master: the ruler copies its x origin and scale, and the header rows follow its y origin. The
// canvases exist while the pane is placed and keep their view across a hide. Input from buttons, fields and canvases
// is queued and applied in tick(), never inside RmlUi's dispatch.
class TimelineView final : private Rml::EventListener {
    struct Command {
        std::string name, row, value;
        // The key a strip field or playhead button showed.
        std::string target;
        double wheel = 0;
        bool shift = false, ctrl = false;

        bool at_playhead() const { return name == "edit-key" || name == "delete-key"; }
    };
    // A toolbar button that runs an action, with the label it shows while the action is enabled.
    struct ActionButton {
        Rml::Element* element = nullptr;
        const char* action = nullptr;
        std::string label, shown_title;
        std::optional<bool> shown_enabled;
    };
    // An item's extent in content coordinates, a marker's size included at the current scales.
    struct ContentBox {
        double left = 0, top = 0, right = 0, bottom = 0;
    };
    struct Marquee {
        CanvasPoint start, end;
        // Armed by a press on empty space, active once it drags.
        bool shift = false, ctrl = false, armed = false, active = false;
    };
    // What a press on an item drags: the selected keys, the selected clips, or one clip's start or end.
    enum class DragKind { Keys, Clips, Start, End };
    // An item of the drag layer as it looks at the drag's start, under its drag ID. A diamond keeps the sequence time
    // of its keys, so a trim can tell whether it stays inside the clip.
    struct DragItem {
        CanvasItem item;
        Time at;
        bool diamond = false;
    };
    // A press on a key or a clip: armed by the Down, active from its first Drag, when the dragged items leave the main
    // layers for the drag layer, until the release commits them once or an interruption drops them.
    struct ItemDrag {
        DragKind kind = DragKind::Keys;
        std::string item;
        // The trimmed clip, or the clip under the pointer.
        std::string clip;
        // The Down's content point, and the view point of the last Drag, whose delta the drag layer shows.
        CanvasPoint down, last;
        // The times that snap, the range the delta keeps to and the delta shown.
        std::vector<Time> anchors;
        Time low, high, delta;
        // The pressed clip's window and offset.
        Time start, end, offset;
        // Every clip edge the drag can snap to, sorted.
        std::vector<Time> edges;
        std::unordered_set<std::string> left_out;
        std::vector<DragItem> items;
        // The timeline selection's revision once the drag chose what it drags; the commit acts on the selection, so
        // a drag whose selection changed ends without one.
        std::uint64_t selection = 0;
        bool armed = false, active = false;
    };
    ModuleContext& context_;
    TimelineViewHost& host_;
    RmlPanes panes_;
    Rml::Element* pane_ = nullptr;
    Rml::Element* toolbar_ = nullptr;
    Rml::Element* empty_ = nullptr;
    Rml::Element* body_ = nullptr;
    Rml::Element* corner_ = nullptr;
    Rml::Element* headers_ = nullptr;
    Rml::Element* header_rows_ = nullptr;
    Rml::Element* ruler_box_ = nullptr;
    Rml::Element* rows_box_ = nullptr;
    Rml::Element* readout_ = nullptr;
    Rml::Element* picker_ = nullptr;
    Rml::Element* play_ = nullptr;
    Rml::Element* loop_ = nullptr;
    Rml::Element* strip_ = nullptr;
    Rml::Element* strip_caption_ = nullptr;
    Rml::Element* strip_fields_ = nullptr;
    std::vector<ActionButton> buttons_;
    std::unique_ptr<Canvas> rows_, ruler_;
    std::uint64_t canvas_generation_ = 0;
    CanvasNavigation navigation_;
    // The rows canvas's view, kept while the canvases are gone.
    CanvasView view_{{0, 0}, timeline_initial_scale, 1};
    TimelineRowMetrics row_metrics_;
    // The rows canvas's size in dp as the pane's bounds give it this frame, so a tick never waits for the content's
    // layout to learn it.
    CanvasPoint rows_size_;
    TimelineLayers layers_;
    std::unordered_set<std::string> collapsed_;
    std::vector<Command> commands_;
    Marquee marquee_;
    ItemDrag drag_;
    // Escape ended the press in progress, so its Click selects nothing.
    bool press_escaped_ = false;
    // The pointer over the rows canvas as the last Move saw it, and the view and scene the cursor was chosen for.
    std::optional<CanvasPoint> pointer_;
    CanvasView cursor_view_;
    std::size_t cursor_layers_ = 0;
    bool resize_cursor_ = false;
    // The layers as last passed to the canvases, so only a replaced layer is passed again.
    CanvasLayer pushed_rows_, pushed_clips_, pushed_clips_outside_, pushed_keys_, pushed_outside_, pushed_ruler_,
        pushed_playhead_, pushed_playhead_ruler_;
    std::string sequence_, readout_text_, focus_signature_;
    std::vector<std::string> header_signature_;
    std::vector<std::pair<std::string, std::string>> picker_options_;
    std::unordered_set<std::string> picker_sequences_;
    // The focused item's box and what it was computed from, so a tick reads the layers only when one of them moved.
    std::string focus_item_;
    double focus_scale_x_ = 0, focus_scale_y_ = 0;
    std::size_t focus_layers_ = 0;
    std::optional<ContentBox> focus_box_;
    std::uint64_t selection_revision_ = 0;
    bool scene_dirty_ = true, picker_dirty_ = true, selection_dirty_ = true, fit_pending_ = true;
    bool placed_ = false, focused_ = false, updating_ = false, focus_pending_ = false;
    bool header_geometry_dirty_ = true;
    // What the last apply_input() did, for the tick that follows it: whether it ran, whether it committed a held draft,
    // and whether it found the pane without canvases to draw.
    bool input_applied_ = false, input_committed_ = false, input_skipped_ = false;
    // Set by a replace: the Drag, Up and Click of a press that began before it name items of the old document.
    bool rows_stale_ = false, ruler_stale_ = false;
    // The key strip's key, the place of that key among its diamond's keys and their number, or 0 without a diamond.
    struct StripChoice {
        std::string key;
        std::size_t index = 0, count = 0;
    };
    // The key strip: the key its fields show with its place in its diamond, the fields' IDs, the caption, the text
    // each control showed when the view last set it, the controls whose commit was refused, which show the document's
    // value again even with focus, and the selection, scene and document it was found for.
    StripChoice strip_choice_;
    // The drafts that a hide took from the strip, queued by a blur or Enter or still in the focused field, committed in
    // the next tick or by commit_draft(), in that order.
    std::vector<Command> held_drafts_;
    std::string strip_key_, strip_playhead_key_, strip_form_, strip_caption_text_;
    std::unordered_map<std::string, std::string> strip_shown_;
    std::unordered_set<std::string> strip_refused_;
    std::uint64_t strip_selection_ = 0, strip_revision_ = 0;
    std::size_t scene_updates_ = 0, strip_scene_ = 0;
    bool strip_visible_ = false, strip_dirty_ = true;
    // The menu the last right click asked for, until it is taken, and what its Insert Key Here keys.
    std::optional<TimelineMenuRequest> menu_request_;
    std::optional<TimelineMenuTarget> menu_target_;
    // The menus raised, and how many of them the last tick asked a frame for.
    std::size_t menu_requests_ = 0, asked_menu_requests_ = 0;
    std::optional<bool> shown_playing_, shown_loop_, shown_empty_;
    Rect bounds_;
    float ratio_ = 0;
    std::uint64_t language_ = 0;

    std::string text(std::string_view english) const;
    // Names the retained controls in the selected language, and marks what the rest was built from as out of date.
    void translate_controls();
    // Whether the pane's element still exists; a host that dropped its content document took it.
    bool alive();
    void build();
    void measure();
    std::optional<ContentBox> item_box(std::string_view id) const;
    void reveal(std::string_view id);
    void create_canvases();
    void destroy_canvases();
    void lay_out();
    void apply(const Command& command);
    void remove_from_selection(const std::vector<std::string>& members);
    void ruler_event(const CanvasEvent& event);
    void rows_event(const CanvasEvent& event);
    void key(const CanvasEvent& event);
    void choose(const std::vector<std::string>& members, bool shift, bool ctrl);
    void choose_item(const std::string& item, bool shift, bool ctrl);
    OperatorResult run(std::string_view id, const OperatorParams& params, bool select_created);
    void seek_at(double frame, bool alt);
    void move_item_focus(CanvasKey key);
    void cancel_marquee();
    void show_marquee();
    std::optional<DragKind> clip_edge(std::string_view item, CanvasPoint view) const;
    void update_cursor(const std::string& item);
    void set_resize_cursor(bool resize);
    void arm_drag(const CanvasEvent& event);
    bool start_drag();
    void collect_drag_items();
    Time drag_delta(const CanvasEvent& event) const;
    void drag_to(const CanvasEvent& event);
    void show_drag();
    void end_drag();
    void commit_drag(const CanvasEvent& event);
    void clamp_view();
    void sync_scene();
    void sync();
    void sync_headers();
    void sync_picker();
    void sync_empty_state();
    void sync_toolbar();
    void sync_focus();
    // Raises the menu for an item, or for empty space without one, at a content point and a view box; with_row, the
    // row under the content point is what Insert Key Here keys.
    void raise_menu(const std::string& item, CanvasPoint content, const Rect& box, bool with_row);
    void keyboard_menu();
    // The focused strip field's draft and the key it was typed for, when it differs from what the field showed.
    std::optional<Command> focused_draft() const;
    void drop_menu();
    StripChoice strip_choice() const;
    void show_strip_caption(const std::string& caption, const std::string& label);
    Rml::Element* focused_strip_control() const;
    // Commits a strip control's draft to a key. A refusal goes to the host's report unless report is false.
    OperatorResult commit_strip(const std::string& key, const std::string& control, const std::string& draft,
        bool report = true);
    void build_strip(const std::vector<PropertyField>& fields, bool keep_focus, bool edit_value);
    void refresh_strip(const std::vector<PropertyField>& fields);
    void sync_strip(bool edit_value = false);
    void strip_event(Rml::Event& event);
    void push(Canvas& canvas, std::string_view name, int order, const CanvasLayer& layer, CanvasLayer& pushed);
    void ProcessEvent(Rml::Event& event) override;

public:
    TimelineView(ModuleContext& context, TimelineViewHost& host);
    ~TimelineView() override;
    TimelineView(const TimelineView&) = delete;
    TimelineView& operator=(const TimelineView&) = delete;

    void place(const Rect& bounds);
    void hide();
    // Commits a focused strip draft now, as a blur would, when its key still exists, as before the strip shows another
    // key.
    void commit_focused_draft();
    // Commits every pending strip draft now: the ones a hide held, the ones a blur or Enter queued and the focused
    // field's. Returns the first refusal's sentence without reporting it, or empty. The module calls it before it
    // detaches.
    std::string commit_draft();
    // Moves keyboard focus to the rows, or Add Sequence when empty, now or when placed.
    bool focus();
    // Follows a change of the document; a replace starts the view state over.
    void document_changed(const Document& document, const DocumentChange& change);
    // Applies the queued input: the strip's, the buttons' and the canvases' events. The module calls it before the
    // transport advances, so a pause given while a frame showed stops on that frame.
    void apply_input();
    // Applies the queued input when apply_input() did not, and brings the canvases and the header rows up to date.
    // Returns whether the host needs another frame: for a menu raised in this tick, a held draft committed, or input
    // that hid the pane through a listener, which destroyed the canvases before they were brought up to date.
    bool tick();
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool handle_accessibility(const AccessibilityRequest& request);
    // The menu the last right click asked for, once.
    std::optional<TimelineMenuRequest> take_menu_request();
    // What the last request's Insert Key Here keys, or null.
    const TimelineMenuTarget* menu_target() const { return menu_target_ ? &*menu_target_ : nullptr; }
    Canvas* canvas() { return rows_.get(); }
    Canvas* ruler() { return ruler_.get(); }
    const TimelineRowMetrics& row_metrics() const { return row_metrics_; }
    void set_row_metrics(TimelineRowMetrics metrics);
};

}
