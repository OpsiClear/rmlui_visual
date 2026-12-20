#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/refusal_queue.hpp>
#include <webgpu/webgpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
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
class SceneRenderer;

enum class ViewportTool { Select, Translate, Rotate, Scale };

// Orbit camera state for one view. Camera state is view state: never in the Document, never undoable.
struct ViewportCamera {
    Vec3 target;
    double yaw_degrees = 30, pitch_degrees = 25, distance = 8, fov_y_degrees = 50;
    void orbit(double yaw_delta, double pitch_delta);  // degrees; pitch is clamped to [-89, 89]
    void pan(double right, double up);                 // world units along the view plane
    // Move the scene right/down at target depth. Use the same pixel units for deltas and positive view height.
    void pan_pixels(double x, double y, double height);
    void zoom(double steps);                           // distance *= 0.9^steps, clamped to [0.5, 500]
    void zoom_by(double factor);                       // positive magnification, with the same distance limits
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
    // Each ID appears once, and the IDs are in the document's pre-order.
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
//   a click (a press and release of the primary button on the surface whose pointer stays within 3 dp of the press)
//   reports a Click pointer. A press released off the surface, or one that began on another element, reports
//   nothing. A drag engages once the pointer leaves that slop, and then starts from the press;
//   B arms box selection: the next drag shows a div.viewport-marquee child over the pixels it covers and reports a
//   Box pointer when it ends, instead of orbiting. Escape disarms it, or cancels the box being dragged. While a box
//   is armed or dragged, the surface has the class box-select and the cursor "cross";
//   dragging orbits (0.4 degrees per pixel);
//   Shift+drag pans;
//   the wheel zooms;
//   arrow keys orbit by 15 degrees;
//   + and - zoom by one step;
//   Ctrl+drag reports an object drag; Escape, with or without Ctrl, or a lost focus cancels it.
//   In ViewportModule, W/E/R select translation, rotation and scale handles for the visible primary object.
//   Escape cancels a handle drag first, then returns to Select. Tools and guides belong to this view only.
// Drags move the scene with the pointer, and arrow keys move the camera. The keys need keyboard focus, which the
// view takes when it is clicked or focus() gives it. An armed box disarms when the view loses focus.
class ViewportView {
    friend class ViewportModule;
    struct Impl;
    std::shared_ptr<Impl> impl_;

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
    // Escape, with or without Ctrl, or a lost focus during an object drag reports its gesture here and ends it, so
    // the rest of the gesture reports nothing.
    void on_object_drag_cancel(std::function<void(std::int64_t gesture)> cancel);
    void on_pointer(std::function<void(const ViewportPointer&)> pointer);
    // Ends the object drag in progress, or a Ctrl+press that has not left the click slop yet, moved or not, so the
    // rest of that gesture reports nothing, not even a click.
    void end_object_drag();
    // The next place() renders even when the size and camera are unchanged.
    void invalidate();
    // Whether place() would render: never rendered, resized, camera changed, or invalidated.
    bool needs_render() const;
    // Unique across views and renders, or zero before the first render. A split tab can reuse a closed tab's ID.
    std::uint64_t render_revision() const;
    // Whether the view shows: placed since it was mounted, and not hidden since.
    bool shown() const;
    // Gives the surface keyboard focus now, or at the next place() when the view is not mounted yet.
    void focus();
    ViewportCamera& camera();
    ViewportTool tool() const;
    bool grid_visible() const;
    bool axes_visible() const;
    Rml::Element* element() const;
    // The texture the last place() rendered, or null before the first one.
    WGPUTexture texture() const;
    int texture_width() const;
    int texture_height() const;
};

// The SceneRenderer's default clear color, (31, 31, 31), as opaque straight-alpha RGBA with channels from 0 to 1.
inline constexpr std::array<double, 4> default_scene_clear_color{31.0 / 255, 31.0 / 255, 31.0 / 255, 1};

// The editor-area view ID of the module's first view. Its copies are viewport.2, viewport.3 and so on.
inline constexpr auto viewport_view = "viewport";

// Shows the document in ViewportViews drawn by one shared SceneRenderer, with the values that
// ModuleContext::evaluated shows at its time, or that the module's own pass-through view shows without one. Clicks and
// boxes pick through the same view. A time change redraws the views as a document change does. Ctrl+drag moves every
// selected object, one undo step per drag, so that each follows the pointer in world space on the view plane through
// the primary: it starts from the transforms and world matrices that the view shows, and the offset goes into the
// parent's space first, as the parent stands at the view's time when the move is sent, so an object under an animated
// parent stays under the pointer when the time changes during the drag. A stored transform is written through
// object.set_transform. A driven one goes through its driver's commit operator with "object", "transform" holding the
// whole new transform, "time" holding the view's time at that move, and "gesture" when the operator declares it or
// declares no schema; when the driver has none, the drag leaves the object out and reports "The property is animated.
// Edit its keys instead." once. A drag records, as Blender's auto-keying does during playback: each move sends the pose
// that the values as they stood when the drag began show at the view's time now, plus the offset so far, and keys that
// time; while the time stands still, as when paused, that is the drag-start pose plus the offset at one time. The base
// never comes from the live view, which already holds the drag's own earlier keys and would count the offset twice:
// when the drag has a driven object, it takes a copy of the document at its start and reads it through
// EvaluatedView::bound_to(), so a drag start costs a copy of the document and what binding its providers costs, such as
// indexing the copy's sequence, and a move at a new time one evaluation of that copy at the time, the drag's objects'
// parent chains and the commits. With the pointer still, tick() sends the last offset again whenever the view's time
// differs from the one the drag last keyed, so playback keys every frame it shows. A driven move reaches the commit
// operator unless its pose and time equal the ones the drag last sent. Each move of the drag polls every commit first
// and runs none when one is refused. Escape (with or without Ctrl) or a lost focus cancels the drag:
// UndoStack::discard() takes back everything it recorded, with no undo step left, and the rest of the gesture edits
// nothing. A selected object whose ancestor is selected moves with that ancestor, and an object whose parent's matrix
// is singular stays put. A replace of the document ends the drag, so the rest of it edits nothing.
// The drag moves the objects whose types ModuleContext::types holds spatial (every object without a registry): a
// non-spatial member stays put, a selected non-spatial ancestor carries nothing, and the plane goes through the primary
// when it is spatial, or else through the last spatial member in selection order. Without a spatial member the drag
// moves nothing and reports nothing.
// A handle drag edits just the primary through the same commits, auto-keying and cancellation. Translation and
// rotation use world axes; scale uses the object's local axes. Grid and axes start off and are not scene objects.
// Clicks and boxes in a view change the selection:
//   a click on an object selects it, Ctrl+click toggles it and Shift+click adds it;
//   a click on empty space without a modifier clears the selection;
//   a box replaces the selection with the objects whose origins it covers, and Shift+box adds them. Ctrl+box is
//   recorded in the pointer and currently replaces the selection like a plain box.
// It needs ModuleContext::gpu, ::renderer and ::content; without them it contributes nothing. attach() registers
// viewport_view, titled "Viewport", as an editor-area view of ModuleContext::views, which places it in an editor group
// through WorkbenchController::place_editors() at ModuleContext::frame's framebuffer scale and hides it when its tab
// stops showing. Split Right and Split Down on its lone tab copy it: the copy is viewport.N with the smallest free
// N >= 2, has its own camera, which starts as the source's, and shares the document, the selection and the renderer.
// Closing a copy's tab destroys it. A tab click or a split focuses the view's surface, and the controller then
// clears the workbench's focus, so the view's keys reach it. The host places the editors after ticking the module in
// the same frame, so the views render what changed.
class ViewportModule final : public Module {
    // An object a drag moves: its transform as the view showed it when the drag began, the inverse of its parent's
    // world linear part as the view showed it, row-major, which turns a world offset into one relative to the parent,
    // and the operator that writes it: object.set_transform, or the commit operator of its transform's driver.
    struct DragStart {
        std::string object;
        Transform transform;
        std::array<double, 9> to_parent{};
        std::string commit;
        bool driven = false;
        bool retired = false;
        // For a driven transform, the pose and time this drag last sent: first the pose the view showed when the drag
        // began, at that time.
        Transform sent;
        Time sent_time;
    };
    struct View {
        std::string id;
        std::unique_ptr<ViewportView> view;
    };

    ModuleContext* context_ = nullptr;
    // The view the module reads while the host lends none, created on first use and dropped on detach. It goes after
    // the renderer that reads it.
    std::unique_ptr<EvaluatedView> fallback_view_;
    // The view the renderer draws through, which follows the context's view.
    const EvaluatedView* view_ = nullptr;
    std::unique_ptr<SceneRenderer> renderer_;
    // The first view, then its copies in creation order.
    std::vector<View> views_;
    std::function<bool(std::string_view)> use_default_shortcut_;
    std::size_t registered_actions_ = 0;
    // The view whose drag is in progress, the drag's gesture serial in that view, and the serial its commits share,
    // which is unique in the process, so a drag never merges with an older one from any view.
    ViewportView* drag_view_ = nullptr;
    std::int64_t view_gesture_ = 0, gesture_ = 0;
    std::vector<DragStart> starts_;
    // The view's time when the drag began, and the offset of its last move, which a tick sends again at a new time.
    Time drag_time_;
    Vec3 drag_offset_;
    ViewportTool drag_tool_ = ViewportTool::Select;
    // For a drag of a driven object, a copy of the document as it stood when the drag began and a view of it bound to
    // the lent view's providers, which give each move its base at the view's time. The view goes first.
    std::unique_ptr<Document> drag_document_;
    std::unique_ptr<EvaluatedView> drag_values_;
    // The drag's scale from the view plane through the camera's target to the one through the primary.
    double depth_scale_ = 1;
    std::array<double, 4> clear_color_ = default_scene_clear_color;
    std::size_t subscription_ = 0;
    // The refused or failed drag commits and copies, until each is taken.
    RefusalQueue refusals_;
    // The revisions of view_, of the selection, and of ephemeral streams that the views were last invalidated for.
    std::uint64_t seen_revision_ = 0;
    std::uint64_t seen_selection_revision_ = 0;
    std::uint64_t seen_stream_revision_ = 0;

    // The context's view, which the renderer then draws through. A view other than the last one invalidates the views.
    const EvaluatedView& bound_view();
    void end_drag();
    ViewportView& add_view(std::string id, const ViewportCamera& camera);
    std::optional<std::string> duplicate(ViewportView& source);
    void close(const ViewportView& view);
    void install_tools(ViewportView& view);
    void register_actions(ActionRegistry& actions);
    void unregister_actions(ActionRegistry& actions);
    void drag_object(ViewportView& view, const Vec3& offset, std::int64_t gesture, bool finished,
        ViewportTool tool = ViewportTool::Select);
    // Sends the drag's poses for the offset at the view's time now, and ends the drag when finished.
    void move_objects(ViewportView& view, const Vec3& offset, bool finished);
    void cancel_drag(ViewportView& view, std::int64_t gesture);
    void point(ViewportView& view, const ViewportPointer& pointer);

public:
    ViewportModule();
    // A host with remappable shortcuts can suppress a default tool key after rebinding it.
    explicit ViewportModule(std::function<bool(std::string_view)> use_default_shortcut);
    ~ViewportModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    // Unregisters every view, copies first, and destroys them.
    void detach(ModuleContext& context) override;
    // Invalidates the views when the view, its revision or the selection changed since their last render. Returns
    // whether a view that shows needs a render, which is whether this frame's place will render, for hosts that place
    // the views after ticking. A view that is not shown asks for nothing, and renders what it missed when it is
    // placed again. It also returns true once after a refusal was queued for take_refusal() since the last tick, as a
    // drag that playback moves can refuse in the tick.
    bool tick(ModuleContext& context) override;
    // The first view, or null.
    ViewportView* view();
    // Includes split views. The pointer remains valid until the view is closed or the module detaches.
    ViewportView* find_view(std::string_view id);
    // Read a current, shown view on the GPU thread after tick and placement. Returns RGBA8, top row first,
    // at the view's texture dimensions. Omits text labels, guides, handles and workbench UI, optionally also the tint.
    // Throws std::invalid_argument for a missing, hidden or stale view.
    std::vector<std::uint8_t> capture(std::string_view id, bool include_selection = true);
    // The next refused or failed Ctrl+drag commit or copy, once, in the order they happened, as
    // InspectorModule::take_refusal() gives its own: one per call, each with a reason for the user and the caught
    // exception's message in error for the host's log. A drag whose commit was refused or threw ends there.
    // Exceptions from these runs never leave the module.
    std::optional<OperatorResult> take_refusal();
    // The first view, then its copies in creation order.
    std::vector<ViewportView*> views();
    const SceneRenderer* renderer() const;
    // The renderer's clear color, kept across detach and attach. A host passes its editor.background so the views
    // match the editor area.
    void set_clear_color(const std::array<double, 4>& color);
    // Binds ephemeral stream overrides into the scene renderer and invalidates views when revision advances.
    void set_stream_overrides(const std::map<std::string, Properties, std::less<>>* overrides,
        std::uint64_t revision);
};

}
