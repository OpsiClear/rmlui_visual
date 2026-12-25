#include "workbench_input_internal.hpp"

#include "mounted_pane.hpp"
#include "quick_pick_view.hpp"

#include <rmlui_visual/locale.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

bool Workbench::accessibility_observed() const {
  return impl_->accessibility.observed();
}

void Workbench::describe_accessibility(AccessibilityFrame &host) const {
  const auto &p = *impl_;
  p.describe(host);
  if (p.announcement.empty())
    return;
  // Within a modal, only its own controls are read.
  const auto parent = host.modal && !host.controls.empty()
                          ? host.controls.front().id
                          : std::string();
  host.controls
      .emplace_back("announcement/" + std::to_string(p.announcement_number),
                    parent, p.announcement, AccessibleRole::Text, Rect{})
      .live = true;
}

void Workbench::announce(std::string text) {
  if (text.empty())
    return;
  auto &p = *impl_;
  if (p.announced || p.announcement.empty())
    p.announcement = std::move(text);
  else
    p.announcement += "\n" + text;
  p.announced = false;
  ++p.announcement_number;
}

void Workbench::Impl::describe(AccessibilityFrame &host) const {
  const auto &p = *this;
  if (host.modal)
    return;
  if (p.picker_open()) {
    host = {};
    host.modal = true;
    p.quick_pick->describe_accessibility(host);
    return;
  }
  if (const auto *modal = p.modal_pane(); modal && !p.frame.blocked) {
    host = {};
    modal->describe_accessibility(host, p.frame.framebuffer_scale);
    host.modal = true;
    return;
  }
  if (!p.frame.blocked)
    for (auto *pane : p.mounted_panes)
      pane->describe_accessibility(host, p.frame.framebuffer_scale);
  const auto *focus =
      p.focused && !p.frame.blocked ? p.context->GetFocusElement() : nullptr;
  const auto describe = [&](Rml::Element *element, const std::string &parent,
                            std::optional<bool> selected = {},
                            std::optional<bool> expanded = {},
                            std::optional<AccessibleRole> as = {}) {
    const auto bounds = p.button_bounds(element);
    if (bounds.width <= 0 || bounds.height <= 0)
      return;
    const auto role = as                     ? *as
                      : selected.has_value() ? AccessibleRole::Tab
                                             : AccessibleRole::Button;
    auto &node = host.controls.emplace_back(
        "control/" + element->GetId(), parent,
        element->GetAttribute<Rml::String>("aria-label", ""), role, bounds);
    node.enabled = node.focusable =
        !p.frame.blocked && !element->HasAttribute("disabled");
    node.invokable = node.enabled;
    node.help = workbench_input::control_help(p.options, *element, node.name);
    node.selected = selected;
    node.expanded = expanded;
    if (expanded && parent == "activity")
      node.can_collapse = false;
    if (element->HasAttribute("aria-pressed"))
      node.checked = element->GetAttribute<bool>("aria-pressed", false);
    if (focus == element)
      host.focused = node.id;
  };
  const auto describe_activity = [&](Rml::Element *button, bool selected,
                                     std::optional<bool> expanded) {
    if (expanded)
      describe(button, "activity", {}, expanded);
    else
      describe(button, "activity", selected);
  };
  // Placement leaves the side rail's width and the toolbar's height to the
  // layout engine.
  const auto rail = p.element_bounds(p.rail_element);
  if (p.rail_visible && rail.width > 0 && rail.height > 0) {
    host.controls.emplace_back("activity", "", std::string(localize("Activity Bar")),
                               AccessibleRole::TabList, rail);
    for (std::size_t i = 0; i < p.activities.size(); ++i)
      describe_activity(p.activity_buttons[i], p.activities[i].selected,
                        p.activities[i].expanded);
  }
  const auto toolbar = p.element_bounds(p.toolbar_element);
  if (p.toolbar_visible && toolbar.width > 0 && toolbar.height > 0) {
    host.controls.emplace_back("toolbar", "",
                               p.toolbar_caption.empty()
                                   ? std::string(localize("Toolbar"))
                                   : p.toolbar_caption,
                               AccessibleRole::Toolbar, toolbar);
    describe(p.toolbar_more, "toolbar");
  }
  if (p.title_bar.visible) {
    host.controls.emplace_back("titlebar", "", "", AccessibleRole::Group,
                               p.element_bounds(p.title_bar.root));
    if (!p.title_bar.menus.empty()) {
      host.controls.emplace_back("titlebar/menubar", "titlebar", "",
                                 AccessibleRole::MenuBar,
                                 p.element_bounds(p.title_bar.menubar));
      for (std::size_t i = 0; i <= p.title_bar.menu_titles.size(); ++i)
        describe(p.title_bar.menu_title(i), "titlebar/menubar", {}, false,
                 AccessibleRole::MenuItem);
    }
    for (auto *button : p.title_bar.layout_buttons)
      describe(button, "titlebar");
    for (auto *button :
         {p.title_bar.minimize, p.title_bar.maximize, p.title_bar.close})
      describe(button, "titlebar");
  }
  for (std::size_t i = 0; i < p.options.controls.size(); ++i) {
    if (!p.visible(i))
      continue;
    const auto section = p.options.controls[i].section;
    if (section == Section::Activity)
      describe_activity(p.buttons[i], p.states[i].selected,
                        p.states[i].expanded);
    else
      describe(p.buttons[i],
               section == Section::Toolbar ? "toolbar" : "activity");
  }
  for (const auto &[mount, header] : p.headers) {
    if (!header.visible)
      continue;
    const auto group = "header/" + mount;
    const auto bounds = p.element_bounds(header.root);
    host.controls.emplace_back(group, "",
                               std::string(header.command_center
                                               ? localize("Command Center")
                                               : std::string_view()),
                               AccessibleRole::Group, bounds);
    std::optional<unsigned> row, container_row;
    for (std::size_t i = 0; i < header.items.size(); ++i) {
      const auto &item = header.items[i];
      if (item.is_title()) {
        const auto box = p.button_bounds(header.buttons[i]);
        if (box.width > 0 && box.height > 0)
          host.controls
              .emplace_back("control/" + header.buttons[i]->GetId(), group,
                            item.title, AccessibleRole::Text, box)
              .level = 2;
        continue;
      }
      if (item.stack_section()) {
        describe(header.buttons[i], group, {}, item.expanded);
        continue;
      }
      if (item.editor_tab().empty() && item.view_tab().empty() &&
          item.container_tab().empty()) {
        describe(header.buttons[i], group);
        continue;
      }
      const bool container = !item.container_tab().empty();
      auto &previous = container ? container_row : row;
      const auto tablist = group + (container ? "/containers/" : "/tabs/") +
                           std::to_string(item.row);
      if (previous != item.row) {
        const auto label = container ? localize("View containers")
                           : item.editor_tab().empty()
                               ? localize("Views")
                               : localize("Editor tabs");
        host.controls.emplace_back(tablist, group, std::string(label),
                                   AccessibleRole::TabList, bounds);
        previous = item.row;
      }
      describe(header.buttons[i], tablist, item.selected || item.marked);
    }
  }
  for (const auto &[mount, collection] : p.collections)
    collection.describe_accessibility(host, p.frame.framebuffer_scale, focus);
  for (const auto &[mount, bc] : p.breadcrumbs) {
    if (!bc.visible)
      continue;
    const auto group = "breadcrumbs/" + mount;
    host.controls.emplace_back(group, "", std::string(localize("Breadcrumbs")),
                               AccessibleRole::Group,
                               p.element_bounds(bc.root));
    for (auto *button : bc.buttons)
      describe(button, group);
  }
  for (const auto &[oid, ov] : p.overlays) {
    if (!ov.visible)
      continue;
    const auto group = "overlay/" + oid;
    const auto box = p.element_bounds(ov.root);
    host.controls.emplace_back(group, "", ov.spec.title, AccessibleRole::Group,
                               box);
    if (!ov.spec.message.empty())
      host.controls
          .emplace_back(group + "/message", group, ov.spec.message,
                        AccessibleRole::Text, box)
          .live = true;
    for (auto *button : ov.buttons)
      describe(button, group);
  }
  for (const auto &[mount, bar] : p.action_bars) {
    if (!bar.visible)
      continue;
    const auto group = "actionbar/" + mount;
    host.controls.emplace_back(group, "", "", AccessibleRole::Toolbar,
                               p.element_bounds(bar.root));
    for (std::size_t i = 0; i < bar.buttons.size() && i < bar.items.size();
         ++i) {
      const auto &item = bar.items[i];
      if (item.role == ToolbarRole::Legacy &&
          (bar.floating || !p.options.compound_editor_header))
        describe(bar.buttons[i], group, item.selected);
      else
        describe(bar.buttons[i], group);
    }
  }
  p.status.describe(host, p.frame.framebuffer_scale, focus);
  const auto tooltip = p.element_bounds(p.tooltip);
  if (tooltip.width > 0 && tooltip.height > 0)
    host.controls.emplace_back(
        "tooltip", "", p.tooltip->GetAttribute<Rml::String>("aria-label", ""),
        AccessibleRole::Text, tooltip);
}

void Workbench::publish_accessibility(AccessibilityFrame host) {
  auto &p = *impl_;
  if (!p.accessibility.observed()) {
    // Old news for a screen reader that connects later.
    p.announcement.clear();
    return;
  }
  describe_accessibility(host);
  p.announced = true;
  p.accessibility.publish(std::move(host), p.frame.width, p.frame.height);
}

std::vector<AccessibilityRequest> Workbench::take_accessibility_requests() {
  auto &p = *impl_;
  if (!p.accessibility.observed())
    return {};
  std::vector<AccessibilityRequest> host;
  for (auto &request : p.accessibility.take_requests()) {
    p.dispatch_due = true;
    set_focus_origin(FocusOrigin::Keyboard);
    const std::string_view id = request.id;
    if (auto *modal = p.modal_pane();
        modal && !quick_pick_open() && !p.frame.blocked) {
      modal->accessibility_request(request);
      continue;
    }
    if (auto *button = p.status.accessible_button(id)) {
      if (!quick_pick_open() && !p.frame.blocked &&
          !button->HasAttribute("disabled")) {
        if (request.action == AccessibleAction::Focus)
          p.focus_button(button);
        if (request.action == AccessibleAction::Invoke)
          button->DispatchEvent("click", {});
      }
      continue;
    }
    if (id.substr(0, 5) == "host/") {
      host.push_back(std::move(request));
      continue;
    }
    if (quick_pick_open()) {
      if (id.substr(0, 7) == "picker/")
        p.picker_requests.push_back(std::move(request));
      continue;
    }
    if (p.frame.blocked)
      continue;
    if (id.substr(0, 11) == "collection/")
      p.collection_requests.push_back(std::move(request));
    else if (id.substr(0, 8) == "control/") {
      auto *button = p.find_button(id.substr(8));
      if (!button || p.button_bounds(button).width <= 0 ||
          button->HasAttribute("disabled"))
        continue;
      if (request.action == AccessibleAction::Focus)
        p.focus_button(button);
      else if (request.action == AccessibleAction::Invoke ||
               request.action == AccessibleAction::Select ||
               (request.action == AccessibleAction::Toggle &&
                button->HasAttribute("aria-pressed")))
        button->DispatchEvent("click", {});
      else if ((request.action == AccessibleAction::Expand ||
                request.action == AccessibleAction::Collapse) &&
               button->HasAttribute("aria-expanded") &&
               button->GetAttribute<bool>("aria-expanded", false) !=
                   (request.action == AccessibleAction::Expand))
        button->DispatchEvent("click", {});
    } else {
      for (auto *pane : p.mounted_panes)
        if (pane->accessibility_request(request))
          break;
    }
  }
  return host;
}

} // namespace rmlui_visual
