#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

struct GLFWwindow;
namespace Rml {
class Context;
class Element;
}

namespace rmlui_visual {

inline constexpr auto new_action = "studio.new";          // Ctrl+N
inline constexpr auto open_action = "studio.open";        // Ctrl+O, prompts for a path
inline constexpr auto save_action = "studio.save";        // Ctrl+S, Save As without a path
inline constexpr auto save_as_action = "studio.save_as";  // Ctrl+Shift+S, prompts for a path
// Reveals the timeline in the panel, expanding the panel, and focuses its rows.
inline constexpr auto timeline_action = "studio.timeline";
inline constexpr auto dismiss_alert_action = "studio.dismiss_alert";

// The file job that runs. There is at most one at a time.
enum class FileOperation { None, Save, Open };

struct StudioWebBridgeOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::filesystem::path static_dir;
    std::string auth_token;
};

struct StudioOptions {
    // Frames go to an offscreen texture instead of the window, as in the check.
    bool offscreen = false;
    // Receives RmlUi errors and warnings as Options::log does. It can run until the workbench is gone, so its captures
    // outlive the studio.
    std::function<void(std::string_view message)> log;
    // Seconds on a monotonic clock for the timeline's playback. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
    std::optional<StudioWebBridgeOptions> web_bridge;
};

// What the parts that a frame places before its dispatch show: the toolbar, the side bars, the status bar and the
// workbench's layout and theme. A change to it after a frame placed those parts, made by the frame's dispatch and ticks
// or between frames, needs another frame.
struct StudioShown {
    std::uint64_t revision = 0, undo_state = 0, keys = 0, reports = 0;
    // The open Quick Pick's session, or 0 while none is open. Opening or closing it changes the context keys and the
    // workbench's focus, which the next frame's placements show.
    std::uint64_t quick_pick = 0;
    std::uint64_t selection_revision = 0;
    // The object-type registry's revision. The registry decides what the Outliner lists.
    std::uint64_t types = 0;
    // The revision of the view lent to the modules, or 0 without one. Revisions are unique across views, so a time
    // change and another view lent both change it.
    std::uint64_t evaluated = 0;
    std::uint64_t stream_revision = 0;
    std::string alert, layout, pending_focus;
    bool light = false;
    float scale = 1;
    std::optional<ContrastColors> contrast;
    // The document title in the command center, and the file job in the status bar.
    std::string title;
    FileOperation file_operation = FileOperation::None;
    // The toolbar's labels and enabled states as the frame's update() received them, before present() synced the
    // context keys that their enablement may read.
    std::vector<std::pair<std::string, bool>> tools;
    // Each editor group's tabs and selected tab, and the focused group. The editor tabs live outside the layout, so a
    // tab closed between frames changes only these.
    std::vector<std::pair<std::vector<std::string>, std::string>> editors;
    std::size_t focused_editor = 0;
};

// The loop's wait after a frame, in seconds: 0 draws the next frame at once, and infinity waits for input alone. A
// needed frame and a delay of 0 draw at once, and a positive delay is the wait. A delay that is NaN or negative is no
// valid wait, so it draws at once only when the last frame did not already start with one, and otherwise waits for
// input alone. A broken delay never spins and never reaches GLFW as a timeout.
double loop_wait(bool frame_needed, double delay, bool delay_was_invalid);

// What run_studio() does after a frame.
enum class LoopStep { Close, Poll, Wait, WaitTimeout };

struct LoopDecision {
    LoopStep step = LoopStep::Wait;
    // Seconds for WaitTimeout.
    double timeout = 0;
};

struct Studio;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
class StudioWebBridge;
#endif

// Listens for presses in the content document in the capture phase. A press cancels the focus restore that the
// workbench taking keyboard input left pending, so the press decides the content's focus. The studio removes it before
// the document goes.
class ContentPressListener final : public Rml::EventListener {
    Studio& studio_;

    void ProcessEvent(Rml::Event& event) override;

public:
    explicit ContentPressListener(Studio& studio) : studio_(studio) {}
};

// The studio's host state. ~Studio() releases the input router, restores the window callbacks it replaced, detaches the
// modules in reverse order, so the timeline removes its provider and types while the view, the registry and the content
// it borrows still exist, removes the content press listener and removes the content context. The members then go in
// reverse order, so the evaluated view goes before the document it reads, the workbench and its backend go before the
// device, and the job system goes last.
struct Studio {
    GLFWwindow* window;
    // Whether something outside the frames asks for one: the job system's wake callback sets it from a worker thread
    // when a completion is ready, and the window's refresh, size, framebuffer size, content scale, focus and close
    // callbacks set it. draw_frame() clears it. Declared before jobs, whose callback may set it until the JobSystem is
    // gone.
    std::atomic<bool> woken{false};
    // Work off the UI thread. Declared before the modules; draw_frame() drains its completions first. Its wake
    // callback posts an empty GLFW event, so GLFW stays initialized until the studio is destroyed.
    JobSystem jobs{1};
    GpuDevice gpu;
    // Owned by the workbench.
    DawnBackend* backend = nullptr;
    Workbench workbench;
    Rml::Context* content = nullptr;
    Document document;
    UndoStack undo{document};
    // The document's values at the studio's time, which the modules read through the context. It goes after the modules
    // detach and before the document.
    EvaluatedView evaluated{document};
    ActionRegistry actions;
    ContextKeyService keys;
    OperatorRegistry operators{document, undo, actions};
    ViewLayout layout{{}};
    WorkbenchController controller{layout, actions, keys};
    Selection selection;
    // The modules register their object types here on attach, and the Outliner and Select All follow it.
    ObjectTypes types;
    Frame frame;
    // Window frames follow the monitor's pixels per dp. Offscreen frames keep the caller's frame.scale.
    std::optional<float> window_content_scale;
    // The editor area below the toolbar, where the last frame placed the editor groups, in logical coordinates.
    Rect view_bounds;
    // The title bar's height in the last frame, in logical coordinates.
    float title_height = 0;
    // The actions that the open Command Palette or menu offers, captured when it opened.
    std::vector<ActionTarget> offered;
    // The request of the menu that the Quick Pick shows, if it shows one: a menu bar menu, or the timeline's menu,
    // whose request names no menu bar menu and whose anchor is where the timeline asked for it.
    std::optional<MenuBarRequest> menu;
    // The document generation that the timeline's open menu was opened in.
    std::uint64_t menu_generation = 0;
    // The theme sheet at the head of the content document, which follows the workbench's theme.
    std::string theme_sheet;
    // Built-in labels stay in English.
    ModuleContext context{operators, document, selection, controller, layout, nullptr, &frame, &gpu, backend, &actions,
        &keys, nullptr, &types, &evaluated};
    // Asks in the Quick Pick for the parameters that an operator run from the palette, a menu or a shortcut lacks. It
    // owns the Quick Pick while prompt_session is the open session, and another picker that opens drops it.
    ParameterPrompt prompt{operators, context.translate};
    std::optional<std::uint64_t> prompt_session;
    // Why the last palette or menu run, prompt or Properties commit was refused. The status bar shows it as an alert
    // until a click on it, a run that applies or a change of the undo state from alert_state.
    std::string alert;
    std::uint64_t alert_state = 0;
    // Counts the refusals shown as the alert, so a frame that took one asks for the next frame, which takes the next.
    std::uint64_t reports = 0;
    // The file the document was opened from or last saved to, as an absolute path; empty for an untitled document.
    std::filesystem::path path;
    // Increments on every replace of the document, so a save that completes after one does not mark it saved.
    std::uint64_t generation = 0;
    std::size_t replace_subscription = 0;
    // The running save or load. New, Open, Save and Save As are disabled until its completion has run.
    JobHandle file_job;
    FileOperation file_operation = FileOperation::None;
    // The document title that the last frame showed in the command center and set as the window title.
    std::string caption;
    // A close request made while a file job ran, which its completion makes again.
    bool close_pending = false;
    // Whether Exit's question about unsaved changes is open, so another close request does not ask again.
    bool exit_question = false;
    // A close flag set after Exit's draft and unsaved checks, rather than by the custom window control.
    bool exit_approved = false;
    // The alert of the last failed save, which the next successful save clears while it still shows.
    std::string file_alert;
    SceneModule scene;
    InspectorModule inspector;
    // Owns the view's time and the animation, and draws the timeline panel. It ticks before the viewport and the
    // inspector, so a frame draws and shows the time that its tick set.
    TimelineModule timeline;
    ViewportModule viewport;
    // The host controls of the last frame, as it passed them to Workbench::publish_accessibility().
    AccessibilityFrame accessibility;
    // Whether the workbench held keyboard input in the last frame, through a focused control or the open Quick Pick,
    // and the content element that lost focus when it took it, with the document focus parked in its place. A press in
    // the content clears both, through content_press.
    bool workbench_keys = false;
    Rml::ObserverPtr<Rml::Element> content_return, content_parked;
    ContentPressListener content_press{*this};
    // The attached modules, which are the ones ticked: the studio's own in the order scene, timeline, viewport and
    // inspector whenever each was attached, and others after them in the order of attachment.
    std::vector<Module*> attached;
    std::unordered_map<Module*, std::uint64_t> attachment_ids;
    std::uint64_t next_attachment_id = 0;
    std::unique_ptr<GlfwInput> input;
    // Whether a module's tick in the last frame asked for another frame that the frame did not provide. The viewport's
    // request to render is provided by the frame, which places the editor groups after the ticks.
    bool frame_requested = false;
    // Whether draw_frame() presents the editor groups through WorkbenchController::place_editors(). The check turns it
    // off to draw the frames of a host that does not: the controller closes the tab menu it holds, and the views hide.
    bool present_editors = true;
    // What the last drawn frame showed in the parts it placed before its dispatch.
    StudioShown shown;
    // Whether the RmlUi update delay was NaN or negative when the last frame started.
    bool delay_was_invalid = false;
    // Ephemeral non-undoable stream overrides rendered directly by the Dawn viewport and mirrored via WebBridge.
    std::map<std::string, Properties, std::less<>> stream_overrides;
    std::uint64_t stream_revision = 0;
    std::vector<std::string> canonical_types;
    std::vector<std::string> canonical_operators;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    std::unique_ptr<StudioWebBridge> web_bridge;
#endif

    // Throws GpuUnavailable without a Vulkan adapter. The font's bytes outlive the studio.
    Studio(GLFWwindow* window, const std::vector<unsigned char>& font, StudioOptions options = {});
    ~Studio();
    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;
    std::uint16_t web_bridge_port() const;

    // Draws one frame at a logical size and its framebuffer size. It first drains the jobs' ready completions. Returns
    // false, drawing nothing else, for an empty size or when the device has no frame to draw into.
    bool draw_frame(int width, int height, int framebuffer_width, int framebuffer_height);
    // Whether the next frame must be drawn without waiting: a module asked for one, a job completion is ready, a window
    // event or a change since the last frame placed its parts needs one, or RmlUi needs an update now.
    bool frame_needed() const;
    // Seconds the loop may wait for input before drawing; infinity waits for input alone. It is loop_wait() of whether
    // something changed and of the time until the workbench's or the content's RmlUi context needs an update, as for
    // a caret blink or a transition, counted from the last frame's updates.
    double idle_timeout() const;
    // What the loop does after a frame that drew or did not, and whose size was empty or not: close once the window
    // should close, wait for events after an empty size, retry shortly after a frame the surface could not take, and
    // otherwise poll, wait or wait with a timeout as idle_timeout() says.
    LoopDecision next_step(bool drawn, bool empty) const;
    // The GlfwInputOptions::key handler. Ctrl+Z runs edit.undo, Ctrl+Shift+Z edit.redo, Ctrl+N New, Ctrl+O Open, Ctrl+S
    // Save and Ctrl+Shift+S Save As, and Ctrl+Shift+P opens the Command Palette. A plain I runs Key Transform unless a
    // form field in the content or the workbench holds keyboard input, where it is typed. The actions run through the
    // prompt's guard, so an exception shows as the alert, and a file command that waits for a running file job shows
    // why. Returns true for those keys. Other keys, Space and Enter among them, go on to the workbench or the content.
    bool shortcut(int key, int action, int mods);
    // Captures the palette actions with the selected object as their item and opens them in Quick Pick.
    void open_palette();
    // Start a load or a save of a file and return true, or return false and start nothing while a file job runs, for a
    // path without a file name, or, for save_as(), when the draft of a focused field is refused (its reason shows as
    // the alert). A relative path resolves against the working directory, and save_as() appends project_extension to
    // a path without it. Neither asks anything: the Open and Save As actions call them after their questions.
    // The load's completion replaces the document, sets path, increments generation and prunes the selection, unless
    // the document changed while the file loaded. The save's completion sets path and marks the undo state that the
    // save copied as saved, unless the document was replaced meanwhile. A refused load or a failed one or save shows
    // its reason as the alert and changes nothing.
    bool open(const std::filesystem::path& file);
    bool save_as(const std::filesystem::path& file);
    // The file's name without its extension, or "Untitled", after "● " while the document has unsaved changes.
    std::string document_title() const;
    // Attaches a module of the studio and records it as attached, in the studio's order of ticks. Attaching an attached
    // module throws, and a module whose attach() throws is detached again, so none of its contributions remain.
    void attach(Module& module);
    // Detaches a module and forgets it. A module that is not attached is left alone.
    void detach(Module& module);
    // Routes an accessibility request that the workbench drained to the host control it names, the timeline's rows,
    // and returns whether a control handled it. A request that moves focus to the rows moves keyboard input to the
    // content, as a click there does.
    bool route_accessibility(const AccessibilityRequest& request);
    // Ephemeral non-undoable overrides forwarded to ViewportModule and StudioWebBridge.
    bool set_stream_override(std::string_view object, std::string_view property, DocumentValue value);
    bool clear_stream_override(std::string_view object, std::string_view property);
    void clear_stream_overrides(std::string_view object);
    void clear_all_stream_overrides();
};

// Runs the studio's --check scenario in the window, drawing offscreen. Returns 0 when it passes, 1 when it fails and
// 77 without a Vulkan adapter.
int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font);

}
