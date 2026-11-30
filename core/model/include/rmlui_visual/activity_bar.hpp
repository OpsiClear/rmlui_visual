#pragma once

#include <rmlui_visual/views.hpp>

namespace rmlui_visual {

struct ActivityDestination {
    std::string container;
    std::string glyph;
};

struct ActivityItem {
    std::string id, title, glyph;
    bool selected = false;
    std::string badge;
    bool badge_alert = false;
};

// Destinations follow the current container placement and order. A selected
// primary destination can collapse its sidebar. Closed views can be reopened.
class ActivityBar {
    ViewLayout& layout_;
    std::vector<ActivityDestination> destinations_;

public:
    ActivityBar(ViewLayout& layout, std::vector<ActivityDestination> destinations);
    void add_destination(ActivityDestination destination);
    std::vector<ActivityItem> present(const std::vector<ActivityDestination>& contributed = {}) const;
    std::string_view activate(std::string_view id, const std::vector<ActivityDestination>& contributed = {});
};

}
