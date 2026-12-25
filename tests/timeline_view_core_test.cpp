#include "timeline_test_harness.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace rmlui_visual;
using namespace rmlui_visual::timeline_test;

void items_can_cross_the_outside_layers() {
    ViewFixture f;
    f.keyed();
    const auto clip = f.clip();
    const auto sequence = f.first(sequence_type);
    f.document.apply(Change().set(clip, start_property, f.frame(600)));
    f.settle();
    f.focus_rows();
    check(f.rows().focus_item("clip/" + clip), "focus the outside clip");
    f.timeline.selection().select(clip);
    for (const auto duration : {400, 240, 400}) {
        check(bool(f.operators.run(set_sequence_range_operator,
            {{"start", Time{}}, {"duration", f.frame(duration)}})), "change the sequence range");
        f.settle();
        const auto scene = timeline_scene(f.document, sequence, timeline_rows(f.document, sequence, {}));
        const auto expected = duration == 400 ? "clips" : "clips.outside";
        check(layer_of(scene, "clip/" + clip) == expected, "the clip crossed its layer boundary");
        check(f.rows().focused_item() == "clip/" + clip && f.timeline.selection().contains(clip),
            "crossing layers lost item focus or selection");
        check(f.rows().item_bounds("label/" + clip).has_value(), "crossing layers lost the label");
        check(f.rows().item_bounds(f.diamond(600)).has_value(), "crossing layers lost the key");
    }
    check(f.undo.undo(), "undo the range change");
    f.settle();
}

void hiding_during_input_discards_the_remaining_events() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    const auto clip = f.clip();
    f.timeline.selection().select(clip);
    int hidden = 0;
    const auto listener = f.document.subscribe([&](const DocumentChange&) {
        if (!f.document.contains(clip)) {
            ++hidden;
            f.views.unregister_view(timeline_view);
        }
    });
    f.move_to(f.rows(), {30, 10});
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, 1}, 0);
    f.draw();
    f.document.unsubscribe(listener);
    check(hidden == 1 && !f.document.contains(clip) && !f.timeline.canvas(),
        "deletion did not hide the canvas exactly once");
}

void selection_uses_live_item_members() {
    ViewFixture f;
    f.keyed();
    check(bool(f.key("cube-1", "translation.y", f.frame(48))), "key the second component");
    f.settle();
    const auto item = f.diamond(48);
    const auto keys = f.keys_at(item);
    check(keys.size() == 2, "the diamond has two keys");
    f.move_to(f.rows(), f.centre(item));
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.document.apply(Change().set(keys.back(), time_property, f.frame(49)));
    f.draw();
    check(f.selected() == std::vector<std::string>{keys.front()}, "the click selected a key that left the diamond");
    const auto clip = f.clip();
    const std::string track(f.document.parent(clip));
    f.timeline.selection().select(track);
    f.document.apply(Change().remove(clip));
    for (const auto action : {AccessibleAction::Select, AccessibleAction::AddSelection}) {
        f.timeline.handle_accessibility({action, "host/canvas/timeline/item/clip/" + clip, ""});
        check(f.selected() == std::vector<std::string>{track}, "a vanished item's request changed selection");
        check(f.rows().focused_item() != "clip/" + clip, "a vanished item received focus");
    }
}

void item_navigation_before_the_first_tick() {
    for (const bool populated : {true, false}) {
        ViewFixture f;
        if (populated) f.keyed();
        f.timeline.detach(f.context);
        f.timeline.attach(f.context);
        f.draw([&] {
            f.rows().element()->Focus();
            f.h->context().ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
            f.h->context().ProcessKeyUp(Rml::Input::KI_END, Rml::Input::KM_CTRL);
        });
        const std::string focused(f.rows().focused_item());
        if (populated) {
            check(!focused.empty(), "first-tick navigation did not focus an item");
            check(f.rows().neighbor(focused, CanvasKey::End).value_or(focused) == focused,
                "first-tick navigation did not focus the last item");
        } else {
            check(focused.empty(), "an empty document acquired item focus");
        }
    }
}

void enter_uses_focus_set_earlier_in_the_batch() {
    for (const bool prior_focus : {false, true}) {
        ViewFixture f;
        f.keyed();
        f.focus_rows();
        if (prior_focus) check(f.rows().focus_item("clip/" + f.clip()), "focus the first clip");
        for (const auto key : {Rml::Input::KI_END, Rml::Input::KI_RETURN}) {
            const int modifiers = key == Rml::Input::KI_END ? Rml::Input::KM_CTRL : 0;
            f.h->context().ProcessKeyDown(key, modifiers);
            f.h->context().ProcessKeyUp(key, modifiers);
        }
        f.draw();
        const std::string focused(f.rows().focused_item());
        const auto scene = timeline_scene(f.document, f.timeline.sequence(),
            timeline_rows(f.document, f.timeline.sequence(), {}));
        check(!focused.empty() && f.selected() == members_of(scene, focused),
            "Enter did not select the item focused earlier in the batch");
        f.timeline.selection().clear();
        check(f.timeline.handle_accessibility({AccessibleAction::Invoke,
            "host/canvas/timeline/item/clip/" + f.clip(), ""}), "invoke the clip");
        f.settle();
        check(f.selected() == std::vector<std::string>{f.clip()}, "Invoke lost its explicit target");
    }
}

void inexact_rate_trims_preserve_one_frame() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "clip-1", Time{}, Time{flicks_per_second});
    s.document.apply(Change().set("seq", frame_rate_numerator_property, std::int64_t(11)));
    f.document.replace(std::move(s.document));
    f.settle();
    for (const bool start : {true, false}) {
        const auto box = *f.rows().item_bounds("clip/clip-1");
        f.drag_by({start ? box.x + 2 : box.x + box.width - 2, box.y + box.height / 2}, start ? 20 : -20);
        check(f.stored_time("clip-1", duration_property) == Time{64145455}, "a trim kept less than one frame");
        check(f.undo.undo(), "undo the trim");
        f.settle();
    }
}

void add_clip_uses_the_remaining_flicks() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "existing", Time{1}, Time{1});
    s.document.apply(Change().set("seq", duration_property, Time{1}));
    f.document.replace(std::move(s.document));
    f.settle();
    f.click_button("Add Clip");
    const std::string created(f.timeline.selection().primary());
    check(!created.empty() && created != "existing" && f.document.parent(created) == "track-1" &&
        f.stored_time(created, start_property) == Time{} && f.stored_time(created, duration_property) == Time{1} &&
        f.count(track_type) == 1 && !f.timeline.take_refusal(), "Add Clip did not use the remaining flicks");
}

void invalid_range_uses_the_complete_default() {
    Fixture f;
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}}, {duration_property, Time{}},
        {frame_rate_numerator_property, std::int64_t(30)}, {frame_rate_denominator_property, std::int64_t(1)}})
        .create_child("seq", "track", track_type));
    const auto& range = f.timeline.transport().range();
    check(range && range->rate.numerator == 24 && range->rate.denominator == 1 && range->start == frame(1) &&
        range->duration == frame(250), "the fallback retained the stored rate");
    check(f.actions.invoke(last_frame_action) && f.timeline.transport().playhead() == frame(250),
        "the fallback's last frame");
    const auto scene = timeline_scene(f.document, "seq", timeline_rows(f.document, "seq", {}));
    check(scene.rows->size() == 1 && scene.rows->front().points[0].x == -249 &&
        scene.rows->front().points[1].x == 501, "the scene and transport disagree on the fallback rate");
}

void picker_and_headers_distinguish_delimiters_in_names() {
    bool picker_updated = false, header_updated = false;
    {
        ViewFixture f;
        f.document.apply(Change().create("a", sequence_type, {{object_name_property, std::string("A\nb\tB")}}));
        f.settle();
        f.document.apply(Change().set("a", object_name_property, std::string("A"))
            .create("b", sequence_type, {{object_name_property, std::string("B")}}));
        f.settle();
        auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
        picker_updated = picker && picker->GetNumOptions() == 2;
        picker->SetValue("b");
        f.settle();
        picker_updated = picker_updated && f.timeline.sequence() == "b";
    }
    {
        ViewFixture f;
        f.document.apply(Change().create("seq", sequence_type)
            .create_child("seq", "a\tb", track_type, {{object_name_property, std::string("C")}}));
        f.settle();
        f.document.apply(Change().remove("a\tb")
            .create_child("seq", "a", track_type, {{object_name_property, std::string("b\tC")}}));
        f.settle();
        f.click_button("Mute Track");
        const auto* mute = f.document.get("a", mute_property);
        header_updated = mute && std::get<bool>(*mute);
    }
    check(picker_updated, "delimiter-bearing names retained obsolete picker options");
    check(header_updated, "delimiter-bearing names retained an obsolete header target");
}

void extending_a_trim_previews_newly_visible_keys() {
    for (const bool start : {false, true}) {
        ViewFixture f;
        SceneDocument s;
        s.clip("track-1", "clip-1", frame(20), frame(20));
        s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
        s.key("x", "retained", frame(start ? -5 : 24));
        f.document.replace(std::move(s.document));
        f.settle();
        const auto item = f.diamond(start ? 15 : 44);
        const auto summary = "summary/object/track-1/cube-1/" + std::to_string(frame(start ? 15 : 44).flicks);
        check(!f.rows().item_bounds(item), "the retained key was already visible");
        const auto revision = f.document.revision();
        const auto clip = *f.rows().item_bounds("clip/clip-1");
        f.drag_by({start ? clip.x + 2 : clip.x + clip.width - 2, clip.y + clip.height / 2}, start ? -10 : 10,
            0, false);
        const auto preview = f.rows().item_bounds("drag/" + item);
        check(preview && f.rows().item_bounds("drag/" + summary) && f.document.revision() == revision,
            "the trim preview omitted the newly visible key or summary");
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        const auto committed = f.rows().item_bounds(item);
        check(committed && f.rows().item_bounds(summary) && near_px(preview->x, committed->x, f.ratio()),
            "the committed trim differs from its preview");
    }
}

void clip_focus_padding_stays_in_dp_after_zoom() {
    each_harness([](float ratio) {
        ViewFixture f(ratio);
        f.keyed();
        f.focus_rows();
        const auto item = "clip/" + f.clip();
        check(f.rows().focus_item(item), "focus the clip");
        f.settle();
        const auto padding_is_two = [&] {
            const auto box = f.rows().item_bounds(item), focus = f.rows().item_bounds("focus");
            return box && focus && near_px(box->x - focus->x, 2, ratio) &&
                near_px(focus->x + focus->width - box->x - box->width, 2, ratio);
        };
        check(padding_is_two(), "the initial clip focus padding");
        const double scale = f.rows().view().scale_x;
        f.wheel(f.rows(), {0, 10}, -8, Rml::Input::KM_CTRL);
        check(f.rows().view().scale_x > scale, "the rows did not receive the zoom");
        check(padding_is_two(), "zoom scaled the clip focus padding");
    });
}

void fitted_ruler_and_playhead_keep_every_column() {
    constexpr int width = 1084;
    constexpr double first = 1, scale = width / 250.0;
    auto* h = view_suite().reset(1, width, 64);
    Canvas canvas(h->body(), "hairlines");
    // The harness document shrinks to its content, so a percentage width on an empty canvas would resolve to zero.
    canvas.element()->SetProperty("position", "absolute");
    canvas.element()->SetProperty("left", "0px");
    canvas.element()->SetProperty("top", "0px");
    canvas.element()->SetProperty("width", std::to_string(width) + "px");
    canvas.element()->SetProperty("height", "64px");
    canvas.element()->SetProperty("background-color", "var(--vscode-editor-background)");
    canvas.set_view({{first, 0}, scale, 1});
    canvas.set_layer("ruler", 0, ruler_layer({first, 1 / scale, 0, width}, 24));
    // Frame 15 is a minor tick. End the playhead inside it so the same frame shows both hairlines separately.
    canvas.set_layer("playhead", 1, playhead_layer(15, 20));
    h->frame();
    const auto size = canvas.view_size();
    check_that(size.x == width && size.y == 64, "fitted canvas expected 1084x64, observed " +
        std::to_string(size.x) + "x" + std::to_string(size.y));
    const auto pixels = h->pixels();
    const auto at = [&](int x, int y) { return pixels.data() + (y * h->workbench_frame().width + x) * 4; };
    const auto rgba = [](const std::uint8_t* p) {
        return std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," +
            std::to_string(p[3]);
    };
    const auto tick = h->theme_color("editorRuler.foreground"), background = h->theme_color("editor.background");
    std::array<bool, width> ticks{};
    // The scene rounds each frame independently of its four-pixel translation for the origin at frame 1.
    const auto base = std::lround(-first * scale);
    for (int f = 5; f <= 250; f += 5) ticks[static_cast<std::size_t>(std::lround(f * scale) + base)] = true;
    for (int x = 0; x < width; ++x) {
        const auto* ruler = at(x, 22);
        const auto& expected = ticks[static_cast<std::size_t>(x)] ? tick : background;
        if (!std::equal(expected.begin(), expected.end(), ruler))
            check_that(false, "fitted ruler x=" + std::to_string(x) + " expected " + rgba(expected.data()) +
                " observed " + rgba(ruler));
        const bool playhead = !std::equal(ruler, ruler + 4, at(x, 18));
        if (playhead != (x == 61))
            check_that(false, "fitted playhead x=" + std::to_string(x) + " expected " +
                (x == 61 ? "playhead" : "ruler") + " observed " + rgba(at(x, 18)));
    }
}

void hairlines_stay_one_device_pixel_at_maximum_zoom() {
    auto* h = view_suite().reset(2);
    Canvas canvas(h->body(), "hairlines");
    canvas.element()->SetProperty("position", "absolute");
    canvas.element()->SetProperty("left", "0px");
    canvas.element()->SetProperty("top", "0px");
    canvas.element()->SetProperty("width", "400px");
    canvas.element()->SetProperty("height", "300px");
    canvas.set_view({{-100 / canvas_max_scale, 0}, canvas_max_scale, 1});
    h->frame();
    check(canvas.view_size().y >= 100, "the hairline canvas has no layout");
    std::vector<std::array<std::uint8_t, 4>> baseline;
    for (const int y : {100, 44})
        for (int x = 198; x < 204; ++x) baseline.push_back(h->pixel(x, y));
    canvas.set_layer("playhead", 1, playhead_layer(0, 100));
    h->frame();
    int columns = 0;
    for (int x = 198; x < 204; ++x) columns += h->pixel(x, 100) != baseline[static_cast<std::size_t>(x - 198)];
    check_that(columns == 1, "maximum-zoom playhead pixel columns: " + std::to_string(columns));
    canvas.remove_layer("playhead");
    TimeAxis axis;
    axis.first_frame = -100 / canvas_max_scale;
    axis.frames_per_dp = 1 / canvas_max_scale;
    axis.width = 200;
    canvas.set_layer("ruler", 0, ruler_layer(axis, 24));
    h->frame();
    columns = 0;
    for (int x = 198; x < 204; ++x)
        columns += h->pixel(x, 44) != baseline[static_cast<std::size_t>(6 + x - 198)];
    check_that(columns == 1, "maximum-zoom ruler tick pixel columns: " + std::to_string(columns));
}

void invalid_stored_rates_use_unsnapped_input() {
    ViewFixture f;
    f.keyed();
    f.document.apply(Change().set(f.timeline.sequence(), frame_rate_numerator_property, std::int64_t(0)));
    f.settle();
    f.wheel(f.rows(), {0, 10}, -6, Rml::Input::KM_CTRL);
    const auto& view = f.rows().view();
    f.click_at(f.ruler(), {(10.25 - view.origin.x) * view.scale_x, timeline_ruler_height / 2});
    check(std::abs(frame_at(f.timeline.transport().playhead(), film) - 10.25) < 0.1,
        "a ruler seek snapped at an invalid stored rate");
    const auto key = f.key_at(48);
    f.drag_by(f.centre(f.diamond(48)), 2.25);
    check(std::abs(frame_at(f.stored_time(key, time_property), film) - 50.25) < 0.1,
        "a key drag snapped at an invalid stored rate");
}

void the_view_draws_rows_and_follows_the_playhead() {
    each_harness([](float ratio) {
        ViewFixture f(ratio);
        check(f.shows_text("No sequence yet."), "the empty state");
        check(f.timeline.canvas() && f.timeline.ruler(), "the canvases are not shown with the panel");
        f.click_button("Add Sequence");
        check(!f.timeline.sequence().empty() && f.sequences() == 1 && !f.shows_text("No sequence yet."),
            "Add Sequence did not make a current sequence");
        check(f.timeline.selection().size() == 1 && f.document.type(f.timeline.selection().objects()[0]) == track_type,
            "Add Sequence did not select what it created");
        f.add_cube_keyed_at({0, 0}, {48, 4});
        f.settle();
        check(f.timeline.canvas()->item_bounds("clip/" + f.clip()).has_value(), "no clip item");
        check(f.shows_text("Track 1") && f.shows_text(f.cube_label()) && f.shows_text("Transform"), "the header rows");
        f.ruler_click(24);
        check(f.timeline.transport().playhead() == f.frame(24) && f.view.time() == f.frame(24), "a ruler click");
        check(near_px(f.timeline.canvas()->item_bounds("playhead")->x, f.x_of(24), f.ratio()), "the playhead");
        check(near_px(f.ruler().item_bounds("playhead")->x, f.x_of(24), f.ratio()), "the ruler's playhead");
        check(f.shows_text("24"), "the frame readout");
        // A drag on the ruler seeks as it goes, and Alt leaves the time unsnapped.
        f.move_to(f.ruler(), {f.x_of(10), 4});
        f.h->context().ProcessMouseButtonDown(0, 0);
        // Exercise both sides of the snap threshold on the actual device grid.
        // At 2x a short pane's scrollbar can leave just 2.096 pixels per frame.
        const auto half = (f.x_of(30) + 0.5 * f.rows().view().scale_x) * ratio;
        f.move_to(f.ruler(), {std::ceil(half) / ratio, 4});
        f.settle();
        check(f.timeline.transport().playhead() == f.frame(31), "a ruler drag failed to round up");
        f.move_to(f.ruler(), {(std::ceil(half) - 1) / ratio, 4});
        f.settle();
        check(f.timeline.transport().playhead() == f.frame(30), "a ruler drag did not seek to the frame");
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        f.click_at(f.ruler(), {f.x_of(12) + 0.5 * f.rows().view().scale_x, 4}, Rml::Input::KM_ALT);
        const auto at = frame_at(f.timeline.transport().playhead(), {24, 1});
        check(at > 12.2 && at < 12.8, "an Alt click snapped");
    });
}

void clicks_boxes_and_escape_select() {
    ViewFixture f;
    f.keyed();
    const auto first = f.keys_at(f.diamond(0)), second = f.keys_at(f.diamond(48));
    check(first.size() == 1 && second.size() == 1, "the fixture's diamonds");
    f.click_item(f.diamond(48));
    check(f.selected() == second, "a click did not select the diamond's keys alone");
    check(f.rows().item_bounds(f.diamond(48)).has_value(), "the diamond went");
    f.click_item(f.diamond(0), Rml::Input::KM_SHIFT);
    check(f.selected() == sorted({first[0], second[0]}), "Shift did not add");
    f.click_item(f.diamond(48), Rml::Input::KM_CTRL);
    check(f.selected() == first, "Ctrl did not toggle");
    f.click_item("clip/" + f.clip());
    check(f.selected() == std::vector<std::string>{f.clip()}, "a clip click");
    // An empty place of a property row: past the last key, below the track row.
    const auto row = f.centre(f.diamond(48));
    f.click_at(f.rows(), {f.x_of(100), row.y});
    check(f.timeline.selection().empty(), "a click on empty space did not clear");
    // A box from empty space over both diamonds selects their keys, and draws the marquee meanwhile.
    f.move_to(f.rows(), {f.x_of(100), row.y - 3});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.rows(), {f.x_of(0) + 1, row.y + 3});
    f.settle();
    check(f.rows().item_bounds("marquee").has_value(), "no marquee while boxing");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.selected() == sorted({first[0], second[0]}) && !f.rows().item_bounds("marquee"),
        "the box did not select both diamonds");
    f.key_press(Rml::Input::KI_ESCAPE);
    check(f.timeline.selection().empty(), "Escape did not clear the selection");
    // Escape during a box cancels it and keeps the selection.
    f.click_item(f.diamond(0));
    f.move_to(f.rows(), {f.x_of(100), row.y - 3});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.rows(), {f.x_of(40), row.y + 3});
    f.settle();
    f.key_press(Rml::Input::KI_ESCAPE);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.selected() == first && !f.rows().item_bounds("marquee"), "Escape did not cancel the box");
}

void navigation_keeps_the_ruler_in_step() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.add(12);
    for (int i = 1; i <= 12; ++i)
        check(bool(f.key("cube-" + std::to_string(i), "translation.x", f.frame(i))), "a key");
    f.settle();
    const auto before = f.rows().view();
    const CanvasPoint pointer{300, before.to_view({0, timeline_track_height + timeline_row_height / 2}).y};
    const double under = before.to_content(pointer).x;
    f.wheel(f.rows(), pointer, -2, Rml::Input::KM_CTRL);
    const auto zoomed = f.rows().view();
    check(zoomed.scale_x > before.scale_x && std::abs(zoomed.to_content(pointer).x - under) < 1e-6 &&
        zoomed.scale_y == before.scale_y && zoomed.origin.y == before.origin.y,
        "Ctrl+wheel did not zoom only x about the pointer");
    check(f.ruler().view().origin.x == zoomed.origin.x && f.ruler().view().scale_x == zoomed.scale_x,
        "the ruler is not in step with the rows");
    // The origin is in content units; the canvas height is in view dp.
    f.wheel(f.rows(), pointer, 40);
    const double rows_height = timeline_track_height + 12 * 2 * timeline_row_height;
    const double limit = rows_height - f.rows().view_size().y / zoomed.scale_y;
    check(limit > 0 && f.rows().view().origin.y == limit, "a wheel did not pan y to its clamp");
    check(f.ruler().view().origin.y == 0, "the ruler scrolled vertically");
    const auto* top = f.element("timeline-header-rows")->GetLocalProperty(Rml::PropertyId::Top);
    check(top && top->Get<float>() == -static_cast<float>(limit * zoomed.scale_y) * f.ratio(),
        "the header rows did not follow the rows");
    f.wheel(f.rows(), pointer, -80);
    check(f.rows().view().origin.y == 0, "a wheel did not clamp at the top");
    // A wheel over the ruler zooms the rows.
    f.wheel(f.ruler(), {300, 10}, 2, Rml::Input::KM_CTRL);
    check(f.rows().view().scale_x < zoomed.scale_x && f.ruler().view().scale_x == f.rows().view().scale_x &&
        f.rows().view().scale_y == before.scale_y && f.rows().view().origin.y == 0, "Ctrl+wheel over the ruler");
}

void keys_drive_the_transport_while_focused() {
    ViewFixture f;
    f.keyed();
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus before focus");
    // Keys do nothing before the canvas has focus.
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == Time{}, "a key reached the timeline without focus");
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "timeline.focus while focused");
    f.key_press(Rml::Input::KI_SPACE);
    check(f.timeline.transport().playing(), "Space did not play");
    f.key_press(Rml::Input::KI_SPACE);
    check(!f.timeline.transport().playing(), "Space did not pause");
    f.key_press(Rml::Input::KI_HOME);
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == f.frame(1), "Right did not step");
    f.key_press(Rml::Input::KI_LEFT);
    check(f.timeline.transport().playhead() == f.frame(0), "Left did not step back");
    f.key_press(Rml::Input::KI_END);
    check(f.timeline.transport().playhead() == f.frame(239), "End");
    f.key_press(Rml::Input::KI_HOME);
    check(f.timeline.transport().playhead() == f.frame(0), "Home");
    // Shift with Right or Left jumps to the last or first frame, as in Blender; Home and End stay, as in Resolve.
    f.key_press(Rml::Input::KI_RIGHT);
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    check(f.timeline.transport().playhead() == f.frame(239), "Shift+Right did not go to the last frame");
    f.key_press(Rml::Input::KI_LEFT);
    f.key_press(Rml::Input::KI_LEFT, Rml::Input::KM_SHIFT);
    check(f.timeline.transport().playhead() == f.frame(0) && f.rows().focused_item().empty(),
        "Shift+Left did not go to the first frame, or moved item focus");
    f.key_press(Rml::Input::KI_UP);
    check(f.timeline.transport().playhead() == f.frame(48), "Up did not go to the next key");
    f.key_press(Rml::Input::KI_DOWN);
    check(f.timeline.transport().playhead() == f.frame(0), "Down did not go to the previous key");
    // Ctrl with an arrow moves item focus, which the module highlights, and Enter selects the focused item.
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    const std::string focused(f.rows().focused_item());
    check(!focused.empty() && f.rows().item_bounds("focus").has_value(), "Ctrl+Right did not focus an item");
    f.key_press(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    const std::string next(f.rows().focused_item());
    check(!next.empty() && next != focused, "Ctrl+Down did not move item focus");
    check(f.timeline.transport().playhead() == f.frame(0), "Ctrl+Down moved the playhead");
    f.key_press(Rml::Input::KI_RETURN);
    const auto chosen = f.timeline.selection().objects();
    check(!chosen.empty(), "Enter did not select the focused item");
    const auto keys_before = f.key_count();
    f.key_press(Rml::Input::KI_DELETE);
    check(f.timeline.selection().empty() && !f.timeline.take_refusal() && f.key_count() < keys_before,
        "Delete did not delete the selection");
    for (const auto& id : chosen) check_that(!f.document.contains(id), "Delete left " + id);
    f.rows().element()->Blur();
    f.settle();
    check(!f.context_keys.truthy(timeline_focus_key) && !f.rows().item_bounds("focus"),
        "timeline.focus after a blur");
}

// The view of a new sequence fits its frames: frame 1 at the left edge and frame 251 at the right, with the ruler's
// ticks on the step's multiples from there.
void a_default_sequence_shows_frames_1_to_250() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.settle();
    const auto width = f.rows().view_size().x;
    check(width > 0 && f.rows().view().origin.x == 1 && std::abs(f.rows().view().scale_x - width / 250) < 1e-9 &&
        f.ruler().view().origin.x == 1, "the frames shown are not 1 to 250");
    const auto playhead = f.rows().item_bounds("playhead");
    check(playhead && std::abs(playhead->x + playhead->width / 2 - f.x_of(1)) <= 2 && f.x_of(1) == 0,
        "the playhead is not at frame 1 on the left edge");
    // The first tick the ruler shows inside the pane is the step's first multiple after frame 1.
    check(!f.ruler().item_bounds("ruler.tick/1").has_value() && (f.ruler().item_bounds("ruler.tick/5").has_value() ||
        f.ruler().item_bounds("ruler.tick/10").has_value()), "the ruler's ticks are not on the step's multiples");
}

// The later track wins where tracks meet and is drawn on top, as in Blender and Resolve: Add Track's track and the
// track Add Clip makes over a full one appear above the others, the upper track's clip drives the value, and the
// accessibility order and keyboard navigation run from the top.
void later_tracks_draw_on_top() {
    ViewFixture f;
    f.keyed();
    const auto first_track = f.first(track_type);
    const auto top_of = [&](const std::string& track) {
        for (const auto& row : timeline_rows(f.document, f.timeline.sequence(), {}).rows)
            if (row.id == "track/" + track) return row.top;
        return -1.0;
    };
    f.click_button("Add Track");
    const auto added = f.document.children(f.timeline.sequence()).back();
    check(added != first_track && top_of(added) == 0 && top_of(first_track) == timeline_track_height,
        "Add Track's track is not on top");
    // A clip on the new track that drives cube-1's x wins over the first track's keys.
    f.click_button("Add Clip");
    const auto upper_clip = f.document.children(added).back();
    f.document.apply(Change().create_child(upper_clip, "upper-x", channel_type, {{target_property, Ref{"cube-1"}},
        {channel_property_property, std::string(object_transform_property)},
        {component_property, std::string("translation.x")}}).create_child("upper-x", "upper-key", key_type,
        {{time_property, Time{}}, {value_property, 9.0}}));
    f.undo.clear();
    f.settle();
    check(f.shown_x(24) == 9, "the upper track's clip does not win");
    // Add Clip on the full upper track makes a track above it.
    f.timeline.selection().replace({added});
    f.click_button("Add Clip");
    const auto tracks = f.document.children(f.timeline.sequence());
    check(tracks.size() == 3 && top_of(tracks[2]) == 0 && top_of(added) == timeline_track_height &&
        top_of(first_track) > top_of(added), "Add Clip's new track is not above the full one");
    f.settle();
    // The clips' accessibility order and Ctrl+Home follow the picture, from the top.
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    std::vector<std::string> clips;
    for (const auto& control : frame.controls) {
        const std::string prefix = "host/canvas/timeline/item/clip/";
        if (control.id.compare(0, prefix.size(), prefix) == 0) clips.push_back(control.id.substr(prefix.size()));
    }
    // The pane shows the upper rows; whatever it publishes comes in the order of the picture.
    const std::vector<std::string> from_top{f.document.children(tracks[2]).back(), upper_clip,
        f.document.children(first_track).back()};
    check(clips.size() >= 2 && clips.size() <= 3 && std::equal(clips.begin(), clips.end(), from_top.begin()),
        "the clips are not published from the top");
    f.focus_rows();
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    check(f.rows().focused_item() == "clip/" + clips[0], "Ctrl+Home did not take the top clip");
    // With no track selected, Add Clip takes the top track; it is full, so the clip goes on a track above it.
    f.timeline.selection().clear();
    f.click_button("Add Clip");
    const auto now = f.document.children(f.timeline.sequence());
    check(now.size() == 4 && now[2] == tracks[2] && top_of(now[3]) == 0, "Add Clip did not take the top track");
}

void accessibility_changes_the_timeline_selection() {
    ViewFixture f;
    f.keyed();
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    const auto item = "host/canvas/timeline/item/" + f.diamond(48);
    const auto published = [&](const std::string& id) {
        return std::any_of(frame.controls.begin(), frame.controls.end(),
            [&](const AccessibleControl& control) { return control.id == id; });
    };
    check(published("host/canvas/timeline") && !published("host/canvas/timeline-ruler") && published(item),
        "the rows canvas publishes its controls and the ruler none");
    check(f.timeline.handle_accessibility({AccessibleAction::AddSelection, item, ""}), "AddSelection was refused");
    f.settle();
    check(f.selected() == f.keys_at(f.diamond(48)) && f.rows().focused_item() == f.diamond(48),
        "AddSelection did not add the diamond's keys");
    const auto clip = "host/canvas/timeline/item/clip/" + f.clip();
    check(f.timeline.handle_accessibility({AccessibleAction::AddSelection, clip, ""}), "AddSelection on a clip");
    check(f.timeline.selection().size() == 2, "AddSelection did not add");
    check(f.timeline.handle_accessibility({AccessibleAction::RemoveSelection, item, ""}), "RemoveSelection");
    check(f.selected() == std::vector<std::string>{f.clip()}, "RemoveSelection did not remove the keys");
    check(f.timeline.handle_accessibility({AccessibleAction::Select, item, ""}), "Select");
    check(f.selected() == f.keys_at(f.diamond(48)), "Select did not replace the selection");
    check(!f.timeline.handle_accessibility({AccessibleAction::Select, "host/canvas/other/item/x", ""}),
        "another canvas's request was taken");
    f.timeline.selection().clear();
    check(f.timeline.handle_accessibility({AccessibleAction::Invoke, item, ""}), "Invoke");
    f.settle();
    check(f.selected() == f.keys_at(f.diamond(48)), "Invoke did not activate the diamond");
}

// A request that comes after a change and before the next sync maps the item through the document as it is, so
// Select and AddSelection never select a deleted key.
void accessibility_never_selects_deleted_keys() {
    ViewFixture f;
    f.keyed();
    const auto item = "host/canvas/timeline/item/" + f.diamond(48);
    const auto gone = f.keys_at(f.diamond(48));
    check(gone.size() == 1, "the diamond's key");
    f.document.apply(Change().remove(gone.front()));
    for (const auto action : {AccessibleAction::Select, AccessibleAction::AddSelection}) {
        f.timeline.selection().clear();
        check(f.timeline.handle_accessibility({action, item, ""}), "the request was refused");
        check(!f.timeline.selection().contains(gone.front()), "a request selected a deleted key");
    }
}

void header_rows_mute_collapse_and_select_objects() {
    ViewFixture f;
    f.keyed();
    const auto track = std::string(f.document.parent(f.clip()));
    f.click_button("Mute Track");
    const auto* muted = f.document.get(track, mute_property);
    check(muted && std::get<bool>(*muted), "the mute toggle did not mute the track");
    check(f.button("Mute Track") && f.button("Mute Track")->IsClassSet("checked"),
        "the mute toggle does not show the mute");
    f.click_text(f.cube_label());
    check(f.selection.objects() == std::vector<std::string>{"cube-1"} && f.timeline.selection().empty(),
        "an object row's header did not select its object");
    f.click_text("Track 1");
    check(f.selected() == std::vector<std::string>{track}, "a track row's header did not select its track");
    const auto shown = f.rows().item_bounds(f.diamond(48)).has_value();
    f.click_button("Collapse Track 1");
    check(shown && !f.rows().item_bounds(f.diamond(48)) && !f.shows_text(f.cube_label()) && f.button("Expand Track 1"),
        "Collapse did not hide the rows below the track");
    f.click_button("Expand Track 1");
    check(f.rows().item_bounds(f.diamond(48)).has_value() && f.shows_text(f.cube_label()), "Expand");
    // The view's Add Track and Add Clip select what they create.
    f.click_button("Add Track");
    const auto tracks = f.all(track_type);
    check(tracks.size() == 2 && f.selected() == std::vector<std::string>{tracks.back()}, "Add Track");
    f.click_button("Add Clip");
    const auto clips = f.all(clip_type);
    check(clips.size() == 2 && f.document.parent(clips.back()) == tracks.back() &&
        f.selected() == std::vector<std::string>{clips.back()}, "Add Clip did not add to the selected track");
}

// A header row's label is a Tab stop named by the row: Tab reaches the second track's row, Enter selects the track as a
// click does, and Delete deletes it in one undo step. Its focus ring is focusBorder, also under high contrast, and the
// arrows that step the playhead on the rows canvas do nothing there.
void header_rows_take_the_keyboard() {
    ViewFixture f;
    f.keyed();
    f.click_button("Add Track");
    const auto tracks = f.all(track_type);
    check(tracks.size() == 2, "Add Track");
    const auto& first = tracks.front();
    f.timeline.selection().clear();
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.settle();
    auto* row = f.button("Track 1");
    check(row && row->GetAttribute<Rml::String>("aria-label", "") == "Track 1" &&
        row->GetAttribute<Rml::String>("data-command", "") == "row", "the track row has no named Tab stop");
    // Track 2, added last, is the top row, so Track 1's row is the second.
    auto* top = f.find([](Rml::Element& e) { return e.GetTagName() == "button" && e.GetParentNode() &&
        e.GetParentNode()->IsClassSet("timeline-row"); });
    check(top && top != row, "the top row's first button");
    top->Focus();
    f.settle();
    for (int tabs = 0; tabs < 8 && f.h->context().GetFocusElement() != row; ++tabs) {
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
    }
    check(f.h->context().GetFocusElement() == row, "Tab did not reach the second track's row");
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::HighContrastDark}) {
        f.h->set_theme(theme);
        f.settle();
        const auto ring = over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"));
        check(near_rgb(left_border(f, *row), ring), "a focused header row has no focus outline");
    }
    // Under the pointer, whose hover outlines a button in contrastActiveBorder, the focus ring still shows.
    const auto at = row->GetAbsoluteOffset(Rml::BoxArea::Border) + row->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.settle();
    check(row->IsPseudoClassSet("hover") && same_rgb(left_border(f, *row), f.h->theme_color("focusBorder")),
        "a hovered focused header row has no focus outline");
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.h->set_theme(BuiltinTheme::Dark2026);
    const auto playhead = f.timeline.transport().playhead();
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == playhead && f.h->context().GetFocusElement() == row,
        "an arrow on a header row moved the playhead or the focus");
    f.key_press(Rml::Input::KI_RETURN);
    check(f.selected() == std::vector<std::string>{first}, "Enter on the row did not select its track");
    const auto steps = f.undo_steps();
    f.key_press(Rml::Input::KI_DELETE);
    check(!f.document.contains(first) && f.document.contains(tracks.back()), "Delete did not delete the track");
    check(f.undo_steps() == steps + 1 && f.undo.undo() && f.document.contains(first),
        "the track did not go in one undo step");
    check_that(f.h->log.empty(), "RmlUi logged: " + (f.h->log.empty() ? std::string() : f.h->log.front()));
}

// A strip field focused without the keyboard, as by a click, shows focusBorder, as Properties' fields do, and the
// strip's select draws dropdown.border, as VS Code's dropdowns do.
void strip_fields_show_focus_and_dropdown_borders() {
    ViewFixture f;
    f.keyed();
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.click_item(f.diamond(48));
    auto* value = f.element("timeline-key-value");
    auto* interpolation = f.element("timeline-key-interpolation");
    check(value && interpolation, "the strip shows no value or interpolation");
    const auto base = f.h->theme_color("panel.background");
    // The left border's pixel: RmlUi rounds a fractional offset to the nearest pixel.
    const auto border = [&f](Rml::Element& element) {
        const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
        return f.h->pixel(static_cast<int>(std::lround(offset.x)), static_cast<int>(offset.y + size.y / 2));
    };
    check(near_rgb(border(*interpolation), over(f.h->theme_color("dropdown.border"), base)),
        "the strip's select does not draw dropdown.border");
    // RmlUi marks a focused text field focus-visible however it took focus, a select only from the keyboard.
    for (auto* field : {value, interpolation}) {
        check(field->Focus(), "a strip field took no focus");
        f.settle();
        check(f.h->context().GetFocusElement() == field &&
            (field == value || !field->IsPseudoClassSet("focus-visible")) &&
            near_rgb(border(*field), over(f.h->theme_color("focusBorder"), base)),
            "a strip field focused without the keyboard has no focus border");
    }
    check_that(f.h->log.empty(), "RmlUi logged: " + (f.h->log.empty() ? std::string() : f.h->log.front()));
}

void the_picker_chooses_the_sequence() {
    ViewFixture f;
    f.document.apply(Change().create("seq-a", sequence_type, {{object_name_property, std::string("A")}})
        .create("seq-b", sequence_type, {{object_name_property, std::string("B")}}));
    f.settle();
    check(f.timeline.sequence() == "seq-a", "the first root sequence is not current");
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker && picker->GetNumOptions() == 2 && picker->GetValue() == "seq-a", "the picker's options");
    picker->SetValue("seq-b");
    f.settle();
    check(f.timeline.sequence() == "seq-b", "the picker did not choose the second sequence");
    // A new root sequence, by an operator or a change, leaves the choice alone.
    check(bool(f.operators.run(add_sequence_operator)) && f.timeline.sequence() == "seq-b",
        "a new root sequence took the chosen one's place");
    f.settle();
    check(picker->GetNumOptions() == 3 && picker->GetValue() == "seq-b", "the picker did not list the new sequence");
    f.document.apply(Change().remove("seq-b"));
    f.settle();
    check(f.timeline.sequence() == "seq-a" && picker->GetValue() == "seq-a" && picker->GetNumOptions() == 2,
        "deleting the chosen sequence did not fall back to the first");
    // The toolbar's Add Sequence makes its sequence current and selects its track.
    f.click_button("Add Sequence");
    const auto added = f.timeline.sequence();
    check(added != "seq-a" && f.document.parent(added).empty() && picker->GetValue() == added &&
        f.timeline.selection().size() == 1 && f.document.parent(f.timeline.selection().objects()[0]) == added,
        "Add Sequence did not make its sequence current");
}

void replace_resets_the_timeline() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    f.click_button("Collapse Track 1");
    check(!f.timeline.selection().empty() && f.button("Expand Track 1"), "the fixture's state");
    f.focus_rows();
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    check(f.actions.invoke(play_pause_action) && f.timeline.transport().playing(), "play");
    // A press on the clip that the replace interrupts.
    f.move_to(f.rows(), f.centre("clip/" + f.clip()));
    f.h->context().ProcessMouseButtonDown(0, 0);
    const auto old_clip = f.clip();
    // The new document reuses the old track's ID, so a collapse kept by mistake would show.
    const std::string track(f.document.parent(old_clip));
    Document other;
    other.apply(Change().create("cube-9", cube_object_type, {{object_transform_property, Transform{}}})
        .create("other-1", sequence_type, {{start_property, f.frame(10)}, {duration_property, f.frame(100)},
            {frame_rate_numerator_property, std::int64_t(24)}, {frame_rate_denominator_property, std::int64_t(1)}})
        .create("other-2", sequence_type)
        .create_child("other-1", track, track_type, {{object_name_property, std::string("Track 9")},
            {kind_property, std::string(animation_track_kind)}})
        .create_child(track, "clip-9", clip_type, {{start_property, f.frame(10)},
            {duration_property, f.frame(50)}})
        .create_child("clip-9", "channel-9", channel_type, {{target_property, Ref{"cube-9"}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}})
        .create_child("channel-9", "key-9", key_type, {{time_property, f.frame(5)}, {value_property, 1.0}}));
    f.document.replace(std::move(other));
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.sequence() == "other-1" && f.timeline.transport().playhead() == f.frame(10) &&
        !f.timeline.transport().playing() && f.view.time() == f.frame(10), "the new document's start");
    check(f.timeline.selection().empty() && !f.timeline.take_refusal(), "the timeline selection");
    check(!f.button("Expand Track 9") && f.shows_text("cube-9"), "the rows are not expanded");
    check(!f.rows().item_bounds("clip/" + old_clip) && f.rows().item_bounds("clip/clip-9") &&
        f.rows().focused_item().empty() && !f.rows().item_bounds("focus"), "an item of the old document");
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker->GetNumOptions() == 2 && picker->GetValue() == "other-1", "the picker after a replace");
}

void the_view_idles_and_follows_layout_and_theme() {
    ViewFixture f;
    f.keyed();
    f.draw();
    check(!f.requested && f.rows().stats().tiles_built == 0 && f.rows().stats().items_built == 0 &&
        f.ruler().stats().tiles_built == 0,
        "an unchanged, paused timeline asked for a frame or built tiles");
    check(f.actions.invoke(play_pause_action), "play");
    for (int i = 1; i <= 3; ++i) {
        f.now = i / 24.0 + 0.01;
        f.draw();
        check(f.requested, "a playing timeline did not ask for the next frame");
    }
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    // The pane follows the theme: its background is the theme's panel background.
    const auto toolbar = f.element("timeline-toolbar");
    const auto at = toolbar->GetAbsoluteOffset(Rml::BoxArea::Border) +
        Rml::Vector2f{toolbar->GetBox().GetSize(Rml::BoxArea::Border).x - 4, 4};
    for (const auto theme : {BuiltinTheme::Light2026, BuiltinTheme::Dark2026}) {
        f.h->set_theme(theme);
        f.settle();
        const auto pixel = f.h->pixel(static_cast<int>(at.x), static_cast<int>(at.y));
        const auto expected = f.h->theme_color("panel.background");
        check(pixel[0] == expected[0] && pixel[1] == expected[1] && pixel[2] == expected[2],
            "the pane's background does not follow the theme");
    }
    // A dp ratio change places the header column and the canvases again.
    f.h->set_dp_ratio(2);
    f.settle();
    const auto rows_left = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content).x -
        f.element("timeline-body")->GetAbsoluteOffset(Rml::BoxArea::Content).x;
    check(std::abs(rows_left - 2 * timeline_header_width) < 1, "the header column did not follow the dp ratio");
    // A closed panel takes the canvases; reopened, the view is where it was.
    const auto view = f.rows().view();
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.timeline.canvas() && !f.timeline.ruler(), "the canvases outlived the hidden panel");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.timeline.canvas() && f.rows().view().scale_x == view.scale_x && f.rows().item_bounds(f.diamond(48)),
        "the reopened panel");
    // Detached with the pane shown, the module leaves nothing in the content document.
    f.timeline.detach(f.context);
    f.settle();
    check(!f.element("timeline-toolbar") && !f.timeline.canvas() && !f.layout.has_view(timeline_view),
        "detach left the pane");
    f.timeline.attach(f.context);
    f.settle();
    check(f.timeline.canvas() && f.rows().item_bounds(f.diamond(48)), "attach again");
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

void an_inexact_rate_draws_and_seeks_unsnapped() {
    ViewFixture f;
    constexpr FrameRate rate{11, 1};
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, Time{10 * flicks_per_second}}, {frame_rate_numerator_property, rate.numerator},
        {frame_rate_denominator_property, rate.denominator}}));
    f.settle();
    check(!exact(rate) && f.timeline.sequence() == "seq", "the fixture's rate is exact");
    f.click_at(f.ruler(), {f.x_of(5) + 0.5 * f.rows().view().scale_x, 4});
    const auto at = frame_at(f.timeline.transport().playhead(), rate);
    check(at > 5.2 && at < 5.8, "a ruler click at an inexact rate snapped");
    char readout[64];
    std::snprintf(readout, sizeof readout, "%.3f", at);
    check_that(f.shows_text(readout), std::string("the readout does not show ") + readout);
    const auto playhead = f.timeline.transport().playhead();
    f.focus_rows();
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == playhead && !f.timeline.transport().playing(),
        "a frame step ran at an inexact rate");
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

// Keyboard focus has one target: a press on the ruler seeks and hands focus to the rows canvas, and Tab skips the
// ruler.
void the_rows_canvas_keeps_keyboard_focus() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.ruler_click(24);
    check(f.timeline.transport().playhead() == f.frame(24) && f.context_keys.truthy(timeline_focus_key),
        "a ruler click took keyboard focus from the rows");
    check(f.h->context().GetFocusElement() == f.rows().element(), "the rows canvas lost keyboard focus");
    f.key_press(Rml::Input::KI_SPACE);
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(24),
        "Space after a ruler click did not play from the frame");
    f.key_press(Rml::Input::KI_SPACE);
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == f.frame(25) && f.context_keys.truthy(timeline_focus_key),
        "Right after a ruler click did not step");
    // Without prior focus too, a ruler press gives the rows canvas focus.
    f.rows().element()->Blur();
    f.settle();
    f.ruler_click(30);
    check(f.context_keys.truthy(timeline_focus_key), "a ruler click did not focus the rows");
    // Tab from the last header button reaches the rows canvas, not the ruler.
    Rml::Element* last = nullptr;
    f.find([&](Rml::Element& e) {
        if (e.GetTagName() == "button" && e.GetParentNode() && e.GetParentNode()->IsClassSet("timeline-row"))
            last = &e;
        return false;
    });
    check(last != nullptr, "no header button");
    last->Focus();
    f.settle();
    f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
    f.settle();
    check(f.h->context().GetFocusElement() == f.rows().element(), "Tab from the header did not reach the rows");
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    check(std::none_of(frame.controls.begin(), frame.controls.end(),
        [](const AccessibleControl& control) { return control.id.rfind("host/canvas/timeline-ruler", 0) == 0; }),
        "the ruler publishes controls");
}

void high_contrast_and_keyboard_focus_show() {
    ViewFixture f;
    f.keyed();
    f.h->set_theme(BuiltinTheme::HighContrastDark);
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.settle();
    auto* loop = f.element("timeline-loop");
    check(f.timeline.transport().loop() && loop->IsClassSet("checked"), "the loop button is not checked");
    const auto outline = f.h->theme_color("contrastActiveBorder");
    check(outline[3] != 0, "the theme has no contrastActiveBorder");
    const auto checked = left_border(f, *loop);
    check(same_rgb(checked, outline), "the checked loop button has no contrast outline");
    check(f.actions.invoke(loop_action), "loop off");
    f.settle();
    check(!same_rgb(left_border(f, *loop), checked), "the unchecked loop button looks checked");
    // Hover outlines a button.
    auto* play = f.element("timeline-play");
    const auto at = play->GetAbsoluteOffset(Rml::BoxArea::Border) + play->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.settle();
    check(same_rgb(left_border(f, *play), outline), "a hovered button has no contrast outline");
    f.h->context().ProcessMouseMove(1, 1, 0);
    // Keyboard focus outlines a toolbar button in focusBorder, in any theme.
    f.h->set_theme(BuiltinTheme::Dark2026);
    f.element("timeline-previous")->Focus();
    f.settle();
    f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, Rml::Input::KM_SHIFT);
    f.settle();
    auto* first = f.element("timeline-first");
    check(f.h->context().GetFocusElement() == first, "Shift+Tab did not focus the first button");
    check(near_rgb(left_border(f, *first), over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"))),
        "a focused button has no focus outline");
    // Keyboard focus outlines checked buttons too: the Loop button, on by default, and a muted track's mute button.
    check(f.actions.invoke(loop_action), "loop on");
    f.settle();
    check(loop->IsClassSet("checked"), "the loop button is not checked again");
    f.click_button("Mute Track");
    auto* mute = f.button("Mute Track");
    check(mute && mute->IsClassSet("checked"), "the mute button is not checked");
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::HighContrastDark}) {
        f.h->set_theme(theme);
        f.h->context().ProcessMouseMove(1, 1, 0);
        f.settle();
        const auto ring = over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"));
        f.element("timeline-last")->Focus();
        f.settle();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        check(f.h->context().GetFocusElement() == loop, "Tab did not reach the loop button");
        check(near_rgb(left_border(f, *loop), ring), "a focused checked button has no focus outline");
        f.button("Track 1")->Focus();
        f.settle();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        check(f.h->context().GetFocusElement() == mute, "Tab did not reach the mute button");
        check(near_rgb(left_border(f, *mute), ring), "a focused muted track's button has no focus outline");
    }
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

void a_batch_never_selects_deleted_keys() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    const auto keys = f.keys_at(f.diamond(48));
    f.focus_rows();
    // Delete and a click on the same diamond reach one tick: the click maps the diamond of the scene before the delete.
    const auto at = f.centre(f.diamond(48));
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_DELETE, 0);
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(!keys.empty() && !f.document.contains(keys[0]), "Delete did not delete the keys");
    for (const auto& id : f.timeline.selection().objects())
        check_that(f.document.contains(id), "a deleted key is selected: " + id);
}

void the_first_shown_frame_is_fitted_and_resizes_follow() {
    ViewFixture f;
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(bool(f.operators.run(add_sequence_operator)) && !f.timeline.canvas(), "a sequence while hidden");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.draw();
    const auto width = f.rows().view_size().x;
    check(width > 0 && std::abs(f.rows().view().scale_x - width / 250) < 1e-9, "the first shown frame is not fitted");
    check(f.ruler().item_bounds("ruler.label/0").has_value() && f.ruler().item_bounds("ruler.tick/0").has_value(),
        "the first shown frame has no ruler");
    f.settle();
    // A narrower pane takes the ruler's ticks past its new edge in the same frame.
    // The frames start at the range's first frame, frame 1 of a new sequence. Ticks every 5 or 10 frames both lie on
    // multiples of 10.
    const double scale = f.rows().view().scale_x, reach = 80 / scale, step = 10, origin = f.rows().view().origin.x;
    const double old_last = origin + width / scale + reach;
    f.h->set_size(800, 700);
    f.draw();
    const auto narrower = f.rows().view_size().x;
    const double new_last = origin + narrower / scale + reach;
    check(narrower < width - 100, "the pane did not narrow");
    const double gone = std::ceil((new_last + step) / step) * step;
    check(gone < old_last - step, "the fixture's tick choice");
    char id[64];
    std::snprintf(id, sizeof id, "ruler.tick/%.0f", gone);
    check_that(!f.ruler().item_bounds(id), std::string("the ruler kept its old width: ") + id);
    // A dp ratio that changes after the pane was placed, before the tick, halves the width in dp in that frame too.
    f.settle();
    check_that(f.ruler().item_bounds(id).has_value() == false && f.ruler().item_bounds("ruler.tick/0").has_value(),
        "the fixture's ruler");
    const double half_last = origin + narrower / 2 / scale + reach;
    const double halved = std::ceil((half_last + step) / step) * step;
    std::snprintf(id, sizeof id, "ruler.tick/%.0f", halved);
    check_that(f.ruler().item_bounds(id).has_value(), std::string("the fixture's tick choice: ") + id);
    f.draw([&f] { f.h->set_dp_ratio(2); });
    check_that(!f.ruler().item_bounds(id), std::string("the ruler kept its width over a ratio change: ") + id);
}

void item_focus_ends_and_reveals() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string last(f.rows().focused_item());
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    const std::string first(f.rows().focused_item());
    check(!last.empty() && !first.empty() && first != last, "Ctrl+End and Ctrl+Home");
    check(f.rows().neighbor(first, CanvasKey::End).value_or(last) == last &&
        f.rows().neighbor(last, CanvasKey::Home).value_or(first) == first,
        "the first Ctrl+End did not focus the last item");
    // Moving item focus to an item out of view pans just enough to show it.
    f.wheel(f.rows(), {300, 30}, -6, Rml::Input::KM_CTRL);
    f.wheel(f.rows(), {300, 30}, -30, Rml::Input::KM_SHIFT);
    auto bounds = f.rows().item_bounds(last);
    check(bounds && (bounds->x + bounds->width < 0 || bounds->x > f.rows().view_size().x), "the last item is in view");
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    check(f.rows().focused_item() == last, "Ctrl+End");
    bounds = f.rows().item_bounds(last);
    check(bounds && bounds->x >= -1e-3 && bounds->x + bounds->width <= f.rows().view_size().x + 1e-3,
        "moving item focus did not reveal the item");
    const auto highlight = f.rows().item_bounds("focus");
    check(highlight && highlight->x <= bounds->x && highlight->x + highlight->width >= bounds->x + bounds->width,
        "the highlight does not surround the revealed item");
}

void item_focus_resets_on_a_replace() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    const std::string focused(f.rows().focused_item());
    check(focused == "clip/" + f.clip(), "the fixture's focused item");
    // The new document holds an item of the same ID.
    Document other;
    other.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, Transform{}}})
        .create("seq", sequence_type, {{start_property, Time{}}, {duration_property, f.frame(240)}})
        .create_child("seq", std::string(f.document.parent(f.clip())), track_type,
            {{kind_property, std::string(animation_track_kind)}})
        .create_child(std::string(f.document.parent(f.clip())), f.clip(), clip_type,
            {{start_property, Time{}}, {duration_property, f.frame(20)}}));
    f.document.replace(std::move(other));
    f.settle();
    check(f.rows().item_bounds(focused).has_value(), "the new document lacks the reused item");
    check(f.rows().focused_item().empty() && !f.rows().item_bounds("focus"), "item focus outlived the replace");
}

void the_header_column_wheels_the_rows() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.add(12);
    for (int i = 1; i <= 12; ++i)
        check(bool(f.key("cube-" + std::to_string(i), "translation.x", f.frame(i))), "a key");
    f.settle();
    auto* headers = f.element("timeline-headers");
    const auto at = headers->GetAbsoluteOffset(Rml::BoxArea::Border) +
        headers->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    const auto before = f.rows().view();
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, 2}, 0);
    f.settle();
    check(f.rows().view().origin.y == before.origin.y + 80 / before.scale_y,
        "a wheel over the header column did not pan the rows by 80 dp");
}

void disclosures_name_their_rows() {
    ViewFixture f;
    f.keyed();
    check(f.button("Collapse Track 1") && f.button("Collapse " + f.cube_label()), "the disclosure names");
    f.click_button("Collapse Track 1");
    check(f.button("Expand Track 1") && !f.button("Collapse Track 1"), "the collapsed disclosure's name");
}

void toolbar_buttons_show_disabled_actions() {
    ViewFixture f;
    constexpr FrameRate rate{11, 1};
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, Time{10 * flicks_per_second}}, {frame_rate_numerator_property, rate.numerator},
        {frame_rate_denominator_property, rate.denominator}}));
    f.settle();
    const std::string reason = "A frame rate must give whole flicks per frame.";
    for (const char* id : {"timeline-play", "timeline-first", "timeline-previous", "timeline-next", "timeline-last"}) {
        auto* button = f.element(id);
        check_that(button->HasAttribute("disabled") && button->GetAttribute<Rml::String>("title", "") == reason,
            std::string("not disabled with its reason: ") + id);
    }
    check(!f.element("timeline-loop")->HasAttribute("disabled"), "Loop is disabled");
    f.click_button("Play");
    check(!f.timeline.transport().playing(), "a disabled Play played");
    // Tab passes over the disabled buttons: from the rows canvas, the last stop, it wraps to Loop.
    const auto tab_from_rows = [&f] {
        f.focus_rows();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        return f.h->context().GetFocusElement();
    };
    check(tab_from_rows() == f.element("timeline-loop"), "Tab stopped on a disabled button");
    // An exact rate enables them again.
    check(bool(f.operators.run(set_sequence_rate_operator, {{"numerator", std::int64_t(24)},
        {"denominator", std::int64_t(1)}})), "the rate");
    f.settle();
    check(!f.element("timeline-play")->HasAttribute("disabled") &&
        f.element("timeline-play")->GetAttribute<Rml::String>("title", "") == "Play", "Play stayed disabled");
    check(tab_from_rows() == f.element("timeline-first"), "Tab skips a re-enabled button");
}

void playback_and_seeks_at_the_edges() {
    ViewFixture f;
    f.keyed();
    // A ruler drag while playing seeks on every Drag, and playback goes on from there.
    check(f.actions.invoke(play_pause_action), "play");
    f.move_to(f.ruler(), {f.x_of(10), 4});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.ruler(), {f.x_of(20), 4});
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(20), "the first drag did not seek");
    f.move_to(f.ruler(), {f.x_of(30), 4});
    f.draw();
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(30) &&
        f.view.time() == f.frame(30), "a drag while playing");
    f.h->context().ProcessMouseButtonUp(0, 0);
    // The seek anchors playback again at the next tick, which has the clock.
    f.draw();
    f.now += 1.0 / 24 + 0.001;
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(31), "playback did not go on from the drag");
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    // Seeks outside the range stop at its ends, and the view shows the playhead.
    f.wheel(f.rows(), {300, 30}, -4, Rml::Input::KM_SHIFT);
    check(f.x_of(-10) > 0, "frame -10 is not in view");
    f.ruler_click(-10);
    check(f.timeline.transport().playhead() == Time{} && f.view.time() == Time{}, "a seek before the range");
    check(near_px(f.rows().item_bounds("playhead")->x, f.x_of(0), f.ratio()), "the playhead after a clamped seek");
    // During playback only the playhead layer is built again.
    check(f.actions.invoke(play_pause_action), "play again");
    const auto started = f.now;
    for (int i = 1; i <= 3; ++i) {
        f.now = started + i / 24.0 + 0.001;
        f.draw();
        const auto& stats = f.rows().stats();
        check(stats.tiles_built > 0 && stats.items_built <= stats.tiles_built,
            "playback rebuilt more than the playhead");
    }
    check(f.actions.invoke(play_pause_action), "pause again");
    f.settle();
    // A hover asks for no frame.
    f.move_to(f.rows(), {200, 10});
    f.draw();
    f.move_to(f.rows(), {220, 12});
    f.draw();
    check(!f.requested, "a hover asked for a frame");
}

void focus_ends_with_hide_and_detach() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "focus");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus after the panel hid");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "focus again");
    f.timeline.detach(f.context);
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus after detach");
    f.timeline.attach(f.context);
    f.settle();
}

void the_highlight_follows_pans_and_zooms() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    // A diamond, whose size is fixed in dp, so its content extent changes with the zoom.
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string item(f.rows().focused_item());
    check(item.rfind("keys/", 0) == 0 || item.rfind("summary/", 0) == 0, "the focused item is not a diamond");
    const auto surrounds = [&] {
        const auto a = f.rows().item_bounds("focus"), b = f.rows().item_bounds(item);
        return a && b && a->x <= b->x && a->y <= b->y && a->x + a->width >= b->x + b->width &&
            a->y + a->height >= b->y + b->height;
    };
    check(surrounds(), "the highlight");
    f.wheel(f.rows(), {300, 10}, 3, Rml::Input::KM_CTRL);
    check(surrounds(), "the highlight after a zoom out");
    f.wheel(f.rows(), {300, 10}, -6, Rml::Input::KM_CTRL);
    check(surrounds(), "the highlight after a zoom in");
    f.wheel(f.rows(), {300, 10}, 1, Rml::Input::KM_SHIFT);
    check(surrounds(), "the highlight after a pan");
}

void headers_pickers_and_hidden_state() {
    ViewFixture f;
    f.keyed();
    // A property row's header selects its object.
    f.click_text("Transform");
    check(f.selection.objects() == std::vector<std::string>{"cube-1"}, "a property row's header");
    // Renaming the sequence renames its option.
    check(bool(f.operators.run(rename_object_operator, {{"object", f.timeline.sequence()},
        {"name", std::string("Shot")}})), "rename");
    f.settle();
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker->GetOption(0) && picker->GetOption(0)->GetInnerRML() == "Shot", "the option's label");
    // Collapse state and the selected look survive a hide.
    f.click_item("clip/" + f.clip());
    f.click_button("Collapse Track 1");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.button("Expand Track 1") != nullptr, "the collapse did not survive a hide");
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    const auto clip = std::find_if(frame.controls.begin(), frame.controls.end(), [&](const AccessibleControl& c) {
        return c.id == "host/canvas/timeline/item/clip/" + f.clip();
    });
    check(clip != frame.controls.end() && clip->selected == true, "the selected look did not survive a hide");
}

// Add Clip needs a track; on a full track it adds a track right after it, as Blender's NLA does, and selects both.
void add_clip_refuses_without_a_track_and_stacks_on_a_full_one() {
    ViewFixture f;
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, f.frame(240)}}));
    f.settle();
    f.click_button("Add Clip");
    auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "Add a track first.", "Add Clip without a track");
    f.click_button("Add Track");
    f.click_button("Add Clip");
    check(f.all(clip_type).size() == 1 && !f.timeline.take_refusal(), "Add Clip");
    const auto first = f.all(track_type).front();
    f.click_button("Add Clip");
    const auto tracks = f.document.children("seq");
    const auto clips = f.all(clip_type);
    check(!f.timeline.take_refusal() && clips.size() == 2 && tracks.size() == 2 && tracks[0] == first &&
        f.document.parent(clips.back()) == tracks[1], "an Add Clip on a full track");
    std::vector<std::string> made{tracks[1], clips.back()};
    std::sort(made.begin(), made.end());
    check(f.selected() == made, "Add Clip did not select the track and clip it made");
    // Counting steps undoes and redoes them, which prunes the selection, so it comes last.
    check(f.undo_steps() == 3, "Add Clip on a full track was not one step");
}

void undo_restores_a_deleted_chosen_sequence() {
    ViewFixture f;
    f.document.apply(Change().create("seq-a", sequence_type).create("seq-b", sequence_type));
    f.settle();
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    picker->SetValue("seq-b");
    f.settle();
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", std::string("seq-b")}})) &&
        f.timeline.sequence() == "seq-a", "deleting the chosen sequence");
    f.settle();
    check(f.undo.undo() && f.document.contains("seq-b"), "undo");
    f.settle();
    check(f.timeline.sequence() == "seq-a" && picker->GetNumOptions() == 2 && picker->GetValue() == "seq-a",
        "undo changed the current sequence or the picker");
}

std::vector<TestCase> suite_cases() {
    return {
        {"items_can_cross_the_outside_layers", items_can_cross_the_outside_layers},
        {"hiding_during_input_discards_the_remaining_events", hiding_during_input_discards_the_remaining_events},
        {"selection_uses_live_item_members", selection_uses_live_item_members},
        {"item_navigation_before_the_first_tick", item_navigation_before_the_first_tick},
        {"enter_uses_focus_set_earlier_in_the_batch", enter_uses_focus_set_earlier_in_the_batch},
        {"inexact_rate_trims_preserve_one_frame", inexact_rate_trims_preserve_one_frame},
        {"add_clip_uses_the_remaining_flicks", add_clip_uses_the_remaining_flicks},
        {"invalid_range_uses_the_complete_default", invalid_range_uses_the_complete_default},
        {"picker_and_headers_distinguish_delimiters_in_names", picker_and_headers_distinguish_delimiters_in_names},
        {"extending_a_trim_previews_newly_visible_keys", extending_a_trim_previews_newly_visible_keys},
        {"clip_focus_padding_stays_in_dp_after_zoom", clip_focus_padding_stays_in_dp_after_zoom},
        {"fitted_ruler_and_playhead_keep_every_column", fitted_ruler_and_playhead_keep_every_column},
        {"hairlines_stay_one_device_pixel_at_maximum_zoom", hairlines_stay_one_device_pixel_at_maximum_zoom},
        {"invalid_stored_rates_use_unsnapped_input", invalid_stored_rates_use_unsnapped_input},
        {"the_view_draws_rows_and_follows_the_playhead", the_view_draws_rows_and_follows_the_playhead},
        {"clicks_boxes_and_escape_select", clicks_boxes_and_escape_select},
        {"navigation_keeps_the_ruler_in_step", navigation_keeps_the_ruler_in_step},
        {"keys_drive_the_transport_while_focused", keys_drive_the_transport_while_focused},
        {"a_default_sequence_shows_frames_1_to_250", a_default_sequence_shows_frames_1_to_250},
        {"later_tracks_draw_on_top", later_tracks_draw_on_top},
        {"accessibility_changes_the_timeline_selection", accessibility_changes_the_timeline_selection},
        {"accessibility_never_selects_deleted_keys", accessibility_never_selects_deleted_keys},
        {"header_rows_mute_collapse_and_select_objects", header_rows_mute_collapse_and_select_objects},
        {"header_rows_take_the_keyboard", header_rows_take_the_keyboard},
        {"strip_fields_show_focus_and_dropdown_borders", strip_fields_show_focus_and_dropdown_borders},
        {"the_picker_chooses_the_sequence", the_picker_chooses_the_sequence},
        {"replace_resets_the_timeline", replace_resets_the_timeline},
        {"the_view_idles_and_follows_layout_and_theme", the_view_idles_and_follows_layout_and_theme},
        {"an_inexact_rate_draws_and_seeks_unsnapped", an_inexact_rate_draws_and_seeks_unsnapped},
        {"the_rows_canvas_keeps_keyboard_focus", the_rows_canvas_keeps_keyboard_focus},
        {"high_contrast_and_keyboard_focus_show", high_contrast_and_keyboard_focus_show},
        {"a_batch_never_selects_deleted_keys", a_batch_never_selects_deleted_keys},
        {"the_first_shown_frame_is_fitted_and_resizes_follow", the_first_shown_frame_is_fitted_and_resizes_follow},
        {"item_focus_ends_and_reveals", item_focus_ends_and_reveals},
        {"item_focus_resets_on_a_replace", item_focus_resets_on_a_replace},
        {"the_header_column_wheels_the_rows", the_header_column_wheels_the_rows},
        {"disclosures_name_their_rows", disclosures_name_their_rows},
        {"toolbar_buttons_show_disabled_actions", toolbar_buttons_show_disabled_actions},
        {"playback_and_seeks_at_the_edges", playback_and_seeks_at_the_edges},
        {"focus_ends_with_hide_and_detach", focus_ends_with_hide_and_detach},
        {"the_highlight_follows_pans_and_zooms", the_highlight_follows_pans_and_zooms},
        {"headers_pickers_and_hidden_state", headers_pickers_and_hidden_state},
        {"add_clip_refuses_without_a_track_and_stacks_on_a_full_one", add_clip_refuses_without_a_track_and_stacks_on_a_full_one},
        {"undo_restores_a_deleted_chosen_sequence", undo_restores_a_deleted_chosen_sequence},
    };
}

} // namespace

int main(int argc, char** argv) {
    return run_view_cases("timeline_view_core_test", argc, argv, suite_cases());
}
