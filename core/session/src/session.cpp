#include <rmlui_visual/session.hpp>

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/project.hpp>
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include <rmlui_visual/ui_config.hpp>
#endif

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

bool outliner_shows_rows(const DocumentChange& change) {
    if (change.replaced) return true;
    for (const auto& object : change.changes) {
        if (object.created || object.removed || object.moved) return true;
        const auto& names = object.properties;
        if (std::find(names.begin(), names.end(), object_name_property) != names.end()) return true;
    }
    return false;
}

bool document_removes_objects(const DocumentChange& change) {
    if (change.replaced) return true;
    for (const auto& object : change.changes)
        if (object.removed) return true;
    return false;
}

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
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

bool status_items_equal(const std::vector<UiStatusBarItemConfig>& a, const std::vector<UiStatusBarItemConfig>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].text != b[i].text || a[i].tooltip != b[i].tooltip ||
                a[i].command != b[i].command || a[i].priority != b[i].priority ||
                a[i].right_aligned != b[i].right_aligned || a[i].warning != b[i].warning)
            return false;
    }
    return true;
}

template <typename T>
const T* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<T>(value) : nullptr;
}
#endif

nlohmann::json schema_value_json(const DocumentValue& value) {
    return std::visit([](const auto& entry) -> nlohmann::json {
        using T = std::decay_t<decltype(entry)>;
        if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, double> || std::is_same_v<T, std::string>)
            return entry;
        if constexpr (std::is_same_v<T, std::int64_t>) return entry;
        if constexpr (std::is_same_v<T, Vec3>) return nlohmann::json::array({entry.x, entry.y, entry.z});
        if constexpr (std::is_same_v<T, DocumentColor>)
            return nlohmann::json::array({entry.r, entry.g, entry.b, entry.a});
        if constexpr (std::is_same_v<T, Transform>) {
            return {
                {"$type", "transform"},
                {"translation", nlohmann::json::array({entry.translation.x, entry.translation.y, entry.translation.z})},
                {"rotation", nlohmann::json::array({entry.rotation_degrees.x, entry.rotation_degrees.y, entry.rotation_degrees.z})},
                {"scale", nlohmann::json::array({entry.scale.x, entry.scale.y, entry.scale.z})},
            };
        }
        if constexpr (std::is_same_v<T, Ref>) return entry.id;
        if constexpr (std::is_same_v<T, Time>) return entry.flicks;
        if constexpr (std::is_same_v<T, Blob>) {
            return {
                {"$type", "blob"},
                {"hash", entry.hash},
                {"dtype", std::string(blob_dtype_name(entry.dtype))},
                {"shape", entry.shape},
                {"byteSize", entry.byte_size()},
                {"mime", entry.mime},
            };
        }
    }, value);
}

} // namespace

Session::Session(SessionOptions options)
    : translate_(std::move(options.translate)),
      jobs_(options.job_workers),
      undo_(document_, options.undo_limit),
      operators_(document_, undo_, actions_),
      evaluated_(document_),
      layout_(std::vector<ViewContribution>{}),
      extensions_(layout_, actions_),
      builtin_controllers_attached_(options.attach_builtin_controllers) {
    if (builtin_controllers_attached_) {
        const auto* translate = translate_ptr();
        scene_.attach({&document_, &operators_, &selection_, &actions_, &types_, {}, &keys_, translate});
        timeline_.attach({&document_, &operators_, &selection_, &types_, &evaluated_, &actions_, &keys_, translate,
            std::move(options.clock), {}});
        register_canonical_scene();
        outliner_types_revision_ = types_.revision();
        outliner_tree_.replace(outliner_rows(document_, &types_));
        outliner_selection_ = selection_;
    }
    outliner_subscription_ = document_.subscribe([this](const DocumentChange& change) {
        if (change.replaced) {
            if (builtin_controllers_attached_) {
                outliner_tree_ = CollectionTree(outliner_view);
                outliner_anchor_.clear();
                outliner_selection_.clear();
            }
            clear_all_stream_overrides();
        }
        if (builtin_controllers_attached_) {
            if (outliner_shows_rows(change)) {
                outliner_types_revision_ = types_.revision();
                outliner_tree_.replace(outliner_rows(document_, &types_));
                outliner_snapshot_.reset();
            }
            if (!document_.contains(outliner_anchor_)) outliner_anchor_.clear();
        }
        if (document_removes_objects(change)) {
            if (builtin_controllers_attached_) outliner_selection_.prune(document_, change);
            bool erased = false;
            for (const auto& entry : change.changes) {
                if (!document_.contains(entry.id) && stream_overrides_.erase(entry.id) > 0) erased = true;
            }
            if (erased) ++stream_revision_;
        }
    });
}

Session::~Session() {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    stop_web();
#endif
    if (outliner_subscription_) {
        document_.unsubscribe(outliner_subscription_);
        outliner_subscription_ = 0;
    }
    if (builtin_controllers_attached_) {
        timeline_.detach();
        scene_.detach();
        builtin_controllers_attached_ = false;
    }
    unregister_canonical_scene();
}

void Session::register_canonical_scene() {
    if (!canonical_types_.empty() || !canonical_operators_.empty()) return;
    const auto* translate = translate_ptr();
    canonical_types_ = register_canonical_scene_types(types_, translate);
    canonical_operators_ = register_scene_type_operators(operators_, &types_, translate);
}

void Session::unregister_canonical_scene() {
    for (const auto& id : canonical_operators_) operators_.remove(id);
    for (const auto& id : canonical_types_) types_.remove(id);
    canonical_operators_.clear();
    canonical_types_.clear();
}

const Translate* Session::translate_ptr() const { return translate_ ? &translate_ : nullptr; }

void Session::follow_outliner_types() {
    const auto revision = types_.revision();
    if (revision == outliner_types_revision_) return;
    outliner_tree_.replace(outliner_rows(document_, &types_));
    outliner_types_revision_ = revision;
    outliner_snapshot_.reset();
}

bool Session::tick() {
    bool active = false;
    if (builtin_controllers_attached_) {
        follow_outliner_types();
        const bool scene_active = scene_.tick();
        const bool timeline_active = timeline_.tick();
        active = scene_active || timeline_active;
    }
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (bridge_ && bridge_->running()) {
        bridge_->poll();
        sync_web();
    }
#endif
    return active;
}

std::shared_ptr<const CollectionSnapshot> Session::outliner() {
    follow_outliner_types();
    if (!outliner_snapshot_) outliner_snapshot_ = outliner_snapshot(outliner_tree_);
    return outliner_snapshot_;
}

void Session::interact_outliner(const CollectionInteraction& interaction) {
    if (interaction.action == CollectionAction::Select) {
        follow_outliner_types();
        if (!outliner_snapshot_) outliner_snapshot_ = outliner_snapshot(outliner_tree_);
        if (selection_.revision() != outliner_selection_.revision() && selection_ != outliner_selection_)
            outliner_anchor_ = std::string(selection_.primary());
        select_outliner_row(selection_, outliner_anchor_, *outliner_snapshot_, interaction);
        outliner_selection_ = selection_;
    } else if (interaction.action == CollectionAction::ToggleBranch) {
        if (outliner_tree_.toggle(interaction.row)) outliner_snapshot_.reset();
    } else if (interaction.action == CollectionAction::ActivateEmpty) {
        run_guarded(operators_, [this] { return operators_.run(add_object_operator); }, translate_ptr());
    }
}

std::vector<PropertyField> Session::inspector_fields() const {
    return property_fields(evaluated_, selection_, translate_ptr(), &types_);
}

OperatorResult Session::commit_inspector_property(std::string_view control, std::string_view draft) {
    return commit_property(operators_, evaluated_, selection_, control, draft, translate_ptr(), &types_);
}

OperatorResult Session::key_inspector_property(std::string_view control) {
    return key_property_field(operators_, evaluated_, selection_, control, translate_ptr(), &types_);
}

std::vector<PropertyField> Session::key_inspector_fields(std::string_view key) const {
    return key_fields(document_, key, translate_ptr());
}

OperatorResult Session::commit_timeline_key_field(std::string_view key, std::string_view control,
        std::string_view draft) {
    return commit_key_field(operators_, document_, key, control, draft, translate_ptr());
}

bool Session::open_project(const std::filesystem::path& path, std::string* error) {
    if (error) error->clear();
    try {
        auto loaded = load_project(path);
        document_.replace(std::move(loaded));
        project_path_ = path;
        undo_.mark_saved(undo_.state());
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

bool Session::save_project(std::string* error) {
    if (!project_path_) {
        if (error) *error = "No project path is set.";
        return false;
    }
    return save_project_as(*project_path_, error);
}

bool Session::save_project_as(const std::filesystem::path& path, std::string* error) {
    if (error) error->clear();
    try {
        const auto state = undo_.state();
        rmlui_visual::save_project(document_, path);
        project_path_ = path;
        undo_.mark_saved(state);
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

void Session::new_project() {
    document_.replace(Document());
    project_path_.reset();
    clear_all_stream_overrides();
    undo_.mark_saved(undo_.state());
}

bool Session::set_stream_override(std::string_view object, std::string_view property, DocumentValue value) {
    if (object.empty() || property.empty() || !document_.contains(object)) return false;
    auto obj_it = stream_overrides_.find(object);
    if (obj_it == stream_overrides_.end()) {
        obj_it = stream_overrides_.emplace(std::string(object), Properties{}).first;
    }
    auto prop_it = obj_it->second.find(property);
    if (prop_it == obj_it->second.end()) {
        obj_it->second.emplace(std::string(property), std::move(value));
    } else {
        prop_it->second = std::move(value);
    }
    ++stream_revision_;
    return true;
}

bool Session::clear_stream_override(std::string_view object, std::string_view property) {
    const auto obj_it = stream_overrides_.find(object);
    if (obj_it == stream_overrides_.end()) return false;
    const auto prop_it = obj_it->second.find(property);
    if (prop_it == obj_it->second.end()) return false;
    obj_it->second.erase(prop_it);
    if (obj_it->second.empty()) stream_overrides_.erase(obj_it);
    ++stream_revision_;
    return true;
}

void Session::clear_stream_overrides(std::string_view object) {
    const auto obj_it = stream_overrides_.find(object);
    if (obj_it == stream_overrides_.end()) return;
    stream_overrides_.erase(obj_it);
    ++stream_revision_;
}

void Session::clear_all_stream_overrides() {
    if (stream_overrides_.empty()) return;
    stream_overrides_.clear();
    ++stream_revision_;
}

const DocumentValue* Session::effective_property(std::string_view object, std::string_view property) const {
    if (const auto obj_it = stream_overrides_.find(object); obj_it != stream_overrides_.end()) {
        if (const auto prop_it = obj_it->second.find(property); prop_it != obj_it->second.end()) {
            return &prop_it->second;
        }
    }
    return evaluated_.get(object, property);
}

std::string canonical_scene_schema_json() {
    nlohmann::json types = nlohmann::json::array();
    for (const auto& schema : canonical_scene_types()) {
        nlohmann::json props = nlohmann::json::array();
        for (const auto& prop : schema.properties) {
            nlohmann::json item = {
                {"name", prop.name},
                {"type", std::string(parameter_type_name(prop.type))},
                {"required", prop.required},
                {"description", prop.description},
            };
            if (prop.default_value) item["default"] = schema_value_json(*prop.default_value);
            props.push_back(std::move(item));
        }
        types.push_back({
            {"id", schema.id},
            {"label", schema.label},
            {"category", std::string(scene_type_category_name(schema.category))},
            {"outliner", schema.outliner},
            {"spatial", schema.spatial},
            {"properties", std::move(props)},
        });
    }
    const nlohmann::json doc = {
        {"version", 1},
        {"operators", {scene_add_object_operator, scene_set_property_operator, scene_set_visible_operator}},
        {"types", std::move(types)},
    };
    return doc.dump();
}

std::string Session::scene_schema_json() const { return canonical_scene_schema_json(); }

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
WebTimelineState build_web_timeline_state(
    const Document& document, std::string_view sequence_id, const Transport& transport) {
    WebTimelineState state;
    state.sequence_id = std::string(sequence_id);
    state.time_flicks = transport.playhead().flicks;
    state.playing = transport.playing();
    state.loop = transport.loop();
    if (const auto& range = transport.range()) {
        state.start_flicks = range->start.flicks;
        state.duration_flicks = range->duration.flicks;
        state.rate_numerator = range->rate.numerator;
        state.rate_denominator = range->rate.denominator;
    }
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

bool Session::start_web(WebBridgeOptions options, std::string* error) {
    return start_web(std::move(options), {}, error);
}

bool Session::start_web(WebBridgeOptions options, SessionWebHooks hooks, std::string* error) {
    if (bridge_ && bridge_->running()) return true;
    stop_web();
    web_hooks_ = std::move(hooks);

    WebBridgeHost host;
    host.document = &document_;
    host.undo = &undo_;
    host.operators = &operators_;
    host.actions = &actions_;
    host.layout = &layout_;
    host.evaluated = &evaluated_;
    host.on_wake = web_hooks_.on_wake;
    host.on_table_interaction = web_hooks_.on_table_interaction;
    host.on_job_command = web_hooks_.on_job_command;
    host.on_dialog_response = web_hooks_.on_dialog_response;
    host.on_viewport2d_command = web_hooks_.on_viewport2d_command;
    host.on_selection_change = [this](const WebSelectionState& next) {
        std::vector<std::string> valid;
        valid.reserve(next.objects.size());
        for (const auto& id : next.objects)
            if (document_.contains(id)) valid.push_back(id);
        std::string primary = document_.contains(next.primary) ? next.primary : std::string();
        selection_.replace(std::move(valid), std::move(primary));
    };
    host.on_collection_interaction = [this](std::string_view view_id, std::string_view row_id, bool expand_toggle) {
        if (web_hooks_.on_collection_interaction) {
            web_hooks_.on_collection_interaction(view_id, row_id, expand_toggle);
            return;
        }
        if (view_id != outliner_view) return;
        CollectionInteraction interaction;
        interaction.row = std::string(row_id);
        interaction.action = expand_toggle ? CollectionAction::ToggleBranch : CollectionAction::Select;
        interact_outliner(interaction);
    };
    host.on_property_change = [this](std::string_view view_id, std::string_view field_id,
            std::string_view value_json, std::string_view draft) {
        if (view_id == "timeline" || field_id.compare(0, 13, "timeline-key-") == 0) {
            const auto& selected = timeline_.selection();
            std::string key = !selected.primary().empty() ? std::string(selected.primary()) :
                (!selected.objects().empty() ? selected.objects().back() : std::string());
            if (!key.empty()) commit_timeline_key_field(key, field_id, draft);
            return;
        }
        if (view_id != properties_view) return;
        constexpr std::string_view key_suffix = "-key";
        if (field_id.size() > key_suffix.size() &&
                field_id.compare(field_id.size() - key_suffix.size(), key_suffix.size(), key_suffix) == 0) {
            key_inspector_property(field_id);
            return;
        }
        if (field_id == "inspector-location" || field_id == "inspector-rotation" || field_id == "inspector-scale") {
            if (const auto vec = parse_vec3_json(value_json)) {
                const char* suffixes[3] = {"-x", "-y", "-z"};
                for (std::size_t i = 0; i < 3; ++i) {
                    commit_inspector_property(std::string(field_id) + suffixes[i], std::to_string((*vec)[i]));
                }
                return;
            }
        }
        commit_inspector_property(field_id, draft);
    };
    host.on_timeline_command = [this](const WebTimelineCommand& command) {
        if (web_hooks_.on_timeline_command) {
            web_hooks_.on_timeline_command(command);
            return;
        }
        if (command.command == "play") {
            timeline_.set_playing(true);
        } else if (command.command == "pause") {
            timeline_.set_playing(false);
        } else if (command.command == "stop") {
            timeline_.run_action(stop_action);
        } else if (command.command == "toggleLoop") {
            timeline_.run_action(loop_action);
        } else if (command.command == "seek" && command.time_flicks) {
            timeline_.seek(Time{*command.time_flicks}, false);
        } else if (command.command == "step") {
            const auto delta = command.frames.value_or(1);
            const auto steps = std::min<std::int64_t>(std::abs(delta), 1000);
            const char* action = delta >= 0 ? next_frame_action : previous_frame_action;
            for (std::int64_t i = 0; i < steps; ++i) timeline_.run_action(action);
        } else if (command.command == "first") {
            timeline_.run_action(first_frame_action);
        } else if (command.command == "last") {
            timeline_.run_action(last_frame_action);
        } else if (command.command == "nextKey") {
            timeline_.run_action(next_key_action);
        } else if (command.command == "previousKey") {
            timeline_.run_action(previous_key_action);
        } else if (command.command == "keyTransform") {
            timeline_.run_action(key_transform_action);
        } else if (command.command == "keyColor") {
            timeline_.run_action(key_color_action);
        }
    };
    host.on_http_request = [this](const WebHttpRequest& req) -> std::optional<WebHttpResponse> {
        if ((req.method == "GET" || req.method == "HEAD") && req.path == "/schema.json") {
            WebHttpResponse res;
            res.status = 200;
            res.content_type = "application/json; charset=utf-8";
            res.headers["Cache-Control"] = "no-store";
            const std::string body = scene_schema_json();
            res.body.assign(body.begin(), body.end());
            return res;
        }
        if (web_hooks_.on_http_request) return web_hooks_.on_http_request(req);
        return std::nullopt;
    };
    host.on_stream_override = [this](std::string_view object, std::string_view property,
            std::optional<DocumentValue> value) {
        if (!value) {
            if (object.empty()) clear_all_stream_overrides();
            else if (property.empty()) clear_stream_overrides(object);
            else clear_stream_override(object, property);
        } else {
            set_stream_override(object, property, std::move(*value));
        }
        if (web_hooks_.on_stream_change) web_hooks_.on_stream_change();
    };

    bridge_ = std::make_unique<WebBridge>(std::move(options), std::move(host));
    if (!bridge_->start(error)) {
        bridge_.reset();
        web_hooks_ = {};
        return false;
    }
    sync_web();
    return true;
}

void Session::stop_web() {
    if (bridge_) bridge_->stop();
    bridge_.reset();
    web_hooks_ = {};
    synced_outliner_snapshot_.reset();
    selection_synced_ = false;
    properties_synced_ = false;
    timeline_synced_ = false;
    status_synced_ = false;
    synced_status_items_.clear();
    evaluated_revision_ = 0;
    synced_stream_revision_ = 0;
}

bool Session::web_running() const { return bridge_ && bridge_->running(); }

std::uint16_t Session::web_port() const { return bridge_ ? bridge_->port() : 0; }

std::string Session::web_url() const {
    if (!web_running()) return {};
    return "http://127.0.0.1:" + std::to_string(web_port()) + "/";
}

void Session::poll_web() {
    if (bridge_ && bridge_->running()) bridge_->poll();
}

void Session::sync_web() {
    if (!bridge_ || !bridge_->running()) return;

    const auto snapshot = web_hooks_.outliner ? web_hooks_.outliner() : outliner();
    if (snapshot && snapshot != synced_outliner_snapshot_) {
        bridge_->publish_collection(*snapshot);
        synced_outliner_snapshot_ = snapshot;
    }

    if (const auto rev = selection_.revision(); !selection_synced_ || rev != selection_revision_) {
        bridge_->publish_selection({std::string(selection_.primary()), selection_.objects()});
        selection_synced_ = true;
        selection_revision_ = rev;
    }

    if (const auto rev = evaluated_.revision(); rev != evaluated_revision_) {
        bridge_->publish_evaluated();
        evaluated_revision_ = rev;
    }

    if (stream_revision_ != synced_stream_revision_) {
        bridge_->publish_stream_frame(stream_revision_, stream_overrides_);
        synced_stream_revision_ = stream_revision_;
    }

    const auto sel_rev = selection_.revision();
    const auto eval_rev = evaluated_.revision();
    const auto types_rev = types_.revision();
    if (!properties_synced_ || sel_rev != property_selection_revision_ ||
            eval_rev != property_evaluated_revision_ || types_rev != property_types_revision_) {
        bridge_->publish_property_panel(properties_view, convert_property_fields(inspector_fields()));
        properties_synced_ = true;
        property_selection_revision_ = sel_rev;
        property_evaluated_revision_ = eval_rev;
        property_types_revision_ = types_rev;
    }

    const auto doc_rev = document_.revision();
    std::optional<WebTimelineState> next_tl;
    if (web_hooks_.timeline_state) next_tl = web_hooks_.timeline_state();
    else next_tl = build_web_timeline_state(document_, timeline_.sequence(), timeline_.transport());
    if (next_tl) {
        const auto& tl = *next_tl;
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
    }

    std::optional<std::vector<UiStatusBarItemConfig>> next_status;
    if (web_hooks_.status_bar) {
        next_status = web_hooks_.status_bar();
    } else {
        std::vector<UiStatusBarItemConfig> items;
        std::string alert;
        if (builtin_controllers_attached_) {
            if (const auto refusal = timeline_.take_refusal()) alert = refusal->reason;
        }
        if (!alert.empty()) items.push_back({"status.alert", alert, {}, {}, 200, false, true});
        items.push_back(
            {"status.document", undo_.modified() ? "Unsaved changes" : "Saved", {}, {}, 100, false, false});
        if (undo_.can_undo()) {
            const auto label = undo_.undo_label();
            items.push_back({"status.undo", "Undo: " + std::string(label), {}, "edit.undo", 50, true, false});
        }
        next_status = std::move(items);
    }
    if (next_status && (!status_synced_ || !status_items_equal(*next_status, synced_status_items_))) {
        bridge_->publish_status_bar(*next_status);
        synced_status_items_ = std::move(*next_status);
        status_synced_ = true;
    }
}

WebBridge* Session::web_bridge() { return bridge_.get(); }
#endif

} // namespace rmlui_visual
