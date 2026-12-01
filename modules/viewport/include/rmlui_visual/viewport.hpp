#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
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
    bool operator==(const ViewportCamera& other) const;
    bool operator!=(const ViewportCamera& other) const;
};

// A 3D backend for ViewportView, drawing on the device it was created with. The target is RGBA8Unorm with
// RenderAttachment, TextureBinding and CopySrc usage, and stays valid for the call.
class ViewportRenderer {
public:
    virtual ~ViewportRenderer() = default;
    virtual void render(WGPUTexture target, const ViewportCamera& camera, int width, int height) = 0;
    // The object under a framebuffer pixel of a width x height target, or nothing. x and y count pixels from the
    // target's top-left corner. CPU-side; never reads back.
    virtual std::optional<std::string> pick(const ViewportCamera& camera, int width, int height, float x, float y)
        const { return {}; }
    // The objects whose world-space origin projects inside rect, in framebuffer pixels of a width x height target.
    virtual std::vector<std::string> pick_rect(const ViewportCamera& camera, int width, int height, const Rect& rect)
        const { return {}; }
};

// A selection gesture in framebuffer pixels relative to the view's texture.
struct ViewportPointer {
    enum class Kind { Click, Box };
    Kind kind = Kind::Click;
    // Click: the pixel pressed.
    float x = 0, y = 0;
    // Box: the pixels from the press to the release, both included.
    Rect box;
    // The modifiers held at the press for a Click, and at the drag's start for a Box. ViewportModule records Ctrl on
    // a Box but treats it as a plain box, which replaces the selection.
    bool ctrl = false, shift = false;
};

// A panel body that shows a ViewportRenderer's output through the DawnBackend, without copying.
// Mount it once under a positioned element of the host's content document, and place it every frame:
// place() sizes the texture in framebuffer pixels and renders the scene when the view needs it. The view tracks its
// size and camera; the host invalidates it when anything else the renderer draws changes.
// Input:
//   a click (a press and release of the primary button whose pointer stays within 3 dp of the press) reports a
//   Click pointer. A drag engages once the pointer leaves that slop, and then starts from the press;
//   B arms box selection: the next drag shows a div.viewport-marquee child over the pixels it covers and reports a
//   Box pointer when it ends, instead of orbiting. Escape disarms it, or cancels the box being dragged. While a box
//   is armed or dragged, the surface has the class box-select and the cursor "cross";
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
    // The world-space offset since the drag began, on the view plane through the camera's target, the drag's
    // gesture serial, and whether it ended. A zero offset is reported when the drag engages.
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
    void on_pointer(std::function<void(const ViewportPointer&)> pointer);
    // Ends the object drag in progress, or a Ctrl+press that has not left the click slop yet, so the rest of that
    // gesture reports nothing, not even a click.
    void end_object_drag();
    // The next place() renders even when the size and camera are unchanged.
    void invalidate();
    // Whether place() would render: never rendered, resized, camera changed, or invalidated.
    bool needs_render() const;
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
// through object.set_transform, one undo step per drag, so that each follows the pointer in world space on the view
// plane through the primary: the offset goes into the parent's space first. A selected object whose ancestor is
// selected moves with that ancestor, and an object whose parent's matrix is singular stays put. A replace of the
// document ends the drag, so the rest of it edits nothing.
// Clicks and boxes in the view change the selection:
//   a click on an object selects it, Ctrl+click toggles it and Shift+click adds it;
//   a click on empty space without a modifier clears the selection;
//   a box replaces the selection with the objects whose origins it covers, and Shift+box adds them. Ctrl+box is
//   recorded in the pointer and currently replaces the selection like a plain box.
// It needs ModuleContext::gpu, ::renderer and ::content; without them it contributes nothing. The host places view()
// in its editor area, after ticking the module in the same frame, so the view renders what changed.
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
    // The drag's scale from the view plane through the camera's target to the one through the primary.
    double depth_scale_ = 1;
    std::array<double, 4> clear_color_ = test_scene_clear_color;
    std::size_t subscription_ = 0;
    // The document revision and the selection the view was last invalidated for.
    std::uint64_t seen_revision_ = 0;
    Selection seen_selection_;

    void drag_object(const Vec3& offset, std::int64_t gesture, bool finished);
    void point(const ViewportPointer& pointer);

public:
    ViewportModule();
    ~ViewportModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    // Invalidates the view when the document revision or the selection changed since its last render, and
    // returns whether the view needs another frame.
    bool tick(ModuleContext& context) override;
    ViewportView* view();
    const TestSceneRenderer* renderer() const;
    // The renderer's clear color, kept across detach and attach. A host passes its editor.background so the view
    // matches the editor area.
    void set_clear_color(const std::array<double, 4>& color);
};

}
