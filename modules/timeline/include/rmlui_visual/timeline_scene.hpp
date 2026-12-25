#pragma once

#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/time_axis.hpp>
#include <rmlui_visual/timeline_model.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace rmlui_visual {

inline constexpr float timeline_track_height = 28;    // dp
inline constexpr float timeline_row_height = 20;      // dp
inline constexpr float timeline_ruler_height = 24;    // dp
inline constexpr float timeline_header_width = 180;   // dp
inline constexpr float timeline_key_size =
    static_cast<float>(design::base_length("--size-swatch") + design::base_length("--radius-indicator")); // dp
// A drag snaps to a target this close, and a press this close to a clip's edge trims it.
inline constexpr float timeline_snap_distance = 6;    // dp
inline constexpr float timeline_clip_edge = 4;        // dp

// The layers of the rows canvas and of the ruler canvas, with their orders.
inline constexpr auto timeline_rows_layer = "rows";
inline constexpr auto timeline_clips_layer = "clips";
inline constexpr auto timeline_clips_outside_layer = "clips.outside";
inline constexpr auto timeline_keys_layer = "keys";
inline constexpr auto timeline_outside_layer = "keys.outside";
inline constexpr auto timeline_playhead_layer = "playhead";
inline constexpr auto timeline_ruler_layer = "ruler";
inline constexpr int timeline_rows_order = 0, timeline_clips_order = 1, timeline_clips_outside_order = 1,
    timeline_keys_order = 2, timeline_outside_order = 3, timeline_playhead_order = 4, timeline_ruler_order = 0;

enum class TimelineRowKind { Track, Object, Property };

// Row IDs: "track/<track>", "object/<track>/<object>" and "property/<track>/<object>/<property>". In row and item IDs
// every document ID and property name is escaped, '%' as "%25" and '/' as "%2F", so distinct rows and items never share
// an ID. Map an ID back to document IDs through the rows' fields and TimelineScene::members, never by splitting it.
struct TimelineRow {
    std::string id;
    TimelineRowKind kind = TimelineRowKind::Track;
    std::string track, object, property;
    // The track's name, the object's name (its ID without one), or the property's label: "Transform" and "Color"
    // through translate, else the property's name with its first letter in upper case.
    std::string label;
    double top = 0, height = 0;   // dp
    bool expandable = false, expanded = true;
};

struct TimelineRows {
    std::vector<TimelineRow> rows;
    double height = 0;
};

// The rows of a sequence, from the top: one track row per track in reverse sibling order, so the later track, which
// wins where tracks meet, is on top as in Blender's NLA and Resolve, then under each track one object row per
// target object of its channels, then one property row per animated property of that object, both in the order their
// first channel comes in the track's clips and channels in sibling order. A channel counts when it holds a target and
// a property name in a clip with a valid range on an animation track. A row whose ID is in collapsed hides the rows
// under it and is still expandable. No rows for a sequence the document lacks. Costs the sequence's tracks, clips and
// channels.
TimelineRows timeline_rows(const Document& document, std::string_view sequence,
    const std::unordered_set<std::string>& collapsed, const Translate* translate = nullptr);

// The canvas items of the rows, in five layers. Content x is the frame of the sequence's rate (24 fps when it has no
// valid rate) through frame_at(), and content y the rows' dp. A track whose kind is not "animation" draws nothing.
// - rows: "separator/<row id>", a hairline in panel.border at the bottom of each row, across the sequence's range
//   widened by its duration on each side.
// - clips: "clip/<clip>", a RoundedRect over the clip's frames on its track row, named after the clip, in charts.blue,
//   or disabledForeground on a muted track; "label/<clip>", its name inset past the trim handles, not hit-testable.
//   The timeline keeps editor.foreground where readable on the current fill. The clips come track by track in the
//   rows' order, from the top, so the accessibility order follows the picture.
// - clips.outside: the clips, with their labels, that lie wholly outside the sequence's range widened by its duration
//   on each side, so a far clip does not spread the clips layer.
// - keys: "keys/<property row id>/<flicks>", a Marker for the keys of a property row at one sequence time in flicks,
//   named "Key at frame {frame}", in charts.yellow; "summary/<object row id>/<flicks>", a Marker for the keys of an
//   object row at one sequence time, named "Keys at frame {frame}", in charts.orange. Each name is one sentence through
//   translate with the frame, whole or with up to three decimals, filled in. Both are disabledForeground on a muted
//   track. A diamond keeps its ID while a key of its set keeps its sequence time, whatever its value.
// - keys.outside: the diamonds whose time lies outside the sequence's range widened by its duration on each side, so
//   a far key does not spread the keys layer.
// Selected clips and diamonds draw list.activeSelectionBackground with a focusBorder stroke. A key is drawn only while
// its sequence time, the clip's start plus its content time minus the clip's offset, lies within [start, start +
// duration) of its clip, so the copies a split leaves outside a half are hidden. Clips and keys the animation index
// would leave out are not drawn: an invalid range or time, a time beyond time_limit, a value that is not a finite
// double. Diamonds of hidden rows are not drawn.
// left_out holds document IDs of clips and keys: a left-out clip is drawn with neither its label nor its keys, a
// left-out key is in no diamond, and a diamond left with no keys is not drawn, so a drag can draw them; a diamond left
// with some of its keys keeps its ID. Costs the sequence's tracks, clips, channels and keys, and a sort of the
// keys, never the document.
struct TimelineScene {
    CanvasLayer rows, clips, clips_outside, keys, outside;
    // The document objects an item stands for: a clip's ID, a diamond's keys. Only drawn items are listed.
    std::unordered_map<std::string, std::vector<std::string>> members;
    // The item ID of each drawn clip's label, by the clip's item ID.
    std::unordered_map<std::string, std::string> labels;
    // The items whose members are all selected, in no set order. Costs the members of the items.
    std::vector<std::string> selected_items(const Selection& selection) const;
};
TimelineScene timeline_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
    const std::unordered_set<std::string>& left_out = {}, const Translate* translate = nullptr);

// The ruler's ticks and labels for the axis, from y 0 to timeline_ruler_height: "ruler.tick/<frame>" in
// editorRuler.foreground, full height for a major tick, and "ruler.label/<frame>" beside each major tick in
// descriptionForeground, showing the frame rounded to a whole number, while the tick stays at its exact frame. A tick's
// frame is a function of its step and its index, so a tick keeps its ID across pans. The ticks reach a label's width
// beyond each side of the axis, so a label entering the view does not pop in. Nothing is hit-testable, and an axis
// of negative width has no items.
CanvasLayer ruler_layer(const TimeAxis& axis, double frames_per_second);
// A focusBorder hairline at the frame from y 0 to the height, item "playhead", not hit-testable. Throws
// std::invalid_argument for a frame that is not finite or a height that is negative or not finite.
CanvasLayer playhead_layer(double frame, double height);

// The timeline's layers between frames. Each layer keeps its pointer while its items come out unchanged, so passing
// it to Canvas::set_layer() again changes nothing, and Builds counts the times each one was replaced:
// - update() builds the rows and the scene again and replaces a layer only when its items differ: the keys layers when
//   a diamond comes, goes or moves (a key's sequence time, a clip's range or offset, rows above it) or a mute changes
//   its color; the clips layers when a clip's range or name or a mute changes; the rows layer when rows come or go or
//   the sequence's range changes. A key's value and a target's name replace no layer, and affected_by() does not
//   count a key's value, handles or interpolation, so a recording drag's commits build no scene.
// - set_ruler() replaces the ruler when the axis or the rate differs, and set_playhead() the playhead when the frame
//   or the height differs. Neither reads the document, so a time change replaces the playhead alone.
// - A selection replaces no layer: the canvas draws selected looks from Canvas::set_selection(selected_items()).
class TimelineLayers {
public:
    struct Builds {
        std::size_t rows = 0, clips = 0, clips_outside = 0, keys = 0, outside = 0, ruler = 0, playhead = 0;
    };

private:
    TimelineRows rows_;
    TimelineScene scene_;
    CanvasLayer ruler_, playhead_;
    std::string sequence_;
    // The sequence's descendants, the channels' targets and the keys with a time and finite values as of the last
    // update().
    std::unordered_set<std::string> descendants_, targets_, placed_keys_;
    std::unordered_map<std::int64_t, std::string> single_keys_;
    TimeAxis axis_;
    double frames_per_second_ = 0, frame_ = 0, height_ = 0;
    Builds builds_;

public:
    void update(const Document& document, std::string_view sequence, const std::unordered_set<std::string>& collapsed,
        const std::unordered_set<std::string>& left_out = {}, const Translate* translate = nullptr);
    // Whether a change can alter what the last update() built: a replace, or a change that touches the sequence, an
    // object under it before or after the change, or the name of a channel's target, or that removes a target. An
    // edit of a key's value, handles or interpolation alone does not count while the key's time and values stay
    // finite or stay not, because the scene reads only the time and whether the values are finite. Costs the change.
    bool affected_by(const Document& document, const DocumentChange& change) const;
    // The only unmuted in-clip key at this sequence time, even in a collapsed row. Empty for a partial drag scene.
    std::string_view single_key_at(Time time) const;
    void set_ruler(const TimeAxis& axis, double frames_per_second);
    void set_playhead(double frame, double height);
    const TimelineRows& rows() const { return rows_; }
    const TimelineScene& scene() const { return scene_; }
    const CanvasLayer& ruler() const { return ruler_; }
    const CanvasLayer& playhead() const { return playhead_; }
    const Builds& builds() const { return builds_; }
};

}
