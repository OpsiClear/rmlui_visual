#include <rmlui_visual/view_header.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace rmlui_visual {
namespace {

std::string_view adjacent_view(const ViewLayout& layout, std::string_view view, bool earlier) {
    const auto order = layout.views(layout.container(view));
    const auto current = std::find(order.begin(), order.end(), view);
    if (current == order.end()) return {};
    const auto open = [&](std::string_view id) { return layout.open(id); };
    if (earlier) {
        const auto previous = std::find_if(std::make_reverse_iterator(current), order.rend(), open);
        if (previous != order.rend()) return *previous;
    } else {
        const auto next = std::find_if(current + 1, order.end(), open);
        if (next != order.end()) return *next;
    }
    return {};
}

}

std::string view_header_id(ViewHeaderAction action, std::string_view target) {
    constexpr std::array names{"container:", "view:", "menu:", "collapse:", "earlier:", "later:",
        "move:", "reset:", "command:", "overflow:", "context-command:", "section:", "editor-close:"};
    return std::string("view-header.") + names.at(static_cast<std::size_t>(action)) + std::string(target);
}

ViewHeaderItem::ViewHeaderItem(ViewHeaderAction operation, std::string_view key, std::string caption,
        unsigned line, bool checked, bool available)
    : id(view_header_id(operation, key)), title(std::move(caption)), row(line), selected(checked),
      enabled(available), action(operation), target(key) {}

std::vector<ViewHeaderItem> mounted_view_tabs(const ViewLayout& layout,
        const std::vector<std::string_view>& members, std::string_view selected,
        const std::function<std::string(std::string_view)>& translate, bool blocked) {
    std::vector<ViewHeaderItem> items;
    for (const auto id : members) {
        if (!layout.visible(id)) continue;
        const auto label = layout.view_title(id);
        items.emplace_back(ViewHeaderAction::View, id, translate ? translate(label) : std::string(label),
            1, id == selected, !blocked);
    }
    return items;
}

std::string_view view_tab_target(const std::vector<ViewHeaderItem>& tabs, std::string_view command) {
    const auto item = std::find_if(tabs.begin(), tabs.end(), [&](const auto& value) {
        return value.id == command && value.enabled && value.action == ViewHeaderAction::View;
    });
    return item == tabs.end() ? std::string_view{} : item->target;
}

std::string view_mount_control_id(std::string_view mount, std::string_view command) {
    if (mount.empty()) return std::string(command);
    return "view-mount:" + std::string(mount) + ":" + std::string(command);
}

ViewHeader::ViewHeader(ViewLayout& layout, ViewArea area, const ActionRegistry* actions, std::string surface,
        std::function<ActionContext(std::string_view)> context)
    : layout_(layout), area_(area), actions_(actions), surface_(std::move(surface)), context_(std::move(context)) {}

const std::vector<ViewHeaderItem>& ViewHeader::present(const Translate& translate, bool blocked) {
    items_.clear();
    const auto selected = layout_.selected(area_);
    if (options_for_ != selected) dismiss_options();
    if (selected.empty()) return items_;
    const auto container = layout_.container(selected);
    auto containers = layout_.containers(area_);
    containers.erase(std::remove_if(containers.begin(), containers.end(),
        [&](auto id) { return layout_.views(id).empty(); }), containers.end());
    const auto title = [&](std::string_view caption) {
        return translate ? translate(caption) : std::string(caption);
    };
    auto add = [&](ViewHeaderAction op, std::string_view target, std::string caption,
                   unsigned row, bool checked = false, bool enabled = true) {
        items_.emplace_back(op, target, std::move(caption), row, checked, enabled && !blocked);
    };
    const auto add_region_actions = [&](unsigned line) {
        if (actions_) for (const auto& row : actions_->actions_at(surface_))
            add(ViewHeaderAction::Command, row.definition.id, title(row.definition.title), line, row.status.checked, row.status.enabled);
    };
    if (containers.size() > 1) {
        for (const auto group : containers) {
            const auto children = layout_.views(group);
            const bool available = std::any_of(children.begin(), children.end(), [&](auto id) { return layout_.open(id); });
            add(ViewHeaderAction::Container, group, title(layout_.container_title(group)), 0, group == container, available);
        }
        add_region_actions(0);
    }
    if (!layout_.stacked(container))
        for (auto& tab : mounted_view_tabs(layout_, layout_.views(container), selected, translate, blocked))
            items_.push_back(std::move(tab));
    add(ViewHeaderAction::Menu, selected, title("View actions"), 1, !options_for_.empty());
    if (containers.size() <= 1) add_region_actions(1);

    if (!options_for_.empty()) {
        if (actions_) for (const auto& row : actions_->present(menu_actions_)) {
            add(ViewHeaderAction::ContextCommand, row.definition.id, title(row.definition.title), 2,
                row.status.checked, row.status.enabled);
            if (!row.status.disabled_reason.empty()) items_.back().disabled_reason = title(row.status.disabled_reason);
        }
        add(ViewHeaderAction::Collapse, selected, title(layout_.view_collapsed(selected) ? "Expand view" : "Collapse view"), 2);
        add(ViewHeaderAction::Earlier, selected, title("Move view earlier"), 2, false, !adjacent_view(layout_, selected, true).empty());
        add(ViewHeaderAction::Later, selected, title("Move view later"), 2, false, !adjacent_view(layout_, selected, false).empty());
        for (const auto group : layout_.view_destinations(selected)) {
            auto label = title("Move to %s");
            const auto placeholder = label.find("%s");
            const auto name = title(layout_.container_title(group));
            if (placeholder != std::string::npos) label.replace(placeholder, 2, name);
            else label += " " + name;
            add(ViewHeaderAction::Move, group, std::move(label), 2);
        }
        add(ViewHeaderAction::Reset, selected, title("Reset View Location"), 2);
    }
    return items_;
}

bool ViewHeader::invoke(std::string_view id) {
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& value) { return value.id == id; });
    if (item == items_.end() || !item->enabled || layout_.selected(area_).empty()) return false;
    const auto& target = item->target;
    const auto selected = layout_.selected(area_);
    const auto container = layout_.container(selected);
    switch (item->action) {
    case ViewHeaderAction::Container:
        dismiss_options();
        return layout_.select_container(area_, target);
    case ViewHeaderAction::View: {
        const auto siblings = layout_.views(container);
        if (!layout_.open(target) || std::find(siblings.begin(), siblings.end(), target) == siblings.end()) return false;
        dismiss_options();
        layout_.reveal(target);
        return true;
    }
    case ViewHeaderAction::Menu:
        if (target != selected) return false;
        if (options_for_.empty()) {
            options_for_ = target;
            if (actions_ && context_) menu_actions_ = actions_->capture_actions(view_title_actions, context_(target));
        } else dismiss_options();
        return true;
    case ViewHeaderAction::Command:
        return actions_ && actions_->invoke(target);
    default:
        if (options_for_ != selected) return false;
        break;
    }
    switch (item->action) {
    case ViewHeaderAction::ContextCommand: {
        const auto action = std::find_if(menu_actions_.begin(), menu_actions_.end(),
            [&](const auto& command) { return command.id() == target; });
        if (!actions_ || action == menu_actions_.end() || !actions_->invoke(*action)) return false;
        dismiss_options();
        return true;
    }
    case ViewHeaderAction::Collapse:
        layout_.set_view_collapsed(selected, !layout_.view_collapsed(selected));
        dismiss_options();
        return true;
    case ViewHeaderAction::Earlier:
    case ViewHeaderAction::Later: {
        const bool earlier = item->action == ViewHeaderAction::Earlier;
        const auto anchor = adjacent_view(layout_, selected, earlier);
        return !anchor.empty() && layout_.place_view({std::string(selected), std::string(container), std::string(anchor), !earlier});
    }
    case ViewHeaderAction::Move: {
        if (!layout_.place_view({std::string(selected), target, {}})) return false;
        dismiss_options();
        return true;
    }
    case ViewHeaderAction::Reset:
        layout_.reset_view_location(selected);
        layout_.reveal(selected);
        dismiss_options();
        return true;
    default:
        return false;
    }
}

std::string_view ViewHeader::content_view() const {
    const auto selected = layout_.selected(area_);
    return layout_.view_collapsed(selected) ? std::string_view{} : selected;
}

}
