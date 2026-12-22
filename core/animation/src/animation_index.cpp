#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/locale.hpp>

#include "animation_schema.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

struct Channel {
    std::string object, property, component;
    // The working-copy slot of the object and property.
    std::size_t pair = 0;
    std::vector<Key> keys;
};

// Beside each channel, so the channels that evaluate() walks stay small.
struct ChannelRecord {
    // The channel's place among the clip's members.
    std::size_t member = 0;
    // Whether it counts in its pair's animated components: it has a key and lies on an unmuted track.
    bool animating = false;
};

// A channel object under a clip, readable or not, with its children as the index last read them.
struct Member {
    std::string id;
    std::vector<std::string> children;
    // The channel's place among the clip's channels, or npos for a channel the index leaves out.
    std::size_t channel = static_cast<std::size_t>(-1);
};

struct Clip {
    std::string id;
    std::size_t track = 0;
    Time start, end, offset;
    std::size_t sibling = 0;
    std::vector<Channel> channels;
    std::vector<ChannelRecord> records;
    // (pair slot, channel index) for every channel, sorted, so a state query finds a pair's channels by search.
    std::vector<std::pair<std::size_t, std::size_t>> by_pair;
    // Every channel object under the clip with its keys, so a change to one that is gone still finds its clip and
    // channel, and the members by ID.
    std::vector<Member> members;
    std::unordered_map<std::string, std::size_t> member_at;
};

// The clip and the channel object that a channel object or one of its children belongs to.
struct Owner {
    std::string clip, channel;
};

struct Track {
    std::string id;
    bool mute = false;
    // Sorted by start, then by sibling order.
    std::vector<Clip*> clips;
    // Whether two clips share a moment, so the active clip needs a walk instead of one search.
    bool overlapping = false;
    bool resync = false;
};

struct Pair {
    std::string object, property;
    std::size_t users = 0;
    // Each component with the number of its animating channels, so animates() needs no walk of the clips. Only the
    // addressable names count, so it holds at most 17 entries.
    std::vector<std::pair<std::string, std::size_t>> animated;
    // Each track that holds a channel of the pair, by position, with the number of those channels, so a read of the
    // pair walks only these tracks.
    std::map<std::size_t, std::size_t> tracks;
};

// The types a component address can name; copying one never allocates.
bool animatable(const DocumentValue& value) {
    return std::holds_alternative<double>(value) || std::holds_alternative<Vec3>(value) ||
            std::holds_alternative<Transform>(value) || std::holds_alternative<DocumentColor>(value);
}

bool is_type(const Document& document, std::string_view id, const char* type) {
    return document.contains(id) && document.type(id) == type;
}

// Whether the component names a number in a value of some animatable type. A channel of any other name never writes,
// so leaving it out of a pair's counts keeps them at the 17 names there are, however many names a file holds.
bool addressable(std::string_view component) {
    static const DocumentValue samples[] = {DocumentValue(0.0), DocumentValue(Vec3{}), DocumentValue(Transform{}),
            DocumentValue(DocumentColor{})};
    return std::any_of(std::begin(samples), std::end(samples),
            [&](const DocumentValue& sample) { return bool(component_value(sample, component)); });
}

// Whether the change sets a property of a clip the document holds, which is how key_property() grows one.
bool grows_a_clip(const Document& document, const Change& change) {
    for (const auto& edit : change.edits())
        if (edit.kind == Change::Kind::Set && document.contains(edit.id) && document.type(edit.id) == clip_type)
            return true;
    return false;
}

}

struct AnimationIndex::Impl {
    const Document& document;
    std::string sequence;
    std::size_t token = 0;
    std::uint64_t revision = 1;
    // The document revision the index reflects, or that its listener has queued as dirty clips, and the document size
    // those changes lead to. A size that differs at that revision means the document changed without notifying, as a
    // move from it does, so the incremental path cannot be trusted.
    std::uint64_t seen = 0;
    std::size_t seen_size = 0;
    bool full = true;
    std::vector<Track> tracks;
    std::unordered_map<std::string, std::size_t> track_index;
    std::unordered_map<std::string, std::unique_ptr<Clip>> clips;
    // Channel or key ID -> its clip and channel.
    std::unordered_map<std::string, Owner> owner;
    // Clip ID -> whether the clip itself was created, removed or moved, which reorders its track.
    std::unordered_map<std::string, bool> dirty;
    // Clip ID -> the channels whose keys or own properties changed, and nothing else of the clip.
    std::unordered_map<std::string, std::unordered_set<std::string>> dirty_channels;
    // Object -> property -> pair slot, searchable by string views.
    std::map<std::string, std::map<std::string, std::size_t, std::less<>>, std::less<>> pair_slots;
    std::vector<Pair> pairs;
    std::vector<std::size_t> free_pairs;
    // The working copies of one evaluation, a slot per pair: a slot is in use when its stamp is the evaluation's.
    mutable std::vector<DocumentValue> work;
    mutable std::vector<std::uint64_t> stamps;
    mutable std::vector<std::size_t> touched;
    mutable std::uint64_t stamp = 0;
    // A copy of each pair's stored value when it is a number, a vector, a transform or a color, so a steady
    // evaluation reads no document. A copy counts only while its generation is current. The generation advances on
    // every rebuild and whenever the document's revision or size differs from the one it was taken at: a change or a
    // replace() advances the revision, and a move from the document empties it.
    mutable std::vector<DocumentValue> stored_copies;
    mutable std::vector<char> stored_animatable;
    mutable std::vector<std::uint64_t> stored_generation;
    mutable std::uint64_t generation = 1, generation_revision = 0;
    mutable std::size_t generation_size = 0;

    Impl(const Document& document, std::string sequence) : document(document), sequence(std::move(sequence)) {}

    std::size_t acquire(const std::string& object, const std::string& property) {
        auto [found, inserted] = pair_slots[object].emplace(property, 0);
        if (inserted) {
            if (free_pairs.empty()) {
                found->second = pairs.size();
                pairs.emplace_back();
            } else {
                found->second = free_pairs.back();
                free_pairs.pop_back();
            }
            pairs[found->second] = {object, property, 0};
        }
        ++pairs[found->second].users;
        return found->second;
    }

    void release(std::size_t slot) {
        auto& pair = pairs[slot];
        if (--pair.users != 0) return;
        const auto object = pair_slots.find(pair.object);
        object->second.erase(pair.property);
        if (object->second.empty()) pair_slots.erase(object);
        pair = Pair();
        free_pairs.push_back(slot);
    }

    std::optional<std::size_t> find_pair(std::string_view object, std::string_view property) const {
        const auto properties = pair_slots.find(object);
        if (properties == pair_slots.end()) return {};
        const auto found = properties->second.find(property);
        if (found == properties->second.end()) return {};
        return found->second;
    }

    void count_animating(const Channel& channel, bool add) {
        auto& animated = pairs[channel.pair].animated;
        auto found = std::find_if(animated.begin(), animated.end(),
                [&](const auto& entry) { return entry.first == channel.component; });
        if (add) {
            if (found == animated.end()) found = animated.insert(animated.end(), {channel.component, 0});
            ++found->second;
        } else if (--found->second == 0) {
            animated.erase(found);
        }
    }

    void forget(Clip& clip) {
        for (std::size_t i = 0; i < clip.channels.size(); ++i) {
            const auto& channel = clip.channels[i];
            if (clip.records[i].animating) count_animating(channel, false);
            auto& on_tracks = pairs[channel.pair].tracks;
            const auto track = on_tracks.find(clip.track);
            if (--track->second == 0) on_tracks.erase(track);
            release(channel.pair);
        }
        clip.channels.clear();
        clip.records.clear();
        clip.by_pair.clear();
        for (const auto& member : clip.members) {
            disown(clip.id, member.id, member.id);
            for (const auto& child : member.children) disown(clip.id, member.id, child);
        }
        clip.members.clear();
        clip.member_at.clear();
    }

    // Drops the ID's owner when it is still the clip and channel, because a member that moved to a clip or channel
    // read earlier in this pass belongs to that one now.
    void disown(const std::string& clip, const std::string& channel, const std::string& id) {
        const auto found = owner.find(id);
        if (found != owner.end() && found->second.clip == clip && found->second.channel == channel) owner.erase(found);
    }

    void own(const Clip& clip, const Member& member) {
        owner[member.id] = {clip.id, member.id};
        for (const auto& child : member.children) owner[child] = {clip.id, member.id};
    }

    // The readable keys among the children, sorted by time and by sibling order for equal times.
    std::vector<Key> read_keys(const std::vector<std::string>& children) const {
        std::vector<Key> keys;
        for (const auto& key_id : children)
            if (document.type(key_id) == key_type)
                if (auto key = read_key(document, key_id)) keys.push_back(*key);
        std::stable_sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) { return a.time < b.time; });
        return keys;
    }

    bool animating(const Clip& clip, const Channel& channel) const {
        return !channel.keys.empty() && !tracks[clip.track].mute && addressable(channel.component);
    }

    void fill(Clip& clip) {
        for (const auto& channel_id : document.children(clip.id)) {
            if (document.type(channel_id) != channel_type) continue;
            const auto member = clip.members.size();
            clip.members.push_back({channel_id, document.children(channel_id)});
            clip.member_at[channel_id] = member;
            const auto* target = typed<Ref>(document, channel_id, target_property);
            const auto* property = typed<std::string>(document, channel_id, channel_property_property);
            if (!target || !property || property->empty()) continue;
            Channel channel;
            channel.object = target->id;
            channel.property = *property;
            channel.component = typed_or(document, channel_id, component_property, std::string());
            channel.keys = read_keys(clip.members[member].children);
            channel.pair = acquire(channel.object, channel.property);
            ++pairs[channel.pair].tracks[clip.track];
            const bool counts = animating(clip, channel);
            if (counts) count_animating(channel, true);
            clip.members[member].channel = clip.channels.size();
            clip.records.push_back({member, counts});
            clip.by_pair.emplace_back(channel.pair, clip.channels.size());
            clip.channels.push_back(std::move(channel));
        }
        std::sort(clip.by_pair.begin(), clip.by_pair.end());
        for (const auto& member : clip.members) own(clip, member);
    }

    // Reads one channel's keys again when nothing else about it changed: it is still a channel of the clip with the
    // same target, property and component, readable or not as before. So a key edit costs its channel, not its clip.
    // False, having changed nothing, when the clip must be rebuilt instead.
    bool rebuild_channel(Clip& clip, const std::string& id) {
        const auto at = clip.member_at.find(id);
        if (at == clip.member_at.end() || !is_type(document, id, channel_type) || document.parent(id) != clip.id)
            return false;
        auto& member = clip.members[at->second];
        const auto* target = typed<Ref>(document, id, target_property);
        const auto* property = typed<std::string>(document, id, channel_property_property);
        const bool readable = target && property && !property->empty();
        if (readable != (member.channel != static_cast<std::size_t>(-1))) return false;
        Channel* channel = readable ? &clip.channels[member.channel] : nullptr;
        if (channel && (channel->object != target->id || channel->property != *property ||
                channel->component != typed_or(document, id, component_property, std::string())))
            return false;
        for (const auto& child : member.children) disown(clip.id, id, child);
        member.children = document.children(id);
        own(clip, member);
        if (!channel) return true;
        channel->keys = read_keys(member.children);
        auto& record = clip.records[member.channel];
        const bool counts = animating(clip, *channel);
        if (counts != record.animating) count_animating(*channel, counts);
        record.animating = counts;
        return true;
    }

    // Brings one clip in line with the document. Its track is reordered when the clip came, went, moved or changed
    // its window; a change below it rebuilds only its channels.
    void rebuild_clip(const std::string& id, bool structural) {
        const auto old = clips.find(id);
        Clip* clip = old == clips.end() ? nullptr : old->second.get();
        std::optional<std::size_t> track;
        Time start, duration, offset;
        if (is_type(document, id, clip_type)) {
            const auto parent = track_index.find(std::string(document.parent(id)));
            const auto* start_value = typed<Time>(document, id, start_property);
            const auto* duration_value = typed<Time>(document, id, duration_property);
            offset = typed_or(document, id, offset_property, Time{});
            if (parent != track_index.end() && start_value && duration_value) {
                start = *start_value;
                duration = *duration_value;
                if (within_time_limit(start) && within_time_limit(duration) && duration.flicks > 0 &&
                        within_time_limit(offset) && within_time_limit(start + duration))
                    track = parent->second;
            }
        }
        if (clip) forget(*clip);
        if (!track) {
            if (clip) {
                tracks[clip->track].resync = true;
                clips.erase(old);
            }
            return;
        }
        if (!clip) {
            clip = (clips[id] = std::make_unique<Clip>()).get();
            clip->id = id;
            structural = true;
        } else if (clip->track != *track || clip->start != start || clip->end != start + duration) {
            tracks[clip->track].resync = true;
            structural = true;
        }
        if (structural) tracks[*track].resync = true;
        clip->track = *track;
        clip->start = start;
        clip->end = start + duration;
        clip->offset = offset;
        fill(*clip);
    }

    // Lists the track's clips again from the document, sorted, with their sibling positions.
    void resync(std::size_t index) {
        auto& track = tracks[index];
        track.resync = false;
        track.clips.clear();
        // A track that vanished without a notice of it leaves nothing to trust.
        if (!document.contains(track.id)) {
            full = true;
            return;
        }
        const auto& children = document.children(track.id);
        for (std::size_t i = 0; i < children.size(); ++i) {
            const auto found = clips.find(children[i]);
            if (found == clips.end() || found->second->track != index) continue;
            found->second->sibling = i;
            track.clips.push_back(found->second.get());
        }
        std::sort(track.clips.begin(), track.clips.end(), [](const Clip* a, const Clip* b) {
            return a->start != b->start ? a->start < b->start : a->sibling < b->sibling;
        });
        track.overlapping = false;
        for (std::size_t i = 1; i < track.clips.size(); ++i)
            if (track.clips[i]->start < track.clips[i - 1]->end) track.overlapping = true;
    }

    void size_scratch() {
        work.resize(pairs.size());
        stamps.resize(pairs.size(), 0);
        stored_copies.resize(pairs.size());
        stored_animatable.resize(pairs.size(), 0);
        stored_generation.resize(pairs.size(), 0);
        ++generation;
        touched.reserve(pairs.size());
    }

    void rebuild_all() {
        tracks.clear();
        track_index.clear();
        clips.clear();
        owner.clear();
        dirty.clear();
        dirty_channels.clear();
        pair_slots.clear();
        pairs.clear();
        free_pairs.clear();
        seen = document.revision();
        seen_size = document.size();
        full = false;
        if (sequence.empty() || !is_type(document, sequence, sequence_type)) return size_scratch();
        for (const auto& id : document.children(sequence)) {
            if (document.type(id) != track_type) continue;
            const auto kind = typed_or(document, id, kind_property, std::string(animation_track_kind));
            if (kind != animation_track_kind) continue;
            track_index.emplace(id, tracks.size());
            Track track;
            track.id = id;
            track.mute = typed_or(document, id, mute_property, false);
            tracks.push_back(std::move(track));
        }
        for (const auto& track : tracks)
            for (const auto& id : document.children(track.id))
                if (document.type(id) == clip_type) rebuild_clip(id, true);
        for (std::size_t i = 0; i < tracks.size(); ++i) resync(i);
        size_scratch();
    }

    // Runs before every read, so a change that the listener has not seen yet, in any listener order, still counts.
    void refresh() {
        if (full || document.revision() != seen || document.size() != seen_size) return rebuild_all();
        if (dirty.empty() && dirty_channels.empty()) return;
        for (const auto& [id, structural] : dirty) rebuild_clip(id, structural);
        for (const auto& [id, channels] : dirty_channels) {
            if (dirty.count(id)) continue;
            const auto clip = clips.find(id);
            bool kept = clip != clips.end();
            for (auto channel = channels.begin(); kept && channel != channels.end(); ++channel)
                kept = rebuild_channel(*clip->second, *channel);
            if (!kept) rebuild_clip(id, false);
        }
        dirty.clear();
        dirty_channels.clear();
        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].resync) resync(i);
        if (full) return rebuild_all();
        size_scratch();
    }

    void mark(const std::string& clip, bool structural) {
        auto& entry = dirty[clip];
        entry = entry || structural;
    }

    void mark_channel(const std::string& clip, std::string channel) {
        dirty_channels[clip].insert(std::move(channel));
    }

    // Marks what the object belonged to and belongs to now: the channel of a key or of a channel's own properties, or
    // the clip of a channel that came, went or moved, or the clip.
    void note(const ObjectChange& change) {
        const auto& id = change.id;
        if (id == sequence || track_index.count(id)) {
            full = true;
            return;
        }
        const bool placed = change.created || change.removed || change.moved;
        if (clips.count(id)) mark(id, placed);
        const auto found = owner.find(id);
        // A channel that stays in place changes only how its keys read.
        const bool channel_in_place = found != owner.end() && found->second.channel == id && !placed;
        if (found != owner.end()) {
            if (found->second.channel == id && placed) mark(found->second.clip, false);
            else mark_channel(found->second.clip, found->second.channel);
        }
        if (!document.contains(id)) return;
        const auto type = document.type(id);
        if (type == track_type) {
            if (document.parent(id) == sequence) full = true;
            return;
        }
        if (type == clip_type) return mark(id, placed);
        const auto parent = document.parent(id);
        if (parent.empty()) return;
        if (document.type(parent) == clip_type) {
            if (!channel_in_place || found->second.clip != parent) mark(std::string(parent), false);
            return;
        }
        const auto grandparent = document.parent(parent);
        if (!grandparent.empty() && document.type(grandparent) == clip_type)
            mark_channel(std::string(grandparent), std::string(parent));
    }

    void listen(const DocumentChange& change) {
        // An evaluation inside an earlier listener has already rebuilt everything up to this change.
        if (change.revision == seen) return;
        if (change.replaced || change.revision != seen + 1) full = true;
        seen = change.revision;
        // An object both created and removed in one change existed before and after it, or neither.
        for (const auto& object : change.changes) {
            if (object.created && !object.removed) ++seen_size;
            if (object.removed && !object.created) --seen_size;
        }
        if (full) return;
        for (const auto& object : change.changes) {
            note(object);
            if (full) return;
        }
    }

    const Clip* active(const Track& track, Time time) const {
        const auto& list = track.clips;
        const auto upper = std::partition_point(list.begin(), list.end(),
                [time](const Clip* clip) { return clip->start <= time; }) - list.begin();
        if (!track.overlapping) {
            if (upper == 0) return nullptr;
            const auto* clip = list[upper - 1];
            return time < clip->end ? clip : nullptr;
        }
        const Clip* best = nullptr;
        for (std::ptrdiff_t i = 0; i < upper; ++i)
            if (time < list[i]->end && (!best || list[i]->sibling > best->sibling)) best = list[i];
        return best;
    }

    // The channel's finite number at the content time, when it fits the stored value.
    std::optional<double> number(const Channel& channel, Time content) const {
        const auto* stored = document.get(channel.object, channel.property);
        if (!stored || !component_value(*stored, channel.component)) return {};
        const auto value = evaluate_keys(channel.keys, content);
        if (!value || !std::isfinite(*value)) return {};
        return value;
    }

    const DocumentValue* stored_value(std::size_t pair) const {
        if (stored_generation[pair] != generation) {
            const auto* value = document.get(pairs[pair].object, pairs[pair].property);
            stored_animatable[pair] = value && animatable(*value);
            if (stored_animatable[pair]) stored_copies[pair] = *value;
            stored_generation[pair] = generation;
        }
        return stored_animatable[pair] ? &stored_copies[pair] : nullptr;
    }

    void evaluate(Time time, OverrideSink& out) const {
        if (document.revision() != generation_revision || document.size() != generation_size) {
            generation_revision = document.revision();
            generation_size = document.size();
            ++generation;
        }
        ++stamp;
        touched.clear();
        for (const auto& track : tracks) {
            if (track.mute) continue;
            const auto* clip = active(track, time);
            if (!clip) continue;
            const auto content = time - clip->start + clip->offset;
            for (const auto& channel : clip->channels) {
                const auto value = evaluate_keys(channel.keys, content);
                if (!value || !std::isfinite(*value)) continue;
                // A copy made in this evaluation has the stored value's type, so it answers whether the component
                // fits without another lookup.
                auto& copy = work[channel.pair];
                if (stamps[channel.pair] == stamp) {
                    set_component(copy, channel.component, *value);
                    continue;
                }
                const auto* value_stored = stored_value(channel.pair);
                if (!value_stored || !component_value(*value_stored, channel.component)) continue;
                copy = *value_stored;
                set_component(copy, channel.component, *value);
                stamps[channel.pair] = stamp;
                touched.push_back(channel.pair);
            }
        }
        for (const auto slot : touched) out.set(pairs[slot].object, pairs[slot].property, work[slot]);
    }

    using Entry = std::vector<std::pair<std::size_t, std::size_t>>::const_iterator;

    // The clip's channels of the pair, in sibling order.
    static std::pair<Entry, Entry> channels_of(const Clip& clip, std::size_t pair) {
        const auto& by_pair = clip.by_pair;
        const auto first = std::lower_bound(by_pair.begin(), by_pair.end(), std::make_pair(pair, std::size_t(0)));
        return {first, std::upper_bound(first, by_pair.end(),
                std::make_pair(pair, std::numeric_limits<std::size_t>::max()))};
    }

    // What a change that keys one pair at a time does to that pair's reads, taken from the change: the clips it grows,
    // by track, with their new start and offset; the number at the time of every channel it keys; and the channels of
    // the pair it adds, in order, with their clips.
    struct Pending {
        struct Grown {
            const Clip* clip = nullptr;
            Time start, offset;
        };
        struct Added {
            std::string clip, channel, component;
        };
        std::map<std::size_t, Grown> grown;
        std::unordered_map<std::string, double> keyed;
        std::vector<Added> added;
    };

    // Lays the pair's channels in the clip over the result at the content time, in sibling order, and then the
    // channels a pending change adds to the clip, which come after them.
    void lay_clip(const Clip& clip, Time content, std::optional<std::size_t> pair, DocumentValue& result,
            const Pending* pending) const {
        if (pair) {
            const auto [first, last] = channels_of(clip, *pair);
            for (auto entry = first; entry != last; ++entry) {
                const auto& channel = clip.channels[entry->second];
                std::optional<double> number;
                if (pending) {
                    const auto keyed = pending->keyed.find(clip.members[clip.records[entry->second].member].id);
                    if (keyed != pending->keyed.end()) number = keyed->second;
                }
                if (!number) number = evaluate_keys(channel.keys, content);
                if (number && std::isfinite(*number)) set_component(result, channel.component, *number);
            }
        }
        if (pending) lay_added(clip.id, result, *pending);
    }

    static void lay_added(std::string_view clip, DocumentValue& result, const Pending& pending) {
        for (const auto& added : pending.added) {
            const auto keyed = pending.keyed.find(added.channel);
            if (added.clip == clip && keyed != pending.keyed.end())
                set_component(result, added.component, keyed->second);
        }
    }

    // Lays the pair's channels over the stored value in evaluate()'s order, so the last write of a component wins.
    // Only the tracks that hold the pair's channels can write it.
    std::optional<DocumentValue> value(Time time, std::string_view object, std::string_view property) const {
        const auto* stored = document.get(object, property);
        if (!stored) return {};
        DocumentValue result = *stored;
        const auto pair = find_pair(object, property);
        if (!pair) return result;
        for (const auto& entry : pairs[*pair].tracks) {
            const auto& track = tracks[entry.first];
            if (track.mute) continue;
            if (const auto* clip = active(track, time)) lay_clip(*clip, time - clip->start + clip->offset, pair, result,
                    nullptr);
        }
        return result;
    }

    // The pair's value at the time once the change is applied, with the stored value it would then hold. The change
    // comes from key_property() for this pair at this time, and the index is current with the document: the change
    // grows only clips that hold no other clip's place on their track, keys channels at the time, and adds channels to
    // the clip that holds the time, or to a new clip on the last track, which applies after the others. It costs the
    // change, the tracks that hold the pair's channels or the change's clips, and the pair's channels.
    DocumentValue value_after(Time time, std::string_view object, std::string_view property, DocumentValue result,
            const Change& change) const {
        Pending pending;
        std::map<std::string, Pending::Grown> windows;
        for (const auto& edit : change.edits()) {
            const auto* number = std::get_if<double>(&edit.value);
            if (edit.kind == Change::Kind::Set) {
                const auto clip = clips.find(edit.id);
                if (clip != clips.end()) {
                    const auto* moment = std::get_if<Time>(&edit.value);
                    const auto* grown = clip->second.get();
                    auto& window = windows.emplace(edit.id, Pending::Grown{grown, grown->start, grown->offset})
                            .first->second;
                    if (moment && edit.property == start_property) window.start = *moment;
                    if (moment && edit.property == offset_property) window.offset = *moment;
                } else if (number && edit.property == value_property && document.contains(edit.id) &&
                        document.type(edit.id) == key_type) {
                    pending.keyed[std::string(document.parent(edit.id))] = *number;
                }
                continue;
            }
            if (edit.kind != Change::Kind::Create) continue;
            const auto found = [&](const char* name) {
                const auto value = edit.properties.find(name);
                return value == edit.properties.end() ? nullptr : &value->second;
            };
            if (edit.type == key_type) {
                const auto* value = found(value_property);
                if (value && std::holds_alternative<double>(*value)) pending.keyed[edit.parent] = std::get<double>(*value);
            } else if (edit.type == channel_type) {
                const auto* target = found(target_property);
                const auto* name = found(channel_property_property);
                const auto* component = found(component_property);
                if (target && std::holds_alternative<Ref>(*target) && std::get<Ref>(*target).id == object && name &&
                        std::holds_alternative<std::string>(*name) && std::get<std::string>(*name) == property)
                    pending.added.push_back({edit.parent, edit.id, component && std::holds_alternative<std::string>(
                            *component) ? std::get<std::string>(*component) : std::string()});
            }
        }
        for (const auto& entry : windows) pending.grown[entry.second.clip->track] = entry.second;

        // The tracks that can write the pair: those that hold its channels, its grown clips or its new channels.
        const auto pair = find_pair(object, property);
        std::vector<std::size_t> walk;
        if (pair)
            for (const auto& entry : pairs[*pair].tracks) walk.push_back(entry.first);
        for (const auto& entry : pending.grown) walk.push_back(entry.first);
        for (const auto& added : pending.added) {
            const auto clip = clips.find(added.clip);
            if (clip != clips.end()) walk.push_back(clip->second->track);
        }
        std::sort(walk.begin(), walk.end());
        walk.erase(std::unique(walk.begin(), walk.end()), walk.end());
        for (const auto index : walk) {
            if (tracks[index].mute) continue;
            const auto grown = pending.grown.find(index);
            if (grown != pending.grown.end())
                lay_clip(*grown->second.clip, time - grown->second.start + grown->second.offset, pair, result, &pending);
            else if (const auto* clip = active(tracks[index], time))
                lay_clip(*clip, time - clip->start + clip->offset, pair, result, &pending);
        }
        // A new clip holds only new channels, on the last track or a new one, so it writes after every other.
        for (const auto& added : pending.added) {
            const auto keyed = pending.keyed.find(added.channel);
            if (!clips.count(added.clip) && keyed != pending.keyed.end())
                set_component(result, added.component, keyed->second);
        }
        return result;
    }

    bool animates(std::string_view object, std::string_view property, std::string_view component) const {
        const auto pair = find_pair(object, property);
        if (!pair) return false;
        const auto& animated = pairs[*pair].animated;
        if (std::none_of(animated.begin(), animated.end(), [&](const auto& entry) { return entry.first == component; }))
            return false;
        const auto* stored = document.get(object, property);
        return stored && component_value(*stored, component);
    }

    PropertyState state(Time time, std::string_view object, std::string_view property,
            std::string_view component) const {
        const auto pair = find_pair(object, property);
        if (!pair) return PropertyState::Stored;
        // Walks backwards, so the first channel met for a component is the one whose write wins.
        constexpr std::size_t most_components = 9;
        std::string_view decided[most_components];
        std::size_t count = 0;
        auto result = PropertyState::Stored;
        for (auto track = tracks.rbegin(); track != tracks.rend(); ++track) {
            if (track->mute) continue;
            const auto* clip = active(*track, time);
            if (!clip) continue;
            const auto content = time - clip->start + clip->offset;
            auto [first, entry] = channels_of(*clip, *pair);
            while (entry != first) {
                const auto* channel = &clip->channels[(--entry)->second];
                if (!component.empty() && channel->component != component) continue;
                if (std::find(decided, decided + count, channel->component) != decided + count) continue;
                if (!number(*channel, content)) continue;
                if (count < most_components) decided[count++] = channel->component;
                const auto& keys = channel->keys;
                const auto key = std::partition_point(keys.begin(), keys.end(),
                        [content](const Key& key) { return key.time < content; });
                if (key != keys.end() && key->time == content) return PropertyState::Keyed;
                result = PropertyState::Animated;
                if (!component.empty()) return result;
            }
        }
        return result;
    }
};

AnimationIndex::AnimationIndex(const Document& document, std::string sequence)
        : impl_(std::make_unique<Impl>(document, std::move(sequence))) {
    impl_->rebuild_all();
    auto* impl = impl_.get();
    impl_->token = document.subscribe([impl](const DocumentChange& change) { impl->listen(change); });
}

AnimationIndex::~AnimationIndex() { impl_->document.unsubscribe(impl_->token); }

void AnimationIndex::set_sequence(std::string sequence) {
    if (sequence == impl_->sequence) return;
    impl_->sequence = std::move(sequence);
    impl_->full = true;
    ++impl_->revision;
}

const std::string& AnimationIndex::sequence() const { return impl_->sequence; }

std::uint64_t AnimationIndex::revision() const { return impl_->revision; }

void AnimationIndex::evaluate(Time time, OverrideSink& out) const {
    impl_->refresh();
    impl_->evaluate(time, out);
}

PropertyState AnimationIndex::state(Time time, std::string_view object, std::string_view property,
        std::string_view component) const {
    impl_->refresh();
    return impl_->state(time, object, property, component);
}

std::optional<DocumentValue> AnimationIndex::value(Time time, std::string_view object,
        std::string_view property) const {
    impl_->refresh();
    return impl_->value(time, object, property);
}

bool AnimationIndex::animates(std::string_view object, std::string_view property, std::string_view component) const {
    impl_->refresh();
    return impl_->animates(object, property, component);
}

EvaluationProvider animation_provider(std::shared_ptr<AnimationIndex> index) {
    if (!index) throw std::invalid_argument("The animation provider needs an index");
    const auto* own = &index->impl_->document;
    const auto same = [own](const Document& document) {
        if (own != &document) throw std::logic_error("The animation index reads another document");
    };
    EvaluationProvider provider;
    provider.id = "animation";
    provider.order = 100;
    provider.evaluate = [index, same](const Document& document, Time time, OverrideSink& out) {
        same(document);
        index->evaluate(time, out);
    };
    provider.state = [index, same](const Document& document, Time time, std::string_view object,
            std::string_view property, std::string_view component) {
        same(document);
        return index->state(time, object, property, component);
    };
    provider.revision = [index] { return index->revision(); };
    // Another document, such as a copy taken when a drag began, gets an index of its own on the same sequence.
    provider.bind = [index](const Document& document) {
        return animation_provider(std::make_shared<AnimationIndex>(document, index->sequence()));
    };
    return provider;
}

AnimationEdit commit_value(const Document& document, const AnimationIndex& index, const CommitRequest& request) {
    if (&index.impl_->document != &document) throw std::invalid_argument("The animation index reads another document");
    const auto refuse = [](const char* reason) { return AnimationEdit{Change(), reason}; };
    const auto& object = request.object;
    const auto& property = request.property;
    if (!document.contains(object)) return refuse(message("The object does not exist."));
    const auto* stored = property.empty() ? nullptr : document.get(object, property);
    if (!stored || components(*stored).empty()) return refuse(message("The property cannot be animated."));
    if (request.value.index() != stored->index()) return refuse(message("The component does not fit the property."));
    const auto names = components(*stored);
    for (const auto& name : names)
        if (!std::isfinite(*component_value(request.value, name))) return refuse(message("A value must be a finite number."));
    if (!within_time_limit(request.time)) return refuse(message("A time must lie within about 74 days of zero."));

    const auto requested = [&](const std::string& name) { return *component_value(request.value, name); };
    const auto shown = *index.value(request.time, object, property);
    std::vector<std::string> keyed, written;
    for (const auto& name : names)
        if (index.animates(object, property, name)) {
            if (requested(name) != *component_value(shown, name)) keyed.push_back(name);
        } else if (requested(name) != *component_value(*stored, name)) {
            written.push_back(name);
        }
    // The stored value with the written components, which keeps the stored numbers of the keyed ones.
    const auto stored_after = [&] {
        auto value = *stored;
        for (const auto& name : written) set_component(value, name, requested(name));
        return value;
    };
    const auto build = [&](Change keys) {
        if (!written.empty()) keys.set(object, property, stored_after());
        return keys;
    };
    if (keyed.empty()) return {build(Change()), {}};
    for (;;) {
        auto edit = key_property(document, {object, property, keyed, request.value, request.time, index.sequence()});
        if (!edit.refusal.empty()) return edit;
        auto change = build(std::move(edit.change));
        if (!grows_a_clip(document, change)) return {std::move(change), {}};
        // A grown clip's other channels may write components that were not keyed, so the value after the change is
        // read through the index and every component that would differ is keyed too.
        const auto result = index.impl_->value_after(request.time, object, property, stored_after(), change);
        bool added = false;
        for (const auto& name : names) {
            if (*component_value(result, name) == requested(name)) continue;
            if (std::find(keyed.begin(), keyed.end(), name) != keyed.end())
                throw std::logic_error("A keyed component does not show its value: " + name);
            keyed.push_back(name);
            written.erase(std::remove(written.begin(), written.end(), name), written.end());
            added = true;
        }
        if (!added) return {std::move(change), {}};
    }
}

}
