#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/translate.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmlui_visual {

struct TimelineOperatorContext {
    const Document& document;
    OperatorRegistry& operators;
    Selection& object_selection;
    ObjectTypes* types = nullptr;
    const Translate* translate = nullptr;
};

// Registers animation.key_property, animation.set_transform and animation.set_color, reading the index of the current
// sequence, and the timeline's edit operators, which act on the timeline selection, on the context's operators, and
// returns their IDs. The run of a commit operator, never its poll, calls before_commit with its time before it builds
// the change. A throw removes the ones it added.
std::vector<std::string> add_timeline_operators(TimelineOperatorContext context,
    std::shared_ptr<const AnimationIndex> index, const Selection& selection, std::function<void(Time)> before_commit);

} // namespace rmlui_visual
