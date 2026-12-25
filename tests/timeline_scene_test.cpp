#include "timeline_test_harness.hpp"
#include <algorithm>
#include <limits>
#include <string>
#include <tuple>
#include <unordered_set>

namespace {

using namespace rmlui_visual;
using namespace rmlui_visual::timeline_test;

void rows_follow_tracks_objects_and_properties() {
    SceneDocument s;
    s.track("track-2", "Track 2");
    s.clip("track-1", "clip-1", frame(0), frame(120));
    s.clip("track-1", "clip-2", frame(120), frame(120));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-1", frame(12));
    s.channel("clip-2", "red", "cube-1", object_color_property, "r");
    s.key("red", "red-1", frame(6));
    const auto rows = timeline_rows(s.document, "seq", {});
    // The later track, which wins where tracks meet, is on top, as in Blender and Resolve; each track's rows stay
    // under it.
    const std::vector<std::string> ids{"track/track-2", "track/track-1", "object/track-1/cube-1",
        "property/track-1/cube-1/transform", "property/track-1/cube-1/color"};
    check(rows.rows.size() == ids.size(), "five rows");
    const std::vector<TimelineRowKind> kinds{TimelineRowKind::Track, TimelineRowKind::Track, TimelineRowKind::Object,
        TimelineRowKind::Property, TimelineRowKind::Property};
    const std::vector<std::string> labels{"Track 2", "Track 1", "Cube 1", "Transform", "Color"};
    const std::vector<double> tops{0, 28, 56, 76, 96}, heights{28, 28, 20, 20, 20};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto& row = rows.rows[i];
        check_that(row.id == ids[i], "row " + std::to_string(i) + " is " + row.id);
        check(row.kind == kinds[i] && row.label == labels[i], "a row's kind and label");
        check(row.top == tops[i] && row.height == heights[i], "a row's place");
        check(row.expanded, "rows start expanded");
    }
    check(rows.rows[1].track == "track-1" && rows.rows[2].object == "cube-1" && rows.rows[4].property == "color",
        "rows name their track, object and property");
    check(!rows.rows[0].expandable && rows.rows[1].expandable && rows.rows[2].expandable && !rows.rows[3].expandable,
        "rows with rows under them expand");
    check(rows.height == 116, "the rows' height");
    const auto collapsed = timeline_rows(s.document, "seq", {"object/track-1/cube-1"});
    check(collapsed.rows.size() == 3 && collapsed.rows[0].id == "track/track-2" &&
        collapsed.rows[2].id == "object/track-1/cube-1", "the object hides its properties");
    check(collapsed.rows[2].expandable && !collapsed.rows[2].expanded, "a collapsed row still expands");
    check(collapsed.height == rows.height - 40, "collapsing shrinks the height by the hidden rows");
    const auto track = timeline_rows(s.document, "seq", {"track/track-1"});
    check(track.rows.size() == 2 && track.rows[1].top == 28 && track.rows[1].id == "track/track-1" &&
        track.height == 56, "a collapsed track hides its rows");
    check(timeline_rows(s.document, "nothing", {}).rows.empty() && timeline_rows(s.document, "", {}).height == 0,
        "no sequence, no rows");
}

void diamonds_stand_for_keys_at_one_time() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-24", frame(24));
    s.key("y", "y-24", frame(24));
    s.key("x", "x-48", frame(48));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto scene = timeline_scene(s.document, "seq", rows);
    const auto id = "keys/property/track-1/cube-1/transform/" + at(24);
    check(layer_of(scene, id) == "keys", "the diamond is in the keys layer");
    const auto& diamond = item_in(scene, id);
    check(diamond.shape == CanvasShape::Marker && diamond.points.size() == 1, "a diamond is a marker");
    check(diamond.points[0].x == 24 && diamond.points[0].y == 58, "the diamond sits at its frame on its row");
    check(diamond.size_dp == timeline_key_size, "the diamond's size");
    check(diamond.accessible_name == "Key at frame 24", "the diamond's name");
    check(diamond.style.fill == "charts.yellow" && diamond.style.selected_fill == "list.activeSelectionBackground" &&
        diamond.style.selected_stroke == "focusBorder", "the diamond's colors");
    check(members_of(scene, id) == std::vector<std::string>{"x-24", "y-24"}, "the diamond stands for both keys");
    const auto summary = "summary/object/track-1/cube-1/" + at(24);
    check(layer_of(scene, summary) == "keys" && item_in(scene, summary).points[0].y == 38,
        "a summary on the object row");
    check(item_in(scene, summary).style.fill == "charts.orange", "the summary's color");
    check(members_of(scene, summary) == std::vector<std::string>{"x-24", "y-24"}, "the summary's keys");
    const auto later = "keys/property/track-1/cube-1/transform/" + at(48);
    check(members_of(scene, later) == std::vector<std::string>{"x-48"}, "one key alone");
    check(members_of(scene, "clip/clip-1") == std::vector<std::string>{"clip-1"}, "a clip stands for itself");
    const auto& clip = item_in(scene, "clip/clip-1");
    check(clip.shape == CanvasShape::RoundedRect && clip.accessible_name == "Clip clip-1", "the clip's item");
    check(clip.points[0].x == 0 && clip.points[1].x == 240, "the clip spans its frames");
    check(clip.style.fill == "charts.blue" && clip.style.selected_fill == "list.activeSelectionBackground" &&
        clip.style.selected_stroke == "focusBorder", "the clip's colors");
    const auto& label = item_in(scene, "label/clip-1");
    check(label.shape == CanvasShape::Text && label.text == "Clip clip-1" && !label.hit_testable, "the clip's label");
    check(label.text_inset_dp > timeline_clip_edge, "the clip name clears the trim handles");
    for (const auto& row : rows.rows)
        check(layer_of(scene, "separator/" + row.id) == "rows", "every row has a separator");
    Selection selection;
    selection.select("x-24");
    auto selected = sorted(scene.selected_items(selection));
    check(selected.empty(), "one of two keys selects no diamond");
    selection.add("y-24");
    selection.add("clip-1");
    selected = sorted(scene.selected_items(selection));
    check(selected == sorted({id, summary, "clip/clip-1"}), "both keys select the diamond and the summary");
    // A diamond keeps its ID while its set keeps its time.
    s.document.apply(Change().set("y-24", value_property, 5.0));
    const auto again = timeline_scene(s.document, "seq", rows);
    check(members_of(again, id) == std::vector<std::string>{"x-24", "y-24"}, "a value edit keeps the diamond");
}

void keys_show_only_inside_their_clip() {
    SceneDocument s;
    // As a split leaves them: both halves hold every key, and the right half continues the content time.
    s.clip("track-1", "left", frame(0), frame(48));
    s.clip("track-1", "right", frame(48), frame(48), frame(48));
    s.channel("left", "lx", "cube-1", object_transform_property, "translation.x");
    s.channel("right", "rx", "cube-1", object_transform_property, "translation.x");
    for (const auto* channel : {"lx", "rx"}) {
        s.key(channel, std::string(channel) + "-12", frame(12));
        s.key(channel, std::string(channel) + "-60", frame(60));
    }
    auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    const auto row = std::string("keys/property/track-1/cube-1/transform/");
    check(members_of(scene, row + at(12)) == std::vector<std::string>{"lx-12"}, "the left half draws its key");
    check(members_of(scene, row + at(60)) == std::vector<std::string>{"rx-60"}, "the right half draws its key");
    // A moved half draws its keys at their new sequence times, and still none outside its window.
    s.document.apply(Change().set("right", start_property, frame(100)));
    scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(members_of(scene, row + at(112)) == std::vector<std::string>{"rx-60"}, "a moved key");
    check(item_in(scene, row + at(112)).points[0].x == 112, "drawn at its sequence frame");
    check(members_of(scene, row + at(60)).empty() && members_of(scene, row + at(64)).empty(),
        "no key outside its clip");
    std::size_t diamonds = 0;
    for (const auto& item : *scene.keys) diamonds += item.id.rfind("keys/", 0) == 0;
    check(diamonds == 2, "two diamonds");
}

void muted_tracks_and_far_keys() {
    SceneDocument s;
    s.track("track-2", "Muted", true);
    // Content time equals sequence time in clip-1.
    s.clip("track-1", "clip-1", frame(-240), frame(722), frame(-240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-first", frame(-240));
    s.key("x", "x-last", frame(480));
    s.key("x", "x-past", frame(481));
    s.clip("track-2", "clip-2", frame(0), frame(240));
    s.channel("clip-2", "m", "cube-1", object_transform_property, "translation.x");
    s.key("m", "m-24", frame(24));
    const Time second{flicks_per_second};
    s.clip("track-1", "far", Time{time_limit} - second, second);
    s.channel("far", "f", "cube-2", object_transform_property, "translation.x");
    s.key("f", "f-1", second - Time{1});
    const auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(item_in(scene, "clip/clip-1").style.fill == "charts.blue", "a clip");
    check(item_in(scene, "clip/clip-2").style.fill == "disabledForeground", "a muted track's clip");
    const auto& label = item_in(scene, "label/clip-1").style;
    const auto& muted_label = item_in(scene, "label/clip-2").style;
    check(label.fill != muted_label.fill && !label.selected_fill.empty() &&
        label.selected_fill == muted_label.selected_fill, "clip name ink follows the muted and selected fills");
    const auto muted = "keys/property/track-2/cube-1/transform/" + at(24);
    check(item_in(scene, muted).style.fill == "disabledForeground", "a muted track's key");
    check(item_in(scene, "summary/object/track-2/cube-1/" + at(24)).style.fill == "disabledForeground",
        "a muted track's summary");
    check(item_in(scene, muted).style.selected_fill == "list.activeSelectionBackground", "a muted key selects");
    const auto row = std::string("keys/property/track-1/cube-1/transform/");
    check(layer_of(scene, row + at(-240)) == "keys" && layer_of(scene, row + at(480)) == "keys",
        "keys at the widened range's edges stay in the keys layer");
    check(layer_of(scene, row + at(481)) == "keys.outside", "a key past it goes outside");
    const auto far = "keys/property/track-1/cube-2/transform/" + std::to_string(time_limit - 1);
    check(layer_of(scene, far) == "keys.outside", "a far key lands in the outside layer only");
    check(layer_of(scene, "summary/object/track-1/cube-2/" + std::to_string(time_limit - 1)) == "keys.outside",
        "and its summary");
    check(item_in(scene, far).points[0].x == frame_at(Time{time_limit - 1}, FrameRate{24, 1}), "at its frame");
    check(scene.outside->size() == 4, "the outside layer holds only the far keys");
    check(layer_of(scene, "clip/far") == "clips.outside" && layer_of(scene, "label/far") == "clips.outside",
        "a far clip and its label go to the outside clips layer");
    check(layer_of(scene, "clip/clip-1") == "clips", "a clip reaching past the range stays");
    check(scene.clips_outside->size() == 2, "the outside clips layer holds only the far clip");
    for (const auto& item : *scene.rows)
        check(item.points[0].x == -240 && item.points[1].x == 480, "a separator spans the widened range only");
}

void left_out_items_are_not_drawn() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(120));
    s.clip("track-1", "clip-2", frame(120), frame(120));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.channel("clip-2", "x2", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("y", "y-24", frame(24));
    s.key("x2", "x-150", frame(30));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(24);
    const auto summary = "summary/object/track-1/cube-1/" + at(24);
    {
        const std::string left = "clip-1";
        const auto scene = timeline_scene(s.document, "seq", rows, {left});
        for (const auto& id : {std::string("clip/clip-1"), std::string("label/clip-1"), diamond, summary}) {
            check_that(layer_of(scene, id).empty(), id + " is drawn while " + left + " is left out");
            check_that(!scene.members.count(id), id + " has members while left out");
        }
        check(!layer_of(scene, "clip/clip-2").empty() && !layer_of(scene, "label/clip-2").empty(), "the other clip");
        check(members_of(scene, "keys/property/track-1/cube-1/transform/" + at(150)) ==
            std::vector<std::string>{"x-150"}, "the other clip's key");
    }
    auto scene = timeline_scene(s.document, "seq", rows, {"x-24"});
    check(members_of(scene, diamond) == std::vector<std::string>{"y-24"}, "a left-out key leaves its diamond");
    check(members_of(scene, summary) == std::vector<std::string>{"y-24"}, "and its summary");
    scene = timeline_scene(s.document, "seq", rows, {"x-24", "y-24"});
    check(layer_of(scene, diamond).empty() && !scene.members.count(diamond), "a diamond left with no keys");
    check(layer_of(scene, summary).empty(), "and its summary");
    // left_out holds document IDs only: an item ID leaves nothing out.
    scene = timeline_scene(s.document, "seq", rows, {"clip/clip-1", diamond});
    check(layer_of(scene, "clip/clip-1") == "clips" && layer_of(scene, diamond) == "keys", "item IDs are not left out");
}

void the_ruler_labels_frames_and_keeps_tick_ids() {
    TimeAxis axis;
    axis.frames_per_dp = 0.25;
    axis.width = 400;
    const auto ruler = ruler_layer(axis, 24);
    // 4 dp per frame: 5-frame ticks, majors every 10 frames.
    const auto* tick = find_item(ruler, "ruler.tick/5");
    check(tick && tick->shape == CanvasShape::Rect && tick->points[0].x == 5, "a tick at frame 5");
    check(tick->style.fill == "editorRuler.foreground" && !tick->hit_testable, "a tick's look");
    check(!find_item(ruler, "ruler.label/5"), "a minor tick has no label");
    const auto* label = find_item(ruler, "ruler.label/10");
    check(label && label->shape == CanvasShape::Text && label->text == "10", "a major tick's label");
    check(label->style.fill == "descriptionForeground" && !label->hit_testable, "a label's look");
    for (const auto& item : *ruler) check(item.points[1].y <= timeline_ruler_height, "within the ruler's height");
    // A pan keeps the IDs of the ticks still in view.
    auto panned = axis;
    panned.scroll(7);
    const auto moved = ruler_layer(panned, 24);
    for (const auto* id : {"ruler.tick/5", "ruler.tick/50", "ruler.label/10", "ruler.label/50"}) {
        const auto* before = find_item(ruler, id);
        const auto* after = find_item(moved, id);
        check_that(before && after && before->points.size() == after->points.size() &&
            std::equal(before->points.begin(), before->points.end(), after->points.begin(),
                [](CanvasPoint a, CanvasPoint b) { return a.x == b.x && a.y == b.y; }),
            std::string(id) + " moved or changed its ID");
    }
    // A label reaching into the view from a major tick left of it is drawn, so it does not pop in.
    auto left = axis;
    left.first_frame = 12;
    check(find_item(ruler_layer(left, 24), "ruler.label/10") != nullptr, "a label entering the view");
    // At 24000/1001 a seconds tick lies between frames: its label is the rounded frame, the tick stays exact.
    TimeAxis seconds;
    seconds.width = 400;
    const double ntsc = 24000.0 / 1001;
    const auto ticks = seconds.ticks(16, ntsc);
    check(ticks.size() > 5 && ticks[5].major && ticks[5].index == 5, "seconds ticks");
    const auto fractional = ruler_layer(seconds, ntsc);
    std::size_t labels = 0;
    for (const auto& item : *fractional) {
        if (item.shape != CanvasShape::Text) continue;
        ++labels;
        if (item.text != "120") continue;
        check(item.points[0].x > ticks[5].frame && item.points[0].x - ticks[5].frame < 4,
            "the label sits by its tick");
    }
    check(labels > 0, "labels at 23.976");
    bool exact = false;
    for (const auto& item : *fractional)
        exact = exact || (item.shape == CanvasShape::Rect && item.points[0].x == ticks[5].frame);
    check(exact, "the tick stays at its exact frame");
    check(ruler_layer(TimeAxis{0, 1, 0, -1}, 24)->empty(), "no ticks, no items");
}

void scene_items_use_theme_colors_and_one_text_size() {
    SceneDocument s;
    s.track("track-2", "Muted", true);
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.clip("track-2", "clip-2", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-2", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-1", frame(1));
    s.key("y", "y-1", frame(1));
    const auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    TimeAxis axis;
    axis.width = 800;
    std::vector<const CanvasItem*> items;
    for (const auto& [name, layer] : scene_layers(scene))
        for (const auto& item : **layer) items.push_back(&item);
    for (const auto& item : *ruler_layer(axis, 24)) items.push_back(&item);
    const auto playhead = playhead_layer(12, 300);
    for (const auto& item : *playhead) items.push_back(&item);
    float size = 0;
    for (const auto* item : items) {
        for (const auto& color : {item->style.fill, item->style.stroke, item->style.selected_fill,
                 item->style.selected_stroke})
            check_that(color.empty() || vscode_color_registry().contains(color), "unknown color " + color);
        if (item->shape != CanvasShape::Text) continue;
        check(size == 0 || item->size_dp == size, "one text size");
        size = item->size_dp;
    }
    check(size > 0, "the scene has text");
    check(playhead->size() == 1 && (*playhead)[0].id == "playhead", "one playhead");
    const auto& line = (*playhead)[0];
    check(line.points[0].x == 12 && line.points[0].y == 0 && line.points[1].y == 300, "the playhead's place");
    check(line.style.fill == "focusBorder" && !line.hit_testable, "the playhead's look");
}

void layers_rebuild_what_changed() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-48", frame(48));
    DocumentChange last;
    const auto token = s.document.subscribe([&](const DocumentChange& change) { last = change; });
    TimelineLayers layers;
    TimeAxis axis;
    axis.width = 400;
    layers.update(s.document, "seq", {});
    layers.set_ruler(axis, 24);
    layers.set_playhead(0, 200);
    using Builds = TimelineLayers::Builds;
    const auto same = [](const Builds& a, const Builds& b) {
        return a.rows == b.rows && a.clips == b.clips && a.clips_outside == b.clips_outside && a.keys == b.keys &&
            a.outside == b.outside && a.ruler == b.ruler && a.playhead == b.playhead;
    };
    auto expected = layers.builds();
    check(expected.rows == 1 && expected.clips == 1 && expected.clips_outside == 1 && expected.keys == 1 &&
        expected.outside == 1 &&
        expected.ruler == 1 && expected.playhead == 1, "each layer built once");
    const auto keys = layers.scene().keys;
    // A playhead move rebuilds the playhead alone, and the same frame nothing.
    layers.set_playhead(12, 200);
    ++expected.playhead;
    check(same(layers.builds(), expected), "a playhead move rebuilds only the playhead");
    check((*layers.playhead())[0].points[0].x == 12, "the playhead moved");
    layers.set_playhead(12, 200);
    check(same(layers.builds(), expected), "an unchanged playhead");
    // A selection change rebuilds nothing: selected looks come from the canvas's selection.
    Selection selection;
    selection.add_all({"x-24", "x-48", "clip-1"});
    check(layers.scene().selected_items(selection).size() == 5, "the selected items");
    selection.clear();
    check(layers.scene().selected_items(selection).empty() && same(layers.builds(), expected),
        "a selection change rebuilds no layer");
    // A stored edit of the cube touches nothing the timeline draws.
    Transform moved;
    moved.translation.x = 3;
    s.document.apply(Change().set("cube-1", object_transform_property, moved));
    check(!layers.affected_by(s.document, last), "a stored edit leaves the timeline alone");
    // A key's new time changes the keys layer only.
    s.document.apply(Change().set("x-48", time_property, frame(60)));
    check(layers.affected_by(s.document, last), "a key edit affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.keys;
    check(same(layers.builds(), expected), "a key edit rebuilds only the keys layer");
    check(layers.scene().keys != keys, "the keys layer is new");
    // A value edit draws the same items, so it affects nothing the timeline draws.
    s.document.apply(Change().set("x-48", value_property, 2.0));
    check(!layers.affected_by(s.document, last), "a value edit affects the timeline");
    layers.update(s.document, "seq", {});
    check(same(layers.builds(), expected), "an unchanged layer keeps its pointer");
    // Muting changes the clips' and the keys' colors.
    s.document.apply(Change().set("track-1", mute_property, true));
    check(layers.affected_by(s.document, last), "a mute affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.clips;
    ++expected.keys;
    check(same(layers.builds(), expected), "a mute rebuilds the clips and the keys");
    // A renamed target changes a row's label, which no layer draws.
    s.document.apply(Change().set("cube-1", object_name_property, std::string("Renamed")));
    check(layers.affected_by(s.document, last), "a rename of a target affects the rows");
    layers.update(s.document, "seq", {});
    check(same(layers.builds(), expected) && layers.rows().rows[1].label == "Renamed", "a rename relabels a row");
    // A new channel adds rows.
    s.channel("clip-1", "c2", "cube-2", object_transform_property, "translation.x");
    check(layers.affected_by(s.document, last), "a new channel affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.rows;
    check(same(layers.builds(), expected), "new rows rebuild the rows layer");
    // The ruler follows its axis only.
    layers.set_ruler(axis, 24);
    check(same(layers.builds(), expected), "an unchanged axis");
    axis.scroll(3);
    layers.set_ruler(axis, 24);
    ++expected.ruler;
    check(same(layers.builds(), expected), "a pan rebuilds only the ruler");
    s.document.unsubscribe(token);
}

// The scene reads a key's time and whether its values are finite, so an edit of a key's value, handles or
// interpolation that keeps them finite affects nothing it draws, and every other edit under the sequence does: a value
// that becomes non-finite or finite again, a time, a key created, removed or moved to another channel, and an edit of
// its channel, clip or track.
void value_edits_leave_the_scene_alone() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-48", frame(48));
    DocumentChange last;
    const auto token = s.document.subscribe([&](const DocumentChange& change) { last = change; });
    TimelineLayers layers;
    layers.update(s.document, "seq", {});
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(frame(48).flicks);
    check(find_item(layers.scene().keys, diamond) != nullptr, "the diamond at frame 48");
    const auto apply = [&](const Change& change) {
        s.document.apply(change);
        return layers.affected_by(s.document, last);
    };
    const auto refresh = [&] { layers.update(s.document, "seq", {}); };
    const double infinity = std::numeric_limits<double>::infinity();
    check(!apply(Change().set("x-48", value_property, 7.0)) &&
        !apply(Change().set("x-48", interpolation_property, std::string("bezier"))) &&
        !apply(Change().set("x-48", left_time_property, Time{-frame(4).flicks})
            .set("x-48", right_time_property, frame(4)).set("x-48", left_value_property, 1.0)
            .set("x-48", right_value_property, -1.0)) &&
        !apply(Change().unset("x-48", interpolation_property)), "a finite value edit affected the scene");
    check(apply(Change().set("x-48", value_property, std::nan(""))), "a value that became NaN did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key with a NaN value is drawn");
    check(!apply(Change().set("x-48", value_property, infinity)), "a key that stayed non-finite affected it");
    check(apply(Change().set("x-48", value_property, 3.0)), "a value that became finite again did not affect it");
    refresh();
    check(find_item(layers.scene().keys, diamond) != nullptr, "the key that became finite is not drawn");
    check(apply(Change().set("x-48", right_value_property, infinity)), "a non-finite handle value did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key with a non-finite handle value is drawn");
    check(apply(Change().unset("x-48", right_value_property)), "a finite handle value again did not affect it");
    refresh();
    check(apply(Change().unset("x-48", value_property)), "a removed value did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key without a value is drawn");
    check(apply(Change().set("x-48", value_property, 1.0)), "a value set again did not affect it");
    refresh();
    check(apply(Change().set("x-48", time_property, frame(60))), "a key's time did not affect it");
    refresh();
    check(apply(Change().set("x-48", time_property, frame(48)).set("x-48", value_property, 5.0)),
        "a time and a value together did not affect it");
    refresh();
    check(apply(Change().create_child("x", "x-96", key_type, {{time_property, frame(96)}, {value_property, 1.0}})),
        "a new key did not affect it");
    refresh();
    check(apply(Change().remove("x-96")), "a removed key did not affect it");
    refresh();
    check(apply(Change().move("x-48", "y")), "a key moved to another channel did not affect it");
    refresh();
    check(apply(Change().set("y", component_property, std::string("translation.z"))), "a channel edit");
    refresh();
    check(apply(Change().set("clip-1", start_property, frame(1))), "a clip edit did not affect it");
    refresh();
    check(apply(Change().set("track-1", mute_property, true)), "a track edit did not affect it");
    refresh();
    check(!apply(Change().set("x-24", value_property, 9.0)), "a value edit after the others affected the scene");
    s.document.unsubscribe(token);
}

void scene_ids_escape_document_ids() {
    SceneDocument s;
    Change change;
    for (const auto* object : {"b/c", "c", "x%2Fy", "x/y"})
        change.create(object, cube_object_type, {{object_transform_property, Transform{}}});
    s.document.apply(change);
    // Joined raw, track "a" with object "b/c" and track "a/b" with object "c" give one row ID, and so do the objects
    // "x%2Fy" and "x/y" once a slash is written as %2F.
    s.track("a", "A");
    s.track("a/b", "A B");
    s.clip("a", "clip/a", frame(0), frame(240));
    s.clip("a/b", "clip-ab", frame(0), frame(240));
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip/a", "ch-a", "b/c", "p", "");
    s.channel("clip-ab", "ch-ab", "c", "p", "");
    s.channel("clip-1", "ch-pct", "x%2Fy", "p", "");
    s.channel("clip-1", "ch-slash", "x/y", "p", "");
    s.key("ch-a", "key-a", frame(24));
    s.key("ch-ab", "key-ab", frame(24));
    s.key("ch-pct", "key-pct", frame(24));
    s.key("ch-slash", "key-slash", frame(24));
    const auto rows = timeline_rows(s.document, "seq", {});
    check(rows.rows.size() == 11, "eleven rows");
    std::unordered_set<std::string> row_ids;
    for (const auto& row : rows.rows) check_that(row_ids.insert(row.id).second, "duplicate row ID " + row.id);
    const auto scene = timeline_scene(s.document, "seq", rows);
    // Canvas::set_layer() refuses an item ID that any layer of the canvas already holds.
    std::unordered_set<std::string> item_ids;
    for (const auto& [name, layer] : scene_layers(scene))
        for (const auto& item : **layer) check_that(item_ids.insert(item.id).second, "duplicate item ID " + item.id);
    const std::vector<std::tuple<std::string, std::string, std::string>> expected{{"a", "b/c", "key-a"},
        {"a/b", "c", "key-ab"}, {"track-1", "x%2Fy", "key-pct"}, {"track-1", "x/y", "key-slash"}};
    for (const auto& [track, object, key] : expected) {
        std::size_t found = 0;
        for (const auto& row : rows.rows) {
            if (row.track != track || row.object != object) continue;
            const auto& prefix = row.kind == TimelineRowKind::Property ? "keys/" : "summary/";
            const auto id = prefix + row.id + "/" + at(24);
            check_that(members_of(scene, id) == std::vector<std::string>{key}, key + " is not alone on its row");
            check_that(item_in(scene, id).points[0].y == row.top + row.height / 2, key + " is not on its row");
            ++found;
        }
        check_that(found == 2, key + " has no object and property row");
    }
    check(members_of(scene, "clip/" + std::string("clip%2Fa")) == std::vector<std::string>{"clip/a"},
        "a clip ID with a slash is escaped");
}

// Each drawn clip names its label's item, its own ID escaped, so a reader never splits or guesses an ID.
void clips_name_their_labels() {
    SceneDocument s;
    s.clip("track-1", "a/b%c", frame(0), frame(10));
    s.clip("track-1", "plain", frame(20), frame(10));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto scene = timeline_scene(s.document, "seq", rows, {"plain"});
    const auto label = scene.labels.find("clip/a%2Fb%25c");
    check(label != scene.labels.end() && label->second == "label/a%2Fb%25c", "the escaped clip's label");
    check(find_item(scene.clips, label->second) && find_item(scene.clips, label->second)->shape == CanvasShape::Text,
        "the label item is not in the clips layer");
    check(scene.labels.size() == 1 && !scene.labels.count("clip/plain"), "a left-out clip names a label");
}

void scene_text_goes_through_translate() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "r", "cube-1", object_color_property, "r");
    s.channel("clip-1", "p", "cube-1", "pressure", "");
    s.key("x", "x-24", frame(24));
    std::vector<std::string> asked;
    const Translate translate = [&](std::string_view english) {
        asked.emplace_back(english);
        if (english == "Transform") return std::string("Transformation");
        if (english == "Color") return std::string("Farbe");
        if (english == "Key at frame {frame}") return std::string("Bild {frame}: Schlüssel");
        if (english == "Keys at frame {frame}") return std::string("Bild {frame}: Schlüssel (alle)");
        return "?" + std::string(english);
    };
    const auto rows = timeline_rows(s.document, "seq", {}, &translate);
    std::vector<std::string> labels;
    for (const auto& row : rows.rows) labels.push_back(row.label);
    check(labels == std::vector<std::string>{"Track 1", "Cube 1", "Transformation", "Farbe", "Pressure"},
        "property labels are translated, an unknown property's is not");
    check(std::find(asked.begin(), asked.end(), "Pressure") == asked.end() &&
        std::find(asked.begin(), asked.end(), "Track 1") == asked.end(), "names and unknown properties stay");
    const auto scene = timeline_scene(s.document, "seq", rows, {}, &translate);
    check(item_in(scene, "keys/property/track-1/cube-1/transform/" + at(24)).accessible_name ==
        "Bild 24: Schlüssel", "a diamond's name is one translated sentence");
    check(item_in(scene, "summary/object/track-1/cube-1/" + at(24)).accessible_name ==
        "Bild 24: Schlüssel (alle)", "a summary's name is one translated sentence");
    const auto plain = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(item_in(plain, "summary/object/track-1/cube-1/" + at(24)).accessible_name == "Keys at frame 24",
        "the English source");
}

std::vector<TestCase> suite_cases() {
    return {
        {"rows_follow_tracks_objects_and_properties", rows_follow_tracks_objects_and_properties},
        {"diamonds_stand_for_keys_at_one_time", diamonds_stand_for_keys_at_one_time},
        {"keys_show_only_inside_their_clip", keys_show_only_inside_their_clip},
        {"muted_tracks_and_far_keys", muted_tracks_and_far_keys},
        {"left_out_items_are_not_drawn", left_out_items_are_not_drawn},
        {"the_ruler_labels_frames_and_keeps_tick_ids", the_ruler_labels_frames_and_keeps_tick_ids},
        {"scene_items_use_theme_colors_and_one_text_size", scene_items_use_theme_colors_and_one_text_size},
        {"layers_rebuild_what_changed", layers_rebuild_what_changed},
        {"value_edits_leave_the_scene_alone", value_edits_leave_the_scene_alone},
        {"scene_ids_escape_document_ids", scene_ids_escape_document_ids},
        {"clips_name_their_labels", clips_name_their_labels},
        {"scene_text_goes_through_translate", scene_text_goes_through_translate},
    };
}

} // namespace

int main() {
    return run_cases("timeline_scene_test", suite_cases());
}
