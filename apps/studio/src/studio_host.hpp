#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/dawn_backend.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/gpu_device.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_model.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench.hpp>

#include "studio_preferences.hpp"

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
inline constexpr auto save_image_action = "viewport.saveImage";
// Reveals the timeline in the panel, expanding the panel, and focuses its rows.
inline constexpr auto timeline_action = "studio.timeline";
inline constexpr auto controls_action = "studio.controls";
inline constexpr auto dismiss_alert_action = "studio.dismiss_alert";

inline constexpr auto undo_action = "edit.undo";
inline constexpr auto redo_action = "edit.redo";
inline constexpr auto primary_side_bar_action = "studio.toggle-primary-side-bar";
inline constexpr auto secondary_side_bar_action = "studio.toggle-secondary-side-bar";
inline constexpr auto command_center_item = "workbench.commandCenter";
inline constexpr auto customize_layout_action = "studio.ui.customize-layout";
inline constexpr auto more_actions = "studio.ui.more-actions";
inline constexpr auto customize_toolbar_action = "studio.ui.customize-toolbar";
inline constexpr auto reset_toolbar_action = "studio.ui.reset-toolbar";
inline constexpr auto last_operator_item = "studio.last-operator";
inline constexpr auto file_job_item = "studio.file-job";
inline constexpr auto alert_item = "studio.alert";
inline constexpr auto customize_status_item = "studio.ui.customize-status-bar";
inline constexpr auto notification_item = "studio.ui.notifications";
inline constexpr auto do_not_disturb_action = "studio.ui.do-not-disturb";
inline constexpr auto clear_notifications_action = "studio.ui.clear-notifications";
inline constexpr auto notification_overlay = "studio.notification";

inline constexpr auto panel_title_surface = "panel.title";
inline constexpr auto panel_maximize_action = "studio.ui.panel.maximize";
inline constexpr auto panel_restore_action = "studio.ui.panel.restore";
inline constexpr auto panel_toggle_action = "studio.ui.panel.toggle";
inline constexpr auto zen_action = "studio.ui.zen";

inline constexpr auto agent_toggle_action = "workbench.agent.toggle";
inline constexpr auto objects_view = "studio.objects";

struct ToolbarControl {
    const char* id;
    const char* glyph;
    bool layout = false;  // Title bar only.
    std::optional<ViewArea> dock{};

    std::optional<PanelPosition> dock_position(const ViewLayout& views) const {
        if (!dock) return {};
        if (*dock == ViewArea::Panel) return views.panel_position();
        const bool primary_left = views.sidebar_position() == SideBarPosition::Left;
        return (*dock == ViewArea::PrimarySideBar) == primary_left ? PanelPosition::Left : PanelPosition::Right;
    }
};

inline constexpr ToolbarControl toolbar_controls[] = {{add_object_operator, "$(add)"}, {undo_action, "$(undo)"},
    {redo_action, "$(redo)"},
    {primary_side_bar_action, dock_glyph(PanelPosition::Left), true, ViewArea::PrimarySideBar},
    {"studio.ui.panel.toggle", dock_glyph(PanelPosition::Bottom), true, ViewArea::Panel},
    {secondary_side_bar_action, dock_glyph(PanelPosition::Right), true, ViewArea::SecondarySideBar},
    {customize_layout_action, "$(tune)", true}};

inline std::string escape_icons(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text.compare(at, 2, "$(") == 0) escaped += '\\';
        escaped += text[at];
    }
    return escaped;
}

// The display text of an owned registry title. English keeps the string it was given.
inline std::string display_text(std::string source) {
    const auto shown = localize(source);
    if (shown.data() == source.data()) return source;
    return std::string(shown);
}

// The file job that runs. There is at most one at a time.
enum class FileOperation { None, Save, Open };

struct StudioWebBridgeOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::filesystem::path static_dir;
    std::string auth_token;
    bool share_agent = false;
    bool share_agent_tools = false;
};

struct StudioOptions {
    // Frames go to an offscreen texture instead of the window, as in the check.
    bool offscreen = false;
    // Receives RmlUi errors and warnings as Options::log does. It can run until the workbench is gone, so its captures
    // outlive the studio.
    std::function<void(std::string_view message)> log;
    // Seconds on a monotonic clock for timeline playback and notifications. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
    std::optional<StudioWebBridgeOptions> web_bridge;
    bool load_preferences = true;
    AgentDangerousAccess dangerous_access = AgentDangerousAccess::Disabled;
    // Optional bold/semibold font face bytes (outlives the studio).
    const std::vector<unsigned char>* bold_font = nullptr;
    TitleBar title_bar = TitleBar::Custom;
};

struct StudioPickItem {
    std::string id, title, detail, shortcut;
    bool enabled = true, checked = false;
    std::string menu_group;
};

struct StudioPicker {
    std::uint64_t session = 0;
    std::vector<StudioPickItem> items;
    std::vector<CommandContribution> rows;
    std::string menu_anchor;
    std::function<void(std::string_view)> accept;
    std::function<void()> cancel;
    std::shared_ptr<QuickInput> search;
    std::uint64_t document_revision = 0, type_revision = 0, selection_revision = 0;
};

struct StudioTool {
    std::string label, help;
    bool enabled = false, checked = false;

    bool operator==(const StudioTool& other) const {
        return enabled == other.enabled && checked == other.checked && label == other.label && help == other.help;
    }
};

// What the parts that a frame places before its dispatch show: the toolbar, the side bars, the status bar and the
// workbench's layout and theme. A change to it after a frame placed those parts, made by the frame's dispatch and ticks
// or between frames, needs another frame.
struct StudioShown {
    std::uint64_t revision = 0, undo_state = 0, keys = 0, reports = 0;
    std::uint64_t preferences = 0, ui_revision = 0, editor_revision = 0, language = 0;
    // The open Quick Pick's session, or 0 while none is open. Opening or closing it changes the context keys and the
    // workbench's focus, which the next frame's placements show.
    std::uint64_t quick_pick = 0;
    bool settings_open = false;
    std::uint64_t selection_revision = 0;
    // The object-type registry's revision. The registry decides what the Outliner lists.
    std::uint64_t types = 0;
    // The revision of the view lent to the modules, or 0 without one. Revisions are unique across views, so a time
    // change and another view lent both change it.
    std::uint64_t evaluated = 0;
    std::uint64_t stream_revision = 0, agent_revision = 0;
    std::string alert, layout, pending_focus;
    SideBarPreference sidebar_preference = SideBarPreference::Automatic;
    bool light = false;
    float scale = 1;
    std::optional<ContrastColors> contrast;
    // The document title in the command center, and the file job in the status bar.
    std::string title;
    FileOperation file_operation = FileOperation::None;
    // The states update() received, before present() synced the context keys their enablement may read.
    std::vector<StudioTool> tools;
    // Each editor group's tabs and selected tab, and the focused group. The editor tabs live outside the layout, so a
    // tab closed between frames changes only these.
    std::vector<std::pair<std::vector<std::string>, std::string>> editors;
    std::size_t focused_editor = 0;
};

struct StudioNotificationSummary {
    std::string message;
    bool error = false;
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

struct StudioHost;
class StudioObjectTable;

// Capture before the target handles input, so an editor command always sees the group that received the event.
class ContentFocusListener final : public Rml::EventListener {
    StudioHost& studio_;

    void ProcessEvent(Rml::Event& event) override;

public:
    explicit ContentFocusListener(StudioHost& studio) : studio_(studio) {}
};

struct StudioHost {
    GLFWwindow* window;
    std::atomic<bool> woken{false};
    Session session;
    GpuDevice gpu;
    DawnBackend* backend = nullptr;
    Workbench workbench;
    StudioPreferences preferences;
    SettingsPane settings_pane{workbench, preferences.store(), {{}, true, {}}};
    std::uint64_t ui_revision = 0;
    Rml::Context* content = nullptr;
    JobSystem& jobs{session.jobs()};
    Document& document{session.document()};
    UndoStack& undo{session.undo()};
    EvaluatedView& evaluated{session.evaluated()};
    ActionRegistry& actions{session.actions()};
    ContextKeyService& keys{session.keys()};
    OperatorRegistry& operators{session.operators()};
    ViewLayout& layout{session.layout()};
    WorkbenchController controller{layout, actions, keys, nullptr, panel_title_surface};
    Selection& selection{session.selection()};
    ObjectTypes& types{session.types()};
    Frame frame;
    std::optional<float> window_content_scale;
    Rect view_bounds;
    float title_height = 0;
    std::vector<ActionTarget> offered;
    std::vector<std::string> command_history;
    std::optional<StudioPicker> picker;
    std::optional<MenuBarRequest> menu;
    std::uint64_t menu_session = 0;
    std::string theme_sheet;
    ModuleContext context{operators, document, selection, controller, layout, nullptr, &frame, &gpu, backend, &actions,
        &keys, nullptr, &types, &evaluated};
    ParameterPrompt prompt{operators};
    std::optional<std::uint64_t> prompt_session;
    std::string alert;
    std::uint64_t alert_state = 0;
    std::uint64_t reports = 0;
    std::filesystem::path path;
    std::uint64_t generation = 0;
    std::size_t replace_subscription = 0;
    JobHandle file_job;
    FileOperation file_operation = FileOperation::None;
    std::string caption;
    bool close_pending = false;
    bool exit_question = false;
    bool exit_approved = false;
    std::string file_alert;
    SceneModule scene;
    InspectorModule inspector;
    TimelineModule timeline;
    ViewportModule viewport;
    AccessibilityFrame accessibility;
    bool workbench_keys = false;
    Rml::ObserverPtr<Rml::Element> content_return, content_parked;
    ContentFocusListener content_focus{*this};
    std::vector<Module*> attached;
    std::unordered_map<Module*, std::uint64_t> attachment_ids;
    std::uint64_t next_attachment_id = 0;
    std::unique_ptr<GlfwInput> input;
    bool frame_requested = false;
    bool present_editors = true;
    StudioShown shown;
    bool delay_was_invalid = false;

    StudioHost(GLFWwindow* window, const std::vector<unsigned char>& font, const StudioOptions& options);
    virtual ~StudioHost() = default;
    StudioHost(const StudioHost&) = delete;
    StudioHost& operator=(const StudioHost&) = delete;

    virtual bool shortcut(int key, int action, int mods) = 0;
    virtual void add_ui_action(std::string id, std::string title, std::function<void()> run,
        std::function<ActionStatus()> status = {}, std::string shortcut = {}, int view_group = -1) = 0;
    virtual void run_ui_action(std::string_view id) = 0;
    virtual void open_picker(std::string_view title, std::vector<StudioPickItem> items,
        std::function<void(std::string_view)> accept, std::function<void()> cancel = {},
        QuickPickPresentation presentation = QuickPickPresentation::Picker, std::string_view menu_anchor = {}) = 0;
    virtual void ask_ui(PromptQuestion question, std::function<void(const OperatorParams&)> accept) = 0;
    virtual void open_palette(std::string_view prefix = ">") = 0;
    virtual std::string document_title() const = 0;
    // The same title in English for browsers, which each choose their own language.
    virtual std::string shared_title() const = 0;
    virtual bool toolbar_enabled() const { return true; }
    virtual bool toolbar_item_visible(std::string_view id) const { (void)id; return true; }
    virtual bool in_zen_mode() const { return false; }
    virtual void exit_zen() {}
    virtual bool reader_open() const { return false; }
    virtual void notify_accessibility(std::string_view message, bool error) { (void)message; (void)error; }
    virtual void notify_message(std::string message, bool error = false, std::string action = {}) {
        (void)message;
        (void)error;
        (void)action;
    }
    virtual std::vector<StudioNotificationSummary> notification_history() const { return {}; }
    virtual void dock_floating_editor(std::string_view view) { (void)view; }
    virtual void enable_assistant() {}
    virtual StudioObjectTable* find_object_table(std::string_view id) { (void)id; return nullptr; }
    virtual StudioObjectTable& ensure_object_table() = 0;
};

} // namespace rmlui_visual
