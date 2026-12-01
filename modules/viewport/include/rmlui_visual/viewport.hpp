#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

class DawnBackend;
class GpuDevice;
class TestSceneRenderer;

// Orbit camera state for one view. Camera state is view state: never in the Document, never undoable.
struct ViewportCamera {
    Vec3 target;
    double yaw_degrees = 30, pitch_degrees = 25, distance = 8, fov_y_degrees = 50;
    void orbit(double yaw_delta, double pitch_delta);  // degrees; pitch is clamped to [-89, 89]
    void pan(double right, double up);                 // world units along the view plane
    void zoom(double steps);                           // distance *= 0.9^steps, clamped to [0.5, 500]
    Vec3 eye() const;                                  // target + distance * (cos p sin y, sin p, cos p cos y)
    // Column-major view-projection: right-handed, Y up, WebGPU depth [0, 1], near 0.1, far 1000.
    std::array<float, 16> view_projection(double aspect) const;
};

// A 3D backend for ViewportView, drawing on the device it was created with. The target is RGBA8Unorm with
// RenderAttachment, TextureBinding and CopySrc usage, and stays valid for the call.
class ViewportRenderer {
public:
    virtual ~ViewportRenderer() = default;
    virtual void render(WGPUTexture target, const ViewportCamera& camera, int width, int height) = 0;
};

// A panel body that shows a ViewportRenderer's output through the DawnBackend, without copying.
// Mount it once under a positioned element of the host's content document, and place it every frame:
// place() sizes the texture in framebuffer pixels and renders the scene.
// Input:
//   dragging orbits (0.4 degrees per pixel);
//   Shift+drag pans;
//   the wheel zooms;
//   arrow keys orbit by 15 degrees;
//   + and - zoom by one step;
//   Ctrl+drag reports an object drag.
// Drags move the scene with the pointer, and arrow keys move the camera. The keys need keyboard focus, which the
// view takes when it is clicked.
class ViewportView {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    // The world-space offset since the drag began, the drag's gesture serial, and whether it ended.
    using ObjectDrag = std::function<void(const Vec3& offset, std::int64_t gesture, bool finished)>;

    // The device, the backend and the renderer outlive the view.
    ViewportView(GpuDevice& gpu, DawnBackend& backend, ViewportRenderer& renderer);
    ~ViewportView();
    ViewportView(const ViewportView&) = delete;
    ViewportView& operator=(const ViewportView&) = delete;

    // Throws std::invalid_argument for an empty ID or a parent outside a document.
    void mount(Rml::Element& parent, std::string id);
    void place(Rect bounds, float framebuffer_scale);  // logical bounds, as in RmlPanes::place
    void hide();
    void on_object_drag(ObjectDrag drag);
    ViewportCamera& camera();
    Rml::Element* element() const;
    // The texture the last place() rendered, or null before the first one.
    WGPUTexture texture() const;
    int texture_width() const;
    int texture_height() const;
};

// The TestSceneRenderer's default clear color, (31, 31, 31), as opaque straight-alpha RGBA with channels from 0 to 1.
inline constexpr std::array<double, 4> test_scene_clear_color{31.0 / 255, 31.0 / 255, 31.0 / 255, 1};

// Shows the document in a ViewportView drawn by a TestSceneRenderer. Ctrl+drag moves every selected object
// through object.set_transform, one undo step per drag, so that each follows the pointer in world space: the offset
// goes into the parent's space first. A selected object whose ancestor is selected moves with that ancestor, and an
// object whose parent's matrix is singular stays put. It needs ModuleContext::gpu, ::renderer and ::content;
// without them it contributes nothing. The host places view() in its editor area.
class ViewportModule final : public Module {
    // An object a drag moves: its transform when the drag began, and the inverse of its parent's world linear part,
    // row-major, which turns a world offset into one relative to the parent.
    struct DragStart {
        std::string object;
        Transform transform;
        std::array<double, 9> to_parent{};
    };

    ModuleContext* context_ = nullptr;
    std::unique_ptr<TestSceneRenderer> renderer_;
    std::unique_ptr<ViewportView> view_;
    // The view's gesture in progress, and the objects it moves. Each gesture gets a serial that stays unique while
    // the module lives, so a drag never merges with an older one.
    std::int64_t view_gesture_ = 0, gesture_ = 0, next_gesture_ = 1;
    std::vector<DragStart> starts_;
    std::array<double, 4> clear_color_ = test_scene_clear_color;

    void drag_object(const Vec3& offset, std::int64_t gesture, bool finished);

public:
    ViewportModule();
    ~ViewportModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    ViewportView* view();
    // The renderer's clear color, kept across detach and attach. A host passes its editor.background so the view
    // matches the editor area.
    void set_clear_color(const std::array<double, 4>& color);
};

}
