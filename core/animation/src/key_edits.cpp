#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/locale.hpp>

#include "animation_naming.hpp"
#include "animation_schema.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr const char* no_key = message("The key does not exist.");
constexpr const char* no_selection = message("Select a key.");
constexpr const char* beyond = message("A time must lie within about 74 days of zero.");
constexpr const char* not_finite = message("A value must be a finite number.");

AnimationEdit refuse(const char* reason) {
    return {Change(), reason};
}

// The reason to refuse a list of keys, or null when each is a key and there is one.
const char* refused_keys(const Document& document, const std::vector<std::string>& keys) {
    for (const auto& key : keys)
        if (!is_at(document, key, key_level)) return no_key;
    return keys.empty() ? no_selection : nullptr;
}

std::vector<std::string_view> each_once(const std::vector<std::string>& keys) {
    std::unordered_set<std::string_view> seen;
    std::vector<std::string_view> once;
    for (const auto& key : keys)
        if (seen.insert(key).second) once.push_back(key);
    return once;
}

// The schema's defaults of the properties a key edit writes, which an absent property reads as.
const DocumentValue no_time{Time{}};
const DocumentValue no_value{0.0};
const DocumentValue linear_name{std::string("linear")};

// A key the index reads, by its time; a channel's keys sort by time, then by sibling order, as the evaluator sorts.
struct TimedKey {
    Time time;
    std::string_view id;
};

// The handle times a Bezier edit gives a key, when it gives one.
struct NewHandles {
    std::optional<Time> left, right;
};

}

AnimationEdit insert_key(const Document& document, std::string_view channel, Time time, double value,
        Interpolation interpolation) {
    if (!is_at(document, channel, channel_level)) return refuse(message("The channel does not exist."));
    if (!within_time_limit(time)) return refuse(beyond);
    if (!std::isfinite(value)) return refuse(not_finite);
    Change change;
    const auto existing = keys_at(document, channel, time);
    for (const auto& key : existing) set_changed(change, document, key, value_property, value);
    if (existing.empty()) {
        IdMaker ids(document);
        Properties properties{{time_property, time}, {value_property, value},
                {interpolation_property, std::string(interpolation_name(interpolation))}};
        if (interpolation == Interpolation::Bezier) give_bezier_handles(change, document, channel, time, properties);
        change.create_child(std::string(channel), ids.make(key_type), key_type, std::move(properties));
    }
    return {std::move(change), {}};
}

AnimationEdit set_key_times(const Document& document, const std::vector<KeyTime>& times) {
    for (const auto& entry : times)
        if (!is_at(document, entry.key, key_level)) return refuse(no_key);
    if (times.empty()) return refuse(no_selection);
    for (const auto& entry : times)
        if (!within_time_limit(entry.time)) return refuse(beyond);
    // The last entry of each key, in the order the keys are first listed, and their channels in that order.
    std::unordered_map<std::string_view, Time> moved;
    std::vector<std::string_view> order, channels;
    std::unordered_set<std::string_view> seen;
    for (const auto& entry : times)
        if (moved.insert_or_assign(entry.key, entry.time).second) {
            order.push_back(entry.key);
            if (seen.insert(document.parent(entry.key)).second) channels.push_back(document.parent(entry.key));
        }
    // Judged on the end state of each channel: at each time where a listed key the index reads lands, the last such
    // key among the siblings stays, and every other key the index would read there goes.
    std::vector<std::string_view> removed;
    std::unordered_set<std::string_view> gone;
    std::unordered_map<std::int64_t, std::string_view> stays;
    for (const auto channel : channels) {
        const auto& children = document.children(channel);
        stays.clear();
        for (const auto& id : children) {
            const auto found = moved.find(id);
            if (found != moved.end() && document.type(id) == key_type && readable_values(document, id))
                stays[found->second.flicks] = id;
        }
        if (stays.empty()) continue;
        for (const auto& id : children) {
            if (document.type(id) != key_type) continue;
            const auto found = moved.find(id);
            std::optional<Time> time;
            if (found != moved.end()) {
                if (readable_values(document, id)) time = found->second;
            } else if (const auto key = read_key(document, id)) {
                time = key->time;
            }
            if (!time) continue;
            const auto kept = stays.find(time->flicks);
            if (kept == stays.end() || kept->second == id) continue;
            removed.push_back(id);
            gone.insert(id);
        }
    }
    Change change;
    for (const auto key : order)
        if (!gone.count(key)) set_changed(change, document, key, time_property, moved.at(key));
    for (const auto id : removed) change.remove(std::string(id));
    return {std::move(change), {}};
}

AnimationEdit set_key_values(const Document& document, const std::vector<std::string>& keys, double value) {
    if (const auto* reason = refused_keys(document, keys)) return refuse(reason);
    if (!std::isfinite(value)) return refuse(not_finite);
    Change change;
    for (const auto key : each_once(keys)) set_changed(change, document, key, value_property, value);
    return {std::move(change), {}};
}

AnimationEdit set_key_interpolation(const Document& document, const std::vector<std::string>& keys,
        Interpolation interpolation) {
    if (const auto* reason = refused_keys(document, keys)) return refuse(reason);
    const auto once = each_once(keys);
    Change change;
    for (const auto key : once)
        set_changed(change, document, key, interpolation_property, std::string(interpolation_name(interpolation)),
                &linear_name);
    if (interpolation != Interpolation::Bezier) return {std::move(change), {}};

    // The listed keys by channel, so each channel's keys are read and sorted once.
    std::unordered_map<std::string_view, std::vector<std::string_view>> listed;
    std::vector<std::string_view> channels;
    for (const auto key : once) {
        auto& members = listed[document.parent(key)];
        if (members.empty()) channels.push_back(document.parent(key));
        members.push_back(key);
    }
    // Each key's new handle times, written once however many rules reach it.
    std::unordered_map<std::string_view, std::size_t> slots;
    std::vector<std::pair<std::string_view, NewHandles>> handles;
    const auto handles_of = [&](std::string_view key) -> NewHandles& {
        const auto found = slots.emplace(key, handles.size());
        if (found.second) handles.push_back({key, {}});
        return handles[found.first->second].second;
    };
    std::vector<TimedKey> sorted;
    for (const auto channel : channels) {
        sorted.clear();
        for (const auto& id : document.children(channel))
            if (document.type(id) == key_type)
                if (const auto key = read_key(document, id)) sorted.push_back({key->time, id});
        std::stable_sort(sorted.begin(), sorted.end(),
                [](const TimedKey& a, const TimedKey& b) { return a.time < b.time; });
        const auto earlier = [](const TimedKey& key, Time time) { return key.time < time; };
        const auto later = [](Time time, const TimedKey& key) { return time < key.time; };
        for (const auto id : listed.at(channel)) {
            const auto key = read_key(document, id);
            if (!key) continue;
            // The neighbours are the nearest keys strictly before and after: keys at the key's own time have no
            // segment between them. The first key at the next time is the one whose left handle the segment reads.
            const auto first = std::lower_bound(sorted.begin(), sorted.end(), key->time, earlier);
            const auto next = std::upper_bound(first, sorted.end(), key->time, later);
            std::optional<Time> before, after;
            if (first != sorted.begin()) before = key->time - std::prev(first)->time;
            if (next != sorted.end()) after = next->time - key->time;
            // Each side whose time and value are both zero gets its flat third, whatever the other side holds, so
            // keys set one edit at a time end as keys set in one edit do.
            if (before || after) {
                if (key->left_time == Time{} && key->left_value == 0)
                    handles_of(id).left = Time{-((before ? *before : *after).flicks / 3)};
                if (key->right_time == Time{} && key->right_value == 0)
                    handles_of(id).right = Time{(after ? *after : *before).flicks / 3};
            }
            if (!after) continue;
            const auto following = read_key(document, next->id);
            if (following->left_time == Time{} && following->left_value == 0)
                handles_of(next->id).left = Time{-(after->flicks / 3)};
        }
    }
    for (const auto& [id, times] : handles) {
        if (times.left) set_changed(change, document, id, left_time_property, *times.left, &no_time);
        if (times.right) set_changed(change, document, id, right_time_property, *times.right, &no_time);
    }
    return {std::move(change), {}};
}

AnimationEdit set_key_handles(const Document& document, const std::vector<std::string>& keys, Time left_time,
        Time right_time, double left_value, double right_value) {
    if (const auto* reason = refused_keys(document, keys)) return refuse(reason);
    if (!within_time_limit(left_time) || !within_time_limit(right_time)) return refuse(beyond);
    if (!std::isfinite(left_value) || !std::isfinite(right_value)) return refuse(not_finite);
    if (Time{} < left_time || right_time < Time{})
        return refuse(message("The left handle must lie before its key and the right handle after it."));
    Change change;
    for (const auto key : each_once(keys)) {
        set_changed(change, document, key, left_time_property, left_time, &no_time);
        set_changed(change, document, key, right_time_property, right_time, &no_time);
        set_changed(change, document, key, left_value_property, left_value, &no_value);
        set_changed(change, document, key, right_value_property, right_value, &no_value);
    }
    return {std::move(change), {}};
}

std::optional<Time> adjacent_key_time(const Document& document, std::string_view sequence, Time time, bool forward) {
    if (!is_at(document, sequence, sequence_level)) return {};
    // The clips the index reads on the animation tracks, muted ones included, whose windows reach the asked side of
    // the time. A key shows only inside its clip's window, start <= t < end.
    struct Reached {
        std::string_view clip;
        Window window;
    };
    std::vector<Reached> clips;
    for (const auto& track : document.children(sequence)) {
        if (document.type(track) != track_type ||
                typed_or(document, track, kind_property, std::string(animation_track_kind)) != animation_track_kind)
            continue;
        for (const auto& clip : document.children(track)) {
            if (document.type(clip) != clip_type) continue;
            const auto window = clip_window(document, clip);
            if (window && (forward ? time < window->end - Time{1} : window->start < time))
                clips.push_back({clip, *window});
        }
    }
    // The nearest clips first, so the walk ends once no later clip can hold a nearer key than one found.
    if (forward)
        std::sort(clips.begin(), clips.end(),
                [](const Reached& a, const Reached& b) { return a.window.start < b.window.start; });
    else
        std::sort(clips.begin(), clips.end(),
                [](const Reached& a, const Reached& b) { return b.window.end < a.window.end; });
    std::optional<Time> best;
    for (const auto& [clip, window] : clips) {
        if (best && (forward ? *best <= window.start : window.end - Time{1} <= *best)) break;
        const auto length = window.end - window.start;
        for (const auto& channel : document.children(clip)) {
            if (document.type(channel) != channel_type || !typed<Ref>(document, channel, target_property)) continue;
            const auto* property = typed<std::string>(document, channel, channel_property_property);
            if (!property || property->empty()) continue;
            for (const auto& id : document.children(channel)) {
                if (document.type(id) != key_type) continue;
                const auto key = read_key(document, id);
                if (!key || key->time < window.offset || !(key->time < window.offset + length)) continue;
                const auto at = key->time - window.offset + window.start;
                if (forward ? time < at && (!best || at < *best) : at < time && (!best || *best < at)) best = at;
            }
        }
    }
    return best;
}

}
