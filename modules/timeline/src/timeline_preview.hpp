#pragma once

#include <rmlui_visual/timeline_scene.hpp>

namespace rmlui_visual {

// One clip with all its eligible keys, including those outside its stored window, for a trim's preview to filter.
TimelineScene timeline_trim_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
    const std::string& clip, const Translate* translate);

}
