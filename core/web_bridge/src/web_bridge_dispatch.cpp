#include "web_bridge_impl.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

using namespace web_bridge_detail;

void WebBridge::Impl::dispatch_agent(std::uint64_t client, const Json& message) {
    if (!share_agent) return;
    const auto refuse = [&](std::string_view reason) {
        if (agent_state.is_null()) return;
        // A refusal is local to the sender. Never invalidate another client's pending approval.
        auto reply = agent_state;
        auto& state = reply.at("state");
        state["status"] = reason;
        if (state["phase"] != "running" && state["phase"] != "approval") state["phase"] = "error";
        send_direct(client, std::move(reply));
    };
    const auto command = message.find("command");
    if (command == message.end() || !command->is_object()) {
        refuse("Expected an assistant command object");
        return;
    }
    try {
        if (host.allow_editor_command) {
            // Even a text-only send can request a document tool or invoke /undo. Keep cancel and reject available.
            const auto op = command->find("op");
            if (op != command->end() && (*op == "send" || *op == "approve" || *op == "allow" || *op == "undo")) {
                const auto editor = command_editor(message);
                if (!editor || !host.allow_editor_command(*editor)) {
                    refuse("The active editor changed. Retry in the intended editor.");
                    return;
                }
            }
        }
        host.on_agent_command(command->dump());
    } catch (const std::invalid_argument& error) {
        refuse(error.what());
    } catch (const std::exception&) {
        refuse("Could not process the assistant command");
    }
}

void WebBridge::Impl::dispatch_agent_tool(std::uint64_t client, const Json& message) {
    if (share_agent_tools) {
        try {
            host.on_agent_tool(client, agent_tool_json(message));
            return;
        } catch (const std::exception&) {
            // Do not send host exceptions to the peer.
        }
    }
    const auto op = message.find("op");
    if (op == message.end() || (*op != "register" && *op != "unregister")) return;
    std::string_view id;
    if (const auto it = message.find("id"); it != message.end() && it->is_string())
        id = it->get_ref<const std::string&>();
    send_direct(client, {{"type", protocol::msg_agent_tool}, {"op", *op == "register" ? "registered" : "unregistered"},
        {"id", id.size() <= 64 ? id : std::string_view{}}, {"ok", false},
        {"text", share_agent_tools ? "Could not process the assistant tool request" :
            "Assistant tool registration is disabled"}});
}

const WebBridge::Impl::Json* WebBridge::Impl::collection_snapshot(const std::string& view_id) const {
    // A live publication supersedes the initial binding, even when it withdraws activation.
    if (const auto live = collections.find(view_id); live != collections.end()) return &live->second.at("snapshot");
    if (config_message.is_null()) return nullptr;
    const auto& views = config_message.at("config").at("views");
    const auto binding = views.find(view_id);
    if (binding == views.end() || binding->at("kind") != "collection" || !binding->contains("collection")) return nullptr;
    return &binding->at("collection");
}

void WebBridge::Impl::dispatch(const WsEvent& event) {
    const auto message = decode_msgpack(event.payload);
    if (!message.is_object()) return;
    const auto type = message.value("type", "");
    struct ClientScope {
        std::optional<std::uint64_t>& current;
        std::optional<std::uint64_t> previous;
        ~ClientScope() { if (current) current = previous; } // stop() invalidates the entire dispatch stack.
    } scope{current_client, std::exchange(current_client, event.client_id)};
    if (type == protocol::msg_workbench_agent_command) return dispatch_agent(event.client_id, message);
    if (type == protocol::msg_workbench_agent_tool) return dispatch_agent_tool(event.client_id, message);
    if (type == protocol::msg_agent_snapshot || type == protocol::msg_agent_tool) return;
    if (!host.on_client_command) return dispatch_command(event, message, type);

    host.on_client_command(event.client_id, true);
    try {
        dispatch_command(event, message, type);
    } catch (...) {
        host.on_client_command(event.client_id, false);
        throw;
    }
    host.on_client_command(event.client_id, false);
}

void WebBridge::Impl::dispatch_command(const WsEvent& event, const Json& message, std::string_view type) {
    const auto read_request_id = [](const Json& msg) -> std::string {
        const auto it = msg.find("requestId");
        return (it != msg.end() && it->is_string()) ? it->get<std::string>() : std::string();
    };
    // Edits can follow a tab switch in the same poll, before the host has
    // committed the new active document. Keep dialog replies and per-viewport
    // commands independently routed by their own identities.
    if (host.allow_editor_command && (type == protocol::msg_workbench_action_invoke ||
            type == protocol::msg_workbench_undo_redo || type == protocol::msg_workbench_operator_invoke ||
            type == protocol::msg_workbench_property_change || type == protocol::msg_workbench_collection_interaction ||
            type == protocol::msg_workbench_table_interaction || type == protocol::msg_workbench_selection_update ||
            type == protocol::msg_workbench_timeline_command || type == protocol::msg_workbench_stream_override ||
            type == protocol::msg_workbench_job_command)) {
        const auto editor = command_editor(message);
        if (!editor) return;
        if (!host.allow_editor_command(*editor)) {
            if (type == protocol::msg_workbench_undo_redo || type == protocol::msg_workbench_operator_invoke) {
                const auto request_id = read_request_id(message);
                if (!request_id.empty())
                    send_operator_result(event.client_id, request_id, message.value("id", message.value("operation", "")),
                        false, "The active editor changed.", "", {});
            } else if (type == protocol::msg_workbench_property_change) {
                const auto view_id = message.value("viewId", "");
                if (const auto it = panels.find(view_id); it != panels.end()) send_direct(event.client_id, it->second);
            }
            return;
        }
    }
    if (type == protocol::msg_workbench_action_invoke) {
        if (!host.actions) return;
        const auto& id = message.at("id").get_ref<const std::string&>();
        if (allow_action && !allow_action(id)) return;
        const auto before = host.layout ? host.layout->serialize() : std::string();
        // The message does not name the browser control, but a user operated one.
        host.actions->invoke(id, read_context(message), ActionTrigger::Click);
        if (host.layout) {
            auto after = host.layout->serialize();
            if (before != after) layout_changed({}, std::move(after));
        }
    } else if (type == protocol::msg_workbench_operator_invoke) {
        const auto request_id = read_request_id(message);
        const auto id = message.at("id").get<std::string>();
        if (!host.operators) {
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, id, false, "No operator registry.", "", {});
            }
            return;
        }
        try {
            const auto params = read_params(message, host.operators->describe(id), blobs.get());
            auto context = read_context(message);
            const auto result = host.run_timeline_operator && context.view == "timeline" && !context.scope.empty()
                ? host.run_timeline_operator(id, params, std::move(context))
                : host.operators->run(id, params, context);
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, id, bool(result), result.reason, result.error,
                    result.created);
            }
        } catch (const std::exception& e) {
            if (request_id.empty()) throw;
            send_operator_result(event.client_id, request_id, id, false, "", e.what(), {});
        }
    } else if (type == protocol::msg_workbench_layout_update) {
        if (message.contains("editorSession")) {
            if (editor_state.is_null()) return;
            if (host.on_editor_session_change) {
                const auto update = editor_update(message.at("editorSession"), editor_state.at("editorSession"));
                if (update && host.on_editor_session_change(*update)) return;
            }
            // Undo optimistic local changes for this client without echoing a stale layout to all peers.
            send_direct(event.client_id, editor_state);
        } else if (host.layout) {
            const auto request_id = read_request_id(message);
            const auto snapshot = message.find("snapshot");
            const bool restored = snapshot != message.end() && snapshot->is_string() &&
                host.layout->restore_user_layout(snapshot->get_ref<const std::string&>());
            if (restored) layout_changed(request_id);
            else if (!request_id.empty())
                send_direct(event.client_id, layout_snapshot(host.layout->serialize(), request_id));
        }
    } else if (type == protocol::msg_workbench_undo_redo) {
        const auto request_id = read_request_id(message);
        const auto operation = message.value("operation", message.value("action", ""));
        if (!host.undo && !host.on_undo_redo) {
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, operation, false, "No undo stack.", "", {});
            }
            return;
        }
        bool ok = false;
        try {
            if (operation == "undo") ok = host.undo ? host.undo->undo() : host.on_undo_redo(false);
            else if (operation == "redo") ok = host.undo ? host.undo->redo() : host.on_undo_redo(true);
        } catch (const std::exception& e) {
            if (request_id.empty()) throw;
            send_operator_result(event.client_id, request_id, operation, false, "", e.what(), {});
            return;
        }
        if (!request_id.empty()) {
            const std::string_view reason = ok ? std::string_view()
                : (operation == "undo" ? std::string_view("Nothing to undo.")
                    : (operation == "redo" ? std::string_view("Nothing to redo.")
                        : std::string_view("Unknown undo operation.")));
            send_operator_result(event.client_id, request_id, operation, ok, reason, "", {});
        }
    } else if (type == protocol::msg_workbench_property_change) {
        if (host.on_property_change)
            host.on_property_change(message.at("viewId").get<std::string>(), message.at("fieldId").get<std::string>(),
                message.value("value", Json()).dump(), message.value("draft", ""));
    } else if (type == protocol::msg_workbench_collection_interaction) {
        WebCollectionInteraction item{message.at("viewId").get<std::string>(), message.at("rowId").get<std::string>(),
            message.value("expandToggle", false), message.value("ctrl", false), message.value("shift", false),
            message.value("activate", false), message.value("scope", "")};
        if (item.activate && (!host.on_collection_event || item.expand_toggle || item.view_id.empty() || item.row_id.empty()))
            return;
        // Legacy selections and disclosures may be unscoped. An activation must always
        // identify an enabled row in the exact collection the host is sharing now.
        if (item.activate || message.contains("scope")) {
            const auto* snapshot = collection_snapshot(item.view_id);
            if (!snapshot || snapshot->at("scope") != item.scope) return;
            if (item.activate) {
                if (!snapshot->value("rowActivation", false) || snapshot->at("state") != "Ready") return;
                const auto& rows = snapshot->at("rows");
                const auto row = std::find_if(rows.begin(), rows.end(), [&](const Json& entry) {
                    return entry.at("id").get_ref<const std::string&>() == item.row_id;
                });
                if (row == rows.end() || row->contains("disabledReason")) return;
            }
        }
        if (host.on_collection_event) host.on_collection_event(item);
        else if (host.on_collection_interaction)
            host.on_collection_interaction(item.view_id, item.row_id, item.expand_toggle);
    } else if (type == protocol::msg_workbench_selection_update) {
        if (host.on_selection_change) {
            WebSelectionState selection;
            selection.primary = message.value("primary", "");
            if (const auto objects = message.find("objects"); objects != message.end()) {
                if (!objects->is_array()) throw std::invalid_argument("Expected selection objects array");
                for (const auto& item : *objects) selection.objects.push_back(item.get<std::string>());
            }
            host.on_selection_change(selection);
        }
    } else if (type == protocol::msg_workbench_timeline_command) {
        if (host.on_timeline_command) {
            WebTimelineCommand command;
            command.command = message.at("command").get<std::string>();
            const auto& known = protocol::timeline_commands;
            if (std::find(known.begin(), known.end(), command.command) == known.end()) return;
            if (command.command == "chooseSequence" || command.command == "selectItems") {
                if (!timeline_state.contains("selection")) return;
                command.sequence_id = message.at("sequenceId").get<std::string>();
                if (command.sequence_id.empty()) return;
                if (command.command == "selectItems") {
                    const auto& selection = message.at("selection");
                    auto& next = command.selection.emplace();
                    next.primary = selection.at("primary").get<std::string>();
                    next.objects = selection.at("objects").get<std::vector<std::string>>();
                }
            }
            if (const auto flicks = message.find("timeFlicks"); flicks != message.end() && !flicks->is_null())
                command.time_flicks = read_integer(*flicks);
            if (const auto frames = message.find("frames"); frames != message.end() && !frames->is_null())
                command.frames = read_integer(*frames);
            host.on_timeline_command(command);
        }
    } else if (type == protocol::msg_workbench_stream_override) {
        if (host.on_stream_override) {
            const auto object = message.value("object", "");
            const auto property = message.value("property", "");
            const bool clear = message.value("clear", false);
            const auto value_it = message.find("value");
            if (clear || value_it == message.end() || value_it->is_null()) {
                host.on_stream_override(object, property, std::nullopt);
            } else {
                host.on_stream_override(object, property, read_value(*value_it, std::nullopt, blobs.get()));
            }
        }
    } else if (type == protocol::msg_workbench_table_interaction) {
        if (host.on_table_interaction) {
            WebTableInteraction interaction{message.at("viewId").get<std::string>(), message.value("rowId", ""),
                message.value("ctrl", false), message.value("shift", false), std::nullopt, message.value("scope", "")};
            if (message.contains("query")) interaction.query = read_table_query(message.at("query"));
            if (interaction.query || !interaction.row_id.empty()) host.on_table_interaction(interaction);
        }
    } else if (type == protocol::msg_workbench_job_command) {
        if (host.on_job_command) host.on_job_command({message.at("viewId").get<std::string>(),
            message.at("jobId").get<std::string>(), message.at("command").get<std::string>()});
    } else if (type == protocol::msg_workbench_dialog_response) {
        const auto request = dialog_requests.find(event.client_id);
        if (request != dialog_requests.end()) {
            if (message.at("dialogId") != request->second.id || !message.contains("revision") ||
                    read_integer<std::uint64_t>(message.at("revision")) != request->second.revision) return;
        } else if (!host.on_dialog_response || dialog.is_null() || message.at("dialogId") != dialog.at("id") ||
                (message.contains("revision") &&
                    read_integer<std::uint64_t>(message.at("revision")) != dialog.at("revision").get<std::uint64_t>()))
            return;
        const DialogResponse response{message.at("dialogId").get<std::string>(), message.value("actionId", ""),
            message.value("inputText", ""), message.value("selectedPath", ""), message.value("cancelled", false)};
        if (request == dialog_requests.end()) return host.on_dialog_response(response);

        DialogState closed;
        closed.id = std::move(request->second.id);
        closed.revision = request->second.revision;
        auto respond = std::move(request->second.respond);
        dialog_requests.erase(request);
        send_direct(event.client_id, dialog_json(closed));
        if (respond) respond(response);
    } else if (type == protocol::msg_workbench_viewport2d_command) {
        if (host.on_viewport2d_command) {
            WebViewport2DCommand command;
            command.view_id = message.at("viewId").get<std::string>();
            command.command = message.at("command").get<std::string>();
            const auto view = viewports.find(command.view_id);
            if (command.command == "resize") {
                if (view == viewports.end() || !view->second.contains("reportSize")) return;
                command.width = read_integer<std::uint16_t>(message.at("width"));
                command.height = read_integer<std::uint16_t>(message.at("height"));
                if (!command.width || !command.height) return;
                host.on_viewport2d_command(command);
                return;
            }
            // A camera drag or wheel event can cross a host override in flight.
            // Older clients don't echo an epoch and retain their existing navigation behavior.
            if (command.command == "setCamera" && message.contains("cameraEpoch")) {
                command.camera_epoch = read_integer<std::uint32_t>(message.at("cameraEpoch"));
                if (view == viewports.end() || !view->second.contains("cameraEpoch") ||
                    view->second.at("cameraEpoch") != *command.camera_epoch) return;
            }
            if (message.contains("stateRevision"))
                command.state_revision = read_integer<std::uint64_t>(message.at("stateRevision"));
            if (view != viewports.end()) {
                if (view->second.contains("emptyMessage")) return;
                if (view->second.contains("readOnly") &&
                    (command.command == "createGeometry" || command.command == "editGeometry" ||
                     (command.command == "setTool" && message.at("tool") != "select" && message.at("tool") != "measure")))
                    return;
            }
            command.layer_id = message.value("layerId", "");
            command.item_id = message.value("itemId", "");
            if (message.contains("camera")) command.camera = read_camera(message.at("camera"));
            if (message.contains("tool")) command.tool = enum_value<Viewport2DTool>(message.at("tool"), tools);
            if (message.contains("geometry")) command.geometry = read_geometry(message.at("geometry"));
            if (message.contains("visible")) command.visible = message.at("visible").get<bool>();
            if (message.contains("opacity")) command.opacity = read_finite(message.at("opacity"));
            host.on_viewport2d_command(command);
        }
    } else if (host.on_custom_message) {
        host.on_custom_message(event.client_id, event.payload);
    }
}

} // namespace rmlui_visual
