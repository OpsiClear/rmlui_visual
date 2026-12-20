#include "viewport_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rmlui_visual::viewport_detail {
namespace {

using Color = std::array<float, 4>;
constexpr Color rgb[] = {{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}};
constexpr Color white{1, 1, 1, .25f};
constexpr float gray = 120.f / 255;
constexpr int xyz = 7, view_ring = 8, trackball = 16, uniform_x = 32;
constexpr double half_turn = std::numbers::pi;

Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 unit(Vec3 a) {
    const double size = length(a);
    return size > 1e-12 ? a * (1 / size) : Vec3{};
}

LineVertex vertex(Vec3 p, const Color& c) {
    return {{float(p.x), float(p.y), float(p.z)}, {c[0], c[1], c[2], c[3]}};
}

Vec3 project(const HandleFrame& frame, const LineVertex& vertex) {
    const auto& p = vertex.position;
    const Vec3 offset = Vec3{p[0], p[1], p[2]} - frame.eye;
    const double depth = -dot(offset, frame.camera.back);
    if (depth < viewport_near_plane || depth > viewport_far_plane) return {};
    return {frame.width * .5 + frame.focal * dot(offset, frame.camera.right) / depth,
        frame.height * .5 - frame.focal * dot(offset, frame.camera.up) / depth, 1};
}

double distance_sq(Vec3 p, Vec3 a, Vec3 b) {
    const auto span = b - a;
    const double t = std::clamp(dot(p - a, span) / std::max(1e-12, dot(span, span)), 0., 1.);
    const auto d = p - (a + span * t);
    return dot(d, d);
}

} // namespace

std::optional<Vec3> HandleFrame::plane(double x, double y, Vec3 normal) const {
    const auto direction = camera.right * ((x - width * .5) / focal) + camera.up * ((height * .5 - y) / focal) -
        camera.back;
    const double denominator = dot(normal, direction);
    if (std::abs(denominator) < 1e-8) return {};
    const auto to_pivot = pivot - eye;
    const double depth = dot(normal, to_pivot) / denominator;
    if (depth < viewport_near_plane || depth > viewport_far_plane) return {};
    return direction * depth - to_pivot;
}

void ViewControls::clear() {
    lines.clear();
    faces.clear();
    count_ = 0;
}

void ViewControls::build(const ViewportCamera& camera, int width, int height, const Matrix4& world) {
    auto& f = frame;
    f.pivot = orbit_origin() ? origin_preview.value_or(camera.target) : Vec3{world[12], world[13], world[14]};
    f.eye = camera.eye();
    f.camera = camera_axes(camera);
    const auto to_eye = f.eye - f.pivot;
    const double depth = dot(to_eye, f.camera.back);
    if (!(depth >= viewport_near_plane && depth <= viewport_far_plane)) return;
    f.facing = unit(to_eye);
    f.width = width;
    f.height = height;
    const double tangent = std::tan(camera.fov_y_degrees * half_turn / 360);
    f.focal = height / (2 * tangent);
    // Same angular size, facing rules and dimensions as the browser's TransformControls.
    f.radius = length(to_eye) * std::min(1.9 * tangent, 7.) / 7;
    if (orbit_origin()) f.radius *= 1.5;
    const bool scale = tool() == ViewportTool::Scale;
    for (int i = 0; i < 3; ++i) {
        const auto* col = (scale ? world : identity_matrix).data() + i * 4;
        f.axes[i] = {col[0], col[1], col[2]};
    }
    const int highlighted_axes = highlight >= uniform_x || highlight == trackball ? xyz : highlight;
    const auto color = [&](int id, Color c) {
        if (highlight) {
            // TransformControls mixes with white in linear light, before display encoding.
            const auto tint = [](double linear) { return float(1.055 * std::pow((linear + 1) * .5, 1 / 2.4) - .055); };
            static const float light = tint(0), light_gray = tint(std::pow((gray + .055) / 1.055, 2.4));
            for (int k = 0; k < 3; ++k) {
                if (c[k] == 0) c[k] = light;
                else if (c[k] == gray) c[k] = light_gray;
            }
            const bool axis = (id == 1 || id == 2 || id == 4) && (id & highlighted_axes);
            const bool active = id == highlight || axis || (id == view_ring && highlight == trackball);
            c[3] = active ? 1.f : c[3] * .25f;
        }
        return c;
    };
    const auto finish = [&](int id) { parts_[count_++] = {id, lines.size(), faces.size()}; };
    const auto point = [&](Vec3 p, Color c) { return vertex(f.pivot + p * f.radius, c); };
    const auto line = [&](Vec3 a, Vec3 b, Color c) {
        lines.push_back(point(a, c));
        lines.push_back(point(b, c));
    };
    const auto triangle = [&](Vec3 a, Vec3 b, Vec3 c, Color fill) {
        faces.push_back(point(a, fill));
        faces.push_back(point(b, fill));
        faces.push_back(point(c, fill));
    };
    const auto quad = [&](Vec3 p, Vec3 a, Vec3 b, Color fill) {
        triangle(p, p + a, p + b, fill);
        triangle(p + a, p + a + b, p + b, fill);
    };
    // Transparent, double-sided solids blend both the entry and exit faces.
    const auto box = [&](Vec3 center, Vec3 x, Vec3 y, Vec3 z, Color fill) {
        const auto p = center - (x + y + z) * .5;
        quad(p, x, y, fill);
        quad(p + z, x, y, fill);
        quad(p, y, z, fill);
        quad(p + x, y, z, fill);
        quad(p, z, x, fill);
        quad(p + y, z, x, fill);
    };
    const auto octahedron = [&](Vec3 center, Vec3 x, Vec3 y, Vec3 z, Color fill) {
        for (double i : {-1., 1.})
            for (double j : {-1., 1.})
                for (double k : {-1., 1.})
                    triangle(center + x * i, center + y * j, center + z * k, fill);
    };
    // Helpers follow the frozen drag origin, but stay outside the pickable part ranges.
    const auto helpers = [&] {
        if (!highlight) return;
        constexpr Color faint{1, 1, 1, .33f};
        const auto start = active_drag ? active_drag->frame.pivot : f.pivot;
        const auto guide = [&](Vec3 axis) {
            const auto span = axis * (1000 * f.radius);
            lines.push_back(vertex(start - span, faint));
            lines.push_back(vertex(start + span, faint));
        };
        if (tool() == ViewportTool::Rotate) {
            if (highlight == trackball && active_drag) guide(unit(active_drag->delta));
            for (int i = 0; i < 3; ++i)
                if (highlight == (1 << i) && std::abs(dot(f.axes[i], f.facing)) <= .9) guide(f.axes[i]);
            return;
        }
        if (!scale && active_drag) {
            const auto offset = (start - f.pivot) * (1 / f.radius);
            for (auto p : {offset, Vec3{}})
                octahedron(p, {.01, 0, 0}, {0, .01, 0}, {0, 0, .01}, faint);
            line(offset, {}, faint);
        }
        for (int i = 0; i < 3; ++i) if (highlighted_axes & (1 << i)) guide(f.axes[i]);
    };
    if (tool() == ViewportTool::Rotate) {
        const auto ring = [&](Vec3 a, Vec3 b, int steps, Color c) {
            auto last = a;
            for (int n = 1; n <= steps; ++n) {
                const double angle = half_turn * n / 32;
                const auto next = a * std::cos(angle) + b * std::sin(angle);
                line(last, next, c);
                last = next;
            }
        };
        auto right = unit(cross(f.axes[1], f.facing));
        if (right == Vec3{}) right = f.axes[0];
        const auto up = cross(f.facing, right);
        ring(up, right, 64, color(trackball, {gray, gray, gray, 1}));
        finish(trackball);
        const auto yellow = color(view_ring, {1, 1, 0, .25f});
        ring(up * 1.25, right * 1.25, 64, yellow);
        for (auto axis : {right, up, right * -1, up * -1}) {
            const auto side = cross(axis, f.facing) * .03;
            triangle(axis * 1.095, axis * 1.245 - side, axis * 1.245 + side, yellow);
        }
        finish(view_ring);
        for (int i = 0; i < 3; ++i) {
            const auto axis = f.axes[i];
            auto front = unit(f.facing - axis * dot(f.facing, axis));
            if (front == Vec3{}) front = f.axes[i == 2 ? 0 : 2];
            const auto side = cross(front, axis);
            const auto c = color(1 << i, rgb[i]);
            ring(i == 0 ? side : side * -1, front, 32, c);
            octahedron(front * .99, axis * .04, side * .12, front * .04, c);
            finish(1 << i);
        }
        helpers();
        return;
    }
    if (!scale) {
        octahedron({}, {.1, 0, 0}, {0, .1, 0}, {0, 0, .1}, color(xyz, white));
        finish(xyz);
    }
    std::array<Vec3, 3> dirs = f.axes;
    for (auto& axis : dirs) if (dot(axis, f.facing) < 0) axis = axis * -1;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(dot(dirs[i], f.facing)) < .2) continue;
        const auto a = dirs[(i + 1) % 3], b = dirs[(i + 2) % 3];
        const int plane = xyz ^ (1 << i);
        const auto c = color(plane, {1 - rgb[i][0], 1 - rgb[i][1], 1 - rgb[i][2], .25f});
        if (scale) box((a + b) * .85, a * .25, b * .25, dirs[i] * .025, c);
        else quad((a + b) * .0025, a * .295, b * .295, c);
        const auto border = color(plane, {1 - rgb[i][0], 1 - rgb[i][1], 1 - rgb[i][2], 1});
        const double edge = scale ? .98 : .3, inset = scale ? .855 : .18;
        const auto u = a * inset + b * edge, v = b * inset + a * edge;
        line(u, u + a * .125, border);
        line(v, v + b * .125, border);
        finish(plane);
    }
    for (int i = 0; i < 3; ++i) {
        const auto axis = dirs[i], a = dirs[(i + 1) % 3], b = dirs[(i + 2) % 3];
        if (std::abs(dot(axis, f.facing)) > .99) continue;
        const auto c = color(1 << i, rgb[i]);
        line({}, axis * (scale ? .8 : 1.), c);
        if (scale) {
            const auto x = axis * .125, y = a * .125, z = b * .125;
            box(axis * .8, x, y, z, c);
            finish(1 << i);
            const int grip = uniform_x << i;
            box(axis * 1.1, x, y, z, color(grip, white));
            finish(grip);
        } else {
            // Flip the grip location toward the eye, not the direction of positive motion.
            const auto base = axis - f.axes[i] * .1, tip = axis + f.axes[i] * .1;
            auto last = base + a * .05;
            for (int n = 1; n <= 12; ++n) {
                const double angle = half_turn * n / 6;
                const auto next = base + (a * std::cos(angle) + b * std::sin(angle)) * .05;
                triangle(last, next, tip, c);
                triangle(last, next, base, c);
                last = next;
            }
            finish(1 << i);
        }
    }
    helpers();
}

int ViewControls::hit(double x, double y, double tolerance) const {
    const Vec3 p{x, y, 1};
    int picked = 0;
    double best = tolerance * tolerance;
    std::size_t line = 0, face = 0;
    for (std::size_t i = 0; i < count_; ++i) {
        const auto& part = parts_[i];
        const auto offer = [&](double distance) {
            // The translation centre is drawn below the planes but owns their shared origin.
            if (distance < best || (distance == best && picked != xyz)) {
                best = distance;
                picked = part.handle;
            }
        };
        for (; line < part.line_end; line += 2) {
            const auto a = project(frame, lines[line]), b = project(frame, lines[line + 1]);
            if (a.z && b.z) offer(distance_sq(p, a, b));
        }
        for (; face < part.face_end; face += 3) {
            const auto a = project(frame, faces[face]), b = project(frame, faces[face + 1]);
            const auto c = project(frame, faces[face + 2]);
            if (!a.z || !b.z || !c.z) continue;
            const double u = cross(b - a, p - a).z, v = cross(c - b, p - b).z, w = cross(a - c, p - c).z;
            if (std::min({u, v, w}) >= 0 || std::max({u, v, w}) <= 0) {
                if (u || v || w) offer(0);
            } else {
                offer(std::min({distance_sq(p, a, b), distance_sq(p, b, c), distance_sq(p, c, a)}));
            }
        }
    }
    if (!picked && count_ && tool() == ViewportTool::Rotate) {
        const auto offset = frame.plane(x, y, frame.facing);
        if (offset && length(*offset) <= .7 * frame.radius) return trackball;
    }
    return picked;
}

bool HandleDrag::begin(const ViewControls& controls, int part, double x, double y) {
    frame = controls.frame;
    delta = {};
    handle = part >= uniform_x ? xyz : part;
    normal = frame.camera.back;
    if (controls.tool() != ViewportTool::Rotate) {
        for (int i = 0; i < 3; ++i) {
            const auto axis = frame.axes[i];
            if (handle == (1 << i)) normal = unit(frame.facing - axis * dot(frame.facing, axis));
            if (handle == (xyz ^ (1 << i))) normal = axis;
        }
    }
    const auto point = frame.plane(x, y, normal);
    if (!point) return false;
    start = *point;
    return true;
}

Vec3 HandleDrag::move(ViewportTool tool, double x, double y) {
    const auto point = frame.plane(x, y, normal);
    if (!point) return delta;
    const auto end = *point;
    const auto offset = end - start;
    if (tool == ViewportTool::Rotate) {
        auto axis = frame.facing;
        for (int i = 0; i < 3; ++i) if (handle == (1 << i)) axis = frame.axes[i];
        if (handle == trackball) axis = unit(cross(frame.facing, offset));
        const auto tangent = cross(axis, frame.facing);
        const double angle = length(tangent) < .1 ? std::atan2(dot(axis, cross(start, end)), dot(start, end)) :
            dot(offset, unit(tangent)) * 20 / length(frame.pivot - frame.eye);
        delta = axis * angle;
    } else if (tool == ViewportTool::Scale && handle == xyz) {
        if (length(start) < 1e-10) return delta;
        const double growth = std::copysign(length(end) / length(start), dot(start, end)) - 1;
        delta = {growth, growth, growth};
    } else {
        delta = {};
        for (int i = 0; i < 3; ++i) {
            if (!(handle & (1 << i))) continue;
            const auto axis = frame.axes[i];
            const double d = dot(offset, axis);
            if (tool == ViewportTool::Translate) delta = delta + axis * d;
            else if (std::abs(dot(start, axis)) > 1e-10) {
                const double growth = d / dot(start, axis);
                if (i == 0) delta.x = growth;
                if (i == 1) delta.y = growth;
                if (i == 2) delta.z = growth;
            }
        }
    }
    return delta;
}

void HandleDrag::move_origin(ViewControls& controls, ViewportCamera& camera, double x, double y, bool finished) {
    const auto target = frame.pivot + move(ViewportTool::Translate, x, y);
    // Move just the gizmo and grid until release. Keeping the projection fixed also makes cancellation lossless.
    if (!finished) {
        controls.origin_preview = target;
        return;
    }
    controls.origin_preview.reset();
    if (target == camera.target) return;
    const auto back = frame.eye - target;
    const double distance = length(back);
    if (distance < viewport_near_plane) return;
    const double horizontal = std::hypot(back.x, back.z);
    const double degrees = 180 / half_turn;
    const double yaw = horizontal > 0 ? std::atan2(back.x, back.z) * degrees : camera.yaw_degrees;
    camera.orbit(std::remainder(yaw - camera.yaw_degrees, 360.),
        std::atan2(back.y, horizontal) * degrees - camera.pitch_degrees);
    camera.zoom_by(camera.distance / distance);
    // At the pitch and zoom limits keep the eye fixed rather than moving it to reach an impossible target.
    camera.target = frame.eye - camera_axes(camera).back * camera.distance;
}

void rotate_transform(Transform& pose, const Vec3& rotation) {
    const double angle = length(rotation);
    if (angle == 0) return;
    const auto axis = rotation * (1 / angle);
    const double c = std::cos(angle), s = std::sin(angle);
    const auto initial = transform_matrix({{}, pose.rotation_degrees});
    const auto column = [&](int i) {
        const Vec3 v{initial[i], initial[i + 1], initial[i + 2]};
        return v * c + cross(axis, v) * s + axis * ((1 - c) * dot(axis, v));
    };
    const auto x = column(0), y = column(4), z = column(8);
    // Undo Rz Ry Rx. At the pole only the difference between the outer rotations is determined.
    const double cy = std::hypot(x.x, x.y), degrees = 180 / half_turn;
    auto& e = pose.rotation_degrees;
    const double pitch = std::atan2(-x.z, cy) * degrees;
    const double roll = cy > 1e-9 ? std::atan2(y.z, z.z) * degrees : e.x;
    const double yaw = cy > 1e-9 ? std::atan2(x.y, x.x) * degrees :
        std::atan2(-y.x, y.y) * degrees + (pitch > 0 ? roll : -roll);
    const auto near = [](double a, double base) { return base + std::remainder(a - base, 360.); };
    const Vec3 primary{near(roll, e.x), near(pitch, e.y), near(yaw, e.z)};
    const Vec3 alternate{near(roll + 180, e.x), near(180 - pitch, e.y), near(yaw + 180, e.z)};
    e = length(primary - e) <= length(alternate - e) ? primary : alternate;
}

} // namespace rmlui_visual::viewport_detail
