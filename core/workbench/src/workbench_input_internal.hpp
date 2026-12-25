#pragma once

#include "workbench_impl.hpp"

#include <string>

namespace rmlui_visual::workbench_input {

std::string control_help(const Options &options, Rml::Element &button,
                         const std::string &caption);
Rect drop_edge(Rect box, bool horizontal, bool after, float scale);

} // namespace rmlui_visual::workbench_input
