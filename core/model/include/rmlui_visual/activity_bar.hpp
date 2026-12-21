#pragma once

#include <rmlui_visual/views.hpp>
#include <functional>
#include <optional>

namespace rmlui_visual {

struct ActivityDestination {
    std::string container;
    std::string glyph;
    std::function<std::string()> badge{};
    std::string activity_group{};
};

struct ActivityItem {
    std::string id, title, glyph;
    bool selected = false;
    std::string badge;
    bool badge_alert = false;
    // Custom disclosure buttons can report visibility. ActivityBar uses selection.
    std::optional<bool> expanded{};
    bool separator_before = false;
};

// Only registered containers currently in the primary side bar are destinations,
// in layout order. Reactivating its selection collapses the bar; closed views can reopen.
class ActivityBar {
    ViewLayout& layout_;
    std::vector<ActivityDestination> destinations_;
    std::string fallback_glyph_;

public:
    ActivityBar(ViewLayout& layout, std::vector<ActivityDestination> destinations);
    void add_destination(ActivityDestination destination);
    bool has_destination(std::string_view container) const;
    void set_destination(ActivityDestination destination);
    void set_fallback_glyph(std::string glyph);
    std::string_view fallback_glyph() const { return fallback_glyph_; }
    std::vector<ActivityItem> present(const std::vector<ActivityDestination>& contributed = {}) const;
    std::string_view activate(std::string_view id, const std::vector<ActivityDestination>& contributed = {});
};

}
