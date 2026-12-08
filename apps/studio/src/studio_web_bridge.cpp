#include "studio_web_bridge.hpp"
#include "studio.hpp"

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/web_bridge.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr std::array<const char*, 25> exported_actions = {
    add_object_operator,
    delete_object_operator,
    rename_object_operator,
    set_color_operator,
    set_parent_operator,
    clear_parent_operator,
    "edit.undo",
    "edit.redo",
    select_all_action,
    clear_selection_action,
    add_sequence_operator,
    play_pause_action,
    stop_action,
    loop_action,
    next_frame_action,
    previous_frame_action,
    first_frame_action,
    last_frame_action,
    next_key_action,
    previous_key_action,
    key_transform_action,
    key_color_action,
    new_action,
    dismiss_alert_action,
    controls_action,
};

UiConfig build_studio_ui_config(const Studio& studio) {
    UiConfig config;
    config.schema_version = 1;
    config.title = "Studio";
    config.mode = UiDeploymentMode::Hybrid;
    config.theme.builtin = BuiltinTheme::Dark2026;

    auto& title = config.workbench.title_bar;
    title.visible = true;
    title.app_icon = "$(deployed_code)";
    title.title = "Studio";
    title.command_center = true;
    title.layout_controls = true;
    title.menus = {{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"},
        {"view", "View", "menubar.view"}};
    config.workbench.activity_bar_position = ActivityBarPosition::Hidden;
    config.workbench.side_bar_position = SideBarPosition::Left;
    config.workbench.panel_position = PanelPosition::Bottom;
    config.workbench.panel_alignment = PanelAlignment::FullWidth;
    config.workbench.layout_snapshot = studio.layout.serialize();

    config.containers = {
        {{outliner_view, ViewArea::PrimarySideBar, {outliner_view}, "Outliner", {}}, {}, true},
        {{properties_view, ViewArea::SecondarySideBar, {properties_view}, "Properties", {}}, {}, true},
        {{controls_view, ViewArea::SecondarySideBar, {controls_view}, "Controls", {}}, {}, true},
    };
    config.views = {
        {{outliner_view, ViewArea::PrimarySideBar, true, "Outliner"}, outliner_view},
        {{properties_view, ViewArea::SecondarySideBar, true, "Properties"}, properties_view},
        {{controls_view, ViewArea::SecondarySideBar, true, "Controls"}, controls_view},
        {{viewport_view, ViewArea::Editor, true, "Viewport"}, {}},
    };
    for (const char* id : exported_actions) {
        if (const auto info = studio.actions.describe(id)) config.actions.push_back(info->definition);
    }

    UiViewBinding outliner;
    outliner.kind = UiViewKind::Collection;
    outliner.title = "Outliner";
    config.view_bindings.emplace(outliner_view, std::move(outliner));

    UiViewBinding properties;
    properties.kind = UiViewKind::PropertyPanel;
    properties.title = "Properties";
    config.view_bindings.emplace(properties_view, std::move(properties));

    UiViewBinding controls;
    controls.kind = UiViewKind::Custom;
    controls.title = "Controls";
    config.view_bindings.emplace(controls_view, std::move(controls));

    UiViewBinding viewport;
    viewport.kind = UiViewKind::Viewport3D;
    viewport.title = "Viewport";
    config.view_bindings.emplace(viewport_view, std::move(viewport));

    return config;
}

ColorTheme build_active_theme(const Workbench& workbench) {
    ColorTheme theme;
    theme.label = "Studio";
    theme.type = workbench.theme_type();
    for (const auto& id : vscode_color_registry().ids()) {
        if (const auto color = workbench.theme_color(id)) theme.colors.emplace(id, *color);
    }
    return theme;
}

void handle_timeline_command(Studio& studio, const WebTimelineCommand& command) {
    if (command.command == "play") {
        studio.timeline.set_playing(true);
    } else if (command.command == "pause") {
        studio.timeline.set_playing(false);
    } else if (command.command == "stop") {
        studio.actions.invoke(stop_action);
    } else if (command.command == "toggleLoop") {
        studio.actions.invoke(loop_action);
    } else if (command.command == "seek" && command.time_flicks) {
        studio.timeline.seek(Time{*command.time_flicks}, false);
    } else if (command.command == "step") {
        const auto delta = command.frames.value_or(1);
        const auto steps = std::min<std::int64_t>(std::abs(delta), 1000);
        const char* action = delta >= 0 ? next_frame_action : previous_frame_action;
        for (std::int64_t i = 0; i < steps; ++i) studio.actions.invoke(action);
    } else if (command.command == "first") {
        studio.actions.invoke(first_frame_action);
    } else if (command.command == "last") {
        studio.actions.invoke(last_frame_action);
    } else if (command.command == "nextKey") {
        studio.actions.invoke(next_key_action);
    } else if (command.command == "previousKey") {
        studio.actions.invoke(previous_key_action);
    } else if (command.command == "keyTransform") {
        studio.actions.invoke(key_transform_action);
    } else if (command.command == "keyColor") {
        studio.actions.invoke(key_color_action);
    }
}

std::vector<UiStatusBarItemConfig> build_studio_status_bar(const Studio& studio) {
    std::vector<UiStatusBarItemConfig> items;
    UiStatusBarItemConfig last_op;
    last_op.id = "studio.last_operator";
    last_op.text = studio.undo.can_undo() ? "$(undo) " + std::string(studio.undo.undo_label()) : "No changes";
    if (studio.undo.can_undo()) {
        last_op.tooltip = "Undo";
        last_op.command = "edit.undo";
    }
    last_op.priority = 100;
    items.push_back(std::move(last_op));
    if (studio.file_operation != FileOperation::None) {
        UiStatusBarItemConfig job;
        job.id = "studio.file_job";
        job.text = studio.file_operation == FileOperation::Save ? "Saving…" : "Opening…";
        job.priority = 50;
        items.push_back(std::move(job));
    }
    if (!studio.alert.empty()) {
        UiStatusBarItemConfig alert_item;
        alert_item.id = "studio.alert";
        alert_item.text = "$(warning) " + studio.alert;
        alert_item.tooltip = "Dismiss";
        alert_item.command = dismiss_alert_action;
        alert_item.warning = true;
        alert_item.priority = 10;
        items.push_back(std::move(alert_item));
    }
    return items;
}

} // namespace

StudioWebBridge::StudioWebBridge(Studio& studio, const StudioWebBridgeOptions& options)
    : studio_(studio),
      host_(options.host),
      port_(options.port),
      static_dir_(options.static_dir),
      auth_token_(options.auth_token) {}

StudioWebBridge::~StudioWebBridge() { stop(); }

void StudioWebBridge::start() {
    WebBridgeOptions bridge_options;
    bridge_options.host = host_;
    bridge_options.port = port_;
    bridge_options.static_dir = static_dir_;
    bridge_options.auth_token = auth_token_;
    bridge_options.ui_config = build_studio_ui_config(studio_);

    SessionWebHooks hooks;
    hooks.on_wake = [this] {
        studio_.woken = true;
        glfwPostEmptyEvent();
    };
    hooks.outliner = [this] { return studio_.inspector.outliner(); };
    hooks.on_collection_interaction = [this](std::string_view view_id, std::string_view row_id, bool expand_toggle) {
        if (view_id == outliner_view && !expand_toggle && studio_.document.contains(row_id))
            studio_.selection.select(std::string(row_id));
    };
    hooks.timeline_state = [this] {
        return build_web_timeline_state(
            studio_.document, studio_.timeline.sequence(), studio_.timeline.transport());
    };
    hooks.on_timeline_command = [this](const WebTimelineCommand& command) {
        handle_timeline_command(studio_, command);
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
    theme_sheet_.clear();
    layout_snapshot_.clear();
}

std::uint16_t StudioWebBridge::port() const { return studio_.session.web_port(); }

void StudioWebBridge::poll() { studio_.session.poll_web(); }

void StudioWebBridge::sync() {
    auto* bridge = studio_.session.web_bridge();
    if (!bridge || !bridge->running()) return;

    if (studio_.theme_sheet != theme_sheet_) {
        const auto theme = build_active_theme(studio_.workbench);
        bridge->publish_theme(&theme);
        theme_sheet_ = studio_.theme_sheet;
    }

    if (auto layout = studio_.layout.serialize(); layout != layout_snapshot_) {
        if (!layout_snapshot_.empty()) bridge->publish_layout();
        layout_snapshot_ = std::move(layout);
    }

    studio_.session.sync_web();
}

} // namespace rmlui_visual
