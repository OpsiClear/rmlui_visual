#pragma once

#include <rmlui_visual/animation.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

// What a new sequence, or a clip in a sequence without a valid range, starts with: frames 1 to 250 at 24 fps, as
// Blender's scenes do. The range is half-open, so it starts at frame 1 and lasts 250 frames.
inline constexpr FrameRate default_rate{24, 1};
inline constexpr std::int64_t default_first_frame = 1, default_frames = 250;

// The property's value when it holds that type, else null.
template <typename Value>
const Value* typed(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

template <typename Value>
Value typed_or(const Document& document, std::string_view id, std::string_view property, Value fallback) {
    const auto* value = typed<Value>(document, id, property);
    return value ? *value : fallback;
}

// A clip's window as the index reads it: start <= t < end, at content time t - start + offset.
struct Window {
    Time start, end, offset;
};

inline bool valid(const Window& window) {
    const auto duration = window.end - window.start;
    return duration.flicks > 0 && within_time_limit(window.start) && within_time_limit(duration) &&
            within_time_limit(window.offset) && within_time_limit(window.end);
}

// The window of a clip the index reads, or nothing for one it leaves out.
inline std::optional<Window> clip_window(const Document& document, std::string_view id) {
    const auto* start = typed<Time>(document, id, start_property);
    const auto* duration = typed<Time>(document, id, duration_property);
    if (!start || !duration || !within_time_limit(*start) || !within_time_limit(*duration)) return {};
    const Window window{*start, *start + *duration, typed_or(document, id, offset_property, Time{})};
    if (!valid(window)) return {};
    return window;
}

// The animation types from the root down, each the schema's parent of the next.
inline constexpr const char* schema_levels[] = {sequence_type, track_type, clip_type, channel_type, key_type};
inline constexpr std::size_t sequence_level = 0, track_level = 1, clip_level = 2, channel_level = 3, key_level = 4;

// The item's level in the schema, from 0 for a sequence to 4 for a key, when it and each of its ancestors have the
// type the schema puts there and the sequence is a root; nothing for any other object.
inline std::optional<std::size_t> schema_level(const Document& document, std::string_view id) {
    if (!document.contains(id)) return {};
    std::size_t depth = 0;
    while (depth < std::size(schema_levels) && document.type(id) != schema_levels[depth]) ++depth;
    if (depth == std::size(schema_levels)) return {};
    auto at = id;
    for (auto i = depth; i > 0; --i) {
        at = document.parent(at);
        if (at.empty() || document.type(at) != schema_levels[i - 1]) return {};
    }
    if (!document.parent(at).empty()) return {};
    return depth;
}

inline bool is_at(const Document& document, std::string_view id, std::size_t depth) {
    const auto found = schema_level(document, id);
    return found && *found == depth;
}

inline const char* interpolation_name(Interpolation interpolation) {
    switch (interpolation) {
        case Interpolation::Constant: return "constant";
        case Interpolation::Bezier: return "bezier";
        case Interpolation::Linear: break;
    }
    return "linear";
}

// The key as the evaluator takes it, or nothing when the index leaves it out: a time within time_limit and finite
// values.
inline std::optional<Key> read_key(const Document& document, std::string_view id) {
    const auto* time = typed<Time>(document, id, time_property);
    const auto* value = typed<double>(document, id, value_property);
    if (!time || !value || !within_time_limit(*time)) return {};
    Key key;
    key.time = *time;
    key.value = *value;
    if (const auto* name = typed<std::string>(document, id, interpolation_property))
        key.interpolation = parse_interpolation(*name).value_or(Interpolation::Linear);
    key.left_time = typed_or(document, id, left_time_property, Time{});
    key.right_time = typed_or(document, id, right_time_property, Time{});
    key.left_value = typed_or(document, id, left_value_property, 0.0);
    key.right_value = typed_or(document, id, right_value_property, 0.0);
    if (!std::isfinite(key.value) || !std::isfinite(key.left_value) || !std::isfinite(key.right_value)) return {};
    return key;
}

inline bool readable_key(const Document& document, std::string_view id) {
    return bool(read_key(document, id));
}

// Whether the index reads the key's numbers, as read_key() judges them, so that it reads the key at any time within
// time_limit.
inline bool readable_values(const Document& document, std::string_view id) {
    const auto* value = typed<double>(document, id, value_property);
    return value && std::isfinite(*value) && std::isfinite(typed_or(document, id, left_value_property, 0.0)) &&
            std::isfinite(typed_or(document, id, right_value_property, 0.0));
}

// Sets the property unless it already holds the value, so an edit that changes nothing adds nothing. With a fallback,
// an absent property counts as holding the fallback, which the index reads in its place.
inline void set_changed(Change& change, const Document& document, std::string_view id, const char* property,
        DocumentValue value, const DocumentValue* fallback = nullptr) {
    const auto* stored = document.get(id, property);
    if (stored ? *stored == value : fallback && *fallback == value) return;
    change.set(std::string(id), property, std::move(value));
}

// Gives the properties of a new Bezier key at the time on the channel flat handles a third of each neighbouring
// segment long, in whole flicks toward zero, a missing neighbour mirrored and a lone key none, as
// set_key_interpolation() gives them. The neighbours are the nearest keys of the channel that the index reads strictly
// before and after the time: the last of the keys at the earlier time and the first at the later one, the keys whose
// handles the new segments read. A neighbour that is a Bezier key gets the same third on its facing side when that
// side's time and value are both zero. Costs the channel's keys.
inline void give_bezier_handles(Change& change, const Document& document, std::string_view channel, Time time,
        Properties& properties) {
    std::optional<Key> before, after;
    std::string_view previous, next;
    for (const auto& id : document.children(channel)) {
        if (document.type(id) != key_type) continue;
        const auto key = read_key(document, id);
        if (!key) continue;
        if (key->time < time && (!before || before->time <= key->time)) {
            before = key;
            previous = id;
        } else if (time < key->time && (!after || key->time < after->time)) {
            after = key;
            next = id;
        }
    }
    if (!before && !after) return;
    const auto left = before ? time - before->time : after->time - time;
    const auto right = after ? after->time - time : time - before->time;
    properties[left_time_property] = Time{-(left.flicks / 3)};
    properties[right_time_property] = Time{right.flicks / 3};
    if (before && before->interpolation == Interpolation::Bezier && before->right_time == Time{} &&
            before->right_value == 0)
        change.set(std::string(previous), right_time_property, Time{left.flicks / 3});
    if (after && after->interpolation == Interpolation::Bezier && after->left_time == Time{} && after->left_value == 0)
        change.set(std::string(next), left_time_property, Time{-(right.flicks / 3)});
}

// The channel's keys at the time that the index reads, whatever their values: a key with a non-finite handle value is
// left out.
inline std::vector<std::string> keys_at(const Document& document, std::string_view channel, Time time) {
    std::vector<std::string> ids;
    for (const auto& id : document.children(channel)) {
        if (document.type(id) != key_type) continue;
        const auto* key_time = typed<Time>(document, id, time_property);
        if (key_time && *key_time == time && std::isfinite(typed_or(document, id, left_value_property, 0.0)) &&
                std::isfinite(typed_or(document, id, right_value_property, 0.0)))
            ids.push_back(id);
    }
    return ids;
}

}
