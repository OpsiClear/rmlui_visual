#include "web_bridge_impl.hpp"

#include <rmlui_visual/detail/ui_config_json.hpp>

#include <algorithm>
#include <chrono>
#include <random>
#include <set>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

using namespace web_bridge_detail;

namespace {

constexpr std::size_t max_history_entries = 256;
constexpr std::size_t max_history_bytes = 32 * 1024 * 1024;

std::string make_session_id() {
    std::random_device rd;
    const auto now = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    std::seed_seq seed{rd(), rd(), static_cast<unsigned>(now & 0xffffffffu), static_cast<unsigned>(now >> 32)};
    std::mt19937_64 rng(seed);
    constexpr char hex[] = "0123456789abcdef";
    std::string out(32, '0');
    for (int part = 0; part < 2; ++part) {
        std::uint64_t v = rng();
        for (int i = 0; i < 16; ++i) {
            out[static_cast<std::size_t>(part * 16 + i)] = hex[(v >> (60 - i * 4)) & 0xf];
        }
    }
    return out;
}

} // namespace

WebBridge::Impl::Impl(WebBridgeOptions options, WebBridgeHost host, std::optional<std::string> config_text)
    : host(std::move(host)),
      share_agent(this->host.on_agent_command && !options.auth_token.empty()),
      share_agent_tools(this->host.on_agent_tool && !options.auth_token.empty()),
      allow_action(std::move(options.allow_action)),
      config_message(options.ui_config ? Json{{"type", protocol::msg_workbench_config},
          {"config", ui_config_detail::write_config(*options.ui_config, ui_config_detail::PixelEncoding::Binary)}} :
          Json()),
      default_theme(options.ui_config ? resolve_ui_config_theme(*options.ui_config) :
          builtin_color_theme(BuiltinTheme::Obsidian)),
      blobs(std::make_shared<BlobStore>()),
      server({std::move(options.host), options.port, std::move(options.static_dir), std::move(config_text),
          this->host.on_wake, std::move(options.auth_token),
          make_http_handler(blobs, this->host.on_http_request)}),
      session_id(make_session_id()) {
    auto customizations = options.ui_config ? std::move(options.ui_config->theme.customizations) :
        ColorCustomizations{};
    for (const auto& [id, color] : this->host.color_customizations) customizations[id] = color;
    set_theme(this->host.theme, customizations);
    for (const auto& [preset, colors] : this->host.preset_colors)
        theme["theme"]["presetColors"][preset] = theme_colors(colors);
}

bool WebBridge::Impl::start(std::string* error) {
    if ((host.on_agent_command && !share_agent) || (host.on_agent_tool && !share_agent_tools)) {
        if (error) *error = "Sharing the assistant requires a web authentication token";
        return false;
    }
    if (server.running()) return server.start(error);
    reset_runtime();
    session_id = make_session_id();
    if (!server.start(error)) return false;
    if (host.document) {
        try {
            reset_parents();
            subscription = host.document->subscribe([this](const DocumentChange& change) { record_patch(change); });
        } catch (...) {
            reset_runtime();
            throw;
        }
    }
    return true;
}

void WebBridge::Impl::reset_runtime() {
    ++runtime_epoch;
    current_client.reset();
    dialog_requests.clear();
    if (subscription) {
        host.document->unsubscribe(subscription);
        subscription = 0;
    }
    server.stop();
    for (const auto client : std::exchange(ready, {})) notify_disconnect(client);
    history.clear();
    history_bytes = 0;
    resume_floor = 1;
    agent_generation = 0;
    stream_generation = 0;
    ever_replayed = false;
    layout_state.clear();
    generation = 1;
    patches.clear();
    patches_bytes = 0;
    parents.clear();
    stream_state = Json();
    blobs->clear();
}

void WebBridge::Impl::stop() {
    reset_runtime();
    agent_state = Json();
    dialog = Json();
    action_states_state = Json();
    context_keys_state = Json();
}

void WebBridge::Impl::reset_parents() {
    parents.clear();
    for (const auto& id : host.document->preorder()) parents.emplace(id, host.document->parent(id));
    blobs->index_document(*host.document);
}

void WebBridge::Impl::record_patch(const DocumentChange& report) {
    const auto& document = *host.document;
    const bool track = !ready.empty() || ever_replayed;
    auto changes = Json::array();
    auto objects = Json::object();
    auto property_patches = Json::object();
    if (report.replaced) {
        reset_parents();
        if (track) objects = objects_json(document, blobs.get());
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
                        if (const auto* val = document.get(id, prop)) patch_props[prop] = value_json(*val, blobs.get());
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
                if (document.contains(id)) objects[id] = object_json(document, id, blobs.get());
            }
        }
    }
    if (track) {
        static constexpr std::size_t max_pending_patches = 2048;
        static constexpr std::size_t max_pending_patch_bytes = 16u * 1024 * 1024;
        const std::size_t est_bytes = 128 + changes.size() * 64 + objects.size() * 256 + property_patches.size() * 128;
        if (patches.size() >= max_pending_patches || patches_bytes + est_bytes > max_pending_patch_bytes) {
            patches.clear();
            patches_bytes = 0;
            history.clear();
            history_bytes = 0;
            const auto next_gen = ++generation;
            resume_floor = next_gen;
            if (!ready.empty()) {
                server.broadcast_binary_to(ready,
                    pack(Json::array({document_snapshot(document, blobs.get())}), next_gen));
            }
            return;
        }
        Json msg = {{"type", protocol::msg_document_patch}, {"revision", report.revision}, {"replaced", report.replaced},
            {"roots", document.roots()}, {"changes", std::move(changes)}, {"objects", std::move(objects)}};
        if (!property_patches.empty()) msg["propertyPatches"] = std::move(property_patches);
        patches_bytes += est_bytes;
        patches.push_back(std::move(msg));
    }
}

WebBridge::Impl::Bytes WebBridge::Impl::pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay) {
    const auto seconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    Json batch = {{"messages", std::move(messages)}, {"timestampSec", seconds},
        {"broadcastGeneration", batch_generation}, {"sessionId", session_id}};
    if (replay) batch["replayBroadcast"] = *replay;
    return Json::to_msgpack(batch);
}

void WebBridge::Impl::record_history(std::uint64_t batch_generation, const Bytes& bytes) {
    if (bytes.size() > max_history_bytes) {
        history.clear();
        history_bytes = 0;
        resume_floor = batch_generation;
        return;
    }
    while (!history.empty() &&
            (history.size() >= max_history_entries || history_bytes + bytes.size() > max_history_bytes)) {
        resume_floor = history.front().generation;
        history_bytes -= history.front().payload.size();
        history.pop_front();
    }
    history_bytes += bytes.size();
    history.push_back({batch_generation, bytes});
}

void WebBridge::Impl::broadcast(Json messages, std::optional<std::uint64_t> except) {
    if (!ever_replayed && ready.empty()) return;
    const auto next_gen = ++generation;
    auto bytes = pack(std::move(messages), next_gen);
    record_history(next_gen, bytes);
    if (ready.empty()) return;
    if (!except) return server.broadcast_binary_to(ready, bytes);
    if (ready.size() > 1) {
        std::vector<std::uint64_t> peers;
        peers.reserve(ready.size() - 1);
        for (const auto client : ready)
            if (client != *except) peers.push_back(client);
        server.broadcast_binary_to(peers, bytes);
    }
}

void WebBridge::Impl::flush_patches() {
    if (patches.empty()) return;
    if (ever_replayed || !ready.empty()) broadcast(std::move(patches));
    patches.clear();
    patches_bytes = 0;
}

void WebBridge::Impl::send_direct(std::uint64_t client, Json message) {
    flush_patches();
    auto messages = Json::array();
    messages.push_back(std::move(message));
    server.send_binary(client, pack(std::move(messages), generation));
}

void WebBridge::Impl::send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id,
        bool done, std::string_view reason, std::string_view error, const std::vector<std::string>& created) {
    send_direct(client, {
        {"type", protocol::msg_workbench_operator_result},
        {"requestId", request_id},
        {"id", id},
        {"done", done},
        {"reason", reason},
        {"error", error},
        {"created", created},
    });
}

void WebBridge::Impl::replay(std::uint64_t client) {
    auto messages = Json::array();
    if (!config_message.is_null()) messages.push_back(config_message);
    messages.push_back(theme);
    if (host.layout) {
        auto snapshot = host.layout->serialize();
        // A late joiner can see an unsynced native edit. No single baseline then covers every peer.
        if (!ever_replayed) layout_state = snapshot;
        else if (layout_state != snapshot) layout_state.clear();
        messages.push_back(layout_snapshot(std::move(snapshot)));
    }
    if (host.document) messages.push_back(document_snapshot(*host.document, blobs.get()));
    for (const auto& item : collections) messages.push_back(item.second);
    for (const auto& item : panels) messages.push_back(item.second);
    for (const auto& item : tables) messages.push_back(item.second);
    for (const auto& item : jobs) messages.push_back(item.second);
    for (const auto& item : viewports) messages.push_back(item.second);
    if (!editor_state.is_null()) messages.push_back(editor_state);
    if (!agent_state.is_null()) messages.push_back(agent_state);
    if (!dialog.is_null()) messages.push_back(dialog);
    if (!selection_state.is_null()) messages.push_back(selection_state);
    if (!timeline_state.is_null()) messages.push_back(timeline_state);
    if (!status_bar_state.is_null()) messages.push_back(status_bar_state);
    if (host.document && host.evaluated) messages.push_back(evaluated_json(*host.document, *host.evaluated, blobs.get()));
    if (!stream_state.is_null()) messages.push_back(stream_state);
    if (!action_states_state.is_null()) {
        messages.push_back(action_states_state);
    } else if (host.actions) {
        auto states = action_states_json(*host.actions, {}, allow_action);
        if (!states.at("states").empty()) {
            action_states_state = states;
            messages.push_back(std::move(states));
        }
    }
    if (!context_keys_state.is_null()) {
        messages.push_back(context_keys_state);
    } else if (host.context_keys) {
        auto keys = context_keys_json(*host.context_keys);
        if (!keys.at("keys").empty()) {
            context_keys_state = keys;
            messages.push_back(std::move(keys));
        }
    }
    server.send_binary(client, pack(std::move(messages), generation, true));
    ever_replayed = true;
    ready.push_back(client);
}

void WebBridge::Impl::connect_client(std::uint64_t client, std::string_view query) {
    const auto resume_sid = parse_query_param(query, "resume_session_id");
    const bool session_ok = !resume_sid || *resume_sid == session_id;
    if (ever_replayed && session_ok) {
        const auto resume = parse_resume_generation(query);
        if (resume && *resume >= resume_floor && *resume <= generation) {
            server.send_binary(client, pack(Json::array(), *resume, false));
            auto entry = history.begin();
            const auto send_through = [&](std::uint64_t last) {
                for (; entry != history.end() && entry->generation <= last; ++entry)
                    if (entry->generation > *resume) server.send_binary(client, entry->payload);
            };
            if (agent_generation > *resume && !stream_state.is_null() && stream_generation > *resume) {
                if (agent_generation <= stream_generation) {
                    send_through(agent_generation);
                    server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
                    send_through(stream_generation);
                    server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
                } else {
                    send_through(stream_generation);
                    server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
                    send_through(agent_generation);
                    server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
                }
            } else if (agent_generation > *resume) {
                send_through(agent_generation);
                server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
            } else if (!stream_state.is_null() && stream_generation > *resume) {
                send_through(stream_generation);
                server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
            }
            if (*resume < generation) send_through(generation);
            ready.push_back(client);
            return;
        }
    }
    replay(client);
}

void WebBridge::Impl::notify_disconnect(std::uint64_t client) noexcept {
    dialog_requests.erase(client);
    if (!host.on_disconnect) return;
    try {
        host.on_disconnect(client);
    } catch (...) {
        // Finish tearing down the other clients even when stop runs from the destructor.
    }
}

void WebBridge::Impl::publish_layout(std::string snapshot, std::string_view request_id) {
    if (!ever_replayed) return;
    // Only the sender gets the acknowledgement. Other peers and resume history get the same
    // canonical layout at the same generation, without this connection's request ID.
    if (request_id.empty() || snapshot != layout_state) {
        layout_state = std::move(snapshot);
        publish(layout_snapshot(layout_state), request_id.empty() ? std::nullopt : current_client);
    }
    if (!request_id.empty() && current_client)
        send_direct(*current_client, layout_snapshot(layout_state, request_id));
}

void WebBridge::Impl::layout_changed(std::string_view request_id, std::string snapshot) {
    if (host.on_layout_changed) host.on_layout_changed();
    if (snapshot.empty() || host.on_layout_changed) snapshot = host.layout->serialize();
    publish_layout(std::move(snapshot), request_id);
}

void WebBridge::Impl::poll() {
    flush_patches();
    const auto epoch = runtime_epoch;
    for (const auto& event : server.drain_events()) {
        if (event.kind == WsEvent::Connected) {
            connect_client(event.client_id, event.query);
        } else if (event.kind == WsEvent::Disconnected) {
            const auto peer = std::find(ready.begin(), ready.end(), event.client_id);
            if (peer == ready.end()) continue;
            ready.erase(peer);
            notify_disconnect(event.client_id);
        } else {
            try {
                dispatch(event);
            } catch (const std::exception&) {
                // Invalid inputs and refused edits leave the connection usable.
            }
        }
        // A host callback can stop and even restart the bridge while this batch is being dispatched.
        if (runtime_epoch != epoch) return;
        flush_patches();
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
    impl_->set_theme(theme, customizations);
    impl_->publish(impl_->theme);
}

void WebBridge::publish_layout() {
    if (impl_->host.layout && impl_->ever_replayed) impl_->publish_layout(impl_->host.layout->serialize());
}

void WebBridge::sync_layout() {
    if (!impl_->host.layout || !impl_->ever_replayed) return;
    auto snapshot = impl_->host.layout->serialize();
    if (snapshot != impl_->layout_state) impl_->publish_layout(std::move(snapshot));
}

void WebBridge::publish_editor_session(const WebEditorSession& session) {
    impl_->editor_state = editor_snapshot(session);
    impl_->publish(impl_->editor_state);
}

void WebBridge::clear_editor_session() {
    if (impl_->editor_state.is_null()) return;
    impl_->editor_state = Json();
    impl_->publish(Json{{"type", protocol::msg_layout_snapshot}, {"snapshot", ""}, {"editorSession", nullptr}});
}

void WebBridge::publish_action_states(const ActionContext& context) {
    if (!impl_->host.actions || (!impl_->ever_replayed && impl_->ready.empty())) return;
    auto next = action_states_json(*impl_->host.actions, context, impl_->allow_action);
    if (next == impl_->action_states_state) return;
    impl_->action_states_state = next;
    impl_->publish(std::move(next));
}

void WebBridge::publish_context_keys() {
    if (!impl_->host.context_keys || (!impl_->ever_replayed && impl_->ready.empty())) return;
    auto next = context_keys_json(*impl_->host.context_keys);
    if (next == impl_->context_keys_state) return;
    impl_->context_keys_state = next;
    impl_->publish(std::move(next));
}

void WebBridge::publish_collection(const CollectionSnapshot& snapshot) {
    auto payload = ui_config_detail::write_collection(snapshot, ui_config_detail::PixelEncoding::Binary);
    auto& message = impl_->collections[snapshot.id];
    message = {{"type", protocol::msg_collection_snapshot}, {"viewId", snapshot.id}, {"snapshot", std::move(payload)}};
    impl_->publish(message);
}

void WebBridge::publish_table(const TableSnapshot& snapshot) {
    auto& message = impl_->tables[snapshot.view_id];
    message = table_json(snapshot);
    impl_->publish(message);
}

void WebBridge::remove_table(std::string_view view_id) {
    const auto it = impl_->tables.find(view_id);
    if (it == impl_->tables.end()) return;
    TableSnapshot empty;
    empty.view_id = std::string(view_id);
    empty.revision = it->second.at("revision").get<std::uint64_t>();
    impl_->tables.erase(it);
    auto message = table_json(empty);
    message["removed"] = true;
    impl_->publish(std::move(message));
}

void WebBridge::publish_jobs(const JobsSnapshot& snapshot) {
    auto& message = impl_->jobs[snapshot.view_id];
    message = jobs_json(snapshot);
    impl_->publish(message);
}

void WebBridge::publish_agent(std::string_view state_json) {
    if (!impl_->share_agent) return;
    auto state = Json::parse(state_json.begin(), state_json.end(), nullptr, false);
    if (!state.is_object()) throw std::invalid_argument("Expected an assistant state object");
    impl_->agent_state = {{"type", protocol::msg_agent_snapshot}, {"state", std::move(state)}};
    impl_->flush_patches();
    if (!impl_->ever_replayed) return;
    impl_->agent_generation = ++impl_->generation;
    if (!impl_->ready.empty())
        impl_->server.broadcast_binary_to(impl_->ready, impl_->pack(Json::array({impl_->agent_state}), impl_->generation));
}

void WebBridge::send_agent_tool(std::uint64_t client_id, std::string_view message_json) {
    if (!impl_->share_agent_tools ||
        std::find(impl_->ready.begin(), impl_->ready.end(), client_id) == impl_->ready.end()) return;
    auto message = Json::parse(message_json.begin(), message_json.end(), nullptr, false);
    const auto type = message.find("type");
    if (type == message.end() || !type->is_string() || type->get_ref<const std::string&>() != protocol::msg_agent_tool)
        throw std::invalid_argument("Expected an AgentToolMessage object");
    impl_->send_direct(client_id, std::move(message));
}

std::optional<std::uint64_t> WebBridge::current_client() const { return impl_->current_client; }

void WebBridge::request_dialog(DialogState state, std::function<void(const DialogResponse&)> respond) {
    if (!impl_->current_client || !impl_->dialog.is_null()) return;
    const auto peer = *impl_->current_client;
    state.open = true;
    state.revision = ++impl_->dialog_revision;
    auto message = dialog_json(state);
    impl_->dialog_requests.insert_or_assign(peer, Impl::DialogRequest{std::move(state.id), state.revision,
        std::move(respond)});
    impl_->send_direct(peer, std::move(message));
}

void WebBridge::publish_dialog(const DialogState& state) {
    auto message = dialog_json(state);
    impl_->dialog_requests.clear();
    impl_->dialog = state.open ? message : Json();
    impl_->publish(std::move(message));
}

void WebBridge::clear_dialog() {
    if (impl_->dialog.is_null()) return;
    auto message = std::move(impl_->dialog);
    impl_->dialog = Json();
    message["open"] = false;
    impl_->publish(std::move(message));
}

void WebBridge::publish_viewport2d(const Viewport2DState& state) {
    auto next = viewport_json(state);
    auto& message = impl_->viewports[state.view_id];
    if (!message.is_null()) {
        for (auto& layer : next.at("layers")) {
            const auto& previous = message.at("layers");
            const auto found = std::find_if(previous.begin(), previous.end(),
                [&](const Json& candidate) { return candidate.at("id") == layer.at("id"); });
            if (found != previous.end())
                layer["revision"] = std::max(layer.at("revision").get<std::uint64_t>(),
                    found->at("revision").get<std::uint64_t>());
        }
    }
    message = std::move(next);
    impl_->publish(message);
}

void WebBridge::remove_viewport2d(std::string_view view_id) {
    const auto it = impl_->viewports.find(view_id);
    if (it == impl_->viewports.end()) return;
    Viewport2DState empty;
    empty.view_id = it->first;
    empty.revision = it->second.at("revision").get<std::uint64_t>();
    impl_->viewports.erase(it);
    auto message = viewport_json(empty);
    message["removed"] = true;
    impl_->publish(std::move(message));
}

void WebBridge::invalidate_viewport2d(std::string_view view_id, std::string_view layer_id, std::uint64_t revision,
        std::optional<Viewport2DBounds> dirty_world_bounds) {
    const auto retained = impl_->viewports.find(view_id);
    if (retained == impl_->viewports.end()) return;
    auto& layers = retained->second.at("layers");
    const auto layer = std::find_if(layers.begin(), layers.end(), [&](const Json& candidate) {
        return candidate.at("id").get_ref<const std::string&>() == layer_id;
    });
    if (layer == layers.end() || revision < layer->at("revision").get<std::uint64_t>()) return;
    (*layer)["revision"] = revision;
    Json message = {{"type", protocol::msg_viewport2d_invalidate}, {"viewId", view_id}, {"layerId", layer_id},
        {"revision", revision}};
    if (dirty_world_bounds) {
        const auto& b = *dirty_world_bounds;
        message["dirtyWorldBounds"] = {{"minX", b.min_x}, {"minY", b.min_y}, {"maxX", b.max_x}, {"maxY", b.max_y}};
    }
    impl_->publish(std::move(message));
}

void WebBridge::publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields) {
    auto payload = ui_config_detail::write_fields(fields, ui_config_detail::PixelEncoding::Binary);
    auto& message = impl_->panels[std::string(view_id)];
    message = {{"type", protocol::msg_property_panel}, {"viewId", view_id}};
    message["fields"] = std::move(payload);
    impl_->publish(message);
}

void WebBridge::publish_document_snapshot() {
    if (impl_->host.document) impl_->publish(document_snapshot(*impl_->host.document, impl_->blobs.get()));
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
        impl_->publish(evaluated_json(*impl_->host.document, *impl_->host.evaluated, impl_->blobs.get()));
}

void WebBridge::publish_stream_frame(std::uint64_t sequence,
        const std::map<std::string, Properties, std::less<>>& overrides) {
    auto objects = Json::object();
    for (const auto& [id, props] : overrides) {
        if (props.empty()) continue;
        auto obj_props = Json::object();
        for (const auto& [name, value] : props) {
            obj_props[name] = value_json(value, impl_->blobs.get());
        }
        objects[id] = std::move(obj_props);
    }
    impl_->stream_state = {
        {"type", protocol::msg_stream_frame},
        {"sequence", sequence},
        {"overrides", std::move(objects)},
    };
    impl_->flush_patches();
    if (!impl_->ever_replayed && impl_->ready.empty()) return;
    impl_->stream_generation = ++impl_->generation;
    if (!impl_->ready.empty())
        impl_->server.broadcast_binary_to(impl_->ready,
            impl_->pack(Json::array({impl_->stream_state}), impl_->generation));
}

void WebBridge::broadcast_message_msgpack(std::string_view message_type, const Bytes& bytes) {
    if (message_type == protocol::msg_agent_snapshot || message_type == protocol::msg_workbench_agent_command ||
        message_type == protocol::msg_agent_tool || message_type == protocol::msg_workbench_agent_tool) return;
    auto message = decode_msgpack(bytes);
    if (!message.is_object()) return;
    message["type"] = message_type;
    impl_->publish(std::move(message));
}

} // namespace rmlui_visual
