#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// Horizontal = panes laid out left-to-right (separated by vertical sashes).
// Vertical = panes laid out top-to-bottom (separated by horizontal sashes).
enum class Orientation { Horizontal, Vertical };

// Describes an interactive sash divider.
// `orientation` is the visual divider's orientation:
//   Vertical   -> vertical line separating left/right panes (drags horizontally).
//   Horizontal -> horizontal line separating top/bottom panes (drags vertically).
struct SashDescriptor {
    std::string id;
    Orientation orientation = Orientation::Vertical;
    Rect hit_rect;
    Rect line_rect;
    bool enabled = true;
};

struct SplitPane {
    std::string id;
    float min_size = 48.f;
    float max_size = 1e6f;
    float weight = 1.f;
    bool visible = true;
};

struct SplitLayout {
    std::vector<std::pair<std::string, Rect>> panes;
    std::vector<SashDescriptor> sashes;
};

// Reusable multi-pane linear split model with min/max bounds and sash resizing.
class SplitView {
    Orientation orientation_ = Orientation::Horizontal;
    std::vector<SplitPane> panes_;
    float sash_size_ = 6.f;

public:
    SplitView() = default;
    explicit SplitView(Orientation orientation, std::vector<SplitPane> panes = {}, float sash_size = 6.f);

    Orientation orientation() const { return orientation_; }
    float sash_size() const { return sash_size_; }
    const std::vector<SplitPane>& panes() const { return panes_; }
    std::vector<SplitPane>& panes() { return panes_; }
    SplitPane* pane(std::string_view id);
    const SplitPane* pane(std::string_view id) const;
    bool set_visible(std::string_view id, bool visible);

    SplitLayout layout(Rect bounds, float scale, std::string_view sash_prefix = "split") const;
    bool resize_sash(std::size_t visible_pair_index, float delta, float available, float scale);
    bool reset_sash(std::size_t visible_pair_index);
};

}
