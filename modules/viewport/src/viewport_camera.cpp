#include <rmlui_visual/viewport.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double max_pitch = 89;
constexpr double zoom_factor = 0.9;
constexpr double min_distance = 0.5, max_distance = 500;
constexpr double near_plane = 0.1, far_plane = 1000;

double radians(double degrees) { return degrees * pi / 180; }

double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// The camera's axes in world space: right, up, and back from the target towards the eye. They come straight from
// the angles, so they stay orthonormal at every pitch.
struct Axes {
    Vec3 right, up, back;
};

Axes axes(const ViewportCamera& camera) {
    const double yaw = radians(camera.yaw_degrees), pitch = radians(camera.pitch_degrees);
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    return {{cy, 0, -sy}, {-sy * sp, cp, -cy * sp}, {cp * sy, sp, cp * cy}};
}

}

void ViewportCamera::orbit(double yaw_delta, double pitch_delta) {
    yaw_degrees += yaw_delta;
    pitch_degrees = std::clamp(pitch_degrees + pitch_delta, -max_pitch, max_pitch);
}

void ViewportCamera::pan(double right, double up) {
    const auto axis = axes(*this);
    target = {target.x + right * axis.right.x + up * axis.up.x, target.y + right * axis.right.y + up * axis.up.y,
        target.z + right * axis.right.z + up * axis.up.z};
}

void ViewportCamera::zoom(double steps) {
    distance = std::clamp(distance * std::pow(zoom_factor, steps), min_distance, max_distance);
}

Vec3 ViewportCamera::eye() const {
    const auto back = axes(*this).back;
    return {target.x + distance * back.x, target.y + distance * back.y, target.z + distance * back.z};
}

std::array<float, 16> ViewportCamera::view_projection(double aspect) const {
    const auto [right, up, back] = axes(*this);
    const auto from = eye();
    // The view matrix's rows: the camera's axes, with the eye moved to the origin. The camera looks along -back.
    const double view[3][4] = {
        {right.x, right.y, right.z, -dot(right, from)},
        {up.x, up.y, up.z, -dot(up, from)},
        {back.x, back.y, back.z, -dot(back, from)},
    };
    const double focal = 1 / std::tan(radians(fov_y_degrees) / 2);
    // Depth runs from 0 at z = -near to 1 at z = -far, and w is -z.
    const double depth_scale = far_plane / (near_plane - far_plane), depth_offset = near_plane * depth_scale;
    std::array<float, 16> result{};
    for (int column = 0; column < 4; ++column) {
        auto* out = &result[column * 4];
        out[0] = static_cast<float>(focal / aspect * view[0][column]);
        out[1] = static_cast<float>(focal * view[1][column]);
        out[2] = static_cast<float>(depth_scale * view[2][column] + (column == 3 ? depth_offset : 0));
        out[3] = static_cast<float>(-view[2][column]);
    }
    return result;
}

}
