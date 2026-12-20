#pragma once

#include "scene_geometry.hpp"
#include "viewport_math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace rmlui_visual::viewport_detail {

// Kept by the view, not the shared renderer. Picking uses the actual rendered strokes and faces.
struct HandleFrame {
    Vec3 pivot, eye, facing;
    std::array<Vec3, 3> axes;
    CameraAxes camera;
    double focal = 0, radius = 0;
    int width = 0, height = 0;

    std::optional<Vec3> plane(double x, double y, Vec3 normal) const;
};

struct HandleDrag;

struct ViewControls {
    ViewportTool object_tool = ViewportTool::Select;
    bool box_select = false, edit_origin = false;
    bool grid = false, axes = false;
    std::optional<Vec3> origin_preview;
    const ObjectTypes* types = nullptr;
    const HandleDrag* active_drag = nullptr;
    int highlight = 0;
    std::uint64_t selection_revision = 0, types_revision = 0;
    HandleFrame frame;
    std::vector<LineVertex> lines, faces;

    // A box temporarily masks either gizmo; dismissing it restores the same target and handles.
    bool orbit_origin() const { return edit_origin && !box_select; }
    ViewportTool tool() const {
        if (box_select) return ViewportTool::Select;
        return edit_origin ? ViewportTool::Translate : object_tool;
    }
    void clear();
    void build(const ViewportCamera& camera, int width, int height, const Matrix4& world);
    int hit(double x, double y, double tolerance) const;

private:
    struct Part {
        int handle;
        std::size_t line_end, face_end;
    };
    std::array<Part, 9> parts_{}; // At most three axes, three planes and three uniform scale grips.
    std::size_t count_ = 0;
};

// A frozen drag plane keeps the pointer delta relative to the initial pose even as edits redraw the handles.
struct HandleDrag {
    HandleFrame frame;
    int handle = 0;
    Vec3 normal, start, delta;

    bool begin(const ViewControls& controls, int part, double x, double y);
    Vec3 move(ViewportTool tool, double x, double y);
    void move_origin(ViewControls& controls, ViewportCamera& camera, double x, double y, bool finished);
};

void rotate_transform(Transform& pose, const Vec3& rotation);

} // namespace rmlui_visual::viewport_detail
