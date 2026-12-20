#pragma once

#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_renderer.hpp>
#include <rmlui_visual/viewport.hpp>

#include <array>
#include <optional>

namespace rmlui_visual {

// The depths in front of the eye that ViewportCamera::view_projection() keeps.
inline constexpr double viewport_near_plane = 0.1, viewport_far_plane = 1000;
// Below this determinant a matrix's upper 3x3 counts as singular: picking, dragging and normals treat it alike.
inline constexpr double singular_determinant = 1e-12;

// The camera's axes in world space: right, up, and back from the target towards the eye. They come straight from
// the angles, so they stay orthonormal at every pitch.
struct CameraAxes {
    Vec3 right, up, back;
};

CameraAxes camera_axes(const ViewportCamera& camera);
// The inverse of the column-major matrix's upper 3x3, row-major, or nothing when it is singular.
std::optional<std::array<double, 9>> inverse_linear(const Matrix4& matrix);

namespace viewport_detail {
using Matrix3 = std::array<std::array<double, 3>, 3>;
Matrix3 world_rotation(const EvaluatedView& view, std::string_view object, const StreamOverrides* streams,
    bool axial = false);
}

}
