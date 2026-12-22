#pragma once

#include <rmlui_visual/action_stories.hpp>

#include <string_view>

namespace rmlui_visual {

// Reads the "interactions" and "stories" of a story document. Throws std::invalid_argument that lists every problem,
// one per line. Pass the result to action_story_problems() to check it against a host's commands.
ActionStoryCatalog parse_action_stories(std::string_view json);

}
