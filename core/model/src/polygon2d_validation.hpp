#pragma once

#include <rmlui_visual/polygon2d.hpp>

namespace rmlui_visual::detail {

// Cleans and orients a working copy, rejecting self-intersections and invalid holes.
bool prepare_polygon2d(Polygon2D& polygon);

} // namespace rmlui_visual::detail
