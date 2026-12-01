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

// A root sequence of 24 fps and 240 frames from 0 with one animation track. The name is trimmed of spaces, and an
// empty or blank one gives "Sequence N".
AnimationEdit add_sequence(const Document& document, std::string_view name = {});
// Sets the sequence's range. Clips and keys keep their times.
AnimationEdit set_sequence_range(const Document& document, std::string_view sequence, Time start, Time duration);
// Keeps every time in flicks; nothing is retimed. Only an exact rate is accepted.
AnimationEdit set_sequence_rate(const Document& document, std::string_view sequence, FrameRate rate);
// Appended last, of kind "animation" and unmuted. The name is trimmed, and an empty or blank one gives "Track N".
AnimationEdit add_track(const Document& document, std::string_view sequence, std::string_view name = {});
// Mutes or unmutes every listed track. An empty list is refused with "Select a track."
AnimationEdit set_tracks_mute(const Document& document, const std::vector<std::string>& tracks, bool mute);
// Appended last on the track, named "Clip N", with offset 0. It may not overlap a clip of the track. Costs the
// track's clips, which it walks once for the overlap and once for the name, not the document.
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

}
