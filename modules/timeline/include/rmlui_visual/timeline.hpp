#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/transport.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Canvas;

inline constexpr auto timeline_module_id = "timeline";
inline constexpr auto key_property_operator = "animation.key_property";
inline constexpr auto animated_transform_operator = "animation.set_transform";
inline constexpr auto animated_color_operator = "animation.set_color";
inline constexpr auto add_sequence_operator = "sequence.add";
inline constexpr auto set_sequence_range_operator = "sequence.set_range";
inline constexpr auto set_sequence_rate_operator = "sequence.set_rate";
inline constexpr auto add_track_operator = "track.add";
inline constexpr auto set_track_mute_operator = "track.set_mute";
inline constexpr auto add_clip_operator = "clip.add";
inline constexpr auto set_clip_range_operator = "clip.set_range";
inline constexpr auto move_clips_operator = "clip.move";
inline constexpr auto split_clip_operator = "clip.split";
inline constexpr auto insert_key_operator = "key.insert";
inline constexpr auto set_key_time_operator = "key.set_time";
inline constexpr auto move_keys_operator = "key.move";
inline constexpr auto set_key_value_operator = "key.set_value";
inline constexpr auto set_key_interpolation_operator = "key.set_interpolation";
inline constexpr auto set_key_handles_operator = "key.set_handles";
inline constexpr auto delete_timeline_items_operator = "timeline.delete";
// The menu surface of the timeline's items, which the host opens as a menu bar menu.
inline constexpr auto timeline_context_surface = "timeline.context";
inline constexpr auto constant_interpolation_action = "timeline.interpolation.constant";
inline constexpr auto linear_interpolation_action = "timeline.interpolation.linear";
inline constexpr auto bezier_interpolation_action = "timeline.interpolation.bezier";
inline constexpr auto insert_key_here_action = "timeline.insert_key";
inline constexpr auto play_pause_action = "timeline.play_pause";
inline constexpr auto stop_action = "timeline.stop";
inline constexpr auto loop_action = "timeline.loop";
inline constexpr auto next_frame_action = "timeline.next_frame";
inline constexpr auto previous_frame_action = "timeline.previous_frame";
inline constexpr auto first_frame_action = "timeline.first_frame";
inline constexpr auto last_frame_action = "timeline.last_frame";
inline constexpr auto next_key_action = "timeline.next_key";
inline constexpr auto previous_key_action = "timeline.previous_key";
inline constexpr auto key_transform_action = "timeline.key_transform";
inline constexpr auto key_color_action = "timeline.key_color";
inline constexpr auto timeline_playing_key = "timeline.playing";
inline constexpr auto timeline_loop_key = "timeline.loop";
inline constexpr auto timeline_focus_key = "timeline.focus";
inline constexpr auto timeline_has_sequence_key = "timeline.hasSequence";
// The ViewArea::Panel view, titled "Timeline", and its canvases, whose controls are "host/canvas/timeline/..." and
// "host/canvas/timeline-ruler".
inline constexpr auto timeline_view = "timeline";
inline constexpr auto timeline_canvas_id = "timeline";
inline constexpr auto timeline_ruler_id = "timeline-ruler";

struct TimelineOptions {
    // Seconds on a monotonic clock, read only while playing. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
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

// The key strip's fields for a key: "timeline-key-time" (Time: the key's sequence time, its clip's start plus its
// content time minus the clip's offset, in frames of the sequence's rate), "timeline-key-value" (Real),
// "timeline-key-interpolation" (Choice: constant, linear and bezier, labelled "Constant", "Linear" and "Bezier") and,
// for a Bezier key, "timeline-key-left-time", "timeline-key-left-value", "timeline-key-right-time" and
// "timeline-key-right-value" (the handles: times as Time fields of frames relative to the key, values as numbers).
// Labels go through translate. A sequence whose rate parts are not both positive counts 24 fps. Empty for an ID that
// is not a key, and for a key without a valid time or whose clip has no valid range.
std::vector<PropertyField> key_fields(const Document& document, std::string_view key,
    const Translate* translate = nullptr);
// What the key strip names a key by: its channel's target object (its name, or its ID without one), the property's
// row label and the component as Properties names it ("Location X", "Rotation Z", "Scale Y"; "X" for a vector; "Red",
// "Green", "Blue" or "Alpha" for a color; none for a number), joined with " · ", each part through translate. Empty
// for an ID that is not a key or a key without a channel.
std::string key_caption(const Document& document, std::string_view key, const Translate* translate = nullptr);
// Commits one control of key_fields() to the key alone: the time through key.set_time with "key" and the content time
// the typed sequence time gives, the value through key.set_value, the interpolation through key.set_interpolation, and
// one handle number through key.set_handles with the other three as stored. Refuses an invalid draft with the field's
// message as a sentence, an ID that is not a key with "The key does not exist.", a control the key does not show with
// "The field does not exist.", a time outside the key's clip's window [start, start + duration) with "The time must
// lie inside the key's clip." (key.set_time itself moves a key anywhere its builder allows), and passes on the
// operator's refusals. Sentences go through translate.
OperatorResult commit_key_field(OperatorRegistry& operators, const Document& document, std::string_view key,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr);

// The timeline: it owns the animation of the document's current sequence and the operators that edit animated values.
// On attach it:
// - registers the object types in ModuleContext::types: "sequence" shown, and "track", "clip", "channel" and "key"
//   hidden, all five non-spatial, labelled through ModuleContext::translate. It throws std::invalid_argument when one
//   is taken, and ("The timeline needs a type registry") when the host lends no registry, without which the scene's
//   operators and Properties would treat the timeline's objects as scene objects;
// - indexes the current sequence with an AnimationIndex and adds its provider, "animation", to
//   ModuleContext::evaluated, or to a view of its own when the host lends none, which only the module reads. The
//   provider names animation.set_transform as the commit operator of "transform", animation.set_color as that of
//   "color" and animation.key_property as its key operator. Asking for an operator's name has no side effect. The
//   module keeps the view it attached to until it detaches: a host may lend the other modules another view
//   meanwhile, which the timeline neither drives nor reads, while it goes on driving the one it attached to. A lent
//   view of another document at attach throws std::logic_error;
// - registers three operators in the category "Animation", without placements, each with a declared schema:
//   animation.key_property  "Key Property". Parameters "object", "property" (required), "component" and "time"
//                           (required). Keys the component, or every component, of the property at the time in the
//                           current sequence, creating the sequence, track, clip and channel it lacks, with the value
//                           the index shows there; a new key is Bezier with flat handles, as key_property() gives
//                           it. Without "object" it keys the spatial members of the selection in
//                           the order they were chosen, in one change built against a copy of the document, so one
//                           sequence serves them all; it refuses with "Select an object to key." when there is none.
//                           Only scene objects are keyed: an "object" whose type ModuleContext::types registers
//                           non-spatial, such as a key or a clip, is refused with "Only scene objects can be keyed."
//   animation.set_transform "Set Transform at Time". Parameters "object", "transform" and "time" (all required) and
//                           "gesture", whose commits merge into one undo step.
//   animation.set_color     "Set Color at Time". Parameters "object", "color" and "time", all required.
//   The two commit operators record the whole shown value at the time through commit_value(): a component the index
//   animates and that differs from the shown number is keyed, any other that differs from the stored number is
//   stored, and an unchanged value adds no undo step. Each operator refuses with the reasons of key_property() or
//   commit_value() through ModuleContext::translate, so a key at time_limit or beyond is refused while a stored-only
//   commit at time_limit is accepted. A poll depends only on its own parameters and the document, so the runs of a
//   group can all be polled before the first one runs.
// - registers the timeline's operators in the category "Timeline", each with a declared schema, a title that names its
//   undo step and a poll that refuses with the reason of the builder of animation_edits.hpp it wraps, through
//   ModuleContext::translate; a time beyond time_limit is refused with the builder's sentence:
//   sequence.add           "Add Sequence" (palette 5, 0). "name". add_sequence().
//   sequence.set_range     "Set Sequence Range". "sequence", and "start" and "duration" (required).
//                          set_sequence_range().
//   sequence.set_rate      "Set Frame Rate". "sequence", and "numerator" and "denominator" (required).
//                          set_sequence_rate().
//   track.add              "Add Track". "sequence" (required) and "name". add_track().
//   track.set_mute         "Mute Track". "track" and "mute" (required). set_tracks_mute().
//   clip.add               "Add Clip". "track", "start" and "duration", all required. add_clip(): where the track has
//                          no room, the clip goes on a new track right after it, in the same undo step.
//   clip.set_range         "Set Clip Range". "clip", "start" and "duration" (required), "offset" and "gesture".
//                          set_clip_ranges(). Without "clip", every clip it acts on gets the one start and duration.
//   clip.move              "Move Clips". "clip", "delta" (required) and "gesture". Every clip it acts on moves by the
//                          delta with its keys, in one set_clip_ranges() judged on the end state, so a drag of many
//                          clips is one run and one sort of each track.
//   clip.split             "Split Clip". "clip" and "time" (required). split_clip(); several clips are each split
//                          against a copy of the document with the earlier splits applied, so a run over several
//                          clips copies the document once for each build, its poll and its execute.
//   key.insert             "Insert Key". "channel", "time" (a content time of the clip) and "value", all required,
//                          and "interpolation" (constant, linear or bezier; bezier when omitted). insert_key().
//   key.set_time           "Set Key Time". "key", "time" (required, a content time) and "gesture". set_key_times().
//                          Keys of different channels align at the time; two keys of one channel, of which the drop
//                          rule would keep one, are refused with "Two keys of one channel cannot move to one time."
//   key.move               "Move Keys". "key", "delta" (required) and "gesture". Every key it acts on moves by the
//                          delta in one set_key_times(), where a key dropped onto another replaces it.
//   key.set_value          "Set Key Value" (palette 5, 1). "key", "value" (required) and "gesture". set_key_values().
//   key.set_interpolation  "Set Interpolation" (palette 5, 2). "key" and "interpolation" (required: constant, linear
//                          or bezier). set_key_interpolation().
//   key.set_handles        "Set Key Handles". "key", and "left_time", "right_time", "left_value" and "right_value"
//                          (required). set_key_handles().
//   timeline.delete        "Delete Timeline Items" (palette 5, 3; timeline.context 1, 0). "item". delete_items().
//   An operator with a "track", "clip", "key" or "item" parameter acts on the item it names. Without it, it acts on
//   ActionContext::item alone when the timeline selection does not hold that item (a context item of another type, or
//   one the document lacks, gives it nothing to act on), or else on the members of the timeline selection of its type
//   (any sequence, track, clip, channel or key for timeline.delete) in the order they were chosen; an item whose
//   ancestor is also acted on is carried by it. With nothing to act on it refuses with the
//   builder's "Select a track.", "Select a clip.", "Select a key." or "Select a key, clip or track." The sequence
//   operators act on the current sequence without "sequence" and refuse with "Add a sequence first." without one.
//   Runs that share a "gesture" merge into one undo step. No timeline operator changes the object selection or selects
//   what it creates. A poll is remembered, one result for each of the last few sets of parameters, until the
//   document, the timeline selection, the context item or the current sequence changes, so a palette or a menu that
//   asks every frame pays for one poll of each.
// - with ModuleContext::actions, registers the transport and key actions in the category "Timeline" (titles through
//   ModuleContext::translate; shortcut labels only, without a `when` clause, so the palette always lists them and the
//   host maps the keys):
//   timeline.play_pause      "Play/Pause" (palette 4, 0; "Space")
//   timeline.stop            "Stop" (palette 4, 1): pauses and goes to the start
//   timeline.loop            "Loop Playback" (palette 4, 2; checked while looping)
//   timeline.next_frame      "Next Frame" (palette 4, 3; "Right")
//   timeline.previous_frame  "Previous Frame" (palette 4, 4; "Left")
//   timeline.first_frame     "First Frame" (palette 4, 5; "Home")
//   timeline.last_frame      "Last Frame" (palette 4, 6; "End")
//   timeline.next_key        "Next Key" (palette 4, 7; "Up")
//   timeline.previous_key    "Previous Key" (palette 4, 8; "Down")
//   timeline.key_transform   "Key Transform" (palette 4, 9; "I")
//   timeline.key_color       "Key Color" (palette 4, 10)
//   The first nine are disabled with "Add a sequence first." without a current sequence; at a rate that is not exact,
//   Play/Pause, the frame steps and First and Last Frame are disabled with "A frame rate must give whole flicks per
//   frame." Their states read the current sequence and its rate, never its keys. Next and Previous Key seek to
//   adjacent_key_time() when they run, without snapping and at any rate, so a key between frames is reached exactly;
//   toward a key beyond the range's end Next Key stops at the range's last flick, and toward one before its start
//   Previous Key stops at the start. The key actions run animation.key_property at the playhead for every component
//   of the transform or the color of the selection's spatial members, creating the sequence when there is none, and
//   are disabled with "Select an object to key." when the selection, read when asked, holds none; a refused run waits
//   in take_refusal().
//   The menu actions of timeline_context_surface, beside timeline.delete (1, 0), take ActionContext from the menu:
//   timeline.interpolation.constant, .linear, .bezier  "Constant Interpolation", "Linear Interpolation" and "Bezier
//                            Interpolation" (timeline.context 0, 0 to 2): key.set_interpolation on the keys the
//                            operator chooses for the context (the context item alone while it is not selected, else
//                            the selected keys), with its poll as their status, checked while all those keys have
//                            that interpolation.
//   timeline.insert_key      "Insert Key Here" (timeline.context 2, 0): at the frame of the right click that raised
//                            the menu, the components that the row under the pointer animates (a property row's, or
//                            every property's of an object row) are keyed through animation.key_property in one undo
//                            step, and the keys it creates are selected. Disabled with "Open the menu on an object or
//                            property row." for another row or a context other than the last request's.
//   They run in the next tick(), outside the host's dispatch, and a refused run waits in take_refusal(). Unlike the key
//   strip, which edits the one key it names, the menu's interpolation acts on the selection.
// - with ModuleContext::keys, publishes timeline.playing, timeline.loop, timeline.focus and timeline.hasSequence, at
//   once when they change and in tick().
// The transport is view state: none of it enters the document or undo. The module keeps one playhead. Its range is the
// current sequence's start, duration and rate, or frames 1 to 250 at 24 fps when the sequence has no valid range,
// followed on every change of the sequence's properties; a new current sequence pauses and keeps the playhead when its
// range holds it, else moves it to the start, and a replace pauses at the start of the new document's first sequence.
// The view always shows the playhead: every move of the playhead, by an action, a range change, a commit or tick(),
// and every attach, replace and change of the current sequence's range set the view's time to the playhead at once,
// and nothing else sets it. While the module is attached it owns the view's time: a host's own set_time() on that view
// holds only until the next followed change or action sets it to the playhead. After a replace by, or an attach to, a
// document without a sequence, the playhead and the view are at frame 1 of 24 fps, where a new sequence starts, so the
// first key lands on the frame shown; a commit without a sequence moves neither. tick() reads the clock only while
// playing and sets the view's time only when the frame changed; it does not depend on any view, so playback goes on
// while the timeline is hidden. It returns whether the host needs another frame: while playing, and for the cases the
// view's paragraph below lists.
// No edit pauses playback, as in Blender. While playing, a run of animation.set_transform or animation.set_color keys
// its own "time" and leaves the playhead playing where it is, so a caller that records during playback passes the
// view's time at each edit: a drag re-reads the shown value at that time for each move and commits there, all moves in
// the drag's one undo step. While paused, a run whose "time" is not the playhead first seeks there without snapping, so
// the frame shown is the frame keyed. The range clamps the seek: a run whose time lies outside it still keys its own
// time, while the playhead and the view stop at the range's edge. Their polls never seek, and a refused run never
// reaches the seek.
// A throwing attach registers nothing. Detach removes the types from the registry attach used, the provider from the
// view attach used, the operators, the actions, the context keys and the document listener, clears the timeline
// selection and pauses the transport.
// The current sequence starts as the document's first root of type "sequence"; the view's sequence picker and its Add
// Sequence button choose another. It is chosen again, as the first root sequence, only on a replace, when the current
// one is removed or leaves the roots, or, without one, when a change creates or moves a root sequence; a new root
// sequence, a palette run of sequence.add included, leaves it alone. Other changes cost a look at what they touched.
// A new current sequence clears the timeline selection.
// With ModuleContext::content, attach also registers the view "timeline" (ViewArea::Panel, titled "Timeline" through
// translate), a pane in the content document that holds two canvases, "timeline-ruler" above "timeline" (the rows),
// beside a column of RmlUi track headers, under a toolbar with First Frame, Previous Frame, Play or Pause, Next Frame,
// Last Frame and Loop Playback buttons, the playhead's frame, the sequence picker, Add Sequence, Add Track and Add
// Clip; without a sequence it shows "No sequence yet." and an Add Sequence button. Its buttons carry accessible names;
// a transport button whose action is disabled is disabled too, with the action's reason as its title.
// The host appends timeline_stylesheet (timeline_stylesheet.hpp) to its content document's sheet. The view applies its
// input in tick(), before the playhead advances, which the host calls before its content context's update, so a frame
// draws all that its input and the document changed and needs no other. tick() asks for another frame only while
// playing, after a menu action ran, when a right click or the Menu key raised a menu, so a host that takes requests
// before its ticks opens it, when a draft that a hide held committed, and once after a refusal was queued for
// take_refusal(), so a host shows a refused drag's release or a refused strip edit; an open, paused, unchanged timeline
// draws nothing. Its input:
// - the rows canvas: Ctrl+wheel zooms the frames about the pointer, a wheel pans the rows (Shift: the frames), within
//   the rows' height; a click on a clip or a diamond selects the clip or the diamond's keys in the timeline selection
//   alone, Shift adds them and Ctrl toggles them; a click on empty space clears it; a drag from empty space draws a
//   box and selects what it meets on release, by the same rule, and Escape cancels the box. A drag on a diamond moves
//   the selected keys, and one on a clip's body the selected clips with their keys; an item that is not wholly
//   selected is selected alone first. A drag that starts within timeline_clip_edge of a clip's edge trims that clip:
//   its start moves with its offset, so its keys keep their sequence times, or its end moves. While the drag goes on
//   the dragged items leave their layers for the layer "drag", where each move redraws them, and nothing changes in
//   the document. The time the item under the pointer moves to snaps to the playhead or a clip edge within
//   timeline_snap_distance, else to a whole frame; Alt, or a rate that is not exact, leaves it unsnapped. Every
//   dragged item moves by the same time, clamped so that a key stays inside its clip, a clip stops at the clips that
//   stay on its track and a trim keeps a frame. The release commits once, one undo step: key.move or clip.move for the
//   selection, or clip.set_range for a trim, by the delta the drag layer shows; a refused commit waits in
//   take_refusal(). Escape, a lost focus, a hidden pane, a change of the timeline selection, a replace and detach end a
//   drag without a commit; so does a change to what the timeline draws, which take_refusal() reports once as "The drag
//   was cancelled because the timeline changed." Escape also ends a press that has not moved. A drag does not pause
//   playback. The pointer within timeline_clip_edge of a clip's edge shows the horizontal resize cursor.
// - while the rows canvas has keyboard focus, which publishes timeline.focus: Space, Left, Right, Home, End, Up and
//   Down run Play/Pause, Previous Frame, Next Frame, First Frame, Last Frame, Next Key and Previous Key, and
//   Shift+Left and Shift+Right run First Frame and Last Frame too, as in Blender; Ctrl with an
//   arrow, Home or End moves item focus (without a focused item, Ctrl+End takes the last item and the others the
//   first), pans the rows just enough to show the item and outlines it in focusBorder; Enter selects the focused item
//   as a click does; Delete runs timeline.delete; Escape ends a drag or a box, else clears the timeline selection. The
//   rows canvas is the timeline's one keyboard focus target: the ruler is no Tab stop and publishes no controls.
// - a right click on the rows canvas selects the clip or the diamond's keys under the pointer alone, unless the
//   timeline selection holds all of them, and raises a TimelineMenuRequest that take_menu_request() hands out; over
//   empty space it selects nothing. The Menu key and Shift+F10 do the same for the focused item, anchored at its
//   bounds, or without one for empty space at the playhead, where Insert Key Here has no row. A replace, a hide,
//   detach, and a change that removes the item or a channel of the row the menu was raised on drop a request not yet
//   taken, and Insert Key Here with it.
// - the key strip below the rows, whose row stays while the pane has a sequence so that selecting a key moves no row:
//   a caption, then the fields of key_fields() for the timeline selection's key, the first selected key of the
//   diamond that holds the primary when the primary is a key, else of the last key chosen. The caption is
//   key_caption(), followed by "{index} of {count}" when the key's diamond stands for more keys, and names the strip
//   for accessibility as "Key: {caption}"; without a key it reads "No key selected." and the strip has no fields. The
//   strip edits the one key it names. A field commits its draft on Enter, on blur, before the strip shows another key,
//   before a hide (in the next tick) and before detach, and, for the interpolation, on a choice, through
//   commit_key_field() for the key it showed, in the next tick, unless that key is gone; a refusal waits in
//   take_refusal() and the field shows the key's value again. A draft that a blur or Enter queued commits too when a
//   hide or detach comes before that tick. Only an edit commits. Escape reverts the field's draft.
//   Values follow the document in place, and a focused field that holds an edit keeps the user's text and caret; the
//   fields are built again only when the key or the set of fields changes, and a focused field that goes, as when an
//   undo takes its key, gives keyboard focus to the rows canvas. A replace drops the drafts. The fields are
//   Tab stops, a disabled one excepted; keys typed in them never reach the rows canvas.
// - the ruler: a press or a drag seeks to the nearest frame, or to the time under the pointer with Alt or at a rate
//   that is not exact, and a press gives the rows canvas keyboard focus; its wheel acts on the rows.
// - the header column: a wheel pans the rows; a disclosure ("Collapse <label>" or "Expand <label>") collapses or
//   expands a row, the mute toggle runs track.set_mute, a track's row selects the track in the timeline selection and
//   an object's or a property's row selects the object in the object selection. Each row's label is a button named
//   by the label and a Tab stop, outlined in focusBorder under keyboard focus: Enter or Space acts as a click on the
//   row, and Delete runs timeline.delete. The arrows there do nothing; they move item focus only on the rows canvas.
// - Add Sequence, Add Track and Add Clip (on the last selected track, else the top one, from the playhead to the
//   range's end) run their operators and select the tracks, clips and keys they created; Add Sequence's sequence
//   becomes current. Refused runs wait in take_refusal().
// An item's members are mapped through the document as it is when the input applies, so input queued behind a
// deletion never selects what it deleted.
// A replace starts the view over: the rows expand, the box, the drag, the queued input and item focus go, and the
// frames fit the new current sequence. RmlUi keeps one focus element per context, so a host whose content context sits
// beside the workbench's blurs the content context's focus when keyboard input moves to the workbench; otherwise the
// rows canvas keeps reporting focus and timeline.focus stays true.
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

}
