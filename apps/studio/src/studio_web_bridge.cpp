#include "studio_web_bridge.hpp"
#include "studio_host.hpp"
#include "studio_search.hpp"

#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/web_bridge.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

struct StudioAction {
    const char* id;
    int toolbar_order = -1;
};

// Rename and Set Color require arguments supplied by a native-only prompt.
constexpr StudioAction exported_actions[] = {
    {add_object_operator, 0},
    {delete_object_operator},
    {set_parent_operator},
    {clear_parent_operator},
    {undo_action, 1},
    {redo_action, 2},
    {select_all_action},
    {clear_selection_action},
    {add_sequence_operator},
    {play_pause_action},
    {stop_action},
    {loop_action},
    {next_frame_action},
    {previous_frame_action},
    {first_frame_action},
    {last_frame_action},
    {next_key_action},
    {previous_key_action},
    {key_transform_action},
    {key_color_action},
    {new_action},
    {dismiss_alert_action},
    {timeline_action},
    {controls_action},
    {studio_search::center_action},
};

// Browsers translate for themselves, so everything the bridge sends is English.
UiConfig build_studio_ui_config(const StudioHost& studio, bool share_agent) {
    UiConfig config;
    config.schema_version = 1;
    config.title = "Studio";
    config.mode = UiDeploymentMode::Hybrid;
    config.theme.type = studio.workbench.theme_type();
    if (!studio.frame.contrast)
        config.theme.builtin = find_builtin_color_theme(studio.preferences.value(theme_setting));

    auto& title = config.workbench.title_bar;
    title.visible = true;
    title.app_icon = "$(deployed_code)";
    title.title = "Studio";
    title.command_center = true;
    title.layout_controls = true;
    title.menus = {{"file", message("File"), "menubar.file"}, {"edit", message("Edit"), "menubar.edit"},
        {"view", message("View"), "menubar.view"}};
    config.workbench.activity_bar_position = ActivityBarPosition::Hidden;
    config.workbench.side_bar_position = SideBarPosition::Left;
    config.workbench.panel_position = PanelPosition::Bottom;
    config.workbench.panel_alignment = PanelAlignment::FullWidth;
    config.workbench.layout_snapshot = studio.layout.serialize();
    config.workbench.editor_toolbar = true;

    config.containers = {
        {{outliner_view, ViewArea::PrimarySideBar, {outliner_view}, message("Outliner"), {}}, {}, true},
        {{properties_view, ViewArea::SecondarySideBar, {properties_view}, message("Properties"), {}}, {}, true},
        {{controls_view, ViewArea::SecondarySideBar, {controls_view}, message("Controls"), {}}, {}, true},
        {{timeline_view, ViewArea::Panel, {timeline_view}, message("Timeline"), {}}, {}, false},
    };
    config.views = {
        {{outliner_view, ViewArea::PrimarySideBar, true, message("Outliner")}, outliner_view},
        {{properties_view, ViewArea::SecondarySideBar, true, message("Properties")}, properties_view},
        {{controls_view, ViewArea::SecondarySideBar, true, message("Controls")}, controls_view},
        {{timeline_view, ViewArea::Panel, true, message("Timeline")}, timeline_view},
        {{viewport_view, ViewArea::Editor, true, message("Viewport")}, {}},
    };
    config.actions.reserve(std::size(exported_actions) + share_agent);
    for (const auto& action : exported_actions) {
        auto info = studio.actions.describe(action.id);
        if (!info) continue;
        auto& placements = info->definition.placements;
        if (action.toolbar_order >= 0 && std::none_of(placements.begin(), placements.end(),
                [](const ActionPlacement& placement) { return placement.surface == "toolbar"; }))
            placements.push_back({"toolbar", 0, action.toolbar_order});
        config.actions.push_back(std::move(info->definition));
    }

    if (share_agent) {
        config.containers.push_back({{agent_view, ViewArea::SecondarySideBar, {agent_view}, message("Assistant"),
            {false, true}}, {}, false});
        config.views.push_back({{agent_view, ViewArea::SecondarySideBar, false, message("Assistant"), {}, true},
            agent_view});
        config.view_bindings.emplace(agent_view, UiViewBinding{UiViewKind::Custom, message("Assistant")});
        // The browser toggles its own pane. This command must not be added to the native action allowlist.
        config.actions.push_back(studio.actions.describe(agent_toggle_action)->definition);
    }
    // The web workbench uses View group 2 for panel positions, unlike the native menu.
    for (auto& action : config.actions) {
        if (action.id != timeline_action && action.id != controls_action && action.id != agent_toggle_action) continue;
        for (auto& placement : action.placements)
            if (placement.surface == "menubar.view") placement.group = 5;
    }

    UiViewBinding outliner;
    outliner.kind = UiViewKind::Collection;
    outliner.title = message("Outliner");
    config.view_bindings.emplace(outliner_view, std::move(outliner));

    UiViewBinding properties;
    properties.kind = UiViewKind::PropertyPanel;
    properties.title = message("Properties");
    config.view_bindings.emplace(properties_view, std::move(properties));

    UiViewBinding controls;
    controls.kind = UiViewKind::Custom;
    controls.title = message("Controls");
    config.view_bindings.emplace(controls_view, std::move(controls));

    UiViewBinding timeline;
    timeline.kind = UiViewKind::Custom;
    timeline.title = message("Timeline");
    config.view_bindings.emplace(timeline_view, std::move(timeline));

    UiViewBinding viewport;
    viewport.kind = UiViewKind::Viewport3D;
    viewport.title = message("Viewport");
    config.view_bindings.emplace(viewport_view, std::move(viewport));

    return config;
}

std::vector<UiStatusBarItemConfig> build_studio_status_bar(const StudioHost& studio) {
    std::vector<UiStatusBarItemConfig> items;
    UiStatusBarItemConfig last_op;
    last_op.id = "studio.last_operator";
    if (studio.undo.can_undo()) {
        last_op.text = studio.undo.undo_label();
        last_op.tooltip = message("Undo");
        last_op.command = undo_action;
    } else {
        last_op.text = message("No changes");
    }
    last_op.priority = 100;
    items.push_back(std::move(last_op));
    if (studio.file_operation != FileOperation::None) {
        UiStatusBarItemConfig job;
        job.id = "studio.file_job";
        job.text = studio.file_operation == FileOperation::Save ? message("Saving…") : message("Opening…");
        job.priority = 50;
        items.push_back(std::move(job));
    }
    if (!studio.alert.empty()) {
        UiStatusBarItemConfig alert_item;
        alert_item.id = "studio.alert";
        // File errors can contain an absolute path and OS details meant only for the local user.
        alert_item.text = studio.alert == studio.file_alert ?
            message("$(warning) Project file operation failed. See the host for details.") :
            "$(warning) " + escape_icons(studio.alert);
        alert_item.tooltip = message("Dismiss");
        alert_item.command = dismiss_alert_action;
        alert_item.warning = true;
        alert_item.priority = 10;
        items.push_back(std::move(alert_item));
    }
    return items;
}

} // namespace

// A live theme message changes the browser's color selection. Native typography, density and motion don't.
bool update_studio_web_theme(ColorTheme& published, const Workbench& workbench) {
    bool changed = published.label != workbench.theme_label() || published.type != workbench.theme_type();
    if (changed) {
        published.label = workbench.theme_label();
        published.type = workbench.theme_type();
    }
    static const auto ids = vscode_color_registry().ids();
    for (const auto& id : ids) {
        const auto color = workbench.theme_color(id);
        auto found = published.colors.find(id);
        if (!color) {
            if (found == published.colors.end()) continue;
            published.colors.erase(found);
        } else if (found == published.colors.end()) {
            published.colors.emplace(id, *color);
        } else {
            if (found->second == *color) continue;
            found->second = *color;
        }
        changed = true;
    }
    return changed;
}

StudioWebBridge::StudioWebBridge(StudioHost& studio, const StudioWebBridgeOptions& options)
    : studio_(studio),
      host_(options.host),
      port_(options.port),
      static_dir_(options.static_dir),
      auth_token_(options.auth_token),
      share_agent_(options.share_agent),
      share_agent_tools_(options.share_agent_tools) {}

StudioWebBridge::~StudioWebBridge() { stop(); }

void StudioWebBridge::start() {
    WebBridgeOptions bridge_options;
    bridge_options.host = host_;
    bridge_options.port = port_;
    bridge_options.static_dir = static_dir_;
    bridge_options.auth_token = auth_token_;
    if (share_agent_) {
        if (auth_token_.empty()) throw std::invalid_argument("Sharing Assistant requires a web token");
        studio_.enable_assistant();
    }
    bridge_options.ui_config = build_studio_ui_config(studio_, share_agent_);
    // Registering a local window or preferences command must not make it callable from a remote frontend.
    bridge_options.allow_action = [](std::string_view id) {
        return std::any_of(std::begin(exported_actions), std::end(exported_actions),
            [id](const StudioAction& action) { return id == action.id; });
    };

    SessionWebHooks hooks;
    hooks.share_agent = share_agent_;
    hooks.share_agent_tools = share_agent_tools_;
    hooks.on_wake = [this] {
        studio_.woken = true;
        glfwPostEmptyEvent();
    };
    hooks.outliner = [this] { return studio_.inspector.outliner(); };
    hooks.on_collection_interaction = [this](std::string_view view_id, std::string_view row_id, bool expand_toggle) {
        if (view_id == outliner_view && !expand_toggle && studio_.document.contains(row_id))
            studio_.selection.select(std::string(row_id));
    };
    hooks.timeline_controller = &studio_.timeline.controller();
    hooks.update_public_context_keys = [this](ContextKeyService& keys) {
        const auto revision = keys.revision();
        keys.set("workbench.documentModified", studio_.undo.modified());
        // Save As can change the display name without moving the undo cursor.
        const bool renamed = title_path_ != studio_.path;
        if (renamed) title_path_ = studio_.path;
        if (renamed || keys.revision() != revision)
            keys.set("workbench.documentTitle", ContextValue{studio_.shared_title()});
    };
    hooks.status_bar = [this] { return build_studio_status_bar(studio_); };
    hooks.on_stream_change = [this] {
        studio_.viewport.set_stream_overrides(
            &studio_.session.stream_overrides(), studio_.session.stream_revision());
        studio_.inspector.set_stream_overrides(
            &studio_.session.stream_overrides(), studio_.session.stream_revision());
        studio_.woken = true;
        glfwPostEmptyEvent();
    };

    std::string error;
    if (!studio_.session.start_web(std::move(bridge_options), std::move(hooks), &error))
        throw std::runtime_error(error);
}

void StudioWebBridge::stop() {
    studio_.session.stop_web();
    published_theme_ = {};
    title_path_.clear();
    search_published_ = false;
}

std::uint16_t StudioWebBridge::port() const { return studio_.session.web_port(); }

void StudioWebBridge::poll() { studio_.session.poll_web(); }

bool StudioWebBridge::request_new(bool (*prepare)(StudioHost&), void (*create)(StudioHost&)) {
    auto* bridge = studio_.session.web_bridge();
    if (!bridge || !bridge->current_client()) return false;

    const auto ready = [this, bridge, prepare] {
        if (prepare(studio_)) return true;
        bridge->request_dialog({new_action, DialogKind::Info, message("New Document"),
            message("Finish the current edit or file operation in Studio, then try again.")});
        return false;
    };
    if (!studio_.undo.modified()) {
        if (!ready()) return true;
        if (!studio_.undo.modified()) {
            create(studio_);
            return true;
        }
    }

    DialogState question{new_action, DialogKind::Confirm, message("New Document"),
        message("Discard all unsaved changes to the shared document and start a new one? This cannot be undone.")};
    question.actions = {{"cancel", message("Cancel"), true, false}, {"discard", message("Discard"), false, true}};
    const auto unchanged = [this, generation = studio_.generation, revision = studio_.document.revision(),
            state = studio_.undo.state()] {
        return studio_.generation == generation && studio_.document.revision() == revision &&
            studio_.undo.state() == state && studio_.undo.modified();
    };
    bridge->request_dialog(std::move(question), [this, ready, unchanged, create](const DialogResponse& response) {
        if (response.cancelled || response.action_id != "discard") return;
        // Preparing can itself commit a queued timeline edit. It was not part of the question.
        if (unchanged() && ready() && unchanged()) create(studio_);
    });
    return true;
}

void StudioWebBridge::sync(bool style_changed) {
    auto* bridge = studio_.session.web_bridge();
    if (!bridge || !bridge->running()) return;

    const auto& workbench = studio_.workbench;
    if ((style_changed || published_theme_.type != workbench.theme_type() ||
            published_theme_.label != workbench.theme_label()) && update_studio_web_theme(published_theme_, workbench))
        bridge->publish_theme(&published_theme_);

    bridge->sync_layout();

    if (!search_published_ || search_revision_ != studio_.document.revision() ||
            search_types_ != studio_.types.revision() || search_generation_ != studio_.generation) {
        CollectionSnapshot objects;
        objects.id = studio_search::objects_id;
        objects.label = message("Objects");
        objects.scope = studio_search::scope(studio_);
        studio_search::objects(studio_, [&](const CommandContribution& result) {
            auto& row = objects.rows.emplace_back();
            row.id = result.id;
            row.title = result.title;
            row.detail = std::string(result.category) + " · " + std::string(result.detail);
        });
        objects.state = objects.rows.empty() ? CollectionState::Empty : CollectionState::Ready;
        bridge->publish_collection(objects);
        search_published_ = true;
        search_revision_ = studio_.document.revision();
        search_types_ = studio_.types.revision();
        search_generation_ = studio_.generation;
    }
    bridge->publish_action_states();
    studio_.session.sync_web();
}

} // namespace rmlui_visual
