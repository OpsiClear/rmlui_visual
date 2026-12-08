#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace rmlui_visual {

struct CollectionSnapshot;
struct Studio;
struct StudioWebBridgeOptions;
class WebBridge;

// Mirrors Studio state to browser clients over the headless Layer 1 WebSocket bridge on the UI thread.
class StudioWebBridge {
public:
    StudioWebBridge(Studio& studio, const StudioWebBridgeOptions& options);
    ~StudioWebBridge();
    StudioWebBridge(const StudioWebBridge&) = delete;
    StudioWebBridge& operator=(const StudioWebBridge&) = delete;

    void start();
    void stop();
    std::uint16_t port() const;
    void poll();
    void sync();

private:
    Studio& studio_;
    std::unique_ptr<WebBridge> bridge_;
    std::string theme_sheet_;
    std::string layout_snapshot_;
    std::shared_ptr<const CollectionSnapshot> outliner_snapshot_;
    bool selection_synced_ = false;
    std::uint64_t selection_revision_ = 0;
    std::uint64_t evaluated_revision_ = 0;
    std::uint64_t stream_revision_ = 0;
    bool properties_synced_ = false;
    std::uint64_t property_selection_revision_ = 0;
    std::uint64_t property_evaluated_revision_ = 0;
    std::uint64_t property_types_revision_ = 0;
    bool timeline_synced_ = false;
    std::string timeline_sequence_;
    std::int64_t timeline_time_ = 0;
    std::int64_t timeline_start_ = 0;
    std::int64_t timeline_duration_ = 0;
    std::int64_t timeline_rate_num_ = 24;
    std::int64_t timeline_rate_den_ = 1;
    bool timeline_playing_ = false;
    bool timeline_loop_ = true;
    std::uint64_t timeline_doc_revision_ = 0;
    bool status_synced_ = false;
    std::size_t status_undo_state_ = 0;
    std::string status_alert_;
    int status_file_operation_ = 0;
};

}
