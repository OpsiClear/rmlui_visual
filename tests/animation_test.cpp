#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace rmlui_visual;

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

constexpr auto int64_max = std::numeric_limits<std::int64_t>::max();
constexpr auto int64_min = std::numeric_limits<std::int64_t>::min();

const std::vector<FrameRate> common_rates = {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
        FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}};

// The flicks of one frame at each common rate, in the order of common_rates.
const std::vector<std::int64_t> common_frame_flicks = {29'400'000, 28'224'000, 23'520'000, 11'760'000, 29'429'400,
        23'543'520, 11'771'760};

// The frame that holds the time.
double frame_of(Time time, FrameRate rate) {
    return std::floor(frame_at(time, rate));
}

bool near(double value, double expected) {
    return std::abs(value - expected) <= std::abs(expected) * 1e-12;
}

// Ten hours of frames, rounded down to whole frames.
std::int64_t ten_hours(FrameRate rate) {
    return 10 * 3600 * rate.numerator / rate.denominator;
}

// Frames near zero, ten hours out on either side and at the limit, where a common rate's frame times end.
std::vector<std::int64_t> sample_frames(FrameRate rate, std::int64_t per_frame) {
    const auto hours = ten_hours(rate), last = time_limit / per_frame;
    return {0, 1, -1, 2, -2, hours, -hours, hours + 1, -hours - 1, last, -last, last - 1, -last + 1};
}

// Each component of the value set to a number of its own, so a write that touches a neighbour shows.
std::vector<DocumentValue> animatable_samples() {
    Transform transform;
    transform.translation = {1, 2, 3};
    transform.rotation_degrees = {4, 5, 6};
    transform.scale = {7, 8, 9};
    return {DocumentValue(1.5), DocumentValue(Vec3{1, 2, 3}), DocumentValue(transform),
            DocumentValue(DocumentColor{0.1, 0.2, 0.3, 0.4})};
}

bool same_bits(double value, double expected) {
    return std::memcmp(&value, &expected, sizeof(double)) == 0;
}

// Keys at increasing times with random gaps, values, interpolations and handles, some handles beyond the segment.
std::vector<Key> random_keys(std::mt19937& random, int count) {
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

// The same queries among n keys, so a lookup that walks the keys shows as a cost that grows with n.
Seconds lookups(int n, int queries) {
    std::mt19937 random(1);
    const auto keys = random_keys(random, n);
    std::uniform_int_distribution<std::int64_t> any_time(keys.front().time.flicks, keys.back().time.flicks);
    std::vector<Time> times;
    for (int i = 0; i < queries; ++i) times.push_back(Time{any_time(random)});
    double sum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const auto time : times) sum += *evaluate_keys(keys, time);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    check(std::isfinite(sum), "a lookup gave a non-finite value");
    return elapsed;
}

// cube-1 with a transform, and sequence-1 > track-1 > clip-1 (start 0, duration 1000, offset 0) > channel-1, which
// drives cube-1's translation.x with key-1 (0 -> 0) and key-2 (100 -> 10).
Document build() {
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

Properties channel_of(const std::string& target, const std::string& component,
        const std::string& property = "transform") {
    return {{target_property, Ref{target}}, {channel_property_property, property}, {component_property, component}};
}

Properties key_at(std::int64_t time, double value) {
    return {{time_property, Time{time}}, {value_property, value}};
}

Properties clip_at(std::int64_t start, std::int64_t duration, std::int64_t offset = 0) {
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

std::vector<Recorded> sample(const AnimationIndex& index, std::int64_t time) {
    Recorder out;
    index.evaluate(Time{time}, out);
    return std::move(out.values);
}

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

// The IDs of one type, in document order.
std::vector<std::string> of_type(const Document& document, std::string_view type) {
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

std::string fresh_id(const Document& document, std::mt19937& random, const char* prefix) {
    for (;;) {
        auto id = std::string(prefix) + std::to_string(random() % 100000);
        if (!document.contains(id)) return id;
    }
}

// Mostly times inside the clips, sometimes one at or beyond the limit.
Time random_time(std::mt19937& random) {
    switch (random() % 16) {
        case 0: return Time{time_limit + 1};
        case 1: return Time{-time_limit};
        default: return Time{std::int64_t(random() % 1200) - 100};
    }
}

double random_value(std::mt19937& random) {
    if (random() % 12 == 0) return std::numeric_limits<double>::quiet_NaN();
    return double(int(random() % 2001) - 1000) / 10;
}

Properties random_key(std::mt19937& random) {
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

const char* const random_addresses[] = {"translation.x", "translation.y", "scale.z", "w", ""};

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
Change random_change(const Document& document, std::mt19937& random, int kind) {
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
std::vector<std::int64_t> edge_times(const Document& document, std::string_view sequence, std::size_t cap) {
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
void apply_random_edit(Document& document, RandomEdits& edits) {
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
EvaluationProvider counted(std::shared_ptr<AnimationIndex> index, int& calls) {
    auto provider = animation_provider(std::move(index));
    provider.evaluate = [&calls, inner = provider.evaluate](const Document& document, Time time, OverrideSink& out) {
        ++calls;
        inner(document, time, out);
    };
    return provider;
}

double view_x(const EvaluatedView& view, std::string_view id = "cube-1") {
    return std::get<Transform>(*view.get(id, "transform")).translation.x;
}

// The same objects, types, parents, children order and properties.
// The same objects, types, parents, children order and properties, where a NaN equals a NaN in the same place, so a
// key with a value the index cannot read compares too.
bool same_document(const Document& a, const Document& b) {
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

std::vector<std::string> children_of_type(const Document& document, std::string_view parent, std::string_view type) {
    std::vector<std::string> ids;
    for (const auto& id : document.children(parent))
        if (document.type(id) == type) ids.push_back(id);
    return ids;
}

// Applies key_property's change, which must not be a refusal.
void key(Document& document, const KeyRequest& request) {
    const auto edit = key_property(document, request);
    check(edit.refusal.empty() && !edit.change.empty(), "a key was refused");
    document.apply(edit.change);
}

// A transform whose translation.x is the number.
Transform at_x(double x) {
    Transform transform;
    transform.translation.x = x;
    return transform;
}

// The time of a frame at 24 fps.
Time frame(std::int64_t number) {
    return *frame_time(number, {24, 1});
}

std::string first_sequence(const Document& document) {
    for (const auto& root : document.roots())
        if (document.type(root) == sequence_type) return root;
    return {};
}

std::string name(const Document& document, std::string_view id) {
    const auto* value = document.contains(id) ? document.get(id, "name") : nullptr;
    return value && std::holds_alternative<std::string>(*value) ? std::get<std::string>(*value) : std::string();
}

// The same type, and every component equal, which for finite numbers means the same bits but for the sign of a zero,
// as Document::apply compares them. A value without components compares whole.
bool same_value(const DocumentValue& value, const DocumentValue& expected) {
    if (value.index() != expected.index()) return false;
    const auto names = components(value);
    if (names.empty()) return value == expected;
    for (const auto& component : names)
        if (*component_value(value, component) != *component_value(expected, component)) return false;
    return true;
}

// The value the index shows, which must be a transform.
Transform shown(const AnimationIndex& index, Time time, std::string_view id = "cube-1") {
    return std::get<Transform>(*index.value(time, id, "transform"));
}

// cube-1 with a stored transform at the origin, its translation.x keyed through key_property() at frame 0 (0) and at
// frame 48 (4), in a clip of 240 frames from 0.
Document keyed_cube() {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
    key(document, {"cube-1", "transform", {"translation.x"}, Transform{}, frame(0)});
    key(document, {"cube-1", "transform", {"translation.x"}, at_x(4), frame(48)});
    return document;
}

// The reference that animates() is held to: a channel of the component of the stored value, with a key whose time
// lies within the limit and whose numbers are finite, in a clip of a valid window, on an unmuted animation track of
// the sequence.
bool animated_in(const Document& document, const std::string& sequence, std::string_view object,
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

// Whether the change sets a window property of a clip that the document holds, which is how a clip grows.
bool grows_a_clip(const Document& document, const Change& change) {
    for (const auto& edit : change.edits())
        if (edit.kind == Change::Kind::Set && document.contains(edit.id) && document.type(edit.id) == clip_type)
            return true;
    return false;
}

Time time_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, Time{});
}

std::string string_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, std::string());
}

// The same pairs in the same order with values of the same type, each component with the same bits.
bool same_bits(const std::vector<Recorded>& values, const std::vector<Recorded>& expected) {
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
std::vector<std::vector<Recorded>> sample(const AnimationIndex& index, std::int64_t first, std::int64_t last) {
    std::vector<std::vector<Recorded>> values;
    for (auto number = first; number <= last; ++number)
        for (const std::int64_t flicks : {-1, 0, 1}) values.push_back(sample(index, frame(number).flicks + flicks));
    return values;
}

std::vector<std::vector<Recorded>> sample(const Document& document, const std::string& sequence, std::int64_t first,
        std::int64_t last) {
    return sample(AnimationIndex(document, sequence), first, last);
}

bool same_samples(const std::vector<std::vector<Recorded>>& values,
        const std::vector<std::vector<Recorded>>& expected) {
    if (values.size() != expected.size()) return false;
    for (std::size_t i = 0; i < values.size(); ++i)
        if (!same_bits(values[i], expected[i])) return false;
    return true;
}

// Applies a builder's change, which must not be refused or empty, and checks that its inverse restores an exact copy of
// the document and that applying it again gives the same document as the first time. Returns the inverse.
Change round_trip(Document& document, const AnimationEdit& edit) {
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

Properties key_with(std::int64_t content_frame, double value, const char* interpolation) {
    return {{time_property, frame(content_frame)}, {value_property, value},
            {interpolation_property, std::string(interpolation)}};
}

// sequence-1 with track-1 and track-2. On track-1, clip-s covers frames 0 to 96 with an offset of 12 frames: channel-x
// keys cube-1's translation.x at content frames 0 (1, linear), 30 (5, bezier with handles) and 60 (-2, constant),
// channel-y its translation.y at 20 (3) and 50 (7), and channel-c its color's r at 40 (0.5). Two hand-edited clips
// overlap clip-s and drive translation.x: an earlier sibling over frames 30 to 34 and a later one over 70 to 74. On
// track-2 a clip over frames 0 to 40 drives translation.z.
Document split_fixture() {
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
Document delete_fixture() {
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
void check_index_current(const Document& document, const AnimationIndex& live) {
    AnimationIndex fresh(document, live.sequence());
    for (const std::int64_t t : {-30, -1, 0, 1, 99, 100, 101, 150, 199, 200})
        check(same_bits(sample(live, t), sample(fresh, t)), "the incremental index differs from a rebuild");
    check(same_samples(sample(live, -20, 120), sample(fresh, -20, 120)), "the incremental index differs at frames");
}

// Whether the edit is accepted and creates a track.
bool creates_track(const AnimationEdit& edit) {
    if (!edit.refusal.empty()) return false;
    const auto& edits = edit.change.edits();
    return std::any_of(edits.begin(), edits.end(), [](const Change::Edit& e) {
        return e.kind == Change::Kind::Create && e.type == track_type;
    });
}

// The time of a frame at 24 fps.
Time f(std::int64_t number) {
    return frame(number);
}

std::vector<std::string> keys_of(const Document& document, std::string_view channel) {
    return children_of_type(document, channel, key_type);
}

double double_of(const Document& document, std::string_view id, std::string_view property) {
    return stored_or(document, id, property, 0.0);
}

double value_of(const Document& document, std::string_view key) {
    return stored_or(document, key, value_property, std::numeric_limits<double>::quiet_NaN());
}

std::string interpolation_of(const Document& document, std::string_view key) {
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
bool one_readable_key_per_time(const Document& document, std::string_view channel) {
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
std::vector<double> shown_x(const AnimationIndex& index, std::int64_t first, std::int64_t last) {
    std::vector<double> values;
    for (auto number = first; number <= last; ++number) values.push_back(shown(index, frame(number)).translation.x);
    return values;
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

// One channel of n keys at 0, 10, 20 and on, in a clip that covers them.
Document long_channel(int n) {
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

int main() {
    return run_cases("animation_test.cpp", {
        {"common_rates_are_exact", [] {
            for (const auto rate : {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
                    FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}})
                check(exact(rate), "a common rate is not exact");
            check(!exact(FrameRate{11, 1}), "11 fps does not divide 705,600,000 flicks");
            check(!exact(FrameRate{0, 1}) && !exact(FrameRate{24, 0}) && !exact(FrameRate{-24, 1}), "invalid rates");
            check(frame_time(1001, {24000, 1001})->flicks == std::int64_t(1001) * 29'429'400,
                    "an NTSC frame drifts");
            check(!frame_time(std::int64_t(1) << 40, {24, 1}), "a frame beyond the limit");
            check(frame_at(Time{705600000 / 48}, {24, 1}) == 0.5, "half a frame");
        }},
        {"components_address_each_type", [] {
            DocumentValue transform = Transform{};
            check(components(transform).size() == 9 && components(DocumentValue(1.0)) == std::vector<std::string>{""},
                    "component lists");
            check(set_component(transform, "scale.y", 2) && std::get<Transform>(transform).scale.y == 2, "scale.y");
            check(!set_component(transform, "w", 1) && *component_value(transform, "scale.y") == 2, "a bad component");
            DocumentValue color = DocumentColor{};
            check(set_component(color, "a", 0.5) && std::get<DocumentColor>(color).a == 0.5, "alpha");
            check(components(DocumentValue(std::string("x"))).empty(), "text is animatable");
        }},
        {"frames_and_times_round_trip_without_drift", [] {
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto per = common_frame_flicks[i];
                const auto hours = ten_hours(rate);
                for (const auto frame : {std::int64_t(0), std::int64_t(1), std::int64_t(-1), std::int64_t(2),
                        std::int64_t(-2), hours, -hours, hours + 1}) {
                    const auto time = frame_time(frame, rate);
                    check(time && time->flicks == frame * per, "a frame's time is not a whole multiple of a frame");
                    check(frame_at(*time, rate) == double(frame), "a frame's time maps to another frame");
                    check(frame_of(*time - Time{1}, rate) == double(frame - 1), "the flick before a frame");
                    check(frame_of(*time + Time{1}, rate) == double(frame), "the flick after a frame");
                    check(frame_of(*time + Time{per - 1}, rate) == double(frame), "the last flick of a frame");
                }
            }
            // 30,000 frames of 29.97 last exactly 1,001 seconds, and 24,000 of 23.976 as long.
            check(frame_time(30'000, {30000, 1001})->flicks == 1001 * flicks_per_second &&
                    frame_time(24'000, {24000, 1001})->flicks == 1001 * flicks_per_second, "29.97 drifted");
        }},
        {"negative_times_floor", [] {
            check(frame_at(Time{-1}, {24, 1}) < 0 && frame_of(Time{-1}, {24, 1}) == -1, "one flick before zero");
            check(frame_time(-1, {24, 1})->flicks == -29'400'000, "frame -1");
            check(frame_at(Time{-29'400'000}, {24, 1}) == -1, "the start of frame -1");
            check(frame_of(Time{-29'400'001}, {24, 1}) == -2, "the last flick of frame -2");
            check(frame_at(Time{-29'400'000 / 2}, {24, 1}) == -0.5, "half a frame before zero");
            check(frame_of(Time{-1}, {24000, 1001}) == -1 && frame_of(Time{-29'429'401}, {24000, 1001}) == -2,
                    "NTSC before zero");
        }},
        {"inexact_and_invalid_rates_have_no_frame_times", [] {
            check(!frame_time(0, {11, 1}) && !frame_time(1, {11, 1}), "an inexact rate gave a frame time");
            for (const auto rate : {FrameRate{0, 1}, FrameRate{24, 0}, FrameRate{-24, 1}, FrameRate{24, -1},
                    FrameRate{-24, -1}})
                check(!exact(rate) && !frame_time(0, rate) && std::isnan(frame_at(Time{1}, rate)), "an invalid rate");
            // A frame of an inexact rate still has a fractional position.
            check(frame_at(Time{flicks_per_second}, {11, 1}) == 11, "eleven frames a second");
            check(frame_of(Time{flicks_per_second / 11}, {11, 1}) == 0, "an inexact frame boundary");
            // flicks_per_second * denominator would overflow.
            check(!exact(FrameRate{1, int64_max}) && !frame_time(0, {1, int64_max}), "a huge denominator");
            const auto widest = int64_max / flicks_per_second;
            check(exact(FrameRate{1, widest}) && frame_time(0, {1, widest})->flicks == 0, "the widest denominator");
            check(!frame_time(1, {1, widest}), "a frame longer than the limit");
            check(exact(FrameRate{flicks_per_second, 1}) && frame_time(5, {flicks_per_second, 1})->flicks == 5,
                    "one flick a frame");
            check(!exact(FrameRate{flicks_per_second * 2, 1}), "half a flick a frame");
        }},
        {"frame_times_stop_at_the_limit", [] {
            const FrameRate rate{24, 1};
            const auto last = time_limit / 29'400'000;
            check(frame_time(last, rate)->flicks == last * 29'400'000 && within_time_limit(*frame_time(last, rate)),
                    "the last frame");
            check(!frame_time(last + 1, rate) && frame_time(-last, rate) && !frame_time(-last - 1, rate),
                    "a frame beyond the limit");
            for (const auto common : common_rates)
                check(!frame_time(int64_max, common) && !frame_time(int64_min, common), "an extreme frame");
            const FrameRate flick{flicks_per_second, 1};
            check(frame_time(time_limit, flick)->flicks == time_limit && frame_time(-time_limit, flick) &&
                    !frame_time(time_limit + 1, flick) && !frame_time(-time_limit - 1, flick), "one flick a frame");
        }},
        {"frame_at_never_overflows", [] {
            const FrameRate ntsc{60000, 1001};
            const auto high = frame_at(Time{int64_max}, ntsc);
            check(std::isfinite(high) && near(high, double(int64_max) / 11'771'760), "the largest time");
            check(near(frame_at(Time{int64_min}, ntsc), -double(int64_max) / 11'771'760), "the smallest time");
            check(near(frame_at(Time{int64_max}, {int64_max, 1}), double(int64_max) * double(int64_max) /
                    flicks_per_second), "the largest numerator");
            check(near(frame_at(Time{int64_min}, {int64_max, 1}), -double(int64_max) * double(int64_max) /
                    flicks_per_second), "the largest numerator before zero");
            check(near(frame_at(Time{int64_max}, {1, int64_max}), 1.0 / flicks_per_second), "the largest denominator");
            check(near(frame_at(Time{int64_min + 1}, {int64_max, int64_max}), -double(int64_max) / flicks_per_second),
                    "both parts at their largest");
        }},
        {"frame_at_floors_far_frames", [] {
            // Far from zero a double cannot hold a frame's last flick apart from the next frame; the floor stays right.
            const FrameRate rate{24, 1};
            const auto frame = std::int64_t(1) << 38;
            const Time last_flick{(frame + 1) * 29'400'000 - 1};
            check(frame_of(last_flick, rate) == double(frame), "the last flick of a far frame");
            check(frame_of(Time{-frame * 29'400'000 - 1}, rate) == -double(frame + 1), "the first flick before");
            check(frame_at(Time{frame * 29'400'000}, rate) == double(frame), "a far frame's start");
        }},
        {"frame_floor_agrees_with_frame_at", [] {
            auto rates = common_rates;
            rates.push_back({11, 1});
            rates.push_back({48000, 2002});
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(int64_min, int64_max);
            std::uniform_int_distribution<std::int64_t> near_time(-time_limit, time_limit);
            for (const auto rate : rates) {
                std::vector<Time> times = {Time{0}, Time{1}, Time{-1}, Time{int64_max}, Time{int64_min},
                        Time{time_limit}, Time{-time_limit}};
                for (int i = 0; i < 2000; ++i) times.push_back(Time{i % 2 ? any_time(random) : near_time(random)});
                for (const auto time : times) {
                    const auto frame = frame_floor(time, rate);
                    check(frame && double(*frame) == frame_of(time, rate), "frame_floor disagrees with frame_at");
                }
            }
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto per = common_frame_flicks[i];
                for (const auto frame : sample_frames(rate, per)) {
                    const auto start = *frame_time(frame, rate);
                    // A frame's first and last flick, and the flicks just outside it.
                    for (const auto time : {start, start + Time{per - 1}, start - Time{1}, start + Time{per}})
                        check(double(*frame_floor(time, rate)) == frame_of(time, rate), "a frame boundary disagrees");
                    check(*frame_floor(start, rate) == frame && *frame_floor(start + Time{per - 1}, rate) == frame &&
                            *frame_floor(start - Time{1}, rate) == frame - 1 &&
                            *frame_floor(start + Time{per}, rate) == frame + 1, "a frame boundary moved");
                }
            }
            // 11 fps: a frame is 64,145,454 and 6/11 flicks, so the grid still falls between whole flicks.
            check(*frame_floor(Time{64'145'454}, {11, 1}) == 0 && *frame_floor(Time{64'145'455}, {11, 1}) == 1 &&
                    *frame_floor(Time{-64'145'454}, {11, 1}) == -1 && *frame_floor(Time{-64'145'455}, {11, 1}) == -2,
                    "an inexact frame boundary");
            check(*frame_floor(Time{flicks_per_second}, {11, 1}) == 11 &&
                    *frame_floor(Time{-flicks_per_second}, {11, 1}) == -11, "eleven frames a second");
        }},
        {"frame_floor_round_trips_exact_frames", [] {
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto hours = ten_hours(rate);
                for (const auto frame : sample_frames(rate, common_frame_flicks[i]))
                    check(frame_floor(*frame_time(frame, rate), rate) == frame, "a frame does not round-trip");
                check(frame_floor(*frame_time(-hours - 1, rate), rate) == -hours - 1, "ten hours and a frame before");
                std::mt19937_64 random(1);
                const auto last = time_limit / common_frame_flicks[i];
                std::uniform_int_distribution<std::int64_t> any_frame(-last, last);
                for (int j = 0; j < 2000; ++j) {
                    const auto frame = any_frame(random);
                    check(frame_floor(*frame_time(frame, rate), rate) == frame, "a random frame does not round-trip");
                }
            }
        }},
        {"frame_floor_refuses_invalid_rates_and_huge_frames", [] {
            for (const auto rate : {FrameRate{0, 1}, FrameRate{24, 0}, FrameRate{-24, 1}, FrameRate{24, -1},
                    FrameRate{-24, -1}, FrameRate{0, 0}, FrameRate{int64_min, 1}, FrameRate{1, int64_min}})
                for (const auto time : {Time{0}, Time{1}, Time{-1}, Time{int64_max}, Time{int64_min}})
                    check(!frame_floor(time, rate), "an invalid rate gave a frame");
            // A frame shorter than a flick: the frame numbers far from zero lie outside int64.
            const FrameRate sub_flick{int64_max, 1};
            check(!frame_floor(Time{int64_max}, sub_flick) && !frame_floor(Time{int64_min}, sub_flick),
                    "a frame outside int64");
            check(*frame_floor(Time{1}, sub_flick) == int64_max / flicks_per_second &&
                    *frame_floor(Time{-1}, sub_flick) == -(int64_max / flicks_per_second) - 1, "a sub-flick frame");
            // One flick a frame reaches both ends of int64 exactly; half a flick a frame leaves it.
            const FrameRate flick{flicks_per_second, 1}, half{flicks_per_second * 2, 1};
            check(*frame_floor(Time{int64_max}, flick) == int64_max &&
                    *frame_floor(Time{int64_min}, flick) == int64_min, "one flick a frame at the ends of int64");
            check(!frame_floor(Time{int64_max}, half) && !frame_floor(Time{int64_min}, half) &&
                    *frame_floor(Time{int64_max / 2}, half) == int64_max - 1 &&
                    *frame_floor(Time{int64_min / 2}, half) == int64_min, "half a flick a frame at the ends of int64");
            check(!frame_floor(Time{int64_min / 2 - 1}, half), "one frame below int64");
            // The largest parts never overflow the product.
            check(double(*frame_floor(Time{int64_min}, {int64_max, int64_max})) == frame_of(Time{int64_min},
                    {int64_max, int64_max}), "both parts at their largest");
        }},
        {"equivalent_rates_share_frames", [] {
            const FrameRate ntsc{24000, 1001}, doubled{48000, 2002};
            check(exact(doubled), "48000/2002 is not exact");
            const auto hours = ten_hours(ntsc);
            for (const auto frame : {std::int64_t(0), std::int64_t(1), std::int64_t(-1), hours, -hours - 1})
                check(frame_time(frame, doubled) == frame_time(frame, ntsc), "a frame's time differs");
            check(frame_time(1, doubled)->flicks == 29'429'400, "the flicks of a frame differ");
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(int64_min, int64_max);
            for (int i = 0; i < 2000; ++i) {
                const Time time{any_time(random)};
                check(frame_floor(time, doubled) == frame_floor(time, ntsc), "a frame differs");
            }
        }},
        {"addresses_round_trip_and_refuse_unknown_ones", [] {
            check(components(DocumentValue(Vec3{})) == std::vector<std::string>{"x", "y", "z"}, "vector components");
            check(components(DocumentValue(Transform{})) == std::vector<std::string>{"translation.x", "translation.y",
                    "translation.z", "rotation_degrees.x", "rotation_degrees.y", "rotation_degrees.z", "scale.x",
                    "scale.y", "scale.z"}, "transform components");
            check(components(DocumentValue(DocumentColor{})) == std::vector<std::string>{"r", "g", "b", "a"},
                    "color components");
            const std::vector<std::string> addresses = {"", "x", "y", "z", "w", "r", "g", "b", "a", "translation",
                    "translation.", ".x", "translation.x", "translation.x.y", "Translation.x", "translation.w",
                    "rotation.x", "rotation_degrees.z", "scale.z", "scale.z ", " x", "X", "scale..z", "scalex"};
            for (const auto& sample : animatable_samples()) {
                const auto names = components(sample);
                for (const auto& name : names) {
                    // Every listed address reads, and its write leaves each other component as it was.
                    check(component_value(sample, name).has_value(), "a listed component does not read");
                    auto written = sample;
                    check(set_component(written, name, 42) && *component_value(written, name) == 42,
                            "a listed component does not write");
                    for (const auto& other : names)
                        if (other != name)
                            check(*component_value(written, other) == *component_value(sample, other),
                                    "a write changed another component");
                    check(set_component(written, name, *component_value(sample, name)) && written == sample,
                            "a write back did not restore the value");
                }
                for (const auto& address : addresses) {
                    if (std::find(names.begin(), names.end(), address) != names.end()) continue;
                    auto written = sample;
                    check(!component_value(sample, address) && !set_component(written, address, 42) &&
                            written == sample, "an unknown address was accepted");
                }
            }
            DocumentValue number = 1.5;
            check(set_component(number, "", 3) && std::get<double>(number) == 3, "a number's one component");
            for (const auto& value : {DocumentValue(true), DocumentValue(std::int64_t(3)),
                    DocumentValue(std::string("t")), DocumentValue(Ref{"a"}), DocumentValue(Time{5})}) {
                auto written = value;
                check(components(value).empty() && !component_value(value, "") && !component_value(value, "x") &&
                        !set_component(written, "", 1) && !set_component(written, "x", 1) && written == value,
                        "a value without components");
            }
        }},
        {"schema_names", [] {
            check(std::string(sequence_type) == "sequence" && std::string(track_type) == "track" &&
                    std::string(clip_type) == "clip" && std::string(channel_type) == "channel" &&
                    std::string(key_type) == "key", "type names");
            check(std::string(channel_property_property) == "property" &&
                    std::string(left_time_property) == "left_time" &&
                    std::string(frame_rate_denominator_property) == "frame_rate_denominator" &&
                    std::string(animation_track_kind) == "animation", "property names");
        }},
        {"single_and_duplicate_keys", [] {
            check(!evaluate_keys({}, Time{0}), "no keys gave a value");
            const std::vector<Key> one{{Time{100}, 4}};
            check(*evaluate_keys(one, Time{-5}) == 4 && *evaluate_keys(one, Time{1000}) == 4,
                    "one key is not constant");
            const std::vector<Key> twin{{Time{0}, 0}, {Time{10}, 1}, {Time{10}, 5}, {Time{20}, 5}};
            check(*evaluate_keys(twin, Time{9}) < 1 && *evaluate_keys(twin, Time{10}) == 5, "duplicates do not step");
            Key a{Time{10}, 0, Interpolation::Bezier}, b{Time{10}, 1};
            check(*evaluate_keys({a, b}, Time{10}) == 1, "a zero-length bezier segment");
        }},
        {"interpolations_at_ends_and_midpoint", [] {
            Key a{Time{0}, 0}, b{Time{100}, 10};
            check(*evaluate_keys({a, b}, Time{50}) == 5, "linear midpoint");
            a.interpolation = Interpolation::Constant;
            check(*evaluate_keys({a, b}, Time{99}) == 0 && *evaluate_keys({a, b}, Time{100}) == 10, "constant");
            a.interpolation = Interpolation::Bezier;
            a.right_time = Time{33};
            b.left_time = Time{-33};
            const double mid = *evaluate_keys({a, b}, Time{50});
            check(std::abs(mid - 5) < 1e-9, "a symmetric ease is not at the midpoint");
            check(*evaluate_keys({a, b}, Time{10}) < 1, "the ease does not start slowly");
        }},
        {"extreme_handles_stay_finite_and_hit_the_keys", [] {
            // Handles far outside the segment are clamped into it, so the solve stays defined everywhere.
            Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, Time{1'000'000}, 0, 1e6};
            Key b{Time{100}, 1, Interpolation::Linear, Time{-1'000'000}, Time{0}, -1e6, 0};
            for (std::int64_t t = 0; t <= 100; ++t)
                check(std::isfinite(*evaluate_keys({a, b}, Time{t})), "a non-finite value");
            check(*evaluate_keys({a, b}, Time{0}) == 0 && *evaluate_keys({a, b}, Time{100}) == 1, "the ends moved");
        }},
        {"interpolation_names_parse_exactly", [] {
            check(parse_interpolation("constant") == Interpolation::Constant &&
                    parse_interpolation("linear") == Interpolation::Linear &&
                    parse_interpolation("bezier") == Interpolation::Bezier, "the three names");
            for (const auto* name : {"", "Linear", "LINEAR", " linear", "linear ", "cubic", "step", "bezier.", "none"})
                check(!parse_interpolation(name), "an unknown interpolation name");
            check(!parse_interpolation(std::string_view("linear\0", 7)), "a name with a trailing null");
        }},
        {"keys_hold_their_values_exactly", [] {
            std::mt19937 random(1);
            for (int round = 0; round < 20; ++round) {
                auto keys = random_keys(random, 50);
                keys[3].value = -0.0;
                keys[10].value = 1e-310;
                keys[20].value = std::nextafter(1.0, 2.0);
                for (const auto& key : keys)
                    check(same_bits(*evaluate_keys(keys, key.time), key.value), "a key's time does not give its value");
                check(same_bits(*evaluate_keys(keys, keys.front().time - Time{1}), keys.front().value) &&
                        same_bits(*evaluate_keys(keys, Time{-time_limit}), keys.front().value), "before the first key");
                check(same_bits(*evaluate_keys(keys, keys.back().time + Time{1}), keys.back().value) &&
                        same_bits(*evaluate_keys(keys, Time{time_limit}), keys.back().value), "after the last key");
            }
            // Three keys at one time step to the last of them from that time on, whatever their interpolations.
            const std::vector<Key> triple{{Time{0}, 0}, {Time{10}, 1, Interpolation::Bezier},
                    {Time{10}, 2, Interpolation::Constant}, {Time{10}, 3}, {Time{20}, 4}};
            check(*evaluate_keys(triple, Time{9}) == 0.9 && *evaluate_keys(triple, Time{10}) == 3 &&
                    *evaluate_keys(triple, Time{15}) == 3.5, "three keys at one time");
        }},
        {"linear_is_monotone_even_far_apart", [] {
            constexpr auto largest = std::numeric_limits<double>::max();
            const std::vector<std::pair<double, double>> ends = {{0, 1}, {1, 0}, {0.1, 0.3}, {-1e300, 1e300},
                    {-largest, largest}, {largest, -largest}, {largest, largest}, {5, 5}, {1e-300, 2e-300}};
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(-time_limit, time_limit);
            for (const auto& [from, to] : ends) {
                // Keys at both ends of the evaluated range, 2^53 flicks apart.
                const std::vector<Key> keys{{Time{-time_limit}, from}, {Time{time_limit}, to}};
                std::vector<std::int64_t> times = {-time_limit, -time_limit + 1, -1, 0, 1, time_limit - 1, time_limit};
                for (int i = 0; i < 4000; ++i) times.push_back(any_time(random));
                std::sort(times.begin(), times.end());
                double previous = from;
                for (const auto t : times) {
                    const auto value = *evaluate_keys(keys, Time{t});
                    check(std::isfinite(value), "a linear value is not finite");
                    check(to >= from ? value >= previous : value <= previous, "linear is not monotone");
                    previous = value;
                }
                check(same_bits(previous, to), "the far key moved");
            }
            check(*evaluate_keys({{Time{-time_limit}, 0}, {Time{time_limit}, 1}}, Time{0}) == 0.5, "the far midpoint");
            check(*evaluate_keys({{Time{-time_limit}, 5}, {Time{time_limit}, 5}}, Time{12345}) == 5, "a flat segment");
        }},
        {"a_clamped_handle_scales_its_value", [] {
            // A handle time beyond its segment is clamped into it, and its value offset scales by the same factor,
            // as Blender corrects a handle, so the handle keeps its direction: a right handle of 30 frames and 3
            // over a segment of 10 frames acts as one of 10 frames and 1, and a left one of -30 frames and -3 as one
            // of -10 frames and -1.
            const auto f = [](std::int64_t number) { return frame(number); };
            const Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, f(30), 0, 3};
            const Key b{f(10), 1, Interpolation::Linear, Time{-f(30).flicks}, Time{0}, -3, 0};
            const Key a_in{Time{0}, 0, Interpolation::Bezier, Time{0}, f(10), 0, 1};
            const Key b_in{f(10), 1, Interpolation::Linear, Time{-f(10).flicks}, Time{0}, -1, 0};
            for (std::int64_t t = 0; t <= f(10).flicks; t += f(10).flicks / 500)
                check(std::abs(*evaluate_keys({a, b}, Time{t}) - *evaluate_keys({a_in, b_in}, Time{t})) < 1e-12,
                        "a clamped handle did not scale its value");
            check(same_bits(*evaluate_keys({a, b}, Time{0}), 0) && same_bits(*evaluate_keys({a, b}, f(10)), 1),
                    "a key's own value changed");
            // A flat handle beyond its segment still keeps the curve between the two values.
            const Key flat{Time{0}, 0, Interpolation::Bezier, Time{0}, f(30), 0, 0};
            for (std::int64_t t = 0; t <= f(10).flicks; t += f(10).flicks / 500) {
                const auto value = *evaluate_keys({flat, {f(10), 1}}, Time{t});
                check(value >= 0 && value <= 1, "a flat handle beyond its segment left the two values");
            }
            // A handle inside its segment evaluates as it always did, to the bit.
            const Key c{Time{0}, 1, Interpolation::Bezier, Time{0}, Time{900}, 0, 2.5};
            const Key d{Time{3000}, -1, Interpolation::Linear, Time{-1200}, Time{0}, 0.75, 0};
            const std::pair<std::int64_t, double> recorded[] = {{100, 0x1.40a35f5516bb4p+0},
                {777, 0x1.d416d3a289090p+0}, {1500, 0x1.0c19ed15e0eafp+0}, {2999, -0x1.ffadfbb9ad9d8p-1}};
            for (const auto& [t, value] : recorded)
                check(same_bits(*evaluate_keys({c, d}, Time{t}), value), "a handle inside its segment changed");

            // The scaling happens when the curve is evaluated: a key moved closer leaves the stored handle as it is, so
            // the segment eases without overshooting its next key, and undoing the move gives the curve back exactly.
            KeyedChannel setup;
            auto& document = setup.document;
            AnimationIndex index(document, setup.sequence);
            document.apply(Change().set(setup.k0, interpolation_property, std::string("bezier")));
            round_trip(document, set_key_times(document, {{setup.k1, f(30)}}));
            round_trip(document, set_key_handles(document, {setup.k0}, Time{0}, f(30), 0, 3));
            const auto before = shown_x(index, 0, 30);
            const auto moved = set_key_times(document, {{setup.k1, f(10)}});
            check(moved.refusal.empty(), "the move was refused");
            const auto undo = document.apply(moved.change);
            check(time_of(document, setup.k0, right_time_property) == f(30) &&
                    double_of(document, setup.k0, right_value_property) == 3, "the move changed the stored handle");
            for (std::int64_t t = 0; t <= f(10).flicks; t += f(10).flicks / 240) {
                const auto value = shown(index, Time{t}).translation.x;
                check(value >= 0 && value <= 1 + 1e-12, "the segment overshot its next key");
                check(std::abs(value - *evaluate_keys({a_in, {f(10), 1}}, Time{t})) < 1e-12,
                        "the segment does not follow the scaled handle");
            }
            document.apply(undo);
            const auto after = shown_x(index, 0, 30);
            for (std::size_t i = 0; i < before.size(); ++i)
                check(same_bits(after[i], before[i]), "undoing the move did not give the curve back exactly");
        }},
        {"bezier_follows_its_handles", [] {
            // Handles a third of the way along a straight line reproduce the line.
            Key a{Time{0}, 2, Interpolation::Bezier, Time{0}, Time{100}, 0, 1};
            Key b{Time{300}, 5, Interpolation::Linear, Time{-100}, Time{0}, -1, 0};
            for (std::int64_t t = 0; t <= 300; ++t)
                check(std::abs(*evaluate_keys({a, b}, Time{t}) - (2 + 3.0 * double(t) / 300)) < 1e-9,
                        "line handles do not give the line");
            // Flat handles of different lengths ease from one value to the next, monotone in time.
            const std::int64_t span = 3'000'000'000;
            a = {Time{0}, 0, Interpolation::Bezier, Time{0}, Time{span / 3}, 0, 0};
            b = {Time{span}, 1, Interpolation::Linear, Time{-span * 2 / 3}, Time{0}, 0, 0};
            double previous = 0;
            for (std::int64_t t = 0; t <= span; t += span / 3000) {
                const auto value = *evaluate_keys({a, b}, Time{t});
                check(value >= previous - 1e-12 && value <= 1 + 1e-12, "an ease is not monotone");
                previous = value;
            }
            // Crossed handles, each reaching the other key: time stays monotone in the curve, so the solve holds.
            a.right_time = Time{span};
            b.left_time = Time{-span};
            for (std::int64_t t = 0; t <= span; t += span / 3000) {
                const auto value = *evaluate_keys({a, b}, Time{t});
                check(std::isfinite(value) && value >= -1e-12 && value <= 1 + 1e-12, "crossed handles");
            }
            check(*evaluate_keys({a, b}, Time{0}) == 0 && *evaluate_keys({a, b}, Time{span}) == 1, "crossed ends");
            // Keys at both ends of the range with handles far beyond it.
            a = {Time{-time_limit}, -1, Interpolation::Bezier, Time{0}, Time{int64_max}, 0, 1};
            b = {Time{time_limit}, 1, Interpolation::Linear, Time{int64_min}, Time{0}, -1, 0};
            check(std::abs(*evaluate_keys({a, b}, Time{0})) < 1e-9, "a far symmetric bezier");
        }},
        {"keys_beyond_the_limit_are_ignored", [] {
            const std::vector<Key> keys{{Time{int64_min}, -100}, {Time{-time_limit - 1}, -50}, {Time{-time_limit}, 0},
                    {Time{time_limit}, 10}, {Time{time_limit + 1}, 50}, {Time{int64_max}, 100}};
            check(*evaluate_keys(keys, Time{-time_limit}) == 0 && *evaluate_keys(keys, Time{0}) == 5 &&
                    *evaluate_keys(keys, Time{time_limit}) == 10, "keys inside the limit");
            check(!evaluate_keys(keys, Time{time_limit + 1}) && !evaluate_keys(keys, Time{-time_limit - 1}) &&
                    !evaluate_keys(keys, Time{int64_max}) && !evaluate_keys(keys, Time{int64_min}),
                    "a time beyond the limit gave a value");
            const std::vector<Key> one_inside{{Time{int64_min}, -1}, {Time{7}, 3}, {Time{int64_max}, 1}};
            check(*evaluate_keys(one_inside, Time{-time_limit}) == 3 && *evaluate_keys(one_inside, Time{0}) == 3 &&
                    *evaluate_keys(one_inside, Time{time_limit}) == 3, "a key beyond the limit was held");
            const std::vector<Key> outside{{Time{int64_min}, -1}, {Time{-time_limit - 1}, 0, Interpolation::Bezier},
                    {Time{time_limit + 1}, 1}, {Time{int64_max}, 2}};
            for (const auto t : {int64_min, -time_limit - 1, -time_limit, std::int64_t(0), time_limit, int64_max})
                check(!evaluate_keys(outside, Time{t}), "keys beyond the limit gave a value");
        }},
        {"malformed_keys_stay_defined", [] {
            // Keys out of order still give a finite value at every time, and linear keys one within their range.
            std::mt19937 random(1);
            auto keys = random_keys(random, 200);
            std::shuffle(keys.begin(), keys.end(), random);
            std::uniform_int_distribution<std::int64_t> any_time(-6'000'000'000, 6'000'000'000);
            std::vector<Time> times = {Time{int64_min}, Time{-time_limit}, Time{0}, Time{time_limit}, Time{int64_max}};
            for (int i = 0; i < 4000; ++i) times.push_back(Time{any_time(random)});
            for (const auto& key : keys) times.push_back(key.time);
            for (const auto time : times) {
                const auto value = evaluate_keys(keys, time);
                check(within_time_limit(time) ? value && std::isfinite(*value) : !value, "keys out of order");
            }
            for (auto& key : keys) key.interpolation = Interpolation::Linear;
            for (const auto time : times) {
                const auto value = evaluate_keys(keys, time);
                check(!value || (*value >= -1000 && *value <= 1000), "linear keys out of order left their range");
            }
            // A non-finite value reaches only the segments beside its key.
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            const auto infinity = std::numeric_limits<double>::infinity();
            const std::vector<Key> holes{{Time{0}, 0}, {Time{10}, nan}, {Time{20}, 2}, {Time{30}, 3},
                    {Time{40}, infinity}, {Time{50}, 5}};
            check(*evaluate_keys(holes, Time{0}) == 0 && std::isnan(*evaluate_keys(holes, Time{5})) &&
                    std::isnan(*evaluate_keys(holes, Time{10})) && std::isnan(*evaluate_keys(holes, Time{15})) &&
                    *evaluate_keys(holes, Time{20}) == 2 && *evaluate_keys(holes, Time{25}) == 2.5 &&
                    *evaluate_keys(holes, Time{30}) == 3 && !std::isfinite(*evaluate_keys(holes, Time{35})) &&
                    *evaluate_keys(holes, Time{40}) == infinity && !std::isfinite(*evaluate_keys(holes, Time{45})) &&
                    *evaluate_keys(holes, Time{50}) == 5, "a non-finite key value");
            // A non-finite handle value spoils its segment only, and the keys keep their values.
            Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, Time{10}, 0, infinity}, b{Time{30}, 1};
            check(!std::isfinite(*evaluate_keys({a, b}, Time{15})) && *evaluate_keys({a, b}, Time{0}) == 0 &&
                    *evaluate_keys({a, b}, Time{30}) == 1, "a non-finite handle value");
            // Handle times on the wrong side of their key are clamped to it, as are handles at int64's ends.
            const Key c{Time{0}, 0, Interpolation::Bezier, Time{5'000}, Time{-5'000}, 7, -7};
            const Key d{Time{100}, 1, Interpolation::Linear, Time{900}, Time{-900}, 3, 3};
            const Key e{Time{0}, 0, Interpolation::Bezier, Time{int64_min}, Time{int64_max}, 0, 1};
            const Key f{Time{100}, 1, Interpolation::Linear, Time{int64_min}, Time{int64_max}, -1, 0};
            for (std::int64_t t = 0; t <= 100; ++t)
                check(std::isfinite(*evaluate_keys({c, d}, Time{t})) && std::isfinite(*evaluate_keys({e, f}, Time{t})),
                        "a handle beyond its segment");
            check(*evaluate_keys({c, d}, Time{0}) == 0 && *evaluate_keys({c, d}, Time{100}) == 1, "clamped ends");
        }},
        {"lookup_cost_is_logarithmic", [] {
            // The same 50,000 lookups among 1,024 and 8,192 keys; a walk over the keys would cost eight times more.
            check(constant_cost([] { return lookups(1024, 50'000); }, [] { return lookups(8192, 50'000); }),
                    "a lookup grows with the number of keys");
        }},
        {"a_channel_drives_one_component", [] {
            auto document = build();
            auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
            EvaluatedView view(document);
            view.add_provider(animation_provider(index));
            view.set_time(Time{50});
            const auto& t = std::get<Transform>(*view.get("cube-1", "transform"));
            check(t.translation.x == 5 && t.scale == Vec3{1, 1, 1}, "the other components were not kept");
            check(view.state("cube-1", "transform", "translation.x") == PropertyState::Animated &&
                    view.state("cube-1", "transform", "translation.y") == PropertyState::Stored, "state");
            view.set_time(Time{100});
            check(view.state("cube-1", "transform", "translation.x") == PropertyState::Keyed, "keyed state");
            check(view.state("cube-1", "transform") == PropertyState::Keyed, "the whole property is not keyed");
            check(view.driver("cube-1", "transform")->id == "animation" && view.driver("cube-1", "transform")->order ==
                    100 && !view.keying(), "the provider's ID, order or key operator");
        }},
        {"clips_tracks_and_mute", [] {
            auto document = build();
            // A later track whose clip [40, 60) holds translation.x at 7 wins inside it.
            document.apply(Change().create_child("sequence-1", "track-2", "track", {{"mute", false}})
                    .create_child("track-2", "clip-2", "clip", {{"start", Time{40}}, {"duration", Time{20}},
                            {"offset", Time{0}}})
                    .create_child("clip-2", "channel-2", "channel", {{"target", Ref{"cube-1"}},
                            {"property", std::string("transform")}, {"component", std::string("translation.x")}})
                    .create_child("channel-2", "key-3", "key", {{"time", Time{0}}, {"value", 7.0}}));
            AnimationIndex index(document, "sequence-1");
            Recorder out;
            index.evaluate(Time{50}, out);
            check(out.x("cube-1") == 7, "the later track did not win");
            index.evaluate(Time{70}, out);
            check(out.x("cube-1") == 7, "outside clip-2 the first track gives 7 at t = 70");
            document.apply(Change().set("track-2", "mute", true));
            index.evaluate(Time{50}, out);
            check(out.x("cube-1") == 5, "a muted track still drove the value");
            document.apply(Change().set("clip-1", "offset", Time{50}));
            index.evaluate(Time{0}, out);
            check(out.x("cube-1") == 5, "the offset did not shift content time");
            out = Recorder();
            index.evaluate(Time{1000}, out);
            check(!out.has("cube-1"), "a time past the clip's end still drove the value");
        }},
        {"times_beyond_the_limit_are_ignored", [] {
            auto document = build();
            document.apply(Change().create_child("channel-1", "key-far", "key",
                    {{"time", Time{std::numeric_limits<std::int64_t>::max()}}, {"value", 99.0}}));
            AnimationIndex index(document, "sequence-1");
            Recorder out;
            index.evaluate(Time{100}, out);
            check(out.x("cube-1") == 10, "a key beyond the limit took part");
            // Content time -500 lies before the first key, whose value holds there.
            document.apply(Change().set("clip-1", "offset", Time{-600}));
            index.evaluate(Time{100}, out);
            check(out.x("cube-1") == 0, "a negative content time");
            document.apply(Change().set("clip-1", "offset", Time{-50}));
            index.evaluate(Time{100}, out);
            check(out.x("cube-1") == 5, "a content time inside the keys");
            // Clips whose times or end pass the limit are left out, and so are times beyond it.
            document.apply(Change().set("clip-1", "start", Time{-time_limit}).set("clip-1", "duration",
                    Time{time_limit}));
            out = Recorder();
            index.evaluate(Time{-time_limit}, out);
            check(out.x("cube-1") == 0, "a clip that starts at the limit");
            for (const auto time : {int64_max, int64_min, time_limit + 1, -time_limit - 1}) {
                out = Recorder();
                index.evaluate(Time{time}, out);
                check(!out.has("cube-1"), "a time beyond the limit drove the value");
            }
            for (const auto& [start, duration] : std::vector<std::pair<std::int64_t, std::int64_t>>{
                    {0, time_limit + 1}, {time_limit, 1}, {1, time_limit}, {int64_max, 1}, {int64_min, int64_max},
                    {0, 0}, {0, -5}}) {
                document.apply(Change().set("clip-1", "start", Time{start}).set("clip-1", "duration", Time{duration}));
                for (const auto time : {std::int64_t(0), std::int64_t(50), time_limit - 1, int64_max, int64_min}) {
                    out = Recorder();
                    index.evaluate(Time{time}, out);
                    check(!out.has("cube-1"), "a clip beyond the limit, or of no length, took part");
                }
            }
            document.apply(Change().set("clip-1", "start", Time{0}).set("clip-1", "duration", Time{1000})
                    .set("clip-1", "offset", Time{int64_max}));
            out = Recorder();
            index.evaluate(Time{50}, out);
            check(!out.has("cube-1"), "an offset beyond the limit took part");
            document.apply(Change().set("clip-1", "offset", Time{time_limit}));
            out = Recorder();
            index.evaluate(Time{50}, out);
            check(!out.has("cube-1"), "a content time beyond the limit gave a value");
        }},
        {"components_compose_into_one_override", [] {
            auto document = build();
            // A second channel of clip-1 on scale.y, and a third on translation.x after channel-1, which it beats.
            document.apply(Change().create_child("clip-1", "channel-s", channel_type, channel_of("cube-1", "scale.y"))
                    .create_child("channel-s", "key-s", key_type, key_at(0, 3))
                    .create_child("clip-1", "channel-late", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-late", "key-l", key_type, key_at(0, 40)));
            AnimationIndex index(document, "sequence-1");
            Recorder out;
            index.evaluate(Time{50}, out);
            check(out.count("cube-1") == 1, "two channels of one property gave two overrides");
            const auto& transform = std::get<Transform>(out.last("cube-1")->value);
            check(transform.translation.x == 40 && transform.scale == Vec3{1, 3, 1}, "the channels did not compose");
            // An earlier sibling of the same component loses; a later track composes with the earlier one.
            document.apply(Change().move("channel-late", "clip-1", 0)
                    .create_child("sequence-1", "track-2", track_type)
                    .create_child("track-2", "clip-2", clip_type, clip_at(0, 1000))
                    .create_child("clip-2", "channel-r", channel_type, channel_of("cube-1", "rotation_degrees.z"))
                    .create_child("channel-r", "key-r", key_type, key_at(0, 90)));
            out = Recorder();
            index.evaluate(Time{50}, out);
            const auto& composed = std::get<Transform>(out.last("cube-1")->value);
            check(out.count("cube-1") == 1 && composed.translation.x == 5 && composed.scale.y == 3 &&
                    composed.rotation_degrees.z == 90, "tracks did not compose, or the later sibling lost");
        }},
        {"malformed_parts_are_skipped", [] {
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            const auto infinity = std::numeric_limits<double>::infinity();
            auto document = build();
            Change change;
            // Keys of channel-1 that must not take part, each between key-1 (0 -> 0) and key-2 (100 -> 10).
            change.create_child("channel-1", "no-time", key_type, {{value_property, 99.0}})
                    .create_child("channel-1", "no-value", key_type, {{time_property, Time{50}}})
                    .create_child("channel-1", "int-value", key_type, {{time_property, Time{50}},
                            {value_property, std::int64_t(99)}})
                    .create_child("channel-1", "int-time", key_type, {{time_property, std::int64_t(50)},
                            {value_property, 99.0}})
                    .create_child("channel-1", "nan-value", key_type, key_at(50, nan))
                    .create_child("channel-1", "infinite-value", key_type, key_at(60, -infinity))
                    .create_child("channel-1", "beyond", key_type, {{time_property, Time{time_limit + 1}},
                            {value_property, 99.0}});
            Properties nan_handle = key_at(70, 99), infinite_handle = key_at(80, 99);
            nan_handle[left_value_property] = nan;
            infinite_handle[right_value_property] = infinity;
            change.create_child("channel-1", "nan-handle", key_type, nan_handle)
                    .create_child("channel-1", "infinite-handle", key_type, infinite_handle);
            // key-1's unknown interpolation is linear.
            change.set("key-1", interpolation_property, std::string("cubic"));
            // Channels that contribute nothing: no fitting address, no property, a property of another type, no
            // target, a component that is not text.
            change.create("cube-2", "cube", {{"transform", Transform{}}, {"label", std::string("text")},
                            {"count", std::int64_t(3)}})
                    .create_child("clip-1", "bad-address", channel_type, channel_of("cube-2", "w"))
                    .create_child("clip-1", "no-property", channel_type, channel_of("cube-2", "", "missing"))
                    .create_child("clip-1", "text", channel_type, channel_of("cube-2", "", "label"))
                    .create_child("clip-1", "integer", channel_type, channel_of("cube-2", "", "count"))
                    .create_child("clip-1", "no-target", channel_type, {{channel_property_property,
                            std::string("transform")}, {component_property, std::string("translation.x")}})
                    .create_child("clip-1", "number-component", channel_type, {{target_property, Ref{"cube-2"}},
                            {channel_property_property, std::string("transform")}, {component_property, 1.0}});
            for (const auto* channel : {"bad-address", "no-property", "text", "integer", "no-target",
                    "number-component"})
                change.create_child(channel, std::string(channel) + "-key", key_type, key_at(0, 1));
            // Values whose difference overflows, and handles that overflow on a bezier, on cube-3's translation.y.
            Properties huge = key_at(0, 1e308);
            huge[interpolation_property] = std::string("bezier");
            huge[right_time_property] = Time{10};
            huge[right_value_property] = 1e308;
            Properties low = key_at(100, -1e308);
            low[left_time_property] = Time{-10};
            low[left_value_property] = -1e308;
            change.create("cube-3", "cube", {{"transform", Transform{}}})
                    .create_child("clip-1", "overflow", channel_type, channel_of("cube-3", "translation.y"))
                    .create_child("overflow", "huge", key_type, huge).create_child("overflow", "low", key_type, low);
            document.apply(change);
            AnimationIndex index(document, "sequence-1");
            for (std::int64_t t = -10; t <= 1010; t += 5) {
                Recorder out;
                index.evaluate(Time{t}, out);
                for (const auto& value : out.values) {
                    const auto& transform = std::get<Transform>(value.value);
                    for (const auto& vector : {transform.translation, transform.rotation_degrees, transform.scale})
                        check(std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z),
                                "an override holds a non-finite number");
                }
                check(!out.has("cube-2"), "a channel that does not fit drove cube-2");
                if (t < 0 || t >= 1000)
                    check(!out.has("cube-1"), "a time outside clip-1 drove cube-1");
                else
                    check(out.x("cube-1") == std::min(double(t), 100.0) / 10, "a malformed key took part");
            }
            check(index.state(Time{50}, "cube-1", "transform", "translation.x") == PropertyState::Animated,
                    "a malformed key at 50 made the property keyed");
            check(index.state(Time{50}, "cube-2", "transform", "") == PropertyState::Stored, "cube-2 is driven");
        }},
        {"keys_sort_by_time_then_sibling", [] {
            Document document = build();
            // Keys added out of order, two of them at 200: the later sibling holds from 200 on.
            document.apply(Change().create_child("channel-1", "key-c", key_type, key_at(200, 30), 0)
                    .create_child("channel-1", "key-d", key_type, key_at(200, 50))
                    .create_child("channel-1", "key-e", key_type, key_at(150, 20), 1));
            AnimationIndex index(document, "sequence-1");
            Recorder out;
            for (const auto& [time, expected] : std::vector<std::pair<std::int64_t, double>>{{50, 5}, {125, 15},
                    {175, 25}, {200, 50}, {500, 50}}) {
                index.evaluate(Time{time}, out);
                check(out.x("cube-1") == expected, "keys out of document order");
            }
            check(index.state(Time{150}, "cube-1", "transform", "translation.x") == PropertyState::Keyed, "key-e");
        }},
        {"overlapping_clips_resolve_to_the_later_sibling", [] {
            auto document = build();
            AnimationIndex live(document, "sequence-1");
            sample(live, 0);
            // clip-a, inserted before clip-1, starts later but loses to it; clip-b, after clip-1, wins.
            document.apply(Change().create_child("track-1", "clip-a", clip_type, clip_at(500, 100), 0)
                    .create_child("clip-a", "channel-a", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-a", "key-a", key_type, key_at(0, -1))
                    .create_child("track-1", "clip-b", clip_type, clip_at(600, 100))
                    .create_child("clip-b", "channel-b", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-b", "key-b", key_type, key_at(0, -2)));
            Recorder out;
            live.evaluate(Time{550}, out);
            check(out.x("cube-1") == 10, "an earlier sibling won");
            live.evaluate(Time{650}, out);
            check(out.x("cube-1") == -2, "a later sibling lost");
            document.apply(Change().move("clip-a", "track-1"));
            live.evaluate(Time{550}, out);
            check(out.x("cube-1") == -1, "a clip moved last did not win");
            AnimationIndex fresh(document, "sequence-1");
            for (const std::int64_t t : {0, 550, 599, 600, 650, 999})
                check(sample(live, t) == sample(fresh, t), "the incremental index diverged");
        }},
        {"incremental_index_matches_a_rebuild", [] {
            RandomEdits edits;
            // About 250 times a round, at most 440 with this seed; the cap bounds the test's time.
            constexpr std::size_t edge_samples = 512;
            auto document = build();
            document.apply(Change().create("cube-2", "cube", {{"transform", Transform{}}, {"label", std::string("a")}})
                    .create_child("sequence-1", "track-2", track_type, {{mute_property, false}}));
            AnimationIndex live(document, "sequence-1");
            int animated = 0;
            for (int i = 0; i < 1200; ++i) {
                apply_random_edit(document, edits);
                AnimationIndex fresh(document, "sequence-1");
                // Sampled where this round's keys and clip edges show, so a stale part of the index cannot hide
                // between fixed sample times.
                const auto times = edge_times(document, "sequence-1", edge_samples);
                for (const std::int64_t t : times) {
                    const auto evaluated = sample(live, t);
                    check(evaluated == sample(fresh, t), "the incremental index diverged");
                    // value() lays over the stored value what evaluate() sets for the pair, or nothing.
                    for (const auto* object : {"cube-1", "cube-2"})
                        for (const auto* property : {"transform", "label", "missing"}) {
                            const DocumentValue* expected = document.get(object, property);
                            for (const auto& recorded : evaluated)
                                if (recorded.object == object && recorded.property == property)
                                    expected = &recorded.value;
                            const auto value = live.value(Time{t}, object, property);
                            check(bool(value) == bool(expected) && (!value || same_value(*value, *expected)),
                                    "value() differs from evaluate()");
                        }
                }
                for (const auto* component : {"translation.x", "translation.y", ""})
                    check(live.state(Time{37}, "cube-1", "transform", component) ==
                            fresh.state(Time{37}, "cube-1", "transform", component), "the states diverged");
                for (const auto* object : {"cube-1", "cube-2"})
                    for (const auto* component : random_addresses) {
                        const bool expected = animated_in(document, "sequence-1", object, "transform", component);
                        check(live.animates(object, "transform", component) == expected &&
                                fresh.animates(object, "transform", component) == expected,
                                "animates() differs from the document");
                        animated += expected;
                    }
            }
            check(animated > 400 && animated < 8600, "too few components were animated, or too few were not");
            for (int kind = 0; kind < RandomEdits::kinds; ++kind)
                check(edits.applied[kind] >= 10, "an edit kind was too rare to count");
        }},
        {"a_listener_order_cannot_leave_it_stale", [] {
            Document document = build();
            double seen = -1;
            std::unique_ptr<EvaluatedView> view;
            // Subscribed before the index exists, so it runs first in every notification.
            document.subscribe([&](const DocumentChange&) { seen = std::get<Transform>(*view->get("cube-1",
                    "transform")).translation.x; });
            auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
            view = std::make_unique<EvaluatedView>(document);
            view->add_provider(animation_provider(index));
            view->set_time(Time{100});
            document.apply(Change().set("key-2", "value", 20.0));
            check(seen == 20, "the view read a stale index inside the notification");
            document.apply(Change().set("key-2", "value", 30.0));
            check(seen == 30 && view_x(*view) == 30, "a second change");
        }},
        {"switching_the_sequence_reaches_the_view", [] {
            auto document = build();
            document.apply(Change().create("sequence-2", sequence_type)
                    .create_child("sequence-2", "track-9", track_type)
                    .create_child("track-9", "clip-9", clip_type, clip_at(0, 1000))
                    .create_child("clip-9", "channel-9", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-9", "key-9", key_type, key_at(0, 42)));
            auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
            EvaluatedView view(document);
            int calls = 0;
            view.add_provider(counted(index, calls));
            view.set_time(Time{50});
            check(view_x(view) == 5 && calls == 1, "the first sequence");
            check(view_x(view) == 5 && calls == 1, "an unchanged index evaluated again");
            index->set_sequence("sequence-2");
            check(index->sequence() == "sequence-2" && view_x(view) == 42 && calls == 2, "the view kept the old "
                    "sequence");
            index->set_sequence("sequence-2");
            check(view_x(view) == 42 && calls == 2, "setting the same sequence evaluated again");
            index->set_sequence("");
            check(view_x(view) == 0 && !view.driver("cube-1", "transform"), "an empty sequence drove the value");
            index->set_sequence("cube-1");
            check(view_x(view) == 0, "an object that is not a sequence drove the value");
            index->set_sequence("sequence-3");
            check(view_x(view) == 0, "a missing sequence drove the value");
            // A sequence created under the ID the index waits for is picked up.
            document.apply(Change().create("sequence-3", sequence_type).create_child("sequence-3", "track-3",
                    track_type).create_child("track-3", "clip-3", clip_type, clip_at(0, 1000))
                    .create_child("clip-3", "channel-3", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-3", "key-3", key_type, key_at(0, 3)));
            check(view_x(view) == 3, "a sequence created later was not picked up");
        }},
        {"a_replace_rebuilds_and_a_moved_from_document_drives_nothing", [] {
            auto document = build();
            AnimationIndex index(document, "sequence-1");
            Recorder out;
            index.evaluate(Time{50}, out);
            check(out.x("cube-1") == 5, "before the replace");
            {
                auto other = build();
                other.apply(Change().set("key-2", "value", 30.0).create_child("clip-1", "channel-2", channel_type,
                        channel_of("cube-1", "scale.x")).create_child("channel-2", "key-3", key_type, key_at(0, 2)));
                document.replace(std::move(other));
            }
            out = Recorder();
            index.evaluate(Time{50}, out);
            check(out.x("cube-1") == 15 && std::get<Transform>(out.last("cube-1")->value).scale.x == 2,
                    "a replace left the index stale");
            check(index.state(Time{0}, "cube-1", "transform", "scale.x") == PropertyState::Keyed,
                    "state after the replace");
            const Document moved(std::move(document));
            out = Recorder();
            index.evaluate(Time{50}, out);
            check(out.values.empty(), "an index over a moved-from document drove a value");
            check(index.state(Time{0}, "cube-1", "transform", "scale.x") == PropertyState::Stored,
                    "an index over a moved-from document reported a driven state");
        }},
        {"a_moved_from_document_edited_later_drives_nothing", [] {
            auto document = build();
            AnimationIndex index(document, "sequence-1");
            check(sample(index, 50).size() == 1, "before the move");
            const Document other(std::move(document));
            // The moved-from document gains an object of the same ID as the vanished target.
            document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
            Recorder out;
            index.evaluate(Time{50}, out);
            check(out.values.empty(), "the vanished sequence drove the new cube");
            check(index.state(Time{100}, "cube-1", "transform", "translation.x") == PropertyState::Stored,
                    "the vanished sequence keyed the new cube");
            document.apply(Change().create("sequence-1", sequence_type)
                    .create_child("sequence-1", "track-1", track_type)
                    .create_child("track-1", "clip-1", clip_type, clip_at(0, 1000))
                    .create_child("clip-1", "channel-1", channel_type, channel_of("cube-1", "translation.x"))
                    .create_child("channel-1", "key-1", key_type, key_at(0, 4)));
            index.evaluate(Time{50}, out);
            check(out.x("cube-1") == 4, "a sequence created after the move was not indexed");
        }},
        {"a_provider_refuses_another_documents_view", [] {
            auto document = build(), other = build();
            EvaluatedView view(other);
            view.add_provider(animation_provider(std::make_shared<AnimationIndex>(document, "sequence-1")));
            view.set_time(Time{50});
            check(view_x(view) == 0 && !view.driver("cube-1", "transform"), "an index drove another document");
            check(view.take_errors() == std::vector<std::string>{"animation: The animation index reads another "
                    "document"}, "the refusal was not reported");
            bool refused = false;
            try {
                animation_provider(nullptr);
            } catch (const std::invalid_argument&) {
                refused = true;
            }
            check(refused, "a provider without an index");
        }},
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
            auto fastest_small = Seconds::max();
            const bool constant = constant_cost([&] {
                const auto taken = run(small);
                fastest_small = std::min(fastest_small, taken);
                return taken;
            }, [&] { return run(large); });
            check(fastest_small.count() >= 0.002, "the small run is too short to time");
            check(constant, "a key edit refills its whole clip");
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
                auto setup = std::make_shared<std::unique_ptr<GrowingGroup>>();
                return timed([setup, cubes] { *setup = std::make_unique<GrowingGroup>(cubes); }, [setup, cubes] {
                    auto& group = **setup;
                    std::size_t keys = 0;
                    for (int i = 0; i < cubes; ++i) {
                        const auto edit = commit_value(group.document, *group.index, {"g-cube-" + std::to_string(i),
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
            const auto ratio = cost_ratio([&] { return run(channel_clip(false)); },
                    [&] { return run(channel_clip(true)); }, linear_runs);
            check(ratio < 32, "evaluation is not linear in the channels");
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
            // A clip added to a track of m and of 8m clips, which it walks once for the overlap and once for the name:
            // a bound of 24.
            static constexpr int adds = 50;
            const auto trial = [](int clips) {
                auto document = std::make_shared<Document>(many_clips(clips));
                return timed([] {}, [document, clips] {
                    std::size_t edits = 0;
                    for (int i = 0; i < adds; ++i)
                        edits += add_clip(*document, "track-1", Time{clips * 100 + i * 10}, Time{10}).change.edits()
                                .size();
                    check(edits == std::size_t(adds), "a clip was not built");
                });
            };
            const auto small = trial(500);
            auto fastest_small = Seconds::max();
            const auto ratio = cost_ratio([&] {
                const auto taken = small();
                fastest_small = std::min(fastest_small, taken);
                return taken;
            }, trial(4000), linear_runs);
            check(fastest_small.count() >= 0.002, "the small run is too short to time");
            check(ratio < linear_bound, "adding a clip grows faster than its track's clips");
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
            auto fastest_small = Seconds::max();
            const auto ratio = cost_ratio([&] {
                const auto taken = small.run();
                fastest_small = std::min(fastest_small, taken);
                return taken;
            }, [&] { return large.run(); }, constant_runs);
            check(fastest_small.count() >= 0.002, "the small run is too short to time");
            check(ratio < constant_bound, "a nearest key reads the keys of every clip");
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
