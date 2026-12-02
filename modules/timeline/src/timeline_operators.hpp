#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/module.hpp>

#include <memory>
#include <string>
#include <vector>

namespace rmlui_visual {

// Registers animation.key_property, animation.set_transform and animation.set_color, reading the index of the current
// sequence, and the timeline's edit operators, which act on the timeline selection, on the context's operators, and
// returns their IDs. A throw removes the ones it added.
std::vector<std::string> add_timeline_operators(ModuleContext& context, std::shared_ptr<const AnimationIndex> index,
        const Selection& selection);

}
