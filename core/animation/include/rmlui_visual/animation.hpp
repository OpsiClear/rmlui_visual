#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr const char* sequence_type = "sequence";
inline constexpr const char* track_type = "track";
inline constexpr const char* clip_type = "clip";
inline constexpr const char* channel_type = "channel";
inline constexpr const char* key_type = "key";

inline constexpr const char* frame_rate_numerator_property = "frame_rate_numerator";
inline constexpr const char* frame_rate_denominator_property = "frame_rate_denominator";
inline constexpr const char* start_property = "start";
inline constexpr const char* duration_property = "duration";
inline constexpr const char* offset_property = "offset";
inline constexpr const char* kind_property = "kind";
inline constexpr const char* mute_property = "mute";
inline constexpr const char* target_property = "target";
inline constexpr const char* channel_property_property = "property";
inline constexpr const char* component_property = "component";
inline constexpr const char* time_property = "time";
inline constexpr const char* value_property = "value";
inline constexpr const char* interpolation_property = "interpolation";
inline constexpr const char* left_time_property = "left_time";
inline constexpr const char* right_time_property = "right_time";
inline constexpr const char* left_value_property = "left_value";
inline constexpr const char* right_value_property = "right_value";

inline constexpr const char* animation_track_kind = "animation";

// Frames per second as numerator / denominator, such as 24000 / 1001 for 23.976.
struct FrameRate {
    std::int64_t numerator = 24, denominator = 1;
};

// True when both parts are positive and one frame is a whole number of flicks, which holds for 24, 25, 30, 60 and
// their 1001 variants. Only an exact rate has frame times, so frames never drift from the flick grid.
bool exact(FrameRate rate);
// The time of a frame, exactly frame times the flicks of one frame, or nothing for an inexact rate or a time beyond
// time_limit. Frame 0 starts at time 0, and negative frames lie before it.
std::optional<Time> frame_time(std::int64_t frame, FrameRate rate);
// The fractional frame at a time, for any int64 time and any rate with positive parts; NaN for another rate. A time on
// a frame gives that frame exactly. The floor is the frame that holds the time, also before zero (one flick before
// zero is in frame -1), for frames within 2^53 of zero: where the nearest double would reach the next frame, the
// result is the largest double below it. Converting the result to an integer is the caller's risk: frame_floor is the
// integer query.
double frame_at(Time time, FrameRate rate);
// The frame that holds the time, floor(time * numerator / (denominator * flicks_per_second)) in exact integers, so
// one flick before zero is frame -1. It holds for any int64 time and for inexact rates too. Nothing for a rate whose
// parts are not both positive, or for a frame outside int64.
std::optional<std::int64_t> frame_floor(Time time, FrameRate rate);
// The time nearest to a fractional frame, rounded to the nearest flick: nothing for a frame that is not finite, a rate
// whose parts are not both positive, or a time beyond time_limit. A whole frame of an exact rate gives frame_time().
// The product is exact for any double and any int64 rate, and a time halfway between two flicks rounds away from zero.
std::optional<Time> time_at(double frame, FrameRate rate);

enum class Interpolation { Constant, Linear, Bezier };

// "constant", "linear" or "bezier", exactly; nothing for any other name.
std::optional<Interpolation> parse_interpolation(std::string_view name);

struct Key {
    Time time;
    double value = 0;
    // How the segment from this key to the next one moves.
    Interpolation interpolation = Interpolation::Linear;
    // Bezier handles relative to the key: left <= 0 <= right. A handle time beyond its segment, or on the wrong side
    // of its key, is clamped into the segment when used, so time stays monotonic along the curve, and its value
    // offset scales by the same factor, as Blender corrects a handle, so the handle keeps its direction (one on the
    // wrong side collapses onto its key). The stored handle stays as it is.
    Time left_time, right_time;
    double left_value = 0, right_value = 0;
};

// The value of one channel's keys at a time. The keys are sorted by time, stable for equal times (sibling order).
// Keys beyond time_limit are left out, and a time beyond it, or a list with no key inside it, gives nothing.
// - Before the first key the value is the first key's, and from the last key on it is the last key's.
// - Between two keys the earlier key's interpolation applies. Keys at one time have no segment between them, so the
//   value steps to the last of them at that time.
// - A time on a key gives that key's value exactly, and linear values are monotone between two keys. So are the
//   values of a Bezier segment whose handle values are 0, the flat handles new keys get, and one between two equal
//   values holds that value exactly: such a segment is clamped into its two values, so rounding never carries it past
//   them.
// - A non-finite value makes the segments beside its key non-finite. A non-finite right handle value affects only the
//   segment after its key and a left handle value only the one before it, and only where that segment is a bezier.
// - Keys out of order still give a defined value: a key's, or one from the segment between two neighbours that hold
//   the time between them.
// The lookup is a binary search, so its cost grows with the logarithm of the number of keys.
std::optional<double> evaluate_keys(const std::vector<Key>& sorted, Time time);

// The components a value can animate: "" for a double; x, y, z for a Vec3; translation.x .. scale.z for a
// Transform; r, g, b, a for a DocumentColor. Empty for any other type.
std::vector<std::string> components(const DocumentValue& value);
// The component's number, or nothing when the address is not one of components(value).
std::optional<double> component_value(const DocumentValue& value, std::string_view component);
// False, leaving the value as it was, when the component does not fit the value's type. Other components never change.
bool set_component(DocumentValue& value, std::string_view component, double number);

struct AnimationEdit;
struct CommitRequest;

// Indexes one sequence of a document for evaluation. It subscribes to the document, which outlives it, and keeps
// clip-sized parts current from each change; it rebuilds everything after a replace, or when it finds that the
// document moved past what its listener saw.
// The index reads only the shapes the schema allows and leaves out the rest, so nothing malformed reaches
// evaluate_keys whatever the document holds:
// - a track whose kind is not "animation", with its clips;
// - a clip without a start or a duration, whose duration is not positive, or whose start, duration, offset or end
//   lies beyond time_limit;
// - a channel without a target or a property name;
// - a key without a time or a double value, whose time lies beyond time_limit, or whose value or handle value is not
//   finite.
// A property of the wrong type counts as absent and takes the schema's default: mute false, kind "animation", offset
// 0, component "", interpolation linear and handles 0. An unknown interpolation name is linear too.
// Clips are sorted by start and keys by time, both by sibling order for equal times.
// It reads the document by reference and holds no pointer into it. After a replace() it rebuilds, and after a move from
// the document it rebuilds at the next read, so it drives nothing from what the move took away, even once the
// moved-from document is edited again.
// A read of the index, or of a view it feeds, from inside a document listener that runs before the index's own
// rebuilds the whole index for that change. Read values in a frame or a module's tick, not in document listeners.
// Use it from the UI thread only.
class AnimationIndex {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend EvaluationProvider animation_provider(std::shared_ptr<AnimationIndex> index);
    friend AnimationEdit commit_value(const Document& document, const AnimationIndex& index,
        const CommitRequest& request);

public:
    AnimationIndex(const Document& document, std::string sequence);
    ~AnimationIndex();
    AnimationIndex(const AnimationIndex&) = delete;
    AnimationIndex& operator=(const AnimationIndex&) = delete;
    // An empty ID, or one that names no sequence, evaluates nothing until a sequence with that ID appears.
    void set_sequence(std::string sequence);
    const std::string& sequence() const;
    // Advances when set_sequence() picks another sequence, the one change to what evaluate() sets that the document
    // and the time do not show. Never 0.
    std::uint64_t revision() const;
    // Sets one whole value per driven object and property, in the order the pairs were first driven:
    // - Unmuted tracks apply in sibling order. A track's active clip at t is the last sibling with
    //   start <= t < start + duration, and its channels apply in sibling order at content time t - start + offset.
    // - Each channel writes its component into a working copy of the target property, which starts from the stored
    //   value. Channels on different components of one property compose into one value. Where two channels write the
    //   same component, the later one wins: a later track over an earlier one, and a later sibling within a clip.
    // - A channel contributes nothing when its target or property is missing, when its component does not fit the
    //   stored value's type, or when its value at that time is missing or not finite. The index filters keys, not
    //   stored values: the components it writes are finite, and every other component keeps the stored number
    //   exactly, a non-finite one included, as it reads when the property is not driven.
    // Evaluation costs the channels of the active clips, and allocates nothing while the index is current.
    void evaluate(Time time, OverrideSink& out) const;
    // For one component, the state of the channel whose write wins: Keyed when it has a key at exactly the content
    // time, Animated when it writes, and Stored without one. An empty component asks about the whole property: Keyed
    // when any winning channel is keyed. It costs a search per unmuted track and the asked pair's own channels.
    PropertyState state(Time time, std::string_view object, std::string_view property,
        std::string_view component) const;
    // The stored value with this index's channels at the time laid over it, as evaluate() would set it, or the stored
    // value when no channel writes it. Nothing when the document does not store the property. Costs one search per
    // unmuted track that holds a channel of the property, plus the property's channels.
    std::optional<DocumentValue> value(Time time, std::string_view object, std::string_view property) const;
    // Whether an unmuted animation track of the sequence holds a channel for the component with a key the index reads,
    // at any time. False for a component that does not fit the stored value, which no channel can write. Costs the
    // pair's animated components, not its channels.
    bool animates(std::string_view object, std::string_view property, std::string_view component) const;
};

// The provider "animation", order 100, with the index's evaluation, state and revision. It has no commit or key
// operator, so the view refuses edits of the values it drives. It throws std::invalid_argument for a null index, and
// its functions throw std::logic_error when the view's document is not the index's. One view takes one animation
// provider: its ID is fixed, so a second add_provider() of one throws. Its bind gives another document, such as a copy
// taken when a drag began, a provider over an index of its own on the sequence with the same ID.
EvaluationProvider animation_provider(std::shared_ptr<AnimationIndex> index);

// A change for an operator to return, or the full-sentence reason it would refuse.
struct AnimationEdit {
    Change change;
    std::string refusal;
};
struct KeyRequest {
    std::string object, property;
    std::vector<std::string> components;   // empty: every component of the property's value
    DocumentValue value;                    // the whole value to key, as the view shows it
    Time time;                              // sequence time
    std::string sequence;                   // empty: the first root sequence, or a new one
    Interpolation interpolation = Interpolation::Bezier;
};
// Keys the components at the time. Creates what is missing, in one change: a sequence of 24 fps over frames 1 to 250
// (Blender's defaults), an animation track, a clip covering the sequence (or the first clip, extended to cover the
// time), and a channel per component. A key at the same content time gets the new value.
// - It keys every listed component without comparing it with the value shown; the caller compares against the
//   evaluated value and lists what changed. A component listed twice is keyed once. It never writes stored values:
//   setting the stored value of a component without a channel is a commit operator's work.
// - The components are placed in the property's own order, so the order of the list changes neither the change nor
//   the new IDs.
// - On each track one clip holds the time for every component of the request: its active clip, else the clip that
//   ends last before the time, grown, or else the first that starts after it, grown.
// - Each component's key goes, among the unmuted animation tracks of the sequence:
//   a. to the channel that drives the component at the time, as the index picks it: the last track whose active
//      clip has a channel with a key the index reads, and the last such channel in that clip;
//   b. else to a channel of the component that writes nothing at the time, in the clip that holds the time on its
//      track: the last such track, so a component stays on its track;
//   c. else to a new channel on the last unmuted animation track, in the clip that holds the time there, else in a new
//      clip that covers the sequence's range (or frames 1 to 250 at 24 fps when the sequence has no valid range)
//      and the time; a track is created when none qualifies.
//   Channels are found through the references to the object, so the cost follows the object's channels; the last
//   track is found from the end of the sequence, and the tracks are walked once only when the object's channels lie
//   on more than one.
// - Overlapping clips, which only a hand-edited document holds, are tolerated and never block a key: the key goes to
//   the clip that holds the time, the later sibling as the index reads it, else the nearest clip grows to the time
//   without crossing a clip the index reads.
// - Growing never makes clips of a track overlap. A clip that ends before the time grows to the later of the
//   sequence's end and one flick past the time, but no further than the next clip's start, which lies after the
//   time because no clip of the track holds it. A clip that starts after the time starts at it, with its offset moved
//   so that its keys keep their sequence times. A grown clip's other channels also write in the range it gained,
//   which can override earlier tracks there.
// - Every key at that content time that the index reads gets the new value and keeps its interpolation and handles.
//   A new key has the request's interpolation, Bezier unless the request names another, as Blender keys. A new
//   Bezier key gets flat handles a third of each neighbouring segment long, as insert_key() gives them: a missing
//   neighbour is mirrored, a lone key keeps zeros, and a neighbour of any interpolation with a zero facing side gets
//   the same third there, so a new key never makes a kinked segment. Another interpolation gets no handles and leaves
//   the neighbours alone. Placing a key reads its channel's keys once, as replacing one at the time already did.
// - New objects get the ID <type>-<N>, with N counted up from the document's size + 1 to the first free ID. A new
//   sequence, track or clip is also named "Sequence N", "Track N" or "Clip N", with N counted per type instead: one
//   more than the root sequences, the sequence's tracks or the track's clips, stepped past a name one of them already
//   has. So the first sequence of a document of two objects is "Sequence 1".
// The change is empty when it refuses, with the first of these reasons that applies:
// 1. "The object does not exist."
// 2. "The property cannot be animated." The property is absent, or its stored type has no components.
// 3. "The component does not fit the property." A listed component is not one of the stored value's, or the value
//    has another type than the stored one.
// 4. "A value must be a finite number." A keyed component of the value is not finite.
// 5. "A time must lie within about 74 days of zero." The time lies beyond time_limit, or the clip that would hold the
//    key would end, last or hold the key beyond it. A key at exactly time_limit is always refused, because its clip
//    must end after it and within the limit.
// 6. "The sequence does not exist." The named sequence is not a root of type "sequence".
// The change passes Document::apply, and the inverse it returns restores the document exactly.
AnimationEdit key_property(const Document& document, const KeyRequest& request);

struct CommitRequest {
    std::string object, property;
    DocumentValue value;   // the whole new value, of the stored type
    Time time;             // sequence time
};
// Records an edit of a driven property at the time in one change: each component that the index animates and whose
// number differs from the one value() shows is keyed through key_property() in the index's sequence; each other
// component whose number differs from the stored one is written to the stored value, which keeps the stored numbers of
// the keyed components. When no clip grows, equal numbers change nothing, so an unchanged value gives an empty change.
// Zeros of either sign are equal, as they are to Document::apply, which skips a Set of an equal value.
// - When keying grows a clip whose other channels would then change the shown number of a component of the property at
//   the time, that component is keyed too, at its requested number, though it equals the shown one. Applying the change
//   and evaluating at the time through the index gives exactly the requested numbers. Other properties and other
//   objects that the grown clip drives can still change at that time, as key_property() says.
// - It refuses with key_property()'s reasons, in its order, with an empty change: the time is checked before anything
//   is built, and every component of the value must be finite, keyed or not. "The sequence does not exist." and the
//   clip reach of reason 5 apply only when a component is keyed.
// - No key can lie at exactly time_limit, because its clip must end after it and within the limit. So a commit at
//   time_limit that keys a component is refused with "A time must lie within about 74 days of zero.", while one that
//   only writes the stored value is accepted.
// It throws std::invalid_argument when the index reads another document, and std::logic_error for an unreachable state,
// as key_property() does. It costs the object's channels and, when the change grows a clip, the tracks that hold the
// property's channels, never a copy of the document.
AnimationEdit commit_value(const Document& document, const AnimationIndex& index, const CommitRequest& request);

}
