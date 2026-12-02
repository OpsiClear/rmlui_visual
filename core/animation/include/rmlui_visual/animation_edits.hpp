#pragma once

#include <rmlui_visual/animation.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Builders of the changes that edit sequences, tracks and clips. Each is a pure function of the document: it returns
// one change, which Document::apply accepts and whose inverse restores the document exactly, or an empty change with
// the first of these reasons that applies to it:
// 1. "The sequence does not exist." 2. "The track does not exist." 3. "The clip does not exist." 4. "Select a track."
// 5. "Select a clip." 6. "Select a key, clip or track." 7. "The item does not exist." 8. "A time must lie within
// about 74 days of zero." (a start, a duration, an offset or an end beyond time_limit) 9. "A duration must be longer
// than zero." 10. "A frame rate must give whole flicks per frame." 11. "Clips on one track cannot overlap." 12. "The
// time must lie inside the clip."
// A sequence is a root of type "sequence", a track a "track" under one, a clip a "clip" under a track, a channel a
// "channel" under a clip and a key a "key" under a channel; any other object is none of them. Times are flicks, and a
// clip holds the half-open range [start, start + duration): clips that only touch, such as [0, 100) and [100, 200),
// do not overlap. Only the clips the index reads count in an overlap. A property already at its new value is left out,
// so an edit that changes nothing gives an empty change without a reason.
// New objects get the ID <type>-<N>, counted up from the document's size + 1, and a new sequence, track or clip is
// named "Sequence N", "Track N" or "Clip N", with N one more than the root sequences, the sequence's tracks or the
// track's clips, stepped past a name one of them has.

// A root sequence of 24 fps over frames 1 to 250, Blender's defaults (start 1 frame, duration 250 frames), with one
// animation track. The name is trimmed of spaces, and an empty or blank one gives "Sequence N", which costs a scan of
// the document's roots.
AnimationEdit add_sequence(const Document& document, std::string_view name = {});
// Sets the sequence's range. Clips and keys keep their times.
AnimationEdit set_sequence_range(const Document& document, std::string_view sequence, Time start, Time duration);
// Keeps every time in flicks; nothing is retimed. Only an exact rate is accepted.
AnimationEdit set_sequence_rate(const Document& document, std::string_view sequence, FrameRate rate);
// Appended last, of kind "animation" and unmuted. The name is trimmed, and an empty or blank one gives "Track N".
AnimationEdit add_track(const Document& document, std::string_view sequence, std::string_view name = {});
// Mutes or unmutes every listed track. An empty list is refused with "Select a track."
AnimationEdit set_tracks_mute(const Document& document, const std::vector<std::string>& tracks, bool mute);
// Appended last on the track, named "Clip N", with offset 0. Where it would overlap a clip of the track, it goes as
// "Clip 1" on a new animation track, "Track N", placed right after the track among the sequence's children, as
// Blender's NLA puts a strip on a new track above a full one; that track comes later, so it wins where the two meet.
// Costs the track's clips, which it walks once for the overlap and once for the name, not the document, and for a new
// track the sequence's tracks.
AnimationEdit add_clip(const Document& document, std::string_view track, Time start, Time duration);

// A clip's new range, and its new offset when one is given; keys keep their content times, so a clip that moves
// without a new offset carries its keys along.
struct ClipRange {
    std::string clip;
    Time start, duration;
    std::optional<Time> offset;
};
// Each clip gets its range, and its offset when one is given; a clip listed twice takes its last entry. The result is
// judged as a whole, so clips that trade places on one track are accepted when the end state has no overlap. Only an
// overlap that involves a listed clip refuses, so clips that already overlapped in a hand-edited document never block
// an edit of another clip. An empty list is refused with "Select a clip." Costs the tracks of the listed clips, sorted
// once each.
AnimationEdit set_clip_ranges(const Document& document, const std::vector<ClipRange>& ranges);
// Splits the clip at a sequence time strictly inside it: the clip ends at the time, and a new clip, placed right after
// it among the track's children, covers the rest with an offset that continues the content time. The new clip holds a
// copy of every channel of the clip with every key and every property, keys outside its range included, so each half
// interpolates and extrapolates as the whole did and every value at every time stays exactly as it was. The time of
// an edge, or a clip the index cannot read, is refused with "The time must lie inside the clip.", and a continued
// offset beyond time_limit with "A time must lie within about 74 days of zero." Costs the clip's channels and keys and
// the track's clips.
AnimationEdit split_clip(const Document& document, std::string_view clip, Time time);
// Removes sequences, tracks, clips, channels and keys with their descendants. An item whose ancestor is also listed is
// carried by it. A channel left without keys goes too, and a clip left without channels stays, as do a track without
// clips and a sequence without tracks. Every object that refers to a removed one goes with it, transitively, as
// remove_with_referrers() builds it. An empty list is refused with "Select a key, clip or track.", and an ID that is
// not one of those items with "The item does not exist." Costs the items, their channels' keys and what goes.
AnimationEdit delete_items(const Document& document, const std::vector<std::string>& items);

// Builders of the changes that edit keys, with the conventions above. A key's time is a content time of its clip: the
// clip shows it at sequence time start - offset + time. A key may lie outside its clip's window, where it still shapes
// the curve but is not shown and adjacent_key_time() passes over it. A key the index reads has a time within
// time_limit and a finite value and finite handle values. They refuse with the first of these reasons that applies:
// 1. "The key does not exist." (an ID that is not a key under the schema's places) or "The channel does not exist."
// 2. "Select a key." 3. "A time must lie within about 74 days of zero." 4. "A value must be a finite number."
// 5. "The left handle must lie before its key and the right handle after it."
// A key listed twice counts once.

// A key at the channel's content time; an existing key at that exact time gets the value and keeps its
// interpolation and handles. Every key there that the index would read once its value is set gets the value, as
// key_property() does. A new key is appended with the interpolation, Bezier by default, as Blender keys. A new Bezier
// key gets flat handles a third of each neighbouring segment long, in whole flicks toward zero, where the neighbours
// are the nearest keys of the channel that the index reads strictly before and after the time: a missing neighbour
// mirrors the other side and a lone key keeps zeros. A neighbour of any interpolation whose side facing the new key
// has a zero time and value gets the same third there, the previous key's right handle and the next key's left one; a
// side set earlier is kept. Another interpolation gets no handles and changes no neighbour. Costs the channel's keys.
AnimationEdit insert_key(const Document& document, std::string_view channel, Time time, double value,
        Interpolation interpolation = Interpolation::Bezier);

struct KeyTime {
    std::string key;
    Time time;   // clip-content time
};
// Each key gets its time; a key listed twice takes its last entry. The result is judged as a whole, so keys that trade
// times, or a block of keys moved by one delta, never collide with themselves. Where a listed key that the index reads
// lands at the time of other keys of its channel that it reads, the listed one that comes last among its siblings
// stays and the change removes the others, so a channel never holds two keys it reads at one time where a key was
// placed: a key dropped onto another key replaces it. A listed key the index cannot read moves and removes nothing.
// Costs the keys of the listed keys' channels.
AnimationEdit set_key_times(const Document& document, const std::vector<KeyTime>& times);
// Every listed key gets the value. Costs the listed keys.
AnimationEdit set_key_values(const Document& document, const std::vector<std::string>& keys, double value);
// Sets how the segment from each key to the next one moves; a time on a key keeps its value exactly. Constant and
// linear keep the handles. Bezier gives each side of a listed key flat handles a third of its neighbouring segment
// long, each side on its own and only when that side's time and value are both zero: left_time =
// -((time - previous) / 3) and right_time = (next - time) / 3 in whole flicks toward zero, where the neighbours are the
// nearest keys of the channel that the index reads strictly before and after it in time. So keys set to Bezier one
// edit at a time end with the handles one edit of them all gives. A missing neighbour mirrors the other side, and a
// key without either keeps zeros. The first of the keys at the next key's time, as the evaluator takes it, gets the
// left handle -((next - time) / 3) when its left time and value are both zero. A side set to anything but zero is
// kept, and a side at exactly zero is filled again. Only the segment after the key changes shape, and the
// one before it when the previous key is a Bezier whose segment reads the new left handle. Costs the listed keys'
// channels' keys, sorted once each.
AnimationEdit set_key_interpolation(const Document& document, const std::vector<std::string>& keys,
        Interpolation interpolation);
// Sets the four handle numbers of every listed key; the times are relative to the key, left_time <= 0 <= right_time,
// and a handle beyond its segment is clamped, with its value offset scaled by the same factor, when evaluated, so a
// later move of a neighbour that shortens the segment keeps the handle's direction and leaves the stored handle as it
// is. The interpolation stays. Costs the listed keys.
AnimationEdit set_key_handles(const Document& document, const std::vector<std::string>& keys, Time left_time,
        Time right_time, double left_value, double right_value);

// The nearest key time of the sequence strictly after (forward) or before the time, in sequence time: each clip's
// keys mapped through its start and offset, every animation track included, muted ones too, as the timeline shows
// them; tracks of another kind are not. Only keys the index reads count, on channels it reads, in clips it reads, and
// only inside their clip's window, so a split's hidden copies are passed over and a key is never at or beyond the
// clip's end and never at time_limit. Nothing when there is none, or when the ID names no root sequence. Costs the
// sequence's tracks and clips, sorted once, and in the common case reads every key of the clips that start before the
// key found (forward) or end after it (backward), so a caller that runs every frame should not use it.
std::optional<Time> adjacent_key_time(const Document& document, std::string_view sequence, Time time, bool forward);

}
