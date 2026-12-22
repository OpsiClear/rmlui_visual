#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/locale.hpp>

#include "animation_naming.hpp"
#include "animation_schema.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr const char* no_sequence = message("The sequence does not exist.");
constexpr const char* no_track = message("The track does not exist.");
constexpr const char* no_clip = message("The clip does not exist.");
constexpr const char* beyond = message("A time must lie within about 74 days of zero.");
constexpr const char* not_positive = message("A duration must be longer than zero.");
constexpr const char* overlapping = message("Clips on one track cannot overlap.");

AnimationEdit refuse(const char* reason) {
    return {Change(), reason};
}

// Both ends of [start, start + duration) and the duration within time_limit. The sum of two times within the limit
// never overflows.
bool reachable(Time start, Time duration) {
    return within_time_limit(start) && within_time_limit(duration) && within_time_limit(start + duration);
}

bool overlap(const Window& a, const Window& b) {
    return a.start < b.end && b.start < a.end;
}

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

// Creates a track under the sequence, appended or at the position among its children, and returns its ID.
std::string create_track(Change& change, IdMaker& ids, const Document& document, const std::string& sequence,
        std::string_view name, std::size_t position = static_cast<std::size_t>(-1)) {
    auto given = trimmed(name);
    auto id = ids.make(track_type);
    change.create_child(sequence, id, track_type, {
            {animation_name_property, given.empty() ? fresh_name(document, sequence, track_type, "Track") : given},
            {kind_property, std::string(animation_track_kind)}, {mute_property, false}}, position);
    return id;
}

// A clip's start, end and offset after an edit of clip ranges, and whether the edit lists it.
struct Placed {
    Window window;
    bool listed = false;
};

}

AnimationEdit add_sequence(const Document& document, std::string_view name) {
    IdMaker ids(document);
    const auto sequence = ids.make(sequence_type);
    auto given = trimmed(name);
    Change change;
    change.create(sequence, sequence_type, {
            {animation_name_property, given.empty() ? fresh_name(document, {}, sequence_type, "Sequence") : given},
            {frame_rate_numerator_property, default_rate.numerator},
            {frame_rate_denominator_property, default_rate.denominator},
            {start_property, *frame_time(default_first_frame, default_rate)},
            {duration_property, *frame_time(default_frames, default_rate)}});
    create_track(change, ids, document, sequence, {});
    return {std::move(change), {}};
}

AnimationEdit set_sequence_range(const Document& document, std::string_view sequence, Time start, Time duration) {
    if (!is_at(document, sequence, sequence_level)) return refuse(no_sequence);
    if (!reachable(start, duration)) return refuse(beyond);
    if (duration.flicks <= 0) return refuse(not_positive);
    const std::string id(sequence);
    Change change;
    set_changed(change, document, id, start_property, start);
    set_changed(change, document, id, duration_property, duration);
    return {std::move(change), {}};
}

AnimationEdit set_sequence_rate(const Document& document, std::string_view sequence, FrameRate rate) {
    if (!is_at(document, sequence, sequence_level)) return refuse(no_sequence);
    if (!exact(rate)) return refuse(message("A frame rate must give whole flicks per frame."));
    const std::string id(sequence);
    Change change;
    set_changed(change, document, id, frame_rate_numerator_property, rate.numerator);
    set_changed(change, document, id, frame_rate_denominator_property, rate.denominator);
    return {std::move(change), {}};
}

AnimationEdit add_track(const Document& document, std::string_view sequence, std::string_view name) {
    if (!is_at(document, sequence, sequence_level)) return refuse(no_sequence);
    IdMaker ids(document);
    Change change;
    create_track(change, ids, document, std::string(sequence), name);
    return {std::move(change), {}};
}

AnimationEdit set_tracks_mute(const Document& document, const std::vector<std::string>& tracks, bool mute) {
    for (const auto& track : tracks)
        if (!is_at(document, track, track_level)) return refuse(no_track);
    if (tracks.empty()) return refuse(message("Select a track."));
    std::unordered_set<std::string_view> seen;
    Change change;
    for (const auto& track : tracks)
        if (seen.insert(track).second) set_changed(change, document, track, mute_property, mute);
    return {std::move(change), {}};
}

AnimationEdit add_clip(const Document& document, std::string_view track, Time start, Time duration) {
    if (!is_at(document, track, track_level)) return refuse(no_track);
    if (!reachable(start, duration)) return refuse(beyond);
    if (duration.flicks <= 0) return refuse(not_positive);
    const Window window{start, start + duration, Time{}};
    bool room = true;
    for (const auto& id : document.children(track)) {
        if (document.type(id) != clip_type) continue;
        const auto other = clip_window(document, id);
        if (other && overlap(window, *other)) {
            room = false;
            break;
        }
    }
    std::string parent(track);
    IdMaker ids(document);
    Change change;
    if (!room) {
        // A new track right after the full one, as Blender's NLA puts a strip on a new track above.
        const std::string sequence(document.parent(track));
        const auto& tracks = document.children(sequence);
        const auto position = std::size_t(std::find(tracks.begin(), tracks.end(), parent) - tracks.begin()) + 1;
        parent = create_track(change, ids, document, sequence, {}, position);
    }
    change.create_child(parent, ids.make(clip_type), clip_type, {
            {animation_name_property, fresh_name(document, parent, clip_type, "Clip")}, {start_property, start},
            {duration_property, duration}, {offset_property, Time{}}});
    return {std::move(change), {}};
}

AnimationEdit set_clip_ranges(const Document& document, const std::vector<ClipRange>& ranges) {
    for (const auto& range : ranges)
        if (!is_at(document, range.clip, clip_level)) return refuse(no_clip);
    if (ranges.empty()) return refuse(message("Select a clip."));
    // The last entry of each clip, in the order the clips are first listed.
    std::unordered_map<std::string_view, const ClipRange*> last;
    std::vector<std::string_view> order;
    for (const auto& range : ranges)
        if (last.insert_or_assign(range.clip, &range).second) order.push_back(range.clip);
    std::unordered_map<std::string_view, Window> windows;
    for (const auto clip : order) {
        const auto& range = *last.at(clip);
        const auto offset = range.offset ? *range.offset : typed_or(document, clip, offset_property, Time{});
        if (!reachable(range.start, range.duration) || !within_time_limit(offset)) return refuse(beyond);
        windows.emplace(clip, Window{range.start, range.start + range.duration, offset});
    }
    for (const auto clip : order)
        if (last.at(clip)->duration.flicks <= 0) return refuse(not_positive);
    // Each track that holds a listed clip, sorted by start once: a clip overlaps an earlier one exactly when it starts
    // before the latest end so far, so one sweep finds every overlap that involves a listed clip.
    std::unordered_set<std::string_view> tracks;
    std::vector<Placed> placed;
    for (const auto clip : order) {
        const auto track = document.parent(clip);
        if (!tracks.insert(track).second) continue;
        placed.clear();
        for (const auto& id : document.children(track)) {
            if (document.type(id) != clip_type) continue;
            const auto found = windows.find(id);
            if (found != windows.end())
                placed.push_back({found->second, true});
            else if (const auto window = clip_window(document, id))
                placed.push_back({*window, false});
        }
        std::sort(placed.begin(), placed.end(),
                [](const Placed& a, const Placed& b) { return a.window.start < b.window.start; });
        std::optional<Time> latest, latest_listed;
        for (const auto& item : placed) {
            const auto& before = item.listed ? latest : latest_listed;
            if (before && item.window.start < *before) return refuse(overlapping);
            if (!latest || *latest < item.window.end) latest = item.window.end;
            if (item.listed && (!latest_listed || *latest_listed < item.window.end))
                latest_listed = item.window.end;
        }
    }
    Change change;
    for (const auto clip : order) {
        const auto& range = *last.at(clip);
        const std::string id(clip);
        set_changed(change, document, id, start_property, range.start);
        set_changed(change, document, id, duration_property, range.duration);
        if (range.offset) set_changed(change, document, id, offset_property, *range.offset);
    }
    return {std::move(change), {}};
}

AnimationEdit split_clip(const Document& document, std::string_view clip, Time time) {
    if (!is_at(document, clip, clip_level)) return refuse(no_clip);
    if (!within_time_limit(time)) return refuse(beyond);
    const auto window = clip_window(document, clip);
    if (!window || !(window->start < time && time < window->end))
        return refuse(message("The time must lie inside the clip."));
    // The right half's content time at the split equals the left's, so every key keeps its sequence time.
    const auto offset = window->offset + (time - window->start);
    if (!within_time_limit(offset)) return refuse(beyond);
    const std::string id(clip), track(document.parent(clip));
    const auto& siblings = document.children(track);
    const auto position = std::size_t(std::find(siblings.begin(), siblings.end(), id) - siblings.begin()) + 1;
    IdMaker ids(document);
    Change change;
    change.set(id, duration_property, time - window->start);
    const auto right = ids.make(clip_type);
    change.create_child(track, right, clip_type, {
            {animation_name_property, fresh_name(document, track, clip_type, "Clip")}, {start_property, time},
            {duration_property, window->end - time}, {offset_property, offset}}, position);
    for (const auto& channel : document.children(id)) {
        if (document.type(channel) != channel_type) continue;
        const auto copy = ids.make(channel_type);
        change.create_child(right, copy, channel_type, document.properties(channel));
        for (const auto& key : document.children(channel))
            if (document.type(key) == key_type)
                change.create_child(copy, ids.make(key_type), key_type, document.properties(key));
    }
    return {std::move(change), {}};
}

AnimationEdit delete_items(const Document& document, const std::vector<std::string>& items) {
    if (items.empty()) return refuse(message("Select a key, clip or track."));
    for (const auto& item : items)
        if (!schema_level(document, item)) return refuse(message("The item does not exist."));
    // The topmost items, each once: an item whose ancestor is listed goes with it. An item lies at most four levels
    // below its sequence, so the walk is short.
    const std::unordered_set<std::string_view> listed(items.begin(), items.end());
    std::unordered_set<std::string_view> taken;
    std::vector<std::string_view> topmost;
    for (const auto& item : items) {
        if (!taken.insert(item).second) continue;
        bool carried = false;
        for (auto parent = document.parent(item); !parent.empty() && !carried; parent = document.parent(parent))
            carried = listed.count(parent) != 0;
        if (!carried) topmost.push_back(item);
    }
    // A channel whose every key goes goes with them.
    std::unordered_map<std::string_view, std::size_t> going;
    for (const auto item : topmost)
        if (document.type(item) == key_type) ++going[document.parent(item)];
    std::unordered_set<std::string_view> emptied;
    for (const auto& [channel, count] : going) {
        std::size_t keys = 0;
        for (const auto& child : document.children(channel)) keys += document.type(child) == key_type;
        if (keys == count) emptied.insert(channel);
    }
    std::vector<std::string> removed;
    std::unordered_set<std::string_view> added;
    for (const auto item : topmost) {
        if (document.type(item) == key_type && emptied.count(document.parent(item))) {
            if (added.insert(document.parent(item)).second) removed.emplace_back(document.parent(item));
            continue;
        }
        removed.emplace_back(item);
    }
    return {remove_with_referrers(document, removed), {}};
}

}
