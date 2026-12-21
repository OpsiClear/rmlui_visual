#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/agent_session.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/inspector_model.hpp>
#include <rmlui_visual/jobs.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/scene_model.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/timeline_model.hpp>
#include <rmlui_visual/translate.hpp>
#include <rmlui_visual/views.hpp>
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include <rmlui_visual/web_bridge.hpp>
#endif

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct SessionOptions {
    std::function<double()> clock;
    Translate translate;
    unsigned job_workers = 0;
    std::size_t undo_limit = 256;
    bool attach_builtin_controllers = true;
};

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
struct SessionWebHooks {
    std::function<void()> on_wake;
    std::function<std::shared_ptr<const CollectionSnapshot>()> outliner;
    std::function<void(std::string_view view_id, std::string_view row_id, bool expand_toggle)>
        on_collection_interaction;
    std::function<std::optional<WebTimelineState>()> timeline_state;
    std::function<void(const WebTimelineCommand&)> on_timeline_command;
    std::function<std::optional<std::vector<UiStatusBarItemConfig>>()> status_bar;
    std::function<void()> on_stream_change;
    WebHttpHandler on_http_request;
    std::function<void(const WebTableInteraction&)> on_table_interaction;
    std::function<void(const WebJobCommand&)> on_job_command;
    std::function<void(const DialogResponse&)> on_dialog_response;
    std::function<void(const WebViewport2DCommand&)> on_viewport2d_command;
    std::function<bool(const WebEditorSession&)> on_editor_session_change;
    std::function<bool(std::string_view)> allow_editor_command;
    // Share one assistant with all authenticated clients. Requires WebBridgeOptions::auth_token.
    // While shared, allow_action also limits plain assistant commands on the desktop.
    bool share_agent = false;
    // Allow trusted clients to register tools on the shared assistant for the life of their connection.
    bool share_agent_tools = false;
    // Updated at web sync in an isolated scope. Every key in this scope is public to all connected clients.
    std::function<void(ContextKeyService&)> update_public_context_keys;
    // Borrow a module's controller on this session's document instead of the built-in one until stop_web().
    // The optional timeline_state and on_timeline_command overrides still take precedence.
    TimelineController* timeline_controller = nullptr;
    // Receives selection, disclosure and activation instead of on_collection_interaction.
    std::function<void(const WebCollectionInteraction&)> on_collection_event;
};

WebTimelineState build_web_timeline_state(
    const Document& document, std::string_view sequence_id, const Transport& transport);

// Enable connection-scoped tools before constructing a WebBridge. WebBridge::start requires auth_token.
// Replaces on_agent_tool, on_disconnect and on_client_command; the host still handles on_agent_command.
// The hooks own the registrations. Keep agent alive until the bridge and all hook copies are destroyed.
// Forward send to WebBridge::send_agent_tool on the session thread; the message is borrowed for the call.
void attach_web_agent_tools(WebBridgeHost& host, AgentSession& agent,
    std::function<void(std::uint64_t client_id, std::string_view message_json)> send);
#endif

// Headless session owning Document, UndoStack, ActionRegistry, OperatorRegistry, ObjectTypes, Selection,
// EvaluatedView, ContextKeys, ViewLayout, Extensions, JobSystem, SceneController, TimelineController,
// outliner state, project lifecycle, and an optional WebBridge.
class Session {
    Translate translate_;
    JobSystem jobs_;
    Document document_;
    UndoStack undo_;
    ActionRegistry actions_;
    OperatorRegistry operators_;
    ObjectTypes types_;
    Selection selection_;
    EvaluatedView evaluated_;
    ContextKeyService keys_;
    ViewLayout layout_;
    Extensions extensions_;
    SceneController scene_;
    TimelineController timeline_;

    CollectionTree outliner_tree_{outliner_view};
    std::shared_ptr<const CollectionSnapshot> outliner_snapshot_;
    std::string outliner_anchor_;
    Selection outliner_selection_;
    std::size_t outliner_subscription_ = 0;
    std::uint64_t outliner_types_revision_ = 0;
    std::vector<std::string> canonical_types_;
    std::vector<std::string> canonical_operators_;
    std::map<std::string, Properties, std::less<>> stream_overrides_;
    std::uint64_t stream_revision_ = 0;
    std::optional<std::filesystem::path> project_path_;
    bool builtin_controllers_attached_ = false;

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    std::optional<ContextKeyService> public_web_context_;
    std::unique_ptr<WebBridge> bridge_;
    SessionWebHooks web_hooks_;
    std::function<bool(std::string_view)> shared_agent_actions_;
    std::shared_ptr<const CollectionSnapshot> synced_outliner_snapshot_;
    bool selection_synced_ = false;
    std::uint64_t selection_revision_ = 0;
    std::uint64_t evaluated_revision_ = 0;
    std::uint64_t synced_stream_revision_ = 0;
    bool properties_synced_ = false;
    std::uint64_t property_selection_revision_ = 0;
    std::uint64_t property_evaluated_revision_ = 0;
    std::uint64_t property_types_revision_ = 0;
    WebTimelineState synced_timeline_;
    std::optional<std::uint64_t> timeline_doc_revision_;
    std::uint64_t timeline_selection_revision_ = 0;
    TimelineController& web_timeline();
    void sync_timeline(bool force = false);
    bool status_synced_ = false;
    std::vector<UiStatusBarItemConfig> synced_status_items_;
    std::optional<std::uint64_t> synced_agent_revision_;
    void sync_agent();
#endif
    friend class AgentSession;
    std::size_t agent_count_ = 0; // Includes assistants constructed directly by the host.
    bool enabling_agent_ = false;
    std::unique_ptr<AgentSession> agent_;

    void follow_outliner_types();
    const Translate* translate_ptr() const;

public:
    explicit Session(SessionOptions options = {});
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Document& document() { return document_; }
    const Document& document() const { return document_; }
    UndoStack& undo() { return undo_; }
    const UndoStack& undo() const { return undo_; }
    ActionRegistry& actions() { return actions_; }
    const ActionRegistry& actions() const { return actions_; }
    OperatorRegistry& operators() { return operators_; }
    const OperatorRegistry& operators() const { return operators_; }
    ObjectTypes& types() { return types_; }
    const ObjectTypes& types() const { return types_; }
    Selection& selection() { return selection_; }
    const Selection& selection() const { return selection_; }
    EvaluatedView& evaluated() { return evaluated_; }
    const EvaluatedView& evaluated() const { return evaluated_; }
    ContextKeyService& keys() { return keys_; }
    const ContextKeyService& keys() const { return keys_; }
    ViewLayout& layout() { return layout_; }
    const ViewLayout& layout() const { return layout_; }
    Extensions& extensions() { return extensions_; }
    const Extensions& extensions() const { return extensions_; }
    JobSystem& jobs() { return jobs_; }
    const JobSystem& jobs() const { return jobs_; }
    SceneController& scene() { return scene_; }
    const SceneController& scene() const { return scene_; }
    TimelineController& timeline() { return timeline_; }
    const TimelineController& timeline() const { return timeline_; }
    const std::optional<std::filesystem::path>& project_path() const { return project_path_; }

    // Options apply on first enable. Sharing an assistant over the web enables it with defaults if needed.
    AgentSession& enable_agent(AgentOptions options = {});
    AgentSession* agent() { return agent_.get(); }
    const AgentSession* agent() const { return agent_.get(); }

    bool tick();

    std::shared_ptr<const CollectionSnapshot> outliner();
    void interact_outliner(const CollectionInteraction& interaction);

    std::vector<PropertyField> inspector_fields() const;
    OperatorResult commit_inspector_property(std::string_view control, std::string_view draft);
    OperatorResult key_inspector_property(std::string_view control);
    std::vector<PropertyField> key_inspector_fields(std::string_view key) const;
    OperatorResult commit_timeline_key_field(std::string_view key, std::string_view control, std::string_view draft);

    bool open_project(const std::filesystem::path& path, std::string* error = nullptr);
    bool save_project(std::string* error = nullptr);
    bool save_project_as(const std::filesystem::path& path, std::string* error = nullptr);
    void new_project();

    void register_canonical_scene();
    void unregister_canonical_scene();

    // Ephemeral non-undoable, non-persisted overrides for high-frequency streaming updates.
    bool set_stream_override(std::string_view object, std::string_view property, DocumentValue value);
    bool clear_stream_override(std::string_view object, std::string_view property);
    void clear_stream_overrides(std::string_view object);
    void clear_all_stream_overrides();
    std::uint64_t stream_revision() const { return stream_revision_; }
    const std::map<std::string, Properties, std::less<>>& stream_overrides() const { return stream_overrides_; }
    const DocumentValue* effective_property(std::string_view object, std::string_view property) const;

    std::string scene_schema_json() const;

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    bool start_web(WebBridgeOptions options = {}, std::string* error = nullptr);
    bool start_web(WebBridgeOptions options, SessionWebHooks hooks, std::string* error = nullptr);
    void stop_web();
    bool web_running() const;
    std::uint16_t web_port() const;
    std::string web_url() const;
    // Split frame loops drain jobs themselves before polling web commands and the local assistant.
    void poll_web();
    void sync_web();
    WebBridge* web_bridge();
#endif
};

// Serializes the canonical scene & GUI object schema document served at GET /schema.json.
std::string canonical_scene_schema_json();

} // namespace rmlui_visual
