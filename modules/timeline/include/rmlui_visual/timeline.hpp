#pragma once

#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

inline constexpr auto timeline_module_id = "timeline";
inline constexpr auto key_property_operator = "animation.key_property";
inline constexpr auto animated_transform_operator = "animation.set_transform";
inline constexpr auto animated_color_operator = "animation.set_color";

struct TimelineOptions {
    // Seconds on a monotonic clock. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
};

// The timeline: it owns the animation of the document's current sequence and the operators that edit animated values.
// On attach it:
// - registers the object types in ModuleContext::types: "sequence" shown, and "track", "clip", "channel" and "key"
//   hidden, all five non-spatial, labelled through ModuleContext::translate. It throws std::invalid_argument when one
//   is taken;
// - indexes the current sequence with an AnimationIndex and adds its provider, "animation", to
//   ModuleContext::evaluated, or to a view of its own when the host lends none, which only the module reads. The
//   provider names animation.set_transform as the commit operator of "transform", animation.set_color as that of
//   "color" and animation.key_property as its key operator. Asking for an operator's name has no side effect. The
//   host changes ModuleContext::evaluated only while the module is detached, and a lent view of another document
//   throws std::logic_error;
// - registers three operators in the category "Animation", without placements, each with a declared schema:
//   animation.key_property  "Key Property". Parameters "object", "property" (required), "component" and "time"
//                           (required). Keys the component, or every component, of the property at the time in the
//                           current sequence, creating the sequence, track, clip and channel it lacks, with the value
//                           the index shows there. Without "object" it keys the spatial members of the selection in
//                           the order they were chosen, in one change built against a copy of the document, so one
//                           sequence serves them all; it refuses with "Select an object to key." when there is none.
//                           Only scene objects are keyed: an "object" whose type ModuleContext::types registers
//                           non-spatial, such as a key or a clip, is refused with "Only scene objects can be keyed."
//   animation.set_transform "Set Transform at Time". Parameters "object", "transform" and "time" (all required) and
//                           "gesture", whose commits merge into one undo step.
//   animation.set_color     "Set Color at Time". Parameters "object", "color" and "time", all required.
//   The two commit operators record the whole shown value at the time through commit_value(): a component the index
//   animates and that differs from the shown number is keyed, any other that differs from the stored number is
//   stored, and an unchanged value adds no undo step. Each operator refuses with the reasons of key_property() or
//   commit_value() through ModuleContext::translate, so a key at time_limit or beyond is refused while a stored-only
//   commit at time_limit is accepted. A poll depends only on its own parameters and the document, so the runs of a
//   group can all be polled before the first one runs.
// A throwing attach registers nothing. Detach removes the types from the registry attach used, the provider from the
// view attach used, the operators and the document listener.
// The current sequence is the document's first root of type "sequence", chosen again when a change creates, removes or
// moves a root sequence or the current one, or replaces the document; other changes cost a look at what they touched.
// The rule follows the first root sequence only. Once a user can choose another sequence, a create or move of a root
// sequence must not choose again: only a replace, the current sequence's disappearance or the lack of one may.
class TimelineModule final : public Module {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    explicit TimelineModule(TimelineOptions options = {});
    ~TimelineModule() override;
    TimelineModule(const TimelineModule&) = delete;
    TimelineModule& operator=(const TimelineModule&) = delete;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
    // The current sequence; empty without one, and while the module is detached.
    const std::string& sequence() const;
    // The next refused or failed run of the timeline's own input, once, oldest first.
    std::optional<OperatorResult> take_refusal();
};

}
