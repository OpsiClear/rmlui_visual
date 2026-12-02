#include <rmlui_visual/views.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {
std::size_t index_of(ViewArea area) { return static_cast<std::size_t>(area); }

bool collapsible(ViewArea area) {
    return area == ViewArea::PrimarySideBar || area == ViewArea::SecondarySideBar || area == ViewArea::Panel;
}
constexpr auto unassigned = std::numeric_limits<std::size_t>::max();
constexpr float minimum_stack_weight = 1.f / 16.f;
constexpr float maximum_stack_weight = 1024.f;

void write_id(std::ostream& out, std::string_view id) {
    constexpr char digits[] = "0123456789abcdef";
    out << ' ';
    if (id.empty()) out << '-';
    for (const unsigned char byte : id) out << digits[byte >> 4] << digits[byte & 15];
}

bool read_id(std::istream& in, std::string& id) {
    std::string encoded;
    if (!(in >> encoded)) return false;
    id.clear();
    if (encoded == "-") return true;
    if (encoded.size() % 2 != 0) return false;
    constexpr std::string_view digits = "0123456789abcdef";
    id.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const auto high = digits.find(encoded[i]);
        const auto low = digits.find(encoded[i + 1]);
        if (high == std::string_view::npos || low == std::string_view::npos) return false;
        id.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}
}

float PanelSize::height(float available, float minimum_panel, float minimum_editor) const {
    if (!std::isfinite(available) || available <= 0) return 0;
    if (maximized) return available;
    const float limit = std::max(0.f, available - std::max(0.f, minimum_editor));
    const float requested = available * (std::isfinite(fraction) ? fraction : .3f);
    return std::clamp(requested, std::min(limit, std::max(0.f, minimum_panel)), limit);
}

void PanelSize::resize(float height, float available) {
    if (std::isfinite(height) && std::isfinite(available) && available > 0)
        fraction = std::clamp(height / available, 0.f, 1.f);
}

ViewLayout::ViewLayout(std::vector<ViewContribution> views, const std::vector<ContainerContribution>& containers) {
    views_.reserve(views.size());
    for (auto& view : views) {
        if (view.id.empty() || find(view.id)) throw std::invalid_argument("Empty or duplicate view ID: " + view.id);
        const auto open = view.open_by_default;
        views_.push_back({std::move(view), unassigned, unassigned, 0, open});
    }
    for (const auto& definition : containers) {
        if (definition.id.empty() || find_container(definition.id))
            throw std::invalid_argument("Empty or duplicate view container ID: " + definition.id);
        const auto container = containers_.size();
        containers_.push_back({definition.id, definition.default_area, definition.default_area,
            {}, {}, false, definition.title, definition.policy});
        auto& members = containers_.back().views;
        for (const auto& id : definition.views) {
            const auto index = find(id);
            if (!index || views_[*index].container != unassigned)
                throw std::invalid_argument("Unknown or multiply assigned view: " + id);
            auto& view = views_[*index];
            view.default_container = view.container = container;
            view.default_position = members.size();
            members.push_back(*index);
        }
    }
    for (std::size_t i = 0; i < views_.size(); ++i) {
        auto& view = views_[i];
        if (view.container != unassigned) continue;
        if (find_container(view.definition.id))
            throw std::invalid_argument("Loose view ID conflicts with a container: " + view.definition.id);
        const auto area = view.definition.default_area;
        view.default_container = view.container = containers_.size();
        containers_.push_back({view.definition.id, area, area, {i}, {}, true});
    }
    for (std::size_t i = 0; i < containers_.size(); ++i)
        regions_.at(index_of(containers_[i].area)).containers.push_back(i);
}

void ViewLayout::add_container(std::string id, ViewArea area, std::string title, ContainerPolicy policy, bool stacked) {
    if (id.empty() || find_container(id) || index_of(area) >= regions_.size())
        throw std::invalid_argument("Invalid or duplicate view container: " + id);
    auto& order = regions_[index_of(area)].containers;
    order.reserve(order.size() + 1);
    const auto index = containers_.size();
    containers_.push_back({std::move(id), area, area, {}, {}, false, std::move(title), policy, true, stacked, stacked});
    order.push_back(index);
}

void ViewLayout::add_view(ViewContribution view, std::string_view container) {
    const auto parent = find_container(container);
    if (view.id.empty() || find(view.id) || !parent)
        throw std::invalid_argument("Invalid, duplicate or unassigned view: " + view.id);
    auto& members = containers_[*parent].views;
    members.reserve(members.size() + 1);
    const auto index = views_.size();
    const auto open = view.open_by_default;
    std::size_t position = 0;
    for (const auto& sibling : views_)
        if (sibling.default_container == *parent) position = std::max(position, sibling.default_position + 1);
    views_.push_back({std::move(view), *parent, *parent, position, open});
    members.push_back(index);
}

bool ViewLayout::remove_container(std::string_view id) {
    const auto container = find_container(id);
    if (!container) return false;
    const auto snapshot = serialize();
    auto proposed = *this;
    proposed.containers_.erase(proposed.containers_.begin() + *container);
    auto& views = proposed.views_;
    views.erase(std::remove_if(views.begin(), views.end(), [&](const auto& view) {
        return view.default_container == *container;
    }), views.end());
    for (auto& view : views) {
        if (view.default_container > *container) --view.default_container;
        view.container = view.default_container;
    }
    if (!proposed.restore(snapshot)) return false;
    *this = std::move(proposed);
    return true;
}

bool ViewLayout::set_container_available(std::string_view id, bool available) {
    const auto index = find_container(id);
    if (!index) return false;
    containers_[*index].available = available;
    return true;
}

bool ViewLayout::container_available(std::string_view id) const {
    const auto index = find_container(id);
    return index && containers_[*index].available;
}

std::optional<ViewArea> ViewLayout::container_area(std::string_view id) const {
    const auto index = find_container(id);
    return index ? std::optional{containers_[*index].area} : std::nullopt;
}

bool ViewLayout::available(const View& view) const {
    return containers_[view.default_container].available && containers_[view.container].available;
}

bool ViewLayout::has_view(std::string_view id) const {
    return find(id).has_value();
}

bool ViewLayout::view_available(std::string_view id) const {
    const auto index = find(id);
    return index && available(views_[*index]);
}

std::string_view ViewLayout::view_title(std::string_view id) const {
    if (const auto index = find(id)) {
        const auto& view = views_[*index].definition;
        return view.title.empty() ? view.id : view.title;
    }
    return {};
}

std::string_view ViewLayout::container_title(std::string_view id) const {
    if (const auto index = find_container(id)) {
        const auto& container = containers_[*index];
        return container.title.empty()
            ? (container.loose ? view_title(id) : std::string_view(container.id)) : std::string_view(container.title);
    }
    return {};
}

bool ViewLayout::select_container(ViewArea area, std::string_view id) {
    const auto index = find_container(id);
    if (!index || containers_[*index].area != area || preferred(containers_[*index]).empty()) return false;
    set_collapsed(area, false);
    missing_selection_[index_of(area)].clear();
    regions_[index_of(area)].selected = index;
    return true;
}

std::optional<std::size_t> ViewLayout::find(std::string_view id) const {
    const auto view = std::find_if(views_.begin(), views_.end(),
        [id](const View& view) { return view.definition.id == id; });
    if (view == views_.end()) return {};
    return static_cast<std::size_t>(view - views_.begin());
}

std::optional<std::size_t> ViewLayout::find_container(std::string_view id) const {
    const auto result = std::find_if(containers_.begin(), containers_.end(),
        [id](const Container& candidate) { return candidate.id == id; });
    if (result == containers_.end()) return {};
    return static_cast<std::size_t>(result - containers_.begin());
}

void ViewLayout::reset() {
    regions_ = {};
    panel_alignment_ = PanelAlignment::FullWidth;
    panel_position_ = PanelPosition::Bottom;
    activity_bar_position_ = ActivityBarPosition::Side;
    sidebar_position_ = SideBarPosition::Left;
    missing_selection_ = {};
    missing_containers_.clear();
    missing_views_.clear();
    for (std::size_t i = 0; i < containers_.size(); ++i) {
        auto& container = containers_[i];
        container.area = container.default_area;
        container.preferred.reset();
        container.views.clear();
        container.stacked = container.default_stacked;
        regions_[index_of(container.area)].containers.push_back(i);
    }
    for (std::size_t i = 0; i < views_.size(); ++i) {
        auto& view = views_[i];
        view.container = view.default_container;
        view.open = view.definition.open_by_default;
        view.collapsed = false;
        view.weight = 1.f;
        containers_[view.container].views.push_back(i);
    }
    for (auto& container : containers_)
        std::sort(container.views.begin(), container.views.end(), [&](std::size_t a, std::size_t b) {
            return views_[a].default_position < views_[b].default_position;
        });
}

ViewArea ViewLayout::area(std::string_view id) const {
    return containers_[views_[find(id).value()].container].area;
}

void ViewLayout::place(std::string_view id, ViewArea area) {
    move_container(container(id), area);
}

bool ViewLayout::move_container(std::string_view id, ViewArea area, std::optional<std::size_t> position) {
    const auto index = find_container(id);
    if (!index || index_of(area) >= regions_.size()) return false;
    auto& container = containers_[*index];
    if (container.policy.fixed_area && area != container.default_area) return false;
    if (container.area == area && !position) return true;
    auto& source = regions_[index_of(container.area)];
    auto& target = regions_[index_of(area)];
    if (container.area != area) {
        target.containers.reserve(target.containers.size() + 1);
        if (source.selected == index) source.selected.reset();
    }
    source.containers.erase(std::find(source.containers.begin(), source.containers.end(), *index));
    const auto offset = std::min(position.value_or(target.containers.size()), target.containers.size());
    target.containers.insert(target.containers.begin() + offset, *index);
    container.area = area;
    return true;
}

bool ViewLayout::can_place_container(const ContainerPlacement& placement) const {
    const auto index = find_container(placement.container);
    if (!index || !containers_[*index].available) return false;
    if (placement.area != ViewArea::PrimarySideBar && placement.area != ViewArea::SecondarySideBar &&
            placement.area != ViewArea::Panel)
        return false;
    const auto& container = containers_[*index];
    if (container.policy.fixed_area && placement.area != container.default_area) return false;
    if (!placement.anchor_container.empty()) {
        if (placement.anchor_container == placement.container) return false;
        const auto anchor = find_container(placement.anchor_container);
        if (!anchor || containers_[*anchor].area != placement.area || !containers_[*anchor].available) return false;
    }
    return true;
}

bool ViewLayout::place_container(const ContainerPlacement& placement) {
    if (!can_place_container(placement)) return false;
    const auto& order = regions_[index_of(placement.area)].containers;
    std::size_t target_pos = order.size();
    const auto moving_index = *find_container(placement.container);
    if (!placement.anchor_container.empty()) {
        const auto anchor_index = *find_container(placement.anchor_container);
        const auto it = std::find(order.begin(), order.end(), anchor_index);
        if (it == order.end()) return false;
        target_pos = static_cast<std::size_t>(it - order.begin()) + (placement.after ? 1 : 0);
        if (containers_[moving_index].area == placement.area) {
            const auto from = static_cast<std::size_t>(std::find(order.begin(), order.end(), moving_index) - order.begin());
            if (from < target_pos) --target_pos;
            if (from == target_pos) return false;
        }
    }
    if (!move_container(placement.container, placement.area, target_pos)) return false;
    select_container(placement.area, placement.container);
    return true;
}

bool ViewLayout::can_move_view(std::string_view id, std::string_view container) const {
    const auto index = find(id), destination = find_container(container);
    if (!index || !destination) return false;
    const auto& view = views_[*index];
    if (view.container == *destination || view.default_container == *destination) return true;
    if (view.definition.fixed_container) return false;
    const auto& policy = containers_[*destination].policy;
    if (policy.private_views) return false;
    const auto& targets = view.definition.move_targets;
    if (targets.empty())
        return !policy.explicit_members && !containers_[view.default_container].policy.private_views;
    return std::find(targets.begin(), targets.end(), container) != targets.end();
}

std::vector<std::string_view> ViewLayout::view_destinations(std::string_view id) const {
    std::vector<std::string_view> destinations;
    const auto index = find(id);
    if (!index || !available(views_[*index])) return destinations;
    const auto& view = views_[*index];
    const auto& source = containers_[view.container];
    const auto add = [&](const Container& container) {
        if (container.id != source.id && container.available && can_move_view(id, container.id) &&
            std::find(destinations.begin(), destinations.end(), container.id) == destinations.end())
            destinations.push_back(container.id);
    };
    if (view.definition.move_targets.empty()) {
        for (const auto container : regions_[index_of(source.area)].containers) add(containers_[container]);
    } else {
        add(containers_[view.default_container]);
        for (const auto& target : view.definition.move_targets)
            if (const auto container = find_container(target)) add(containers_[*container]);
    }
    return destinations;
}

std::string_view ViewLayout::home_in(std::string_view id, ViewArea area) const {
    const auto index = find(id);
    if (!index) return {};
    const auto& home = containers_[views_[*index].default_container];
    return home.area == area ? std::string_view(home.id) : std::string_view{};
}

bool ViewLayout::move_view(std::string_view id, std::string_view container, std::size_t position) {
    if (!can_move_view(id, container)) return false;
    const auto index = find(id), destination = find_container(container);
    auto& view = views_[*index];
    auto& source = containers_[view.container];
    auto& target = containers_[*destination];
    if (view.container != *destination) target.views.reserve(target.views.size() + 1);
    source.views.erase(std::find(source.views.begin(), source.views.end(), *index));
    if (view.container != *destination && source.preferred == index) source.preferred.reset();
    target.views.insert(target.views.begin() + std::min(position, target.views.size()), *index);
    view.container = *destination;
    for (auto& missing : missing_containers_) {
        auto& members = missing.members;
        members.erase(std::remove_if(members.begin(), members.end(), [&](const auto& member) {
            return member.second == id;
        }), members.end());
    }
    return true;
}

std::optional<std::size_t> ViewLayout::placement_index(const ViewPlacement& placement) const {
    const auto index = find(placement.view), target = find_container(placement.container);
    if (!index || !target || !available(views_[*index]) || placement.view == placement.anchor) return {};
    const auto source = views_[*index].container;
    if (source != *target) {
        const auto destinations = view_destinations(placement.view);
        if (std::find(destinations.begin(), destinations.end(), placement.container) == destinations.end()) return {};
    }
    const auto& order = containers_[*target].views;
    auto offset = order.size();
    if (!placement.anchor.empty()) {
        const auto member = find(placement.anchor);
        if (!member || !views_[*member].open || !available(views_[*member])) return {};
        const auto anchor = std::find(order.begin(), order.end(), *member);
        if (anchor == order.end()) return {};
        offset = static_cast<std::size_t>(anchor - order.begin()) + placement.after;
    }
    if (source == *target) {
        const auto from = static_cast<std::size_t>(std::find(order.begin(), order.end(), *index) - order.begin());
        if (from < offset) --offset;
        if (from == offset) return {};
    }
    return offset;
}

bool ViewLayout::can_place_view(const ViewPlacement& placement) const {
    return placement_index(placement).has_value();
}

bool ViewLayout::place_view(const ViewPlacement& placement) {
    const auto index = placement_index(placement);
    const bool reorder_stack = container(placement.view) == placement.container && stacked(placement.container);
    if (!index || !move_view(placement.view, placement.container, *index)) return false;
    if (reorder_stack) prefer(placement.view);
    else reveal(placement.view);
    return true;
}

void ViewLayout::reset_view_location(std::string_view id) {
    if (const auto index = find(id)) {
        const auto& view = views_[*index];
        auto& parent = containers_[view.default_container];
        const auto before = std::count_if(parent.views.begin(), parent.views.end(), [&](std::size_t other) {
            const auto& sibling = views_[other];
            return sibling.default_container == view.default_container && sibling.default_position < view.default_position;
        });
        move_view(id, parent.id, static_cast<std::size_t>(before));
        if (parent.loose && parent.views.size() == 1) {
            const auto& order = regions_[index_of(parent.default_area)].containers;
            const auto position = std::count_if(order.begin(), order.end(), [&](std::size_t sibling) {
                return sibling < view.default_container && containers_[sibling].default_area == parent.default_area;
            });
            move_container(parent.id, parent.default_area, static_cast<std::size_t>(position));
        }
    }
}

std::string_view ViewLayout::container(std::string_view id) const {
    const auto index = find(id);
    return index ? std::string_view(containers_[views_[*index].container].id) : std::string_view{};
}

std::vector<std::string_view> ViewLayout::containers(ViewArea area) const {
    const auto& order = regions_.at(index_of(area)).containers;
    std::vector<std::string_view> result;
    result.reserve(order.size());
    for (const auto index : order)
        if (containers_[index].available) result.push_back(containers_[index].id);
    return result;
}

std::vector<std::string_view> ViewLayout::views(std::string_view container) const {
    std::vector<std::string_view> result;
    if (const auto index = find_container(container); index && containers_[*index].available) {
        result.reserve(containers_[*index].views.size());
        for (const auto member : containers_[*index].views)
            if (available(views_[member])) result.push_back(views_[member].definition.id);
    }
    return result;
}

std::vector<std::string_view> ViewLayout::available_views() const {
    std::vector<std::string_view> result;
    result.reserve(views_.size());
    for (const auto& view : views_)
        if (available(view)) result.push_back(view.definition.id);
    return result;
}

std::string_view ViewLayout::preferred_view(std::string_view container) const {
    const auto index = find_container(container);
    return index ? preferred(containers_[*index]) : std::string_view{};
}

void ViewLayout::prefer(std::string_view id) {
    if (const auto index = find(id)) {
        const auto container = views_[*index].container;
        auto& parent = containers_[container];
        if (!available(views_[*index])) return;
        parent.preferred = index;
        missing_selection_[index_of(parent.area)].clear();
        regions_[index_of(parent.area)].selected = container;
    }
}

void ViewLayout::reveal(std::string_view id) {
    if (const auto index = find(id)) {
        auto& view = views_[*index];
        if (!available(view)) return;
        view.open = true;
        view.collapsed = false;
        set_collapsed(containers_[view.container].area, false);
        prefer(id);
    }
}

std::string_view ViewLayout::reveal_container(std::string_view id) {
    const auto index = find_container(id);
    if (!index || !containers_[*index].available || containers_[*index].views.empty()) return {};
    const auto& group = containers_[*index];
    auto view = preferred(group);
    if (view.empty()) {
        auto member = group.preferred;
        if (!member || !available(views_[*member])) {
            const auto next = std::find_if(group.views.begin(), group.views.end(),
                [&](std::size_t i) { return available(views_[i]); });
            if (next == group.views.end()) return {};
            member = *next;
        }
        view = views_[*member].definition.id;
    }
    reveal(view);
    return view;
}

void ViewLayout::close(std::string_view id) {
    if (const auto index = find(id)) views_[*index].open = false;
}

bool ViewLayout::open(std::string_view id) const {
    const auto index = find(id);
    return index && views_[*index].open && available(views_[*index]);
}

bool ViewLayout::visible(std::string_view id) const {
    const auto index = find(id);
    if (!index || !views_[*index].open || !available(views_[*index])) return false;
    const auto& parent = containers_[views_[*index].container];
    return !collapsed(parent.area);
}

void ViewLayout::set_view_collapsed(std::string_view id, bool collapsed) {
    if (const auto index = find(id)) views_[*index].collapsed = collapsed;
}

bool ViewLayout::view_collapsed(std::string_view id) const {
    const auto index = find(id);
    return index && views_[*index].collapsed;
}

bool ViewLayout::set_stacked(std::string_view id, bool stacked) {
    const auto index = find_container(id);
    if (!index) return false;
    containers_[*index].stacked = stacked;
    return true;
}

bool ViewLayout::stacked(std::string_view id) const {
    const auto index = find_container(id);
    return index && containers_[*index].stacked;
}

float ViewLayout::stack_weight(std::string_view id) const {
    const auto index = find(id);
    return index ? views_[*index].weight : 1.f;
}

bool ViewLayout::resize_stack_pair(std::string_view first, std::string_view second, float fraction) {
    const auto a = find(first), b = find(second);
    if (!a || !b || a == b || !std::isfinite(fraction) || !open(first) || !open(second) ||
        views_[*a].collapsed || views_[*b].collapsed) return false;
    auto& left = views_[*a];
    auto& right = views_[*b];
    const auto& group = containers_[left.container];
    if (left.container != right.container || !group.stacked || collapsed(group.area)) return false;
    const auto begin = std::find(group.views.begin(), group.views.end(), *a);
    const auto next = std::find_if(std::next(begin), group.views.end(), [&](auto member) {
        const auto& view = views_[member];
        return view.open && !view.collapsed && available(view);
    });
    if (next == group.views.end() || *next != *b) return false;
    const auto total = left.weight + right.weight;
    left.weight = std::clamp(total * std::clamp(fraction, 0.f, 1.f),
        std::max(minimum_stack_weight, total - maximum_stack_weight),
        std::min(maximum_stack_weight, total - minimum_stack_weight));
    right.weight = total - left.weight;
    return true;
}

void ViewLayout::set_collapsed(ViewArea area, bool collapsed) {
    if (collapsible(area)) regions_[index_of(area)].collapsed = collapsed;
}

bool ViewLayout::collapsed(ViewArea area) const { return collapsible(area) && regions_[index_of(area)].collapsed; }

std::string_view ViewLayout::preferred(const Container& container) const {
    if (!container.available) return {};
    if (const auto index = container.preferred) {
        if (views_[*index].open && available(views_[*index])) return views_[*index].definition.id;
    }
    for (const auto index : container.views)
        if (views_[index].open && available(views_[index])) return views_[index].definition.id;
    return {};
}

std::optional<std::size_t> ViewLayout::preferred_container(ViewArea area) const {
    const auto& region = regions_.at(index_of(area));
    auto eligible = [&](std::size_t index) { return !preferred(containers_[index]).empty(); };
    if (region.selected && eligible(*region.selected)) return region.selected;
    const auto first = std::find_if(region.containers.begin(), region.containers.end(), eligible);
    return first == region.containers.end() ? std::nullopt : std::optional{*first};
}

std::string_view ViewLayout::preferred(ViewArea area) const {
    const auto index = preferred_container(area);
    return index ? preferred(containers_[*index]) : std::string_view{};
}

std::string_view ViewLayout::selected_container(ViewArea area) const {
    if (collapsed(area)) return {};
    const auto index = preferred_container(area);
    return index ? std::string_view(containers_[*index].id) : std::string_view{};
}

std::string_view ViewLayout::selected(ViewArea area) const {
    return collapsed(area) ? std::string_view{} : preferred(area);
}

PanelSize& ViewLayout::extent(ViewArea area) { return regions_.at(index_of(area)).extent; }
const PanelSize& ViewLayout::extent(ViewArea area) const { return regions_.at(index_of(area)).extent; }

std::string ViewLayout::serialize() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const auto has_stack = [](const auto& group) { return group.stacked; };
    const auto resized = [](const auto& view) { return view.weight != 1.f; };
    const bool stacks = std::any_of(containers_.begin(), containers_.end(),
            [](const auto& group) { return group.stacked || group.default_stacked; }) ||
        std::any_of(missing_containers_.begin(), missing_containers_.end(), has_stack) ||
        std::any_of(views_.begin(), views_.end(), resized) ||
        std::any_of(missing_views_.begin(), missing_views_.end(), resized);
    const bool legacy_chrome = panel_position_ == PanelPosition::Bottom &&
        (panel_alignment_ == PanelAlignment::FullWidth || panel_alignment_ == PanelAlignment::EditorWidth) &&
        activity_bar_position_ == ActivityBarPosition::Side && sidebar_position_ == SideBarPosition::Left;
    const bool v4 = !legacy_chrome;
    const auto alignment_name = [&] {
        switch (panel_alignment_) {
        case PanelAlignment::FullWidth: return "full";
        case PanelAlignment::EditorWidth: return "editor";
        case PanelAlignment::Left: return "left";
        case PanelAlignment::Right: return "right";
        }
        return "full";
    };
    const auto panel_pos_name = [&] {
        switch (panel_position_) {
        case PanelPosition::Bottom: return "bottom";
        case PanelPosition::Left: return "left";
        case PanelPosition::Right: return "right";
        }
        return "bottom";
    };
    const auto activity_pos_name = [&] {
        switch (activity_bar_position_) {
        case ActivityBarPosition::Side: return "side";
        case ActivityBarPosition::Top: return "top";
        case ActivityBarPosition::Hidden: return "hidden";
        }
        return "side";
    };
    const auto sidebar_pos_name = [&] {
        return sidebar_position_ == SideBarPosition::Right ? "right" : "left";
    };
    const bool use_stacks = v4 || stacks;
    if (v4) {
        out << "rmlui-visual-layout/4 " << panel_pos_name() << ' ' << alignment_name() << ' '
            << activity_pos_name() << ' ' << sidebar_pos_name();
    } else {
        const bool editor = panel_alignment_ == PanelAlignment::EditorWidth;
        out << (stacks ? (editor ? "rmlui-visual-layout/3 editor" : "rmlui-visual-layout/3 full") :
                editor ? "rmlui-visual-layout/2 editor" : "rmlui-visual-layout/1");
    }
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    struct SavedContainer {
        std::string_view id, preferred;
        std::vector<std::string_view> members;
        bool stacked;
    };
    std::array<std::vector<SavedContainer>, area_count> groups;
    std::set<std::string_view> dormant;
    for (const auto& missing : missing_containers_)
        if (!find_container(missing.id))
            for (const auto& member : missing.members) dormant.insert(member.second);
    std::size_t group_count = containers_.size();
    for (std::size_t i = 0; i < regions_.size(); ++i) {
        const auto& region = regions_[i];
        out << ' ' << region.collapsed << ' ' << region.extent.fraction << ' ' << region.extent.maximized;
        write_id(out, region.selected ? containers_[*region.selected].id : missing_selection_[i]);
        auto& area = groups[i];
        area.reserve(region.containers.size());
        for (const auto index : region.containers) {
            const auto& container = containers_[index];
            auto& group = area.emplace_back(SavedContainer{container.id,
                container.preferred ? std::string_view(views_[*container.preferred].definition.id) : std::string_view{}, {}, container.stacked});
            group.members.reserve(container.views.size());
            for (const auto member : container.views)
                if (!dormant.count(views_[member].definition.id)) group.members.push_back(views_[member].definition.id);
        }
    }
    for (const auto& missing : missing_containers_) {
        const auto index = find_container(missing.id);
        auto& area = groups[index ? index_of(containers_[*index].area) : missing.area];
        auto group = std::find_if(area.begin(), area.end(), [&](const auto& saved) { return saved.id == missing.id; });
        if (group == area.end()) {
            group = area.insert(area.begin() + std::min(missing.position, area.size()), SavedContainer{missing.id, {}, {}, missing.stacked});
            ++group_count;
        }
        for (const auto& [position, member] : missing.members) {
            if (index && find(member)) continue;
            group->members.insert(group->members.begin() + std::min(position, group->members.size()), member);
            if (group->preferred.empty() && missing.preferred == member) group->preferred = member;
        }
    }
    out << ' ' << group_count;
    for (std::size_t i = 0; i < groups.size(); ++i) for (const auto& group : groups[i]) {
        out << ' ' << i;
        write_id(out, group.id);
        write_id(out, group.preferred);
        if (use_stacks) out << ' ' << group.stacked;
        out << ' ' << group.members.size();
        for (const auto member : group.members) write_id(out, member);
    }
    const auto missing_count = std::count_if(missing_views_.begin(), missing_views_.end(),
        [&](const auto& view) { return !find(view.id); });
    out << ' ' << views_.size() + static_cast<std::size_t>(missing_count);
    for (const auto& view : views_) {
        write_id(out, view.definition.id);
        out << ' ' << view.open << ' ' << view.collapsed;
        if (use_stacks) out << ' ' << view.weight;
    }
    for (const auto& view : missing_views_) if (!find(view.id)) {
        write_id(out, view.id);
        out << ' ' << view.open << ' ' << view.collapsed;
        if (use_stacks) out << ' ' << view.weight;
    }
    return out.str();
}

bool ViewLayout::restore(std::string_view serialized) {
    std::istringstream in{std::string(serialized)};
    in.imbue(std::locale::classic());
    std::string version;
    if (!(in >> version)) return false;
    const bool v4 = version == "rmlui-visual-layout/4";
    const bool stacks = v4 || version == "rmlui-visual-layout/3";
    if (!stacks && version != "rmlui-visual-layout/1" && version != "rmlui-visual-layout/2") return false;

    auto layout = *this;
    layout.reset();
    if (v4) {
        std::string ppos, align, apos, spos;
        if (!(in >> ppos >> align >> apos >> spos)) return false;
        if (ppos == "bottom") layout.set_panel_position(PanelPosition::Bottom);
        else if (ppos == "left") layout.set_panel_position(PanelPosition::Left);
        else if (ppos == "right") layout.set_panel_position(PanelPosition::Right);
        else return false;

        if (align == "full") layout.set_panel_alignment(PanelAlignment::FullWidth);
        else if (align == "editor") layout.set_panel_alignment(PanelAlignment::EditorWidth);
        else if (align == "left") layout.set_panel_alignment(PanelAlignment::Left);
        else if (align == "right") layout.set_panel_alignment(PanelAlignment::Right);
        else return false;

        if (apos == "side") layout.set_activity_bar_position(ActivityBarPosition::Side);
        else if (apos == "top") layout.set_activity_bar_position(ActivityBarPosition::Top);
        else if (apos == "hidden") layout.set_activity_bar_position(ActivityBarPosition::Hidden);
        else return false;

        if (spos == "left") layout.set_sidebar_position(SideBarPosition::Left);
        else if (spos == "right") layout.set_sidebar_position(SideBarPosition::Right);
        else return false;
    } else if (stacks || version == "rmlui-visual-layout/2") {
        std::string alignment;
        if (!(in >> alignment) || (alignment != "editor" && (!stacks || alignment != "full"))) return false;
        if (alignment == "editor") layout.set_panel_alignment(PanelAlignment::EditorWidth);
    }
    std::array<std::string, area_count> selected;
    for (std::size_t i = 0; i < layout.regions_.size(); ++i) {
        auto& region = layout.regions_[i];
        bool collapsed = false;
        if (!(in >> collapsed >> region.extent.fraction >> region.extent.maximized) ||
            !std::isfinite(region.extent.fraction) || region.extent.fraction < 0 || region.extent.fraction > 1 ||
            !read_id(in, selected[i])) return false;
        layout.set_collapsed(static_cast<ViewArea>(i), collapsed);
    }

    std::array<std::size_t, area_count> positions{}, saved_positions{};
    std::set<std::string> named_containers, assigned_views;
    std::size_t count = 0;
    if (!(in >> count) || count > serialized.size()) return false;
    for (std::size_t i = 0; i < count; ++i) {
        std::size_t area = 0, children = 0;
        std::string id, preferred_id;
        bool stacked = false;
        if (!(in >> area) || area >= layout.regions_.size() || !read_id(in, id) || id.empty() ||
            !named_containers.insert(id).second || !read_id(in, preferred_id) ||
            (stacks && !(in >> stacked)) || !(in >> children) || children > serialized.size()) return false;
        const auto container = layout.find_container(id);
        if (container && layout.move_container(id, static_cast<ViewArea>(area), positions[area])) ++positions[area];
        MissingContainer missing{id, preferred_id, area, saved_positions[area]++, {}, stacked};
        std::size_t position = 0;
        for (std::size_t j = 0; j < children; ++j) {
            std::string member;
            if (!read_id(in, member) || member.empty() || !assigned_views.insert(member).second) return false;
            if (container && layout.move_view(member, id, position)) ++position;
            else if (!container || !layout.find(member)) missing.members.emplace_back(j, std::move(member));
        }
        if (!container || !missing.members.empty()) layout.missing_containers_.push_back(std::move(missing));
        if (container) {
            if (stacks) layout.containers_[*container].stacked = stacked;
            const auto view = layout.find(preferred_id);
            if (view && layout.views_[*view].container == *container)
                layout.containers_[*container].preferred = view;
        }
    }

    std::set<std::string> named_views;
    if (!(in >> count) || count > serialized.size()) return false;
    for (std::size_t i = 0; i < count; ++i) {
        std::string id;
        bool open = false, collapsed = false;
        float weight = 1.f;
        if (!read_id(in, id) || id.empty() || !named_views.insert(id).second || !(in >> open >> collapsed) ||
            (stacks && (!(in >> weight) || !std::isfinite(weight) || weight < minimum_stack_weight || weight > maximum_stack_weight))) return false;
        if (const auto index = layout.find(id)) {
            layout.views_[*index].open = open;
            layout.views_[*index].collapsed = collapsed;
            layout.views_[*index].weight = weight;
        } else layout.missing_views_.push_back({std::move(id), open, collapsed, weight});
    }
    if (in >> version) return false;
    for (std::size_t i = 0; i < selected.size(); ++i) {
        if (const auto index = layout.find_container(selected[i])) {
            if (index_of(layout.containers_[*index].area) == i) layout.regions_[i].selected = index;
        } else if (named_containers.count(selected[i])) layout.missing_selection_[i] = std::move(selected[i]);
    }
    *this = std::move(layout);
    return true;
}

}
