#include "animation_test_harness.hpp"

using namespace rmlui_visual;
using namespace animation_test;

int main() {
    return run_cases("animation_keying_test.cpp", {
        {"key_property_builds_once_and_replaces_at_equal_times", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            KeyRequest request{"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}};
            auto edit = key_property(document, request);
            check(edit.refusal.empty(), "refused");
            document.apply(edit.change);
            const auto sequences = document.roots().size();
            Transform moved;
            moved.translation.x = 4;
            request.value = moved;
            request.time = *frame_time(48, {24, 1});
            document.apply(key_property(document, request).change);
            request.value = Transform{};                        // the same time again replaces the value
            document.apply(key_property(document, request).change);
            check(document.roots().size() == sequences, "a second sequence was made");
            AnimationIndex index(document, document.roots().back());
            Recorder out;
            index.evaluate(*frame_time(48, {24, 1}), out);
            check(out.x("cube-1") == 0, "a key at an equal time was added instead of replaced");
        }},
        {"key_property_refuses_with_reasons", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"name", std::string("A")}, {"transform", Transform{}}}));
            check(key_property(document, {"gone", "transform", {}, Transform{}, Time{0}}).refusal ==
                "The object does not exist.", "missing object");
            check(key_property(document, {"cube-1", "name", {}, std::string("A"), Time{0}}).refusal ==
                "The property cannot be animated.", "text");
            check(key_property(document, {"cube-1", "transform", {"w"}, Transform{}, Time{0}}).refusal ==
                "The component does not fit the property.", "component");
            Transform bad;
            bad.translation.x = std::nan("");
            check(key_property(document, {"cube-1", "transform", {}, bad, Time{0}}).refusal ==
                "A value must be a finite number.", "NaN");
            check(key_property(document, {"cube-1", "transform", {}, Transform{}, Time{time_limit + 1}}).refusal ==
                "A time must lie within about 74 days of zero.", "time");
        }},
        {"key_property_refuses_in_order_with_an_empty_change", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}, {"count", std::int64_t(2)},
                    {"visible", true}, {"link", Ref{"cube-1"}}, {"at", Time{4}}, {"opacity", 1.0}}));
            const auto refusal = [&](const KeyRequest& request) {
                const auto edit = key_property(document, request);
                check(edit.change.empty(), "a refusal came with a change");
                return edit.refusal;
            };
            for (const auto* property : {"count", "visible", "link", "at", "missing", ""})
                check(refusal({"cube-1", property, {}, 1.0, Time{0}}) == "The property cannot be animated.",
                        "a property without components");
            check(refusal({"cube-1", "transform", {}, Vec3{}, Time{0}}) == "The component does not fit the property.",
                    "a value of another type");
            check(refusal({"cube-1", "opacity", {"x"}, 1.0, Time{0}}) == "The component does not fit the property.",
                    "a vector address on a number");
            check(refusal({"cube-1", "transform", {"translation.x", "translation"}, Transform{}, Time{0}}) ==
                    "The component does not fit the property.", "one address of two does not fit");
            const auto infinite = std::numeric_limits<double>::infinity();
            check(refusal({"cube-1", "opacity", {}, -infinite, Time{0}}) == "A value must be a finite number.",
                    "an infinite value");
            // The checks run in the order of their reasons.
            check(refusal({"gone", "count", {"w"}, std::nan(""), Time{time_limit + 1}, "missing"}) ==
                    "The object does not exist.", "first reason");
            check(refusal({"cube-1", "count", {"w"}, std::nan(""), Time{time_limit + 1}, "missing"}) ==
                    "The property cannot be animated.", "second reason");
            check(refusal({"cube-1", "opacity", {"w"}, std::nan(""), Time{time_limit + 1}, "missing"}) ==
                    "The component does not fit the property.", "third reason");
            check(refusal({"cube-1", "opacity", {}, std::nan(""), Time{time_limit + 1}, "missing"}) ==
                    "A value must be a finite number.", "fourth reason");
            check(refusal({"cube-1", "opacity", {}, 2.0, Time{-time_limit - 1}, "missing"}) ==
                    "A time must lie within about 74 days of zero.", "fifth reason");
            for (const auto* sequence : {"missing", "cube-1"})
                check(refusal({"cube-1", "opacity", {}, 2.0, Time{0}, sequence}) == "The sequence does not exist.",
                        "a sequence that does not exist");
            // A sequence below another object is not one of the document's sequences.
            document.apply(Change().create_child("cube-1", "nested", sequence_type));
            check(refusal({"cube-1", "opacity", {}, 2.0, Time{0}, "nested"}) == "The sequence does not exist.",
                    "a nested sequence");
            // A non-finite number in a component that is not keyed does not matter.
            Transform partly;
            partly.scale.z = std::nan("");
            check(key_property(document, {"cube-1", "transform", {"translation.x"}, partly, Time{0}}).refusal.empty(),
                    "an unkeyed component was checked");
        }},
        {"key_property_creates_ids_by_type_and_number", [] {
            Document document;
            // Two objects, so numbers start at 3, and clip-3 is taken, so the clip probes on to clip-4.
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}).create("clip-3", "marker"));
            const KeyRequest request{"cube-1", "transform", {"translation.x", "scale.y", "translation.x"}, Transform{},
                    Time{0}};
            {
                // A pure function of the document: two calls give one result.
                Document a(document), b(document);
                a.apply(key_property(document, request).change);
                b.apply(key_property(document, request).change);
                check(same_document(a, b), "two calls gave different changes");
            }
            key(document, request);
            const auto is = [&](const char* id, const char* type, const char* parent) {
                return document.contains(id) && document.type(id) == type && document.parent(id) == parent;
            };
            check(is("sequence-3", sequence_type, "") && is("track-3", track_type, "sequence-3") &&
                    is("clip-4", clip_type, "track-3") && is("channel-3", channel_type, "clip-4") &&
                    is("channel-4", channel_type, "clip-4") && is("key-3", key_type, "channel-3") &&
                    is("key-4", key_type, "channel-4") && document.size() == 9, "the IDs do not follow type-N");
            // Blender's defaults: frames 1 to 250 at 24 fps. The key at 0 lies before the range, so the clip starts
            // there and reaches the range's end.
            const auto first_frame = *frame_time(1, {24, 1}), frames_250 = *frame_time(250, {24, 1});
            check(document.properties("sequence-3") == Properties{{"name", std::string("Sequence 1")},
                    {frame_rate_numerator_property, std::int64_t(24)}, {frame_rate_denominator_property,
                    std::int64_t(1)}, {start_property, first_frame}, {duration_property, frames_250}}, "the sequence");
            check(document.properties("track-3") == Properties{{"name", std::string("Track 1")},
                    {kind_property, std::string(animation_track_kind)}, {mute_property, false}}, "the track");
            check(document.properties("clip-4") == Properties{{"name", std::string("Clip 1")},
                    {start_property, Time{0}}, {duration_property, frame(251)}, {offset_property, Time{0}}},
                    "the clip");
            check(document.properties("channel-4") == channel_of("cube-1", "scale.y"), "the channel");
            check(document.properties("key-4") == Properties{{time_property, Time{0}}, {value_property, 1.0},
                    {interpolation_property, std::string("bezier")}}, "the key");
        }},
        {"key_property_round_trips_through_the_index_and_the_view", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}, {"color", DocumentColor{}},
                    {"pivot", Vec3{}}, {"opacity", 1.0}}));
            const char* const properties[] = {"opacity", "pivot", "transform", "color"};
            const auto values = animatable_samples();
            const auto time = *frame_time(30, {24, 1});
            for (std::size_t i = 0; i < values.size(); ++i)
                key(document, {"cube-1", properties[i], {}, values[i], time});
            check(of_type(document, sequence_type).size() == 1 && of_type(document, track_type).size() == 1 &&
                    of_type(document, clip_type).size() == 1 && of_type(document, channel_type).size() == 17,
                    "one clip holds a channel per component");
            auto index = std::make_shared<AnimationIndex>(document, document.roots().back());
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            view.set_time(time);
            for (std::size_t i = 0; i < values.size(); ++i) {
                check(*view.get("cube-1", properties[i]) == values[i], "the view does not show the keyed value");
                for (const auto& component : components(values[i]))
                    check(view.state("cube-1", properties[i], component) == PropertyState::Keyed, "not keyed");
            }
            key(document, {"cube-1", "opacity", {}, 3.5, *frame_time(60, {24, 1}), "", Interpolation::Constant});
            view.set_time(*frame_time(45, {24, 1}));
            check(std::get<double>(*view.get("cube-1", "opacity")) == 2.5, "the earlier key's linear segment");
            check(view.state("cube-1", "opacity") == PropertyState::Animated, "between keys");
            // Only the listed component is keyed; the others keep their channels' values.
            key(document, {"cube-1", "pivot", {"y"}, Vec3{100, 200, 300}, time});
            view.set_time(time);
            check(std::get<Vec3>(*view.get("cube-1", "pivot")) == Vec3{1, 200, 3}, "only y was keyed");
            // Undo restores the document exactly.
            const Document before(document);
            const auto inverse = document.apply(key_property(document, {"cube-1", "color", {"g"},
                    DocumentColor{0, 0.75, 0, 1}, *frame_time(-12, {24, 1})}).change);
            check(!same_document(document, before), "nothing was keyed");
            document.apply(inverse);
            check(same_document(document, before), "undo did not restore the document");
        }},
        {"key_property_extends_the_first_clip", [] {
            auto document = build();
            document.apply(Change().set("sequence-1", start_property, Time{0})
                    .set("sequence-1", duration_property, Time{1000}));
            const auto count = document.size();
            const auto clip = [&](const char* id) {
                return std::make_tuple(std::get<Time>(*document.get(id, start_property)).flicks,
                        std::get<Time>(*document.get(id, duration_property)).flicks,
                        std::get<Time>(*document.get(id, offset_property)).flicks);
            };
            const auto x = [&](std::int64_t time) {
                AnimationIndex index(document, "sequence-1");
                Recorder out;
                index.evaluate(Time{time}, out);
                return out.x("cube-1");
            };
            // After the clip it grows to cover the time, and the key goes into channel-1.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(50), Time{1500}});
            check(document.size() == count + 1 && clip("clip-1") == std::make_tuple(0, 1501, 0), "grown forward");
            // Before it, the clip starts earlier and its offset keeps the other keys where they were.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(-20), Time{-200}});
            check(document.size() == count + 2 && clip("clip-1") == std::make_tuple(-200, 1701, -200), "grown back");
            check(x(-200) == -20 && x(0) == 0 && x(50) == 5 && x(800) == 30 && x(1500) == 50, "the keys moved");
            // Between two clips the earlier one grows; inside a clip that clip takes the key; after every clip the
            // last one grows.
            document.apply(Change().create_child("track-1", "clip-2", clip_type, clip_at(3000, 1000, 500)));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(7), Time{2000}});
            check(clip("clip-1") == std::make_tuple(-200, 2201, -200) && clip("clip-2") == std::make_tuple(3000, 1000,
                    500), "the earlier clip did not grow");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(9), Time{3500}});
            const auto channels = children_of_type(document, "clip-2", channel_type);
            check(channels.size() == 1 && clip("clip-2") == std::make_tuple(3000, 1000, 500), "the active clip");
            check(std::get<Time>(*document.get(document.children(channels[0])[0], time_property)) == Time{1000},
                    "the key's content time");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(11), Time{5000}});
            check(clip("clip-2") == std::make_tuple(3000, 2001, 500), "the last clip did not grow");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(1), Time{-900}});
            check(clip("clip-1") == std::make_tuple(-900, 2901, -900), "the first clip did not grow back");
            check(x(-900) == 1 && x(2000) == 7 && x(3500) == 9 && x(5000) == 11 && x(1500) == 50, "a key was lost");
        }},
        {"key_property_grows_a_clip_to_the_sequence_end_or_the_next_clip", [] {
            const auto frame = [](std::int64_t number) { return *frame_time(number, {24, 1}); };
            // sequence-1 from 0 to 240 frames; clip-1 from 0 to 100 frames drives translation.x 0 -> 0, 50 -> 5.
            const auto make = [&] {
                Document document;
                document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                        .create("sequence-1", sequence_type, {{start_property, Time{0}},
                                {duration_property, frame(240)}})
                        .create_child("sequence-1", "track-1", track_type)
                        .create_child("track-1", "clip-1", clip_type, clip_at(0, frame(100).flicks))
                        .create_child("clip-1", "channel-1", channel_type, channel_of("cube-1", "translation.x"))
                        .create_child("channel-1", "key-1", key_type, key_at(0, 0))
                        .create_child("channel-1", "key-2", key_type, key_at(frame(50).flicks, 5)));
                return document;
            };
            const auto sample = [](const Document& document, Time time) {
                AnimationIndex index(document, "sequence-1");
                Recorder out;
                index.evaluate(time, out);
                return out.x("cube-1");
            };
            auto document = make();
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(9), frame(150)});
            check(std::get<Time>(*document.get("clip-1", duration_property)) == frame(240),
                    "not to the sequence's end");
            for (const std::int64_t number : {150, 151, 200, 239})
                check(sample(document, frame(number)) == 9, "the key's value does not hold to the end");
            check(sample(document, frame(50)) == 5 && std::isnan(sample(document, frame(240))), "outside the key");
            // A clip that starts at frame 200 stops the growth there.
            auto stopped = make();
            stopped.apply(Change().create_child("track-1", "clip-2", clip_type, clip_at(frame(200).flicks,
                    frame(40).flicks)));
            key(stopped, {"cube-1", "transform", {"translation.x"}, at_x(9), frame(150)});
            check(std::get<Time>(*stopped.get("clip-1", duration_property)) == frame(200), "grew into the next clip");
            check(sample(stopped, frame(199)) == 9 && std::isnan(sample(stopped, frame(200))), "the next clip");
            // y lives in clip-1 before the time and z in clip-2 after it, on one track. One clip holds the time for
            // both: clip-1 grows up to clip-2, and z gets a channel there instead of clip-2 growing back over it.
            auto split = make();
            split.apply(Change().create_child("track-1", "clip-2", clip_type, clip_at(frame(200).flicks,
                    frame(40).flicks))
                    .create_child("clip-2", "z-2", channel_type, channel_of("cube-1", "translation.z"))
                    .create_child("z-2", "z-2-key", key_type, key_at(0, 4))
                    .create_child("clip-1", "y-1", channel_type, channel_of("cube-1", "translation.y"))
                    .create_child("y-1", "y-1-key", key_type, key_at(0, 3)));
            Transform both;
            both.translation = {0, 6, 7};
            key(split, {"cube-1", "transform", {"translation.y", "translation.z"}, both, frame(150)});
            AnimationIndex index(split, "sequence-1");
            Recorder out;
            index.evaluate(frame(150), out);
            const auto shown = std::get<Transform>(out.last("cube-1")->value).translation;
            check(shown.y == 6 && shown.z == 7 && std::get<Time>(*split.get("clip-2", start_property)) == frame(200) &&
                    std::get<Time>(*split.get("clip-1", duration_property)) == frame(200), "two clips held the time");
        }},
        {"key_property_places_components_whatever_their_order", [] {
            // track-1, the last track, has no clip at frame 150: clip-1 ends at frame 100 and clip-2 starts at frame
            // 200. One component's channel lies in clip-1 and the other's in clip-2, either way round.
            const auto frame = [](std::int64_t number) { return *frame_time(number, {24, 1}); };
            const auto make = [&](const char* early, const char* late) {
                Document document;
                document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                        .create("sequence-1", sequence_type, {{start_property, Time{0}},
                                {duration_property, frame(240)}})
                        .create_child("sequence-1", "track-1", track_type)
                        .create_child("track-1", "clip-1", clip_type, clip_at(0, frame(100).flicks))
                        .create_child("clip-1", "early", channel_type, channel_of("cube-1", early))
                        .create_child("early", "early-key", key_type, key_at(0, 1))
                        .create_child("track-1", "clip-2", clip_type, clip_at(frame(200).flicks, frame(40).flicks))
                        .create_child("clip-2", "late", channel_type, channel_of("cube-1", late))
                        .create_child("late", "late-key", key_type, key_at(0, 2)));
                return document;
            };
            Transform moved;
            moved.translation = {8, 9, 0};
            std::vector<Document> keyed;
            for (const auto& [early, late] : {std::make_pair("translation.x", "translation.y"),
                    std::make_pair("translation.y", "translation.x")}) {
                auto forward = make(early, late), backward = make(early, late);
                key(forward, {"cube-1", "transform", {"translation.x", "translation.y"}, moved, frame(150)});
                key(backward, {"cube-1", "transform", {"translation.y", "translation.x"}, moved, frame(150)});
                check(same_document(forward, backward), "the order of the components changed the placement");
                // The clip that ends last before the time holds it for both: clip-1 grows up to clip-2, and the
                // component whose channel lies in clip-2 gets a new channel in clip-1.
                check(std::get<Time>(*forward.get("clip-1", duration_property)) == frame(200) &&
                        std::get<Time>(*forward.get("clip-2", start_property)) == frame(200) &&
                        forward.children("early").size() == 2 && forward.children("late").size() == 1 &&
                        children_of_type(forward, "clip-1", channel_type).size() == 2,
                        "the nearest clip before the time did not hold it for every component");
                keyed.push_back(std::move(forward));
                keyed.push_back(std::move(backward));
            }
            for (const auto* document : {&keyed[0], &keyed[1], &keyed[2], &keyed[3]}) {
                AnimationIndex index(*document, "sequence-1");
                Recorder out;
                index.evaluate(frame(150), out);
                const auto shown = std::get<Transform>(out.last("cube-1")->value).translation;
                check(same_bits(shown.x, 8) && same_bits(shown.y, 9), "a keyed component does not evaluate exactly");
                EvaluatedView view(*document);
                auto shared = std::make_shared<AnimationIndex>(*document, "sequence-1");
                view.add_provider(animation_provider(shared));
                view.set_time(frame(150));
                const auto viewed = std::get<Transform>(*view.get("cube-1", "transform")).translation;
                check(same_bits(viewed.x, 8) && same_bits(viewed.y, 9), "the view does not show the keyed values");
            }
        }},
        {"key_property_keys_beside_overlapping_clips", [] {
            // Every arrangement of three clips on the grid 0, 10, ..., 50 of the last track in which two of them
            // overlap, keyed at every time from -5 to 55. Hand-edited overlaps never block a key: every request keys
            // each component exactly, and none refuses or throws.
            int arrangements = 0, refused = 0;
            for (int a = 0; a < 5; ++a)
                for (int b = a + 1; b <= 5; ++b)
                    for (int c = 0; c < 5; ++c)
                        for (int d = c + 1; d <= 5; ++d)
                            for (int e = 0; e < 5; ++e)
                                for (int f = e + 1; f <= 5; ++f) {
                                    if (!((c < b && a < d) || (e < d && c < f) || (e < b && a < f))) continue;
                                    ++arrangements;
                                    for (std::int64_t time = -5; time <= 55; time += 10) {
                                        Document document;
                                        document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                                                .create("sequence-1", sequence_type, {{start_property, Time{0}},
                                                        {duration_property, Time{50}}})
                                                .create_child("sequence-1", "track-1", track_type)
                                                .create_child("track-1", "clip-a", clip_type,
                                                        clip_at(a * 10, (b - a) * 10))
                                                .create_child("clip-a", "x-a", channel_type,
                                                        channel_of("cube-1", "translation.x"))
                                                .create_child("x-a", "x-a-key", key_type, key_at(0, 1))
                                                .create_child("track-1", "clip-b", clip_type,
                                                        clip_at(c * 10, (d - c) * 10))
                                                .create_child("clip-b", "y-b", channel_type,
                                                        channel_of("cube-1", "translation.y"))
                                                .create_child("y-b", "y-b-key", key_type, key_at(0, 2))
                                                .create_child("track-1", "clip-c", clip_type,
                                                        clip_at(e * 10, (f - e) * 10)));
                                        Transform moved;
                                        moved.translation = {7, 8, 9};
                                        const auto edit = key_property(document, {"cube-1", "transform",
                                                {"translation.x", "translation.y", "translation.z"}, moved,
                                                Time{time}});
                                        if (!edit.refusal.empty()) {
                                            check(edit.change.empty(), "a refusal carried a change");
                                            ++refused;
                                            continue;
                                        }
                                        document.apply(edit.change);
                                        AnimationIndex index(document, "sequence-1");
                                        Recorder out;
                                        index.evaluate(Time{time}, out);
                                        check(std::get<Transform>(out.last("cube-1")->value).translation ==
                                                moved.translation, "a key beside overlapping clips is wrong");
                                    }
                                }
            check(arrangements > 1000 && refused == 0, "overlapping clips blocked a key");
        }},
        {"key_property_growth_lets_the_grown_clip_drive_its_other_channels", [] {
            // Track-1 drives y over the whole sequence; track-2's clip drives x and y for the first 100 frames.
            const auto frame = [](std::int64_t number) { return *frame_time(number, {24, 1}); };
            const auto make = [&] {
                Document document;
                document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                        .create("sequence-1", sequence_type, {{start_property, Time{0}},
                                {duration_property, frame(240)}})
                        .create_child("sequence-1", "track-1", track_type)
                        .create_child("track-1", "clip-1", clip_type, clip_at(0, frame(240).flicks))
                        .create_child("clip-1", "y-1", channel_type, channel_of("cube-1", "translation.y"))
                        .create_child("y-1", "y-1-key", key_type, key_at(0, 1))
                        .create_child("sequence-1", "track-2", track_type)
                        .create_child("track-2", "clip-2", clip_type, clip_at(0, frame(100).flicks))
                        .create_child("clip-2", "x-2", channel_type, channel_of("cube-1", "translation.x"))
                        .create_child("x-2", "x-2-key", key_type, key_at(0, 2))
                        .create_child("clip-2", "y-2", channel_type, channel_of("cube-1", "translation.y"))
                        .create_child("y-2", "y-2-key", key_type, key_at(0, 5)));
                return document;
            };
            const auto at_150 = [&](const Document& document) {
                AnimationIndex index(document, "sequence-1");
                Recorder out;
                index.evaluate(frame(150), out);
                return std::get<Transform>(out.last("cube-1")->value).translation;
            };
            auto document = make();
            check(at_150(document) == Vec3{0, 1, 0}, "before the key");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(8), frame(150)});
            // x went to its own channel on track-2, whose grown clip now also drives y over track-1's.
            check(document.children("x-2").size() == 2 && at_150(document) == Vec3{8, 5, 0},
                    "the grown clip's side effect");
            // Keying y and x together: x grows track-2's clip, so y's key goes to track-2's y channel, which wins.
            auto both = make();
            Transform moved;
            moved.translation = {8, 9, 0};
            key(both, {"cube-1", "transform", {"translation.y", "translation.x"}, moved, frame(150)});
            check(both.children("y-2").size() == 2 && both.children("y-1").size() == 1 && at_150(both) == Vec3{8, 9, 0},
                    "a key went to a channel that the grown clip overrides");
        }},
        {"key_property_keys_the_channel_that_drives_the_value", [] {
            auto document = build();
            // An unmuted, empty track-2 after track-1, which drives x with 0 -> 0 and 100 -> 10.
            document.apply(Change().create_child("sequence-1", "track-2", track_type, {{mute_property, false}}));
            const auto count = document.size();
            const auto sample = [&](std::int64_t time) {
                AnimationIndex index(document, "sequence-1");
                Recorder out;
                index.evaluate(Time{time}, out);
                return std::get<Transform>(out.last("cube-1")->value).translation;
            };
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(70), Time{50}});
            check(document.size() == count + 1 && document.children("channel-1").size() == 3,
                    "the key did not go to the channel that drives x");
            check(sample(0).x == 0 && sample(50).x == 70 && sample(100).x == 10, "the curve was flattened");
            // (a) A later track that drives the component wins, so it gets the key.
            document.apply(Change().create_child("sequence-1", "track-3", track_type)
                    .create_child("track-3", "clip-3", clip_type, clip_at(0, 1000))
                    .create_child("clip-3", "channel-3", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-3", "key-3", key_type, key_at(0, 5)));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(40), Time{30}});
            check(document.children("channel-3").size() == 2 && document.children("channel-1").size() == 3 &&
                    sample(30).x == 40 && sample(0).x == 5, "the driving channel on the later track");
            // Within one clip the later of two channels writes, so it gets the key.
            document.apply(Change().create_child("clip-3", "channel-3b", channel_type,
                    channel_of("cube-1", "translation.x"))
                    .create_child("channel-3b", "key-3b", key_type, key_at(0, 6)));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(41), Time{30}});
            check(document.children("channel-3b").size() == 2 && document.children("channel-3").size() == 2 &&
                    sample(30).x == 41, "the later sibling channel");
            document.apply(Change().remove("track-3"));
            // (b) A channel whose clip is not active gets its clip grown; its keys keep their sequence times.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(-20), Time{-200}});
            check(document.children("channel-1").size() == 4 && document.size() == count + 2 &&
                    std::get<Time>(*document.get("clip-1", start_property)) == Time{-200}, "the clip did not grow");
            check(sample(-200).x == -20 && sample(0).x == 0 && sample(50).x == 70 && sample(100).x == 10,
                    "the earlier keys moved");
            // (c) A component nobody animates goes to the last unmuted track.
            Transform lifted;
            lifted.translation.z = 3;
            key(document, {"cube-1", "transform", {"translation.z"}, lifted, Time{50}});
            const auto clips = children_of_type(document, "track-2", clip_type);
            check(clips.size() == 1 && children_of_type(document, clips[0], channel_type).size() == 1 &&
                    sample(50) == Vec3{70, 0, 3}, "the new component's channel");
            // One request keys x on track-1 and y on track-2, each on its own track, in one change.
            document.apply(Change().create_child(clips[0], "y-2", channel_type, channel_of("cube-1", "translation.y"))
                    .create_child("y-2", "y-2-key", key_type, key_at(0, 1)));
            Transform both;
            both.translation = {60, 6, 0};
            const auto before = document.size();
            const auto edit = key_property(document, {"cube-1", "transform", {"translation.x", "translation.y"}, both,
                    Time{20}});
            check(edit.refusal.empty(), "refused");
            document.apply(edit.change);
            check(document.size() == before + 2 && document.children("channel-1").size() == 5 &&
                    document.children("y-2").size() == 2 && sample(20) == Vec3{60, 6, 3}, "each on its own track");
            // With every animation track muted, a new track takes it.
            document.apply(Change().set("track-1", mute_property, true).set("track-2", mute_property, true));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(90), Time{50}});
            check(of_type(document, track_type).size() == 3 && sample(50) == Vec3{90, 0, 0}, "a new track");
            // A muted or video track is never keyed.
            document.apply(Change().create_child("sequence-1", "track-v", track_type,
                    {{kind_property, std::string("video")}}));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(91), Time{50}});
            check(children_of_type(document, "track-v", clip_type).empty() && sample(50).x == 91, "a video track");
            // The first root sequence is the default; another one is keyed by name.
            document.apply(Change().create("sequence-9", sequence_type));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(5), Time{0}, "sequence-9"});
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(6), Time{0}});
            check(children_of_type(document, "sequence-9", track_type).size() == 1 &&
                    of_type(document, track_type).size() == 5, "the sequences");
            AnimationIndex nine(document, "sequence-9");
            Recorder out;
            nine.evaluate(Time{0}, out);
            check(out.x("cube-1") == 5, "the named sequence");
        }},
        {"key_property_replaces_every_readable_key_at_the_time", [] {
            auto document = build();
            document.apply(Change().create_child("channel-1", "key-3", key_type, {{time_property, Time{100}},
                    {value_property, 20.0}, {interpolation_property, std::string("constant")}})
                    .create_child("channel-1", "key-4", key_type, {{time_property, Time{200}}, {value_property, 1.0},
                    {left_value_property, std::nan("")}}));
            const auto count = document.size();
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(30), Time{100}});
            check(document.size() == count && std::get<double>(*document.get("key-2", value_property)) == 30 &&
                    std::get<double>(*document.get("key-3", value_property)) == 30, "keys at the time");
            check(std::get<std::string>(*document.get("key-3", interpolation_property)) == "constant",
                    "a replaced key lost its interpolation");
            // key-4 is one the index skips, so a new key stands beside it.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(40), Time{200}});
            check(document.size() == count + 1 && std::get<double>(*document.get("key-4", value_property)) == 1,
                    "a skipped key was reused");
            AnimationIndex index(document, "sequence-1");
            for (const auto& [time, x] : std::vector<std::pair<std::int64_t, double>>{{50, 15}, {100, 30}, {150, 30},
                    {200, 40}}) {
                Recorder out;
                index.evaluate(Time{time}, out);
                check(out.x("cube-1") == x, "the replaced keys evaluate wrongly");
            }
        }},
        {"key_property_refuses_times_its_clip_cannot_reach", [] {
            auto document = build();
            const auto refusal = [&](std::int64_t time) {
                return key_property(document, {"cube-1", "transform", {"translation.x"}, Transform{},
                        Time{time}}).refusal;
            };
            const std::string beyond = "A time must lie within about 74 days of zero.";
            // A clip active at time_limit would end beyond it, and so would one that grows from 0 to -time_limit.
            check(refusal(time_limit) == beyond && refusal(-time_limit) == beyond, "a clip beyond the limit");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(3), Time{time_limit - 5}});
            check(std::get<Time>(*document.get("clip-1", duration_property)) == Time{time_limit - 4}, "near the limit");
            check(refusal(-10) == beyond, "a clip whose duration would pass the limit");
            // A content time beyond the limit.
            document.apply(Change().set("clip-1", duration_property, Time{1000})
                    .set("clip-1", offset_property, Time{time_limit - 10}));
            check(refusal(20) == beyond && refusal(5).empty(), "a content time beyond the limit");
        }},
        {"key_property_round_trips_and_undoes_at_random", [] {
            std::mt19937 random(1);
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}, {"color", DocumentColor{}},
                    {"pivot", Vec3{}}, {"opacity", 1.0}}).create("cube-2", "cube", {{"transform", Transform{}}}));
            auto index = std::make_shared<AnimationIndex>(document, "");
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            const char* const properties[] = {"transform", "color", "pivot", "opacity"};
            const Interpolation interpolations[] = {Interpolation::Constant, Interpolation::Linear,
                    Interpolation::Bezier};
            std::vector<Change> undo;
            int undone = 0;
            for (int round = 0; round < 400; ++round) {
                // Now and then mute or unmute a track, or add one with a clip of its own.
                const auto tracks = of_type(document, track_type);
                if (!tracks.empty() && random() % 8 == 0) {
                    const auto track = tracks[random() % tracks.size()];
                    undo.push_back(document.apply(Change().set(track, mute_property,
                            !std::get<bool>(*document.get(track, mute_property)))));
                } else if (!tracks.empty() && random() % 12 == 0) {
                    const auto start = *frame_time(std::int64_t(random() % 300) - 50, {24, 1});
                    undo.push_back(document.apply(Change().create_child(std::string(document.parent(tracks[0])),
                            "extra-track-" + std::to_string(round), track_type, {{mute_property, false}})
                            .create_child("extra-track-" + std::to_string(round), "extra-clip-" +
                            std::to_string(round), clip_type, clip_at(start.flicks, 24 * 29'400'000))));
                }
                KeyRequest request;
                request.object = random() % 3 ? "cube-1" : "cube-2";
                request.property = request.object == "cube-2" ? "transform" : properties[random() % 4];
                view.set_time(*frame_time(std::int64_t(random() % 400) - 80, {24, 1}));
                request.time = random() % 6 ? view.time() : Time{std::int64_t(random()) - 2'000'000'000};
                request.value = *view.get(request.object, request.property);
                for (const auto& component : components(request.value))
                    if (random() % 3 == 0) request.components.push_back(component);
                for (const auto& component : request.components.empty() ? components(request.value) :
                        request.components)
                    set_component(request.value, component, double(int(random() % 2001) - 1000) / 8);
                request.interpolation = interpolations[random() % 3];
                const Document before(document);
                const auto edit = key_property(document, request);
                check(edit.refusal.empty(), "a valid request was refused");
                undo.push_back(document.apply(edit.change));
                for (const auto& root : document.roots())
                    if (document.type(root) == sequence_type) {
                        index->set_sequence(root);
                        break;
                    }
                view.set_time(request.time);
                Recorder out;
                index->evaluate(request.time, out);
                const auto* indexed = out.last(request.object, request.property);
                check(indexed != nullptr, "the index does not drive the keyed property");
                for (const auto& component : request.components.empty() ? components(request.value) :
                        request.components) {
                    const auto expected = *component_value(request.value, component);
                    check(same_bits(*component_value(indexed->value, component), expected),
                            "the index does not give the keyed value");
                    check(same_bits(*component_value(*view.get(request.object, request.property), component),
                            expected), "the view does not show the keyed value");
                    check(view.state(request.object, request.property, component) == PropertyState::Keyed,
                            "the component is not keyed");
                }
                if (random() % 4 == 0) {
                    document.apply(undo.back());
                    undo.pop_back();
                    check(same_document(document, before), "undo did not restore the document");
                    ++undone;
                }
            }
            check(undone > 50 && of_type(document, track_type).size() > 3, "the rounds did too little");
            while (!undo.empty()) {
                document.apply(undo.back());
                undo.pop_back();
            }
            check(document.size() == 2, "undoing every round left objects behind");
        }},
        {"new_animation_objects_are_named_per_type", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                    .create("cube-2", "cube", {{"transform", Transform{}}}));
            const auto first = key_property(document, {"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}});
            const auto undo = document.apply(first.change);
            // The IDs still probe from the document's size + 1.
            check(name(document, "sequence-3") == "Sequence 1" && name(document, "track-3") == "Track 1" &&
                    name(document, "clip-3") == "Clip 1", "names counted the document's size");
            // Undo, redo, then create again: the new objects never take an ID or a name of the redone ones.
            const auto redo = document.apply(undo);
            check(document.size() == 2, "undo");
            document.apply(redo);
            check(name(document, "sequence-3") == "Sequence 1" && document.size() == 7, "redo");
            document.apply(Change().set("track-3", mute_property, true));
            key(document, {"cube-2", "transform", {"translation.x"}, Transform{}, Time{0}});
            auto tracks = children_of_type(document, "sequence-3", track_type);
            check(tracks.size() == 2 && tracks[0] == "track-3" && name(document, tracks[1]) == "Track 2",
                    "a second track beside a muted one");
            auto clips = children_of_type(document, tracks[1], clip_type);
            check(clips.size() == 1 && name(document, clips[0]) == "Clip 1", "the second track's clip");
            check(of_type(document, sequence_type).size() == 1 && document.size() == 11, "the new objects");
            // A name one of the siblings already has is stepped past.
            document.apply(Change().set(tracks[1], mute_property, true).set("track-3", "name", std::string("Track 3")));
            key(document, {"cube-2", "transform", {"translation.y"}, Transform{}, Time{0}});
            tracks = children_of_type(document, "sequence-3", track_type);
            check(tracks.size() == 3 && name(document, tracks[2]) == "Track 4", "a name in use was given again");
            // A clip counts its track's clips, even those the index cannot read.
            document.apply(Change().create_child(tracks[2], "broken-clip", clip_type, clip_at(0, 0))
                    .set(tracks[2], mute_property, false).set("track-3", mute_property, true)
                    .set(tracks[1], mute_property, true));
            document.apply(Change().remove(children_of_type(document, tracks[2], clip_type)[0]));
            key(document, {"cube-1", "transform", {"scale.x"}, Transform{}, Time{0}});
            clips = children_of_type(document, tracks[2], clip_type);
            check(clips.size() == 2 && clips[0] == "broken-clip" && name(document, clips[1]) == "Clip 2",
                    "a clip beside an unreadable one");
            // Every created ID is new, so no create collided with an object that existed.
            std::vector<std::string> ids = document.objects();
            std::sort(ids.begin(), ids.end());
            check(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "two objects share an ID");
        }},
        {"time_at_rounds_to_the_nearest_flick", [] {
            check(time_at(24, {24, 1}) == Time{flicks_per_second} &&
                    time_at(-1, {24, 1}) == Time{-flicks_per_second / 24}, "whole frames");
            check(*time_at(0.5, {30000, 1001}) == Time{11'771'760}, "an inexact half frame did not round");
            check(!time_at(std::nan(""), {24, 1}) && !time_at(1, {0, 1}) && !time_at(1e20, {24, 1}), "invalid input");
            const auto infinite = std::numeric_limits<double>::infinity();
            check(!time_at(infinite, {24, 1}) && !time_at(-infinite, {24, 1}) && !time_at(1, {24, 0}) &&
                    !time_at(1, {-24, 1}) && !time_at(1, {24, -1}), "more invalid input");
            // Every whole frame of a common rate gives frame_time(), up to the limit and not past it.
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                for (const auto number : sample_frames(rate, common_frame_flicks[i]))
                    check(time_at(double(number), rate) == frame_time(number, rate), "a whole frame");
                const auto last = time_limit / common_frame_flicks[i];
                check(!time_at(double(last + 1), rate) && !time_at(-double(last + 1), rate), "past the limit");
            }
            // 11 fps: 64,145,454.5... flicks per frame.
            check(time_at(1, {11, 1}) == Time{64'145'455} && time_at(2, {11, 1}) == Time{128'290'909} &&
                    time_at(-1, {11, 1}) == Time{-64'145'455}, "an inexact rate");
            // Half a flick per frame: halves round away from zero.
            const FrameRate halves{2 * flicks_per_second, 1};
            check(time_at(1, halves) == Time{1} && time_at(3, halves) == Time{2} && time_at(-1, halves) == Time{-1} &&
                    time_at(-3, halves) == Time{-2} && time_at(2, halves) == Time{1}, "ties");
            // One flick per frame reaches the limit exactly.
            const FrameRate flicks{flicks_per_second, 1};
            const auto limit = double(time_limit);
            check(time_at(limit, flicks) == Time{time_limit} && time_at(-limit, flicks) == Time{-time_limit} &&
                    !time_at(limit + 1, flicks) && !time_at(-limit - 1, flicks), "the limit");
            check(time_at(2 * limit, halves) == Time{time_limit} && !time_at(2 * limit + 2, halves) &&
                    time_at(2 * limit - 1, halves) == Time{time_limit}, "the limit at half a flick per frame");
            // Products far beyond 64 bits stay exact.
            const FrameRate slowest{1, int64_max}, fastest{int64_max, 1};
            check(time_at(std::ldexp(1.0, -60), slowest) == Time{8 * flicks_per_second}, "a huge frame length");
            check(!time_at(1, slowest) && !time_at(std::ldexp(1.0, -20), slowest), "a huge frame length's limit");
            check(time_at(std::ldexp(1.0, 40), fastest) == Time{84} && time_at(1e6, fastest) == Time{0},
                    "a tiny frame length");
            check(time_at(1, {int64_max, int64_max}) == Time{flicks_per_second} &&
                    time_at(-2.5, {int64_max, int64_max}) == Time{-flicks_per_second * 5 / 2}, "large equal parts");
            check(time_at(0.1, {1, 1}) == Time{70'560'000}, "a tenth of a second");
            // Zeros and the smallest numbers.
            const auto tiny = std::numeric_limits<double>::denorm_min();
            check(time_at(0, {24, 1}) == Time{0} && time_at(-0.0, {24, 1}) == Time{0} &&
                    time_at(tiny, {24, 1}) == Time{0} && time_at(-tiny, slowest) == Time{0}, "zeros");
        }},
        {"time_at_stays_exact_where_doubles_round", [] {
            // At 11 fps a frame lasts 64,145,454 and 6/11 flicks, which no double holds, so near the limit a product of
            // doubles misses the nearest flick. The expected times are exact integer quotients, rounded half up.
            const FrameRate eleven{11, 1};
            const auto last = time_limit * 11 / flicks_per_second;
            for (auto number = last - 20000; number < last; ++number) {
                const auto whole = (2 * number * flicks_per_second + 11) / 22;
                const auto half = ((2 * number + 1) * flicks_per_second + 11) / 22;
                check(time_at(double(number), eleven) == Time{whole} &&
                        time_at(-double(number), eleven) == Time{-whole}, "a whole frame missed its flick");
                check(time_at(double(number) + 0.5, eleven) == Time{half} &&
                        time_at(-double(number) - 0.5, eleven) == Time{-half}, "a half frame missed its flick");
            }
            check(time_at(double(last), eleven) && !time_at(double(last + 1), eleven), "the last frame");
        }},
        {"value_and_animates_read_one_sequence", [] {
            Document document;
            Transform stored;
            stored.translation = {1, 2, 3};
            // A muted track, a video track, a key beyond the limit, and another sequence: none animates cube-1.
            document.apply(Change().create("cube-1", "cube", {{"transform", stored}, {"name", std::string("A")}})
                    .create("sequence-1", sequence_type)
                    .create_child("sequence-1", "track-m", track_type, {{mute_property, true}})
                    .create_child("track-m", "clip-m", clip_type, clip_at(0, 1000))
                    .create_child("clip-m", "channel-m", channel_type, channel_of("cube-1", "translation.y"))
                    .create_child("channel-m", "key-m", key_type, key_at(0, 9))
                    .create_child("sequence-1", "track-v", track_type, {{kind_property, std::string("video")}})
                    .create_child("track-v", "clip-v", clip_type, clip_at(0, 1000))
                    .create_child("clip-v", "channel-v", channel_type, channel_of("cube-1", "scale.x"))
                    .create_child("channel-v", "key-v", key_type, key_at(0, 9))
                    .create_child("sequence-1", "track-1", track_type)
                    .create_child("track-1", "clip-1", clip_type, clip_at(0, 1000))
                    .create_child("clip-1", "channel-u", channel_type, channel_of("cube-1", "rotation_degrees.x"))
                    .create_child("channel-u", "key-u", key_type, key_at(time_limit + 1, 9))
                    .create_child("clip-1", "channel-w", channel_type, channel_of("cube-1", "w"))
                    .create_child("channel-w", "key-w", key_type, key_at(0, 9))
                    .create("sequence-2", sequence_type)
                    .create_child("sequence-2", "track-2", track_type)
                    .create_child("track-2", "clip-2", clip_type, clip_at(0, 1000))
                    .create_child("clip-2", "channel-2", channel_type, channel_of("cube-1", "translation.z"))
                    .create_child("channel-2", "key-2", key_type, key_at(0, 9)));
            AnimationIndex index(document, "sequence-1");
            check(!index.animates("cube-1", "transform", "translation.y"), "a muted channel animates");
            for (const auto* component : {"scale.x", "rotation_degrees.x", "translation.z", "translation.x", "w", ""})
                check(!index.animates("cube-1", "transform", component), "a channel that writes nothing animates");
            check(*index.value(Time{0}, "cube-1", "transform") == *document.get("cube-1", "transform"), "value");
            check(!index.value(Time{0}, "cube-1", "missing"), "a missing property has a value");
            check(!index.value(Time{0}, "gone", "transform") && !index.animates("gone", "transform", "translation.x"),
                    "an unknown object");
            check(*index.value(Time{0}, "cube-1", "name") == DocumentValue(std::string("A")), "a text property");
            // A key the index reads animates its component at every time, though its clip holds only some.
            document.apply(Change().create_child("channel-u", "key-r", key_type, key_at(500, 7)));
            check(index.animates("cube-1", "transform", "rotation_degrees.x") &&
                    !index.animates("cube-1", "transform", "rotation_degrees.y"), "a readable key");
            check(shown(index, Time{10}).rotation_degrees.x == 7 && shown(index, Time{1000}) == stored &&
                    shown(index, Time{-1}) == stored && shown(index, Time{int64_max}) == stored, "the clip's window");
            document.apply(Change().set("track-m", mute_property, false));
            check(index.animates("cube-1", "transform", "translation.y") && shown(index, Time{0}).translation.y == 9,
                    "unmuting");
            // evaluate()'s winners: a later track over an earlier one, and a later sibling within a clip.
            document.apply(Change().create_child("clip-1", "channel-y", channel_type, channel_of("cube-1",
                    "translation.y")).create_child("channel-y", "key-y", key_type, key_at(0, 4))
                    .create_child("clip-1", "channel-s1", channel_type, channel_of("cube-1", "scale.y"))
                    .create_child("channel-s1", "key-s1", key_type, key_at(0, 2))
                    .create_child("clip-1", "channel-s2", channel_type, channel_of("cube-1", "scale.y"))
                    .create_child("channel-s2", "key-s2", key_type, key_at(0, 3)));
            Recorder out;
            index.evaluate(Time{10}, out);
            check(shown(index, Time{10}).translation.y == 4 && shown(index, Time{10}).scale.y == 3 &&
                    *index.value(Time{10}, "cube-1", "transform") == out.last("cube-1")->value, "the winners");
            index.set_sequence("sequence-2");
            check(index.animates("cube-1", "transform", "translation.z") &&
                    !index.animates("cube-1", "transform", "translation.y") && shown(index, Time{0}).translation.z == 9,
                    "another sequence");
            index.set_sequence("");
            check(!index.animates("cube-1", "transform", "translation.z") && shown(index, Time{0}) == stored,
                    "no sequence");
        }},
        {"commit_keys_changed_animated_components_and_stores_the_rest", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            document.apply(key_property(document, {"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}})
                    .change);
            AnimationIndex index(document, document.roots().back());
            const auto at48 = *frame_time(48, {24, 1});
            Transform moved;
            moved.translation = {4, 5, 0};
            const Document before(document);
            const auto edit = commit_value(document, index, {"cube-1", "transform", moved, at48});
            check(edit.refusal.empty(), "refused");
            const auto inverse = document.apply(edit.change);
            const auto& stored = std::get<Transform>(*document.get("cube-1", "transform"));
            check(stored.translation.y == 5 && stored.translation.x == 0, "y was not stored, or x was");
            check(std::get<Transform>(*index.value(at48, "cube-1", "transform")).translation.x == 4, "x was not keyed");
            check(shown(index, at48) == moved, "the whole value is not the committed one");
            check(std::get<Transform>(*index.value(Time{0}, "cube-1", "transform")).translation.x == 0,
                    "the first key moved");
            check(of_type(document, key_type).size() == 2 && of_type(document, channel_type).size() == 1,
                    "y was keyed, or x got a channel of its own");
            document.apply(inverse);
            check(std::get<Transform>(*document.get("cube-1", "transform")) == Transform{}, "the inverse is not exact");
            check(same_document(document, before), "undo did not restore the document");
        }},
        {"commit_of_the_shown_value_changes_nothing", [] {
            auto document = keyed_cube();
            AnimationIndex index(document, first_sequence(document));
            check(shown(index, frame(24)).translation.x == 2, "the shown value at frame 24");
            // Between, on and beyond the keys, and outside the clip, where the stored value shows.
            for (const std::int64_t number : {24, 0, 48, 100, 300, -10}) {
                const auto at = frame(number);
                check(commit_value(document, index, {"cube-1", "transform", *index.value(at, "cube-1", "transform"),
                        at}).change.empty(), "an unchanged value changed the document");
            }
            // A change of one unanimated component writes only the stored value.
            auto moved = shown(index, frame(24));
            moved.scale.y = 3;
            const auto edit = commit_value(document, index, {"cube-1", "transform", moved, frame(24)});
            check(edit.change.edits().size() == 1 && edit.change.edits()[0].kind == Change::Kind::Set &&
                    edit.change.edits()[0].id == "cube-1", "more than the stored value changed");
            Transform expected;
            expected.scale.y = 3;
            check(std::get<Transform>(edit.change.edits()[0].value) == expected, "the stored write");
        }},
        {"commit_refuses_in_key_propertys_order", [] {
            auto document = keyed_cube();
            document.apply(Change().set("cube-1", "name", std::string("A")));
            AnimationIndex index(document, first_sequence(document));
            const auto refusal = [&](const Document& in, const AnimationIndex& by, const CommitRequest& request) {
                const auto edit = commit_value(in, by, request);
                check(edit.change.empty(), "a refusal came with a change");
                return edit.refusal;
            };
            const auto refused = [&](const CommitRequest& request) { return refusal(document, index, request); };
            check(refused({"gone", "transform", Transform{}, Time{0}}) == "The object does not exist.",
                    "missing object");
            check(refused({"cube-1", "name", std::string("B"), Time{0}}) == "The property cannot be animated.",
                    "text");
            check(refused({"cube-1", "missing", 1.0, Time{0}}) == "The property cannot be animated.", "missing");
            check(refused({"cube-1", "transform", DocumentColor{}, Time{0}}) ==
                    "The component does not fit the property.", "wrong type");
            // scale.z is not animated, and is checked all the same.
            Transform bad;
            bad.scale.z = std::nan("");
            check(refused({"cube-1", "transform", bad, Time{0}}) == "A value must be a finite number.", "NaN");
            bad.scale.z = -std::numeric_limits<double>::infinity();
            check(refused({"cube-1", "transform", bad, Time{0}}) == "A value must be a finite number.", "infinity");
            const char* beyond = "A time must lie within about 74 days of zero.";
            check(refused({"cube-1", "transform", Transform{}, Time{time_limit + 1}}) == beyond, "time");
            check(refused({"cube-1", "transform", Transform{}, Time{-time_limit - 1}}) == beyond, "negative time");
            check(refused({"cube-1", "transform", Transform{}, Time{int64_min}}) == beyond, "the smallest time");
            // In order, each check before the next.
            check(refused({"gone", "name", DocumentColor{}, Time{time_limit + 1}}) == "The object does not exist.",
                    "first reason");
            check(refused({"cube-1", "name", bad, Time{time_limit + 1}}) == "The property cannot be animated.",
                    "second reason");
            check(refused({"cube-1", "transform", DocumentColor{std::nan(""), 0, 0, 1}, Time{time_limit + 1}}) ==
                    "The component does not fit the property.", "third reason");
            check(refused({"cube-1", "transform", bad, Time{time_limit + 1}}) == "A value must be a finite number.",
                    "fourth reason");
            check(commit_value(document, index, {"cube-1", "transform", Transform{}, Time{time_limit}}).refusal
                    .empty(), "the limit itself was refused");
            // At the limit an unanimated change is stored, but no clip can grow to hold a key there.
            Transform raised;
            raised.translation.y = 1;
            check(!commit_value(document, index, {"cube-1", "transform", raised, Time{time_limit}}).change.empty(),
                    "a stored write at the limit");
            check(refused({"cube-1", "transform", at_x(1), Time{time_limit}}) == beyond, "a clip that cannot grow");
            // An index of a nested sequence animates, but key_property() keys only a root sequence.
            Document nested;
            nested.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                    .create_child("cube-1", "sequence-n", sequence_type)
                    .create_child("sequence-n", "track-n", track_type)
                    .create_child("track-n", "clip-n", clip_type, clip_at(0, 1000))
                    .create_child("clip-n", "channel-n", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-n", "key-n", key_type, key_at(0, 1)));
            AnimationIndex nested_index(nested, "sequence-n");
            check(nested_index.animates("cube-1", "transform", "translation.x"), "the nested sequence");
            check(refusal(nested, nested_index, {"cube-1", "transform", at_x(2), Time{10}}) ==
                    "The sequence does not exist.", "a nested sequence");
            raised.translation.x = 1;
            check(!commit_value(nested, nested_index, {"cube-1", "transform", raised, Time{10}}).change.empty(),
                    "an unanimated change beside a nested sequence");
            bool threw = false;
            try {
                commit_value(nested, index, {"cube-1", "transform", raised, Time{10}});
            } catch (const std::invalid_argument&) {
                threw = true;
            }
            check(threw, "an index of another document was taken");
        }},
        {"commit_keys_what_a_grown_clip_would_change", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
                    .create("cube-2", "cube", {{"transform", Transform{}}}));
            Transform early;
            early.translation = {1, 2, 3};
            key(document, {"cube-1", "transform", {"translation.x", "translation.y", "translation.z",
                    "rotation_degrees.x"}, early, frame(0)});
            // cube-2's channel in the same clip may start writing where the clip grows; that is key_property()'s rule.
            key(document, {"cube-2", "transform", {"translation.x"}, at_x(5), frame(0)});
            auto index = std::make_shared<AnimationIndex>(document, first_sequence(document));
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            // Frame 300 lies past the clip's 240 frames, where the stored value shows.
            const auto at = frame(300);
            check(shown(*index, at) == Transform{}, "the stored value");
            // Growing the clip to key x would let its y and z channels write 2 and 3 there; its rotation channel
            // would write the stored 0, and scale is not animated.
            auto request = at_x(9);
            request.scale.y = 2;
            const auto edit = commit_value(document, *index, {"cube-1", "transform", request, at});
            check(edit.refusal.empty() && grows_a_clip(document, edit.change), "the clip did not grow");
            const auto keys = of_type(document, key_type).size();
            const Document before(document);
            const auto inverse = document.apply(edit.change);
            check(same_value(*index->value(at, "cube-1", "transform"), request), "the index shows another value");
            view.set_time(at);
            check(same_value(*view.get("cube-1", "transform"), request), "the view shows another value");
            Transform scaled;
            scaled.scale.y = 2;
            check(of_type(document, key_type).size() == keys + 3, "x, y and z were not keyed alone");
            check(*document.get("cube-1", "transform") == DocumentValue(scaled), "the stored write");
            document.apply(inverse);
            check(same_document(document, before), "undo did not restore the document");
        }},
        {"commit_keeps_the_bits_the_document_keeps", [] {
            auto document = keyed_cube();
            AnimationIndex index(document, first_sequence(document));
            // Document::apply skips a Set of an equal value, so a zero of the other sign changes nothing.
            auto request = shown(index, frame(0));
            request.translation.x = -0.0;
            request.translation.y = -0.0;
            check(commit_value(document, index, {"cube-1", "transform", request, frame(0)}).change.empty(),
                    "a zero of the other sign made a change that touches nothing");
            // A new number keeps its bits, a negative zero included.
            request.translation.x = 0.1 + 0.2;
            request.translation.y = std::nextafter(1.0, 2.0);
            request.scale.z = std::numeric_limits<double>::denorm_min();
            document.apply(commit_value(document, index, {"cube-1", "transform", request, frame(0)}).change);
            auto value = shown(index, frame(0));
            check(same_bits(value.translation.x, 0.1 + 0.2) && same_bits(value.translation.y,
                    std::nextafter(1.0, 2.0)) && same_bits(value.scale.z, request.scale.z), "the bits of new numbers");
            request = shown(index, frame(48));
            request.translation.x = -0.0;
            document.apply(commit_value(document, index, {"cube-1", "transform", request, frame(48)}).change);
            value = shown(index, frame(48));
            check(same_bits(value.translation.x, -0.0), "a negative zero over another number");
        }},
        {"commit_value_round_trips_at_random", [] {
            std::mt19937 random(1);
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}, {"color", DocumentColor{}},
                    {"pivot", Vec3{}}, {"opacity", 1.0}}).create("cube-2", "cube", {{"transform", Transform{}}}));
            key(document, {"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}});
            const auto sequence = first_sequence(document);
            auto index = std::make_shared<AnimationIndex>(document, sequence);
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            const char* const properties[] = {"transform", "color", "pivot", "opacity"};
            const auto initial = Document(document);
            std::vector<Change> undo;
            int keyed = 0, stored = 0, unchanged = 0, grown = 0, undone = 0;
            const auto number = [&] { return double(int(random() % 2001) - 1000) / 8; };
            for (int round = 0; round < 500; ++round) {
                const std::string object = random() % 3 ? "cube-1" : "cube-2";
                const std::string property = object == "cube-2" ? "transform" : properties[random() % 4];
                // Now and then key a component, mute or unmute a track, or add a track with a clip of its own.
                const auto tracks = of_type(document, track_type);
                if (random() % 4 == 0) {
                    auto value = *document.get(object, property);
                    const auto names = components(value);
                    const auto component = names[random() % names.size()];
                    set_component(value, component, number());
                    undo.push_back(document.apply(key_property(document, {object, property, {component}, value,
                            frame(std::int64_t(random() % 400) - 80)}).change));
                } else if (random() % 8 == 0) {
                    const auto track = tracks[random() % tracks.size()];
                    undo.push_back(document.apply(Change().set(track, mute_property,
                            !std::get<bool>(*document.get(track, mute_property)))));
                } else if (random() % 12 == 0) {
                    const auto id = "extra-" + std::to_string(round);
                    undo.push_back(document.apply(Change().create_child(sequence, id + "-track", track_type,
                            {{mute_property, false}}).create_child(id + "-track", id + "-clip", clip_type,
                            clip_at(frame(std::int64_t(random() % 300) - 50).flicks, frame(24).flicks))));
                }
                CommitRequest request{object, property, {}, frame(std::int64_t(random() % 500) - 100)};
                view.set_time(request.time);
                request.value = *view.get(object, property);
                for (const auto& component : components(request.value))
                    if (random() % 3 == 0) set_component(request.value, component, number());
                const Document before(document);
                const auto edit = commit_value(document, *index, request);
                check(edit.refusal.empty(), "a valid commit was refused");
                unchanged += edit.change.empty();
                grown += grows_a_clip(document, edit.change);
                for (const auto& change : edit.change.edits()) {
                    keyed += change.kind == Change::Kind::Create && change.type == key_type;
                    stored += change.kind == Change::Kind::Set && change.id == object;
                }
                undo.push_back(document.apply(edit.change));
                check(same_value(*index->value(request.time, object, property), request.value),
                        "the index does not show the committed value");
                check(same_value(*view.get(object, property), request.value),
                        "the view does not show the committed value");
                check(commit_value(document, *index, request).change.empty(), "committing it again changed something");
                AnimationIndex fresh(document, sequence);
                check(sample(*index, request.time.flicks) == sample(fresh, request.time.flicks),
                        "the index is not current after a commit");
                if (random() % 4 == 0) {
                    document.apply(undo.back());
                    undo.pop_back();
                    check(same_document(document, before), "undo did not restore the document");
                    ++undone;
                }
            }
            check(keyed > 100 && stored > 100 && unchanged > 20 && grown > 10 && undone > 50,
                    "the rounds did too little");
            while (!undo.empty()) {
                document.apply(undo.back());
                undo.pop_back();
            }
            check(same_document(document, initial), "undoing every round did not restore the document");
        }},
    });
}
