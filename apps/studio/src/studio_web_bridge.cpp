#include "studio_web_bridge.hpp"
#include "studio.hpp"

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/web_bridge.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr std::array<const char*, 24> exported_actions = {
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
    };
    config.views = {
        {{outliner_view, ViewArea::PrimarySideBar, true, "Outliner"}, outliner_view},
        {{properties_view, ViewArea::SecondarySideBar, true, "Properties"}, properties_view},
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

UiPropertyKind convert_kind(PropertyKind kind) {
    switch (kind) {
    case PropertyKind::Text: return UiPropertyKind::Text;
    case PropertyKind::Integer: return UiPropertyKind::Integer;
    case PropertyKind::Real: return UiPropertyKind::Real;
    case PropertyKind::Boolean: return UiPropertyKind::Boolean;
    case PropertyKind::Choice: return UiPropertyKind::Choice;
    case PropertyKind::Vector: return UiPropertyKind::Vector;
    case PropertyKind::Color: return UiPropertyKind::Color;
    case PropertyKind::Time: return UiPropertyKind::Time;
    }
    return UiPropertyKind::Text;
}

UiPropertyKeyState convert_key_state(PropertyKeyState state) {
    switch (state) {
    case PropertyKeyState::None: return UiPropertyKeyState::None;
    case PropertyKeyState::Unkeyed: return UiPropertyKeyState::Unkeyed;
    case PropertyKeyState::Animated: return UiPropertyKeyState::Animated;
    case PropertyKeyState::Keyed: return UiPropertyKeyState::Keyed;
    }
    return UiPropertyKeyState::None;
}

std::vector<UiPropertyFieldConfig> convert_property_fields(const std::vector<PropertyField>& fields) {
    std::vector<UiPropertyFieldConfig> result;
    result.reserve(fields.size());
    for (const auto& field : fields) {
        UiPropertyFieldConfig out;
        out.id = field.id;
        out.label = field.label;
        out.kind = convert_kind(field.kind);
        out.draft = field.draft;
        out.placeholder = field.placeholder;
        out.key = convert_key_state(field.key);
        out.enabled = field.enabled;
        if (out.kind == UiPropertyKind::Boolean) {
            out.value_json = (field.draft == "true" || field.draft == "1") ? "true" : "false";
        }
        std::visit([&](const auto& range) {
            using T = std::decay_t<decltype(range)>;
            if constexpr (std::is_same_v<T, IntegerPropertyRange>) {
                out.min_value = static_cast<double>(range.minimum);
                out.max_value = static_cast<double>(range.maximum);
            } else if constexpr (std::is_same_v<T, SettingRange>) {
                out.min_value = range.minimum;
                out.max_value = range.maximum;
            }
        }, field.range);
        for (const auto& choice : field.choices) out.choices.push_back({choice.value, choice.label});
        for (const auto& component : field.components) {
            out.components.push_back({component.suffix, component.label, component.draft, component.placeholder,
                convert_key_state(component.key)});
        }
        result.push_back(std::move(out));
    }
    return result;
}

std::optional<std::array<double, 3>> parse_vec3_json(std::string_view text) {
    std::size_t pos = text.find('[');
    if (pos == std::string_view::npos) return std::nullopt;
    ++pos;
    std::array<double, 3> out{};
    for (std::size_t i = 0; i < 3; ++i) {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t' || text[pos] == ',')) ++pos;
        if (pos >= text.size()) return std::nullopt;
        const auto* begin = text.data() + pos;
        const auto* end = text.data() + text.size();
        double val = 0;
        const auto parsed = std::from_chars(begin, end, val);
        if (parsed.ec != std::errc{} || !std::isfinite(val)) return std::nullopt;
        out[i] = val;
        pos = static_cast<std::size_t>(parsed.ptr - text.data());
    }
    return out;
}

void handle_property_change(Studio& studio, std::string_view view_id, std::string_view field_id,
        std::string_view value_json, std::string_view draft) {
    if (view_id != properties_view) return;
    constexpr std::string_view key_suffix = "-key";
    if (field_id.size() > key_suffix.size() &&
            field_id.compare(field_id.size() - key_suffix.size(), key_suffix.size(), key_suffix) == 0) {
        key_property_field(studio.operators, studio.evaluated, studio.selection, field_id, studio.context.translate,
            studio.context.types);
        return;
    }
    if (field_id == "inspector-location" || field_id == "inspector-rotation" || field_id == "inspector-scale") {
        if (const auto vec = parse_vec3_json(value_json)) {
            const char* suffixes[3] = {"-x", "-y", "-z"};
            for (std::size_t i = 0; i < 3; ++i) {
                commit_property(studio.operators, studio.evaluated, studio.selection,
                    std::string(field_id) + suffixes[i], std::to_string((*vec)[i]), studio.context.translate,
                    studio.context.types);
            }
            return;
        }
    }
    commit_property(studio.operators, studio.evaluated, studio.selection, field_id, draft, studio.context.translate,
        studio.context.types);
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

template <typename T>
const T* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<T>(value) : nullptr;
}

WebTimelineState build_timeline_state(const Studio& studio) {
    WebTimelineState state;
    state.sequence_id = studio.timeline.sequence();
    const auto& transport = studio.timeline.transport();
    state.time_flicks = transport.playhead().flicks;
    state.playing = transport.playing();
    state.loop = transport.loop();
    if (const auto& range = transport.range()) {
        state.start_flicks = range->start.flicks;
        state.duration_flicks = range->duration.flicks;
        state.rate_numerator = range->rate.numerator;
        state.rate_denominator = range->rate.denominator;
    }
    const auto& document = studio.document;
    if (!state.sequence_id.empty() && document.contains(state.sequence_id)) {
        for (const auto& track_id : document.children(state.sequence_id)) {
            if (document.type(track_id) != track_type) continue;
            const auto* kind = stored<std::string>(document, track_id, kind_property);
            if (kind && *kind != animation_track_kind) continue;
            const auto* muted = stored<bool>(document, track_id, mute_property);
            if (muted && *muted) continue;
            for (const auto& clip_id : document.children(track_id)) {
                if (document.type(clip_id) != clip_type) continue;
                const auto* start = stored<Time>(document, clip_id, start_property);
                const auto* duration = stored<Time>(document, clip_id, duration_property);
                if (!start || !duration || duration->flicks <= 0 || !within_time_limit(*start) ||
                        !within_time_limit(*duration) || !within_time_limit(*start + *duration))
                    continue;
                const auto* offset = stored<Time>(document, clip_id, offset_property);
                const std::int64_t clip_offset = offset && within_time_limit(*offset) ? offset->flicks : 0;
                const std::int64_t clip_end = start->flicks + duration->flicks;
                for (const auto& channel_id : document.children(clip_id)) {
                    if (document.type(channel_id) != channel_type) continue;
                    for (const auto& key_id : document.children(channel_id)) {
                        if (document.type(key_id) != key_type) continue;
                        const auto* key_time = stored<Time>(document, key_id, time_property);
                        if (!key_time || !within_time_limit(*key_time)) continue;
                        const std::int64_t seq_time = key_time->flicks - clip_offset + start->flicks;
                        if (seq_time >= start->flicks && seq_time < clip_end)
                            state.key_times_flicks.push_back(seq_time);
                    }
                }
            }
        }
        std::sort(state.key_times_flicks.begin(), state.key_times_flicks.end());
        state.key_times_flicks.erase(std::unique(state.key_times_flicks.begin(), state.key_times_flicks.end()),
            state.key_times_flicks.end());
    }
    return state;
}

}

StudioWebBridge::StudioWebBridge(Studio& studio, const StudioWebBridgeOptions& options) : studio_(studio) {
    WebBridgeOptions bridge_options;
    bridge_options.host = options.host;
    bridge_options.port = options.port;
    bridge_options.static_dir = options.static_dir;
    bridge_options.auth_token = options.auth_token;
    bridge_options.ui_config = build_studio_ui_config(studio);

    WebBridgeHost host;
    host.document = &studio.document;
    host.undo = &studio.undo;
    host.operators = &studio.operators;
    host.actions = &studio.actions;
    host.layout = &studio.layout;
    host.evaluated = &studio.evaluated;
    host.on_wake = [&studio] {
        studio.woken = true;
        glfwPostEmptyEvent();
    };
    host.on_selection_change = [&studio](const WebSelectionState& next) {
        std::vector<std::string> valid;
        valid.reserve(next.objects.size());
        for (const auto& id : next.objects)
            if (studio.document.contains(id)) valid.push_back(id);
        std::string primary = studio.document.contains(next.primary) ? next.primary : std::string();
        studio.selection.replace(std::move(valid), std::move(primary));
    };
    host.on_collection_interaction = [&studio](std::string_view view_id, std::string_view row_id,
            bool expand_toggle) {
        if (view_id == outliner_view && !expand_toggle && studio.document.contains(row_id))
            studio.selection.select(std::string(row_id));
    };
    host.on_property_change = [&studio](std::string_view view_id, std::string_view field_id,
            std::string_view value_json, std::string_view draft) {
        handle_property_change(studio, view_id, field_id, value_json, draft);
    };
    host.on_timeline_command = [&studio](const WebTimelineCommand& command) {
        handle_timeline_command(studio, command);
    };
    host.on_http_request = [](const WebHttpRequest& req) -> std::optional<WebHttpResponse> {
        if ((req.method == "GET" || req.method == "HEAD") && req.path == "/schema.json") {
            WebHttpResponse res;
            res.status = 200;
            res.content_type = "application/json; charset=utf-8";
            res.headers["Cache-Control"] = "no-store";
            const std::string body = canonical_scene_schema_json();
            res.body.assign(body.begin(), body.end());
            return res;
        }
        return std::nullopt;
    };
    host.on_stream_override = [&studio](std::string_view object, std::string_view property,
            std::optional<DocumentValue> value) {
        if (!value) {
            if (object.empty()) studio.clear_all_stream_overrides();
            else if (property.empty()) studio.clear_stream_overrides(object);
            else studio.clear_stream_override(object, property);
        } else {
            studio.set_stream_override(object, property, std::move(*value));
        }
        studio.woken = true;
        glfwPostEmptyEvent();
    };

    bridge_ = std::make_unique<WebBridge>(std::move(bridge_options), std::move(host));
}

StudioWebBridge::~StudioWebBridge() { stop(); }

void StudioWebBridge::start() {
    std::string error;
    if (!bridge_->start(&error)) throw std::runtime_error(error);
}

void StudioWebBridge::stop() {
    if (bridge_) bridge_->stop();
}

std::uint16_t StudioWebBridge::port() const { return bridge_ ? bridge_->port() : 0; }

void StudioWebBridge::poll() {
    if (bridge_) bridge_->poll();
}

void StudioWebBridge::sync() {
    if (!bridge_ || !bridge_->running()) return;

    if (studio_.theme_sheet != theme_sheet_) {
        const auto theme = build_active_theme(studio_.workbench);
        bridge_->publish_theme(&theme);
        theme_sheet_ = studio_.theme_sheet;
    }

    if (auto layout = studio_.layout.serialize(); layout != layout_snapshot_) {
        if (!layout_snapshot_.empty()) bridge_->publish_layout();
        layout_snapshot_ = std::move(layout);
    }

    const auto outliner = studio_.inspector.outliner();
    if (outliner && outliner != outliner_snapshot_) {
        bridge_->publish_collection(*outliner);
        outliner_snapshot_ = outliner;
    }

    if (const auto rev = studio_.selection.revision(); !selection_synced_ || rev != selection_revision_) {
        bridge_->publish_selection({std::string(studio_.selection.primary()), studio_.selection.objects()});
        selection_synced_ = true;
        selection_revision_ = rev;
    }

    if (const auto rev = studio_.evaluated.revision(); rev != evaluated_revision_) {
        bridge_->publish_evaluated();
        evaluated_revision_ = rev;
    }

    if (studio_.stream_revision != stream_revision_) {
        bridge_->publish_stream_frame(studio_.stream_revision, studio_.stream_overrides);
        stream_revision_ = studio_.stream_revision;
    }

    const auto sel_rev = studio_.selection.revision();
    const auto eval_rev = studio_.evaluated.revision();
    const auto type_rev = studio_.types.revision();
    if (!properties_synced_ || sel_rev != property_selection_revision_ ||
            eval_rev != property_evaluated_revision_ || type_rev != property_types_revision_) {
        const auto fields = property_fields(studio_.evaluated, studio_.selection, studio_.context.translate,
            studio_.context.types);
        bridge_->publish_property_panel(properties_view, convert_property_fields(fields));
        properties_synced_ = true;
        property_selection_revision_ = sel_rev;
        property_evaluated_revision_ = eval_rev;
        property_types_revision_ = type_rev;
    }

    const auto tl = build_timeline_state(studio_);
    const auto doc_rev = studio_.document.revision();
    if (!timeline_synced_ || tl.sequence_id != timeline_sequence_ || tl.time_flicks != timeline_time_ ||
            tl.start_flicks != timeline_start_ || tl.duration_flicks != timeline_duration_ ||
            tl.rate_numerator != timeline_rate_num_ || tl.rate_denominator != timeline_rate_den_ ||
            tl.playing != timeline_playing_ || tl.loop != timeline_loop_ ||
            doc_rev != timeline_doc_revision_) {
        bridge_->publish_timeline(tl);
        timeline_synced_ = true;
        timeline_sequence_ = tl.sequence_id;
        timeline_time_ = tl.time_flicks;
        timeline_start_ = tl.start_flicks;
        timeline_duration_ = tl.duration_flicks;
        timeline_rate_num_ = tl.rate_numerator;
        timeline_rate_den_ = tl.rate_denominator;
        timeline_playing_ = tl.playing;
        timeline_loop_ = tl.loop;
        timeline_doc_revision_ = doc_rev;
    }

    const auto undo_state = studio_.undo.state();
    const auto file_op = static_cast<int>(studio_.file_operation);
    if (!status_synced_ || undo_state != status_undo_state_ || studio_.alert != status_alert_ ||
            file_op != status_file_operation_) {
        std::vector<UiStatusBarItemConfig> items;
        UiStatusBarItemConfig last_op;
        last_op.id = "studio.last_operator";
        last_op.text = studio_.undo.can_undo() ? "$(undo) " + std::string(studio_.undo.undo_label()) : "No changes";
        if (studio_.undo.can_undo()) {
            last_op.tooltip = "Undo";
            last_op.command = "edit.undo";
        }
        last_op.priority = 100;
        items.push_back(std::move(last_op));
        if (studio_.file_operation != FileOperation::None) {
            UiStatusBarItemConfig job;
            job.id = "studio.file_job";
            job.text = studio_.file_operation == FileOperation::Save ? "Saving…" : "Opening…";
            job.priority = 50;
            items.push_back(std::move(job));
        }
        if (!studio_.alert.empty()) {
            UiStatusBarItemConfig alert_item;
            alert_item.id = "studio.alert";
            alert_item.text = "$(warning) " + studio_.alert;
            alert_item.tooltip = "Dismiss";
            alert_item.command = dismiss_alert_action;
            alert_item.warning = true;
            alert_item.priority = 10;
            items.push_back(std::move(alert_item));
        }
        bridge_->publish_status_bar(items);
        status_synced_ = true;
        status_undo_state_ = undo_state;
        status_alert_ = studio_.alert;
        status_file_operation_ = file_op;
    }
}

}
