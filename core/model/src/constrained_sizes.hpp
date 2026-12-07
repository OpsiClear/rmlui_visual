#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace rmlui_visual {
namespace detail {

struct SizeConstraint {
    float weight, minimum, maximum;
};

inline std::vector<float> constrained_sizes(const std::vector<SizeConstraint>& panes, float available) {
    std::vector<float> sizes(panes.size(), 0.f);
    if (panes.empty() || available <= 0 || !std::isfinite(available)) return sizes;
    double minimum = 0, maximum = 0;
    for (const auto& pane : panes) {
        minimum += pane.minimum;
        maximum += pane.maximum;
    }
    if (minimum >= available || maximum <= available) {
        const bool use_minimum = minimum >= available;
        const double total = use_minimum ? minimum : maximum;
        if (total <= 0) return sizes;
        for (std::size_t i = 0; i < panes.size(); ++i)
            sizes[i] = float((use_minimum ? panes[i].minimum : panes[i].maximum) * available / total);
        return sizes;
    }

    std::vector<bool> locked(panes.size(), false);
    double remaining = available;
    for (std::size_t pass = 0; pass < panes.size(); ++pass) {
        double weight = 0;
        for (std::size_t i = 0; i < panes.size(); ++i)
            if (!locked[i]) weight += std::max(.01f, panes[i].weight);
        double clamped_total = 0;
        bool below = false, above = false;
        for (std::size_t i = 0; i < panes.size(); ++i) {
            if (locked[i]) continue;
            const auto& pane = panes[i];
            const double share = remaining * std::max(.01f, pane.weight) / weight;
            below = below || share < pane.minimum;
            above = above || share > pane.maximum;
            const double size = std::clamp(share, double(pane.minimum), double(pane.maximum));
            sizes[i] = float(size);
            clamped_total += size;
        }
        if ((!below && !above) || clamped_total == remaining) break;
        // Lock only the bounds that move the remaining shares toward a feasible allocation.
        const bool lock_minimum = below && (!above || clamped_total > remaining);
        const double budget = remaining;
        for (std::size_t i = 0; i < panes.size(); ++i) {
            if (locked[i]) continue;
            const auto& pane = panes[i];
            const double share = budget * std::max(.01f, pane.weight) / weight;
            if (lock_minimum ? share < pane.minimum : share > pane.maximum) {
                sizes[i] = lock_minimum ? pane.minimum : pane.maximum;
                locked[i] = true;
                remaining -= sizes[i];
            }
        }
    }
    return sizes;
}

}
}
