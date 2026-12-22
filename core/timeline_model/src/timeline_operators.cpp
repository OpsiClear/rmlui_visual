#include <rmlui_visual/timeline_model.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/scene_model.hpp>

#include "timeline_operators.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

using Text = std::function<std::string(std::string_view)>;

constexpr auto select_object_reason = message("Select an object to key.");
constexpr auto not_keyable_reason = message("Only scene objects can be keyed.");

const std::string* string_parameter(const OperatorParams& params, std::string_view name) {
    const auto found = params.find(name);
    return found == params.end() ? nullptr : std::get_if<std::string>(&found->second);
}

const Time* time_parameter(const OperatorParams& params) {
    const auto found = params.find("time");
    return found == params.end() ? nullptr : std::get_if<Time>(&found->second);
}

ActionStatus disabled(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

OperatorParameter parameter(const char* name, const char* description, ParameterType type, bool required = false) {
    OperatorParameter declared;
    declared.name = name;
    declared.description = description;
    declared.type = type;
    declared.required = required;
    return declared;
}

// The edit a commit operator's run makes, or nothing when a required parameter is missing, which the registry refuses
// before the poll runs. The action status polls without parameters, and the registry then names the missing one.
std::optional<AnimationEdit> commit_edit(const Document& document, const AnimationIndex& index,
        const OperatorParams& params, std::string_view property) {
    const auto* object = string_parameter(params, "object");
    const auto* time = time_parameter(params);
    const auto value = params.find(property);
    if (!object || !time || value == params.end()) return std::nullopt;
    return commit_value(document, index, {*object, std::string(property), value->second, *time});
}

// The edit animation.key_property makes. Without "object" it keys the spatial members of the selection, each built
// against a copy of the document with the earlier ones applied, so the first creates the sequence the others use.
std::optional<AnimationEdit> key_edit(const Document& document, const AnimationIndex& index,
        const OperatorParams& params, const Selection& selection, const ObjectTypes* types) {
    const auto* property = string_parameter(params, "property");
    const auto* time = time_parameter(params);
    if (!property || !time) return std::nullopt;
    std::vector<std::string> objects;
    if (const auto* object = string_parameter(params, "object")) {
        // Keying a timeline item would animate the animation.
        if (types && document.contains(*object) && !types->spatial(document.type(*object)))
            return AnimationEdit{Change(), not_keyable_reason};
        objects.push_back(*object);
    } else {
        for (const auto& id : selection.objects())
            if (document.contains(id) && (!types || types->spatial(document.type(id)))) objects.push_back(id);
    }
    if (objects.empty()) return AnimationEdit{Change(), select_object_reason};
    KeyRequest request;
    request.property = *property;
    if (const auto* component = string_parameter(params, "component")) request.components.push_back(*component);
    request.time = *time;
    request.sequence = index.sequence();
    const auto shown = [&](const std::string& object) {
        // A missing object or property has no value, and key_property() refuses it before reading the value.
        return index.value(*time, object, *property).value_or(DocumentValue());
    };
    if (objects.size() == 1) {
        request.object = objects.front();
        request.value = shown(request.object);
        return key_property(document, request);
    }
    Document working(document);
    AnimationEdit total;
    for (const auto& object : objects) {
        request.object = object;
        request.value = shown(object);
        auto edit = key_property(working, request);
        if (!edit.refusal.empty()) return AnimationEdit{Change(), std::move(edit.refusal)};
        working.apply(edit.change);
        total.change.append(edit.change);
    }
    return total;
}

ActionStatus status_of(const std::optional<AnimationEdit>& edit, const Text& text) {
    return edit && !edit->refusal.empty() ? disabled(text(edit->refusal)) : ActionStatus();
}

std::string transform_merge_key(const OperatorParams& params, const ActionContext&) {
    const auto found = params.find("gesture");
    if (found == params.end()) return {};
    const auto* gesture = std::get_if<std::int64_t>(&found->second);
    if (!gesture) return {};
    return std::string(animated_transform_operator) + ":" + std::to_string(*gesture);
}

constexpr auto no_sequence_reason = message("Add a sequence first.");

template <typename Value>
const Value* value_of(const OperatorParams& params, std::string_view name) {
    const auto found = params.find(name);
    return found == params.end() ? nullptr : std::get_if<Value>(&found->second);
}

// A stored time, or zero for a missing object or property, which the builders then judge.
Time stored_time(const Document& document, std::string_view id, std::string_view property) {
    if (!document.contains(id)) return {};
    const auto* value = document.get(id, property);
    const auto* time = value ? std::get_if<Time>(value) : nullptr;
    return time ? *time : Time{};
}

// The time moved by the delta. When either lies beyond time_limit, a time beyond it, which the builders refuse, so the
// sum never overflows.
Time shifted(Time time, Time delta) {
    if (!within_time_limit(time) || !within_time_limit(delta)) return Time{time_limit + 1};
    return Time{time.flicks + delta.flicks};
}

bool timeline_item(std::string_view type) {
    return type == sequence_type || type == track_type || type == clip_type || type == channel_type ||
        type == key_type;
}

// The items without an ancestor among them. Costs the items' ancestors.
std::vector<std::string> carried(const Document& document, std::vector<std::string> items) {
    if (items.size() < 2) return items;
    const std::unordered_set<std::string_view> among(items.begin(), items.end());
    std::vector<std::string> kept;
    for (const auto& item : items) {
        auto at = document.contains(item) ? document.parent(item) : std::string_view();
        while (!at.empty() && !among.count(at)) at = document.parent(at);
        if (at.empty()) kept.push_back(item);
    }
    return kept;
}

bool of_type(const Document& document, std::string_view id, const char* type) {
    if (!document.contains(id)) return false;
    const auto found = document.type(id);
    return type ? found == type : timeline_item(found);
}

// The items a run acts on: the ID parameter's item; else ActionContext::item alone when the timeline selection does not
// hold it, or nothing when that item is not of the type; else the selection's members of the type, or every timeline
// item for a null type, in the order chosen. An item whose ancestor is also acted on is carried by it. It reads the
// selection and the items' ancestors only.
std::vector<std::string> targets(const Document& document, const OperatorParams& params, const ActionContext& context,
        const Selection& selection, std::string_view parameter, const char* type) {
    if (const auto* named = string_parameter(params, parameter)) return {*named};
    if (!context.item.empty() && !selection.contains(context.item)) {
        if (!of_type(document, context.item, type)) return {};
        return {context.item};
    }
    std::vector<std::string> chosen;
    for (const auto& id : selection.objects())
        if (of_type(document, id, type)) chosen.push_back(id);
    return carried(document, std::move(chosen));
}

constexpr auto shared_channel_reason = message("Two keys of one channel cannot move to one time.");

// Whether two of the keys share a channel, where set_key_times() would keep only one of them at one time.
bool share_a_channel(const Document& document, const std::vector<std::string>& keys) {
    std::unordered_set<std::string_view> seen_keys, channels;
    for (const auto& key : keys) {
        if (!seen_keys.insert(key).second || !document.contains(key) || document.type(key) != key_type) continue;
        if (!channels.insert(document.parent(key)).second) return true;
    }
    return false;
}

// What a run acts on, or the reason it has nothing to act on.
struct Chosen {
    std::vector<std::string> ids;
    std::string none;
};
using Choose = std::function<Chosen(const Document&, const OperatorParams&, const ActionContext&)>;
// The edit of a run for the chosen items, or nothing when a required parameter is missing, which only an action's
// status leaves out: the registry refuses such a run before it polls.
using Build = std::function<std::optional<AnimationEdit>(const Document&, const OperatorParams&,
    const std::vector<std::string>&)>;

// The reason a run would be refused, untranslated, or empty. It runs the builder once.
std::string refusal_of(const Choose& choose, const Build& build, const Document& document,
        const OperatorParams& params, const ActionContext& context) {
    auto chosen = choose(document, params, context);
    if (!chosen.none.empty()) return std::move(chosen.none);
    auto edit = build(document, params, chosen.ids);
    return edit ? std::move(edit->refusal) : std::string();
}

// A poll without parameters, remembered for the revisions, the context item and the current sequence it found it at,
// because a palette or a menu asks every frame and equal revisions imply equal contents.
// The refusals of the polls that read the same document, timeline selection, context item and current sequence, one
// per set of parameters, so the menu's polls with parameters are remembered as the palette's poll without them is.
struct PollMemo {
    struct Entry {
        OperatorParams params;
        std::string refusal;
    };
    // A few sets of parameters, such as the menu's three interpolations, with the oldest dropped beyond them.
    static constexpr std::size_t max_entries = 8;
    std::uint64_t document = 0, selection = 0;
    std::string item, sequence;
    std::vector<Entry> entries;
};

std::string gesture_key(std::string_view id, const OperatorParams& params) {
    const auto* gesture = value_of<std::int64_t>(params, "gesture");
    return gesture ? std::string(id) + ":" + std::to_string(*gesture) : std::string();
}

// Registers one timeline edit: its ID, title and placements, a one-sentence description, its schema, what it acts on,
// what it builds and whether a shared "gesture" merges its runs.
using AddEdit = std::function<void(ActionDefinition, const char*, std::vector<OperatorParameter>, Choose, Build,
    bool)>;

std::optional<AnimationEdit> split_clips(const Document& document, const std::vector<std::string>& clips, Time time);

std::vector<ClipRange> moved_clips(const Document& document, const std::vector<std::string>& clips, Time delta) {
    std::vector<ClipRange> ranges;
    ranges.reserve(clips.size());
    for (const auto& clip : clips)
        ranges.push_back({clip, shifted(stored_time(document, clip, start_property), delta),
            stored_time(document, clip, duration_property), std::nullopt});
    return ranges;
}

std::vector<KeyTime> moved_keys(const Document& document, const std::vector<std::string>& keys, Time delta) {
    std::vector<KeyTime> times;
    times.reserve(keys.size());
    for (const auto& key : keys) times.push_back({key, shifted(stored_time(document, key, time_property), delta)});
    return times;
}

void add_edits(const AddEdit& add, const Text& text, const Selection& selection,
        std::shared_ptr<const AnimationIndex> index) {
    using Type = ParameterType;
    const auto category = text(message("Timeline"));
    const std::vector<std::string> interpolations{"constant", "linear", "bezier"};
    // The members of the timeline selection of one type, with the builder's sentence for an empty list.
    const auto members = [&selection](const char* parameter, const char* type,
            std::string (*none)(const Document&)) -> Choose {
        return [&selection, parameter, type, none](const Document& document, const OperatorParams& params,
                const ActionContext& context) {
            Chosen chosen;
            chosen.ids = targets(document, params, context, selection, parameter, type);
            if (chosen.ids.empty()) chosen.none = none(document);
            return chosen;
        };
    };
    const auto tracks = members("track", track_type, [](const Document& document) {
        return set_tracks_mute(document, {}, true).refusal;
    });
    const auto clips = members("clip", clip_type, [](const Document& document) {
        return set_clip_ranges(document, {}).refusal;
    });
    const auto keys = members("key", key_type, [](const Document& document) {
        return set_key_values(document, {}, 0).refusal;
    });
    const auto items = members("item", nullptr, [](const Document& document) {
        return delete_items(document, {}).refusal;
    });
    // The "sequence" parameter, or the current sequence.
    const Choose sequence = [index](const Document&, const OperatorParams& params, const ActionContext&) {
        Chosen chosen;
        if (const auto* named = string_parameter(params, "sequence")) chosen.ids.push_back(*named);
        else if (!index->sequence().empty()) chosen.ids.push_back(index->sequence());
        else chosen.none = no_sequence_reason;
        return chosen;
    };
    // An operator whose required parameter names where it adds.
    const Choose named = [](const Document&, const OperatorParams&, const ActionContext&) { return Chosen(); };
    const auto with_choices = [](OperatorParameter declared, std::vector<std::string> choices,
            std::optional<DocumentValue> initial = std::nullopt) {
        declared.choices = std::move(choices);
        declared.initial = std::move(initial);
        return declared;
    };

    add({add_sequence_operator, text(message("Add Sequence")), category, "", "", {{"palette", 5, 0}}},
        "Adds a root sequence of 24 fps over frames 1 to 250 with one animation track.",
        {parameter("name", "The new sequence's name; when omitted or blank, Sequence N.", Type::String)}, named,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>&) {
            const auto* name = string_parameter(params, "name");
            return std::optional<AnimationEdit>(add_sequence(document, name ? *name : std::string_view()));
        }, false);
    add({set_sequence_range_operator, text(message("Set Sequence Range")), category},
        "Sets the range of a sequence, whose clips and keys keep their times.",
        {parameter("sequence", "The sequence to change; when omitted, the current sequence.", Type::String),
            parameter("start", "The time the range starts at.", Type::Time, true),
            parameter("duration", "The length of the range, longer than zero.", Type::Time, true)}, sequence,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* start = value_of<Time>(params, "start");
            const auto* duration = value_of<Time>(params, "duration");
            if (!start || !duration) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_sequence_range(document, ids.front(), *start, *duration));
        }, false);
    add({set_sequence_rate_operator, text(message("Set Frame Rate")), category},
        "Sets the frame rate of a sequence, keeping every time in flicks.",
        {parameter("sequence", "The sequence to change; when omitted, the current sequence.", Type::String),
            parameter("numerator", "The frames per second times the denominator.", Type::Integer, true),
            parameter("denominator", "The denominator of the frames per second, such as 1001.", Type::Integer,
                true)}, sequence,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* numerator = value_of<std::int64_t>(params, "numerator");
            const auto* denominator = value_of<std::int64_t>(params, "denominator");
            if (!numerator || !denominator) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_sequence_rate(document, ids.front(),
                FrameRate{*numerator, *denominator}));
        }, false);
    add({add_track_operator, text(message("Add Track")), category},
        "Appends an unmuted animation track to a sequence.",
        {parameter("sequence", "The sequence to add the track to.", Type::String, true),
            parameter("name", "The new track's name; when omitted or blank, Track N.", Type::String)}, named,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>&) {
            const auto* sequence_id = string_parameter(params, "sequence");
            const auto* name = string_parameter(params, "name");
            if (!sequence_id) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(add_track(document, *sequence_id, name ? *name : std::string_view()));
        }, false);
    add({set_track_mute_operator, text(message("Mute Track")), category},
        "Mutes or unmutes tracks, whose clips then drive nothing or drive again.",
        {parameter("track", "The track to change; when omitted, the selected tracks, or the context item alone when "
            "that item is not selected.", Type::String),
            parameter("mute", "Whether the tracks are muted.", Type::Bool, true)}, tracks,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* mute = value_of<bool>(params, "mute");
            if (!mute) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_tracks_mute(document, ids, *mute));
        }, false);
    add({add_clip_operator, text(message("Add Clip")), category},
        "Appends a clip to a track, or to a new track right after it when the clip would overlap one of its clips.",
        {parameter("track", "The track to add the clip to.", Type::String, true),
            parameter("start", "The sequence time the clip starts at.", Type::Time, true),
            parameter("duration", "The length of the clip, longer than zero.", Type::Time, true)}, named,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>&) {
            const auto* track = string_parameter(params, "track");
            const auto* start = value_of<Time>(params, "start");
            const auto* duration = value_of<Time>(params, "duration");
            if (!track || !start || !duration) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(add_clip(document, *track, *start, *duration));
        }, false);
    add({set_clip_range_operator, text(message("Set Clip Range")), category},
        "Moves or trims clips, whose keys keep their content times unless a new offset is given.",
        {parameter("clip", "The clip to change; when omitted, the selected clips, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("start", "The sequence time the clip starts at.", Type::Time, true),
            parameter("duration", "The length of the clip, longer than zero.", Type::Time, true),
            parameter("offset", "The content time at the clip's start; when omitted, the clip keeps its offset.",
                Type::Time),
            parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                Type::Integer)}, clips,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* start = value_of<Time>(params, "start");
            const auto* duration = value_of<Time>(params, "duration");
            if (!start || !duration) return std::optional<AnimationEdit>();
            std::optional<Time> offset;
            if (const auto* given = value_of<Time>(params, "offset")) offset = *given;
            std::vector<ClipRange> ranges;
            for (const auto& clip : ids) ranges.push_back({clip, *start, *duration, offset});
            return std::optional<AnimationEdit>(set_clip_ranges(document, ranges));
        }, true);
    add({move_clips_operator, text(message("Move Clips")), category},
        "Moves clips by one time with their keys, judging overlaps where the clips end up.",
        {parameter("clip", "The clip to move; when omitted, the selected clips, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("delta", "The time each clip moves by, negative to move it earlier.", Type::Time, true),
            parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                Type::Integer)}, clips,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* delta = value_of<Time>(params, "delta");
            if (!delta) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_clip_ranges(document, moved_clips(document, ids, *delta)));
        }, true);
    add({split_clip_operator, text(message("Split Clip")), category},
        "Splits clips at a sequence time into two clips that show exactly what the clip showed.",
        {parameter("clip", "The clip to split; when omitted, the selected clips, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("time", "The sequence time to split at, strictly inside each clip.", Type::Time, true)}, clips,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* time = value_of<Time>(params, "time");
            if (!time) return std::optional<AnimationEdit>();
            return split_clips(document, ids, *time);
        }, false);
    add({insert_key_operator, text(message("Insert Key")), category},
        "Inserts a key into a channel, or gives a key at the same time the value.",
        {parameter("channel", "The channel to key.", Type::String, true),
            parameter("time", "The key's content time in its clip.", Type::Time, true),
            parameter("value", "The key's value.", Type::Real, true),
            with_choices(parameter("interpolation", "How the segment after a new key moves.", Type::String),
                interpolations, DocumentValue(std::string("bezier")))}, named,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>&) {
            const auto* channel = string_parameter(params, "channel");
            const auto* time = value_of<Time>(params, "time");
            const auto* value = value_of<double>(params, "value");
            if (!channel || !time || !value) return std::optional<AnimationEdit>();
            const auto* name = string_parameter(params, "interpolation");
            const auto interpolation = name ? parse_interpolation(*name) : std::nullopt;
            return std::optional<AnimationEdit>(insert_key(document, *channel, *time, *value,
                interpolation.value_or(Interpolation::Bezier)));
        }, false);
    add({set_key_time_operator, text(message("Set Key Time")), category},
        "Moves keys to a content time, where a key dropped onto another key replaces it.",
        {parameter("key", "The key to move; when omitted, the selected keys, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("time", "The new content time in the key's clip.", Type::Time, true),
            parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                Type::Integer)}, keys,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* time = value_of<Time>(params, "time");
            if (!time) return std::optional<AnimationEdit>();
            std::vector<KeyTime> times;
            for (const auto& key : ids) times.push_back({key, *time});
            auto edit = set_key_times(document, times);
            if (edit.refusal.empty() && share_a_channel(document, ids))
                edit = AnimationEdit{Change(), shared_channel_reason};
            return std::optional<AnimationEdit>(std::move(edit));
        }, true);
    add({move_keys_operator, text(message("Move Keys")), category},
        "Moves keys by one time, where a key dropped onto another key replaces it.",
        {parameter("key", "The key to move; when omitted, the selected keys, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("delta", "The time each key moves by, negative to move it earlier.", Type::Time, true),
            parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                Type::Integer)}, keys,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* delta = value_of<Time>(params, "delta");
            if (!delta) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_key_times(document, moved_keys(document, ids, *delta)));
        }, true);
    add({set_key_value_operator, text(message("Set Key Value")), category, "", "", {{"palette", 5, 1}}},
        "Sets the value of keys.",
        {parameter("key", "The key to change; when omitted, the selected keys, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("value", message("The new value, a finite number."), Type::Real, true),
            parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                Type::Integer)}, keys,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* value = value_of<double>(params, "value");
            if (!value) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_key_values(document, ids, *value));
        }, true);
    add({set_key_interpolation_operator, text(message("Set Interpolation")), category, "", "", {{"palette", 5, 2}}},
        "Sets how the segment after each key moves, giving Bezier keys flat handles a third of a segment long.",
        {parameter("key", "The key to change; when omitted, the selected keys, or the context item alone when that "
            "item is not selected.", Type::String),
            with_choices(parameter("interpolation", message("How the segment after the key moves."), Type::String, true),
                interpolations)}, keys,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* name = string_parameter(params, "interpolation");
            const auto interpolation = name ? parse_interpolation(*name) : std::nullopt;
            if (!interpolation) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_key_interpolation(document, ids, *interpolation));
        }, false);
    add({set_key_handles_operator, text(message("Set Key Handles")), category},
        "Sets the Bezier handles of keys, relative to each key.",
        {parameter("key", "The key to change; when omitted, the selected keys, or the context item alone when that "
            "item is not selected.", Type::String),
            parameter("left_time", "The left handle's time before the key, zero or negative.", Type::Time, true),
            parameter("right_time", "The right handle's time after the key, zero or positive.", Type::Time, true),
            parameter("left_value", "The left handle's value relative to the key's.", Type::Real, true),
            parameter("right_value", "The right handle's value relative to the key's.", Type::Real, true)}, keys,
        [](const Document& document, const OperatorParams& params, const std::vector<std::string>& ids) {
            const auto* left_time = value_of<Time>(params, "left_time");
            const auto* right_time = value_of<Time>(params, "right_time");
            const auto* left_value = value_of<double>(params, "left_value");
            const auto* right_value = value_of<double>(params, "right_value");
            if (!left_time || !right_time || !left_value || !right_value) return std::optional<AnimationEdit>();
            return std::optional<AnimationEdit>(set_key_handles(document, ids, *left_time, *right_time, *left_value,
                *right_value));
        }, false);
    add({delete_timeline_items_operator, text(message("Delete Timeline Items")), category, "", "",
            {{"palette", 5, 3}, {timeline_context_surface, 1, 0}}},
        "Deletes keys, clips and tracks with their descendants and the channels left without keys.",
        {parameter("item", "The item to delete; when omitted, the selected keys, clips and tracks, or the context "
            "item alone when that item is not selected.", Type::String)}, items,
        [](const Document& document, const OperatorParams&, const std::vector<std::string>& ids) {
            return std::optional<AnimationEdit>(delete_items(document, ids));
        }, false);
}

std::optional<AnimationEdit> split_clips(const Document& document, const std::vector<std::string>& clips, Time time) {
    if (clips.size() == 1) return split_clip(document, clips.front(), time);
    // The new IDs count from the document's size, so each split is built on the earlier ones.
    Document working(document);
    AnimationEdit total;
    for (const auto& clip : clips) {
        auto edit = split_clip(working, clip, time);
        if (!edit.refusal.empty()) return AnimationEdit{Change(), std::move(edit.refusal)};
        working.apply(edit.change);
        total.change.append(edit.change);
    }
    return total;
}

}

std::vector<std::string> add_timeline_operators(TimelineOperatorContext context,
        std::shared_ptr<const AnimationIndex> index, const Selection& selection,
        std::function<void(Time)> before_commit) {
    const Text text = [translate = context.translate](std::string_view english) {
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    auto& operators = context.operators;
    const auto category = text(message("Animation"));
    std::vector<std::string> added;
    const auto add = [&](ActionDefinition action, const char* description, std::vector<OperatorParameter> parameters,
            OperatorRegistry::Execute execute, OperatorRegistry::Poll poll, OperatorRegistry::MergeKey merge_key = {}) {
        auto id = action.id;
        operators.add(OperatorDefinition(std::move(action), description, std::move(parameters)), std::move(execute),
            std::move(poll), std::move(merge_key));
        added.push_back(std::move(id));
    };
    auto& object_selection = context.object_selection;
    auto* types = context.types;
    try {
        add({key_property_operator, text(message("Key Property")), category},
            "Keys a property of objects at a time in the current sequence, creating the sequence, track, clip and "
            "channel it lacks.",
            {parameter("object", "The scene object to key; when omitted, the operator keys the spatial objects of the "
                "selection.", ParameterType::String),
                parameter("property", "The property to key.", ParameterType::String, true),
                parameter("component", "The component to key, such as translation.x; when omitted, the operator keys "
                    "every component of the property.", ParameterType::String),
                parameter("time", "The sequence time of the key.", ParameterType::Time, true)},
            [&object_selection, types, index](const Document& document, const OperatorParams& params,
                    const ActionContext&) {
                auto edit = key_edit(document, *index, params, object_selection, types);
                return edit && edit->refusal.empty() ? std::move(edit->change) : Change();
            },
            [&object_selection, types, index, text](const Document& document, const OperatorParams& params,
                    const ActionContext&) {
                return status_of(key_edit(document, *index, params, object_selection, types), text);
            });
        const auto commit = [index, before_commit](std::string_view property) {
            return [index, property, before_commit](const Document& document, const OperatorParams& params,
                    const ActionContext&) {
                // The registry runs an execute only after its poll admitted the run.
                if (const auto* time = time_parameter(params); time && before_commit) before_commit(*time);
                auto edit = commit_edit(document, *index, params, property);
                return edit && edit->refusal.empty() ? std::move(edit->change) : Change();
            };
        };
        const auto poll = [index, text](std::string_view property) {
            return [index, property, text](const Document& document, const OperatorParams& params,
                    const ActionContext&) {
                return status_of(commit_edit(document, *index, params, property), text);
            };
        };
        add({animated_transform_operator, text(message("Set Transform at Time")), category},
            "Sets an object's transform as shown at a time, keying the animated components that change and storing "
            "the others.",
            {parameter("object", "The object to change.", ParameterType::String, true),
                parameter("transform", "The whole transform to show at the time, relative to the parent.",
                    ParameterType::Transform, true),
                parameter("time", "The sequence time the transform is shown at.", ParameterType::Time, true),
                parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                    ParameterType::Integer)},
            commit(object_transform_property), poll(object_transform_property), transform_merge_key);
        add({animated_color_operator, text(message("Set Color at Time")), category},
            "Sets an object's color as shown at a time, keying the animated channels that change and storing the "
            "others.",
            {parameter("object", "The object to change.", ParameterType::String, true),
                parameter("color", "The whole color to show at the time.", ParameterType::Color, true),
                parameter("time", "The sequence time the color is shown at.", ParameterType::Time, true)},
            commit(object_color_property), poll(object_color_property));
        add_edits([&](ActionDefinition action, const char* description, std::vector<OperatorParameter> parameters,
                Choose choose, Build build, bool gesture) {
            const std::string id = action.id;
            auto execute = [choose, build](const Document& document, const OperatorParams& params,
                    const ActionContext& run) {
                const auto chosen = choose(document, params, run);
                if (!chosen.none.empty()) return Change();
                auto edit = build(document, params, chosen.ids);
                return edit && edit->refusal.empty() ? std::move(edit->change) : Change();
            };
            auto poll = [choose, build, text, index, &selection, memo = std::make_shared<PollMemo>()](
                    const Document& document, const OperatorParams& params, const ActionContext& run) {
                if (memo->document != document.revision() || memo->selection != selection.revision() ||
                        memo->item != run.item || memo->sequence != index->sequence()) {
                    memo->entries.clear();
                    memo->document = document.revision();
                    memo->selection = selection.revision();
                    memo->item = run.item;
                    memo->sequence = index->sequence();
                }
                auto& entries = memo->entries;
                auto found = std::find_if(entries.begin(), entries.end(),
                    [&](const PollMemo::Entry& entry) { return entry.params == params; });
                if (found == entries.end()) {
                    // A throw leaves no entry rather than a half computed one.
                    auto refusal = refusal_of(choose, build, document, params, run);
                    if (entries.size() == PollMemo::max_entries) entries.erase(entries.begin());
                    entries.push_back({params, std::move(refusal)});
                    found = entries.end() - 1;
                }
                return found->refusal.empty() ? ActionStatus() : disabled(text(found->refusal));
            };
            OperatorRegistry::MergeKey merge_key;
            if (gesture)
                merge_key = [id](const OperatorParams& params, const ActionContext&) {
                    return gesture_key(id, params);
                };
            add(std::move(action), description, std::move(parameters), std::move(execute), std::move(poll),
                std::move(merge_key));
        }, text, selection, index);
    } catch (...) {
        for (const auto& id : added) operators.remove(id);
        throw;
    }
    return added;
}

namespace {

constexpr auto key_time_control = "timeline-key-time";
constexpr auto key_value_control = "timeline-key-value";
constexpr auto key_interpolation_control = "timeline-key-interpolation";
constexpr auto left_time_control = "timeline-key-left-time";
constexpr auto left_value_control = "timeline-key-left-value";
constexpr auto right_time_control = "timeline-key-right-time";
constexpr auto right_value_control = "timeline-key-right-value";

template <typename Value>
const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

// Where a key lies: its content time and value, its clip's start and offset, and the rate of its sequence, which counts
// 24 fps when its parts are not both positive. Nothing for a key without a valid time or value, or whose clip has no
// valid range.
struct KeyPlace {
    Time time, start, end, offset;
    double value = 0;
    PropertyFrameRate rate;
};

std::optional<KeyPlace> key_place(const Document& document, std::string_view key) {
    if (!document.contains(key) || document.type(key) != key_type) return std::nullopt;
    const auto channel = document.parent(key);
    const auto clip = channel.empty() ? std::string_view() : document.parent(channel);
    if (clip.empty() || document.type(clip) != clip_type) return std::nullopt;
    const auto* time = stored<Time>(document, key, time_property);
    const auto* value = stored<double>(document, key, value_property);
    const auto* start = stored<Time>(document, clip, start_property);
    const auto* duration = stored<Time>(document, clip, duration_property);
    const auto* offset = stored<Time>(document, clip, offset_property);
    if (!time || !value || !start || !duration || duration->flicks <= 0 || !within_time_limit(*time) ||
            !within_time_limit(*start) || !within_time_limit(*duration) || !within_time_limit(*start + *duration) ||
            (offset && !within_time_limit(*offset)))
        return std::nullopt;
    KeyPlace place{*time, *start, *start + *duration, offset ? *offset : Time{}, *value, {}};
    const auto track = document.parent(clip);
    const auto sequence = track.empty() ? std::string_view() : document.parent(track);
    if (!sequence.empty()) {
        const auto* numerator = stored<std::int64_t>(document, sequence, frame_rate_numerator_property);
        const auto* denominator = stored<std::int64_t>(document, sequence, frame_rate_denominator_property);
        if (numerator && denominator && *numerator > 0 && *denominator > 0) place.rate = {*numerator, *denominator};
    }
    return place;
}

std::string number_draft(double value) {
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

PropertyField key_field(const char* id, std::string label, PropertyKind kind, std::string draft,
        PropertyFrameRate rate = {}) {
    PropertyField field;
    field.id = id;
    field.label = std::move(label);
    field.kind = kind;
    field.draft = std::move(draft);
    field.frame_rate = rate;
    return field;
}

OperatorResult refused(std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    return result;
}

}

std::vector<PropertyField> key_fields(const Document& document, std::string_view key, const Translate* translate) {
    const auto place = key_place(document, key);
    if (!place) return {};
    const auto text = [translate](std::string_view english) { return translated(translate, english); };
    const auto* name = stored<std::string>(document, key, interpolation_property);
    const auto interpolation = name ? parse_interpolation(*name).value_or(Interpolation::Linear) :
        Interpolation::Linear;
    const char* chosen = interpolation == Interpolation::Constant ? "constant" :
        interpolation == Interpolation::Bezier ? "bezier" : "linear";
    std::vector<PropertyField> fields;
    fields.push_back(key_field(key_time_control, text(message("Time")), PropertyKind::Time,
        time_draft((place->start + place->time - place->offset).flicks, place->rate), place->rate));
    fields.push_back(key_field(key_value_control, text(message("Value")), PropertyKind::Real, number_draft(place->value)));
    auto choice = key_field(key_interpolation_control, text(message("Interpolation")), PropertyKind::Choice, chosen);
    choice.choices = {{"constant", text(message("Constant"))}, {"linear", text(message("Linear"))}, {"bezier", text(message("Bezier"))}};
    fields.push_back(std::move(choice));
    if (interpolation != Interpolation::Bezier) return fields;
    const auto handle_time = [&](const char* property) {
        const auto* time = stored<Time>(document, key, property);
        return time_draft(time ? time->flicks : 0, place->rate);
    };
    const auto handle_value = [&](const char* property) {
        const auto* value = stored<double>(document, key, property);
        return number_draft(value ? *value : 0);
    };
    fields.push_back(key_field(left_time_control, text(message("Left Handle Time")), PropertyKind::Time,
        handle_time(left_time_property), place->rate));
    fields.push_back(key_field(left_value_control, text(message("Left Handle Value")), PropertyKind::Real,
        handle_value(left_value_property)));
    fields.push_back(key_field(right_time_control, text(message("Right Handle Time")), PropertyKind::Time,
        handle_time(right_time_property), place->rate));
    fields.push_back(key_field(right_value_control, text(message("Right Handle Value")), PropertyKind::Real,
        handle_value(right_value_property)));
    return fields;
}

std::string key_caption(const Document& document, std::string_view key, const Translate* translate) {
    if (!document.contains(key) || document.type(key) != key_type) return {};
    const auto channel = document.parent(key);
    if (channel.empty() || document.type(channel) != channel_type) return {};
    const auto text = [translate](std::string_view english) { return translated(translate, english); };
    const auto* target = stored<Ref>(document, channel, target_property);
    const auto* property = stored<std::string>(document, channel, channel_property_property);
    const auto* component = stored<std::string>(document, channel, component_property);
    std::string object = target ? target->id : std::string();
    const auto* name =
            document.contains(object) ? stored<std::string>(document, object, object_name_property) : nullptr;
    if (name && !name->empty()) object = *name;
    std::string caption = object + " · " + timeline_property_label(property ? *property : std::string(), translate);
    const std::string_view part = component ? std::string_view(*component) : std::string_view();
    // The groups and axes of a transform as Properties labels them, and a color's channels.
    constexpr std::pair<const char*, const char*> groups[] = {{"translation.", message("Location")},
        {"rotation_degrees.", message("Rotation")}, {"scale.", message("Scale")}};
    constexpr std::pair<const char*, const char*> channels[] = {{"r", message("Red")}, {"g", message("Green")},
        {"b", message("Blue")}, {"a", message("Alpha")}};
    const auto axis = [](std::string_view name) {
        return name.size() == 1 && name[0] >= 'x' && name[0] <= 'z' ? std::string(1, char(name[0] - 'a' + 'A')) :
            std::string(name);
    };
    std::string label;
    for (const auto& [prefix, group] : groups)
        if (part.compare(0, std::char_traits<char>::length(prefix), prefix) == 0)
            label = text(group) + " " + axis(part.substr(std::char_traits<char>::length(prefix)));
    for (const auto& [name, channel_label] : channels)
        if (part == name) label = text(channel_label);
    if (label.empty() && !part.empty()) label = axis(part);
    return label.empty() ? caption : caption + " · " + label;
}

std::string timeline_property_label(std::string_view property, const Translate* translate) {
    struct PropertyLabel {
        const char* property;
        const char* label;
    };
    constexpr PropertyLabel property_labels[] = {{object_transform_property, message("Transform")},
        {object_color_property, message("Color")}};
    const auto text = [translate](std::string_view english) { return translated(translate, english); };
    for (const auto& known : property_labels)
        if (property == known.property) return text(known.label);
    std::string out(property);
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = static_cast<char>(out[0] - 'a' + 'A');
    return out;
}

OperatorResult commit_key_handle(OperatorRegistry& operators, const Document& document, std::string_view key,
        std::string_view property, const DocumentValue& value, const ActionContext& context) {
    if (!key_place(document, key)) return refused(std::string(localize("The key does not exist.")));
    const auto* interpolation = stored<std::string>(document, key, interpolation_property);
    if (!interpolation || *interpolation != "bezier" ||
            (property != left_time_property && property != right_time_property &&
                property != left_value_property && property != right_value_property))
        return refused(std::string(localize("The field does not exist.")));

    OperatorParams handles;
    handles.emplace("key", std::string(key));
    handles.emplace(property, value);
    for (const auto* name : {left_time_property, right_time_property}) {
        if (name == property) continue;
        const auto* time = stored<Time>(document, key, name);
        handles.emplace(name, time ? *time : Time{});
    }
    for (const auto* name : {left_value_property, right_value_property}) {
        if (name == property) continue;
        const auto* number = stored<double>(document, key, name);
        handles.emplace(name, number ? *number : 0.0);
    }
    return operators.run(set_key_handles_operator, handles, context);
}

OperatorResult commit_key_field(OperatorRegistry& operators, const Document& document, std::string_view key,
        std::string_view control, std::string_view draft, const Translate* translate) {
    const auto text = [translate](std::string_view english) { return translated(translate, english); };
    if (!document.contains(key) || document.type(key) != key_type) return refused(text(message("The key does not exist.")));
    const auto fields = key_fields(document, key);
    const auto field = std::find_if(fields.begin(), fields.end(),
        [&](const PropertyField& candidate) { return candidate.id == control; });
    if (field == fields.end()) return refused(text(message("The field does not exist.")));
    const auto validation = validate_property(*field, draft);
    // The panel's messages, such as "Enter a finite number", have no full stop; a refusal's reason is a sentence.
    if (!validation)
        return refused(translated(translate, message("{problem}."), {{"problem", validation.error}}));
    if (control == left_time_control || control == right_time_control)
        return commit_key_handle(operators, document, key,
            control == left_time_control ? left_time_property : right_time_property,
            Time{std::get<std::int64_t>(*validation.value)});
    if (control == left_value_control || control == right_value_control)
        return commit_key_handle(operators, document, key,
            control == left_value_control ? left_value_property : right_value_property,
            std::get<double>(*validation.value));
    const std::string id(key);
    if (control == key_time_control) {
        const auto place = *key_place(document, key);
        // The typed sequence time as the content time of the key's clip; a time beyond the limit stays beyond it, so
        // the operator refuses it with its own sentence. key.set_time moves a key anywhere its builder allows, but a
        // key outside its clip's window is not drawn, so the strip refuses that rather than move the key out of sight
        // or clamp the typed number into another one.
        const Time typed{std::get<std::int64_t>(*validation.value)};
        if (within_time_limit(typed) && (typed < place.start || !(typed < place.end)))
            return refused(text(message("The time must lie inside the key's clip.")));
        const auto content = within_time_limit(typed) ? typed - place.start + place.offset : Time{time_limit + 1};
        return operators.run(set_key_time_operator, {{"key", id}, {"time", content}});
    }
    if (control == key_value_control)
        return operators.run(set_key_value_operator, {{"key", id}, {"value", std::get<double>(*validation.value)}});
    return operators.run(set_key_interpolation_operator,
        {{"key", id}, {"interpolation", std::get<std::string>(*validation.value)}});
}

}
