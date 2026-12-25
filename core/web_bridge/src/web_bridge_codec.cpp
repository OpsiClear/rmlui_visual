#include "web_bridge_codec.hpp"

#include "http_ws_server.hpp"
#include "web_bridge_http.hpp"

#include <rmlui_visual/detail/ui_config_json.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/grid.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/protocol_contract.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace rmlui_visual {
namespace web_bridge_detail {
namespace {

// Build DOM in a single pass while enforcing the MessagePack nesting cap.
struct BoundedJsonBuilder final : nlohmann::json_sax<Json> {
    struct Frame {
        Json node;
        std::string key;
        bool has_key = false;
    };
    static constexpr std::size_t max_depth = 64;
    static constexpr std::size_t max_reserve = 65536;

    std::vector<Frame> stack;
    Json root;
    std::string pending_key;
    bool has_pending_key = false;
    bool failed = false;

    bool push_value(Json value) {
        if (stack.empty()) {
            root = std::move(value);
            return true;
        }
        auto& top = stack.back();
        if (top.has_key) {
            top.node[std::move(top.key)] = std::move(value);
            top.has_key = false;
        } else {
            top.node.push_back(std::move(value));
        }
        return true;
    }

    bool null() override { return push_value(nullptr); }
    bool boolean(bool value) override { return push_value(value); }
    bool number_integer(number_integer_t value) override { return push_value(value); }
    bool number_unsigned(number_unsigned_t value) override { return push_value(value); }
    bool number_float(number_float_t value, const string_t&) override { return push_value(value); }
    bool string(string_t& value) override { return push_value(std::move(value)); }
    bool binary(binary_t& value) override { return push_value(Json::binary(std::move(value))); }
    bool start_object(std::size_t) override {
        if (stack.size() >= max_depth) {
            failed = true;
            return false;
        }
        stack.push_back({Json::object(), std::move(pending_key), std::exchange(has_pending_key, false)});
        return true;
    }
    bool key(string_t& value) override {
        if (stack.empty()) {
            failed = true;
            return false;
        }
        stack.back().key = std::move(value);
        stack.back().has_key = true;
        return true;
    }
    bool end_object() override {
        if (stack.empty()) {
            failed = true;
            return false;
        }
        auto finished = std::move(stack.back());
        stack.pop_back();
        if (stack.empty()) {
            root = std::move(finished.node);
            return true;
        }
        auto& parent = stack.back();
        if (parent.has_key) {
            parent.node[std::move(parent.key)] = std::move(finished.node);
            parent.has_key = false;
        } else {
            parent.node.push_back(std::move(finished.node));
        }
        return true;
    }
    bool start_array(std::size_t size) override {
        if (stack.size() >= max_depth) {
            failed = true;
            return false;
        }
        Json arr = Json::array();
        if (size != std::size_t(-1) && size <= max_reserve) {
            arr.get_ref<Json::array_t&>().reserve(size);
        }
        stack.push_back({std::move(arr), std::move(pending_key), std::exchange(has_pending_key, false)});
        return true;
    }
    bool end_array() override { return end_object(); }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
        failed = true;
        return false;
    }
};

} // namespace

Json decode_msgpack(const Bytes& bytes) {
    BoundedJsonBuilder builder;
    if (!Json::sax_parse(bytes, &builder, Json::input_format_t::msgpack) || builder.failed ||
            !builder.stack.empty()) {
        return Json();
    }
    return std::move(builder.root);
}

std::string agent_tool_json(const Json& message) {
    try {
        return message.dump();
    } catch (const Json::type_error&) {
        // A MessagePack string can contain invalid UTF-8. Preserve routing so the host can fail a malformed result.
        if (message.at("op") != "result") throw;
        return Json{{"type", protocol::msg_workbench_agent_tool}, {"op", "result"}, {"id", message.at("id")},
            {"callId", message.at("callId")}}.dump();
    }
}

Json vec3_json(const Vec3& value) {
    return Json::array({value.x, value.y, value.z});
}

Json value_json(const DocumentValue& value, BlobStore* store) {
    return std::visit([store](const auto& v) -> Json {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::int64_t>) return {{"$type", "int"}, {"value", v}};
        else if constexpr (std::is_same_v<T, Vec3>) return {{"$type", "vec3"}, {"value", vec3_json(v)}};
        else if constexpr (std::is_same_v<T, Transform>)
            return {{"$type", "transform"}, {"translation", vec3_json(v.translation)},
                {"rotation", vec3_json(v.rotation_degrees)}, {"scale", vec3_json(v.scale)}};
        else if constexpr (std::is_same_v<T, DocumentColor>) return {{"$type", "color"}, {"value", format_color(v)}};
        else if constexpr (std::is_same_v<T, Ref>) return {{"$type", "ref"}, {"id", v.id}};
        else if constexpr (std::is_same_v<T, Time>) return {{"$type", "time"}, {"flicks", v.flicks}};
        else if constexpr (std::is_same_v<T, Blob>) {
            if (store) store->index_doc_blob(v);
            Json out = {
                {"$type", "blob"},
                {"hash", v.hash},
                {"dtype", std::string(blob_dtype_name(v.dtype))},
                {"shape", v.shape},
                {"byteSize", v.byte_size()},
            };
            if (!v.mime.empty()) out["mime"] = v.mime;
            return out;
        }
        else return v;
    }, value);
}

DocumentValue read_value(const Json& value, std::optional<ParameterType> expected, BlobStore* store) {
    return operator_json::read_value(value, expected, [store](const Json& blob_json, BlobDType dtype,
            std::vector<std::uint64_t> shape, std::string mime) {
        if (const auto data_it = blob_json.find("data"); data_it != blob_json.end() && !data_it->is_null()) {
            if (!data_it->is_binary()) throw std::invalid_argument("Expected MessagePack binary blob data");
            const auto& bin = data_it->get_binary();
            Blob blob = Blob::from_bytes(Bytes(bin.begin(), bin.end()), dtype, std::move(shape), std::move(mime));
            if (store) store->index_doc_blob(blob);
            return blob;
        }
        if (!store) throw std::invalid_argument("Missing blob store");
        const auto& hash = blob_json.at("hash").get_ref<const std::string&>();
        const auto found = store->find(hash);
        if (!found) throw std::invalid_argument("Unknown blob hash");
        return Blob::from_shared_verified(found->data, hash, dtype, std::move(shape), std::move(mime));
    });
}

OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description,
        BlobStore* store) {
    return operator_json::read_params(message, description, [store](const Json& value, std::optional<ParameterType> type) {
        return read_value(value, type, store);
    });
}

std::optional<std::string_view> command_editor(const Json& message) {
    const auto target = message.find("editorId");
    if (target == message.end()) return std::string_view{};
    if (!target->is_string()) return std::nullopt;
    return target->get_ref<const std::string&>();
}

ActionContext read_context(const Json& message) {
    const auto context = message.find("context");
    if (context == message.end()) return {};
    return {context->value("view", ""), context->value("scope", ""), context->value("item", ""),
        context->value("documentScope", ""), context->value("documentItem", "")};
}

Json object_json(const Document& document, const std::string& id, BlobStore* store) {
    auto properties = Json::object();
    for (const auto& [name, value] : document.properties(id)) properties[name] = value_json(value, store);
    return {{"id", id}, {"type", document.type(id)}, {"parent", document.parent(id)},
        {"children", document.children(id)}, {"properties", std::move(properties)}};
}

Json objects_json(const Document& document, BlobStore* store) {
    auto objects = Json::object();
    for (const auto& id : document.preorder()) objects[id] = object_json(document, id, store);
    return objects;
}

Json document_snapshot(const Document& document, BlobStore* store) {
    return {{"type", protocol::msg_document_snapshot}, {"revision", document.revision()}, {"roots", document.roots()},
        {"objects", objects_json(document, store)}};
}

Json layout_snapshot(std::string snapshot, std::string_view request_id) {
    Json message = {{"type", protocol::msg_layout_snapshot}, {"snapshot", std::move(snapshot)}};
    if (!request_id.empty()) message["requestId"] = request_id;
    return message;
}

Json action_states_json(const ActionRegistry& actions, const ActionContext& context,
        const std::function<bool(std::string_view)>& allow_action) {
    auto states = Json::object();
    for (const auto& entry : actions.all_actions(context)) {
        if (allow_action && !allow_action(entry.definition.id)) continue;
        Json item = {
            {"visible", entry.status.visible},
            {"enabled", entry.status.enabled},
            {"checked", entry.status.checked},
        };
        if (!entry.status.disabled_reason.empty()) item["disabledReason"] = entry.status.disabled_reason;
        states[entry.definition.id] = std::move(item);
    }
    return {{"type", protocol::msg_action_state_snapshot}, {"states", std::move(states)}};
}

Json context_keys_json(const ContextKeyService& keys) {
    auto out = Json::object();
    for (const auto& [key, val] : keys.flatten()) {
        std::visit([&](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, double>) {
                if (std::isfinite(v)) out[key] = v;
            } else {
                out[key] = v;
            }
        }, val);
    }
    return {{"type", protocol::msg_context_keys_snapshot}, {"keys", std::move(out)}};
}

const char* theme_type(ColorThemeType type) {
    switch (type) {
    case ColorThemeType::Light: return "light";
    case ColorThemeType::HighContrastDark: return "hc";
    case ColorThemeType::HighContrastLight: return "hcLight";
    default: return "dark";
    }
}

Json theme_colors(const ResolvedColors& colors) {
    auto result = Json::object();
    for (const auto& [id, color] : colors) result[id] = css_color(color);
    return result;
}

void set_theme_tokens(Json& message, const ColorTheme& theme, const ColorCustomizations& customizations) {
    auto& tokens = message["theme"];
    tokens["name"] = theme.label;
    tokens["type"] = theme_type(theme.type);
    tokens["colors"] = theme_colors(theme.colors);
    auto overrides = Json::object();
    for (const auto& [id, color] : customizations) overrides[id] = color ? Json(css_color(*color)) : Json(nullptr);
    message["customizations"] = std::move(overrides);
}

Json selection_json(const WebSelectionState& selection) {
    return {{"type", protocol::msg_selection_snapshot}, {"primary", selection.primary}, {"objects", selection.objects}};
}

Json timeline_json(const WebTimelineState& timeline) {
    Json message = {{"type", protocol::msg_timeline_state}, {"sequenceId", timeline.sequence_id},
        {"timeFlicks", timeline.time_flicks}, {"startFlicks", timeline.start_flicks},
        {"durationFlicks", timeline.duration_flicks}, {"rateNumerator", timeline.rate_numerator},
        {"rateDenominator", timeline.rate_denominator}, {"playing", timeline.playing}, {"loop", timeline.loop},
        {"keyTimesFlicks", timeline.key_times_flicks}};
    if (timeline.can_play) message["canPlay"] = *timeline.can_play;
    if (const auto& selection = timeline.selection)
        message["selection"] = {{"primary", selection->primary}, {"objects", selection->objects}};
    return message;
}

Json status_bar_json(const std::vector<UiStatusBarItemConfig>& items) {
    auto payload = ui_config_detail::write_status_bar(items);
    // MessagePack accepts malformed UTF-8. Ask the JSON writer for its exact error only on invalid strings.
    for (const auto& item : payload) {
        for (const auto& field : item) {
            const auto* text = field.get_ptr<const std::string*>();
            if (text && !valid_utf8(reinterpret_cast<const std::uint8_t*>(text->data()), text->size()))
                (void)field.dump();
        }
    }
    return {{"type", protocol::msg_status_bar_snapshot}, {"items", std::move(payload)}};
}

Json evaluated_json(const Document& document, const EvaluatedView& view, BlobStore* store) {
    auto values = Json::object();
    for (const auto& id : document.preorder()) {
        Json driven = Json::object();
        for (const auto& [name, stored] : document.properties(id)) {
            (void)stored;
            if (!view.driver(id, name)) continue;
            if (const auto* value = view.get(id, name)) driven[name] = value_json(*value, store);
        }
        if (!driven.empty()) values[id] = std::move(driven);
    }
    return {{"type", protocol::msg_evaluated_values}, {"revision", view.revision()}, {"timeFlicks", view.time().flicks},
        {"values", std::move(values)}};
}

Json editor_snapshot(const WebEditorSession& session) {
    auto groups = Json::array();
    for (const auto& group : session.groups) {
        auto tabs = Json::array();
        for (const auto& tab : group.tabs) {
            tabs.push_back({{"id", tab.id}, {"title", tab.title}, {"sourceItem", tab.source_item},
                {"pinned", tab.pinned}, {"preview", tab.preview}, {"selected", tab.selected},
                {"modified", tab.modified}, {"closable", tab.closable}, {"split", tab.split}});
            if (!tab.breadcrumb_labels.empty()) tabs.back()["breadcrumbLabels"] = tab.breadcrumb_labels;
        }
        groups.push_back({{"tabs", std::move(tabs)}, {"active", group.active}, {"locked", group.locked}});
    }
    return {{"type", protocol::msg_layout_snapshot}, {"snapshot", ""}, {"editorSession", {
        {"viewId", session.view_id}, {"sourceView", session.source_view}, {"grid", session.grid},
        {"revision", session.revision}, {"focused", session.focused}, {"maximized", session.maximized},
        {"groups", std::move(groups)}}}};
}

std::optional<WebEditorSession> editor_update(const Json& request, const Json& published) {
    if (request.at("viewId") != published.at("viewId") ||
        request.at("revision") != published.at("revision")) return {};
    WebEditorSession session;
    session.view_id = published.at("viewId").get<std::string>();
    session.source_view = published.at("sourceView").get<std::string>();
    session.revision = read_integer<std::uint64_t>(request.at("revision"));
    session.grid = request.at("grid").get<std::string>();
    session.focused = read_integer<std::size_t>(request.at("focused"));
    session.maximized = request.at("maximized").get<bool>();
    const auto& groups = request.at("groups");
    Grid grid;
    if (!groups.is_array() || groups.size() > 64 || session.focused >= groups.size() ||
        !grid.restore(session.grid) || !grid.contains(std::to_string(session.focused))) return {};
    for (const auto& id : grid.leaves()) {
        std::size_t index = 0;
        if (!parse_integer(id, index) || index >= groups.size() || id != std::to_string(index)) return {};
    }

    // Clients can arrange or close existing documents, never invent documents,
    // change ownership or turn a dirty document into a replaceable preview.
    std::map<std::string_view, const Json*, std::less<>> remaining;
    for (const auto& group : published.at("groups"))
        for (const auto& tab : group.at("tabs"))
            remaining.emplace(tab.at("id").get_ref<const std::string&>(), &tab);
    for (const auto& item : groups) {
        auto& group = session.groups.emplace_back();
        group.active = item.at("active").get<std::string>();
        group.locked = item.at("locked").get<bool>();
        const auto& tabs = item.at("tabs");
        if (!tabs.is_array() || (!tabs.empty() && !grid.contains(std::to_string(session.groups.size() - 1)))) return {};
        bool found = false, unpinned = false, preview = false;
        for (const auto& value : tabs) {
            auto& tab = group.tabs.emplace_back();
            tab.id = value.at("id").get<std::string>();
            const auto previous = remaining.find(tab.id);
            if (previous == remaining.end()) return {};
            const auto& source = *previous->second;
            remaining.erase(previous);
            tab.title = source.at("title").get<std::string>();
            tab.source_item = source.at("sourceItem").get<std::string>();
            if (const auto labels = source.find("breadcrumbLabels"); labels != source.end())
                labels->get_to(tab.breadcrumb_labels);
            tab.closable = source.at("closable").get<bool>();
            tab.modified = source.at("modified").get<bool>();
            tab.pinned = value.at("pinned").get<bool>();
            tab.preview = value.at("preview").get<bool>();
            tab.selected = value.at("selected").get<bool>();
            tab.split = value.at("split").get<std::string>();
            if (!tab.split.empty() && tab.split != "horizontal" && tab.split != "vertical") return {};
            if (tab.pinned && unpinned) return {};
            if (tab.preview && (preview || tab.pinned || tab.modified || !source.at("preview").get<bool>())) return {};
            if (!tab.pinned) unpinned = true;
            if (tab.preview) preview = true;
            if (tab.id == group.active) found = true;
        }
        if (tabs.empty() ? !group.active.empty() : !found) return {};
    }
    for (const auto& tab : remaining) if (!tab.second->at("closable").get<bool>()) return {};
    return session;
}

double read_finite(const Json& value) {
    const auto number = value.get<double>();
    if (!std::isfinite(number)) throw std::invalid_argument("Expected a finite number");
    return number;
}

Json table_query_json(const TableQuery& query) {
    return {{"sortColumn", query.sort_column}, {"filterText", query.filter_text}, {"ascending", query.ascending},
        {"offset", query.offset}, {"limit", query.limit}};
}

Json table_json(const TableSnapshot& table) {
    auto columns = Json::array(), rows = Json::array();
    for (const auto& col : table.columns)
        columns.push_back({{"id", col.id}, {"label", col.label}, {"numeric", col.numeric},
            {"sortable", col.sortable}, {"widthDp", col.width_dp}});
    for (const auto& row : table.rows) {
        auto cells = Json::array();
        for (const auto& cell : row.cells) {
            Json item = {{"text", cell.text}};
            if (cell.numeric_value && std::isfinite(*cell.numeric_value)) item["numericValue"] = *cell.numeric_value;
            cells.push_back(std::move(item));
        }
        rows.push_back({{"id", row.id}, {"cells", std::move(cells)}, {"selected", row.selected}, {"badge", row.badge}});
    }
    return {{"type", protocol::msg_table_snapshot}, {"viewId", table.view_id}, {"revision", table.revision},
        {"columns", std::move(columns)}, {"rows", std::move(rows)}, {"totalRows", table.total_rows},
        {"totalUnfiltered", table.total_unfiltered}, {"query", table_query_json(table.query)},
        {"selectedIds", table.selected_ids}, {"primaryId", table.primary_id}, {"anchorId", table.anchor_id}};
}

Json jobs_json(const JobsSnapshot& jobs) {
    auto entries = Json::array();
    for (const auto& job : jobs.entries)
        entries.push_back({{"id", job.id}, {"label", job.label}, {"phase", job.phase}, {"error", job.error},
            {"fraction", std::isfinite(job.fraction) ? std::clamp(job.fraction, 0.0, 1.0) : 0.0}, {"running", job.running}, {"cancelled", job.cancelled},
            {"cancellable", job.cancellable}, {"finished", job.finished},
            {"indeterminate", job.indeterminate},
            {"etaSeconds", job.eta_seconds && std::isfinite(*job.eta_seconds) && *job.eta_seconds >= 0 ? nlohmann::json(*job.eta_seconds) : nlohmann::json(nullptr)}});
    return {{"type", protocol::msg_jobs_snapshot}, {"viewId", jobs.view_id}, {"revision", jobs.revision},
        {"entries", std::move(entries)}};
}

Json dialog_json(const DialogState& dialog) {
    auto actions = Json::array();
    for (const auto& action : dialog.actions)
        actions.push_back({{"id", action.id}, {"label", action.label},
            {"primary", action.primary}, {"destructive", action.destructive}});
    return {{"type", protocol::msg_dialog_state}, {"id", dialog.id}, {"revision", dialog.revision},
        {"open", dialog.open}, {"kind", dialog_kinds.at(static_cast<std::size_t>(dialog.kind))},
        {"title", dialog.title}, {"message", dialog.message}, {"promptValue", dialog.prompt_value},
        {"placeholder", dialog.placeholder}, {"filters", dialog.filters}, {"defaultPath", dialog.default_path},
        {"fileMode", file_modes.at(static_cast<std::size_t>(dialog.file_mode))}, {"actions", std::move(actions)}};
}

Json camera_json(const Viewport2DCamera& camera) {
    return {{"centerX", camera.center_x}, {"centerY", camera.center_y}, {"zoom", camera.zoom},
        {"rotationDeg", camera.rotation_deg}, {"planeZ", camera.plane_z}, {"planeT", camera.plane_t}};
}

Json points_json(const std::vector<Point2D>& points) {
    auto result = Json::array();
    for (const auto point : points) result.push_back({{"x", point.x}, {"y", point.y}});
    return result;
}

Json geometry_json(const Viewport2DGeometry& geometry) {
    auto holes = Json::array();
    for (const auto& ring : geometry.holes) holes.push_back(points_json(ring));
    return {{"kind", geometry_kinds.at(static_cast<std::size_t>(geometry.kind))},
        {"points", points_json(geometry.points)}, {"holes", std::move(holes)}, {"label", geometry.label}};
}

Json rgba_json(Rgba8 color) {
    return {color.r, color.g, color.b, color.a};
}

Json viewport_json(const Viewport2DState& state) {
    auto layers = Json::array(), vectors = Json::array();
    for (const auto& layer : state.layers) {
        if (layer.overview_source_pixel_limit &&
                (*layer.overview_source_pixel_limit == 0 || *layer.overview_source_pixel_limit > 64 * 1024 * 1024))
            throw std::invalid_argument("Overview source pixel limit must be between 1 and 67108864");
        auto channels = Json::array(), palette = Json::array();
        for (const auto& channel : layer.channels)
            channels.push_back({{"id", channel.id}, {"label", channel.label}, {"minVal", channel.min_val},
                {"maxVal", channel.max_val}, {"gamma", channel.gamma}, {"opacity", channel.opacity},
                {"tint", rgba_json(channel.tint)}, {"visible", channel.visible}});
        for (const auto color : layer.palette) palette.push_back(rgba_json(color));
        layers.push_back({{"id", layer.id}, {"label", layer.label}, {"visible", layer.visible},
            {"kind", layer_kinds.at(static_cast<std::size_t>(layer.kind))}, {"opacity", layer.opacity},
            {"blend", blend_modes.at(static_cast<std::size_t>(layer.blend))}, {"width", layer.width},
            {"height", layer.height}, {"pixelSize", layer.pixel_size}, {"tileSize", layer.tile_size},
            {"levelScales", layer.level_scales}, {"maxLevel", layer.max_level}, {"channels", std::move(channels)},
            {"palette", std::move(palette)}, {"outlineWidthPx", layer.outline_width_px},
            {"tileUrlTemplate", layer.tile_url_template}, {"revision", layer.revision}});
        if (layer.overview_source_pixel_limit)
            layers.back()["overviewSourcePixelLimit"] = *layer.overview_source_pixel_limit;
        if (!layer.overview_tile_url_template.empty())
            layers.back()["overviewTileUrlTemplate"] = layer.overview_tile_url_template;
    }
    for (const auto& item : state.vectors) {
        vectors.push_back({{"id", item.id}, {"layerId", item.layer_id}, {"label", item.label},
            {"geometry", geometry_json(item.geometry)}, {"fill", rgba_json(item.fill)}, {"stroke", rgba_json(item.stroke)},
            {"selectedFill", rgba_json(item.selected_fill)}, {"selectedStroke", rgba_json(item.selected_stroke)},
            {"strokePx", item.stroke_px}, {"radiusPx", item.radius_px}, {"selected", item.selected},
            {"hitTestable", item.hit_testable}});
        if (item.label_anchor && std::isfinite(item.label_anchor->x) && std::isfinite(item.label_anchor->y))
            vectors.back()["labelAnchor"] = {{"x", item.label_anchor->x}, {"y", item.label_anchor->y}};
    }
    Json result = {{"type", protocol::msg_viewport2d_state}, {"viewId", state.view_id}, {"revision", state.revision},
        {"camera", camera_json(state.camera)}, {"activeTool", tools.at(static_cast<std::size_t>(state.active_tool))},
        {"unitName", state.unit_name}, {"unitsPerWorld", state.units_per_world},
        {"layers", std::move(layers)}, {"vectors", std::move(vectors)}};
    if (state.microns_per_world) {
        const auto spacing = *state.microns_per_world;
        if (!(spacing.x > 0 && spacing.y > 0 && std::isfinite(spacing.x) && std::isfinite(spacing.y)))
            throw std::invalid_argument("Physical spacing requires two finite positive axes");
        result["micronsPerWorld"] = {{"x", spacing.x}, {"y", spacing.y}};
        const bool square = spacing.x == spacing.y;
        result["unitName"] = square ? "um" : "px";
        result["unitsPerWorld"] = square ? spacing.x : 1.;
    }
    if (!state.source_scale_caption.empty()) result["sourceScaleCaption"] = state.source_scale_caption;
    if (state.report_size) result["reportSize"] = true;
    if (state.read_only) result["readOnly"] = true;
    if (!state.empty_message.empty()) result["emptyMessage"] = state.empty_message;
    if (!state.fit_layer_id.empty()) result["fitLayerId"] = state.fit_layer_id;
    if (state.camera_epoch) result["cameraEpoch"] = *state.camera_epoch;
    if (state.modified) result["modified"] = true;
    return result;
}

TableQuery read_table_query(const Json& json) {
    TableQuery query;
    query.sort_column = json.value("sortColumn", "");
    query.filter_text = json.value("filterText", "");
    query.ascending = json.value("ascending", true);
    if (json.contains("offset")) query.offset = read_integer<std::size_t>(json.at("offset"));
    if (json.contains("limit")) query.limit = read_integer<std::size_t>(json.at("limit"));
    return query;
}

Viewport2DCamera read_camera(const Json& json) {
    Viewport2DCamera camera{read_finite(json.at("centerX")), read_finite(json.at("centerY")),
        read_finite(json.at("zoom")), read_finite(json.at("rotationDeg")),
        read_integer<int>(json.at("planeZ")), read_integer<int>(json.at("planeT"))};
    if (camera.zoom <= 0) throw std::invalid_argument("Expected a positive zoom");
    return camera;
}

std::vector<Point2D> read_points(const Json& json) {
    if (!json.is_array()) throw std::invalid_argument("Expected points array");
    std::vector<Point2D> result;
    result.reserve(json.size());
    for (const auto& point : json)
        result.push_back({read_finite(point.at("x")), read_finite(point.at("y"))});
    return result;
}

Viewport2DGeometry read_geometry(const Json& json) {
    Viewport2DGeometry geometry;
    geometry.kind = enum_value<Viewport2DGeometryKind>(json.at("kind"), geometry_kinds);
    geometry.points = read_points(json.at("points"));
    geometry.label = json.value("label", "");
    if (const auto it = json.find("holes"); it != json.end()) {
        if (!it->is_array()) throw std::invalid_argument("Expected holes array");
        for (const auto& ring : *it) geometry.holes.push_back(read_points(ring));
    }
    return geometry;
}

} // namespace web_bridge_detail

std::vector<std::string> web_action_items(std::string_view item) {
    using web_bridge_detail::Json;
    static constexpr int max_depth = 1;
    std::vector<std::string> result;
    struct Collector : nlohmann::json_sax<Json> {
        std::vector<std::string>& out;
        int depth = 0;
        bool valid = true;
        explicit Collector(std::vector<std::string>& target) : out(target) {}
        bool null() override { return false; }
        bool boolean(bool) override { return false; }
        bool number_integer(number_integer_t) override { return false; }
        bool number_unsigned(number_unsigned_t) override { return false; }
        bool number_float(number_float_t, const string_t&) override { return false; }
        bool binary(binary_t&) override { return false; }
        bool start_object(std::size_t) override { return false; }
        bool key(string_t&) override { return false; }
        bool end_object() override { return false; }
        bool start_array(std::size_t) override { return ++depth <= max_depth; }
        bool end_array() override { --depth; return depth == 0; }
        bool string(string_t& value) override {
            if (depth != 1) return false;
            out.push_back(std::move(value));
            return true;
        }
        bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
            valid = false;
            return false;
        }
    } sax(result);
    if (!Json::sax_parse(item.begin(), item.end(), &sax) || !sax.valid) return {};
    return result;
}

} // namespace rmlui_visual
