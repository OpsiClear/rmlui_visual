#include <rmlui_visual/viewport.hpp>

#include "viewport_math.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace rmlui_visual {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double max_pitch = 89;
constexpr double zoom_factor = 0.9;
constexpr double min_distance = 0.5, max_distance = 500;

double radians(double degrees) { return degrees * pi / 180; }

double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}

CameraAxes camera_axes(const ViewportCamera& camera) {
    const double yaw = radians(camera.yaw_degrees), pitch = radians(camera.pitch_degrees);
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    return {{cy, 0, -sy}, {-sy * sp, cp, -cy * sp}, {cp * sy, sp, cp * cy}};
}

std::optional<std::array<double, 9>> inverse_linear(const Matrix4& matrix) {
    const auto at = [&](int row, int column) { return matrix[column * 4 + row]; };
    std::array<double, 9> inverse{};
    // The adjugate is the transposed cofactor matrix.
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int r0 = (column + 1) % 3, r1 = (column + 2) % 3, c0 = (row + 1) % 3, c1 = (row + 2) % 3;
            inverse[row * 3 + column] = at(r0, c0) * at(r1, c1) - at(r0, c1) * at(r1, c0);
        }
    }
    const double determinant = at(0, 0) * inverse[0] + at(0, 1) * inverse[3] + at(0, 2) * inverse[6];
    if (!(std::abs(determinant) >= singular_determinant)) return {};
    for (auto& value : inverse) value /= determinant;
    return inverse;
}

bool ViewportCamera::operator==(const ViewportCamera& other) const {
    return target == other.target && yaw_degrees == other.yaw_degrees && pitch_degrees == other.pitch_degrees &&
        distance == other.distance && fov_y_degrees == other.fov_y_degrees;
}

bool ViewportCamera::operator!=(const ViewportCamera& other) const { return !(*this == other); }

void ViewportCamera::orbit(double yaw_delta, double pitch_delta) {
    yaw_degrees += yaw_delta;
    pitch_degrees = std::clamp(pitch_degrees + pitch_delta, -max_pitch, max_pitch);
}

void ViewportCamera::pan(double right, double up) {
    const auto axis = camera_axes(*this);
    target = {target.x + right * axis.right.x + up * axis.up.x, target.y + right * axis.right.y + up * axis.up.y,
        target.z + right * axis.right.z + up * axis.up.z};
}

void ViewportCamera::pan_pixels(double x, double y, double height) {
    if (!(height > 0) || !std::isfinite(height)) throw std::invalid_argument("Invalid viewport height");
    const double scale = 2 * distance * std::tan(radians(fov_y_degrees) / 2) / height;
    pan(-x * scale, y * scale);
}

void ViewportCamera::zoom(double steps) {
    distance = std::clamp(distance * std::pow(zoom_factor, steps), min_distance, max_distance);
}

void ViewportCamera::zoom_by(double factor) {
    if (!(factor > 0) || !std::isfinite(factor)) throw std::invalid_argument("Invalid viewport magnification");
    distance = std::clamp(distance / factor, min_distance, max_distance);
}

Vec3 ViewportCamera::eye() const {
    const auto back = camera_axes(*this).back;
    return {target.x + distance * back.x, target.y + distance * back.y, target.z + distance * back.z};
}

std::array<float, 16> ViewportCamera::view_projection(double aspect) const {
    const auto [right, up, back] = camera_axes(*this);
    const auto from = eye();
    // The view matrix's rows: the camera's axes, with the eye moved to the origin. The camera looks along -back.
    const double view[3][4] = {
        {right.x, right.y, right.z, -dot(right, from)},
        {up.x, up.y, up.z, -dot(up, from)},
        {back.x, back.y, back.z, -dot(back, from)},
    };
    const double focal = 1 / std::tan(radians(fov_y_degrees) / 2);
    // Depth runs from 0 at z = -near to 1 at z = -far, and w is -z.
    const double depth_scale = viewport_far_plane / (viewport_near_plane - viewport_far_plane);
    const double depth_offset = viewport_near_plane * depth_scale;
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
