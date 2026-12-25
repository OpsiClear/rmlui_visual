#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>

#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace animation_test {

using namespace rmlui_visual;

inline constexpr auto int64_max = std::numeric_limits<std::int64_t>::max();
inline constexpr auto int64_min = std::numeric_limits<std::int64_t>::min();

inline const std::vector<FrameRate> common_rates = {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
        FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}};

// The flicks of one frame at each common rate, in the order of common_rates.
inline const std::vector<std::int64_t> common_frame_flicks = {29'400'000, 28'224'000, 23'520'000, 11'760'000, 29'429'400,
        23'543'520, 11'771'760};

// The frame that holds the time.
inline double frame_of(Time time, FrameRate rate) {
    return std::floor(frame_at(time, rate));
}

inline bool near(double value, double expected) {
    return std::abs(value - expected) <= std::abs(expected) * 1e-12;
}

// Ten hours of frames, rounded down to whole frames.
inline std::int64_t ten_hours(FrameRate rate) {
    return 10 * 3600 * rate.numerator / rate.denominator;
}

// Frames near zero, ten hours out on either side and at the limit, where a common rate's frame times end.
inline std::vector<std::int64_t> sample_frames(FrameRate rate, std::int64_t per_frame) {
    const auto hours = ten_hours(rate), last = time_limit / per_frame;
    return {0, 1, -1, 2, -2, hours, -hours, hours + 1, -hours - 1, last, -last, last - 1, -last + 1};
}

// Each component of the value set to a number of its own, so a write that touches a neighbour shows.
inline std::vector<DocumentValue> animatable_samples() {
    Transform transform;
    transform.translation = {1, 2, 3};
    transform.rotation_degrees = {4, 5, 6};
    transform.scale = {7, 8, 9};
    return {DocumentValue(1.5), DocumentValue(Vec3{1, 2, 3}), DocumentValue(transform),
            DocumentValue(DocumentColor{0.1, 0.2, 0.3, 0.4})};
}

inline bool same_bits(double value, double expected) {
    return std::memcmp(&value, &expected, sizeof(double)) == 0;
}

// Keys at increasing times with random gaps, values, interpolations and handles, some handles beyond the segment.
inline std::vector<Key> random_keys(std::mt19937& random, int count) {
    std::uniform_int_distribution<std::int64_t> gap(1, 50'000'000);
    std::uniform_real_distribution<double> number(-1000, 1000);
    std::uniform_int_distribution<int> kind(0, 2);
    std::vector<Key> keys;
    std::int64_t time = -std::int64_t(count) * 25'000'000;
    for (int i = 0; i < count; ++i) {
        time += gap(random);
        Key key{Time{time}, number(random), Interpolation(kind(random))};
        key.left_time = Time{-gap(random) * 2};
        key.right_time = Time{gap(random) * 2};
        key.left_value = number(random);
        key.right_value = number(random);
        keys.push_back(key);
    }
    return keys;
}

// cube-1 with a transform, and sequence-1 > track-1 > clip-1 (start 0, duration 1000, offset 0) > channel-1, which
// drives cube-1's translation.x with key-1 (0 -> 0) and key-2 (100 -> 10).
inline Document build() {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
            .create("sequence-1", sequence_type)
            .create_child("sequence-1", "track-1", track_type, {{mute_property, false}})
            .create_child("track-1", "clip-1", clip_type, {{start_property, Time{0}}, {duration_property, Time{1000}},
                    {offset_property, Time{0}}})
            .create_child("clip-1", "channel-1", channel_type, {{target_property, Ref{"cube-1"}},
                    {channel_property_property, std::string("transform")},
                    {component_property, std::string("translation.x")}})
            .create_child("channel-1", "key-1", key_type, {{time_property, Time{0}}, {value_property, 0.0}})
            .create_child("channel-1", "key-2", key_type, {{time_property, Time{100}}, {value_property, 10.0}}));
    return document;
}

inline Properties channel_of(const std::string& target, const std::string& component,
        const std::string& property = "transform") {
    return {{target_property, Ref{target}}, {channel_property_property, property}, {component_property, component}};
}

inline Properties key_at(std::int64_t time, double value) {
    return {{time_property, Time{time}}, {value_property, value}};
}

inline Properties clip_at(std::int64_t start, std::int64_t duration, std::int64_t offset = 0) {
    return {{start_property, Time{start}}, {duration_property, Time{duration}}, {offset_property, Time{offset}}};
}

struct Recorded {
    std::string object, property;
    DocumentValue value;
    bool operator==(const Recorded& other) const {
        return object == other.object && property == other.property && value == other.value;
    }
};

// Records every override in the order it was set; a test assigns Recorder() to start empty.
class Recorder : public OverrideSink {
public:
    std::vector<Recorded> values;
    void set(std::string_view object, std::string_view property, DocumentValue value) override {
        values.push_back({std::string(object), std::string(property), std::move(value)});
    }
    const Recorded* last(std::string_view id, std::string_view property = "transform") const {
        for (auto it = values.rbegin(); it != values.rend(); ++it)
            if (it->object == id && it->property == property) return &*it;
        return nullptr;
    }
    // The last recorded translation.x of the object's transform, or NaN.
    double x(std::string_view id) const {
        const auto* found = last(id);
        const auto* transform = found ? std::get_if<Transform>(&found->value) : nullptr;
        return transform ? transform->translation.x : std::numeric_limits<double>::quiet_NaN();
    }
    bool has(std::string_view id) const {
        for (const auto& value : values)
            if (value.object == id) return true;
        return false;
    }
    std::size_t count(std::string_view id) const {
        std::size_t total = 0;
        for (const auto& value : values) total += value.object == id;
        return total;
    }
};

inline std::vector<Recorded> sample(const AnimationIndex& index, std::int64_t time) {
    Recorder out;
    index.evaluate(Time{time}, out);
    return std::move(out.values);
}

// The IDs of one type, in document order.
inline std::vector<std::string> of_type(const Document& document, std::string_view type) {
    std::vector<std::string> ids;
    for (const auto& id : document.preorder())
        if (document.type(id) == type) ids.push_back(id);
    return ids;
}

template <typename Value>
Value stored_or(const Document& document, std::string_view id, std::string_view property, Value fallback) {
    const auto* value = document.get(id, property);
    return value && std::holds_alternative<Value>(*value) ? std::get<Value>(*value) : fallback;
}

inline std::string fresh_id(const Document& document, std::mt19937& random, const char* prefix) {
    for (;;) {
        auto id = std::string(prefix) + std::to_string(random() % 100000);
        if (!document.contains(id)) return id;
    }
}

// Mostly times inside the clips, sometimes one at or beyond the limit.
inline Time random_time(std::mt19937& random) {
    switch (random() % 16) {
        case 0: return Time{time_limit + 1};
        case 1: return Time{-time_limit};
        default: return Time{std::int64_t(random() % 1200) - 100};
    }
}

inline double random_value(std::mt19937& random) {
    if (random() % 12 == 0) return std::numeric_limits<double>::quiet_NaN();
    return double(int(random() % 2001) - 1000) / 10;
}

inline Properties random_key(std::mt19937& random) {
    static const char* const names[] = {"constant", "linear", "bezier", "cubic"};
    return {{time_property, random_time(random)}, {value_property, random_value(random)},
            {interpolation_property, std::string(names[random() % 4])},
            {left_time_property, Time{-std::int64_t(random() % 50)}},
            {right_time_property, Time{std::int64_t(random() % 50)}},
            {left_value_property, random_value(random)}, {right_value_property, random_value(random)}};
}

// Random edits of an animated document, and undo and redo stacks of the inverses Document::apply returns, so an
// undo or a redo applies them in the order an undo stack would.
struct RandomEdits {
    static constexpr int kinds = 37;
    std::mt19937 random{1};
    std::vector<Change> undo, redo;
    // How often each kind applied a non-empty change. A Set to the value already there counts, though it changes
    // nothing.
    int applied[kinds] = {};
    bool undone = false;
};

inline constexpr const char* const random_addresses[] = {"translation.x", "translation.y", "scale.z", "w", ""};

// One edit of the kind, or an empty change when there is nothing to act on. Kinds 10 and 11, undo and redo, are
// handled by apply_random_edit.
// 0-3: add, retime or move, revalue and delete a key. 4-5: add and delete a channel. 6-8: add, move or restart and
// delete a clip. 9: mute or unmute a track. 12-14: change a channel's target, property or component. 15-16: change a
// clip's duration or offset. 17: several unrelated edits in one change. 18-20: create, remove and change the kind of a
// track. 21: a child of an unknown type under a channel. 22-29, through the structure builders, which may refuse: add a
// sequence, add a track, mute tracks, add a clip, set clip ranges, split a clip, delete items, and set a sequence's
// range or rate. 30-34, through the key builders, which may refuse: insert a key, set key times (now and then a whole
// channel moved by one delta), values, interpolations and handles. 35: move a channel to another clip or within its
// clip. 36: a key edit in one clip with a clip offset in another clip, in the same clip or both, and a channel created
// with a key, in one change without a mute.
inline Change random_change(const Document& document, std::mt19937& random, int kind) {
    const auto keys = of_type(document, key_type), channels = of_type(document, channel_type),
            clips = of_type(document, clip_type), tracks = of_type(document, track_type),
            cubes = of_type(document, "cube");
    const auto pick = [&](const std::vector<std::string>& ids) { return ids[random() % ids.size()]; };
    Change change;
    switch (kind) {
        case 0:
            if (!channels.empty()) change.create_child(pick(channels), fresh_id(document, random, "key-"), key_type,
                    random_key(random));
            break;
        case 1:
            if (keys.empty()) break;
            if (random() % 4 == 0)
                change.move(pick(keys), pick(channels), random() % 3);
            else
                change.set(pick(keys), time_property, random_time(random));
            break;
        case 2:
            if (!keys.empty()) change.set(pick(keys), value_property, random_value(random));
            break;
        case 3:
            if (!keys.empty()) change.remove(pick(keys));
            break;
        case 4: {
            if (clips.empty()) break;
            const auto channel = fresh_id(document, random, "channel-");
            const std::string property = random() % 8 == 0 ? "missing" : "transform";
            change.create_child(pick(clips), channel, channel_type,
                    channel_of(pick(cubes), random_addresses[random() % 4], property), random() % 3)
                    .create_child(channel, fresh_id(document, random, "key-"), key_type, random_key(random));
            break;
        }
        case 5:
            if (!channels.empty()) change.remove(pick(channels));
            break;
        case 6: {
            if (tracks.empty()) break;
            const auto clip = fresh_id(document, random, "clip-"), channel = fresh_id(document, random, "channel-");
            change.create_child(pick(tracks), clip, clip_type, clip_at(std::int64_t(random() % 1000) - 100,
                    1 + std::int64_t(random() % 500), std::int64_t(random() % 100) - 50), random() % 3)
                    .create_child(clip, channel, channel_type, channel_of(pick(cubes), random_addresses[random() % 4]))
                    .create_child(channel, fresh_id(document, random, "key-"), key_type, random_key(random));
            break;
        }
        case 7:
            if (clips.empty() || tracks.empty()) break;
            if (random() % 2)
                change.move(pick(clips), pick(tracks), random() % 3);
            else
                change.set(pick(clips), start_property, Time{std::int64_t(random() % 1000) - 100});
            break;
        case 8:
            if (!clips.empty()) change.remove(pick(clips));
            break;
        case 9: {
            if (tracks.empty()) break;
            const auto track = pick(tracks);
            const auto* mute = document.get(track, mute_property);
            change.set(track, mute_property, !(mute && std::get_if<bool>(mute) && std::get<bool>(*mute)));
            break;
        }
        case 12:
            if (channels.empty()) break;
            // The sequence has no transform, so a channel that names it drives nothing; no edit removes it, so the
            // reference never blocks a removal.
            change.set(pick(channels), target_property, Ref{random() % 4 == 0 ? std::string("sequence-1") :
                    pick(cubes)});
            break;
        case 13: {
            if (channels.empty()) break;
            static const char* const properties[] = {"transform", "transform", "missing", "label"};
            if (random() % 5 == 0)
                change.set(pick(channels), channel_property_property, 1.0);
            else
                change.set(pick(channels), channel_property_property, std::string(properties[random() % 4]));
            break;
        }
        case 14:
            if (channels.empty()) break;
            if (random() % 6 == 0)
                change.unset(pick(channels), component_property);
            else
                change.set(pick(channels), component_property, std::string(random_addresses[random() % 5]));
            break;
        case 15:
            if (clips.empty()) break;
            change.set(pick(clips), duration_property, random() % 10 == 0 ? Time{time_limit} :
                    Time{std::int64_t(random() % 610) - 10});
            break;
        case 16: {
            if (clips.empty()) break;
            const auto clip = pick(clips);
            switch (random() % 8) {
                case 0: change.set(clip, offset_property, Time{time_limit + 5}); break;
                case 1: change.set(clip, offset_property, 2.0); break;
                case 2: change.unset(clip, offset_property); break;
                default: change.set(clip, offset_property, Time{std::int64_t(random() % 200) - 100});
            }
            break;
        }
        case 17: {
            // Sets on existing objects and creations first, then at most one removal, so every edit stays valid.
            if (!keys.empty()) change.set(pick(keys), value_property, random_value(random));
            if (!clips.empty()) change.set(pick(clips), offset_property, Time{std::int64_t(random() % 100) - 50});
            if (!channels.empty()) {
                change.set(pick(channels), component_property, std::string(random_addresses[random() % 5]));
                change.create_child(pick(channels), fresh_id(document, random, "key-"), key_type, random_key(random));
            }
            if (!tracks.empty()) change.set(pick(tracks), mute_property, random() % 2 == 0);
            if (!keys.empty() && random() % 2) change.remove(pick(keys));
            break;
        }
        case 18: {
            // With a clip in the same change, so a new track counts at once, and a later kind change too.
            Properties properties{{mute_property, false}};
            if (random() % 3 == 0) properties[kind_property] = std::string(random() % 2 ? "video" : "animation");
            const auto track = fresh_id(document, random, "track-"), clip = fresh_id(document, random, "clip-"),
                    channel = fresh_id(document, random, "channel-");
            change.create_child("sequence-1", track, track_type, properties, random() % 3)
                    .create_child(track, clip, clip_type, clip_at(std::int64_t(random() % 400) - 100, 600))
                    .create_child(clip, channel, channel_type, channel_of(pick(cubes), random_addresses[random() % 4]))
                    .create_child(channel, fresh_id(document, random, "key-"), key_type, random_key(random));
            break;
        }
        case 19:
            // Keeps one track, so the other kinds still have somewhere to act.
            if (tracks.size() > 1) change.remove(pick(tracks));
            break;
        case 20: {
            if (tracks.empty()) break;
            const auto track = pick(tracks);
            switch (random() % 4) {
                case 0: change.set(track, kind_property, std::string("video")); break;
                case 1: change.set(track, kind_property, std::string("animation")); break;
                case 2: change.set(track, kind_property, std::int64_t(3)); break;
                default: change.unset(track, kind_property);
            }
            break;
        }
        case 21:
            if (!channels.empty()) change.create_child(pick(channels), fresh_id(document, random, "marker-"), "marker",
                    random_key(random), random() % 3);
            break;
        case 22:
            change = add_sequence(document, random() % 2 ? "" : " Extra ").change;
            break;
        case 23: {
            const auto sequences = of_type(document, sequence_type);
            change = add_track(document, random() % 4 ? "sequence-1" : pick(sequences)).change;
            break;
        }
        case 24: {
            // Usually a toggle of the first listed track, and now and then an empty list.
            std::vector<std::string> muted;
            for (auto count = random() % 4; count > 0 && !tracks.empty(); --count) muted.push_back(pick(tracks));
            const bool mute = muted.empty() || !stored_or(document, muted[0], mute_property, false);
            change = set_tracks_mute(document, muted, mute).change;
            break;
        }
        case 25: {
            if (tracks.empty()) break;
            // Half inside the sampled times, where clips often overlap, and half far after them.
            const auto start = random() % 2 ? std::int64_t(random() % 1200) - 100 :
                    2000 + std::int64_t(random() % 100000);
            change = add_clip(document, pick(tracks), Time{start}, Time{1 + std::int64_t(random() % 300)}).change;
            break;
        }
        case 26: {
            if (clips.empty()) break;
            std::vector<ClipRange> ranges;
            for (auto count = 1 + random() % 2; count > 0; --count) {
                ClipRange range{pick(clips), Time{std::int64_t(random() % 1200) - 100},
                        Time{1 + std::int64_t(random() % 400)}, {}};
                if (random() % 2) range.offset = Time{std::int64_t(random() % 200) - 100};
                ranges.push_back(range);
            }
            change = set_clip_ranges(document, ranges).change;
            break;
        }
        case 27: {
            if (clips.empty()) break;
            const auto clip = pick(clips);
            const auto start = stored_or(document, clip, start_property, Time{});
            const auto duration = stored_or(document, clip, duration_property, Time{});
            const auto inside = duration.flicks > 1 && duration.flicks < 100000 ?
                    start + Time{1 + std::int64_t(random() % std::uint64_t(duration.flicks - 1))} : start;
            change = split_clip(document, clip, inside).change;
            break;
        }
        case 28: {
            // Never sequence-1, which the index follows, and never the last track, so the other kinds keep acting.
            std::vector<std::string> items;
            for (auto count = 1 + random() % 2; count > 0; --count)
                switch (random() % 6) {
                    case 0: if (!channels.empty()) items.push_back(pick(channels)); break;
                    case 1: if (!clips.empty()) items.push_back(pick(clips)); break;
                    case 2: if (tracks.size() > 1) items.push_back(pick(tracks)); break;
                    default: if (!keys.empty()) items.push_back(pick(keys));
                }
            change = delete_items(document, items).change;
            break;
        }
        case 29:
            if (random() % 2)
                change = set_sequence_range(document, "sequence-1", Time{std::int64_t(random() % 200) - 100},
                        Time{std::int64_t(random() % 2000) - 10}).change;
            else
                change = set_sequence_rate(document, "sequence-1", random() % 3 ? FrameRate{25, 1} :
                        FrameRate{24000, 1001}).change;
            break;
        case 30:
            if (!channels.empty())
                change = insert_key(document, pick(channels), random_time(random), random_value(random),
                        Interpolation(random() % 3)).change;
            break;
        case 31: {
            if (keys.empty()) break;
            std::vector<KeyTime> times;
            if (random() % 3 == 0) {
                // Every key of one channel moved by one delta, as a drag does.
                const auto delta = Time{std::int64_t(random() % 200) - 100};
                for (const auto& key : document.children(document.parent(pick(keys)))) {
                    const auto time = stored_or(document, key, time_property, Time{});
                    if (document.type(key) == key_type && within_time_limit(time + delta))
                        times.push_back({key, time + delta});
                }
            } else {
                // Often onto the time of another key, so moved keys collide with others and with each other.
                for (auto count = 1 + random() % 3; count > 0; --count) {
                    const auto key = pick(keys);
                    const auto onto = random() % 2 != 0;
                    times.push_back({key, onto ? stored_or(document, pick(keys), time_property, Time{}) :
                            random_time(random)});
                }
            }
            change = set_key_times(document, times).change;
            break;
        }
        case 32: {
            if (keys.empty()) break;
            std::vector<std::string> listed;
            for (auto count = 1 + random() % 2; count > 0; --count) listed.push_back(pick(keys));
            change = set_key_values(document, listed, random_value(random)).change;
            break;
        }
        case 33: {
            if (keys.empty()) break;
            std::vector<std::string> listed;
            for (auto count = 1 + random() % 3; count > 0; --count) listed.push_back(pick(keys));
            change = set_key_interpolation(document, listed, Interpolation(random() % 3)).change;
            break;
        }
        case 34: {
            if (keys.empty()) break;
            std::vector<std::string> listed;
            for (auto count = 1 + random() % 2; count > 0; --count) listed.push_back(pick(keys));
            const auto left = Time{std::int64_t(random() % 60) - (random() % 10 == 0 ? 0 : 55)};
            change = set_key_handles(document, listed, left, Time{std::int64_t(random() % 60)}, random_value(random),
                    random_value(random)).change;
            break;
        }
        case 35: {
            if (channels.empty()) break;
            // Half the time a channel with a twin in its clip (the same target, property and component) moves past
            // it, which changes which of them wins; otherwise a channel moves to another clip or within its own.
            std::vector<std::pair<std::string, bool>> twinned;
            for (const auto& clip : clips) {
                const auto& children = document.children(clip);
                for (std::size_t i = 0; i < children.size(); ++i)
                    for (std::size_t j = 0; j < children.size(); ++j)
                        if (i != j && document.type(children[i]) == channel_type &&
                                document.type(children[j]) == channel_type &&
                                document.properties(children[i]) == document.properties(children[j])) {
                            twinned.emplace_back(children[i], i < j);
                            break;
                        }
            }
            if (!twinned.empty() && random() % 2) {
                const auto& [channel, before] = twinned[random() % twinned.size()];
                change.move(channel, std::string(document.parent(channel)), before ? static_cast<std::size_t>(-1) : 0);
                break;
            }
            const auto channel = pick(channels);
            const auto clip = random() % 2 ? pick(clips) : std::string(document.parent(channel));
            change.move(channel, clip, random() % 3);
            break;
        }
        case 36: {
            if (keys.empty() || clips.empty()) break;
            // Mostly a key of a channel with other keys, in a clip of sequence-1 with a window, where a new offset
            // changes what the clip shows.
            std::vector<std::string> shaping;
            for (const auto& candidate : keys) {
                const auto channel = document.parent(candidate);
                const auto clip = document.parent(channel);
                const auto track = document.type(clip) == clip_type ? document.parent(clip) : std::string_view();
                const auto duration = stored_or(document, clip, duration_property, Time{});
                if (!track.empty() && document.parent(track) == "sequence-1" && duration.flicks > 0 &&
                        duration.flicks < 100000 && document.children(channel).size() > 1)
                    shaping.push_back(candidate);
            }
            const auto key = !shaping.empty() && random() % 4 ? pick(shaping) : pick(keys);
            const std::string clip(document.parent(document.parent(key)));
            if (random() % 3 == 0)
                change.set(key, time_property, random_time(random));
            else
                change.set(key, value_property, random_value(random));
            const auto mode = random() % 3;
            std::string other;
            for (int tries = 0; tries < 4 && (other.empty() || other == clip); ++tries) other = pick(clips);
            if (mode != 1 && other != clip)
                change.set(other, offset_property, Time{std::int64_t(random() % 1000) - 500});
            if (mode != 0 && document.type(clip) == clip_type)
                change.set(clip, offset_property, Time{std::int64_t(random() % 1000) - 500});
            // A new channel rebuilds its whole clip, so it goes to the other clip when the key's clip changes too.
            // Otherwise it is half the time a twin of the key's channel in its clip, which a reorder can then make win.
            const bool twin = mode == 0 && random() % 2 && document.type(clip) == clip_type;
            const auto home = twin ? clip : other;
            if (!twin && home == clip) break;
            const auto created = fresh_id(document, random, "channel-");
            change.create_child(home, created, channel_type, twin ? document.properties(document.parent(key)) :
                    channel_of(pick(cubes), random_addresses[random() % 4]), random() % 3)
                    .create_child(created, fresh_id(document, random, "key-"), key_type, random_key(random));
            break;
        }
    }
    return change;
}

// The times where an edit of the sequence shows: every key's sequence time and every clip's start and end, each also
// one flick before and after, and the midpoints between consecutive ones, sorted. Only times within time_limit count,
// so no sum overflows. More than cap times are thinned evenly, keeping the first and the last.
inline std::vector<std::int64_t> edge_times(const Document& document, std::string_view sequence, std::size_t cap) {
    std::vector<std::int64_t> edges;
    const auto add = [&](std::int64_t time) {
        for (const std::int64_t near : {time - 1, time, time + 1}) edges.push_back(near);
    };
    const auto time_of = [&](std::string_view id, std::string_view property) -> std::optional<std::int64_t> {
        const auto* value = document.get(id, property);
        const auto* time = value ? std::get_if<Time>(value) : nullptr;
        if (!time || !within_time_limit(*time)) return std::nullopt;
        return time->flicks;
    };
    if (!document.contains(sequence)) return edges;
    for (const auto& track : document.children(sequence)) {
        if (document.type(track) != track_type) continue;
        for (const auto& clip : document.children(track)) {
            if (document.type(clip) != clip_type) continue;
            const auto start = time_of(clip, start_property), duration = time_of(clip, duration_property);
            if (!start) continue;
            add(*start);
            if (duration) add(*start + *duration);
            const auto offset = time_of(clip, offset_property).value_or(0);
            for (const auto& channel : document.children(clip)) {
                if (document.type(channel) != channel_type) continue;
                for (const auto& key : document.children(channel))
                    if (document.type(key) == key_type)
                        if (const auto time = time_of(key, time_property)) add(*start - offset + *time);
            }
        }
    }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    const auto count = edges.size();
    for (std::size_t i = 1; i < count; ++i) edges.push_back(edges[i - 1] + (edges[i] - edges[i - 1]) / 2);
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    if (edges.size() <= cap || cap < 2) return edges;
    std::vector<std::int64_t> thinned;
    for (std::size_t i = 0; i < cap; ++i) thinned.push_back(edges[i * (edges.size() - 1) / (cap - 1)]);
    return thinned;
}

// Applies one random edit and counts its kind when it changed something. After an undo, a redo follows half the time.
inline void apply_random_edit(Document& document, RandomEdits& edits) {
    auto& random = edits.random;
    const int kind = edits.undone && random() % 2 ? 11 : int(random() % RandomEdits::kinds);
    edits.undone = false;
    if (kind == 10) {
        if (edits.undo.empty()) return;
        auto inverse = std::move(edits.undo.back());
        edits.undo.pop_back();
        edits.redo.push_back(document.apply(inverse));
        edits.undone = true;
        ++edits.applied[kind];
        return;
    }
    if (kind == 11) {
        if (edits.redo.empty()) return;
        auto again = std::move(edits.redo.back());
        edits.redo.pop_back();
        edits.undo.push_back(document.apply(again));
        ++edits.applied[kind];
        return;
    }
    const auto change = random_change(document, random, kind);
    if (change.empty()) return;
    edits.undo.push_back(document.apply(change));
    edits.redo.clear();
    ++edits.applied[kind];
}

// An evaluation provider around the index that counts its evaluations.
inline EvaluationProvider counted(std::shared_ptr<AnimationIndex> index, int& calls) {
    auto provider = animation_provider(std::move(index));
    provider.evaluate = [&calls, inner = provider.evaluate](const Document& document, Time time, OverrideSink& out) {
        ++calls;
        inner(document, time, out);
    };
    return provider;
}

inline double view_x(const EvaluatedView& view, std::string_view id = "cube-1") {
    return std::get<Transform>(*view.get(id, "transform")).translation.x;
}

// The same objects, types, parents, children order and properties.
// The same objects, types, parents, children order and properties, where a NaN equals a NaN in the same place, so a
// key with a value the index cannot read compares too.
inline bool same_document(const Document& a, const Document& b) {
    if (a.preorder() != b.preorder()) return false;
    const auto same = [](const DocumentValue& x, const DocumentValue& y) {
        if (x == y) return true;
        if (x.index() != y.index() || components(x).empty()) return false;
        for (const auto& component : components(x)) {
            const auto p = *component_value(x, component), q = *component_value(y, component);
            if (p != q && !(std::isnan(p) && std::isnan(q))) return false;
        }
        return true;
    };
    for (const auto& id : a.preorder()) {
        if (a.type(id) != b.type(id) || a.parent(id) != b.parent(id)) return false;
        const auto &x = a.properties(id), &y = b.properties(id);
        if (x.size() != y.size()) return false;
        for (auto i = x.begin(), j = y.begin(); i != x.end(); ++i, ++j)
            if (i->first != j->first || !same(i->second, j->second)) return false;
    }
    return true;
}

inline std::vector<std::string> children_of_type(const Document& document, std::string_view parent, std::string_view type) {
    std::vector<std::string> ids;
    for (const auto& id : document.children(parent))
        if (document.type(id) == type) ids.push_back(id);
    return ids;
}

// Applies key_property's change, which must not be a refusal.
inline void key(Document& document, const KeyRequest& request) {
    const auto edit = key_property(document, request);
    check(edit.refusal.empty() && !edit.change.empty(), "a key was refused");
    document.apply(edit.change);
}

// A transform whose translation.x is the number.
inline Transform at_x(double x) {
    Transform transform;
    transform.translation.x = x;
    return transform;
}

// The time of a frame at 24 fps.
inline Time frame(std::int64_t number) {
    return *frame_time(number, {24, 1});
}

inline std::string first_sequence(const Document& document) {
    for (const auto& root : document.roots())
        if (document.type(root) == sequence_type) return root;
    return {};
}

inline std::string name(const Document& document, std::string_view id) {
    const auto* value = document.contains(id) ? document.get(id, "name") : nullptr;
    return value && std::holds_alternative<std::string>(*value) ? std::get<std::string>(*value) : std::string();
}

// The same type, and every component equal, which for finite numbers means the same bits but for the sign of a zero,
// as Document::apply compares them. A value without components compares whole.
inline bool same_value(const DocumentValue& value, const DocumentValue& expected) {
    if (value.index() != expected.index()) return false;
    const auto names = components(value);
    if (names.empty()) return value == expected;
    for (const auto& component : names)
        if (*component_value(value, component) != *component_value(expected, component)) return false;
    return true;
}

// The value the index shows, which must be a transform.
inline Transform shown(const AnimationIndex& index, Time time, std::string_view id = "cube-1") {
    return std::get<Transform>(*index.value(time, id, "transform"));
}

// cube-1 with a stored transform at the origin, its translation.x keyed through key_property() at frame 0 (0) and at
// frame 48 (4), in a clip of 240 frames from 0.
inline Document keyed_cube() {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
    key(document, {"cube-1", "transform", {"translation.x"}, Transform{}, frame(0)});
    key(document, {"cube-1", "transform", {"translation.x"}, at_x(4), frame(48)});
    return document;
}

// The reference that animates() is held to: a channel of the component of the stored value, with a key whose time
// lies within the limit and whose numbers are finite, in a clip of a valid window, on an unmuted animation track of
// the sequence.
inline bool animated_in(const Document& document, const std::string& sequence, std::string_view object,
        std::string_view property, std::string_view component) {
    const auto* stored = document.get(object, property);
    if (!stored || !component_value(*stored, component) || !document.contains(sequence) ||
            document.type(sequence) != sequence_type)
        return false;
    const auto finite = [&](const std::string& id, const char* name) {
        return std::isfinite(stored_or(document, id, name, 0.0));
    };
    for (const auto& track : children_of_type(document, sequence, track_type)) {
        if (stored_or(document, track, kind_property, std::string(animation_track_kind)) != animation_track_kind ||
                stored_or(document, track, mute_property, false))
            continue;
        for (const auto& clip : children_of_type(document, track, clip_type)) {
            const auto* start = document.get(clip, start_property);
            const auto* duration = document.get(clip, duration_property);
            if (!start || !duration || !std::holds_alternative<Time>(*start) ||
                    !std::holds_alternative<Time>(*duration))
                continue;
            const auto from = std::get<Time>(*start), length = std::get<Time>(*duration);
            if (!within_time_limit(from) || !within_time_limit(length) || length.flicks <= 0 ||
                    !within_time_limit(stored_or(document, clip, offset_property, Time{})) ||
                    !within_time_limit(from + length))
                continue;
            for (const auto& channel : children_of_type(document, clip, channel_type)) {
                if (stored_or(document, channel, target_property, Ref{}).id != object ||
                        stored_or(document, channel, channel_property_property, std::string()) != property ||
                        stored_or(document, channel, component_property, std::string()) != component)
                    continue;
                for (const auto& key : children_of_type(document, channel, key_type)) {
                    const auto* time = document.get(key, time_property);
                    const auto* value = document.get(key, value_property);
                    if (time && std::holds_alternative<Time>(*time) && within_time_limit(std::get<Time>(*time)) &&
                            value && std::holds_alternative<double>(*value) &&
                            std::isfinite(std::get<double>(*value)) && finite(key, left_value_property) &&
                            finite(key, right_value_property))
                        return true;
                }
            }
        }
    }
    return false;
}

// Whether the change sets a window property of a clip that the document holds, which is how a clip grows.
inline bool grows_a_clip(const Document& document, const Change& change) {
    for (const auto& edit : change.edits())
        if (edit.kind == Change::Kind::Set && document.contains(edit.id) && document.type(edit.id) == clip_type)
            return true;
    return false;
}

inline Time time_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, Time{});
}

inline std::string string_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, std::string());
}

// The same pairs in the same order with values of the same type, each component with the same bits.
inline bool same_bits(const std::vector<Recorded>& values, const std::vector<Recorded>& expected) {
    if (values.size() != expected.size()) return false;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto &value = values[i].value, &wanted = expected[i].value;
        if (values[i].object != expected[i].object || values[i].property != expected[i].property ||
                value.index() != wanted.index())
            return false;
        const auto names = components(value);
        if (names.empty() && value != wanted) return false;
        for (const auto& component : names)
            if (!same_bits(*component_value(value, component), *component_value(wanted, component))) return false;
    }
    return true;
}

// What an index of the sequence sets at every frame from first to last at 24 fps, and one flick either side of each.
inline std::vector<std::vector<Recorded>> sample(const AnimationIndex& index, std::int64_t first, std::int64_t last) {
    std::vector<std::vector<Recorded>> values;
    for (auto number = first; number <= last; ++number)
        for (const std::int64_t flicks : {-1, 0, 1}) values.push_back(sample(index, frame(number).flicks + flicks));
    return values;
}

inline std::vector<std::vector<Recorded>> sample(const Document& document, const std::string& sequence, std::int64_t first,
        std::int64_t last) {
    return sample(AnimationIndex(document, sequence), first, last);
}

inline bool same_samples(const std::vector<std::vector<Recorded>>& values,
        const std::vector<std::vector<Recorded>>& expected) {
    if (values.size() != expected.size()) return false;
    for (std::size_t i = 0; i < values.size(); ++i)
        if (!same_bits(values[i], expected[i])) return false;
    return true;
}

// Applies a builder's change, which must not be refused or empty, and checks that its inverse restores an exact copy of
// the document and that applying it again gives the same document as the first time. Returns the inverse.
inline Change round_trip(Document& document, const AnimationEdit& edit) {
    check(edit.refusal.empty() && !edit.change.empty(), "a builder refused or built nothing");
    const Document before(document);
    auto undo = document.apply(edit.change);
    const Document after(document);
    const auto redo = document.apply(undo);
    check(same_document(document, before), "undo did not restore the document");
    undo = document.apply(redo);
    check(same_document(document, after), "redo did not give the same document");
    return undo;
}

// cube-1, and from add_sequence() a sequence with one track that holds clip-a over frames 0 to 48 and clip-b over 48 to
// 96 at 24 fps.
struct TwoClips {
    Document document;
    std::string sequence, track;
    TwoClips() {
        document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
        document.apply(add_sequence(document).change);
        sequence = first_sequence(document);
        track = document.children(sequence)[0];
        document.apply(Change().create_child(track, "clip-a", clip_type, clip_at(0, frame(48).flicks))
                .create_child(track, "clip-b", clip_type, clip_at(frame(48).flicks, frame(48).flicks)));
    }
};

inline Properties key_with(std::int64_t content_frame, double value, const char* interpolation) {
    return {{time_property, frame(content_frame)}, {value_property, value},
            {interpolation_property, std::string(interpolation)}};
}

// sequence-1 with track-1 and track-2. On track-1, clip-s covers frames 0 to 96 with an offset of 12 frames: channel-x
// keys cube-1's translation.x at content frames 0 (1, linear), 30 (5, bezier with handles) and 60 (-2, constant),
// channel-y its translation.y at 20 (3) and 50 (7), and channel-c its color's r at 40 (0.5). Two hand-edited clips
// overlap clip-s and drive translation.x: an earlier sibling over frames 30 to 34 and a later one over 70 to 74. On
// track-2 a clip over frames 0 to 40 drives translation.z.
inline Document split_fixture() {
    Document document;
    auto bezier = key_with(30, 5, "bezier");
    bezier[left_time_property] = Time{-frame(4).flicks};
    bezier[left_value_property] = 2.0;
    bezier[right_time_property] = frame(9);
    bezier[right_value_property] = -3.0;
    auto after = key_with(60, -2, "constant");
    after[left_time_property] = Time{-frame(5).flicks};
    after[left_value_property] = 1.5;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}, {"color", DocumentColor{}}})
            .create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
            .create_child("track-1", "over-early", clip_type, clip_at(frame(30).flicks, frame(4).flicks))
            .create_child("over-early", "early-x", channel_type, channel_of("cube-1", "translation.x"))
            .create_child("early-x", "early-key", key_type, key_at(0, 100))
            .create_child("track-1", "clip-s", clip_type, clip_at(0, frame(96).flicks, frame(12).flicks))
            .create_child("clip-s", "channel-x", channel_type, channel_of("cube-1", "translation.x"))
            .create_child("channel-x", "key-x0", key_type, key_with(0, 1, "linear"))
            .create_child("channel-x", "key-x30", key_type, bezier)
            .create_child("channel-x", "key-x60", key_type, after)
            .create_child("clip-s", "channel-y", channel_type, channel_of("cube-1", "translation.y"))
            .create_child("channel-y", "key-y20", key_type, key_with(20, 3, "linear"))
            .create_child("channel-y", "key-y50", key_type, key_with(50, 7, "linear"))
            .create_child("clip-s", "channel-c", channel_type, channel_of("cube-1", "r", "color"))
            .create_child("channel-c", "key-c40", key_type, key_with(40, 0.5, "linear"))
            .create_child("track-1", "over-late", clip_type, clip_at(frame(70).flicks, frame(4).flicks))
            .create_child("over-late", "late-x", channel_type, channel_of("cube-1", "translation.x"))
            .create_child("late-x", "late-key", key_type, key_at(0, 200))
            .create_child("sequence-1", "track-2", track_type)
            .create_child("track-2", "clip-z", clip_type, clip_at(0, frame(40).flicks))
            .create_child("clip-z", "channel-z", channel_type, channel_of("cube-1", "translation.z"))
            .create_child("channel-z", "key-z0", key_type, key_with(0, -4, "linear"))
            .create_child("channel-z", "key-z40", key_type, key_with(40, 4, "linear")));
    return document;
}

// sequence-1 > track-1 with clip-x (channel-x with key-x1 and key-x2) and clip-y (channel-y with key-y, and channel-w
// with key-w1 and key-w2), all on cube-1's transform.
inline Document delete_fixture() {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}})
            .create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
            .create_child("track-1", "clip-x", clip_type, clip_at(0, 100))
            .create_child("clip-x", "channel-x", channel_type, channel_of("cube-1", "translation.x"))
            .create_child("channel-x", "key-x1", key_type, key_at(0, 1))
            .create_child("channel-x", "key-x2", key_type, key_at(50, 2))
            .create_child("track-1", "clip-y", clip_type, clip_at(100, 100))
            .create_child("clip-y", "channel-y", channel_type, channel_of("cube-1", "translation.y"))
            .create_child("channel-y", "key-y", key_type, key_at(0, 3))
            .create_child("clip-y", "channel-w", channel_type, channel_of("cube-1", "translation.z"))
            .create_child("channel-w", "key-w1", key_type, key_at(0, 4))
            .create_child("channel-w", "key-w2", key_type, key_at(50, 5)));
    return document;
}

// An index that saw every change through its listener against a fresh one, at times around the fixtures' clips.
inline void check_index_current(const Document& document, const AnimationIndex& live) {
    AnimationIndex fresh(document, live.sequence());
    for (const std::int64_t t : {-30, -1, 0, 1, 99, 100, 101, 150, 199, 200})
        check(same_bits(sample(live, t), sample(fresh, t)), "the incremental index differs from a rebuild");
    check(same_samples(sample(live, -20, 120), sample(fresh, -20, 120)), "the incremental index differs at frames");
}

// Whether the edit is accepted and creates a track.
inline bool creates_track(const AnimationEdit& edit) {
    if (!edit.refusal.empty()) return false;
    const auto& edits = edit.change.edits();
    return std::any_of(edits.begin(), edits.end(), [](const Change::Edit& e) {
        return e.kind == Change::Kind::Create && e.type == track_type;
    });
}

// The time of a frame at 24 fps.
inline Time f(std::int64_t number) {
    return frame(number);
}

inline std::vector<std::string> keys_of(const Document& document, std::string_view channel) {
    return children_of_type(document, channel, key_type);
}

inline double double_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, 0.0);
}

inline double value_of(const Document& document, std::string_view key) {
    return stored_or(document, key, value_property, std::numeric_limits<double>::quiet_NaN());
}

inline std::string interpolation_of(const Document& document, std::string_view key) {
    return string_of(document, key, interpolation_property);
}

// cube-1, and from add_sequence() a sequence at 24 fps whose track holds clip-k over frames 0 to 96 with channel-k on
// cube-1's translation.x: k0, k1 and k2 at content frames 0, 24 and 72, valued 0, 1 and 3, all linear with zero
// handles.
struct KeyedChannel {
    Document document;
    std::string sequence, track, channel = "channel-k", k0 = "k0", k1 = "k1", k2 = "k2";
    KeyedChannel() {
        document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
        document.apply(add_sequence(document).change);
        sequence = first_sequence(document);
        track = document.children(sequence)[0];
        document.apply(Change().create_child(track, "clip-k", clip_type, clip_at(0, frame(96).flicks))
                .create_child("clip-k", channel, channel_type, channel_of("cube-1", "translation.x"))
                .create_child(channel, k0, key_type, key_with(0, 0, "linear"))
                .create_child(channel, k1, key_type, key_with(24, 1, "linear"))
                .create_child(channel, k2, key_type, key_with(72, 3, "linear")));
    }
};

// Whether the channel holds at most one key the index reads at each time.
inline bool one_readable_key_per_time(const Document& document, std::string_view channel) {
    std::vector<std::int64_t> times;
    for (const auto& key : keys_of(document, channel)) {
        const auto* time = document.get(key, time_property);
        const auto* value = document.get(key, value_property);
        if (!time || !value || !std::holds_alternative<Time>(*time) || !std::holds_alternative<double>(*value) ||
                !within_time_limit(std::get<Time>(*time)) || !std::isfinite(std::get<double>(*value)) ||
                !std::isfinite(double_of(document, key, left_value_property)) ||
                !std::isfinite(double_of(document, key, right_value_property)))
            continue;
        times.push_back(std::get<Time>(*time).flicks);
    }
    std::sort(times.begin(), times.end());
    return std::adjacent_find(times.begin(), times.end()) == times.end();
}

// The translation.x the index shows for cube-1 at each frame from first to last at 24 fps.
inline std::vector<double> shown_x(const AnimationIndex& index, std::int64_t first, std::int64_t last) {
    std::vector<double> values;
    for (auto number = first; number <= last; ++number) values.push_back(shown(index, frame(number)).translation.x);
    return values;
}

// One channel of n keys at 0, 10, 20 and on, in a clip that covers them.
inline Document long_channel(int n) {
    Document document;
    Change change;
    change.create("cube-1", "cube", {{"transform", Transform{}}}).create("sequence-1", sequence_type)
            .create_child("sequence-1", "track-1", track_type)
            .create_child("track-1", "clip-1", clip_type, clip_at(0, std::int64_t(n) * 10))
            .create_child("clip-1", "channel-1", channel_type, channel_of("cube-1", "translation.x"));
    for (int k = 0; k < n; ++k)
        change.create_child("channel-1", "key-" + std::to_string(k), key_type, key_at(k * 10, k));
    document.apply(change);
    return document;
}

}
