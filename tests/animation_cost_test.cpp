#include "animation_test_harness.hpp"
#include "cost.hpp"

#include <chrono>
#include <cstdlib>
#include <new>

using namespace rmlui_visual;
using namespace animation_test;

namespace {

// Every allocation in this executable, so a test can see that a steady evaluation makes none.
std::size_t allocations = 0;

}

void* operator new(std::size_t size) {
    ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

// The same queries among n keys, so a lookup that walks the keys shows as a cost that grows with n.
Trial lookups(int n, int queries) {
    std::mt19937 random(1);
    auto keys = std::make_shared<std::vector<Key>>(random_keys(random, n));
    std::uniform_int_distribution<std::int64_t> any_time(keys->front().time.flicks, keys->back().time.flicks);
    auto times = std::make_shared<std::vector<Time>>();
    times->reserve(queries);
    for (int i = 0; i < queries; ++i) times->push_back(Time{any_time(random)});
    return timed([] {}, [keys, times] {
        double sum = 0;
        for (const auto time : *times) sum += *evaluate_keys(*keys, time);
        check(std::isfinite(sum), "a lookup gave a non-finite value");
    });
}

// Sums the translations it receives and allocates nothing, for the cost and allocation tests.
class Tally : public OverrideSink {
public:
    double sum = 0;
    std::size_t sets = 0;
    void set(std::string_view, std::string_view, DocumentValue value) override {
        ++sets;
        if (const auto* transform = std::get_if<Transform>(&value)) sum += transform->translation.x;
    }
};

// One clip of sequence-1 from 0 to 1000 with n channels, each driving the translation.x of a cube of its own through
// keys at 0, 100, 200 and on, valued 0, 1, 2 and on.
Document many_channels(int n, int keys) {
    Document document;
    Change change;
    change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
            .create_child("track-1", "clip-1", clip_type, clip_at(0, 1000));
    for (int i = 0; i < n; ++i) {
        const auto cube = "cube-" + std::to_string(i), channel = "channel-" + std::to_string(i);
        change.create(cube, "cube", {{"transform", Transform{}}})
                .create_child("clip-1", channel, channel_type, channel_of(cube, "translation.x"));
        for (int k = 0; k < keys; ++k)
            change.create_child(channel, channel + "-key-" + std::to_string(k), key_type, key_at(k * 100, k));
    }
    document.apply(change);
    return document;
}

// A clip of n channels with two keys each, and its index.
struct ChannelClip {
    Document document;
    AnimationIndex index;
    explicit ChannelClip(int channels) : document(many_channels(channels, 2)), index(document, "sequence-1") {}
};

// The clips of 5,000 and 40,000 channels that the cost cases compare, built once at first use and shared, because the
// larger one takes most of a second to build. The cases only read them.
ChannelClip& channel_clip(bool large) {
    static ChannelClip small(5000), big(40000);
    return large ? big : small;
}

// Adds unrelated objects in groups of ten: a cube, and a channel of sequence-2 with eight keys that drives it.
void add_unrelated(Document& document, int objects) {
    Change change;
    change.create("sequence-2", sequence_type).create_child("sequence-2", "track-u", track_type)
            .create_child("track-u", "clip-u", clip_type, clip_at(0, 1000));
    for (int i = 0; i < objects / 10; ++i) {
        const auto cube = "unrelated-" + std::to_string(i), channel = "unrelated-channel-" + std::to_string(i);
        change.create(cube, "cube", {{"transform", Transform{}}})
                .create_child("clip-u", channel, channel_type, channel_of(cube, "translation.x"));
        for (int k = 0; k < 8; ++k)
            change.create_child(channel, channel + "-key-" + std::to_string(k), key_type, key_at(k * 100, k));
    }
    document.apply(change);
}

// n clips of 100 flicks one after another on track-1, each with one channel of eight keys on cube-1.
Document many_clips(int n) {
    Document document;
    Change change;
    change.create("cube-1", "cube", {{"transform", Transform{}}}).create("sequence-1", sequence_type)
            .create_child("sequence-1", "track-1", track_type);
    for (int i = 0; i < n; ++i) {
        const auto clip = "clip-" + std::to_string(i), channel = "channel-" + std::to_string(i);
        change.create_child("track-1", clip, clip_type, clip_at(i * 100, 100))
                .create_child(clip, channel, channel_type, channel_of("cube-1", "translation.x"));
        for (int k = 0; k < 8; ++k)
            change.create_child(channel, channel + "-key-" + std::to_string(k), key_type, key_at(k * 10, k));
    }
    document.apply(change);
    return document;
}

// The keys a change creates.
std::size_t created_keys(const Change& change) {
    std::size_t count = 0;
    for (const auto& edit : change.edits()) count += edit.kind == Change::Kind::Create && edit.type == key_type;
    return count;
}

// cube-1's translation.x and .y keyed at frame 0 (1 and 2) in a clip of 240 frames, and a second track whose clip holds
// a keyed channel for each of the unrelated cubes. A commit of cube-1 at frame 300 grows its clip.
struct GrowingCommit {
    Document document;
    std::unique_ptr<AnimationIndex> index;
    explicit GrowingCommit(int unrelated) {
        document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
        Transform early;
        early.translation = {1, 2, 0};
        key(document, {"cube-1", "transform", {"translation.x", "translation.y"}, early, frame(0)});
        const auto sequence = first_sequence(document);
        Change change;
        change.create_child(sequence, "u-track", track_type)
                .create_child("u-track", "u-clip", clip_type, clip_at(0, frame(240).flicks));
        for (int i = 0; i < unrelated; ++i) {
            const auto cube = "u-cube-" + std::to_string(i), channel = "u-channel-" + std::to_string(i);
            change.create(cube, "cube", {{"transform", Transform{}}})
                    .create_child("u-clip", channel, channel_type, channel_of(cube, "translation.x"));
            for (int k = 0; k < 2; ++k)
                change.create_child(channel, channel + "-key-" + std::to_string(k), key_type, key_at(k * 100, k));
        }
        document.apply(change);
        index = std::make_unique<AnimationIndex>(document, sequence);
    }
};

// m cubes, each with a track of its own whose clip of 240 frames keys its translation.x and .y at frame 0 (1 and 2).
struct GrowingGroup {
    Document document;
    std::unique_ptr<AnimationIndex> index;
    explicit GrowingGroup(int cubes) {
        Change change;
        change.create("g-sequence", sequence_type);
        for (int i = 0; i < cubes; ++i) {
            const auto n = std::to_string(i), cube = "g-cube-" + n, track = "g-track-" + n, clip = "g-clip-" + n;
            change.create(cube, "cube", {{"transform", Transform{}}})
                    .create_child("g-sequence", track, track_type)
                    .create_child(track, clip, clip_type, clip_at(0, frame(240).flicks))
                    .create_child(clip, "g-x-" + n, channel_type, channel_of(cube, "translation.x"))
                    .create_child("g-x-" + n, "g-kx-" + n, key_type, key_at(0, 1))
                    .create_child(clip, "g-y-" + n, channel_type, channel_of(cube, "translation.y"))
                    .create_child("g-y-" + n, "g-ky-" + n, key_type, key_at(0, 2));
        }
        document.apply(change);
        index = std::make_unique<AnimationIndex>(document, "g-sequence");
    }
};

// One clip of n channels on cube-1's transform, each with a key and a component name of its own that no value has.
Document distinct_components(int n) {
    Document document;
    Change change;
    change.create("cube-1", "cube", {{"transform", Transform{}}}).create("sequence-1", sequence_type)
            .create_child("sequence-1", "track-1", track_type).create_child("track-1", "clip-1", clip_type,
            clip_at(0, 1000));
    for (int i = 0; i < n; ++i) {
        const auto channel = "channel-" + std::to_string(i);
        change.create_child("clip-1", channel, channel_type, channel_of("cube-1", "w" + std::to_string(i)))
                .create_child(channel, "key-" + std::to_string(i), key_type, key_at(0, 1));
    }
    document.apply(change);
    return document;
}

// A sequence whose track holds clips one after another, each 100 flicks per key long with one channel of keys at
// content times 50, 150, 250 and on, so a nearest key lies in the clip that holds a time or in its neighbour.
Document keyed_clips(int clips, int keys) {
    Document document;
    Change change;
    change.create("cube-1", "cube", {{"transform", Transform{}}}).create("sequence-1", sequence_type)
            .create_child("sequence-1", "track-1", track_type);
    for (int i = 0; i < clips; ++i) {
        const auto clip = "clip-" + std::to_string(i), channel = "channel-" + std::to_string(i);
        change.create_child("track-1", clip, clip_type, clip_at(std::int64_t(i) * 100 * keys, 100 * keys))
                .create_child(clip, channel, channel_type, channel_of("cube-1", "translation.x"));
        for (int k = 0; k < keys; ++k)
            change.create_child(channel, channel + "-key-" + std::to_string(k), key_type, key_at(k * 100 + 50, k));
    }
    document.apply(change);
    return document;
}

}

int main() {
    return run_cases("animation_cost_test.cpp", {
        {"lookup_cost_is_logarithmic", [] {
            // The same 50,000 lookups among 1,024 and 8,192 keys; a walk over the keys would cost eight times more.
            check(constant_cost(lookups(1024, 50'000), lookups(8192, 50'000)),
                    "a lookup grows with the number of keys");
        }},
        {"state_cost_follows_the_pairs_channels", [] {
            // The state of one pair asked in a clip of n and of 8n channels: a bound of 3.
            const auto run = [](ChannelClip& clip) {
                int keyed = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 40000; ++i)
                    keyed += clip.index.state(Time{i % 2 * 100}, "cube-0", "transform", "translation.x") ==
                            PropertyState::Keyed;
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(keyed == 40000, "a key was not reported");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(channel_clip(false)); }, [&] { return run(channel_clip(true)); }),
                    "a state walks every channel of the clip");
        }},
        {"keying_costs_the_objects_own_channels", [] {
            // One object keyed among n and among 8n other animated channels in its clip: a bound of 3.
            const auto run = [](ChannelClip& clip) {
                std::size_t edits = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 2000; ++i)
                    edits += key_property(clip.document, {"cube-0", "transform", {"translation.x"}, at_x(i),
                            Time{50}}).change.edits().size();
                const auto elapsed = std::chrono::steady_clock::now() - start;
                // The key, and the zero facing handles of its neighbours, the same for every run.
                const auto per = key_property(clip.document, {"cube-0", "transform", {"translation.x"}, at_x(0),
                        Time{50}}).change.edits().size();
                check(per >= 1 && edits == 2000 * per, "a key was not built");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(channel_clip(false)); }, [&] { return run(channel_clip(true)); }),
                    "keying walks every channel of the clip");
        }},
        {"value_and_animates_cost_the_pairs_channels", [] {
            // The value of one pair, and whether a component animates, asked in a clip of n and of 8n channels: a
            // bound of 3.
            const auto run = [](ChannelClip& clip) {
                double sum = 0;
                int animated = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 40000; ++i) {
                    sum += shown(clip.index, Time{i % 2 * 100}, "cube-0").translation.x;
                    animated += clip.index.animates("cube-0", "transform", "translation.x");
                }
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(sum == 20000 && animated == 40000, "the values were not read");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(channel_clip(false)); }, [&] { return run(channel_clip(true)); }),
                    "a value walks every channel of the clip");
        }},
        {"a_key_edit_costs_its_channel", [] {
            // A key created, revalued and removed in a clip of n and of 8n channels, each followed by a read of the
            // index, as a group of commits reads it after each run: a bound of 3.
            const auto run = [](ChannelClip& clip) {
                double sum = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 400; ++i) {
                    clip.document.apply(Change().create_child("channel-0", "extra", key_type, key_at(50, i)));
                    sum += shown(clip.index, Time{50}, "cube-0").translation.x;
                    clip.document.apply(Change().set("extra", value_property, double(i + 1)));
                    sum += shown(clip.index, Time{50}, "cube-0").translation.x;
                    clip.document.apply(Change().remove("extra"));
                    sum += shown(clip.index, Time{50}, "cube-0").translation.x;
                }
                const auto elapsed = std::chrono::steady_clock::now() - start;
                // Each round reads i, then i + 1, then 0.5 between the keys at 0 and 100.
                check(sum == 79800 + 80200 + 200, "the keys were not read");
                return Seconds(elapsed);
            };
            ChannelClip small(500), large(4000);
            check(constant_cost([&] { return run(small); }, [&] { return run(large); }),
                    "a key edit refills its whole clip");
        }},
        {"commit_costs_the_objects_own_channels", [] {
            // One object's commit among n and among 8n other animated channels in its clip: a bound of 3.
            const auto run = [](ChannelClip& clip) {
                std::size_t edits = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 2000; ++i)
                    edits += commit_value(clip.document, clip.index, {"cube-0", "transform", at_x(i + 1), Time{50}})
                            .change.edits().size();
                const auto elapsed = std::chrono::steady_clock::now() - start;
                const auto per = commit_value(clip.document, clip.index, {"cube-0", "transform", at_x(1), Time{50}})
                        .change.edits().size();
                check(per >= 1 && edits == 2000 * per, "a commit was not built");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(channel_clip(false)); }, [&] { return run(channel_clip(true)); }),
                    "a commit walks every channel of the clip");
        }},
        {"a_growing_commit_costs_its_property_not_the_document", [] {
            // The same commits, each growing cube-1's clip, among n and 8n unrelated cubes with channels in another
            // clip: a bound of 3.
            GrowingCommit small(2000), large(16000);
            const auto run = [](GrowingCommit& setup) {
                std::size_t keys = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 300; ++i) {
                    const auto edit = commit_value(setup.document, *setup.index, {"cube-1", "transform",
                            at_x(10 + i), frame(300)});
                    check(grows_a_clip(setup.document, edit.change), "the commit did not grow the clip");
                    keys += created_keys(edit.change);
                }
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(keys == 600, "x and y were not keyed");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(small); }, [&] { return run(large); }),
                    "a growing commit costs the document");
        }},
        {"a_value_costs_the_tracks_that_hold_its_channels", [] {
            // One cube's value among n and 8n tracks that animate other cubes: a bound of 3.
            GrowingGroup small(1000), large(8000);
            const auto run = [](GrowingGroup& group) {
                double sum = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 0; i < 10000; ++i) sum += shown(*group.index, Time{i % 2}, "g-cube-0").translation.y;
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(sum == 20000, "the value was not read");
                return Seconds(elapsed);
            };
            check(constant_cost([&] { return run(small); }, [&] { return run(large); }),
                    "a value walks every track");
        }},
        {"a_group_of_growing_commits_is_linear", [] {
            // m cubes on tracks of their own, each committed and applied in turn so that its clip grows: m against
            // 8m, a bound of 24.
            const auto trial = [](int cubes) {
                struct Reset {
                    Document document;
                    AnimationIndex index;
                    explicit Reset(const Document& src) : document(src), index(document, "g-sequence") {}
                };
                auto base = std::make_shared<Document>(GrowingGroup(cubes).document);
                auto setup = std::make_shared<std::unique_ptr<Reset>>();
                return timed([setup, base] { *setup = std::make_unique<Reset>(*base); }, [setup, cubes] {
                    auto& group = **setup;
                    std::size_t keys = 0;
                    for (int i = 0; i < cubes; ++i) {
                        const auto edit = commit_value(group.document, group.index, {"g-cube-" + std::to_string(i),
                                "transform", at_x(9), frame(300)});
                        keys += created_keys(edit.change);
                        group.document.apply(edit.change);
                    }
                    check(keys == std::size_t(2 * cubes), "x and y were not keyed");
                });
            };
            check(linear_cost(trial(250), trial(2000)), "a group of growing commits is not linear");
        }},
        {"steady_evaluation_does_not_allocate", [] {
            auto document = many_channels(50, 8);
            document.apply(Change().create_child("clip-1", "channel-s", channel_type, channel_of("cube-7", "scale.z"))
                    .create_child("channel-s", "key-s", key_type, key_at(0, 2)));
            auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            Tally tally;
            view_x(view, "cube-7");
            index->evaluate(Time{0}, tally);
            const auto before = allocations;
            for (std::int64_t t = 1; t <= 15; ++t) {
                view.set_time(Time{t * 37});
                check(near(view_x(view, "cube-7"), double(t * 37) / 100), "value");
                view.state("cube-7", "transform", "translation.x");
                view.state("cube-7", "transform");
                index->evaluate(Time{t}, tally);
            }
            check(allocations == before, "a steady evaluation allocated");
        }},
        {"evaluation_cost_follows_channels", [] {
            // n against 8n channels: linear against quadratic, the fastest of five runs. The bound is 32 rather than
            // the suite's 24, because the case is cache-bound at 40,000 channels: the linear code measures about 10 and
            // up to 21 on a loaded machine, and quadratic variants measure 54 to 57.
            const auto run = [](ChannelClip& clip) {
                Tally out;
                const auto start = std::chrono::steady_clock::now();
                for (int t = 0; t < 20; ++t) clip.index.evaluate(Time{t * 35}, out);
                const auto elapsed = std::chrono::steady_clock::now() - start;
                check(out.sets > 0, "nothing was evaluated");
                return Seconds(elapsed);
            };
            check(linear_cost([&] { return run(channel_clip(false)); }, [&] { return run(channel_clip(true)); }, 32),
                    "evaluation is not linear in the channels");
        }},
        {"evaluation_cost_ignores_unrelated_objects", [] {
            // The same 100 channels in a document with n and with 8n unrelated objects: a bound of 3.
            struct Setup {
                Document document;
                AnimationIndex index;
                explicit Setup(int unrelated) : document(many_channels(100, 2)), index(document, "sequence-1") {
                    add_unrelated(document, unrelated);
                }
                Seconds run() {
                    Tally out;
                    const auto start = std::chrono::steady_clock::now();
                    for (int t = 0; t < 600; ++t) index.evaluate(Time{t % 100 * 7}, out);
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    check(out.sets == 60000, "the unrelated sequence took part");
                    return elapsed;
                }
            };
            Setup small(10000), large(80000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "evaluation grows with the document");
        }},
        {"a_key_edit_costs_its_clip", [] {
            // The same key edits, each followed by an evaluation, among n and 8n clips: a bound of 3.
            struct Setup {
                Document document;
                AnimationIndex index;
                double value = 0;
                explicit Setup(int clips) : document(many_clips(clips)), index(document, "sequence-1") {}
                Seconds run() {
                    Tally out;
                    double expected = 0;
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < 400; ++i) {
                        document.apply(Change().set("channel-0-key-0", value_property, ++value));
                        index.evaluate(Time{0}, out);
                        expected += value;
                    }
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    check(out.sets == 400 && out.sum == expected, "the edits were not seen");
                    return elapsed;
                }
            };
            Setup small(1000), large(8000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "a key edit rebuilds more than its clip");
        }},
        {"creating_and_removing_keys_costs_their_channel", [] {
            // A key and a channel with eight keys, each created and removed, among n and 8n clips: a bound of 3. Only
            // the evaluations after the edits, which bring the index up to date, are timed.
            struct Setup {
                Document document;
                AnimationIndex index;
                explicit Setup(int clips) : document(many_clips(clips)), index(document, "sequence-1") {}
                Seconds run() {
                    Tally out;
                    Seconds elapsed{};
                    const auto refresh = [&] {
                        const auto start = std::chrono::steady_clock::now();
                        index.evaluate(Time{0}, out);
                        elapsed += std::chrono::steady_clock::now() - start;
                    };
                    Change channel;
                    channel.create_child("clip-0", "extra-channel", channel_type,
                            channel_of("cube-1", "translation.x"));
                    for (int k = 0; k < 8; ++k)
                        channel.create_child("extra-channel", "extra-key-" + std::to_string(k), key_type,
                                key_at(k * 10, 60 + k));
                    for (int i = 0; i < 250; ++i) {
                        // At time 0 the later of two keys, and the later of two channels, wins.
                        document.apply(Change().create_child("channel-0", "extra-key", key_type, key_at(0, 50)));
                        refresh();
                        document.apply(Change().remove("extra-key"));
                        refresh();
                        document.apply(channel);
                        refresh();
                        document.apply(Change().remove("extra-channel"));
                        refresh();
                    }
                    check(out.sets == 1000 && out.sum == 250 * 110, "the edits were not seen");
                    return elapsed;
                }
            };
            Setup small(1000), large(8000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "creating or removing a key rebuilds more than its clip");
        }},
        {"distinct_component_names_index_linearly", [] {
            // One property with n and 8n channels, each on a component name that no value has: a bound of 24.
            const auto small = distinct_components(5000), large = distinct_components(40000);
            const auto trial = [](const Document& document) {
                return timed([] {}, [&document] {
                    AnimationIndex index(document, "sequence-1");
                    check(!index.animates("cube-1", "transform", "w1"), "a component that fits nothing animates");
                });
            };
            check(linear_cost(trial(small), trial(large)), "indexing grows faster than the component names");
        }},
        {"adding_a_clip_ignores_unrelated_objects", [] {
            // A clip added to a track of 50 clips beside n and 8n unrelated objects: a bound of 3.
            struct Setup {
                Document document;
                explicit Setup(int unrelated) : document(many_clips(50)) { add_unrelated(document, unrelated); }
                Seconds run() {
                    std::size_t edits = 0;
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < 2000; ++i)
                        edits += add_clip(document, "track-1", Time{5000 + i * 10}, Time{10}).change.edits().size();
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    check(edits == 2000, "a clip was not built");
                    return elapsed;
                }
            };
            Setup small(10000), large(80000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "adding a clip grows with the document");
        }},
        {"adding_a_clip_costs_its_tracks_clips", [] {
            // The same 20 000 clips on eight tracks or on one, with a clip added to each track in turn. Adding walks the
            // track's clips once for the overlap and once for the name, so both sides walk as many clips and the caches
            // treat them alike: a bound of 3. A search of the track per clip measures about 6.
            static constexpr int clips = 20000, rounds = 5;
            const auto trial = [](int tracks) {
                auto document = std::make_shared<Document>();
                auto names = std::make_shared<std::vector<std::string>>();
                Change change;
                change.create("sequence-1", sequence_type);
                for (int t = 0; t < tracks; ++t) {
                    names->push_back("track-" + std::to_string(t));
                    change.create_child("sequence-1", names->back(), track_type);
                    for (int i = 0; i < clips / tracks; ++i)
                        change.create_child(names->back(), names->back() + "-clip-" + std::to_string(i), clip_type,
                                clip_at(i * 100, 100));
                }
                document->apply(change);
                return timed([] {}, [document, names] {
                    std::size_t edits = 0;
                    for (int i = 0; i < rounds; ++i)
                        for (const auto& track : *names)
                            edits += add_clip(*document, track, Time{clips * 100 + i * 10}, Time{10}).change.edits()
                                    .size();
                    check(edits == rounds * names->size(), "a clip was not built");
                });
            };
            check(constant_cost(trial(8), trial(1)), "adding a clip grows faster than its track's clips");
        }},
        {"moving_a_tracks_clips_together_is_linear", [] {
            // Every clip of a track of m and of 8m clips without channels moved by half a clip in one edit, as a drag
            // does: a bound of 24. A check of each moved clip against every clip of the track measures about 29.
            const auto trial = [](int clips) {
                auto document = std::make_shared<Document>();
                Change change;
                change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type);
                auto ranges = std::make_shared<std::vector<ClipRange>>();
                for (int i = 0; i < clips; ++i) {
                    const auto clip = "clip-" + std::to_string(i);
                    change.create_child("track-1", clip, clip_type, clip_at(i * 100, 100));
                    ranges->push_back({clip, Time{i * 100 + 50}, Time{100}, {}});
                }
                document->apply(change);
                return timed([] {}, [document, ranges, clips] {
                    const auto edit = set_clip_ranges(*document, *ranges);
                    check(edit.refusal.empty() && edit.change.edits().size() == std::size_t(clips),
                            "the clips were not moved");
                });
            };
            check(linear_cost(trial(4000), trial(32000)), "moving clips together is not linear");
        }},
        {"splitting_costs_its_clip_not_the_document", [] {
            // A clip of three channels split beside n and 8n unrelated objects: a bound of 3.
            struct Setup {
                Document document;
                explicit Setup(int unrelated) : document(split_fixture()) { add_unrelated(document, unrelated); }
                Seconds run() {
                    std::size_t edits = 0;
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < 1000; ++i)
                        edits += split_clip(document, "clip-s", frame(25)).change.edits().size();
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    check(edits == 1000 * 11, "the split was not built");
                    return elapsed;
                }
            };
            Setup small(10000), large(80000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "a split grows with the document");
        }},
        {"a_nearest_key_reads_only_the_clips_that_can_hold_it", [] {
            // The same steps forward and back among 500 clips of n and of 8n keys each: a bound of 3. A walk of every
            // key of the sequence measures about 8.
            struct Setup {
                Document document;
                std::int64_t end;
                explicit Setup(int keys) : document(keyed_clips(500, keys)), end(std::int64_t(500) * 100 * keys) {}
                Seconds run() {
                    std::mt19937 random(1);
                    std::size_t found = 0;
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < 100; ++i) {
                        const Time time{std::int64_t(random() % std::uint64_t(end))};
                        found += bool(adjacent_key_time(document, "sequence-1", time, i % 2 == 0));
                    }
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    check(found >= 95, "a nearest key was missed");
                    return elapsed;
                }
            };
            Setup small(16), large(128);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "a nearest key reads the keys of every clip");
        }},
        {"moving_a_channels_keys_together_is_linear", [] {
            // Every key of a channel of n and of 8n keys moved by one delta in one edit, as a drag does: a bound of 24.
            const auto trial = [](int keys) {
                auto document = std::make_shared<Document>(long_channel(keys));
                auto times = std::make_shared<std::vector<KeyTime>>();
                for (int k = 0; k < keys; ++k) times->push_back({"key-" + std::to_string(k), Time{k * 10 + 15}});
                return timed([] {}, [document, times, keys] {
                    const auto edit = set_key_times(*document, *times);
                    check(edit.refusal.empty() && edit.change.edits().size() == std::size_t(keys),
                            "the keys were not moved");
                });
            };
            check(linear_cost(trial(4000), trial(32000)), "moving keys together is not linear");
        }},
        {"bezier_on_a_channels_keys_is_linear", [] {
            // Every key of a channel of n and of 8n keys set to Bezier in one edit: a bound of 24.
            const auto trial = [](int keys) {
                auto document = std::make_shared<Document>(long_channel(keys));
                auto listed = std::make_shared<std::vector<std::string>>();
                for (int k = 0; k < keys; ++k) listed->push_back("key-" + std::to_string(k));
                return timed([] {}, [document, listed, keys] {
                    const auto edit = set_key_interpolation(*document, *listed, Interpolation::Bezier);
                    check(edit.refusal.empty() && edit.change.edits().size() == std::size_t(keys) * 3,
                            "the keys did not get handles");
                });
            };
            check(linear_cost(trial(4000), trial(32000)), "setting Bezier on many keys is not linear");
        }},
        {"inserting_a_key_costs_its_channel_not_the_document", [] {
            // Keys inserted into a channel of eight keys beside n and 8n unrelated objects: a bound of 3.
            struct Setup {
                Document document;
                explicit Setup(int unrelated) : document(many_clips(50)) { add_unrelated(document, unrelated); }
                Seconds run() {
                    std::size_t edits = 0;
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < 2000; ++i)
                        edits += insert_key(document, "channel-0", Time{1000 + i}, i).change.edits().size();
                    const auto elapsed = std::chrono::steady_clock::now() - start;
                    // The key, and the zero facing handles of its neighbours, the same for every run.
                    const auto per = insert_key(document, "channel-0", Time{1000}, 0).change.edits().size();
                    check(per >= 1 && edits == 2000 * per, "a key was not built");
                    return elapsed;
                }
            };
            Setup small(10000), large(80000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                    "inserting a key grows with the document");
        }},
    });
}
