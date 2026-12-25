#include "timeline_test_harness.hpp"
#include "cost.hpp"
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace {

using namespace rmlui_visual;
using namespace rmlui_visual::timeline_test;

void following_costs_the_change_not_the_document() {
    // The current sequence is the last root, so a fresh pick would walk every root.
    struct Sized {
        Fixture f;
        explicit Sized(int cubes) {
            Change change;
            for (int i = 0; i < cubes; ++i)
                change.create("cube-" + std::to_string(i + 1), cube_object_type, {{"name", std::string("C")}});
            change.create("sequence-1", sequence_type);
            f.document.apply(change);
            check(f.timeline.sequence() == "sequence-1", "the fixture's sequence");
        }
    };
    static constexpr int cubes = 1000, edits = 4000;
    Sized small(cubes), large(8 * cubes);
    const auto edit = [](Sized& sized) {
        return timed([] {}, [&sized] {
            for (int i = 0; i < edits; ++i)
                sized.f.document.apply(Change().set("cube-1", "name", std::string(i % 2 ? "A" : "B")));
        });
    };
    check(constant_cost(edit(small), edit(large)), "following the sequences costs the document");
}

// A Properties multi-edit or a viewport drag commits every selected driven cube in one group, and the cubes' channels
// share one clip, so each run must cost its own channel, not the clip.
void a_group_of_commits_over_one_clip_costs_its_runs() {
    struct Sized {
        Fixture f;
        int cubes = 0, round = 0;
        explicit Sized(int count) : cubes(count) {
            f.add(cubes);
            std::vector<std::string> all;
            for (int i = 0; i < cubes; ++i) all.push_back("cube-" + std::to_string(i + 1));
            f.selection.replace(all);
            check(bool(f.key("", "", frame(0))) && f.count(clip_type) == 1 &&
                f.count(channel_type) == std::size_t(9 * cubes), "the cubes' channels do not share one clip");
            f.selection.clear();
            f.undo.clear();
        }
        // Every run is polled before the group runs them, as the inspector does.
        Seconds group() {
            if (f.undo.can_undo()) f.undo.undo();
            Transform moved;
            moved.translation.x = ++round;
            std::vector<OperatorParams> runs;
            for (int i = 0; i < cubes; ++i)
                runs.push_back({{"object", "cube-" + std::to_string(i + 1)}, {"transform", moved},
                    {"time", frame(10)}});
            const auto start = std::chrono::steady_clock::now();
            for (const auto& run : runs) check(bool(f.operators.poll(animated_transform_operator, run)), "a poll");
            {
                OperatorGroup steps(f.operators, "Move");
                for (const auto& run : runs) check(bool(f.operators.run(animated_transform_operator, run)), "a run");
            }
            const Seconds taken(std::chrono::steady_clock::now() - start);
            check(f.key_count() == std::size_t(10 * cubes), "a run did not key its cube");
            return taken;
        }
    };
    constexpr int cubes = 40;
    Sized small(cubes), large(8 * cubes);
    check(linear_cost([&] { return small.group(); }, [&] { return large.group(); }),
        "a group of commits over one clip grows faster than its runs");
}

// One Move Clips run moves every selected clip of a track with one build, so its cost follows the clips.
void moving_clips_is_one_build() {
    struct Sized {
        Fixture f;
        std::int64_t sign = 1;
        explicit Sized(int clips) {
            Change change;
            change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type);
            std::vector<std::string> ids;
            for (int i = 0; i < clips; ++i) {
                ids.push_back("clip-" + std::to_string(i));
                change.create_child("track-1", ids.back(), clip_type, {{start_property, frame(2 * i)},
                    {duration_property, frame(1)}});
            }
            f.document.apply(change);
            f.timeline.selection().replace(ids);
        }
        Seconds run() {
            const auto steps = f.undo_steps();
            const auto start = std::chrono::steady_clock::now();
            check(bool(f.operators.run(move_clips_operator, {{"delta", frame(sign)}})), "a move was refused");
            const Seconds taken(std::chrono::steady_clock::now() - start);
            check(f.undo_steps() == steps + 1, "a move is not one step");
            sign = -sign;
            return taken;
        }
    };
    constexpr int clips = 250;
    Sized small(clips), large(8 * clips);
    check(linear_cost([&] { return small.run(); }, [&] { return large.run(); }),
        "moving clips grows faster than the clips");
    const auto moved = small.sign < 0 ? frame(1) : Time{};
    check(std::get<Time>(*small.f.document.get("clip-0", start_property)) == moved &&
        std::get<Time>(*small.f.document.get("clip-" + std::to_string(clips - 1), start_property)) ==
            frame(2 * (clips - 1)) + moved,
        "the clips did not move");
}

void repeated_polls_are_memoized() {
    Fixture f;
    Change change;
    change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
        .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}})
        .create_child("clip-1", "channel-1", channel_type, {{target_property, Ref{"sequence-1"}},
            {channel_property_property, std::string("transform")}});
    std::vector<std::string> keys;
    for (int i = 0; i < 10000; ++i) {
        keys.push_back("key-" + std::to_string(i));
        change.create_child("channel-1", keys.back(), key_type, {{time_property, Time{i}}, {value_property, 1.0}});
    }
    f.document.apply(change);
    // Each run starts from a new selection revision, so its first poll computes.
    const auto renew = [&] {
        f.timeline.selection().clear();
        f.timeline.selection().replace(keys);
    };
    const auto one = timed(renew, [&] { f.actions.status(delete_timeline_items_operator); });
    const auto many = timed(renew, [&] {
        for (int i = 0; i < 1000; ++i) f.actions.status(delete_timeline_items_operator);
    });
    check(constant_cost(one, many, 4), "a thousand polls cost more than a few computations");
}

// Polls with parameters are remembered too, one per set of parameters: the menu's three interpolation statuses, asked
// each frame the menu shows, over 3,000 selected keys of 1,000 channels.
void polls_with_parameters_are_memoized() {
    Fixture f;
    Change change;
    change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
        .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    std::vector<std::string> keys;
    for (int c = 0; c < 1000; ++c) {
        const auto channel = "channel-" + std::to_string(c);
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{"sequence-1"}},
            {channel_property_property, std::string("transform")}});
        for (int k = 0; k < 3; ++k) {
            keys.push_back(channel + "-" + std::to_string(k));
            change.create_child(channel, keys.back(), key_type, {{time_property, frame(k)}, {value_property, 1.0}});
        }
    }
    f.document.apply(change);
    const auto renew = [&] {
        f.timeline.selection().clear();
        f.timeline.selection().replace(keys);
    };
    const auto interpolations = [&](int rounds) {
        for (int i = 0; i < rounds; ++i)
            for (const char* name : {"constant", "linear", "bezier"})
                check(bool(f.operators.poll(set_key_interpolation_operator, {{"interpolation", std::string(name)}})),
                    "an interpolation poll refused");
    };
    const auto three = timed(renew, [&] { interpolations(1); });
    const auto thousand = timed(renew, [&] { interpolations(1000); });
    check(constant_cost(three, thousand, 4), "a thousand rounds of polls cost more than a few computations");
}

// The transport's polls and ticks read the sequence, never its keys, so a palette and playback cost the same with
// any number of keys.
void transport_polls_and_ticks_cost_no_keys() {
    struct Sized {
        Fixture f;
        explicit Sized(int keys) {
            Change change;
            change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
                .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}},
                    {duration_property, frame(240)}})
                .create("cube-1", cube_object_type, {{object_transform_property, Transform{}}})
                .create_child("clip-1", "channel-1", channel_type, {{target_property, Ref{"cube-1"}},
                    {channel_property_property, std::string("transform")},
                    {component_property, std::string("translation.x")}});
            for (int i = 0; i < keys; ++i)
                change.create_child("channel-1", "key-" + std::to_string(i), key_type, {{time_property, Time{i}},
                    {value_property, 1.0}});
            f.document.apply(change);
            check(f.actions.invoke(play_pause_action), "play");
        }
        // Twenty thousand ticks reach the timing floor; two hundred polls of each key step stay few, so a poll that
        // read the keys would cost two hundred reads of them and fail the ratio within seconds instead of hanging.
        void run() {
            for (int i = 0; i < 20000; ++i) {
                f.now += 1.0 / 240;
                check(f.timeline.tick(f.context), "a tick");
                if (i % 100 == 0)
                    check(f.actions.status(next_key_action).enabled && f.actions.status(previous_key_action).enabled,
                        "a poll");
            }
        }
    };
    constexpr int keys = 4000;
    Sized small(keys), large(8 * keys);
    const auto run_small = timed([] {}, [&] { small.run(); }), run_large = timed([] {}, [&] { large.run(); });
    const auto ratio = constant_ratio(run_small, run_large);
    check_that(ratio < constant_bound, "polls or ticks grow with the keys: " + std::to_string(ratio));
}

void property_row_construction_scales_with_channels() {
    const auto trial = [](int properties) {
        SceneDocument s;
        s.clip("track-1", "clip", Time{}, frame(240));
        Change change;
        for (int i = 0; i < properties; ++i)
            change.create_child("clip", "ch-" + std::to_string(i), channel_type, {{target_property, Ref{"cube-1"}},
                {channel_property_property, "property-" + std::to_string(i)}});
        s.document.apply(change);
        auto document = std::make_shared<Document>(std::move(s.document));
        const auto rows = timeline_rows(*document, "seq", {});
        check(rows.rows.size() == static_cast<std::size_t>(properties + 2), "one row per distinct property");
        for (int i = 0; i < properties; ++i)
            check(rows.rows[static_cast<std::size_t>(i + 2)].property == "property-" + std::to_string(i),
                "property rows lost first-channel order");
        return timed([] {}, [document] {
            for (int repeat = 0; repeat < 32; ++repeat) timeline_rows(*document, "seq", {});
        });
    };
    const auto small = trial(512), large = trial(4096);
    const auto ratio = linear_ratio(small, large);
    check_that(ratio < linear_bound, "property row construction is not linear: " + std::to_string(ratio));
}

void scene_cost_follows_the_keys() {
    struct Sized {
        SceneDocument s;
        TimelineRows rows;
        std::vector<std::string> ids;
        TimelineScene scene;

        explicit Sized(int keys) {
            constexpr int per_channel = 20;
            Change change;
            change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}},
                {duration_property, frame(240)}});
            ids.reserve(keys + 1);
            for (int c = 0; c < keys / (2 * per_channel); ++c) {
                const auto cube = "c-" + std::to_string(c);
                change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
                for (const auto* component : {"translation.x", "translation.y"}) {
                    const auto channel = cube + "-" + component;
                    change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
                        {channel_property_property, std::string(object_transform_property)},
                        {component_property, std::string(component)}});
                    for (int k = 0; k < per_channel; ++k) {
                        ids.push_back(channel + "-" + std::to_string(k));
                        change.create_child(channel, ids.back(), key_type, {{time_property, frame(k * 3)},
                            {value_property, double(k)}});
                    }
                }
            }
            s.document.apply(change);
            // One far key in its own clip.
            const Time second{flicks_per_second};
            s.clip("track-1", "far", Time{time_limit} - second, second);
            s.channel("far", "f", "cube-1", object_transform_property, "translation.x");
            s.key("f", "f-1", second - Time{1});
            ids.push_back("f-1");
            s.clip("track-1", "far-before", Time{-time_limit}, second);
            rows = timeline_rows(s.document, "seq", {});
            scene = timeline_scene(s.document, "seq", rows);
        }
        void build() { scene = timeline_scene(s.document, "seq", rows); }
    };
    constexpr int keys = 1000, growth = 8, builds = 4;
    Sized small(keys), large(growth * keys);
    check(large.scene.members.size() > 7 * small.scene.members.size(), "the large scene holds eight times the items");
    for (const auto* far : {"clip/far", "clip/far-before"})
        check(layer_of(small.scene, far) == "clips.outside", "far clips go to the outside clips layer");
    const auto build_small = timed([] {}, [&] { for (int i = 0; i < builds; ++i) small.build(); });
    const auto build_large = timed([] {}, [&] { for (int i = 0; i < builds; ++i) large.build(); });
    auto ratio = linear_ratio(build_small, build_large);
    check_that(ratio < linear_bound, "building the scene grows faster than the keys: " + std::to_string(ratio));

    // Map the same 32,000 keys in eight independent selections or one. Reusing a single small selection would
    // keep its index hot throughout the batch. Replicate only the IDs and membership, not the document or layers.
    struct Mapping {
        TimelineScene scene;
        Selection all;
        std::size_t diamonds;

        Seconds select() const {
            const auto start = std::chrono::steady_clock::now();
            const auto items = scene.selected_items(all);
            const auto elapsed = std::chrono::steady_clock::now() - start;
            check(items.size() > 1 && items.size() == diamonds, "all diamonds and no clips are selected");
            return elapsed;
        }
    };
    const auto selection_batch = [&](int groups) -> Trial {
        const int copies = 4 * growth / groups;
        std::vector<Mapping> batch(groups);
        for (int group = 0; group < groups; ++group) {
            auto& mapping = batch[group];
            mapping.diamonds = copies * (small.scene.keys->size() + small.scene.outside->size());
            mapping.scene.members.reserve(copies * small.scene.members.size());
            std::vector<std::string> ids;
            ids.reserve(copies * small.ids.size());
            for (int i = 0; i < copies; ++i) {
                const auto prefix = std::to_string(group * copies + i) + "/";
                for (const auto& id : small.ids) ids.push_back(prefix + id);
                for (const auto& [item, objects] : small.scene.members) {
                    auto& members = mapping.scene.members[prefix + item];
                    members.reserve(objects.size());
                    for (const auto& object : objects) members.push_back(prefix + object);
                }
            }
            mapping.all.replace(std::move(ids));
        }
        return [batch = std::move(batch)] {
            for (const auto& mapping : batch) mapping.select();
            Seconds elapsed{};
            for (const auto& mapping : batch) elapsed += mapping.select();
            return elapsed;
        };
    };
    ratio = growth * cost_ratio(selection_batch(growth), selection_batch(1), linear_runs, linear_bound / growth);
    check_that(ratio < linear_bound, "mapping a selection grows faster than the keys: " + std::to_string(ratio));
}

Document make_keys_document(int keys) {
    SceneDocument s;
    constexpr int per_channel = 20;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys / per_channel; ++c) {
        const auto cube = "c-" + std::to_string(c);
        change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
        const auto channel = cube + "-x";
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        for (int k = 0; k < per_channel; ++k)
            change.create_child(channel, channel + "-" + std::to_string(k), key_type,
                {{time_property, frame(k * 3)}, {value_property, double(k)}});
    }
    s.document.apply(change);
    // One key at the time limit, in its own clip.
    const Time second{flicks_per_second};
    s.clip("track-1", "far", Time{time_limit} - second, second);
    s.channel("far", "f", "cube-1", object_transform_property, "translation.x");
    s.key("f", "f-1", second - Time{1});
    return std::move(s.document);
}

Document make_tracks_document(int tracks) {
    SceneDocument s;
    Change change;
    for (int i = 1; i < tracks; ++i) change.create_child("seq", "track-" + std::to_string(i + 1), track_type);
    s.document.apply(change);
    return std::move(s.document);
}

Document make_one_diamond_document(int keys) {
    SceneDocument s;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys; ++c) {
        const auto channel = "ch-" + std::to_string(c);
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{"cube-1"}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        change.create_child(channel, channel + "-k", key_type, {{time_property, frame(10)}, {value_property, 1.0}});
    }
    s.document.apply(change);
    return std::move(s.document);
}

Document make_selected_keys_document(int keys) {
    SceneDocument s;
    constexpr int per_channel = 20;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys / per_channel; ++c) {
        const auto cube = "c-" + std::to_string(c);
        change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
        const auto channel = cube + "-x";
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        for (int k = 0; k < per_channel; ++k)
            change.create_child(channel, channel + "-" + std::to_string(k), key_type,
                {{time_property, frame(k * 3)}, {value_property, double(k)}});
    }
    s.document.apply(change);
    return std::move(s.document);
}

Document make_far_others_document(int others) {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "m", "cube-1", object_transform_property, "translation.x");
    s.key("m", "m-0", frame(0), 0);
    s.key("m", "m-48", frame(48), 4);
    // The other keys lie far beyond the range, so no frame draws them.
    Change change;
    change.create_child("track-1", "far", clip_type, {{start_property, frame(100000)},
        {duration_property, frame(others + 1)}});
    change.create_child("far", "o", channel_type, {{target_property, Ref{"cube-2"}},
        {channel_property_property, std::string(object_transform_property)},
        {component_property, std::string("translation.x")}});
    for (int k = 0; k < others; ++k)
        change.create_child("o", "o-" + std::to_string(k), key_type, {{time_property, frame(k)},
            {value_property, double(k)}});
    s.document.apply(change);
    return std::move(s.document);
}

void a_far_key_keeps_hits_cheap() {
    ViewFixture f;
    const auto point = [&f] {
        return f.centre("keys/property/track-1/c-0/transform/" + std::to_string(frame(3).flicks));
    };
    constexpr int keys = 2000, hits = 20000;
    const Document small_doc = make_keys_document(keys), large_doc = make_keys_document(8 * keys);
    int loaded = 0;
    const auto show = [&](int count, const Document& doc) {
        if (loaded == count) return;
        f.document.replace(Document(doc));
        f.settle();
        check(f.rows().item_bounds("keys/property/track-1/c-0/transform/" + std::to_string(frame(3).flicks)) &&
            f.timeline.canvas() != nullptr, "the diamond to hit");
        loaded = count;
    };
    const auto hit = [&] {
        const auto at = point();
        std::size_t found = 0;
        for (int i = 0; i < hits; ++i) found += f.rows().hit(at).has_value();
        check(found == hits, "a hit missed the diamond");
    };
    const auto small = timed([&] { show(keys, small_doc); }, hit);
    const auto large = timed([&] { show(8 * keys, large_doc); }, hit);
    const auto ratio = constant_ratio(small, large);
    check_that(ratio < constant_bound, "a hit grows with the keys: " + std::to_string(ratio));
}

void unchanged_timeline_placement_costs_no_rows() {
    ViewFixture f;
    const Document small_doc = make_tracks_document(128), large_doc = make_tracks_document(1024);
    int loaded = 0;
    const auto show = [&](int tracks, const Document& doc) {
        if (loaded == tracks) return;
        f.document.replace(Document(doc));
        f.settle();
        check(f.element("timeline-header-rows")->GetNumChildren() == tracks, "the placement's row count");
        loaded = tracks;
    };
    const auto place = [&] {
        for (int i = 0; i < 10000; ++i) f.views.present(f.h->workbench(), f.h->workbench_frame(), {});
    };
    const auto small = timed([&] { show(128, small_doc); }, place);
    const auto large = timed([&] { show(1024, large_doc); }, place);
    const auto ratio = constant_ratio(small, large);
    check_that(ratio < constant_bound, "unchanged placement grows with the rows: " + std::to_string(ratio));
}

// An open, unchanged timeline's tick reads nothing that grows with the keys: no scene, no selection mapping.
void an_idle_tick_costs_no_keys() {
    ViewFixture f;
    constexpr int keys = 2000, ticks = 4000;
    const Document small_doc = make_keys_document(keys), large_doc = make_keys_document(8 * keys);
    int loaded = 0;
    const auto show = [&](int count, const Document& doc) {
        if (loaded == count) return;
        f.document.replace(Document(doc));
        f.settle();
        check(f.rows().item_bounds("keys/property/track-1/c-0/transform/" + std::to_string(frame(3).flicks)) &&
            f.timeline.canvas() != nullptr, "the diamond to hit");
        f.timeline.selection().add_all(f.keys());
        f.settle();
        loaded = count;
    };
    const auto idle = [&] {
        for (int i = 0; i < ticks; ++i) check(!f.timeline.tick(f.context), "an idle tick asked for a frame");
    };
    const auto small = timed([&] { show(keys, small_doc); }, idle);
    const auto large = timed([&] { show(8 * keys, large_doc); }, idle);
    const auto ratio = constant_ratio(small, large);
    check_that(ratio < constant_bound, "an idle tick grows with the keys: " + std::to_string(ratio));
}

void ctrl_deselecting_a_large_diamond_is_linear() {
    ViewFixture f;
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(frame(10).flicks);
    constexpr int keys = 2000;
    const Document small_doc = make_one_diamond_document(keys), large_doc = make_one_diamond_document(8 * keys);
    int loaded = 0;
    const auto select = [&](int count, const Document& doc) {
        if (loaded == count) return;
        f.document.replace(Document(doc));
        f.settle();
        f.click_item(diamond);
        check_that(f.timeline.selection().size() == static_cast<std::size_t>(count), "the diamond's keys");
        loaded = count;
    };
    // Ctrl takes the keys out, then puts them back, twice.
    const auto toggle = [&] {
        for (int i = 0; i < 2; ++i) {
            f.click_item(diamond, Rml::Input::KM_CTRL);
            check(f.timeline.selection().empty(), "Ctrl did not deselect the diamond");
            f.click_item(diamond, Rml::Input::KM_CTRL);
        }
    };
    const auto small = timed([&] { select(keys, small_doc); }, toggle);
    const auto large = timed([&] { select(8 * keys, large_doc); }, toggle);
    const auto ratio = linear_ratio(small, large);
    check_that(ratio < linear_bound, "a Ctrl toggle grows faster than the keys: " + std::to_string(ratio));
    // An accessibility RemoveSelection takes the same path.
    select(keys, small_doc);
    check(f.timeline.handle_accessibility({AccessibleAction::RemoveSelection, "host/canvas/timeline/item/" + diamond,
        ""}) && f.timeline.selection().empty(), "RemoveSelection did not remove the diamond's keys");
}

void a_drag_of_many_keys_commits_once() {
    ViewFixture f;
    constexpr int keys = 500;
    const auto diamond = "keys/property/track-1/c-0/transform/" + at(3);
    const Document small_doc = make_selected_keys_document(keys);
    const Document large_doc = make_selected_keys_document(8 * keys);
    const auto press = [&f, &diamond](const Document& doc) {
        f.document.replace(Document(doc));
        f.timeline.selection().add_all(f.keys());
        f.settle();
        f.drag_by(f.centre(diamond), 5, 0, false);
    };
    const auto release = [&f] {
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
    };
    press(small_doc);
    check(f.rows().item_bounds("drag/" + diamond).has_value(), "no preview of many keys");
    release();
    check(f.undo_steps() == 1, "many keys moved in more than one step");
    for (int c = 0; c < keys / 20; ++c)
        for (int k = 0; k < 20; ++k)
            check(stored_time(f.document, "c-" + std::to_string(c) + "-x-" + std::to_string(k), time_property) ==
                frame(k * 3 + 5), "a key did not move by 5 frames");
    const auto small = timed([&] { press(small_doc); }, release);
    const auto large = timed([&] { press(large_doc); }, release);
    const auto ratio = linear_ratio(small, large);
    check_that(ratio < linear_bound, "a release grows faster than the keys: " + std::to_string(ratio));
}

// A box over one diamond of many keys selects them, and Ctrl takes them out and puts them back, in time linear in the
// keys.
void a_marquee_over_many_keys_is_linear() {
    ViewFixture f;
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(10);
    const auto box = [&f, &diamond](int modifiers) {
        const auto centre = f.centre(diamond);
        f.drag_through({{f.x_of(30), centre.y - 3}, {f.x_of(20), centre.y + 3}, {f.x_of(5), centre.y + 3}},
            modifiers);
    };
    constexpr int keys = 1000;
    const Document small_doc = make_one_diamond_document(keys), large_doc = make_one_diamond_document(8 * keys);
    int loaded = 0;
    const auto show = [&](int count, const Document& doc) {
        if (loaded == count) return;
        f.document.replace(Document(doc));
        f.settle();
        box(0);
        check_that(f.timeline.selection().size() == static_cast<std::size_t>(count), "the box missed keys");
        loaded = count;
    };
    const auto toggle = [&] {
        for (int i = 0; i < 2; ++i) {
            box(Rml::Input::KM_CTRL);
            check(f.timeline.selection().empty(), "a Ctrl box did not take the keys out");
            box(Rml::Input::KM_CTRL);
        }
    };
    const auto small = timed([&] { show(keys, small_doc); }, toggle);
    const auto large = timed([&] { show(8 * keys, large_doc); }, toggle);
    const auto ratio = linear_ratio(small, large);
    check_that(ratio < linear_bound, "a box grows faster than the keys: " + std::to_string(ratio));
}

// Each move of a drag costs the dragged items, not the scene: 1,000 dragged keys among 1,000 and among 8,000.
void a_preview_costs_the_dragged_keys() {
    ViewFixture f;
    constexpr int dragged = 1000, moves = 20;
    const auto diamond = "keys/property/track-1/c-0/transform/" + at(3);
    const Document small_doc = make_selected_keys_document(dragged);
    const Document large_doc = make_selected_keys_document(8 * dragged);
    bool held = false;
    CanvasPoint from;
    const auto release = [&] {
        if (!held) return;
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        held = false;
    };
    const auto press = [&](const Document& doc) {
        release();
        f.document.replace(Document(doc));
        auto chosen = f.keys();
        chosen.resize(static_cast<std::size_t>(dragged));
        f.timeline.selection().add_all(chosen);
        f.settle();
        from = f.centre(diamond);
        f.drag_through({from, {from.x + 6, from.y}}, 0, false);
        check(f.rows().item_bounds("drag/" + diamond).has_value(), "no preview");
        held = true;
    };
    bool moved = false;
    const auto move = [&] {
        for (int i = 2; i < 2 + moves; ++i) {
            f.move_to(f.rows(), {from.x + i * f.rows().view().scale_x, from.y});
            f.timeline.tick(f.context);
        }
        const auto preview = f.rows().item_bounds("drag/" + diamond);
        moved = moved || (preview && preview->x + preview->width / 2 > from.x + 10 * f.rows().view().scale_x);
    };
    const auto small = timed([&] { press(small_doc); }, move);
    const auto large = timed([&] { press(large_doc); }, move);
    const auto ratio = constant_ratio(small, large);
    release();
    check(moved, "the moves did not move the preview");
    check_that(ratio < constant_bound, "a drag's move grows with the scene: " + std::to_string(ratio));
}

// A recording drag commits a value edit at each move: drags of 50 gesture commits that edit one key's value cost the
// same beside 2,000 and 16,000 other keys, whose scene the commits never build again. A run holds four drags, to pass
// the 2 ms floor.
void value_edits_cost_no_scene() {
    ViewFixture f;
    const Document small_doc = make_far_others_document(2000), large_doc = make_far_others_document(16000);
    int loaded = 0;
    const auto show = [&](int others, const Document& doc) {
        if (loaded == others) return;
        f.document.replace(Document(doc));
        f.settle();
        // The index builds itself again on its first read after the replace, which is not what a commit costs.
        f.shown("cube-1", frame(0));
        loaded = others;
    };
    std::int64_t gesture = 0;
    const auto commits = [&] {
        for (int drag = 0; drag < 4; ++drag) {
            ++gesture;
            for (int i = 1; i <= 50; ++i) {
                Transform moved;
                moved.translation.x = double(i);
                check(bool(f.commit("cube-1", moved, frame(0), gesture)), "a commit was refused");
                check(!f.timeline.tick(f.context), "a commit asked for another frame");
            }
        }
    };
    const auto small = timed([&] { show(2000, small_doc); }, commits);
    const auto large = timed([&] { show(16000, large_doc); }, commits);
    const auto ratio = constant_ratio(small, large);
    check_that(ratio < constant_bound, "a value edit grows with the other keys: " + std::to_string(ratio));
}

std::vector<TestCase> suite_cases() {
    return {
        {"following_costs_the_change_not_the_document", following_costs_the_change_not_the_document},
        {"a_group_of_commits_over_one_clip_costs_its_runs", a_group_of_commits_over_one_clip_costs_its_runs},
        {"moving_clips_is_one_build", moving_clips_is_one_build},
        {"repeated_polls_are_memoized", repeated_polls_are_memoized},
        {"polls_with_parameters_are_memoized", polls_with_parameters_are_memoized},
        {"transport_polls_and_ticks_cost_no_keys", transport_polls_and_ticks_cost_no_keys},
        {"property_row_construction_scales_with_channels", property_row_construction_scales_with_channels},
        {"scene_cost_follows_the_keys", scene_cost_follows_the_keys},
        {"a_far_key_keeps_hits_cheap", a_far_key_keeps_hits_cheap},
        {"unchanged_timeline_placement_costs_no_rows", unchanged_timeline_placement_costs_no_rows},
        {"an_idle_tick_costs_no_keys", an_idle_tick_costs_no_keys},
        {"ctrl_deselecting_a_large_diamond_is_linear", ctrl_deselecting_a_large_diamond_is_linear},
        {"a_drag_of_many_keys_commits_once", a_drag_of_many_keys_commits_once},
        {"a_marquee_over_many_keys_is_linear", a_marquee_over_many_keys_is_linear},
        {"a_preview_costs_the_dragged_keys", a_preview_costs_the_dragged_keys},
        {"value_edits_cost_no_scene", value_edits_cost_no_scene},
    };
}

} // namespace

int main() {
    const int result = run_cases("timeline_cost_test", suite_cases());
    view_suite().release();
    return result;
}
