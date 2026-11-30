#include <rmlui_visual/activity_bar.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

const ActivityDestination* destination(const std::vector<ActivityDestination>& destinations, std::string_view id) {
    const auto entry = std::find_if(destinations.begin(), destinations.end(),
        [&](const auto& target) { return target.container == id; });
    return entry == destinations.end() ? nullptr : &*entry;
}

}

ActivityBar::ActivityBar(ViewLayout& layout, std::vector<ActivityDestination> destinations)
    : layout_(layout), destinations_(std::move(destinations)) {
    std::unordered_set<std::string_view> ids;
    for (const auto& entry : destinations_)
        if (entry.container.empty() || !ids.insert(entry.container).second)
            throw std::invalid_argument("Activity destination IDs must be nonempty and unique");
}

void ActivityBar::add_destination(ActivityDestination destination) {
    if (destination.container.empty() || std::any_of(destinations_.begin(), destinations_.end(),
            [&](const auto& entry) { return entry.container == destination.container; }))
        throw std::invalid_argument("Activity destination IDs must be nonempty and unique");
    destinations_.push_back(std::move(destination));
}

std::vector<ActivityItem> ActivityBar::present(const std::vector<ActivityDestination>& contributed) const {
    std::vector<ActivityItem> items;
    const auto selected = layout_.selected_container(ViewArea::PrimarySideBar);
    for (const auto area : {ViewArea::PrimarySideBar, ViewArea::SecondarySideBar, ViewArea::Panel,
             ViewArea::Editor, ViewArea::Floating}) {
        for (const auto id : layout_.containers(area)) {
            auto entry = destination(destinations_, id);
            if (!entry) entry = destination(contributed, id);
            if (entry && !layout_.views(id).empty())
                items.push_back({std::string(id), std::string(layout_.container_title(id)), entry->glyph, id == selected});
        }
    }
    return items;
}

std::string_view ActivityBar::activate(std::string_view id, const std::vector<ActivityDestination>& contributed) {
    if (!destination(destinations_, id) && !destination(contributed, id)) return {};
    if (id == layout_.selected_container(ViewArea::PrimarySideBar)) {
        layout_.set_collapsed(ViewArea::PrimarySideBar, true);
        return {};
    }
    return layout_.reveal_container(id);
}

}
