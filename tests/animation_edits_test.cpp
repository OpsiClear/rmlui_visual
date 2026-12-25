#include "animation_test_harness.hpp"

using namespace rmlui_visual;
using namespace animation_test;

int main() {
    return run_cases("animation_edits_test.cpp", {
        {"add_sequence_holds_one_animation_track", [] {
            Document document;
            const auto edit = add_sequence(document);
            document.apply(edit.change);
            const auto sequence = document.roots().front();
            check(name(document, sequence) == "Sequence 1" && document.children(sequence).size() == 1, "shape");
            check(time_of(document, sequence, duration_property) == *frame_time(250, {24, 1}), "range");
            check(string_of(document, document.children(sequence)[0], kind_property) == animation_track_kind, "kind");
            const auto track = document.children(sequence)[0];
            check(time_of(document, sequence, start_property) == *frame_time(1, {24, 1}) &&
                    stored_or(document, sequence, frame_rate_numerator_property, std::int64_t(0)) == 24 &&
                    stored_or(document, sequence, frame_rate_denominator_property, std::int64_t(0)) == 1,
                    "the start and the rate");
            check(document.type(track) == track_type && name(document, track) == "Track 1" &&
                    !stored_or(document, track, mute_property, true), "the track");
            // A given name is trimmed, and a blank one counts the root sequences.
            round_trip(document, add_sequence(document, "  Shots \t"));
            round_trip(document, add_sequence(document, " "));
            check(name(document, document.roots()[1]) == "Shots" && name(document, document.roots()[2]) == "Sequence 3",
                    "the names of later sequences");
            // A track is appended last, of kind animation, and named after the sequence's tracks.
            round_trip(document, add_track(document, sequence, " Lights "));
            round_trip(document, add_track(document, sequence));
            const auto& tracks = document.children(sequence);
            check(tracks.size() == 3 && tracks[0] == track && name(document, tracks[1]) == "Lights" &&
                    name(document, tracks[2]) == "Track 3", "added tracks");
            check(string_of(document, tracks[2], kind_property) == animation_track_kind &&
                    !stored_or(document, tracks[2], mute_property, true), "an added track's kind and mute");
            check(add_track(document, "missing").refusal == "The sequence does not exist." &&
                    add_track(document, track).refusal == "The sequence does not exist.", "a track without a sequence");
        }},
        {"structure_edits_refuse_at_the_time_limit", [] {
            TwoClips setup;
            auto& document = setup.document;
            const auto& sequence = setup.sequence;
            const auto& track = setup.track;
            const std::string beyond = "A time must lie within about 74 days of zero.";
            const std::string positive = "A duration must be longer than zero.";
            const std::string rate = "A frame rate must give whole flicks per frame.";
            check(set_sequence_range(document, sequence, Time{-time_limit}, Time{time_limit}).refusal.empty(), "limit");
            check(set_sequence_range(document, sequence, Time{0}, Time{time_limit + 1}).refusal == beyond, "beyond");
            check(set_sequence_range(document, sequence, Time{-time_limit - 1}, Time{10}).refusal == beyond,
                    "a start beyond the limit");
            check(set_sequence_range(document, sequence, Time{time_limit - 10}, Time{20}).refusal == beyond,
                    "a sequence end beyond the limit");
            check(set_sequence_range(document, sequence, Time{time_limit - 10}, Time{10}).refusal.empty(),
                    "a sequence end at the limit");
            check(add_clip(document, track, Time{time_limit - 10}, Time{20}).refusal == beyond,
                    "an end beyond the limit");
            check(add_clip(document, track, Time{time_limit - 10}, Time{10}).refusal.empty(), "a clip ending at it");
            check(add_clip(document, track, Time{-time_limit}, Time{time_limit}).refusal.empty(),
                    "a clip from the negative limit");
            check(set_sequence_range(document, sequence, Time{0}, Time{0}).refusal == positive, "zero duration");
            check(set_sequence_range(document, sequence, Time{0}, Time{-5}).refusal == positive, "negative duration");
            check(add_clip(document, track, frame(200), Time{0}).refusal == positive, "a clip without a duration");
            check(add_clip(document, track, Time{time_limit + 1}, Time{0}).refusal == beyond,
                    "a time beyond the limit comes before the duration");
            // 7 fps is exact (705,600,000 flicks are 7 * 100,800,000), so 11 fps stands for an inexact rate.
            check(set_sequence_rate(document, sequence, {11, 1}).refusal == rate, "inexact");
            check(set_sequence_rate(document, sequence, {7, 1}).refusal.empty(), "7 fps is exact");
            check(set_sequence_rate(document, sequence, {24, 0}).refusal == rate &&
                    set_sequence_rate(document, sequence, {-24, 1}).refusal == rate, "a rate without positive parts");
            check(set_sequence_rate(document, sequence, {24000, 1001}).refusal.empty(), "an exact rate");
            check(set_clip_ranges(document, {{"clip-b", frame(48), frame(48), Time{time_limit}}}).refusal.empty() &&
                    set_clip_ranges(document, {{"clip-b", frame(48), frame(48), Time{-time_limit}}}).refusal.empty(),
                    "offsets at the limit");
            check(set_clip_ranges(document, {{"clip-b", frame(48), frame(48), Time{time_limit + 1}}}).refusal ==
                    beyond && set_clip_ranges(document, {{"clip-b", frame(48), frame(48), Time{-time_limit - 1}}})
                    .refusal == beyond, "offsets beyond the limit");
            check(set_clip_ranges(document, {{"clip-b", Time{time_limit - 5}, Time{10}}}).refusal == beyond,
                    "a clip end beyond the limit");
            check(set_clip_ranges(document, {{"clip-b", frame(48), Time{0}}}).refusal == positive,
                    "a clip range without a duration");
            check(split_clip(document, "clip-a", Time{time_limit + 1}).refusal == beyond &&
                    split_clip(document, "clip-a", Time{-time_limit - 1}).refusal == beyond,
                    "a split beyond the limit");
            // The right half's offset continues the content time, so it can reach beyond the limit.
            document.apply(Change().set("clip-b", offset_property, Time{time_limit - 5}));
            check(split_clip(document, "clip-b", frame(48) + Time{6}).refusal == beyond, "a continued offset beyond");
            check(split_clip(document, "clip-b", frame(48) + Time{5}).refusal.empty(), "a continued offset at it");
            // The accepted edits at the limit apply and undo exactly.
            round_trip(document, split_clip(document, "clip-b", frame(48) + Time{5}));
            round_trip(document, set_sequence_range(document, sequence, Time{-time_limit}, Time{time_limit}));
            round_trip(document, add_clip(document, track, Time{time_limit - 10}, Time{10}));
            round_trip(document, add_clip(document, track, Time{-time_limit}, Time{time_limit}));
            round_trip(document, set_sequence_rate(document, sequence, {24000, 1001}));
        }},
        {"clip_ranges_at_the_int64_extremes_are_refused_before_any_sum", [] {
            // A start and a duration whose sum leaves int64 are refused as beyond the limit, never added first.
            TwoClips setup;
            const std::string beyond = "A time must lie within about 74 days of zero.";
            for (const auto start : {int64_max, int64_min, std::int64_t(1), std::int64_t(-1), std::int64_t(0)})
                for (const auto duration : {int64_max, int64_min, std::int64_t(1), std::int64_t(-1)}) {
                    const auto extreme = [](std::int64_t value) { return value == int64_max || value == int64_min; };
                    if (!extreme(start) && !extreme(duration)) continue;
                    check(set_clip_ranges(setup.document, {{"clip-b", Time{start}, Time{duration}}}).refusal ==
                            beyond, "an extreme range was not refused as beyond the limit");
                    check(set_clip_ranges(setup.document, {{"clip-b", Time{start}, Time{duration}, Time{int64_min}}})
                            .refusal == beyond, "an extreme range with an extreme offset");
                }
            check(set_clip_ranges(setup.document, {{"clip-b", frame(48), frame(48), Time{int64_max}}}).refusal ==
                    beyond, "an extreme offset");
        }},
        {"add_clip_without_room_goes_on_a_new_track_above", [] {
            // As Blender's NLA adds a strip: a clip that would overlap one on the track goes on a new track placed
            // right after it, so the new track wins over the full one where they meet; with room it stays.
            TwoClips setup;
            auto& document = setup.document;
            const auto& track = setup.track;
            document.apply(add_track(document, setup.sequence).change);
            const auto other = document.children(setup.sequence).back();
            const auto edit = add_clip(document, track, frame(40), frame(10));
            round_trip(document, edit);
            const auto tracks = document.children(setup.sequence);
            check(tracks.size() == 3 && tracks[0] == track && tracks[2] == other &&
                    document.children(track).size() == 2,
                    "the new track is not right after the full one, or the clip went on the full track");
            const auto& added = tracks[1];
            check(document.type(added) == track_type && name(document, added) == "Track 3" &&
                    string_of(document, added, kind_property) == animation_track_kind &&
                    !stored_or(document, added, mute_property, true), "the new track");
            const auto clips = document.children(added);
            check(clips.size() == 1 && name(document, clips[0]) == "Clip 1" &&
                    time_of(document, clips[0], start_property) == frame(40) &&
                    time_of(document, clips[0], duration_property) == frame(10) &&
                    stored_or(document, clips[0], offset_property, Time{1}) == Time{}, "the clip on the new track");
            // With room on the chosen track, it stays there and no track is made.
            const auto touching = add_clip(document, track, frame(96), frame(10));
            check(!creates_track(touching) && touching.refusal.empty(), "a clip with room made a track");
            round_trip(document, touching);
            check(document.children(track).size() == 3 && document.children(setup.sequence).size() == 3,
                    "a clip with room did not go on the chosen track");
            // A full new track gets its own new track in turn.
            round_trip(document, add_clip(document, added, frame(45), frame(10)));
            check(document.children(setup.sequence).size() == 4 && document.children(setup.sequence)[1] == added &&
                    document.children(setup.sequence)[3] == other, "a second new track is not after the first");
        }},
        {"clips_on_one_track_cannot_overlap", [] {
            TwoClips setup;
            auto& document = setup.document;
            const auto& track = setup.track;
            const std::string overlap = "Clips on one track cannot overlap.";
            // Without room the clip goes on a new track, as add_clip_without_room_goes_on_a_new_track_above shows.
            check(creates_track(add_clip(document, track, frame(40), frame(10))), "overlap");
            // Ranges are half-open, so clips that touch do not overlap; one flick more does.
            check(creates_track(add_clip(document, track, frame(96) - Time{1}, frame(10))), "one flick over");
            round_trip(document, add_clip(document, track, frame(96), frame(10)));
            const auto added = document.children(track).back();
            check(document.children(track).size() == 3 && name(document, added) == "Clip 3" &&
                    time_of(document, added, start_property) == frame(96) &&
                    time_of(document, added, duration_property) == frame(10) &&
                    stored_or(document, added, offset_property, Time{1}) == Time{}, "the added clip");
            check(set_clip_ranges(document, {{"clip-a", frame(48), frame(48)}, {"clip-b", frame(0), frame(48)}})
                    .refusal.empty(), "a swap was refused");
            round_trip(document, set_clip_ranges(document, {{"clip-a", frame(48), frame(48)},
                    {"clip-b", frame(0), frame(48)}}));
            check(time_of(document, "clip-a", start_property) == frame(48) &&
                    time_of(document, "clip-b", start_property) == frame(0), "the swap");
            check(set_clip_ranges(document, {{"clip-a", frame(0), frame(48)}}).refusal == overlap, "half a swap");
            check(add_clip(document, track, frame(-48), frame(48)).refusal.empty(), "a negative start was refused");
            // A clip listed twice takes its last entry.
            check(set_clip_ranges(document, {{"clip-b", frame(40), frame(48)}, {"clip-b", frame(0), frame(48)}})
                    .change.empty(), "an earlier entry counted");
            check(set_clip_ranges(document, {{"clip-b", frame(0), frame(48)}, {"clip-b", frame(40), frame(48)}})
                    .refusal == overlap, "the last entry did not count");
            // Clips that overlap already, which only a hand-edited document holds, block only an edit that lists one.
            document.apply(Change().create_child(track, "hand-1", clip_type, clip_at(frame(200).flicks,
                    frame(20).flicks)).create_child(track, "hand-2", clip_type, clip_at(frame(210).flicks,
                    frame(20).flicks)));
            round_trip(document, set_clip_ranges(document, {{"clip-a", frame(120), frame(10)}}));
            check(set_clip_ranges(document, {{"hand-1", frame(205), frame(20)}}).refusal == overlap,
                    "a listed clip that still overlaps");
            check(creates_track(add_clip(document, track, frame(225), frame(10))), "a clip over the later one");
            round_trip(document, set_clip_ranges(document, {{"hand-1", frame(180), frame(20)}}));
            // A clip the index cannot read, and a clip on another track, take no part.
            document.apply(Change().create_child(track, "unread", clip_type, clip_at(frame(300).flicks, 0)));
            round_trip(document, add_clip(document, track, frame(290), frame(20)));
            round_trip(document, add_track(document, setup.sequence));
            round_trip(document, add_clip(document, document.children(setup.sequence).back(), frame(0), frame(400)));
            check(set_clip_ranges(document, {}).refusal == "Select a clip.", "an empty list");
            check(set_clip_ranges(document, {{"missing", frame(0), frame(1)}}).refusal == "The clip does not exist." &&
                    set_clip_ranges(document, {{track, frame(0), frame(1)}}).refusal == "The clip does not exist.",
                    "a missing clip");
            check(add_clip(document, "clip-a", frame(500), frame(1)).refusal == "The track does not exist." &&
                    add_clip(document, setup.sequence, frame(500), frame(1)).refusal == "The track does not exist.",
                    "a missing track");
        }},
        {"split_keeps_every_value", [] {
            auto document = split_fixture();
            AnimationIndex live(document, "sequence-1");
            const auto before = sample(document, "sequence-1", -20, 120);
            check(same_samples(sample(live, -20, 120), before), "the live index");
            const auto edit = split_clip(document, "clip-s", frame(25));
            const auto right = "clip-" + std::to_string(document.size() + 1);
            round_trip(document, edit);
            check(same_samples(sample(document, "sequence-1", -20, 120), before), "the split changed a value");
            check(same_samples(sample(live, -20, 120), before), "the split changed a value in the live index");
            // The new clip lies right after the split one and continues its content time.
            const auto& clips = document.children("track-1");
            check(clips.size() == 4 && clips[1] == "clip-s" && clips[2] == right, "the new clip's place");
            check(time_of(document, "clip-s", start_property) == Time{} &&
                    time_of(document, "clip-s", duration_property) == frame(25) &&
                    time_of(document, "clip-s", offset_property) == frame(12), "the left half");
            check(time_of(document, right, start_property) == frame(25) &&
                    time_of(document, right, duration_property) == frame(71) &&
                    time_of(document, right, offset_property) == frame(37) && name(document, right) == "Clip 4",
                    "the right half");
            // Every channel and key is copied with its properties, keys outside the right half included.
            const std::vector<std::string> originals = {"channel-x", "channel-y", "channel-c"};
            const auto& channels = document.children(right);
            check(channels.size() == originals.size(), "the copied channels");
            for (std::size_t i = 0; i < channels.size(); ++i) {
                check(document.type(channels[i]) == channel_type &&
                        document.properties(channels[i]) == document.properties(originals[i]), "a channel's copy");
                const auto &keys = document.children(channels[i]), &source = document.children(originals[i]);
                check(keys.size() == source.size(), "the copied keys");
                for (std::size_t k = 0; k < keys.size(); ++k)
                    check(document.type(keys[k]) == key_type &&
                            document.properties(keys[k]) == document.properties(source[k]), "a key's copy");
            }
            const std::string inside = "The time must lie inside the clip.";
            check(split_clip(document, "clip-s", time_of(document, "clip-s", start_property)).refusal == inside,
                    "edge");
            check(split_clip(document, "clip-s", frame(25)).refusal == inside &&
                    split_clip(document, right, frame(25)).refusal == inside &&
                    split_clip(document, right, frame(96)).refusal == inside, "the halves' edges");
            check(split_clip(document, "clip-s", Time{-1}).refusal == inside &&
                    split_clip(document, right, frame(96) + Time{1}).refusal == inside, "times outside the clip");
            check(split_clip(document, "clip-s", Time{1}).refusal.empty() &&
                    split_clip(document, "clip-s", frame(25) - Time{1}).refusal.empty(), "a flick inside the edges");
            document.apply(Change().create_child("track-1", "empty-clip", clip_type, clip_at(frame(200).flicks, 0)));
            check(split_clip(document, "empty-clip", frame(200)).refusal == inside, "a clip the index cannot read");
            check(split_clip(document, "missing", frame(10)).refusal == "The clip does not exist." &&
                    split_clip(document, "track-1", frame(10)).refusal == "The clip does not exist.", "a missing clip");
            // Splits on a key, a flick inside each edge and between keys on both sides keep every value too.
            round_trip(document, split_clip(document, right, frame(48)));
            const auto last = document.children("track-1")[3];
            check(time_of(document, last, start_property) == frame(48), "the split at a key");
            round_trip(document, split_clip(document, "clip-s", Time{1}));
            round_trip(document, split_clip(document, last, frame(96) - Time{1}));
            round_trip(document, split_clip(document, "clip-z", frame(20)));
            check(same_samples(sample(document, "sequence-1", -20, 120), before) &&
                    same_samples(sample(live, -20, 120), before), "later splits changed a value");
        }},
        {"delete_carries_and_drops_empty_channels", [] {
            auto document = delete_fixture();
            AnimationIndex live(document, "sequence-1");
            check_index_current(document, live);
            // delete {clip-x, key-x1, key-y}: clip-x goes with its subtree, carrying key-x1, and channel-y with its key
            const auto edit = delete_items(document, {"clip-x", "key-x1", "key-y"});
            check(edit.change.edits().size() == 2, "a carried key or an emptied channel's key was removed alone");
            round_trip(document, edit);
            check(!document.contains("clip-x") && !document.contains("channel-x") && !document.contains("key-x2"),
                    "clip-x");
            const auto channel_y = "channel-y", clip_of_y = "clip-y";
            check(!document.contains(channel_y) && document.contains(clip_of_y), "channel or clip");
            check(document.contains("channel-w"), "another channel of the clip");
            check_index_current(document, live);
            // A channel with a key left stays; its last key takes it, and the clip stays without channels.
            round_trip(document, delete_items(document, {"key-w1"}));
            check(document.contains("channel-w") && document.contains("key-w2"), "a channel with a key left");
            round_trip(document, delete_items(document, {"key-w2", "key-w2"}));
            check(!document.contains("channel-w") && document.contains("clip-y") &&
                    document.children("clip-y").empty(), "the emptied channel");
            check_index_current(document, live);
            check(delete_items(document, {"cube-1"}).refusal == "The item does not exist.", "a cube");
            check(delete_items(document, {"clip-y", "missing"}).refusal == "The item does not exist.",
                    "a missing item");
            check(delete_items(document, {}).refusal == "Select a key, clip or track.", "empty");
            document.apply(Change().create_child("cube-1", "stray-key", key_type, key_at(0, 1)));
            check(delete_items(document, {"stray-key"}).refusal == "The item does not exist.", "a key off the schema");
            // A channel listed with one of its keys carries it, and a track carries its clips.
            auto again = delete_fixture();
            const auto carried = delete_items(again, {"key-w1", "channel-w", "track-1", "clip-y"});
            check(carried.change.edits().size() == 1 && carried.change.edits()[0].id == "track-1", "the carry rule");
            round_trip(again, carried);
            check(again.children("sequence-1").empty() && again.contains("cube-1"), "the track");
        }},
        {"deleting_down_to_the_sequence_leaves_an_index_that_evaluates_nothing", [] {
            auto document = keyed_cube();
            const auto sequence = first_sequence(document);
            auto index = std::make_shared<AnimationIndex>(document, sequence);
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            view.set_time(frame(24));
            check(view_x(view) == 2, "the keyed value");
            const auto track = document.children(sequence)[0];
            const auto clip = document.children(track)[0];
            const auto channel = document.children(clip)[0];
            std::vector<Change> undo;
            const auto keys = document.children(channel);
            undo.push_back(round_trip(document, delete_items(document, keys)));
            check(!document.contains(channel) && document.contains(clip) && view_x(view) == 0, "the last keys");
            check_index_current(document, *index);
            undo.push_back(round_trip(document, delete_items(document, {clip})));
            check_index_current(document, *index);
            undo.push_back(round_trip(document, delete_items(document, {track})));
            check(document.children(sequence).empty(), "the last track");
            check_index_current(document, *index);
            undo.push_back(round_trip(document, delete_items(document, {sequence})));
            Recorder out;
            index->evaluate(frame(24), out);
            check(!document.contains(sequence) && index->sequence() == sequence && out.values.empty() &&
                    view_x(view) == 0, "a deleted sequence drove something");
            check_index_current(document, *index);
            while (!undo.empty()) {
                document.apply(undo.back());
                undo.pop_back();
            }
            check(view_x(view) == 2, "undo did not bring the value back");
            check_index_current(document, *index);
            // With a second sequence in the document, the index still follows the deleted one's ID.
            round_trip(document, add_sequence(document));
            round_trip(document, delete_items(document, {sequence}));
            out = Recorder();
            index->evaluate(frame(24), out);
            check(out.values.empty() && view_x(view) == 0 && document.size() == 3, "the second sequence");
        }},
        {"structure_edits_reach_a_live_index_and_undo_exactly", [] {
            auto document = split_fixture();
            AnimationIndex live(document, "sequence-1");
            check_index_current(document, live);
            std::vector<Change> undo;
            const auto step = [&](const AnimationEdit& edit) {
                undo.push_back(round_trip(document, edit));
                check_index_current(document, live);
            };
            step(add_track(document, "sequence-1"));
            const auto added_track = document.children("sequence-1").back();
            step(add_clip(document, added_track, frame(10), frame(30)));
            const auto added_clip = document.children(added_track).back();
            Transform scaled;
            scaled.scale.x = 3;
            step(key_property(document, {"cube-1", "transform", {"scale.x"}, scaled, frame(20), "sequence-1"}));
            check(document.children(added_clip).size() == 1, "the key went to the added clip");
            step(set_tracks_mute(document, {"track-1"}, true));
            step(set_tracks_mute(document, {"track-1", added_track}, false));
            step(set_clip_ranges(document, {{added_clip, frame(5), frame(40), frame(3)}}));
            step(set_clip_ranges(document, {{"clip-z", frame(-10), frame(30)}}));
            step(split_clip(document, added_clip, frame(20)));
            step(split_clip(document, "clip-s", frame(50)));
            step(set_sequence_range(document, "sequence-1", frame(-24), frame(480)));
            step(set_sequence_rate(document, "sequence-1", {30, 1}));
            step(add_sequence(document, "Second"));
            step(delete_items(document, {"key-x30", "channel-y", added_track}));
            step(delete_items(document, {"track-2"}));
            while (!undo.empty()) {
                document.apply(undo.back());
                undo.pop_back();
                check_index_current(document, live);
            }
            check(same_document(document, split_fixture()), "undoing every edit did not restore the fixture");
        }},
        {"structure_edits_name_per_type_and_never_reuse_an_id", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            // The same document gives the same change.
            const auto first = add_sequence(document), twin = add_sequence(document);
            check(first.change.edits().size() == twin.change.edits().size(), "a builder is not deterministic");
            for (std::size_t i = 0; i < first.change.edits().size(); ++i) {
                const auto &a = first.change.edits()[i], &b = twin.change.edits()[i];
                check(a.kind == b.kind && a.id == b.id && a.type == b.type && a.parent == b.parent &&
                        a.properties == b.properties && a.position == b.position, "a builder is not deterministic");
            }
            document.apply(first.change);
            const auto sequence = first_sequence(document);
            check(sequence == "sequence-2" && name(document, sequence) == "Sequence 1", "the first sequence");
            // Undo, redo, then create again: the new sequence takes neither an ID nor a name in use.
            const auto undo = document.apply(add_sequence(document).change);
            check(name(document, document.roots().back()) == "Sequence 2", "the second sequence");
            document.apply(document.apply(undo));
            round_trip(document, add_sequence(document));
            check(document.roots().size() == 4 && name(document, document.roots().back()) == "Sequence 3",
                    "a sequence after undo and redo");
            round_trip(document, add_track(document, sequence));
            check(name(document, document.children(sequence).back()) == "Track 2", "the second track");
            document.apply(Change().set(document.children(sequence)[0], "name", std::string("Track 3")));
            round_trip(document, add_track(document, sequence));
            check(name(document, document.children(sequence).back()) == "Track 4", "a name in use was given");
            const auto track = document.children(sequence)[0];
            round_trip(document, add_clip(document, track, Time{0}, frame(10)));
            const auto clip = document.children(track)[0];
            round_trip(document, split_clip(document, clip, frame(5)));
            round_trip(document, add_clip(document, track, frame(20), frame(10)));
            const auto& clips = document.children(track);
            check(clips.size() == 3 && name(document, clips[0]) == "Clip 1" && name(document, clips[1]) == "Clip 2" &&
                    name(document, clips[2]) == "Clip 3", "the clips' names");
            auto ids = document.objects();
            std::sort(ids.begin(), ids.end());
            check(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "two objects share an ID");
        }},
        {"structure_edits_refuse_in_order", [] {
            TwoClips setup;
            auto& document = setup.document;
            const Time far{time_limit + 1};
            const std::string no_sequence = "The sequence does not exist.", no_track = "The track does not exist.",
                    no_clip = "The clip does not exist.", beyond = "A time must lie within about 74 days of zero.",
                    positive = "A duration must be longer than zero.";
            check(set_sequence_range(document, "missing", far, Time{0}).refusal == no_sequence &&
                    set_sequence_range(document, setup.track, frame(0), frame(1)).refusal == no_sequence &&
                    set_sequence_rate(document, "clip-a", {11, 1}).refusal == no_sequence, "a sequence first");
            check(add_clip(document, "missing", far, Time{0}).refusal == no_track, "a track before its times");
            check(add_clip(document, setup.track, far, Time{0}).refusal == beyond, "a time before a duration");
            check(add_clip(document, setup.track, frame(40), Time{-1}).refusal == positive,
                    "a duration before an overlap");
            check(set_tracks_mute(document, {setup.track, "clip-a"}, true).refusal == no_track, "a clip as a track");
            check(set_tracks_mute(document, {}, true).refusal == "Select a track.", "no track");
            check(set_clip_ranges(document, {{"clip-a", far, Time{0}}, {"missing", frame(0), frame(1)}}).refusal ==
                    no_clip, "a clip before any time");
            check(set_clip_ranges(document, {{"clip-a", frame(0), Time{0}}, {"clip-b", far, frame(1)}}).refusal ==
                    beyond, "a time before any duration");
            check(set_clip_ranges(document, {{"clip-a", frame(48), frame(48)}, {"clip-b", frame(0), Time{0}}})
                    .refusal == positive, "a duration before an overlap");
            check(split_clip(document, "missing", far).refusal == no_clip, "a clip before the time");
            check(split_clip(document, "clip-a", far).refusal == beyond, "a time beyond before one outside");
            // An edit that changes nothing builds an empty change without a reason.
            for (const auto& edit : {set_sequence_range(document, setup.sequence, frame(1), frame(250)),
                         set_sequence_rate(document, setup.sequence, {24, 1}),
                         set_tracks_mute(document, {setup.track}, false),
                         set_clip_ranges(document, {{"clip-a", Time{0}, frame(48)}})})
                check(edit.change.empty() && edit.refusal.empty(), "an unchanged value was set");
            // A track or sequence off the schema's places is none.
            document.apply(Change().create_child("cube-1", "stray-track", track_type)
                    .create_child("cube-1", "child-sequence", sequence_type));
            check(add_clip(document, "stray-track", frame(500), frame(1)).refusal == no_track &&
                    add_track(document, "child-sequence").refusal == no_sequence, "an item off the schema");
        }},
        {"new_keys_are_bezier_with_flat_third_handles", [] {
            // key_property(): a lone key keeps zero handles; the next key gets a flat third of its segment on each
            // side, the missing neighbour mirrored, and fills the zero right handle of the Bezier key before it.
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(0), f(0)});
            const auto channel = of_type(document, channel_type).at(0);
            const auto first = keys_of(document, channel).at(0);
            check(interpolation_of(document, first) == "bezier" && !document.get(first, left_time_property) &&
                    !document.get(first, right_time_property), "a lone key is not Bezier with zero handles");
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(4), f(48)});
            const auto second = keys_of(document, channel).at(1);
            check(interpolation_of(document, second) == "bezier" &&
                    time_of(document, second, left_time_property) == Time{-f(16).flicks} &&
                    time_of(document, second, right_time_property) == f(16) &&
                    !document.get(second, left_value_property) && !document.get(second, right_value_property),
                    "the second key's handles are not flat thirds, mirrored after it");
            check(time_of(document, first, right_time_property) == f(16) &&
                    !document.get(first, left_time_property), "the first key's facing handle was not filled");
            // A key between them gets a third of each of its own segments; set handles are kept.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(1), f(12)});
            const auto middle = keys_of(document, channel).at(2);
            check(time_of(document, middle, left_time_property) == Time{-f(4).flicks} &&
                    time_of(document, middle, right_time_property) == f(12) &&
                    time_of(document, first, right_time_property) == f(16) &&
                    time_of(document, second, left_time_property) == Time{-f(16).flicks},
                    "the middle key's handles, or a neighbour's set handle changed");
            // An explicit interpolation still chooses, with no handles and the neighbours left alone.
            KeyRequest linear{"cube-1", "transform", {"translation.x"}, at_x(2), f(60)};
            linear.interpolation = Interpolation::Linear;
            key(document, linear);
            const auto plain = keys_of(document, channel).at(3);
            check(interpolation_of(document, plain) == "linear" && !document.get(plain, left_time_property) &&
                    !document.get(plain, right_time_property) && time_of(document, second, right_time_property) ==
                    f(16), "an explicit linear key got handles or changed its neighbour");
            // A Bezier key after the linear one: the linear neighbour's zero right handle gets the same third, as
            // set_key_interpolation() fills a neighbour whatever its interpolation, and the new key mirrors.
            key(document, {"cube-1", "transform", {"translation.x"}, at_x(3), f(66)});
            const auto last = keys_of(document, channel).at(4);
            check(time_of(document, last, left_time_property) == Time{-f(2).flicks} &&
                    time_of(document, last, right_time_property) == f(2) &&
                    time_of(document, plain, right_time_property) == f(2) && interpolation_of(document, plain) ==
                    "linear", "a linear neighbour's zero handle was not filled, or it changed its interpolation");

            // insert_key() follows the same rule, and its change round-trips.
            KeyedChannel setup;
            auto& keyed = setup.document;
            // k0 and k2 become Bezier with zero handles; k1 stays linear.
            keyed.apply(Change().set(setup.k0, interpolation_property, std::string("bezier"))
                    .set(setup.k2, interpolation_property, std::string("bezier")));
            round_trip(keyed, insert_key(keyed, setup.channel, f(12), 0.5));
            const auto inserted = keys_of(keyed, setup.channel).back();
            check(interpolation_of(keyed, inserted) == "bezier" &&
                    time_of(keyed, inserted, left_time_property) == Time{-f(4).flicks} &&
                    time_of(keyed, inserted, right_time_property) == f(4) &&
                    time_of(keyed, setup.k0, right_time_property) == f(4) &&
                    time_of(keyed, setup.k1, left_time_property) == Time{-f(4).flicks},
                    "insert_key() did not give flat thirds or fill the linear k1's zero left handle");
            // A key at 48 between the linear k1 and the Bezier k2 fills both facing handles.
            round_trip(keyed, insert_key(keyed, setup.channel, f(48), 2));
            const auto later = keys_of(keyed, setup.channel).back();
            check(time_of(keyed, later, left_time_property) == Time{-f(8).flicks} &&
                    time_of(keyed, later, right_time_property) == f(8) &&
                    time_of(keyed, setup.k2, left_time_property) == Time{-f(8).flicks} &&
                    time_of(keyed, setup.k1, right_time_property) == f(8), "insert_key() did not fill both neighbours");
            // A handle already set is never overwritten: a key at 36 leaves k1's right handle and the key at 48's left.
            round_trip(keyed, insert_key(keyed, setup.channel, f(36), 1.5));
            check(time_of(keyed, setup.k1, right_time_property) == f(8) &&
                    time_of(keyed, later, left_time_property) == Time{-f(8).flicks}, "a set handle was overwritten");
            // Switching the linear neighbour to Bezier and back keeps its handles.
            const auto handles = [&] {
                return std::make_pair(time_of(keyed, setup.k1, left_time_property),
                        time_of(keyed, setup.k1, right_time_property));
            };
            const auto before_switch = handles();
            for (const auto interpolation : {Interpolation::Bezier, Interpolation::Linear, Interpolation::Bezier,
                         Interpolation::Constant, Interpolation::Linear}) {
                keyed.apply(set_key_interpolation(keyed, {setup.k1}, interpolation).change);
                check(handles() == before_switch, "switching the neighbour's interpolation changed its handles");
            }
            const auto constant = insert_key(keyed, setup.channel, f(80), 4, Interpolation::Constant);
            check(constant.change.edits().size() == 1, "an explicit constant key changed more than itself");
        }},
        {"flat_segments_stay_between_their_values", [] {
            // Two keys with flat third handles, as new keys get them: exact at the keys and, over a dense sweep,
            // never outside the two values, for values of magnitude 1e15 and for times an inexact rate gives.
            const auto segment = [](Time t0, double v0, Time t1, double v1) {
                const auto third = Time{(t1 - t0).flicks / 3};
                return std::vector<Key>{{t0, v0, Interpolation::Bezier, Time{-third.flicks}, third, 0, 0},
                        {t1, v1, Interpolation::Bezier, Time{-third.flicks}, third, 0, 0}};
            };
            const FrameRate inexact{11, 1};
            check(!exact(inexact), "the fixture's rate is exact");
            const std::pair<Time, Time> spans[] = {{Time{0}, frame(48)},
                    {*time_at(1.5, inexact), *time_at(38.25, inexact)}, {Time{-12345}, Time{987654321}}};
            const std::pair<double, double> values[] = {{1e15, 1e15}, {1e15, 1e15 + 2}, {1e15 + 0.5, 1e15 - 0.25},
                    {-1e15, 1e15}, {0.1, 0.3}, {0.3, 0.1}, {-7, -7}, {-1e15, 0.1}, {0.1, -1e15}};
            int outside = 0;
            for (const auto& [t0, t1] : spans)
                for (const auto& [v0, v1] : values) {
                    const auto keys = segment(t0, v0, t1, v1);
                    check(*evaluate_keys(keys, t0) == v0 && *evaluate_keys(keys, t1) == v1,
                            "a flat segment is not exact at its keys");
                    const double low = std::min(v0, v1), high = std::max(v0, v1);
                    constexpr std::int64_t steps = 20011;
                    for (std::int64_t step = 1; step < steps; ++step) {
                        const Time at{t0.flicks + (t1 - t0).flicks / steps * step};
                        const double value = *evaluate_keys(keys, at);
                        outside += !(low <= value && value <= high);
                    }
                    // The flicks next to each key, where the curve is within rounding of the key's value.
                    for (std::int64_t k = 1; k <= 1000; ++k)
                        for (const Time at : {t0 + Time{k}, t1 - Time{k}}) {
                            const double value = *evaluate_keys(keys, at);
                            outside += !(low <= value && value <= high);
                        }
                }
            check(outside == 0, "a flat segment left the range of its two values");
        }},
        {"flat_segments_keep_adjacent_flicks_in_order", [] {
            // A rising flat segment: a time one flick later never gives a smaller value, at 200,000 sampled pairs per
            // span from a frame to time_limit. The solver stops within a millionth of a millionth of the span, which
            // for the longest spans is more than a flick, so this is measured, not proven; no pair has reversed.
            std::mt19937 random(1);
            const std::int64_t spans[] = {frame(1).flicks, flicks_per_second, 60 * flicks_per_second,
                    3600 * flicks_per_second, time_limit};
            for (const auto span : spans) {
                const auto third = Time{span / 3};
                const std::vector<Key> keys{{Time{0}, -3, Interpolation::Bezier, Time{-third.flicks}, third, 0, 0},
                        {Time{span}, 1e6, Interpolation::Bezier, Time{-third.flicks}, third, 0, 0}};
                int reversed = 0;
                for (int i = 0; i < 200000; ++i) {
                    const Time at{std::int64_t(random() % std::uint64_t(span - 1))};
                    reversed += *evaluate_keys(keys, at + Time{1}) < *evaluate_keys(keys, at);
                }
                const auto message = "a rising flat segment of " + std::to_string(span) +
                        " flicks reversed two values a flick apart " + std::to_string(reversed) + " times";
                check(reversed == 0, message.c_str());
            }
        }},
        {"flat_third_bezier_keys_are_exact_and_monotonic", [] {
            // Keys made by key_property() at uneven spacing, rising, falling and level: every key time gives its value
            // exactly, and between two keys the value moves monotonically from one to the other, never beyond them, so
            // two equal keys hold their value exactly.
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            const std::pair<std::int64_t, double> keyed[] = {{0, 0}, {5, 10}, {77, -3}, {78, 1e6}, {300, 1e6},
                {301, 0.1}, {400, 0.3}};
            // Out of order, so neighbours are filled from both sides.
            for (const auto index : {0, 2, 4, 1, 6, 3, 5})
                key(document, {"cube-1", "transform", {"translation.x"}, at_x(keyed[index].second),
                        f(keyed[index].first)});
            const AnimationIndex index(document, first_sequence(document));
            for (const auto& [number, value] : keyed)
                check(shown(index, f(number)).translation.x == value, "a key time does not give its value exactly");
            for (std::size_t i = 0; i + 1 < std::size(keyed); ++i) {
                const auto from = f(keyed[i].first), to = f(keyed[i + 1].first);
                const double low = std::min(keyed[i].second, keyed[i + 1].second);
                const double high = std::max(keyed[i].second, keyed[i + 1].second);
                const bool rising = keyed[i].second <= keyed[i + 1].second;
                double previous = keyed[i].second;
                constexpr int steps = 997;
                for (int step = 1; step <= steps; ++step) {
                    const Time at{from.flicks + (to - from).flicks * step / steps};
                    const double now = shown(index, at).translation.x;
                    check(low <= now && now <= high && (rising ? previous <= now : now <= previous),
                            "a flat-third Bezier segment is not monotonic between its keys");
                    previous = now;
                }
            }
        }},
        {"insert_replaces_at_an_equal_time", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            const std::string channel = "channel-e";
            document.apply(Change().create_child("clip-k", channel, channel_type,
                    channel_of("cube-1", "translation.y")));
            document.apply(insert_key(document, channel, f(24), 1).change);
            document.apply(insert_key(document, channel, f(24), 3, Interpolation::Constant).change);
            check(keys_of(document, channel).size() == 1 && value_of(document, keys_of(document, channel)[0]) == 3 &&
                    interpolation_of(document, keys_of(document, channel)[0]) == "bezier",
                    "a second key, or it lost its Bezier interpolation");
            // A new key is appended with its interpolation and flat third handles, the missing side mirrored, and the
            // change round-trips.
            AnimationIndex live(document, setup.sequence);
            round_trip(document, insert_key(document, channel, f(-6), -2, Interpolation::Bezier));
            const auto added = keys_of(document, channel).back();
            check(keys_of(document, channel).size() == 2 && time_of(document, added, time_property) == f(-6) &&
                    value_of(document, added) == -2 && interpolation_of(document, added) == "bezier" &&
                    time_of(document, added, left_time_property) == Time{-f(10).flicks} &&
                    time_of(document, added, right_time_property) == f(10),
                    "the new key");
            check_index_current(document, live);
            // The same value at the same time changes nothing, and a key at the time keeps its handles.
            const auto same = insert_key(document, channel, f(-6), -2);
            check(same.change.empty() && same.refusal.empty(), "an unchanged key was set");
            document.apply(set_key_handles(document, {added}, Time{-4}, Time{4}, 1, 1).change);
            round_trip(document, insert_key(document, channel, f(-6), 5));
            check(value_of(document, added) == 5 && time_of(document, added, right_time_property) == Time{4} &&
                    interpolation_of(document, added) == "bezier", "the replaced key's other properties");
            check_index_current(document, live);
            // Every key at the time that the index would read gets the value, a key with an unreadable value too, so
            // the inserted value is the one the index shows.
            document.apply(Change().create_child(channel, "nan-key", key_type,
                    {{time_property, f(-6)}, {value_property, std::numeric_limits<double>::quiet_NaN()}}));
            round_trip(document, insert_key(document, channel, f(-6), 7));
            check(value_of(document, added) == 7 && value_of(document, "nan-key") == 7 &&
                    keys_of(document, channel).size() == 3, "the keys at the time");
            check_index_current(document, live);
            check(insert_key(document, "clip-k", f(0), 1).refusal == "The channel does not exist." &&
                    insert_key(document, "missing", f(0), 1).refusal == "The channel does not exist." &&
                    insert_key(document, setup.k0, f(0), 1).refusal == "The channel does not exist.", "no channel");
        }},
        {"bezier_gets_flat_third_handles", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            const auto &k0 = setup.k0, &k1 = setup.k1, &k2 = setup.k2;
            // keys k0, k1, k2 at content frames 0, 24 and 72, all linear with zero handles
            document.apply(set_key_interpolation(document, {k1}, Interpolation::Bezier).change);
            check(time_of(document, k1, left_time_property) == Time{-f(24).flicks / 3} &&
                    time_of(document, k1, right_time_property) == Time{f(48).flicks / 3}, "k1's handles");
            check(time_of(document, k2, left_time_property) == Time{-f(48).flicks / 3}, "the next key's left handle");
            check(double_of(document, k1, left_value_property) == 0 &&
                    double_of(document, k1, right_value_property) == 0, "not flat");
            document.apply(set_key_handles(document, {k1}, Time{-5}, Time{7}, 1, -1).change);
            document.apply(set_key_interpolation(document, {k1}, Interpolation::Linear).change);
            document.apply(set_key_interpolation(document, {k1}, Interpolation::Bezier).change);
            check(time_of(document, k1, right_time_property) == Time{7}, "handles set earlier were replaced");
            check(time_of(document, k1, left_time_property) == Time{-5} &&
                    double_of(document, k1, left_value_property) == 1 &&
                    double_of(document, k1, right_value_property) == -1, "linear cleared the handles");
        }},
        {"bezier_handles_are_given_per_side", [] {
            // keys k0, k1, k2 at content frames 0, 24 and 72, all linear with zero handles: k0 and then k1 in two
            // edits give the document that one edit of both gives, though the first edit gives k1 a left handle.
            KeyedChannel apart, together;
            round_trip(apart.document, set_key_interpolation(apart.document, {apart.k0}, Interpolation::Bezier));
            round_trip(apart.document, set_key_interpolation(apart.document, {apart.k1}, Interpolation::Bezier));
            round_trip(together.document, set_key_interpolation(together.document, {together.k0, together.k1},
                    Interpolation::Bezier));
            check(same_document(apart.document, together.document), "two edits and one edit differ");
            check(time_of(apart.document, apart.k1, left_time_property) == Time{-f(8).flicks} &&
                    time_of(apart.document, apart.k1, right_time_property) == f(16), "k1's handles");
            // Any order of the three keys in separate edits gives what one edit of all three gives.
            KeyedChannel all;
            round_trip(all.document, set_key_interpolation(all.document, {all.k0, all.k1, all.k2},
                    Interpolation::Bezier));
            std::vector<std::string> order = {all.k0, all.k1, all.k2};
            std::sort(order.begin(), order.end());
            int orders = 0;
            do {
                KeyedChannel each;
                for (const auto& key : order)
                    round_trip(each.document, set_key_interpolation(each.document, {key}, Interpolation::Bezier));
                check(same_document(each.document, all.document), "separate edits in an order differ from one edit");
                ++orders;
            } while (std::next_permutation(order.begin(), order.end()));
            check(orders == 6, "not every order was tried");
            // A side the user set to non-zero is kept, and a side at exactly zero is refilled.
            KeyedChannel sides;
            sides.document.apply(set_key_handles(sides.document, {sides.k1}, Time{0}, Time{0}, 1, 0).change);
            round_trip(sides.document, set_key_interpolation(sides.document, {sides.k1}, Interpolation::Bezier));
            check(time_of(sides.document, sides.k1, left_time_property) == Time{} &&
                    double_of(sides.document, sides.k1, left_value_property) == 1 &&
                    time_of(sides.document, sides.k1, right_time_property) == f(16), "a side set to non-zero");
        }},
        {"bezier_handles_at_the_ends_and_beside_equal_times", [] {
            // A first key mirrors its right segment and a last key its left one.
            KeyedChannel setup;
            auto& document = setup.document;
            round_trip(document, set_key_interpolation(document, {setup.k0, setup.k2}, Interpolation::Bezier));
            check(time_of(document, setup.k0, left_time_property) == Time{-f(24).flicks / 3} &&
                    time_of(document, setup.k0, right_time_property) == Time{f(24).flicks / 3}, "the first key");
            check(time_of(document, setup.k2, left_time_property) == Time{-f(48).flicks / 3} &&
                    time_of(document, setup.k2, right_time_property) == Time{f(48).flicks / 3}, "the last key");
            check(time_of(document, setup.k1, left_time_property) == Time{-f(24).flicks / 3} &&
                    !document.get(setup.k1, right_time_property), "the first key's next key");
            // Whole flicks toward zero: segments of 10 and 110 flicks give handles of -3 and 36.
            Document odd = long_channel(3);
            round_trip(odd, set_key_interpolation(odd, {"key-1"}, Interpolation::Bezier));
            round_trip(odd, set_key_times(odd, {{"key-2", Time{20 + 100}}}));
            round_trip(odd, set_key_handles(odd, {"key-1"}, Time{0}, Time{0}, 0, 0));
            round_trip(odd, set_key_interpolation(odd, {"key-1"}, Interpolation::Linear));
            round_trip(odd, set_key_interpolation(odd, {"key-1"}, Interpolation::Bezier));
            check(time_of(odd, "key-1", left_time_property) == Time{-3} &&
                    time_of(odd, "key-1", right_time_property) == Time{36}, "whole flicks toward zero");
            // A lone key keeps zeros, and the change only names the interpolation.
            Document lone = long_channel(1);
            const auto alone = set_key_interpolation(lone, {"key-0"}, Interpolation::Bezier);
            check(alone.change.edits().size() == 1 && alone.change.edits()[0].property == interpolation_property,
                    "a lone key got handles");
            // Keys at the key's own time are no neighbours, and the first key at the next time, as the evaluator
            // takes it, gets the left handle.
            KeyedChannel twins;
            auto& doc = twins.document;
            doc.apply(Change().create_child(twins.channel, "k1-twin", key_type, key_with(24, 9, "linear"))
                    .create_child(twins.channel, "k2-twin", key_type, key_with(72, 8, "linear")));
            round_trip(doc, set_key_interpolation(doc, {"k1-twin"}, Interpolation::Bezier));
            check(time_of(doc, "k1-twin", left_time_property) == Time{-f(24).flicks / 3} &&
                    time_of(doc, "k1-twin", right_time_property) == Time{f(48).flicks / 3}, "the twin's handles");
            check(time_of(doc, twins.k2, left_time_property) == Time{-f(48).flicks / 3} &&
                    !doc.get("k2-twin", left_time_property), "the next key as the evaluator takes it");
            // A next key whose left handle was set keeps it.
            KeyedChannel kept;
            kept.document.apply(set_key_handles(kept.document, {kept.k2}, Time{-11}, Time{0}, 0, 0).change);
            round_trip(kept.document, set_key_interpolation(kept.document, {kept.k1}, Interpolation::Bezier));
            check(time_of(kept.document, kept.k2, left_time_property) == Time{-11}, "a set left handle was replaced");
            // Keys the index cannot read are no neighbours.
            KeyedChannel unread;
            unread.document.apply(Change().create_child(unread.channel, "nan-key", key_type,
                    {{time_property, f(48)}, {value_property, std::numeric_limits<double>::quiet_NaN()}}));
            round_trip(unread.document, set_key_interpolation(unread.document, {unread.k1}, Interpolation::Bezier));
            check(time_of(unread.document, unread.k1, right_time_property) == Time{f(48).flicks / 3},
                    "an unreadable key was a neighbour");
        }},
        {"bezier_changes_only_the_segments_beside_the_key", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            AnimationIndex index(document, setup.sequence);
            const auto before = shown_x(index, -10, 100);
            round_trip(document, set_key_interpolation(document, {setup.k1}, Interpolation::Bezier));
            const auto after = shown_x(index, -10, 100);
            bool changed = false;
            for (std::int64_t n = -10; n <= 100; ++n) {
                const auto i = std::size_t(n + 10);
                // Up to and on k1, and from k2 on, nothing moves; at each key the value keeps its bits.
                if (n <= 24 || n >= 72) check(same_bits(after[i], before[i]), "a value outside k1's segment changed");
                changed = changed || !same_bits(after[i], before[i]);
            }
            check(changed, "the segment after k1 did not change");
            for (const auto* key : {"k0", "k1", "k2"})
                check(same_bits(shown(index, time_of(document, key, time_property)).translation.x,
                        value_of(document, key)), "a key's own value changed");
            // With k0 a Bezier, a key inserted after it reads as k0's segment end: its new left handle shapes it.
            round_trip(document, set_key_interpolation(document, {setup.k0}, Interpolation::Bezier));
            round_trip(document, insert_key(document, setup.channel, f(12), 0.25, Interpolation::Linear));
            const auto inserted = keys_of(document, setup.channel).back();
            const auto bent = shown_x(index, -10, 100);
            round_trip(document, set_key_interpolation(document, {inserted}, Interpolation::Bezier));
            const auto curved = shown_x(index, -10, 100);
            bool before_changed = false;
            for (std::int64_t n = -10; n <= 100; ++n) {
                const auto i = std::size_t(n + 10);
                if (n <= 0 || n >= 24) check(same_bits(curved[i], bent[i]), "a value beyond the key's segments moved");
                if (n > 0 && n < 12) before_changed = before_changed || !same_bits(curved[i], bent[i]);
            }
            check(before_changed, "the previous Bezier segment did not read the new left handle");
            check(same_bits(shown(index, f(12)).translation.x, 0.25), "the inserted key's value");
            // Linear and constant keep the handles and change only the segment after the key.
            const auto bezier = shown_x(index, -10, 100);
            round_trip(document, set_key_interpolation(document, {setup.k1}, Interpolation::Constant));
            const auto held = shown_x(index, -10, 100);
            for (std::int64_t n = -10; n <= 100; ++n) {
                const auto i = std::size_t(n + 10);
                if (n <= 24 || n >= 72) check(same_bits(held[i], bezier[i]), "constant moved another segment");
                else check(held[i] == 1, "constant does not hold k1's value");
            }
            check(time_of(document, setup.k1, right_time_property) == Time{f(48).flicks / 3}, "constant cleared");
            check(set_key_interpolation(document, {setup.k1}, Interpolation::Constant).change.empty(), "unchanged");
        }},
        {"key_edits_refuse_at_the_time_limit", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            const auto& k0 = setup.k0;
            check(set_key_times(document, {{k0, Time{time_limit + 1}}}).refusal ==
                    "A time must lie within about 74 days of zero.", "time");
            check(set_key_times(document, {{k0, Time{-time_limit}}}).refusal.empty(), "the negative limit");
            check(set_key_values(document, {k0}, INFINITY).refusal == "A value must be a finite number.", "value");
            check(set_key_handles(document, {k0}, Time{1}, Time{0}, 0, 0).refusal ==
                    "The left handle must lie before its key and the right handle after it.", "handles");
            check(set_key_values(document, {}, 1).refusal == "Select a key." &&
                    set_key_values(document, {"clip-1"}, 1).refusal == "The key does not exist.", "targets");
            const std::string beyond = "A time must lie within about 74 days of zero.";
            const std::string finite = "A value must be a finite number.";
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            check(set_key_times(document, {{k0, Time{-time_limit - 1}}}).refusal == beyond &&
                    set_key_times(document, {{k0, Time{int64_min}}}).refusal == beyond &&
                    set_key_times(document, {{k0, Time{int64_max}}}).refusal == beyond, "times beyond the limit");
            check(insert_key(document, setup.channel, Time{time_limit + 1}, 1).refusal == beyond &&
                    insert_key(document, setup.channel, f(1), nan).refusal == finite &&
                    insert_key(document, setup.channel, f(1), -INFINITY).refusal == finite, "insert");
            check(set_key_values(document, {k0}, nan).refusal == finite, "a NaN value");
            check(set_key_handles(document, {k0}, Time{-time_limit - 1}, Time{0}, 0, 0).refusal == beyond &&
                    set_key_handles(document, {k0}, Time{0}, Time{time_limit + 1}, 0, 0).refusal == beyond &&
                    set_key_handles(document, {k0}, Time{0}, Time{0}, nan, 0).refusal == finite &&
                    set_key_handles(document, {k0}, Time{0}, Time{0}, 0, INFINITY).refusal == finite, "handles");
            check(set_key_handles(document, {k0}, Time{0}, Time{-1}, 0, 0).refusal ==
                    "The left handle must lie before its key and the right handle after it.", "a right handle before");
            // The limits are accepted, and the accepted edits apply and undo exactly.
            AnimationIndex live(document, setup.sequence);
            round_trip(document, set_key_times(document, {{k0, Time{-time_limit}}}));
            round_trip(document, set_key_times(document, {{setup.k1, Time{time_limit}}}));
            round_trip(document, insert_key(document, setup.channel, Time{time_limit}, 4));
            round_trip(document, insert_key(document, setup.channel, Time{-time_limit + 1}, 4));
            round_trip(document, set_key_handles(document, {setup.k2}, Time{-time_limit}, Time{time_limit}, -1e300,
                    1e300));
            round_trip(document, set_key_values(document, {setup.k2}, -std::numeric_limits<double>::max()));
            check(time_of(document, k0, time_property) == Time{-time_limit} &&
                    value_of(document, keys_of(document, setup.channel)[3]) == 4, "the edits at the limit");
            check_index_current(document, live);
        }},
        {"key_edits_refuse_in_order", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            const Time far{time_limit + 1};
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            const std::string no_key = "The key does not exist.",
                    beyond = "A time must lie within about 74 days of zero.",
                    finite = "A value must be a finite number.",
                    sides = "The left handle must lie before its key and the right handle after it.";
            check(set_key_times(document, {{setup.k0, far}, {"missing", Time{0}}}).refusal == no_key &&
                    set_key_times(document, {{setup.channel, Time{0}}}).refusal == no_key, "a key before a time");
            check(set_key_times(document, {}).refusal == "Select a key." &&
                    set_key_interpolation(document, {}, Interpolation::Linear).refusal == "Select a key." &&
                    set_key_handles(document, {}, Time{0}, Time{0}, 0, 0).refusal == "Select a key.", "no key");
            check(set_key_values(document, {setup.k0, "cube-1"}, nan).refusal == no_key &&
                    set_key_interpolation(document, {"clip-k"}, Interpolation::Linear).refusal == no_key &&
                    set_key_handles(document, {"missing"}, far, Time{0}, nan, 0).refusal == no_key, "a key first");
            check(insert_key(document, "missing", far, nan).refusal == "The channel does not exist." &&
                    insert_key(document, setup.channel, far, nan).refusal == beyond, "a channel, then a time");
            check(set_key_handles(document, {setup.k0}, far, Time{-1}, nan, 0).refusal == beyond &&
                    set_key_handles(document, {setup.k0}, Time{1}, Time{-1}, nan, 0).refusal == finite &&
                    set_key_handles(document, {setup.k0}, Time{1}, Time{-1}, 0, 0).refusal == sides,
                    "a time, then a value, then the sides");
            // A key off the schema's places is none.
            document.apply(Change().create_child("cube-1", "stray-key", key_type, key_at(0, 1))
                    .create_child("cube-1", "stray-channel", channel_type, channel_of("cube-1", "translation.y")));
            check(set_key_values(document, {"stray-key"}, 1).refusal == no_key &&
                    insert_key(document, "stray-channel", Time{0}, 1).refusal == "The channel does not exist.",
                    "an item off the schema");
            // An edit that changes nothing builds an empty change without a reason.
            for (const auto& edit : {set_key_times(document, {{setup.k1, f(24)}}),
                         set_key_values(document, {setup.k1, setup.k1}, 1),
                         set_key_interpolation(document, {setup.k0}, Interpolation::Linear),
                         set_key_handles(document, {setup.k0}, Time{0}, Time{0}, 0, 0),
                         insert_key(document, setup.channel, f(72), 3)})
                check(edit.change.empty() && edit.refusal.empty(), "an unchanged value was set");
        }},
        {"key_times_judge_the_end_state", [] {
            KeyedChannel setup;
            auto& document = setup.document;
            const auto &k0 = setup.k0, &k1 = setup.k1, &k2 = setup.k2, &channel = setup.channel;
            AnimationIndex live(document, setup.sequence);
            // Two keys trade times: nothing collides and nothing goes.
            auto edit = set_key_times(document, {{k0, f(24)}, {k1, f(0)}});
            check(edit.change.edits().size() == 2, "a swap removed a key");
            round_trip(document, edit);
            check(time_of(document, k0, time_property) == f(24) && time_of(document, k1, time_property) == f(0),
                    "the swap");
            check_index_current(document, live);
            // Every key of the channel moved by one delta keeps its order and never collides with itself.
            round_trip(document, set_key_times(document, {{k0, f(48)}, {k1, f(24)}, {k2, f(96)}}));
            check(keys_of(document, channel).size() == 3 && one_readable_key_per_time(document, channel), "a block");
            check_index_current(document, live);
            // A key moved onto another one replaces it in the same change, and undo brings it back.
            const Document whole(document);
            edit = set_key_times(document, {{k2, f(48)}});
            check(edit.change.edits().size() == 2, "a set and a removal");
            const auto undo = round_trip(document, edit);
            check(!document.contains(k0) && value_of(document, k2) == 3 && one_readable_key_per_time(document, channel),
                    "the key landed on was kept");
            check_index_current(document, live);
            document.apply(undo);
            check(same_document(document, whole), "undo did not bring the replaced key back");
            check_index_current(document, live);
            // Two listed keys that land on one time leave the later sibling; a key listed twice takes its last entry.
            round_trip(document, set_key_times(document, {{k2, f(5)}, {k1, f(5)}, {k1, f(7)}, {k0, f(7)}}));
            check(document.contains(k2) && !document.contains(k0) && document.contains(k1) &&
                    time_of(document, k1, time_property) == f(7) && time_of(document, k2, time_property) == f(5),
                    "listed keys at one time");
            check(one_readable_key_per_time(document, channel), "two readable keys at one time");
            check_index_current(document, live);
            // A key the index cannot read moves without removing one, and is not removed by one.
            document.apply(Change().create_child(channel, "nan-key", key_type,
                    {{time_property, f(30)}, {value_property, std::numeric_limits<double>::quiet_NaN()}}));
            edit = set_key_times(document, {{"nan-key", f(5)}});
            check(edit.change.edits().size() == 1, "an unreadable key removed one");
            round_trip(document, edit);
            round_trip(document, set_key_times(document, {{k1, f(5)}}));
            check(document.contains("nan-key") && !document.contains(k2), "an unreadable key was removed");
            check_index_current(document, live);
            // A key may leave its clip's window, and a channel of other keys is untouched.
            round_trip(document, set_key_times(document, {{k1, f(-300)}}));
            check(time_of(document, k1, time_property) == f(-300), "a key outside its clip");
            check_index_current(document, live);
        }},
        {"moved_keys_never_share_a_time_at_random", [] {
            std::mt19937 random(1);
            KeyedChannel setup;
            auto& document = setup.document;
            const auto& channel = setup.channel;
            AnimationIndex live(document, setup.sequence);
            int removed = 0, moved = 0;
            for (int round = 0; round < 300; ++round) {
                // New keys take free times, so only a builder could make two keys share one.
                while (keys_of(document, channel).size() < 8) {
                    const auto value = random() % 10 == 0 ? std::numeric_limits<double>::quiet_NaN() :
                            double(random() % 100);
                    const auto time = f(std::int64_t(random() % 12));
                    const auto taken = keys_of(document, channel);
                    if (std::any_of(taken.begin(), taken.end(),
                            [&](const std::string& key) { return time_of(document, key, time_property) == time; }))
                        continue;
                    document.apply(Change().create_child(channel, "key-" + std::to_string(round) + "-" +
                            std::to_string(taken.size()), key_type, {{time_property, time}, {value_property, value}}));
                }
                const auto keys = keys_of(document, channel);
                std::vector<KeyTime> times;
                if (random() % 3 == 0) {
                    const auto delta = f(std::int64_t(random() % 7) - 3);
                    for (const auto& key : keys) times.push_back({key, time_of(document, key, time_property) + delta});
                } else {
                    for (auto count = 1 + random() % 4; count > 0; --count)
                        times.push_back({keys[random() % keys.size()], f(std::int64_t(random() % 12))});
                }
                const auto edit = set_key_times(document, times);
                if (edit.change.empty()) continue;
                const auto size = document.size();
                round_trip(document, edit);
                removed += int(size - document.size());
                ++moved;
                check(one_readable_key_per_time(document, channel), "two readable keys share a time");
                for (const auto& entry : times) {
                    if (!document.contains(entry.key)) continue;
                    // A listed key that stays is at its last listed time.
                    Time last;
                    for (const auto& other : times)
                        if (other.key == entry.key) last = other.time;
                    check(time_of(document, entry.key, time_property) == last, "a listed key is not at its time");
                }
                check_index_current(document, live);
            }
            check(moved > 200 && removed > 25, "the rounds did too little");
        }},
        {"key_builders_reach_a_live_index_and_undo_exactly", [] {
            auto document = split_fixture();
            AnimationIndex live(document, "sequence-1");
            std::vector<Change> undo;
            const auto step = [&](const AnimationEdit& edit) {
                undo.push_back(round_trip(document, edit));
                check_index_current(document, live);
            };
            step(insert_key(document, "channel-y", frame(35), 4, Interpolation::Constant));
            step(insert_key(document, "channel-y", frame(20), -3));
            step(set_key_values(document, {"key-x0", "key-y50"}, 2.5));
            step(set_key_interpolation(document, {"key-x0", "key-y20", "key-z0"}, Interpolation::Bezier));
            step(set_key_handles(document, {"key-x30"}, Time{-frame(2).flicks}, frame(3), 1, -1));
            step(set_key_times(document, {{"key-x0", frame(10)}, {"key-x60", frame(30)}, {"key-c40", frame(-5)}}));
            step(set_key_interpolation(document, {"key-y50"}, Interpolation::Constant));
            step(set_key_times(document, {{"key-z0", frame(40)}}));
            while (!undo.empty()) {
                document.apply(undo.back());
                undo.pop_back();
                check_index_current(document, live);
            }
            check(same_document(document, split_fixture()), "undoing every edit did not restore the fixture");
        }},
        {"adjacent_key_times_map_through_clips", [] {
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            document.apply(add_sequence(document).change);
            const auto sequence = first_sequence(document);
            const auto track = document.children(sequence)[0];
            // a clip starting at frame 10 with offset 4 holds a key at content frame 6: sequence frame 12
            document.apply(Change().create_child(track, "clip-o", clip_type,
                    clip_at(f(10).flicks, f(30).flicks, f(4).flicks))
                    .create_child("clip-o", "channel-o", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-o", "inside", key_type, key_with(6, 1, "linear"))
                    .create_child("channel-o", "before-start", key_type, key_with(2, 2, "linear"))
                    .create_child("channel-o", "at-end", key_type, key_with(34, 3, "linear")));
            check(adjacent_key_time(document, sequence, f(0), true) == f(12) &&
                !adjacent_key_time(document, sequence, f(12), true) &&
                adjacent_key_time(document, sequence, f(20), false) == f(12), "neighbors");
            check(!adjacent_key_time(document, sequence, f(12), false) &&
                    adjacent_key_time(document, sequence, f(12) - Time{1}, true) == f(12) &&
                    adjacent_key_time(document, sequence, f(12) + Time{1}, false) == f(12), "strictly");
            check(adjacent_key_time(document, sequence, Time{int64_min}, true) == f(12) &&
                    adjacent_key_time(document, sequence, Time{int64_max}, false) == f(12) &&
                    !adjacent_key_time(document, sequence, Time{int64_max}, true) &&
                    !adjacent_key_time(document, sequence, Time{int64_min}, false), "the int64 extremes");
            // A split leaves every key in both halves; the copies outside their half's window are not stepped to.
            document.apply(split_clip(document, "clip-o", f(20)).change);
            check(adjacent_key_time(document, sequence, f(0), true) == f(12) &&
                    !adjacent_key_time(document, sequence, f(12), true) &&
                    adjacent_key_time(document, sequence, f(40), false) == f(12), "the split's copies");
            // Every animation track counts, and unreadable keys do not.
            document.apply(add_track(document, sequence).change);
            const auto second = document.children(sequence).back();
            document.apply(add_clip(document, second, f(-20), f(200)).change);
            const auto clip = document.children(second).back();
            document.apply(Change().create_child(clip, "channel-2", channel_type, channel_of("cube-1", "translation.y"))
                    .create_child("channel-2", "k-30", key_type, key_with(10, 1, "linear"))
                    .create_child("channel-2", "k-60", key_type, key_with(80, 1, "linear"))
                    .create_child("channel-2", "k-nan", key_type, {{time_property, f(30)},
                            {value_property, std::numeric_limits<double>::quiet_NaN()}}));
            check(adjacent_key_time(document, sequence, f(12), true) == f(60) &&
                    adjacent_key_time(document, sequence, f(12), false) == f(-10) &&
                    adjacent_key_time(document, sequence, f(60), false) == f(12), "a second track");
            document.apply(Change().unset("channel-2", channel_property_property));
            check(!adjacent_key_time(document, sequence, f(12), true), "a channel the index skips counted");
            check(!adjacent_key_time(document, "missing", f(0), true) &&
                    !adjacent_key_time(document, track, f(0), true), "no sequence");
        }},
        {"adjacent_key_times_step_to_what_the_timeline_shows", [] {
            // A sequence from add_sequence() whose first track is muted and holds a key at frame 10, a video track
            // with a key at frame 20, an unreadable key at frame 30, and a clip split at frame 50 whose right half then
            // moves to frame 150 with its keys: the copy of the key at content frame 45 maps to frame 145, before the
            // half's window, and the key at content frame 70 shows at frame 170.
            Document document;
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            document.apply(add_sequence(document).change);
            const auto sequence = first_sequence(document);
            const auto muted = document.children(sequence)[0];
            document.apply(add_track(document, sequence).change);
            document.apply(add_track(document, sequence).change);
            const auto video = document.children(sequence)[1], open = document.children(sequence)[2];
            document.apply(Change().set(muted, mute_property, true).set(video, kind_property, std::string("video"))
                    .create_child(muted, "muted-clip", clip_type, clip_at(0, f(100).flicks))
                    .create_child("muted-clip", "muted-x", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("muted-x", "muted-key", key_type, key_with(10, 1, "linear"))
                    .create_child(video, "video-clip", clip_type, clip_at(0, f(100).flicks))
                    .create_child("video-clip", "video-x", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("video-x", "video-key", key_type, key_with(20, 1, "linear"))
                    .create_child(open, "open-clip", clip_type, clip_at(0, f(100).flicks))
                    .create_child("open-clip", "open-x", channel_type, channel_of("cube-1", "translation.y"))
                    .create_child("open-x", "nan-key", key_type,
                            {{time_property, f(30)}, {value_property, std::numeric_limits<double>::quiet_NaN()}})
                    .create_child("open-x", "split-key", key_type, key_with(45, 2, "linear"))
                    .create_child("open-x", "last-key", key_type, key_with(70, 3, "linear")));
            document.apply(split_clip(document, "open-clip", f(50)).change);
            const auto right = document.children(open)[1];
            document.apply(set_clip_ranges(document, {{right, f(150), f(50)}}).change);
            // A muted track's key is stepped to, as the timeline draws it greyed.
            check(adjacent_key_time(document, sequence, f(0), true) == f(10) &&
                    adjacent_key_time(document, sequence, f(15), false) == f(10), "a muted track's key");
            // A video track's key is not.
            check(adjacent_key_time(document, sequence, f(25), false) == f(10), "a video track's key");
            // An unreadable key is not.
            check(adjacent_key_time(document, sequence, f(25), true) == f(45), "an unreadable key");
            // The split's copy of the key at content frame 45 lies outside the moved half's window.
            check(adjacent_key_time(document, sequence, f(45), true) == f(170) &&
                    adjacent_key_time(document, sequence, f(170), false) == f(45), "a hidden copy");
        }},
    });
}
