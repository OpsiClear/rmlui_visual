#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/module.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rmlui_visual {

// Registers animation.key_property, animation.set_transform and animation.set_color, reading the index of the current
// sequence, and the timeline's edit operators, which act on the timeline selection, on the context's operators, and
// returns their IDs. The run of a commit operator, never its poll, calls before_commit with its time before it builds
// the change. A throw removes the ones it added.
std::vector<std::string> add_timeline_operators(ModuleContext& context, std::shared_ptr<const AnimationIndex> index,
        const Selection& selection, std::function<void(Time)> before_commit);

}
