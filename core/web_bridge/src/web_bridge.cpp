#include <rmlui_visual/web_bridge.hpp>

#include "http_ws_server.hpp"

#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/operators.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using web_bridge_detail::HttpWsServer;
using web_bridge_detail::WsEvent;

constexpr std::size_t max_history_entries = 256;
constexpr std::size_t max_history_bytes = 32 * 1024 * 1024;

// Limit nesting before the MessagePack reader recursively builds the DOM.
struct MessageDepth : nlohmann::json_sax<Json> {
    std::size_t depth = 0;
    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(number_integer_t) override { return true; }
    bool number_unsigned(number_unsigned_t) override { return true; }
    bool number_float(number_float_t, const string_t&) override { return true; }
    bool string(string_t&) override { return true; }
    bool binary(binary_t&) override { return true; }
    bool start_object(std::size_t) override { return ++depth <= 64; }
    bool key(string_t&) override { return true; }
    bool end_object() override { --depth; return true; }
    bool start_array(std::size_t) override { return ++depth <= 64; }
    bool end_array() override { --depth; return true; }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }
};

Json decode(const Bytes& bytes) {
    MessageDepth depth;
    if (!Json::sax_parse(bytes, &depth, Json::input_format_t::msgpack)) return Json();
    return Json::from_msgpack(bytes, true, false);
}

std::optional<std::uint64_t> parse_resume_generation(std::string_view query) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto part = query.substr(0, amp);
        const auto eq = part.find('=');
        if (eq != std::string_view::npos && part.substr(0, eq) == "resume_broadcast_generation") {
            const auto val = part.substr(eq + 1);
            if (val.empty()) return {};
            std::uint64_t generation = 0;
            const auto parsed = std::from_chars(val.data(), val.data() + val.size(), generation);
            if (parsed.ec != std::errc() || parsed.ptr != val.data() + val.size() || generation == 0) return {};
            return generation;
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

Json vec3_json(const Vec3& value) {
    return Json::array({value.x, value.y, value.z});
}

Json value_json(const DocumentValue& value) {
    return std::visit([](const auto& v) -> Json {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::int64_t>) return {{"$type", "int"}, {"value", v}};
        else if constexpr (std::is_same_v<T, Vec3>) return {{"$type", "vec3"}, {"value", vec3_json(v)}};
        else if constexpr (std::is_same_v<T, Transform>)
            return {{"$type", "transform"}, {"translation", vec3_json(v.translation)},
                {"rotation", vec3_json(v.rotation_degrees)}, {"scale", vec3_json(v.scale)}};
        else if constexpr (std::is_same_v<T, DocumentColor>) return {{"$type", "color"}, {"value", format_color(v)}};
        else if constexpr (std::is_same_v<T, Ref>) return {{"$type", "ref"}, {"id", v.id}};
        else if constexpr (std::is_same_v<T, Time>) return {{"$type", "time"}, {"flicks", v.flicks}};
        else return v;
    }, value);
}

std::int64_t read_integer(const Json& value) {
    if (!value.is_number_integer() || (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())))
        throw std::invalid_argument("Expected a signed 64-bit integer");
    return value.get<std::int64_t>();
}

double read_real(const Json& value) {
    const auto result = value.get<double>();
    if (!std::isfinite(result)) throw std::invalid_argument("Expected a finite number");
    return result;
}

Vec3 read_vec3(const Json& value) {
    if (!value.is_array() || value.size() != 3) throw std::invalid_argument("Expected three vector components");
    return {read_real(value[0]), read_real(value[1]), read_real(value[2])};
}

DocumentValue read_value(const Json& value, std::optional<ParameterType> expected) {
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_integer() && expected != ParameterType::Real) return read_integer(value);
    if (value.is_number()) return read_real(value);
    if (value.is_array()) return read_vec3(value);
    if (value.is_string() && expected != ParameterType::Color) return value.get<std::string>();

    const auto type = value.is_string() ? std::string("color") : value.at("$type").get<std::string>();
    if (type == "int") return read_integer(value.at("value"));
    if (type == "vec3") return read_vec3(value.at("value"));
    if (type == "transform")
        return Transform{read_vec3(value.at("translation")), read_vec3(value.at("rotation")),
            read_vec3(value.at("scale"))};
    if (type == "color") {
        const auto color = parse_color((value.is_string() ? value : value.at("value")).get<std::string>());
        if (color) return *color;
    }
    if (type == "ref") return Ref{value.at("id").get<std::string>()};
    if (type == "time") return Time{read_integer(value.at("flicks"))};
    throw std::invalid_argument("Invalid document value");
}

OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description) {
    OperatorParams params;
    const auto values = message.find("params");
    if (values == message.end()) return params;
    if (!values->is_object()) throw std::invalid_argument("Expected an operator parameter map");
    for (const auto& [key, value] : values->items()) {
        std::optional<ParameterType> expected;
        if (description) {
            const auto& parameters = description->parameters;
            const auto param = std::find_if(parameters.begin(), parameters.end(),
                [&](const OperatorParameter& item) { return item.name == key; });
            if (param != parameters.end()) expected = param->type;
        }
        params.emplace(key, read_value(value, expected));
    }
    return params;
}

ActionContext read_context(const Json& message) {
    const auto context = message.find("context");
    if (context == message.end()) return {};
    return {context->value("view", ""), context->value("scope", ""), context->value("item", ""),
        context->value("documentScope", ""), context->value("documentItem", "")};
}

Json object_json(const Document& document, const std::string& id) {
    auto properties = Json::object();
    for (const auto& [name, value] : document.properties(id)) properties[name] = value_json(value);
    return {{"id", id}, {"type", document.type(id)}, {"parent", document.parent(id)},
        {"children", document.children(id)}, {"properties", std::move(properties)}};
}

Json objects_json(const Document& document) {
    auto objects = Json::object();
    for (const auto& id : document.preorder()) objects[id] = object_json(document, id);
    return objects;
}

Json document_snapshot(const Document& document) {
    return {{"type", "DocumentSnapshotMessage"}, {"revision", document.revision()}, {"roots", document.roots()},
        {"objects", objects_json(document)}};
}

Json layout_snapshot(const ViewLayout& layout) {
    return {{"type", "LayoutSnapshotMessage"}, {"snapshot", layout.serialize()}};
}

const char* theme_type(ColorThemeType type) {
    switch (type) {
    case ColorThemeType::Light: return "light";
    case ColorThemeType::HighContrastDark: return "hc";
    case ColorThemeType::HighContrastLight: return "hcLight";
    default: return "dark";
    }
}

Json theme_tokens(const ColorTheme& theme, const ColorCustomizations& customizations) {
    auto colors = Json::object();
    auto overrides = Json::object();
    for (const auto& [id, color] : theme.colors) colors[id] = css_color(color);
    for (const auto& [id, color] : customizations) overrides[id] = color ? Json(css_color(*color)) : Json(nullptr);
    return {{"type", "ThemeTokensMessage"},
        {"theme", {{"name", theme.label}, {"type", theme_type(theme.type)}, {"colors", std::move(colors)}}},
        {"customizations", std::move(overrides)}};
}

// Use the UI config serializer so live view data and config bindings carry the same field names and values.
Json binding_json(UiViewBinding binding) {
    UiConfig config;
    config.view_bindings.emplace("view", std::move(binding));
    return Json::parse(serialize_ui_config_json(config)).at("views").at("view");
}

Json selection_json(const WebSelectionState& selection) {
    return {{"type", "SelectionSnapshotMessage"}, {"primary", selection.primary}, {"objects", selection.objects}};
}

Json timeline_json(const WebTimelineState& timeline) {
    return {{"type", "TimelineStateMessage"}, {"sequenceId", timeline.sequence_id},
        {"timeFlicks", timeline.time_flicks}, {"startFlicks", timeline.start_flicks},
        {"durationFlicks", timeline.duration_flicks}, {"rateNumerator", timeline.rate_numerator},
        {"rateDenominator", timeline.rate_denominator}, {"playing", timeline.playing}, {"loop", timeline.loop},
        {"keyTimesFlicks", timeline.key_times_flicks}};
}

Json status_bar_json(const std::vector<UiStatusBarItemConfig>& items) {
    UiConfig config;
    config.status_bar = items;
    return {{"type", "StatusBarSnapshotMessage"},
        {"items", Json::parse(serialize_ui_config_json(config)).at("contributions").at("statusBar")}};
}

Json evaluated_json(const Document& document, const EvaluatedView& view) {
    auto values = Json::object();
    for (const auto& id : document.preorder()) {
        Json driven = Json::object();
        for (const auto& [name, stored] : document.properties(id)) {
            (void)stored;
            if (!view.driver(id, name)) continue;
            if (const auto* value = view.get(id, name)) driven[name] = value_json(*value);
        }
        if (!driven.empty()) values[id] = std::move(driven);
    }
    return {{"type", "EvaluatedValuesMessage"}, {"revision", view.revision()}, {"timeFlicks", view.time().flicks},
        {"values", std::move(values)}};
}

} // namespace

class WebBridge::Impl {
public:
    struct HistoryEntry {
        std::uint64_t generation = 0;
        Bytes payload;
    };

    Impl(WebBridgeOptions options, WebBridgeHost host, std::optional<std::string> config_text)
        : host(std::move(host)),
          config_message(config_text ? Json{{"type", "WorkbenchConfigMessage"}, {"config", Json::parse(*config_text)}} :
              Json()),
          default_theme(options.ui_config ? resolve_ui_config_theme(*options.ui_config) :
              builtin_color_theme(BuiltinTheme::Dark2026)),
          theme(theme_tokens(this->host.theme ? *this->host.theme : default_theme, [&] {
              auto customization = options.ui_config ? options.ui_config->theme.customizations : ColorCustomizations{};
              for (const auto& [id, color] : this->host.color_customizations) customization[id] = color;
              return customization;
          }())),
          server({std::move(options.host), options.port, std::move(options.static_dir), std::move(config_text),
              this->host.on_wake, std::move(options.auth_token), this->host.on_http_request}) {}

    WebBridgeHost host;
    const Json config_message;
    const ColorTheme default_theme;
    Json theme;
    HttpWsServer server;
    std::uint64_t generation = 1;
    bool ever_replayed = false;
    std::size_t subscription = 0;
    // Only clients that have queued their initial replay or resume can receive incremental broadcasts.
    std::vector<std::uint64_t> ready;
    std::deque<HistoryEntry> history;
    std::size_t history_bytes = 0;
    std::map<std::string, Json, std::less<>> collections, panels;
    Json selection_state, timeline_state, status_bar_state;
    std::map<std::string, std::string, std::less<>> parents;
    std::vector<Json> patches;

    bool start(std::string* error);
    void stop();
    void poll();
    void record_patch(const DocumentChange& change);
    void reset_parents();
    void flush_patches();
    void replay(std::uint64_t client);
    void connect_client(std::uint64_t client, std::string_view query);
    void dispatch(const WsEvent& event);
    Bytes pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay = std::nullopt);
    void record_history(std::uint64_t batch_generation, const Bytes& bytes);
    void broadcast(Json messages);
    void publish(Json message);
    void layout_changed();
};

bool WebBridge::Impl::start(std::string* error) {
    if (server.running()) return server.start(error);
    stop();
    if (!server.start(error)) return false;
    if (host.document) {
        try {
            reset_parents();
            subscription = host.document->subscribe([this](const DocumentChange& change) { record_patch(change); });
        } catch (...) {
            stop();
            throw;
        }
    }
    return true;
}

void WebBridge::Impl::stop() {
    if (subscription) {
        host.document->unsubscribe(subscription);
        subscription = 0;
    }
    server.stop();
    ready.clear();
    history.clear();
    history_bytes = 0;
    ever_replayed = false;
    generation = 1;
    patches.clear();
    parents.clear();
}

void WebBridge::Impl::reset_parents() {
    parents.clear();
    for (const auto& id : host.document->preorder()) parents.emplace(id, host.document->parent(id));
}

void WebBridge::Impl::record_patch(const DocumentChange& report) {
    const auto& document = *host.document;
    const bool track = !ready.empty() || ever_replayed;
    auto changes = Json::array();
    auto objects = Json::object();
    auto property_patches = Json::object();
    if (report.replaced) {
        reset_parents();
        if (track) objects = objects_json(document);
    } else {
        std::set<std::string> touched;
        for (const auto& change : report.changes) {
            const auto& id = change.id;
            const bool exists = document.contains(id);
            const auto previous = parents.find(id);
            if (change.created || change.removed || change.moved) {
                if (previous != parents.end()) {
                    if (track && document.contains(previous->second)) touched.insert(previous->second);
                    parents.erase(previous);
                }
                if (exists) {
                    const auto next = document.parent(id);
                    if (track && document.contains(next)) touched.emplace(next);
                    parents.emplace(id, next);
                }
            } else if (!exists && previous != parents.end()) {
                if (document.contains(previous->second)) {
                    if (track) touched.insert(previous->second);
                    parents.erase(previous);
                } else {
                    parents.erase(previous);
                }
            }
            if (track) {
                changes.push_back({{"id", id}, {"created", change.created && exists}, {"removed", !exists},
                    {"moved", change.moved}, {"properties", change.properties}});
                if (!change.created && !change.removed && !change.moved && exists && !change.properties.empty()) {
                    auto& patch_props = property_patches[id];
                    if (!patch_props.is_object()) patch_props = Json::object();
                    for (const auto& prop : change.properties) {
                        if (const auto* val = document.get(id, prop)) patch_props[prop] = value_json(*val);
                        else patch_props[prop] = nullptr;
                    }
                } else {
                    touched.insert(id);
                }
            }
        }
        if (track) {
            for (const auto& id : touched) {
                property_patches.erase(id);
                if (document.contains(id)) objects[id] = object_json(document, id);
            }
        }
    }
    if (track) {
        Json msg = {{"type", "DocumentPatchMessage"}, {"revision", report.revision}, {"replaced", report.replaced},
            {"roots", document.roots()}, {"changes", std::move(changes)}, {"objects", std::move(objects)}};
        if (!property_patches.empty()) msg["propertyPatches"] = std::move(property_patches);
        patches.push_back(std::move(msg));
    }
}

Bytes WebBridge::Impl::pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay) {
    const auto seconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    Json batch = {{"messages", std::move(messages)}, {"timestampSec", seconds},
        {"broadcastGeneration", batch_generation}};
    if (replay) batch["replayBroadcast"] = *replay;
    return Json::to_msgpack(batch);
}

void WebBridge::Impl::record_history(std::uint64_t batch_generation, const Bytes& bytes) {
    if (bytes.size() > max_history_bytes) {
        history.clear();
        history_bytes = 0;
        return;
    }
    while (!history.empty() &&
            (history.size() >= max_history_entries || history_bytes + bytes.size() > max_history_bytes)) {
        history_bytes -= history.front().payload.size();
        history.pop_front();
    }
    history_bytes += bytes.size();
    history.push_back({batch_generation, bytes});
}

void WebBridge::Impl::broadcast(Json messages) {
    if (!ever_replayed && ready.empty()) return;
    const auto next_gen = ++generation;
    auto bytes = pack(std::move(messages), next_gen);
    record_history(next_gen, bytes);
    if (!ready.empty()) server.broadcast_binary_to(ready, bytes);
}

void WebBridge::Impl::flush_patches() {
    if (patches.empty()) return;
    if (ever_replayed || !ready.empty()) broadcast(std::move(patches));
    patches.clear();
}

void WebBridge::Impl::publish(Json message) {
    flush_patches();
    if (!ever_replayed && ready.empty()) return;
    auto messages = Json::array();
    messages.push_back(std::move(message));
    broadcast(std::move(messages));
}

void WebBridge::Impl::replay(std::uint64_t client) {
    auto messages = Json::array();
    if (!config_message.is_null()) messages.push_back(config_message);
    messages.push_back(theme);
    if (host.layout) messages.push_back(layout_snapshot(*host.layout));
    if (host.document) messages.push_back(document_snapshot(*host.document));
    for (const auto& item : collections) messages.push_back(item.second);
    for (const auto& item : panels) messages.push_back(item.second);
    if (!selection_state.is_null()) messages.push_back(selection_state);
    if (!timeline_state.is_null()) messages.push_back(timeline_state);
    if (!status_bar_state.is_null()) messages.push_back(status_bar_state);
    if (host.document && host.evaluated) messages.push_back(evaluated_json(*host.document, *host.evaluated));
    server.send_binary(client, pack(std::move(messages), generation, true));
    ever_replayed = true;
    ready.push_back(client);
}

void WebBridge::Impl::connect_client(std::uint64_t client, std::string_view query) {
    if (ever_replayed) {
        if (const auto resume = parse_resume_generation(query)) {
            const bool up_to_date = *resume == generation;
            const bool covered = *resume < generation && !history.empty() &&
                history.front().generation <= *resume + 1;
            if (up_to_date || covered) {
                server.send_binary(client, pack(Json::array(), *resume, false));
                if (covered) {
                    for (const auto& entry : history)
                        if (entry.generation > *resume) server.send_binary(client, entry.payload);
                }
                ready.push_back(client);
                return;
            }
        }
    }
    replay(client);
}

void WebBridge::Impl::layout_changed() {
    if (host.on_layout_changed) host.on_layout_changed();
    publish(layout_snapshot(*host.layout));
}

void WebBridge::Impl::dispatch(const WsEvent& event) {
    const auto message = decode(event.payload);
    if (!message.is_object()) return;
    const auto type = message.value("type", "");
    if (type == "WorkbenchActionInvokeMessage") {
        if (!host.actions) return;
        const auto before = host.layout ? host.layout->serialize() : std::string();
        host.actions->invoke(message.at("id").get<std::string>(), read_context(message));
        if (host.layout && before != host.layout->serialize()) layout_changed();
    } else if (type == "WorkbenchOperatorInvokeMessage") {
        if (!host.operators) return;
        const auto id = message.at("id").get<std::string>();
        host.operators->run(id, read_params(message, host.operators->describe(id)), read_context(message));
    } else if (type == "WorkbenchLayoutUpdateMessage") {
        if (host.layout && host.layout->restore(message.at("snapshot").get<std::string>())) layout_changed();
    } else if (type == "WorkbenchUndoRedoMessage") {
        if (!host.undo) return;
        const auto operation = message.value("operation", message.value("action", ""));
        if (operation == "undo") host.undo->undo();
        if (operation == "redo") host.undo->redo();
    } else if (type == "WorkbenchPropertyChangeMessage") {
        if (host.on_property_change)
            host.on_property_change(message.at("viewId").get<std::string>(), message.at("fieldId").get<std::string>(),
                message.value("value", Json()).dump(), message.value("draft", ""));
    } else if (type == "WorkbenchCollectionInteractionMessage") {
        if (host.on_collection_interaction)
            host.on_collection_interaction(message.at("viewId").get<std::string>(), message.at("rowId").get<std::string>(),
                message.value("expandToggle", false));
    } else if (type == "WorkbenchSelectionUpdateMessage") {
        if (host.on_selection_change) {
            WebSelectionState selection;
            selection.primary = message.value("primary", "");
            if (const auto objects = message.find("objects"); objects != message.end()) {
                if (!objects->is_array()) throw std::invalid_argument("Expected selection objects array");
                for (const auto& item : *objects) selection.objects.push_back(item.get<std::string>());
            }
            host.on_selection_change(selection);
        }
    } else if (type == "WorkbenchTimelineCommandMessage") {
        if (host.on_timeline_command) {
            WebTimelineCommand command;
            command.command = message.at("command").get<std::string>();
            if (const auto flicks = message.find("timeFlicks"); flicks != message.end() && !flicks->is_null())
                command.time_flicks = read_integer(*flicks);
            if (const auto frames = message.find("frames"); frames != message.end() && !frames->is_null())
                command.frames = read_integer(*frames);
            host.on_timeline_command(command);
        }
    } else if (host.on_custom_message) {
        host.on_custom_message(event.client_id, event.payload);
    }
}

void WebBridge::Impl::poll() {
    flush_patches();
    for (const auto& event : server.drain_events()) {
        if (event.kind == WsEvent::Connected) {
            connect_client(event.client_id, event.query);
        } else if (event.kind == WsEvent::Disconnected) {
            ready.erase(std::remove(ready.begin(), ready.end(), event.client_id), ready.end());
        } else {
            try {
                dispatch(event);
            } catch (const std::exception&) {
                // Invalid inputs and refused edits leave the connection usable.
            }
            flush_patches();
        }
    }
}

WebBridge::WebBridge(WebBridgeOptions options, WebBridgeHost host) {
    auto config_text = options.ui_config ? std::optional(serialize_ui_config_json(*options.ui_config)) : std::nullopt;
    impl_ = std::make_unique<Impl>(std::move(options), std::move(host), std::move(config_text));
}
WebBridge::~WebBridge() { stop(); }
bool WebBridge::start(std::string* error) { return impl_->start(error); }
void WebBridge::stop() { impl_->stop(); }
bool WebBridge::running() const { return impl_->server.running(); }
std::uint16_t WebBridge::port() const { return impl_->server.bound_port(); }
std::size_t WebBridge::client_count() const { return impl_->server.client_count(); }
void WebBridge::poll() { impl_->poll(); }

void WebBridge::publish_theme(const ColorTheme* theme, const ColorCustomizations& customizations) {
    impl_->theme = theme_tokens(theme ? *theme : impl_->default_theme, customizations);
    impl_->publish(impl_->theme);
}

void WebBridge::publish_layout() {
    if (impl_->host.layout) impl_->publish(layout_snapshot(*impl_->host.layout));
}

void WebBridge::publish_collection(const CollectionSnapshot& snapshot) {
    UiViewBinding binding;
    binding.kind = UiViewKind::Collection;
    binding.collection = snapshot;
    auto& message = impl_->collections[snapshot.id];
    message = {{"type", "CollectionSnapshotMessage"}, {"viewId", snapshot.id},
        {"snapshot", binding_json(std::move(binding)).at("collection")}};
    impl_->publish(message);
}

void WebBridge::publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields) {
    UiViewBinding binding;
    binding.kind = UiViewKind::PropertyPanel;
    binding.fields = fields;
    auto& message = impl_->panels[std::string(view_id)];
    message = {{"type", "PropertyPanelMessage"}, {"viewId", view_id},
        {"fields", binding_json(std::move(binding)).value("fields", Json::array())}};
    impl_->publish(message);
}

void WebBridge::publish_document_snapshot() {
    if (impl_->host.document) impl_->publish(document_snapshot(*impl_->host.document));
}

void WebBridge::publish_selection(const WebSelectionState& selection) {
    impl_->selection_state = selection_json(selection);
    impl_->publish(impl_->selection_state);
}

void WebBridge::publish_timeline(const WebTimelineState& timeline) {
    impl_->timeline_state = timeline_json(timeline);
    impl_->publish(impl_->timeline_state);
}

void WebBridge::publish_status_bar(const std::vector<UiStatusBarItemConfig>& items) {
    impl_->status_bar_state = status_bar_json(items);
    impl_->publish(impl_->status_bar_state);
}

void WebBridge::publish_evaluated() {
    if (impl_->host.document && impl_->host.evaluated)
        impl_->publish(evaluated_json(*impl_->host.document, *impl_->host.evaluated));
}

void WebBridge::broadcast_viser_message_msgpack(std::string_view message_type, const Bytes& bytes) {
    auto message = decode(bytes);
    if (!message.is_object()) return;
    message["type"] = message_type;
    impl_->publish(std::move(message));
}

} // namespace rmlui_visual
