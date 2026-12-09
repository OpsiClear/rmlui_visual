#pragma once

#include <rmlui_visual/dialog.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/jobs_view.hpp>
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
#include <vector>

namespace rmlui_visual {

class Document;
class EvaluatedView;
class UndoStack;
class OperatorRegistry;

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
};

struct WebTimelineCommand {
    std::string command;
    std::optional<std::int64_t> time_flicks;
    std::optional<std::int64_t> frames;
};

struct WebTableInteraction {
    std::string view_id, row_id;
    bool ctrl = false, shift = false;
    std::optional<TableQuery> query;
};

struct WebJobCommand {
    std::string view_id, job_id, command;
};

struct WebViewport2DCommand {
    std::string view_id, command, layer_id, item_id;
    std::optional<Viewport2DCamera> camera;
    std::optional<Viewport2DTool> tool;
    std::optional<Viewport2DGeometry> geometry;
    std::optional<bool> visible;
    std::optional<double> opacity;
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

// The callback is invoked on the server I/O thread for valid GET and HEAD requests.
WebHttpHandler make_tile_http_handler(TileFetchFn fetch);

struct WebBridgeOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::filesystem::path static_dir;
    std::optional<UiConfig> ui_config;
    // When non-empty, requires Authorization: Bearer <token> or ?token=<token> on WebSocket upgrades and custom HTTP
    // routes.
    std::string auth_token;
};

struct WebBridgeHost {
    Document* document = nullptr;
    UndoStack* undo = nullptr;
    OperatorRegistry* operators = nullptr;
    ActionRegistry* actions = nullptr;
    ViewLayout* layout = nullptr;
    const ColorTheme* theme = nullptr;
    ColorCustomizations color_customizations;

    // value_json contains the JSON encoding of value. Callback arguments are valid for the call.
    std::function<void(std::string_view view_id, std::string_view field_id, std::string_view value_json,
        std::string_view draft)> on_property_change;
    std::function<void(std::string_view view_id, std::string_view row_id, bool expand_toggle)>
        on_collection_interaction;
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
    void publish_collection(const CollectionSnapshot& snapshot);
    void publish_table(const TableSnapshot& snapshot);
    void remove_table(std::string_view view_id);
    void publish_jobs(const JobsSnapshot& snapshot);
    void publish_dialog(const DialogState& state);
    void clear_dialog();
    void publish_viewport2d(const Viewport2DState& state);
    void invalidate_viewport2d(std::string_view view_id, std::string_view layer_id, std::uint64_t revision,
        std::optional<Viewport2DBounds> dirty_world_bounds = std::nullopt);
    void publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields);
    void publish_document_snapshot();
    void publish_selection(const WebSelectionState& selection);
    void publish_timeline(const WebTimelineState& timeline);
    void publish_status_bar(const std::vector<UiStatusBarItemConfig>& items);
    void publish_evaluated();
    void publish_stream_frame(std::uint64_t sequence, const std::map<std::string, Properties, std::less<>>& overrides);
    void broadcast_viser_message_msgpack(std::string_view message_type,
        const std::vector<std::uint8_t>& msgpack_object_bytes);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rmlui_visual
