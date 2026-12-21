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

bool ActivityBar::has_destination(std::string_view container) const {
    return destination(destinations_, container) != nullptr;
}

void ActivityBar::set_destination(ActivityDestination dest) {
    if (dest.container.empty()) throw std::invalid_argument("Activity destination IDs must be nonempty");
    const auto found = std::find_if(destinations_.begin(), destinations_.end(),
        [&](const auto& entry) { return entry.container == dest.container; });
    if (found != destinations_.end()) *found = std::move(dest);
    else destinations_.push_back(std::move(dest));
}

void ActivityBar::set_fallback_glyph(std::string glyph) {
    fallback_glyph_ = std::move(glyph);
}

std::vector<ActivityItem> ActivityBar::present(const std::vector<ActivityDestination>& contributed) const {
    std::vector<ActivityItem> items;
    const auto selected = layout_.selected_container(ViewArea::PrimarySideBar);
    const bool vertical = layout_.activity_bar_position() == ActivityBarPosition::Side;
    std::string_view previous_group;
    for (const auto id : layout_.containers(ViewArea::PrimarySideBar)) {
        if (layout_.views(id).empty()) continue;
        auto entry = destination(destinations_, id);
        if (!entry) entry = destination(contributed, id);
        if (!entry && fallback_glyph_.empty()) continue;
        const auto& glyph = entry && !entry->glyph.empty() ? entry->glyph : fallback_glyph_;
        const auto group = entry ? std::string_view(entry->activity_group) : std::string_view{};
        items.push_back({std::string(id), std::string(layout_.container_title(id)), glyph,
            id == selected, entry && entry->badge ? entry->badge() : std::string{}});
        items.back().separator_before = vertical && !previous_group.empty() && !group.empty() && previous_group != group;
        previous_group = group;
    }
    return items;
}

std::string_view ActivityBar::activate(std::string_view id, const std::vector<ActivityDestination>& contributed) {
    if (layout_.container_area(id) != ViewArea::PrimarySideBar) return {};
    const bool registered = destination(destinations_, id) || destination(contributed, id) ||
        (!fallback_glyph_.empty() && !layout_.views(id).empty());
    if (!registered) return {};
    if (id == layout_.selected_container(ViewArea::PrimarySideBar)) {
        layout_.set_collapsed(ViewArea::PrimarySideBar, true);
        return {};
    }
    return layout_.reveal_container(id);
}

}
