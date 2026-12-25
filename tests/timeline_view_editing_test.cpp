#include "timeline_test_harness.hpp"
#include <algorithm>
#include <tuple>
#include <cmath>
#include <string>
#include <vector>

namespace {

using namespace rmlui_visual;
using namespace rmlui_visual::timeline_test;

void a_key_drag_is_one_step() {
    ViewFixture f;
    f.keyed();
    // A drag on an unselected diamond selects it alone first.
    f.click_item(f.diamond(0));
    const auto steps = f.undo_steps();
    f.drag_diamond(48, 60);
    check(f.undo_steps() == steps + 1 && f.shown_x(60) == 4 && f.shown_x(48) < 4, "not one step to frame 60");
    check(f.selected() == f.keys_at(f.diamond(60)) && f.rows().item_bounds(f.diamond(60)) &&
        f.rows().item_bounds(f.diamond(0)) && !f.rows().item_bounds(f.diamond(48)),
        "the drag did not select the dragged diamond alone or moved another");
    check(f.undo.undo() && f.shown_x(48) == 4, "undo");
    f.settle();
    // A drag on a selected diamond moves every selected key by the same time.
    f.click_item(f.diamond(0));
    f.click_item(f.diamond(48), Rml::Input::KM_SHIFT);
    f.drag_diamond(48, 52);
    check(f.undo_steps() == steps + 1 && f.rows().item_bounds(f.diamond(4)) && f.rows().item_bounds(f.diamond(52)) &&
        f.selected().size() == 2, "a selected diamond did not drag the selection");
}

void a_drag_previews_without_changing_the_document() {
    ViewFixture f;
    f.keyed();
    const auto revision = f.document.revision();
    const auto at = f.centre(f.diamond(48));
    const double step = 4 * f.rows().view().scale_x;
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    // The first Drag selects the diamond and takes it out of the main layers.
    f.move_to(f.rows(), {at.x + step, at.y});
    f.draw();
    check(f.selected() == f.keys_at(f.diamond(48)) && f.rows().item_bounds("drag/" + f.diamond(48)),
        "the first Drag");
    // Later Drags build only the drag layer: the key's diamond and its object's summary diamond.
    for (int i = 2; i <= 3; ++i) {
        f.move_to(f.rows(), {at.x + i * step, at.y});
        f.draw();
        const auto& stats = f.rows().stats();
        check_that(stats.items_built > 0 && stats.items_built <= 2,
            "a Drag built more than the drag layer: " + std::to_string(stats.items_built));
    }
    check(f.document.revision() == revision, "the document changed before the release");
    const auto preview = f.rows().item_bounds("drag/" + f.diamond(48));
    check(preview && !f.rows().item_bounds(f.diamond(48)), "the drag layer does not hold the diamond alone");
    check(near_px(preview->x + preview->width / 2, f.x_of(60), f.ratio()), "the preview is not at frame 60");
    f.draw();
    check(!f.requested, "a still drag asked for a frame");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.document.revision() != revision && f.rows().item_bounds(f.diamond(60)) &&
        !f.rows().item_bounds("drag/" + f.diamond(48)), "the release did not commit and restore the layers");
    // During playback a drag goes on, without pausing.
    check(f.actions.invoke(play_pause_action), "play");
    const auto from = f.centre(f.diamond(60));
    f.move_to(f.rows(), from);
    f.h->context().ProcessMouseButtonDown(0, 0);
    for (int i = 1; i <= 3; ++i) {
        f.now += 1.0 / 24 + 0.001;
        f.move_to(f.rows(), {from.x - 2 * i * f.rows().view().scale_x, from.y});
        f.draw();
        check(f.requested && f.timeline.transport().playing(), "a drag paused playback");
    }
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.timeline.transport().playing() && f.rows().item_bounds(f.diamond(54)), "a drag while playing");
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
}

void clip_moves_and_trims_snap_and_clamp() {
    ViewFixture f;
    show_two_clips(f);
    const auto& d = f.document;
    const auto bounds = [&f](const char* clip) { return *f.rows().item_bounds(std::string("clip/") + clip); };
    const auto times = [&d] {
        return std::vector<Time>{sequence_time(d, "k1"), sequence_time(d, "k2"), sequence_time(d, "k3")};
    };
    const auto undo = [&f] {
        check(f.undo.undo(), "undo");
        f.settle();
    };
    // A body drag by 20 frames stops where clip-1 meets clip-2, and carries its keys.
    f.drag_by(f.centre("clip/clip-1"), 20);
    check(stored_time(d, "clip-1", start_property) == frame(12) &&
        stored_time(d, "clip-1", duration_property) == frame(48) && f.undo_steps() == 1, "the body drag");
    check(sequence_time(d, "k1") == frame(12) && sequence_time(d, "k2") == frame(36), "the keys did not follow");
    undo();
    // A left-edge trim to frame 10 moves the start and the offset, so every key keeps its sequence time.
    const auto before = times();
    auto box = bounds("clip-1");
    f.drag_by({box.x + 2, box.y + box.height / 2}, 10);
    check(stored_time(d, "clip-1", start_property) == frame(10) &&
        stored_time(d, "clip-1", duration_property) == frame(38) &&
        stored_time(d, "clip-1", offset_property) == frame(10) && times() == before && f.undo_steps() == 1,
        "the left-edge trim");
    undo();
    // A key stays inside its clip: k2 dragged toward frame 70 stops on clip-1's last frame.
    f.drag_diamond(24, 70);
    check(sequence_time(d, "k2") == frame(47), "a key left its clip");
    undo();
    // A right edge released 4 dp past the playhead lands on it, and with Alt on the pointer's fractional frame.
    f.ruler_click(30);
    const double scale = f.rows().view().scale_x;
    for (const int modifiers : {0, int(Rml::Input::KM_ALT)}) {
        box = bounds("clip-1");
        const CanvasPoint edge{box.x + box.width - 2, box.y + box.height / 2};
        f.drag_by(edge, (f.x_of(30) + 4 - (edge.x + 2)) / scale, modifiers);
        const double end = frame_at(stored_time(d, "clip-1", duration_property), {24, 1});
        if (!modifiers) check_that(end == 30, "a right edge near the playhead did not snap: " + std::to_string(end));
        else check_that(std::abs(end - (30 + 4 / scale)) < 0.35 && end != std::round(end),
            "an Alt drag snapped: " + std::to_string(end));
        undo();
    }
    // Two adjacent selected clips move right by one frame in one step.
    show_two_clips(f, 48);
    f.ruler_click(200);
    f.click_item("clip/clip-1");
    f.click_item("clip/clip-2", Rml::Input::KM_SHIFT);
    const auto from = f.centre("clip/clip-1");
    f.drag_through({from, {from.x + 3 * scale, from.y}, {from.x + scale, from.y}});
    check(stored_time(d, "clip-1", start_property) == frame(1) &&
        stored_time(d, "clip-2", start_property) == frame(49) && f.undo_steps() == 1, "two adjacent clips");
}

void interrupted_drags_change_nothing() {
    ViewFixture f;
    f.keyed();
    for (const std::string kind : {"key", "clip"}) {
        for (const std::string interruption : {"Escape", "blur", "hide", "replace", "detach"}) {
            const auto what = kind + " drag, " + interruption + ": ";
            const auto item = kind == "key" ? f.diamond(48) : "clip/" + f.clip();
            const auto bytes = f.bytes();
            const auto steps = f.undo_steps();
            f.drag_by(f.centre(item), 12, 0, false);
            check_that(f.rows().item_bounds("drag/" + item) && !f.rows().item_bounds(item), what + "no preview");
            if (kind == "clip")
                check_that(f.rows().item_bounds("drag/label/" + f.clip()) && !f.rows().item_bounds("label/" + f.clip()),
                    what + "the label did not move to the drag layer");
            if (interruption == "Escape") {
                f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
                f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
                f.draw();
            } else if (interruption == "blur") {
                f.rows().element()->Blur();
                f.draw();
            } else if (interruption == "hide") {
                f.layout.set_collapsed(ViewArea::Panel, true);
                f.settle();
            } else if (interruption == "replace") {
                Document copy(f.document);
                f.document.replace(std::move(copy));
                f.draw();
            } else {
                f.timeline.detach(f.context);
                f.timeline.attach(f.context);
                f.draw();
            }
            f.h->context().ProcessMouseButtonUp(0, 0);
            f.settle();
            if (interruption == "hide") {
                f.layout.set_collapsed(ViewArea::Panel, false);
                f.settle();
            }
            check_that(f.bytes() == bytes && (interruption == "replace" || f.undo_steps() == steps) &&
                !f.timeline.take_refusal(), what + "the document changed");
            check_that(f.rows().item_bounds(item) && !f.rows().item_bounds("drag/" + item),
                what + "the items did not come back");
            if (interruption == "Escape")
                check_that(!f.timeline.selection().empty(), what + "Escape cleared the selection");
        }
    }
    // A drag that would move a key beyond time_limit refuses once at the release and changes nothing.
    SceneDocument s;
    s.clip("track-1", "far", Time{}, frame(240), Time{time_limit} - frame(100));
    s.channel("far", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "k", Time{time_limit} - frame(5), 1);
    f.document.replace(std::move(s.document));
    f.settle();
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(95);
    const auto bytes = f.bytes();
    f.drag_by(f.centre(diamond), 10);
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "A time must lie within about 74 days of zero." && !f.timeline.take_refusal(),
        "the drag beyond time_limit was not refused once");
    check(f.bytes() == bytes && f.undo_steps() == 0 && f.rows().item_bounds(diamond) &&
        !f.rows().item_bounds("drag/" + diamond), "a refused drag changed something");
}

// The release commits the set the drag showed: a selection that changed during the drag, by the keyboard or an
// accessibility request, ends it without a commit. Here the drag holds k1 and k2, and the change selects k3.
void a_selection_change_ends_a_drag() {
    ViewFixture f;
    show_two_clips(f);
    const auto k3 = f.diamond(70);
    for (const std::string how : {"keyboard", "accessibility"}) {
        f.click_item(f.diamond(0));
        f.click_item(f.diamond(24), Rml::Input::KM_SHIFT);
        const auto bytes = f.bytes();
        const auto steps = f.undo_steps();
        const auto from = f.centre(f.diamond(24));
        f.drag_by(from, 6, 0, false);
        check_that(f.rows().item_bounds("drag/" + f.diamond(24)) && f.rows().item_bounds(k3),
            how + ": the fixture's drag");
        if (how == "keyboard") {
            // Ctrl+End focuses the last item, k3's diamond, and Enter selects it.
            f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
            f.key_press(Rml::Input::KI_RETURN);
        } else {
            check(f.timeline.handle_accessibility({AccessibleAction::Select, "host/canvas/timeline/item/" + k3, ""}),
                "Select during the drag");
            f.draw();
        }
        check_that(f.selected() == std::vector<std::string>{"k3"}, how + ": k3 is not selected");
        f.move_to(f.rows(), {from.x + 8 * f.rows().view().scale_x, from.y});
        f.draw();
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        check_that(f.bytes() == bytes && f.undo_steps() == steps && !f.timeline.take_refusal(),
            how + ": a drag committed after the selection changed");
        check_that(f.rows().item_bounds(f.diamond(24)) && !f.rows().item_bounds("drag/" + f.diamond(24)),
            how + ": the items did not come back");
    }
}

// While playback moves the playhead, a still pointer keeps the delta it shows, and the release commits that one.
void the_release_commits_the_shown_delta() {
    ViewFixture f;
    f.keyed();
    f.ruler_click(30);
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.drag_through({from, {from.x - 6 * scale, from.y}, {f.x_of(30), from.y}}, 0, false);
    const auto preview = f.rows().item_bounds("drag/" + f.diamond(48));
    check(preview && near_px(preview->x + preview->width / 2, f.x_of(30), f.ratio()), "the key did not snap to 30");
    check(f.actions.invoke(play_pause_action), "play");
    f.now += 1.0 / 24 + 0.001;
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(31), "playback did not reach frame 31");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    check(f.rows().item_bounds(f.diamond(30)) && !f.rows().item_bounds(f.diamond(31)),
        "the release did not commit the delta it showed");
}

// Clips that overlap, as a hand-edited file may hold them: a [0, 10), b [20, 40) and c [30, 50) on track-1. Dragged
// left, c stops at a's end instead of sliding over it, and the release, where c still overlaps b, is refused once.
void overlapping_clips_stop_a_drag_and_refuse_once() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "a", frame(0), frame(10));
    s.clip("track-1", "b", frame(20), frame(20));
    s.clip("track-1", "c", frame(30), frame(20));
    f.document.replace(std::move(s.document));
    f.settle();
    const auto bytes = f.bytes();
    f.drag_by(f.centre("clip/c"), -40, 0, false);
    const auto preview = f.rows().item_bounds("drag/clip/c");
    check_that(preview && near_px(preview->x, f.x_of(10), f.ratio()),
        "the drag did not stop at a's end: " + std::to_string(preview ? preview->x : -1) + " for " +
        std::to_string(f.x_of(10)));
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "Clips on one track cannot overlap." && !f.timeline.take_refusal(),
        "the overlap was not refused once");
    check(f.bytes() == bytes && f.undo_steps() == 0 && f.rows().item_bounds("clip/c") &&
        !f.rows().item_bounds("drag/clip/c"), "a refused clip drag changed something");
}

// A refusal that the tick's input queues asks for one frame, so a host that waits for events shows it, and the frame
// after it asks for none: a refused clip drag's release and Add Clip without a track.
void a_refused_release_asks_for_a_frame() {
    {
        ViewFixture f;
        SceneDocument s;
        s.clip("track-1", "a", frame(0), frame(10));
        s.clip("track-1", "b", frame(20), frame(20));
        s.clip("track-1", "c", frame(30), frame(20));
        f.document.replace(std::move(s.document));
        f.settle();
        f.drag_by(f.centre("clip/c"), -40, 0, false);
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.draw();
        check(f.requested, "a refused release asked for no frame");
        const auto refused = f.timeline.take_refusal();
        check(refused && refused->reason == "Clips on one track cannot overlap.", "the release was not refused");
        f.draw();
        check(!f.requested, "the frame after the refusal asked for another");
    }
    ViewFixture g;
    g.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, g.frame(240)}}));
    g.settle();
    auto* add = g.button("Add Clip");
    check(add != nullptr, "no Add Clip button");
    const auto offset = add->GetAbsoluteOffset(Rml::BoxArea::Border);
    g.h->context().ProcessMouseMove(static_cast<int>(offset.x + 2), static_cast<int>(offset.y + 2), 0);
    g.h->context().ProcessMouseButtonDown(0, 0);
    g.h->context().ProcessMouseButtonUp(0, 0);
    g.draw();
    check(g.requested, "Add Clip without a track asked for no frame");
    g.draw();
    check(!g.requested && g.timeline.take_refusal() && !g.timeline.take_refusal(),
        "Add Clip without a track was not refused once, or asked for a second frame");
}

// The frame whose tick applies a change draws it, so a click, a zoom or a time step asks for no second frame; a right
// click asks for one, for a host that takes the menu request before its ticks.
// A value edit of a shown key leaves the scene as it is, while the strip, the strip's key and the diamond's accessible
// name follow the document; a value that becomes non-finite takes the diamond away and a finite one brings it back.
void a_value_edit_keeps_the_view_current() {
    ViewFixture f;
    f.keyed();
    const auto diamond = f.diamond(48);
    const auto key = f.keys_at(diamond).front();
    f.click_item(diamond);
    const auto name = [&] {
        AccessibilityFrame frame;
        f.timeline.describe_accessibility(frame, 1);
        for (const auto& control : frame.controls)
            if (control.id == "host/canvas/timeline/item/" + diamond) return control.name;
        return std::string();
    };
    const auto value = [&] {
        auto* field = f.element("timeline-key-value");
        auto* control = dynamic_cast<Rml::ElementFormControl*>(field);
        return control ? std::string(control->GetValue()) : std::string();
    };
    const auto named = name();
    check(f.selected() == std::vector<std::string>{key} && value() == "4" && !named.empty(),
        "the strip does not show the clicked key");
    for (int i = 1; i <= 3; ++i) {
        check(bool(f.operators.run(set_key_value_operator, {{"key", key}, {"value", double(10 * i)},
            {"gesture", std::int64_t(7)}})), "the value edit was refused");
        f.draw();
        check(!f.requested && value() == std::to_string(10 * i) && name() == named &&
            f.selected() == std::vector<std::string>{key} && f.rows().item_bounds(diamond).has_value(),
            "a value edit left the strip, the selection or the diamond behind");
    }
    f.document.apply(Change().set(key, value_property, std::nan("")));
    f.settle();
    check(!f.rows().item_bounds(diamond), "a key with a NaN value is still drawn");
    f.document.apply(Change().set(key, value_property, 2.0));
    f.settle();
    check(f.rows().item_bounds(diamond).has_value() && name() == named, "the key that became finite is not drawn");
}

// A change to what the timeline draws ends a drag without a commit and says so once.
void a_change_during_a_drag_cancels_it_once() {
    ViewFixture f;
    f.keyed();
    const auto first = f.keys_at(f.diamond(0)).front();
    check(bool(f.operators.run(set_key_time_operator, {{"key", first}, {"time", f.frame(2)}})), "a step to undo");
    f.settle();
    for (const std::string how : {"undo", "edit"}) {
        const auto steps = f.undo_steps();
        const auto from = f.centre(f.diamond(48));
        f.drag_by(from, 6, 0, false);
        check_that(f.rows().item_bounds("drag/" + f.diamond(48)).has_value(), how + ": no preview");
        if (how == "undo") check(f.undo.undo(), "undo during the drag");
        else check(bool(f.operators.run(set_key_time_operator, {{"key", first}, {"time", f.frame(4)}})), "an edit");
        const auto bytes = f.bytes();
        f.draw();
        f.move_to(f.rows(), {from.x + 12 * f.rows().view().scale_x, from.y});
        f.draw();
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        check_that(f.bytes() == bytes && f.undo_steps() == (how == "undo" ? steps - 1 : steps + 1),
            how + ": the drag committed after the change");
        const auto refused = f.timeline.take_refusal();
        check_that(refused && refused->reason == "The drag was cancelled because the timeline changed." &&
            !f.timeline.take_refusal(), how + ": the cancel was not reported once");
        check_that(f.rows().item_bounds(f.diamond(48)) && !f.rows().item_bounds("drag/" + f.diamond(48)),
            how + ": the items did not come back");
    }
    // A value edit changes nothing the timeline draws, so the drag goes on and commits on its release.
    const auto steps = f.undo_steps();
    const auto from = f.centre(f.diamond(48));
    f.drag_by(from, 6, 0, false);
    check(bool(f.operators.run(set_key_value_operator, {{"key", first}, {"value", 3.0}})), "a value edit");
    f.draw();
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(!f.timeline.take_refusal() && f.rows().item_bounds(f.diamond(54)) && f.undo_steps() == steps + 2,
        "a value edit during a drag cancelled it");
}

// Escape on a press that has not moved yet clears the selection and disarms the press.
void escape_disarms_an_unmoved_press() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(0));
    const auto bytes = f.bytes();
    const auto steps = f.undo_steps();
    const auto at = f.centre(f.diamond(48));
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.draw();
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
    f.draw();
    check(f.timeline.selection().empty(), "Escape did not clear the selection");
    f.move_to(f.rows(), {at.x + 12 * f.rows().view().scale_x, at.y});
    f.draw();
    check(!f.rows().item_bounds("drag/" + f.diamond(48)) && f.timeline.selection().empty(),
        "a move after Escape started a drag");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.bytes() == bytes && f.undo_steps() == steps, "the disarmed press changed the document");
    // Released where it began, the escaped press selects nothing either.
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.draw();
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.selection().empty(), "the escaped press clicked");
}

void a_key_dropped_onto_another_replaces_it_until_undo() {
    ViewFixture f;
    f.keyed();
    f.drag_diamond(48, 0);
    check(f.key_count() == 1 && f.shown_x(0) == 4 && !f.rows().item_bounds(f.diamond(48)),
        "the dropped key did not replace the key at frame 0");
    check(f.undo.undo(), "undo");
    f.settle();
    check(f.key_count() == 2 && f.shown_x(0) == 0 && f.shown_x(48) == 4 && f.rows().item_bounds(f.diamond(0)) &&
        f.rows().item_bounds(f.diamond(48)), "undo did not restore the replaced key");
}

// k2 in clip-1, [0, 48), and k3 in clip-2, [60, 100), dragged together stop at the tighter of their windows.
void keys_of_several_clips_stop_at_the_tightest_window() {
    ViewFixture f;
    show_two_clips(f);
    const auto& d = f.document;
    for (const auto& [frames, k2, k3] : {std::tuple<int, int, int>{40, 47, 93}, {-30, 14, 60}}) {
        f.click_item(f.diamond(24));
        f.click_item(f.diamond(70), Rml::Input::KM_SHIFT);
        f.drag_by(f.centre(f.diamond(24)), frames);
        check_that(sequence_time(d, "k2") == frame(k2) && sequence_time(d, "k3") == frame(k3) && f.undo_steps() == 1,
            "a drag by " + std::to_string(frames) + " did not stop at the tightest window");
        check(f.undo.undo(), "undo");
        f.settle();
    }
}

// At 11 fps nothing snaps, and a key stops on its clip's last flick.
void an_inexact_rate_drags_unsnapped() {
    ViewFixture f;
    SceneDocument s;
    const Time second{flicks_per_second};
    s.document.apply(Change().set("seq", frame_rate_numerator_property, std::int64_t(11))
        .set("seq", duration_property, second * 10));
    s.clip("track-1", "clip-1", Time{}, second * 10);
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "k", second);
    f.document.replace(std::move(s.document));
    f.settle();
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(second.flicks);
    constexpr FrameRate rate{11, 1};
    f.drag_by(f.centre(diamond), 2.5);
    const auto moved = stored_time(f.document, "k", time_property);
    // No time of an 11 fps frame is a whole number of flicks times 11 / flicks_per_second.
    check_that(std::abs(frame_at(moved, rate) - 13.5) < 0.35 && (moved.flicks * 11) % flicks_per_second != 0,
        "an 11 fps drag snapped: " + std::to_string(frame_at(moved, rate)));
    check(f.undo.undo(), "undo");
    f.settle();
    f.drag_by(f.centre(diamond), 200);
    check(stored_time(f.document, "k", time_property) == second * 10 - Time{1},
        "the key did not stop on the last flick");
}

// A Down, its Drags and its Up that reach one tick commit as a drag drawn frame by frame does.
void a_drag_in_one_batch_commits() {
    ViewFixture f;
    f.keyed();
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.move_to(f.rows(), from);
    f.h->context().ProcessMouseButtonDown(0, 0);
    for (int i = 1; i <= 3; ++i) f.move_to(f.rows(), {from.x + 4 * i * scale, from.y});
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.undo_steps() == 1 && f.rows().item_bounds(f.diamond(60)) && !f.rows().item_bounds("drag/" + f.diamond(48)),
        "a drag in one batch");
}

// Another button pressed and released during a drag changes nothing about it.
void a_second_button_leaves_a_drag_alone() {
    ViewFixture f;
    f.keyed();
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.drag_through({from, {from.x + 3 * scale, from.y}, {from.x + 6 * scale, from.y}}, 0, false);
    f.h->context().ProcessMouseButtonDown(1, 0);
    f.draw();
    f.h->context().ProcessMouseButtonUp(1, 0);
    f.draw();
    check(f.rows().item_bounds("drag/" + f.diamond(48)).has_value() && !f.timeline.take_menu_request(),
        "the second button ended the drag or raised a menu");
    f.move_to(f.rows(), {from.x + 12 * scale, from.y});
    f.draw();
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.undo_steps() == 1 && f.rows().item_bounds(f.diamond(60)) && !f.timeline.take_refusal(),
        "the drag did not commit after a second button");
}

void a_zoom_under_a_still_pointer_chooses_the_cursor_again() {
    ViewFixture f;
    f.keyed();
    const auto box = *f.rows().item_bounds("clip/" + f.clip());
    const CanvasPoint edge{box.x + 2, box.y + box.height / 2};
    f.move_to(f.rows(), edge);
    f.draw();
    check(f.cursor() == "ew-resize", "the fixture's cursor");
    const double scale = f.rows().view().scale_x;
    f.wheel(f.rows(), edge, -6, Rml::Input::KM_CTRL);
    check(f.rows().view().scale_x > 2 * scale && f.cursor().empty(), "a zoom under a still pointer kept the cursor");
}

void edges_set_the_resize_cursor() {
    ViewFixture f;
    f.keyed();
    const auto box = *f.rows().item_bounds("clip/" + f.clip());
    const double middle = box.y + box.height / 2;
    f.move_to(f.rows(), {box.x + 2, middle});
    f.draw();
    check(f.cursor() == "ew-resize", "a left edge did not set the resize cursor");
    f.move_to(f.rows(), {box.x + box.width / 2, middle});
    f.draw();
    check(f.cursor().empty(), "the body did not clear the cursor");
    f.move_to(f.rows(), {box.x + box.width - 2, middle});
    f.draw();
    check(f.cursor() == "ew-resize", "a right edge did not set the resize cursor");
    // A pan under the still pointer takes the edge away, and the cursor with it.
    f.wheel(f.rows(), {box.x + box.width - 2, middle}, 2, Rml::Input::KM_SHIFT);
    check(f.cursor().empty(), "a pan under a still pointer kept the resize cursor");
    f.move_to(f.rows(), {box.x + 2, middle});
    f.draw();
    f.h->context().ProcessMouseMove(-10, -10, 0);
    f.draw();
    check(f.cursor().empty(), "leaving the canvas kept the resize cursor");
}

void the_strip_edits_or_deletes_one_key_at_the_playhead() {
    ViewFixture f;
    f.keyed();
    const auto first = f.key_at(0), second = f.key_at(48), clip = f.clip();
    const auto height = f.rows().view_size().y;
    f.click_button("Collapse Track 1");
    f.click_button("Edit key at playhead");
    auto* value = form_control(f, "timeline-key-value");
    check(value && f.h->context().GetFocusElement() == value && f.timeline.selection().primary() == first &&
        !f.button("Delete key at playhead") && f.rows().view_size().y == height,
        "Edit did not open the collapsed key's value in place");
    value->SetValue("7");
    f.timeline.selection().replace({std::string(f.document.parent(clip)), clip});
    f.settle();
    check(f.stored_number(first, value_property) == 7, "leaving the quick edit lost its draft");
    const auto before = f.bytes();
    f.click_button("Delete key at playhead");
    check(!f.document.contains(first) && f.document.contains(second) && f.timeline.selection().contains(clip) &&
        !f.button("Edit key at playhead") && !f.button("Delete key at playhead"),
        "Delete took more than the playhead key or left its buttons behind");
    check(f.undo.undo() && f.bytes() == before, "undo did not restore the playhead key in one step");
}

void playhead_buttons_never_guess_or_retarget() {
    ViewFixture f;
    f.keyed();
    const auto queue_delete = [&] {
        auto* button = f.button("Delete key at playhead");
        check(button != nullptr, "no quick Delete for a lone key");
        button->Click();
    };
    const auto no_buttons = [&] { return !f.button("Edit key at playhead") && !f.button("Delete key at playhead"); };
    const auto sequence = f.timeline.sequence();
    f.document.apply(Change().create("other", sequence_type, {{start_property, Time{}},
        {duration_property, f.frame(240)}}));
    f.settle();
    auto* picker = form_control(f, "timeline-sequence");
    queue_delete();
    picker->SetValue("other");
    f.settle();
    check(f.timeline.sequence() == "other" && no_buttons() && f.key_count() == 2 && !f.undo.can_undo(),
        "a queued Delete acted on the old sequence");
    picker->SetValue(sequence);
    f.settle();
    queue_delete();
    f.move_to(f.ruler(), {f.x_of(48), 4});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.transport().playhead() == f.frame(48) && f.key_count() == 2 && !f.undo.can_undo(),
        "a queued Delete survived a seek to a different key");
    queue_delete();
    const auto track = std::string(f.document.parent(f.clip()));
    f.document.apply(Change().set(track, mute_property, true));
    f.settle();
    check(no_buttons() && f.key_count() == 2 && !f.undo.can_undo(), "a muted key was still a quick target");
    f.click_button("Mute Track");
    check(f.timeline.seek(Time{1}, false), "seek one flick past a key");
    f.settle();
    check(no_buttons(), "the strip rounded to a nearby key");
    check(bool(f.key("cube-1", "translation.y", Time{})), "add a second component");
    f.timeline.seek(Time{});
    f.settle();
    check(f.key_count() == 3 && no_buttons() && f.element("timeline-strip-caption")->GetInnerRML() == "No key selected.",
        "the strip guessed a key in a compound diamond");
}

void the_key_strip_shows_and_commits() {
    ViewFixture f;
    f.keyed();
    check(!f.element("timeline-key-time") && f.element("timeline-strip-caption")->GetInnerRML() == "Key at playhead" &&
        f.element("timeline-strip")->GetAttribute<Rml::String>("aria-label", "") == "Key at playhead" &&
        f.element("timeline-strip")->IsVisible(), "the strip did not identify the editable playhead key");
    // The strip keeps its row while the pane has a sequence, so selecting a key moves no row.
    const double rows_height = f.rows().view_size().y;
    f.click_item(f.diamond(48));
    auto* time = form_control(f, "timeline-key-time");
    auto* value = form_control(f, "timeline-key-value");
    auto* interpolation = form_control(f, "timeline-key-interpolation");
    check(time && value && interpolation && time->GetValue() == "48" && value->GetValue() == "4" &&
        interpolation->GetValue() == "linear" && !f.element("timeline-key-left-time"), "the strip's fields");
    check(f.rows().view_size().y == rows_height, "selecting a key resized the rows");
    check(f.shows_text("Time") && f.shows_text("Value") && f.shows_text("Interpolation"), "the fields' labels");
    const auto key = f.timeline.selection().objects().front();
    // Enter commits the time, which moves the key; the strip follows it in place.
    time->Focus();
    time->SetValue("36");
    f.settle();
    check(f.undo_steps() == 0, "typing committed");
    f.h->context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    f.settle();
    check(f.shown_x(36) == 4 && f.undo_steps() == 1 && f.selected() == std::vector<std::string>{key},
        "Enter did not commit the time");
    check(form_control(f, "timeline-key-time") == time && time->GetValue() == "36", "the strip was built again");
    // Escape reverts the draft and keeps the selection; keys typed in a field never reach the rows.
    time->SetValue("12");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(time->GetValue() == "36" && f.undo_steps() == 1 && f.selected() == std::vector<std::string>{key},
        "Escape did not revert the draft alone");
    f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.settle();
    check(!f.timeline.transport().playing() && f.document.contains(key) &&
        !f.context_keys.truthy(timeline_focus_key), "a key typed in a field reached the rows");
    // Shift with an arrow selects text in a field; it never jumps the playhead to an end.
    const auto playhead = f.timeline.transport().playhead();
    f.h->context().ProcessKeyDown(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    f.h->context().ProcessKeyDown(Rml::Input::KI_LEFT, Rml::Input::KM_SHIFT);
    f.h->context().ProcessKeyDown(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    f.settle();
    check(f.timeline.transport().playhead() == playhead && f.undo_steps() == 1,
        "Shift with an arrow typed in a field moved the playhead");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(time->GetValue() == "36", "Escape did not take back what Delete typed");
    // A blur commits the value.
    value->Focus();
    value->SetValue("6");
    f.focus_rows();
    check(f.shown_x(36) == 6 && f.undo_steps() == 2 && form_control(f, "timeline-key-value") == value,
        "a blur did not commit the value");
    // Values follow undo in place; a focused field with an edit keeps it, and the playhead moving changes nothing.
    check(f.undo.undo() && (f.settle(), value->GetValue() == "4") && form_control(f, "timeline-key-value") == value,
        "the strip did not follow undo in place");
    check(f.undo.redo(), "redo");
    f.settle();
    value->Focus();
    value->SetValue("9");
    f.settle();
    check(f.actions.invoke(play_pause_action), "play");
    for (int i = 1; i <= 3; ++i) {
        f.now += 1.0 / 24;
        f.draw();
    }
    check(f.actions.invoke(play_pause_action) && f.undo.undo(), "pause and undo");
    f.settle();
    check(value->GetValue() == "9" && f.undo_steps() == 1, "a focused edit was replaced");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(value->GetValue() == "4" && f.undo.redo(), "Escape did not show the value");
    f.settle();
    // A choice commits at once and builds the handles' fields.
    interpolation->SetValue("bezier");
    f.settle();
    auto* left = form_control(f, "timeline-key-left-time");
    check(left && left->GetValue() == "-12" && f.undo_steps() == 3 && form_control(f, "timeline-key-right-value"),
        "a choice did not commit or show the handles");
    check(left->GetAttribute<Rml::String>("aria-label", "") == "Left Handle Time",
        "the compact handle caption lost its accessible name");
    auto* strip = f.element("timeline-strip");
    const auto edge = strip->GetAbsoluteOffset(Rml::BoxArea::Border).x + strip->GetBox().GetSize(Rml::BoxArea::Border).x;
    for (const char* id : {"timeline-key-time", "timeline-key-value", "timeline-key-interpolation",
            "timeline-key-left-time", "timeline-key-left-value", "timeline-key-right-time", "timeline-key-right-value"}) {
        auto* control = f.element(id);
        const auto size = control->GetBox().GetSize(Rml::BoxArea::Border);
        check(size.x >= 2 * size.y && control->GetAbsoluteOffset(Rml::BoxArea::Border).x + size.x <= edge,
            "the Bezier strip squeezed a control or let it escape the pane");
    }
    // A clip selected shows its name instead of fields; a replace drops a draft without a commit.
    f.click_item("clip/" + f.clip());
    check(!f.element("timeline-key-time") && f.rows().view_size().y == rows_height &&
        f.element("timeline-strip-caption")->GetInnerRML() == "Track 1 · Clip 1", "the strip did not show the clip");
    f.click_item(f.diamond(36));
    value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("7");
    Document other;
    f.document.replace(std::move(other));
    f.settle();
    check(!f.element("timeline-key-value") && f.document.size() == 0 && !f.timeline.take_refusal(),
        "a replace did not drop the draft");
}

// commit_draft() commits the key strip's pending draft at once, as leaving the field would in the next tick: a focused
// field's edit, or a draft that a blur queued. It returns a refusal's sentence instead of queuing it, and nothing for a
// draft whose key is gone or when nothing is pending.
void commit_draft_commits_the_strip_now() {
    ViewFixture f;
    f.keyed();
    check(f.timeline.commit_draft().empty() && f.undo_steps() == 0, "nothing pending committed something");
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    check(value != nullptr, "the strip shows no value");
    value->Focus();
    value->SetValue("7");
    check(f.timeline.commit_draft().empty() && f.shown_x(48) == 7 && f.undo_steps() == 1,
        "a focused draft did not commit at once");
    f.settle();
    check(f.undo_steps() == 1 && value->GetValue() == "7" && !f.timeline.take_refusal(),
        "the next tick committed the draft again");
    // A draft that a blur queued commits too.
    value->Focus();
    value->SetValue("8");
    f.rows().element()->Focus();
    check(f.timeline.commit_draft().empty() && f.shown_x(48) == 8 && f.undo_steps() == 2,
        "a draft that a blur queued did not commit at once");
    f.settle();
    check(f.undo_steps() == 2, "the queued draft committed again");
    // A refused draft gives its sentence, changes nothing and queues no refusal; the field then shows the value again.
    value->Focus();
    value->SetValue("abc");
    check(f.timeline.commit_draft() == "Enter a finite number." && f.shown_x(48) == 8 && f.undo_steps() == 2 &&
        !f.timeline.take_refusal(), "a refused draft did not give its sentence alone");
    f.settle();
    check(value->GetValue() == "8" && f.undo_steps() == 2 && !f.timeline.take_refusal(),
        "the refused field did not show the key's value again");
    // A draft whose key is gone commits nothing.
    const auto key = f.timeline.selection().objects().front();
    value->Focus();
    value->SetValue("9");
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})) && !f.document.contains(key),
        "the key was not deleted");
    check(f.timeline.commit_draft().empty() && f.undo_steps() == 3 && !f.timeline.take_refusal(),
        "a draft whose key is gone committed or refused");
}

// A focused strip draft commits in the tick's own sync when the timeline selection changes without a blur, as an
// accessibility Select does through the canvas or a host through selection(). The tick that commits it shows the moved
// key at its new frame in its own layers and asks for no other frame, and the next frame still shows it.
void a_draft_committed_in_the_sync_shows_at_once() {
    for (const bool routed : {true, false}) {
        ViewFixture f;
        f.keyed();
        f.click_item(f.diamond(48));
        auto* time = form_control(f, "timeline-key-time");
        check(time != nullptr, "the strip shows no time");
        time->Focus();
        time->SetValue("36");
        f.settle();
        check(f.undo_steps() == 0 && !f.rows().item_bounds(f.diamond(36)), "typing committed");
        const auto other = f.keys_at(f.diamond(0));
        if (routed) {
            const auto request = std::string("host/canvas/") + timeline_canvas_id + "/item/" + f.diamond(0);
            check(f.timeline.handle_accessibility({AccessibleAction::Select, request, ""}), "Select was not handled");
        } else {
            f.timeline.selection().replace(other);
        }
        f.draw();
        check(f.undo_steps() == 1, "the draft did not commit when the strip showed another key");
        const auto moved = f.rows().item_bounds(f.diamond(36));
        check(moved && std::abs(moved->x + moved->width / 2 - f.x_of(36)) < 1 && !f.requested, routed ?
            "the tick that committed the draft after a routed Select did not show the moved key in its own layers" :
            "the tick that committed the draft after a host's selection change did not show the moved key in its own "
            "layers");
        f.settle();
        check(f.rows().item_bounds(f.diamond(36)).has_value() && f.shown_x(36) == 4,
            "the next frame did not show the moved key");
    }
}

// A pause from the pane's input, Space on the rows or the toolbar's Pause, stops on the frame shown when it was given,
// even when the clock passed the next frame before the tick that applies it, as Play/Pause from the palette does.
void a_pause_from_input_stops_on_the_frame_shown() {
    for (const bool key : {true, false}) {
        ViewFixture f;
        f.keyed();
        f.focus_rows();
        f.now = 0;
        f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
        f.h->context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
        f.draw();
        check(f.timeline.transport().playing(), "Space did not play");
        for (int number = 1; number <= 4; ++number) {
            f.now = (number + .5) / 24;
            f.draw();
        }
        check(f.timeline.transport().playhead() == f.frame(4), "playback did not show frame 4");
        f.now = 5.5 / 24;
        if (key) {
            f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
            f.h->context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
        } else {
            auto* pause = f.element("timeline-play");
            check(pause != nullptr, "no Pause button");
            const auto offset = pause->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = pause->GetBox().GetSize(Rml::BoxArea::Border);
            f.h->context().ProcessMouseMove(static_cast<int>(offset.x + size.x / 2),
                static_cast<int>(offset.y + size.y / 2), 0);
            f.h->context().ProcessMouseButtonDown(0, 0);
            f.h->context().ProcessMouseButtonUp(0, 0);
        }
        f.draw();
        check(!f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(4) &&
            f.view.time() == f.frame(4), key ? "Space paused after the frame shown" :
            "the toolbar's Pause paused after the frame shown");
    }
}

void a_change_asks_for_no_second_frame() {
    ViewFixture f;
    f.keyed();
    const auto clip = f.centre("clip/" + f.clip());
    f.move_to(f.rows(), clip);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.selected() == std::vector<std::string>{f.clip()} && !f.requested, "a click asked for a second frame");
    const double scale = f.rows().view().scale_x;
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, -2}, Rml::Input::KM_CTRL);
    f.draw();
    check(f.rows().view().scale_x > scale && !f.requested, "a zoom asked for a second frame");
    check(f.actions.invoke(next_frame_action), "Next Frame");
    f.draw();
    check(!f.requested, "a time step asked for a second frame");
    f.h->context().ProcessMouseButtonDown(1, 0);
    f.h->context().ProcessMouseButtonUp(1, 0);
    f.draw();
    check(f.requested, "a right click asked for no frame");
    f.draw();
    check(!f.requested && f.timeline.take_menu_request(), "the raised menu asked again, or was not raised");
}

void the_strip_names_its_key() {
    ViewFixture f;
    f.keyed();
    // The transform row's diamond at frame 48 stands for x, y and z.
    check(bool(f.key("cube-1", "translation.y", f.frame(48))) && bool(f.key("cube-1", "translation.z", f.frame(48))),
        "the y and z keys");
    f.settle();
    const auto keys = f.keys_at(f.diamond(48));
    check(keys.size() == 3, "the diamond does not hold three keys");
    const auto name = f.cube_label();
    const auto caption = [&f] {
        auto* element = f.element("timeline-strip-caption");
        return element ? element->GetInnerRML() : std::string("none");
    };
    const auto label = [&f] {
        auto* strip = f.element("timeline-strip");
        return strip ? strip->GetAttribute<Rml::String>("aria-label", "") : std::string();
    };
    f.click_item(f.diamond(48));
    check_that(caption() == name + " · Transform · Location X · 1 of 3", "the caption: " + caption());
    check_that(label() == "Key: " + name + " · Transform · Location X · 1 of 3", "the strip's name: " + label());
    // The caption follows the selection: the y key alone, then the diamond at frame 0, which holds one key.
    std::string y_key;
    for (const auto& key : keys)
        if (std::get<std::string>(*f.document.get(f.document.parent(key), component_property)) == "translation.y")
            y_key = key;
    f.timeline.selection().replace({y_key});
    f.settle();
    check_that(caption() == name + " · Transform · Location Y · 2 of 3", "the caption of y: " + caption());
    // Scroll the property row into view after the Bezier handles take a second line in this short panel.
    f.wheel(f.rows(), {f.x_of(24), f.rows().view_size().y / 2}, 1);
    f.click_item(f.diamond(0));
    check_that(caption() == name + " · Transform · Location X", "the caption of a lone key: " + caption());
    // A refused time leaves the field showing the key's time, focused or not.
    auto* time = form_control(f, "timeline-key-time");
    time->Focus();
    time->SetValue("500");
    f.h->context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    f.settle();
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "The time must lie inside the key's clip." && time->GetValue() == "0" &&
        f.undo_steps() == 2, "a time outside the clip was not refused, or the field kept it");
}

void the_strip_distinguishes_clips_on_different_tracks() {
    ViewFixture f;
    f.keyed();
    const auto first = f.clip();
    f.click_button("Add Track");
    const auto track = f.document.children(f.timeline.sequence()).back();
    f.click_button("Add Clip");
    const auto second = f.document.children(track).back();
    const auto expect = [&](const std::string& caption) {
        f.settle();
        check_that(f.element("timeline-strip-caption")->GetInnerRML() == caption &&
            f.element("timeline-strip")->GetAttribute<Rml::String>("aria-label", "") == "Clip: " + caption,
            "the strip did not identify " + caption);
    };
    expect("Track 2 · Clip 1");
    check(f.button("Edit key at playhead") && f.button("Delete key at playhead"),
        "the selected clip hid the lone playhead key's actions");
    f.timeline.selection().select(first);
    expect("Track 1 · Clip 1");
    f.timeline.selection().replace({first, track, second}, first);
    expect("Track 1 · Clip 1 · 1 of 2");
    f.timeline.selection().replace({first, track, second}, second);
    expect("Track 2 · Clip 1 · 2 of 2");
    f.document.apply(Change().set(track, object_name_property, std::string("Overlays"))
        .set(second, object_name_property, std::string("Intro")));
    expect("Overlays · Intro · 2 of 2");
    f.timeline.selection().replace({f.key_at(0), second}, second);
    f.settle();
    check(f.element("timeline-key-value") && !f.button("Delete key at playhead"),
        "a primary clip displaced the selected key's fields");
}

void the_menu_key_raises_the_menu() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string item(f.rows().focused_item());
    const auto bounds = f.rows().item_bounds(item);
    check(item.rfind("keys/", 0) == 0 && bounds, "the focused item is not a diamond");
    const auto keys = f.keys_at(item);
    // The Menu key selects the focused item by the right click's rule and anchors the menu at it.
    f.key_press(Rml::Input::KI_APPS);
    auto request = f.timeline.take_menu_request();
    check(request && request->context.item == keys.front() && f.selected() == keys &&
        near_rect(request->anchor, anchor_of(f, *bounds)), "the Menu key");
    // Shift+F10 does the same; F10 alone does nothing.
    f.timeline.selection().clear();
    f.key_press(Rml::Input::KI_F10);
    check(!f.timeline.take_menu_request() && f.timeline.selection().empty(), "F10 alone raised a menu");
    f.key_press(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
    request = f.timeline.take_menu_request();
    check(request && request->context.item == keys.front() && f.selected() == keys, "Shift+F10");
    // Without a focused item the menu is for the playhead's time on empty space, where no row is keyed.
    f.ruler_click(24);
    f.focus_rows();
    f.rows().clear_item_focus();
    f.settle();
    const auto selected = f.selected();
    f.key_press(Rml::Input::KI_APPS);
    request = f.timeline.take_menu_request();
    check(request && request->context.item.empty() && f.selected() == selected &&
        std::abs(request->anchor.x - anchor_of(f, {float(f.x_of(24)), 0, 0, 0}).x) <= 0.01f &&
        !f.actions.status(insert_key_here_action, request->context).enabled, "the Menu key without a focused item");
}

void a_menu_anchor_follows_the_framebuffer_scale() {
    Frame doubled;
    ViewFixture f;
    f.keyed();
    doubled = f.h->workbench_frame();
    doubled.framebuffer_scale = 2;
    f.context.frame = &doubled;
    f.settle();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const auto bounds = f.rows().item_bounds(f.rows().focused_item());
    f.key_press(Rml::Input::KI_APPS);
    const auto request = f.timeline.take_menu_request();
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    check(bounds && request && std::abs(request->anchor.x - (offset.x + bounds->x * f.ratio()) / 2) <= 0.01f &&
        std::abs(request->anchor.width - bounds->width * f.ratio() / 2) <= 0.01f, "the anchor at a scale of 2");
    f.context.frame = &f.h->workbench_frame();
    f.settle();
}

void a_focused_draft_commits_before_a_hide_or_detach() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    const auto type_value = [&f](const char* draft) {
        f.click_item(f.diamond(48));
        auto* value = form_control(f, "timeline-key-value");
        value->Focus();
        value->SetValue(draft);
    };
    type_value("6");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(f.stored_number(key, value_property) == 6 && f.undo_steps() == 1, "a hide dropped the draft");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    type_value("7");
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 7 && f.undo_steps() == 2, "detach dropped the draft");
    f.timeline.attach(f.context);
    f.settle();
    // A draft for a key that is gone commits nothing.
    type_value("8");
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})), "delete");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.timeline.take_refusal() && f.undo_steps() == 3, "a draft for a deleted key");
}

// A draft that a blur queued and the next tick has not committed yet survives a hide and detach, and so does one a
// hide held when detach comes before the tick: each commits once.
void queued_and_held_drafts_survive_a_hide_and_detach() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    const auto blurred = [&f](const char* draft) {
        f.click_item(f.diamond(48));
        auto* value = form_control(f, "timeline-key-value");
        value->Focus();
        value->SetValue(draft);
        f.rows().element()->Focus();
    };
    // A blur queues the draft; the hide comes in the same frame, before the tick.
    blurred("6");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(f.stored_number(key, value_property) == 6 && f.undo_steps() == 1, "a hide dropped a queued draft");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    // Detach before the tick that would commit a queued draft.
    blurred("7");
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 7 && f.undo_steps() == 2, "detach dropped a queued draft");
    f.timeline.attach(f.context);
    f.settle();
    // A hide holds a focused draft for the next tick, and detach comes first.
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("8");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.h->frame([&f] {
        f.views.present(f.h->workbench(), f.h->workbench_frame(), {});
        f.views.dispatch(f.h->workbench());
    });
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 8 && f.undo_steps() == 3, "detach dropped a held draft");
    f.timeline.attach(f.context);
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.undo_steps() == 3 && !f.timeline.take_refusal(), "a draft committed twice, or was refused");
}

// When the key whose field has focus goes, as an undo of its creation takes it, the strip's fields go and keyboard
// focus moves to the rows canvas instead of leaving the timeline.
void a_field_that_goes_gives_focus_to_the_rows() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    check(value && value->Focus(), "the value field took no focus");
    f.settle();
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})), "delete");
    f.settle();
    check(!f.element("timeline-key-value") && f.h->context().GetFocusElement() == f.rows().element() &&
        f.context_keys.truthy(timeline_focus_key), "the rows canvas did not take the focus of a field that went");
    // An undo that takes the key the strip shows does the same.
    const auto channel = std::string(f.document.parent(f.key_at(0)));
    check(bool(f.operators.run(insert_key_operator, {{"channel", channel}, {"time", f.frame(30)}, {"value", 2.0}})),
        "Insert Key");
    f.settle();
    f.click_item(f.diamond(30));
    auto* again = form_control(f, "timeline-key-value");
    check(again && again->Focus(), "the value field took no focus again");
    f.settle();
    check(f.undo.undo() && !f.key_at(30).size(), "undo of Insert Key");
    f.settle();
    check(f.h->context().GetFocusElement() == f.rows().element() && f.context_keys.truthy(timeline_focus_key),
        "an undo that took the key took the focus out of the timeline");
}

void a_draft_commits_to_the_key_it_was_typed_for() {
    ViewFixture f;
    f.keyed();
    const auto first = f.key_at(0), second = f.key_at(48);
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("6");
    // The click moves focus first, so the draft goes to the key at 48 before the strip shows the key at 0.
    f.click_item(f.diamond(0));
    check(f.stored_number(second, value_property) == 6 && f.stored_number(first, value_property) == 0 &&
        form_control(f, "timeline-key-value")->GetValue() == "0" && f.undo_steps() == 1, "the draft went elsewhere");
}

void strip_fields_are_tab_stops() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    const auto focused = [&f] {
        auto* element = f.h->context().GetFocusElement();
        return element ? element->GetId() : std::string();
    };
    form_control(f, "timeline-key-time")->Focus();
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-value", "Tab from Time: " + focused());
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-interpolation", "Tab from Value: " + focused());
    // A disabled field is no Tab stop.
    form_control(f, "timeline-key-value")->SetAttribute("disabled", "disabled");
    f.draw();
    form_control(f, "timeline-key-time")->Focus();
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-interpolation", "Tab past a disabled field: " + focused());
}

void a_menu_request_follows_document_changes() {
    ViewFixture f;
    f.keyed();
    const auto right_click = [&f](CanvasPoint point) {
        f.move_to(f.rows(), point);
        f.h->context().ProcessMouseButtonDown(1, 0);
        f.h->context().ProcessMouseButtonUp(1, 0);
        f.settle();
    };
    const auto row_y = f.centre(f.diamond(48)).y;
    // A change elsewhere keeps the request.
    right_click({f.x_of(30), row_y});
    check(bool(f.operators.run(rename_object_operator, {{"object", std::string("cube-1")},
        {"name", std::string("Renamed")}})), "rename");
    f.settle();
    check(f.timeline.take_menu_request().has_value(), "an unrelated change dropped the request");
    // Deleting the row's channel drops it, and Insert Key Here with it.
    right_click({f.x_of(30), row_y});
    const auto context = f.timeline.take_menu_request();
    right_click({f.x_of(30), row_y});
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", f.first(channel_type)}})), "delete");
    f.settle();
    check(!f.timeline.take_menu_request() && context &&
        !f.actions.status(insert_key_here_action, context->context).enabled, "a deleted channel kept the request");
    // So does deleting the item the menu was raised on.
    check(f.undo.undo(), "undo");
    f.settle();
    right_click(f.centre("clip/" + f.clip()));
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", f.clip()}})), "delete the clip");
    f.settle();
    check(!f.timeline.take_menu_request(), "a deleted item kept the request");
}

void a_right_click_raises_the_context_menu() {
    ViewFixture f;
    // The pointer alternates between the clip and the property row as the handle fields appear and disappear.
    f.layout.extent(ViewArea::Panel).resize(300, static_cast<float>(f.h->workbench_frame().height));
    f.keyed();
    const auto right_click = [&f](CanvasPoint point) {
        f.move_to(f.rows(), point);
        f.h->context().ProcessMouseButtonDown(1, 0);
        f.h->context().ProcessMouseButtonUp(1, 0);
        f.draw();
        const bool asked = f.requested;
        f.settle();
        return asked;
    };
    check(!f.timeline.take_menu_request(), "a request before a right click");
    const auto diamond = f.centre(f.diamond(48));
    const auto keys = f.keys_at(f.diamond(48));
    check(right_click(diamond), "a right click asked for no frame");
    auto request = f.timeline.take_menu_request();
    check(request && request->surface == timeline_context_surface && request->context.view == timeline_view &&
        request->context.item == keys.front() && f.selected() == keys, "a right click on an unselected diamond");
    check(!f.timeline.take_menu_request(), "a request is taken once");
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const float scale = f.h->workbench_frame().framebuffer_scale;
    check(std::abs(request->anchor.x - (offset.x + diamond.x * f.ratio()) / scale) <= 1 &&
        std::abs(request->anchor.y - (offset.y + diamond.y * f.ratio()) / scale) <= 1 &&
        request->anchor.width == 0 && request->anchor.height == 0, "the anchor is not the pointer");
    check(menu_ids(f.actions, request->context) == std::vector<std::string>{constant_interpolation_action,
        linear_interpolation_action, bezier_interpolation_action, delete_timeline_items_operator,
        insert_key_here_action}, "the menu's actions");
    // An action of the menu runs in the next tick, on the item and the selection.
    check(invoke_from_menu(f, bezier_interpolation_action, request->context), "Bezier Interpolation");
    f.settle();
    check(std::get<std::string>(*f.document.get(keys.front(), interpolation_property)) == "bezier" &&
        f.undo_steps() == 1, "Bezier Interpolation did not run once");
    // A right click on a selected item keeps the selection.
    f.click_item(f.diamond(0));
    f.click_item(f.diamond(48), Rml::Input::KM_SHIFT);
    const auto both = f.selected();
    right_click(diamond);
    request = f.timeline.take_menu_request();
    check(request && f.selected() == both && both.size() == 2, "a right click on a selected item changed it");
    // A clip is the item over it, where Insert Key Here has no row to key.
    right_click(f.centre("clip/" + f.clip()));
    request = f.timeline.take_menu_request();
    check(request && request->context.item == f.clip() && f.selected() == std::vector<std::string>{f.clip()},
        "a right click on a clip");
    const auto refusal = f.actions.status(insert_key_here_action, request->context);
    check(!refusal.enabled && refusal.disabled_reason == "Open the menu on an object or property row.",
        "Insert Key Here on a track row");
    // Over empty space of the property row at frame 30 the item is empty and the selection stays; Insert Key Here keys
    // the row's property there in one step and selects the new key.
    right_click({f.x_of(30), diamond.y});
    request = f.timeline.take_menu_request();
    check(request && request->context.item.empty() && f.selected() == std::vector<std::string>{f.clip()},
        "a right click on empty space");
    check(!f.actions.status(insert_key_here_action, {}).enabled, "Insert Key Here outside its menu");
    const auto count = f.key_count();
    const double shown = f.shown_x(30);
    check(invoke_from_menu(f, insert_key_here_action, request->context), "Insert Key Here");
    f.settle();
    // Undo removes the new key, which leaves the selection, so the selection is read first.
    check(f.key_count() == count + 1 && !f.key_at(30).empty() && f.shown_x(30) == shown &&
        f.selected() == std::vector<std::string>{f.key_at(30)} && f.undo_steps() == 2,
        "Insert Key Here did not key the row in one step");
    // A replace drops a request not taken and a run of the menu not yet applied.
    right_click(diamond);
    request = f.timeline.take_menu_request();
    right_click(diamond);
    check(request && invoke_from_menu(f, linear_interpolation_action, request->context), "Linear Interpolation");
    f.document.replace(Document());
    f.settle();
    check(!f.timeline.take_menu_request() && !f.timeline.take_refusal() && f.document.size() == 0,
        "a replace kept a request or a run");
}

std::vector<TestCase> suite_cases() {
    return {
        {"a_key_drag_is_one_step", a_key_drag_is_one_step},
        {"a_drag_previews_without_changing_the_document", a_drag_previews_without_changing_the_document},
        {"clip_moves_and_trims_snap_and_clamp", clip_moves_and_trims_snap_and_clamp},
        {"interrupted_drags_change_nothing", interrupted_drags_change_nothing},
        {"a_selection_change_ends_a_drag", a_selection_change_ends_a_drag},
        {"the_release_commits_the_shown_delta", the_release_commits_the_shown_delta},
        {"overlapping_clips_stop_a_drag_and_refuse_once", overlapping_clips_stop_a_drag_and_refuse_once},
        {"a_refused_release_asks_for_a_frame", a_refused_release_asks_for_a_frame},
        {"a_value_edit_keeps_the_view_current", a_value_edit_keeps_the_view_current},
        {"a_change_during_a_drag_cancels_it_once", a_change_during_a_drag_cancels_it_once},
        {"escape_disarms_an_unmoved_press", escape_disarms_an_unmoved_press},
        {"a_key_dropped_onto_another_replaces_it_until_undo", a_key_dropped_onto_another_replaces_it_until_undo},
        {"keys_of_several_clips_stop_at_the_tightest_window", keys_of_several_clips_stop_at_the_tightest_window},
        {"an_inexact_rate_drags_unsnapped", an_inexact_rate_drags_unsnapped},
        {"a_drag_in_one_batch_commits", a_drag_in_one_batch_commits},
        {"a_second_button_leaves_a_drag_alone", a_second_button_leaves_a_drag_alone},
        {"a_zoom_under_a_still_pointer_chooses_the_cursor_again", a_zoom_under_a_still_pointer_chooses_the_cursor_again},
        {"edges_set_the_resize_cursor", edges_set_the_resize_cursor},
        {"the_strip_edits_or_deletes_one_key_at_the_playhead", the_strip_edits_or_deletes_one_key_at_the_playhead},
        {"playhead_buttons_never_guess_or_retarget", playhead_buttons_never_guess_or_retarget},
        {"the_key_strip_shows_and_commits", the_key_strip_shows_and_commits},
        {"commit_draft_commits_the_strip_now", commit_draft_commits_the_strip_now},
        {"a_draft_committed_in_the_sync_shows_at_once", a_draft_committed_in_the_sync_shows_at_once},
        {"a_pause_from_input_stops_on_the_frame_shown", a_pause_from_input_stops_on_the_frame_shown},
        {"a_change_asks_for_no_second_frame", a_change_asks_for_no_second_frame},
        {"the_strip_names_its_key", the_strip_names_its_key},
        {"the_strip_distinguishes_clips_on_different_tracks", the_strip_distinguishes_clips_on_different_tracks},
        {"the_menu_key_raises_the_menu", the_menu_key_raises_the_menu},
        {"a_menu_anchor_follows_the_framebuffer_scale", a_menu_anchor_follows_the_framebuffer_scale},
        {"a_focused_draft_commits_before_a_hide_or_detach", a_focused_draft_commits_before_a_hide_or_detach},
        {"queued_and_held_drafts_survive_a_hide_and_detach", queued_and_held_drafts_survive_a_hide_and_detach},
        {"a_field_that_goes_gives_focus_to_the_rows", a_field_that_goes_gives_focus_to_the_rows},
        {"a_draft_commits_to_the_key_it_was_typed_for", a_draft_commits_to_the_key_it_was_typed_for},
        {"strip_fields_are_tab_stops", strip_fields_are_tab_stops},
        {"a_menu_request_follows_document_changes", a_menu_request_follows_document_changes},
        {"a_right_click_raises_the_context_menu", a_right_click_raises_the_context_menu},
    };
}

} // namespace

int main(int argc, char** argv) {
    return run_view_cases("timeline_view_editing_test", argc, argv, suite_cases());
}
