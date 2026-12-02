#include <rmlui_visual/split_view.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {

SplitView::SplitView(Orientation orientation, std::vector<SplitPane> panes, float sash_size)
    : orientation_(orientation), panes_(std::move(panes)), sash_size_(std::max(1.f, sash_size)) {}

SplitPane* SplitView::pane(std::string_view id) {
    const auto it = std::find_if(panes_.begin(), panes_.end(), [&](const auto& p) { return p.id == id; });
    return it == panes_.end() ? nullptr : &*it;
}

const SplitPane* SplitView::pane(std::string_view id) const {
    const auto it = std::find_if(panes_.begin(), panes_.end(), [&](const auto& p) { return p.id == id; });
    return it == panes_.end() ? nullptr : &*it;
}

bool SplitView::set_visible(std::string_view id, bool visible) {
    if (auto* p = pane(id)) {
        p->visible = visible;
        return true;
    }
    return false;
}

namespace {

std::vector<std::size_t> visible_indices(const std::vector<SplitPane>& panes) {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < panes.size(); ++i)
        if (panes[i].visible) indices.push_back(i);
    return indices;
}

std::vector<float> distribute_sizes(const std::vector<SplitPane>& panes, const std::vector<std::size_t>& visible,
        float available, float scale) {
    std::vector<float> sizes(visible.size(), 0.f);
    if (visible.empty() || available <= 0.f || !std::isfinite(available)) return sizes;

    float total_weight = 0.f;
    for (const auto idx : visible) total_weight += std::max(0.01f, panes[idx].weight);
    if (total_weight <= 0.f) total_weight = static_cast<float>(visible.size());

    std::vector<bool> locked(visible.size(), false);
    float remaining = available;
    float unlocked_weight = total_weight;

    // Iterative water-filling against min/max constraints.
    for (std::size_t pass = 0; pass < visible.size(); ++pass) {
        bool clamped = false;
        const float weight_denom = unlocked_weight > 0.f ? unlocked_weight : 1.f;
        for (std::size_t i = 0; i < visible.size(); ++i) {
            if (locked[i]) continue;
            const auto& pane = panes[visible[i]];
            const float w = std::max(0.01f, pane.weight);
            const float min_px = std::max(0.f, pane.min_size * scale);
            const float max_px = std::max(min_px, pane.max_size * scale);
            const float share = remaining * (w / weight_denom);
            if (share < min_px) {
                sizes[i] = min_px;
                locked[i] = true;
                remaining = std::max(0.f, remaining - min_px);
                unlocked_weight -= w;
                clamped = true;
            } else if (share > max_px) {
                sizes[i] = max_px;
                locked[i] = true;
                remaining = std::max(0.f, remaining - max_px);
                unlocked_weight -= w;
                clamped = true;
            }
        }
        if (!clamped) break;
    }

    const float weight_denom = unlocked_weight > 0.f ? unlocked_weight : 1.f;
    for (std::size_t i = 0; i < visible.size(); ++i) {
        if (!locked[i]) {
            const float w = std::max(0.01f, panes[visible[i]].weight);
            sizes[i] = remaining * (w / weight_denom);
        }
    }

    // If total min sizes exceed available, scale down proportionally.
    float sum = 0.f;
    for (const float s : sizes) sum += s;
    if (sum > 0.f && std::abs(sum - available) > 0.5f) {
        const float factor = available / sum;
        for (float& s : sizes) s *= factor;
    }
    return sizes;
}

}

SplitLayout SplitView::layout(Rect bounds, float scale, std::string_view sash_prefix) const {
    SplitLayout result;
    const auto visible = visible_indices(panes_);
    if (visible.empty() || bounds.width <= 0.f || bounds.height <= 0.f || scale <= 0.f) return result;

    const bool horizontal = orientation_ == Orientation::Horizontal;
    const float total_axis = horizontal ? bounds.width : bounds.height;
    const float gap = visible.size() > 1 ? std::min(sash_size_ * scale, total_axis / (2.f * static_cast<float>(visible.size()))) : 0.f;
    const float available = std::max(0.f, total_axis - gap * static_cast<float>(visible.size() - 1));
    const auto sizes = distribute_sizes(panes_, visible, available, scale);

    float cursor = horizontal ? bounds.x : bounds.y;
    const float line = std::max(1.f, std::min(gap, scale));
    for (std::size_t i = 0; i < visible.size(); ++i) {
        const float size = sizes[i];
        Rect pane_rect = horizontal
            ? Rect{cursor, bounds.y, size, bounds.height}
            : Rect{bounds.x, cursor, bounds.width, size};
        result.panes.emplace_back(panes_[visible[i]].id, pane_rect);
        cursor += size;
        if (i + 1 < visible.size() && gap > 0.f) {
            Rect hit = horizontal
                ? Rect{cursor, bounds.y, gap, bounds.height}
                : Rect{bounds.x, cursor, bounds.width, gap};
            Rect visual = horizontal
                ? Rect{cursor + (gap - line) * 0.5f, bounds.y, line, bounds.height}
                : Rect{bounds.x, cursor + (gap - line) * 0.5f, bounds.width, line};
            result.sashes.push_back({
                std::string(sash_prefix) + ":" + std::to_string(i),
                horizontal ? Orientation::Vertical : Orientation::Horizontal,
                hit,
                visual,
                true
            });
            cursor += gap;
        }
    }
    return result;
}

bool SplitView::resize_sash(std::size_t visible_pair_index, float delta, float available, float scale) {
    if (!std::isfinite(delta) || !std::isfinite(available) || available <= 0.f || scale <= 0.f) return false;
    const auto visible = visible_indices(panes_);
    if (visible.size() < 2 || visible_pair_index >= visible.size() - 1) return false;
    const float gap = std::min(sash_size_ * scale, available / (2.f * static_cast<float>(visible.size())));
    const float usable = std::max(1.f, available - gap * static_cast<float>(visible.size() - 1));
    const auto sizes = distribute_sizes(panes_, visible, usable, scale);

    auto& first = panes_[visible[visible_pair_index]];
    auto& second = panes_[visible[visible_pair_index + 1]];
    const float pair_total = sizes[visible_pair_index] + sizes[visible_pair_index + 1];
    const float min_a = std::min(pair_total * 0.5f, std::max(1.f, first.min_size * scale));
    const float min_b = std::min(pair_total * 0.5f, std::max(1.f, second.min_size * scale));
    const float max_a = std::min(pair_total - min_b, std::max(min_a, first.max_size * scale));
    const float min_final_a = std::max(min_a, pair_total - std::max(min_b, second.max_size * scale));

    const float next_a = std::clamp(sizes[visible_pair_index] + delta, std::min(min_final_a, max_a), max_a);
    const float next_b = std::max(1.f, pair_total - next_a);
    const float pair_weight = std::max(0.02f, first.weight + second.weight);
    first.weight = pair_weight * (next_a / (next_a + next_b));
    second.weight = pair_weight - first.weight;
    return true;
}

bool SplitView::reset_sash(std::size_t visible_pair_index) {
    const auto visible = visible_indices(panes_);
    if (visible.size() < 2 || visible_pair_index >= visible.size() - 1) return false;
    auto& first = panes_[visible[visible_pair_index]];
    auto& second = panes_[visible[visible_pair_index + 1]];
    const float half = std::max(0.02f, first.weight + second.weight) * 0.5f;
    first.weight = half;
    second.weight = half;
    return true;
}

}
