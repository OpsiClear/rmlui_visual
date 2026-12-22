#include <rmlui_visual/session.hpp>

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/locale.hpp>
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
#include <functional>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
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
    agent_.reset();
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

AgentSession& Session::enable_agent(AgentOptions options) {
    if (agent_) return *agent_;
    if (enabling_agent_) throw std::invalid_argument("Assistant initialization is already in progress");
    struct Guard {
        bool& enabling;
        ~Guard() { enabling = false; }
    } guard{enabling_agent_};
    enabling_agent_ = true;
    agent_ = std::make_unique<AgentSession>(*this, std::move(options));
    return *agent_;
}

bool Session::tick() {
    bool active = false;
    if (agent_count_) jobs_.drain();
    if (builtin_controllers_attached_) {
        follow_outliner_types();
        const bool scene_active = scene_.tick();
        const bool timeline_active = timeline_.tick();
        active = scene_active || timeline_active;
    }
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    if (web_running()) bridge_->poll();
#endif
    if (agent_) active = agent_->poll() || active;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    sync_web();
    // A Play received after the controller tick still needs the next frame.
    if (builtin_controllers_attached_ && timeline_.transport().playing()) return true;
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
        if (error) *error = localize("No project path is set.");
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
namespace {

bool timeline_member(const Document& document, std::string_view sequence, std::string_view id) {
    if (!document.contains(id)) return false;
    const auto parent_is = [&](std::string_view expected) {
        id = document.parent(id);
        return !id.empty() && document.type(id) == expected;
    };
    const auto type = document.type(id);
    if (type == key_type && (!parent_is(channel_type) || !parent_is(clip_type))) return false;
    if (type == key_type || type == clip_type) {
        if (!parent_is(track_type)) return false;
    } else if (type != track_type) return false;
    return document.parent(id) == sequence;
}

void select_timeline_items(const Document& document, TimelineController& timeline, const WebSelectionState& next) {
    auto& current = timeline.selection();
    if (next.objects.empty()) {
        if (next.primary.empty()) current.clear();
        return;
    }
    if (next.objects == current.objects() && next.primary == current.primary()) return;
    for (const auto& id : next.objects)
        if (!timeline_member(document, timeline.sequence(), id)) return;
    // Selection normally normalizes duplicate IDs and missing primaries. A remote edit must instead be all or none.
    Selection chosen;
    chosen.replace(next.objects, next.primary);
    if (chosen.size() == next.objects.size() && chosen.primary() == next.primary) current = std::move(chosen);
}

OperatorResult run_timeline_operator(const Document& document, OperatorRegistry& operators, TimelineController& timeline,
        std::string_view id, const OperatorParams& params, ActionContext context) {
    if (context.scope != timeline.sequence()) return {false, std::string(localize("The active sequence changed.")), {}, {}};
    const auto member = [&](const std::string& item) { return timeline_member(document, context.scope, item); };
    if (!context.item.empty()) {
        // A peer can pick something else between selectItems and the edit. Never operate on its replacement.
        const auto items = web_action_items(context.item);
        if ((id != move_keys_operator && id != move_clips_operator && id != delete_timeline_items_operator) ||
                params.count("item") || params.count("key") || params.count("clip") ||
                items.empty() || items != timeline.selection().objects() ||
                !std::all_of(items.begin(), items.end(), member))
            return {false, std::string(localize("The timeline selection changed.")), {}, {}};
        context.item.clear();
    } else if (id != add_sequence_operator && id != key_property_operator) {
        std::string_view target;
        if (id == add_track_operator || id == set_sequence_range_operator || id == set_sequence_rate_operator)
            target = "sequence";
        else if (id == add_clip_operator || id == set_track_mute_operator) target = "track";
        else if (id == move_clips_operator || id == set_clip_range_operator || id == split_clip_operator) target = "clip";
        else if (id == move_keys_operator || id == set_key_time_operator || id == set_key_value_operator ||
                id == set_key_interpolation_operator || id == set_key_handles_operator) target = "key";
        else if (id == delete_timeline_items_operator) target = "item";
        else return {false, std::string(localize("Not a timeline edit.")), {}, {}};
        const auto named = params.find(target);
        const auto* item = named == params.end() ? nullptr : std::get_if<std::string>(&named->second);
        if (!item || (target == "sequence" ? *item != context.scope : !member(*item)))
            return {false, std::string(localize("The timeline item is not in the active sequence.")), {}, {}};
        if (id == set_key_handles_operator && params.size() == 2) {
            // Two field commits can arrive before the first document patch reaches the editor.
            const auto& field = named == params.begin() ? *params.rbegin() : *params.begin();
            return commit_key_handle(operators, document, *item, field.first, field.second, context);
        }
    }
    auto result = operators.run(id, params, context);
    if (result && (id == add_sequence_operator || id == add_track_operator || id == add_clip_operator)) {
        std::vector<std::string> created;
        for (const auto& object : result.created) {
            if (document.type(object) == sequence_type) timeline.choose_sequence(object);
            else if (timeline_member(document, timeline.sequence(), object)) created.push_back(object);
        }
        if (!created.empty()) timeline.selection().replace(std::move(created));
    }
    return result;
}

bool update_transport(WebTimelineState& state, const Transport& transport) {
    bool changed = false;
    const auto set = [&](auto& field, auto value) {
        if (field == value) return;
        field = value;
        changed = true;
    };
    const auto& range = transport.range();
    set(state.start_flicks, range ? range->start.flicks : 0);
    set(state.duration_flicks, range ? range->duration.flicks : 0);
    set(state.rate_numerator, range ? range->rate.numerator : 24);
    set(state.rate_denominator, range ? range->rate.denominator : 1);
    if (changed || !state.can_play.has_value()) set(state.can_play, transport.exact_range());
    set(state.time_flicks, transport.playhead().flicks);
    set(state.playing, transport.playing());
    set(state.loop, transport.loop());
    return changed;
}

void update_key_times(WebTimelineState& state, const Document& document, std::string_view sequence_id) {
    state.sequence_id = sequence_id;
    state.key_times_flicks.clear();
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
}

bool same_timeline(const WebTimelineState& a, const WebTimelineState& b) {
    return a.sequence_id == b.sequence_id && a.time_flicks == b.time_flicks && a.start_flicks == b.start_flicks &&
        a.duration_flicks == b.duration_flicks && a.rate_numerator == b.rate_numerator &&
        a.rate_denominator == b.rate_denominator && a.playing == b.playing && a.loop == b.loop &&
        a.can_play == b.can_play && a.selection.has_value() == b.selection.has_value() && (!a.selection ||
            (a.selection->primary == b.selection->primary && a.selection->objects == b.selection->objects)) &&
        a.key_times_flicks == b.key_times_flicks;
}

} // namespace

WebTimelineState build_web_timeline_state(
    const Document& document, std::string_view sequence_id, const Transport& transport) {
    WebTimelineState state;
    update_transport(state, transport);
    update_key_times(state, document, sequence_id);
    return state;
}

TimelineController& Session::web_timeline() {
    return web_hooks_.timeline_controller ? *web_hooks_.timeline_controller : timeline_;
}

bool Session::start_web(WebBridgeOptions options, std::string* error) {
    return start_web(std::move(options), {}, error);
}

bool Session::start_web(WebBridgeOptions options, SessionWebHooks hooks, std::string* error) {
    if (hooks.share_agent_tools && !hooks.share_agent) {
        if (error) *error = "Sharing assistant tools requires sharing the assistant";
        return false;
    }
    if (hooks.share_agent && options.auth_token.empty()) {
        if (error) *error = "Sharing the assistant requires a web authentication token";
        return false;
    }
    if (web_running()) {
        if (hooks.share_agent == web_hooks_.share_agent &&
                hooks.share_agent_tools == web_hooks_.share_agent_tools) return true;
        if (error) *error = "Stop the web bridge before changing assistant sharing";
        return false;
    }
    stop_web();
    if (hooks.share_agent) enable_agent();
    web_hooks_ = std::move(hooks);

    WebBridgeHost host;
    host.document = &document_;
    host.undo = &undo_;
    host.operators = &operators_;
    host.actions = &actions_;
    if (web_hooks_.update_public_context_keys) host.context_keys = &public_web_context_.emplace();
    host.layout = &layout_;
    host.evaluated = &evaluated_;
    host.on_wake = web_hooks_.on_wake;
    host.on_collection_event = web_hooks_.on_collection_event;
    host.on_table_interaction = web_hooks_.on_table_interaction;
    host.on_job_command = web_hooks_.on_job_command;
    if (web_hooks_.share_agent) {
        host.on_agent_command = [this](std::string_view command) {
            agent_->dispatch(parse_agent_command_json(command));
        };
    }
    if (web_hooks_.share_agent_tools) {
        attach_web_agent_tools(host, *agent_, [this](std::uint64_t client, std::string_view message) {
            // Registration acknowledgements must not outrun the IDs clients need to set permissions.
            sync_agent();
            bridge_->send_agent_tool(client, message);
        });
    }
    host.on_dialog_response = web_hooks_.on_dialog_response;
    host.on_viewport2d_command = web_hooks_.on_viewport2d_command;
    host.on_editor_session_change = web_hooks_.on_editor_session_change;
    host.allow_editor_command = web_hooks_.allow_editor_command;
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
            const auto& selected = web_timeline().selection();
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
                    std::ostringstream os;
                    os.imbue(std::locale::classic());
                    os << std::setprecision(std::numeric_limits<double>::max_digits10) << (*vec)[i];
                    if (!commit_inspector_property(std::string(field_id) + suffixes[i], os.str()))
                        properties_synced_ = false;
                }
                return;
            }
            properties_synced_ = false;
            return;
        }
        if (!commit_inspector_property(field_id, draft)) properties_synced_ = false;
    };
    host.on_timeline_command = [this](const WebTimelineCommand& command) {
        const bool playback = command.command == "play" || command.command == "pause";
        if (web_hooks_.on_timeline_command) {
            web_hooks_.on_timeline_command(command);
            if (playback && web_running()) sync_timeline(true);
            return;
        }
        auto& timeline = web_timeline();
        if (command.command == "chooseSequence") {
            timeline.choose_sequence(command.sequence_id);
        } else if (command.command == "selectItems") {
            if (command.sequence_id == timeline.sequence() && command.selection)
                select_timeline_items(document_, timeline, *command.selection);
        } else if (playback) {
            const bool accepted = timeline.set_playing(command.command == "play");
            if (!accepted) {
                auto reason = timeline.action_status(play_pause_action).disabled_reason;
                if (reason.empty()) {
                    constexpr auto detached = message("The timeline is not attached.");
                    reason = translated(translate_, detached);
                }
                timeline.report({false, std::move(reason), {}, {}});
            }
            // Reply in this poll, including a refused request that changed no transport fields.
            sync_timeline(!accepted);
        } else if (command.command == "stop") {
            timeline.run_action(stop_action);
        } else if (command.command == "toggleLoop") {
            timeline.run_action(loop_action);
        } else if (command.command == "seek" && command.time_flicks) {
            timeline.seek(Time{*command.time_flicks}, false);
        } else if (command.command == "step") {
            const auto delta = std::clamp<std::int64_t>(command.frames.value_or(1), -1000, 1000);
            const auto steps = std::abs(delta);
            const char* action = delta >= 0 ? next_frame_action : previous_frame_action;
            for (std::int64_t i = 0; i < steps; ++i) timeline.run_action(action);
        } else if (command.command == "first") {
            timeline.run_action(first_frame_action);
        } else if (command.command == "last") {
            timeline.run_action(last_frame_action);
        } else if (command.command == "nextKey") {
            timeline.run_action(next_key_action);
        } else if (command.command == "previousKey") {
            timeline.run_action(previous_key_action);
        } else if (command.command == "keyTransform") {
            timeline.run_action(key_transform_action);
        } else if (command.command == "keyColor") {
            timeline.run_action(key_color_action);
        }
    };
    if (!web_hooks_.timeline_state && !web_hooks_.on_timeline_command) {
        host.run_timeline_operator = [this](std::string_view id, const OperatorParams& params, ActionContext context) {
            return run_timeline_operator(document_, operators_, web_timeline(), id, params, std::move(context));
        };
    }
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

    decltype(options.allow_action) shared_actions;
    if (web_hooks_.share_agent && options.allow_action) {
        // The bridge and assistant must consult the same live predicate, not copies of its captured state.
        shared_actions = std::move(options.allow_action);
        options.allow_action = std::cref(shared_agent_actions_);
    }
    bridge_ = std::make_unique<WebBridge>(std::move(options), std::move(host));
    if (!bridge_->start(error)) {
        bridge_.reset();
        public_web_context_.reset();
        web_hooks_ = {};
        return false;
    }
    shared_agent_actions_ = std::move(shared_actions);
    sync_web();
    return true;
}

void Session::stop_web() {
    // Never continue a shared turn with fewer restrictions once its bridge goes away.
    if (shared_agent_actions_) agent_->cancel_chat();
    if (bridge_) bridge_->stop();
    bridge_.reset();
    public_web_context_.reset();
    shared_agent_actions_ = {};
    web_hooks_ = {};
    synced_outliner_snapshot_.reset();
    selection_synced_ = false;
    properties_synced_ = false;
    synced_timeline_ = {};
    timeline_doc_revision_.reset();
    status_synced_ = false;
    synced_status_items_.clear();
    synced_agent_revision_.reset();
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
    if (web_running()) bridge_->poll();
    if (agent_) agent_->poll();
}

void Session::sync_agent() {
    const auto& state = agent_->snapshot();
    if (synced_agent_revision_ != state.revision) {
        bridge_->publish_agent(agent_snapshot_json(state));
        synced_agent_revision_ = state.revision;
    }
}

void Session::sync_timeline(bool force) {
    const auto revision = document_.revision();
    bool changed = timeline_doc_revision_ != revision;
    auto& state = synced_timeline_;
    if (web_hooks_.timeline_state) {
        auto next = web_hooks_.timeline_state();
        if (!next) return;
        if (!web_hooks_.on_timeline_command && !web_timeline().transport().exact_range()) next->can_play = false;
        if (!force && !changed && same_timeline(state, *next)) return;
        state = std::move(*next);
    } else {
        const auto& timeline = web_timeline();
        if (changed || state.sequence_id != timeline.sequence()) {
            update_key_times(state, document_, timeline.sequence());
            changed = true;
        }
        if (update_transport(state, timeline.transport())) changed = true;
        if (timeline.attached() && !web_hooks_.on_timeline_command) {
            const auto& selection = timeline.selection();
            if (!state.selection || timeline_selection_revision_ != selection.revision()) {
                if (!state.selection || state.selection->primary != selection.primary() ||
                        state.selection->objects != selection.objects()) {
                    if (!state.selection) state.selection.emplace();
                    state.selection->primary = selection.primary();
                    state.selection->objects = selection.objects();
                    changed = true;
                }
                timeline_selection_revision_ = selection.revision();
            }
        } else if (state.selection) {
            state.selection.reset();
            changed = true;
        }
        if (!force && !changed) return;
    }
    bridge_->publish_timeline(state);
    timeline_doc_revision_ = revision;
}

void Session::sync_web() {
    if (!web_running()) return;

    if (web_hooks_.share_agent) sync_agent();

    if (public_web_context_) {
        const auto revision = public_web_context_->revision();
        web_hooks_.update_public_context_keys(*public_web_context_);
        if (public_web_context_->revision() != revision) bridge_->publish_context_keys();
    }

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

    sync_timeline();

    std::optional<std::vector<UiStatusBarItemConfig>> next_status;
    if (web_hooks_.status_bar) {
        next_status = web_hooks_.status_bar();
    } else {
        std::vector<UiStatusBarItemConfig> items;
        std::string alert;
        if (const auto refusal = web_timeline().take_refusal()) alert = refusal->reason;
        if (!alert.empty()) items.push_back({"status.alert", alert, {}, {}, 200, false, true});
        items.push_back(
            {"status.document", undo_.modified() ? message("Unsaved changes") : message("Saved"), {}, {}, 100, false, false});
        if (undo_.can_undo()) {
            items.push_back({"status.undo", localize("Undo: {label}", {{"label", localize(undo_.undo_label())}}), {},
                "edit.undo", 50, true, false});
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
