#pragma once

#include <rmlui_visual/ui_config.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Document;
class UndoStack;
class OperatorRegistry;

struct WebBridgeOptions {
    std::string host = "127.0.0.1";
    std::uint16_t port = 8080;
    std::filesystem::path static_dir;
    std::optional<UiConfig> ui_config;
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
};

// The referenced host objects must outlive the bridge. Call lifecycle, poll and publish methods, and edit the
// observed document, on the host's owner thread. This server uses plaintext HTTP and trusts connected clients.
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
    void publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields);
    void publish_document_snapshot();
    void broadcast_viser_message_msgpack(std::string_view message_type,
        const std::vector<std::uint8_t>& msgpack_object_bytes);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}
