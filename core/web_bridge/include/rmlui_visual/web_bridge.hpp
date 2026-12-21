#pragma once

#include <rmlui_visual/dialog.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/jobs_view.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/table.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/viewport2d_model.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

class Document;
class EvaluatedView;

struct WebSelectionState {
    std::string primary;
    std::vector<std::string> objects;
};

struct WebTimelineState {
    std::string sequence_id;
    std::int64_t time_flicks = 0;
    std::int64_t start_flicks = 0;
    std::int64_t duration_flicks = 0;
    std::int64_t rate_numerator = 24;
    std::int64_t rate_denominator = 1;
    bool playing = false;
    bool loop = true;
    std::vector<std::int64_t> key_times_flicks;
    // Present for hosts sharing editable sequences. Independent of the scene selection.
    std::optional<WebSelectionState> selection = {};
    // Omitted by hosts that do not publish playback availability.
    std::optional<bool> can_play = {};
};

struct WebTimelineCommand {
    std::string command;
    std::optional<std::int64_t> time_flicks;
    std::optional<std::int64_t> frames;
    std::string sequence_id = {};
    std::optional<WebSelectionState> selection = {};
};

struct WebTableInteraction {
    std::string view_id, row_id;
    bool ctrl = false, shift = false;
    std::optional<TableQuery> query;
    // Client-captured table source, empty for legacy clients. Hosts validate against the live source.
    std::string scope = {};
};

struct WebJobCommand {
    std::string view_id, job_id, command;
};

struct WebCollectionInteraction {
    std::string view_id, row_id;
    bool expand_toggle = false, ctrl = false, shift = false;
    // Enter or double-click on an opted-in row. Never combined with expand_toggle.
    bool activate = false;
    std::string scope = {};
};

// An optional, host-owned editor layout. Each tab binds an independent document
// by id to a renderer contributed as view_id. Grid leaf IDs index groups.
struct WebEditorTab {
    std::string id, title, source_item;
    bool pinned = false, preview = false, selected = false, modified = false, closable = true;
    std::string split;
    // Host captions keyed by editor.breadcrumb action id, never supplied by clients.
    std::map<std::string, std::string> breadcrumb_labels;
};

struct WebEditorGroup {
    std::vector<WebEditorTab> tabs;
    std::string active;
    bool locked = false;
};

struct WebEditorSession {
    std::string view_id, source_view, grid;
    std::uint64_t revision = 0;
    std::size_t focused = 0;
    bool maximized = false;
    std::vector<WebEditorGroup> groups;
};

// Multi-item actions carry a JSON array of opaque IDs in ActionContext::item.
std::vector<std::string> web_action_items(std::string_view item);

struct WebViewport2DCommand {
    std::string view_id, command, layer_id, item_id;
    std::optional<Viewport2DCamera> camera;
    std::optional<Viewport2DTool> tool;
    std::optional<Viewport2DGeometry> geometry;
    std::optional<bool> visible;
    std::optional<double> opacity;
    int width = 0, height = 0; // CSS pixels for "resize".
    std::optional<std::uint32_t> camera_epoch{}; // Last host camera override seen by a setCamera sender.
    std::optional<std::uint64_t> state_revision{}; // Host Viewport2DState revision when the sender dispatched the command.
};

struct WebHttpRequest {
    std::string method;
    std::string path;
    std::string query;
    std::map<std::string, std::string, std::less<>> headers;
    std::vector<std::uint8_t> body;
    bool auth_required = false;
    std::string raw_path; // Original path before percent decoding.
};

struct WebHttpResponse {
    int status = 200;
    std::string status_text = "OK";
    std::string content_type = "application/octet-stream";
    std::map<std::string, std::string, std::less<>> headers;
    std::vector<std::uint8_t> body;
    // When non-empty, streams response bytes in HTTP chunked transfer encoding until returning an empty chunk.
    std::function<std::vector<std::uint8_t>()> stream_next;
};

using WebHttpHandler = std::function<std::optional<WebHttpResponse>(const WebHttpRequest&)>;
using TileFetchFn = std::function<std::optional<TileData2D>(
    std::string_view layer_id, const TileCoord2D&, std::optional<std::uint64_t> revision)>;

// Both tile callbacks run on the server I/O thread for valid GET and HEAD requests.
// Return a tile for normal delivery (200 or 304), or std::nullopt for a missing tile (404).
WebHttpHandler make_tile_http_handler(TileFetchFn fetch);

enum class TileUnavailable { Missing, Superseded };
using TileFetchResult = std::variant<TileUnavailable, TileData2D>;
using RevisionedTileFetchFn = std::function<TileFetchResult(
    std::string_view layer_id, const TileCoord2D&, std::optional<std::uint64_t> revision)>;

// Return TileUnavailable::Superseded only for an otherwise valid tile whose requested revision
// has been replaced (204, no-store). TileUnavailable::Missing or an empty result gives 404.
WebHttpHandler make_revisioned_tile_http_handler(RevisionedTileFetchFn fetch);

struct WebBridgeOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::filesystem::path static_dir;
    std::optional<UiConfig> ui_config;
    // When non-empty, requires Authorization: Bearer <token> or ?token=<token> on WebSocket upgrades and custom HTTP
    // routes.
    std::string auth_token;
    // Optional host policy for action state snapshots and incoming action invocations. An empty policy shares
    // the entire registry. The host supplies the corresponding action definitions in ui_config.
    std::function<bool(std::string_view id)> allow_action;
};

struct WebBridgeHost {
    Document* document = nullptr;
    UndoStack* undo = nullptr;
    OperatorRegistry* operators = nullptr;
    ActionRegistry* actions = nullptr;
    const ContextKeyService* context_keys = nullptr;
    ViewLayout* layout = nullptr;
    const ColorTheme* theme = nullptr;
    ColorCustomizations color_customizations;

    // value_json contains the JSON encoding of value. Callback arguments are valid for the call.
    std::function<void(std::string_view view_id, std::string_view field_id, std::string_view value_json,
        std::string_view draft)> on_property_change;
    std::function<void(std::string_view view_id, std::string_view row_id, bool expand_toggle)>
        on_collection_interaction;
    // Takes precedence over on_collection_interaction, which cannot represent activation.
    std::function<void(const WebCollectionInteraction&)> on_collection_event;
    std::function<void()> on_layout_changed;
    std::function<void(std::uint64_t client_id, const std::vector<std::uint8_t>& msgpack_bytes)> on_custom_message;
    const EvaluatedView* evaluated = nullptr;
    // Called from the server I/O thread when a client connects, disconnects, or sends a message.
    std::function<void()> on_wake;
    std::function<void(const WebSelectionState&)> on_selection_change;
    std::function<void(const WebTimelineCommand&)> on_timeline_command;
    // Called from the server I/O thread for non-upgrade HTTP requests. Returning std::nullopt falls through to
    // /ui-config.json and static files.
    WebHttpHandler on_http_request;
    std::function<void(std::string_view object, std::string_view property, std::optional<DocumentValue> value)>
        on_stream_override;
    std::function<void(const WebTableInteraction&)> on_table_interaction;
    std::function<void(const WebJobCommand&)> on_job_command;
    std::function<void(const DialogResponse&)> on_dialog_response;
    std::function<void(const WebViewport2DCommand&)> on_viewport2d_command;
    std::function<bool(bool redo)> on_undo_redo;
    // Return false to restore the published session; on acceptance publish the committed layout.
    std::function<bool(const WebEditorSession&)> on_editor_session_change;
    // Validate the sender's focused editor against the live host before dispatch.
    // An empty target is an unscoped legacy command.
    std::function<bool(std::string_view)> allow_editor_command;
    // Sparse theme colors for local workbench selections, keyed by appearance preset ID.
    std::map<std::string, ResolvedColors, std::less<>> preset_colors = {};
    // Opts into assistant state and commands; requires auth_token. Receives the command object as JSON.
    std::function<void(std::string_view command_json)> on_agent_command;
    // Separate opt-in for peer-owned tools; requires auth_token. Receives the full WorkbenchAgentToolMessage.
    std::function<void(std::uint64_t client_id, std::string_view message_json)> on_agent_tool;
    // On the owner thread after the client's last message, including remaining clients on stop.
    std::function<void(std::uint64_t client_id)> on_disconnect;
    // Bracket non-assistant command dispatch on the owner thread, including refused commands.
    std::function<void(std::uint64_t client_id, bool begin)> on_client_command;
    // Sequence-scoped timeline gestures only. Validate the live selection and run through the host registry.
    std::function<OperatorResult(std::string_view, const OperatorParams&, ActionContext)> run_timeline_operator;
};

// The referenced host objects must outlive the bridge. Call lifecycle, poll and publish methods, and edit the
// observed document, on the host's owner thread. This server uses plaintext HTTP and trusts connected clients unless
// auth_token is set.
class WebBridge {
public:
    WebBridge(WebBridgeOptions options, WebBridgeHost host);
    ~WebBridge();
    WebBridge(const WebBridge&) = delete;
    WebBridge& operator=(const WebBridge&) = delete;

    bool start(std::string* error = nullptr);
    void stop();
    bool running() const;
    std::uint16_t port() const;
    std::size_t client_count() const;

    void poll();
    void publish_theme(const ColorTheme* theme, const ColorCustomizations& customizations = {});
    void publish_layout();
    // Like publish_layout(), but skip a layout already shared by replay, a client update or a host publish.
    void sync_layout();
    void publish_editor_session(const WebEditorSession& session);
    void clear_editor_session();
    void publish_action_states(const ActionContext& context = {});
    void publish_context_keys();
    void publish_collection(const CollectionSnapshot& snapshot);
    void publish_table(const TableSnapshot& snapshot);
    void remove_table(std::string_view view_id);
    void publish_jobs(const JobsSnapshot& snapshot);
    void publish_agent(std::string_view state_json);
    // Send a full AgentToolMessage to one connected peer without recording it for replay or resume.
    void send_agent_tool(std::uint64_t client_id, std::string_view message_json);
    // The transport peer during synchronous message dispatch only, on the owner thread.
    std::optional<std::uint64_t> current_client() const;
    // Open a one-shot dialog for that peer only. The bridge assigns a revision, requires it in the reply,
    // and closes the dialog before calling respond. A replacement or disconnect drops the pending response.
    // Never replayed or resumed; ignored outside dispatch or while a shared dialog is open.
    void request_dialog(DialogState state, std::function<void(const DialogResponse&)> respond = {});
    void publish_dialog(const DialogState& state);
    void clear_dialog();
    void publish_viewport2d(const Viewport2DState& state);
    void remove_viewport2d(std::string_view view_id);
    void invalidate_viewport2d(std::string_view view_id, std::string_view layer_id, std::uint64_t revision,
        std::optional<Viewport2DBounds> dirty_world_bounds = std::nullopt);
    void publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields);
    void publish_document_snapshot();
    void publish_selection(const WebSelectionState& selection);
    void publish_timeline(const WebTimelineState& timeline);
    void publish_status_bar(const std::vector<UiStatusBarItemConfig>& items);
    void publish_evaluated();
    void publish_stream_frame(std::uint64_t sequence, const std::map<std::string, Properties, std::less<>>& overrides);
    void broadcast_message_msgpack(std::string_view message_type,
        const std::vector<std::uint8_t>& msgpack_object_bytes);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rmlui_visual
