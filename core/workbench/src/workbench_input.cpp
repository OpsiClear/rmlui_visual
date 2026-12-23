#include "workbench_impl.hpp"

#include "mounted_pane.hpp"
#include "quick_pick_view.hpp"

#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

namespace rmlui_visual {
namespace {

std::string control_help(const Options &options, Rml::Element &button,
                         const std::string &caption) {
  auto help = button.GetAttribute<Rml::String>("data-help", "");
  if (options.tool_help.empty() || (!help.empty() && help != caption))
    return help;
  const auto *tool = button.GetAttribute("data-tool");
  const auto &id = tool ? tool->GetReference<Rml::String>() : button.GetId();
  const auto at = options.tool_help.find(id);
  if (at == options.tool_help.end())
    return help;
  const auto &hint = at->second;
  help = caption;
  if (!hint.shortcut.empty())
    help += " (" + hint.shortcut + ")";
  const auto description = localize(hint.description);
  if (!description.empty() && description != caption)
    help.append("\n").append(description);
  return help;
}

} // namespace

bool Workbench::Impl::visible(std::size_t index) const {
  return buttons[index] && states[index].visible &&
         buttons[index]->IsVisible(true) &&
         (options.controls[index].section != Section::Toolbar ||
          toolbar_visible);
}

std::optional<std::size_t>
Workbench::Impl::find_control(std::string_view id) const {
  const auto &controls = options.controls;
  const auto found =
      std::find_if(controls.begin(), controls.end(),
                   [&](const auto &control) { return control.id == id; });
  if (found == controls.end())
    return {};
  return static_cast<std::size_t>(found - controls.begin());
}

Rml::Element *Workbench::Impl::find_button(std::string_view id) const {
  if (const auto index = find_control(id))
    return visible(*index) ? buttons[*index] : nullptr;
  if (auto *item = status.element(id, true))
    return item;
  if (id == toolbar_overflow_id && toolbar_more &&
      toolbar_more->IsVisible(true))
    return toolbar_more;
  if (rail_visible)
    for (auto *button : activity_buttons)
      if (button && button->GetId() == id && button->IsVisible(true))
        return button;
  if (title_bar.visible) {
    for (auto *button :
         {title_bar.minimize, title_bar.maximize, title_bar.close})
      if (button->GetId() == id)
        return button->IsVisible(true) ? button : nullptr;
    for (auto *button : title_bar.layout_buttons)
      if (button->GetId() == id)
        return button;
    for (std::size_t i = 0; i <= title_bar.menu_titles.size(); ++i) {
      auto *title = title_bar.menu_title(i);
      if (title && title->GetId() == id)
        return title->IsVisible(true) ? title : nullptr;
    }
  }
  const auto mounted = [id](const auto &mounts) -> Rml::Element * {
    for (const auto &[key, region] : mounts) {
      if (!region.visible)
        continue;
      for (auto *button : region.buttons)
        if (button && button->GetId() == id)
          return button;
    }
    return nullptr;
  };
  if (auto *button = mounted(headers))
    return button;
  if (auto *button = mounted(breadcrumbs))
    return button;
  if (auto *button = mounted(overlays))
    return button;
  return mounted(action_bars);
}

Rect Workbench::Impl::button_bounds(Rml::Element *button) const {
  if (!button || !button->IsVisible(true))
    return {};
  const auto rect = element_bounds(button);
  if (belongs_to(button, toolbar_element))
    return intersect(rect, element_bounds(toolbar_element));
  if (activity_element && belongs_to(button, activity_element))
    return intersect(rect, element_bounds(activity_element));
  for (const auto &[mount, header] : headers)
    if (header.visible && belongs_to(button, header.root))
      return intersect(rect, element_bounds(header.root));
  for (const auto &[mount, bar] : action_bars)
    if (bar.visible && belongs_to(button, bar.root))
      return intersect(rect, element_bounds(bar.root));
  if (options.compound_editor_header)
    for (const auto &[mount, bc] : breadcrumbs)
      if (bc.visible && belongs_to(button, bc.root))
        return intersect(rect, element_bounds(bc.root));
  return rect;
}

bool Workbench::contains(float x, float y) const {
  const auto &p = *impl_;
  if (p.modal_pane())
    return true;
  const auto hit = [=](const Rect &box) { return point_in(box, x, y); };
  for (std::size_t i = 0; i < p.buttons.size(); ++i) {
    if (p.visible(i) && hit(p.button_bounds(p.buttons[i])))
      return true;
  }
  if (p.activity_supplied && hit(p.element_bounds(p.activity_element)))
    return true;
  if (p.toolbar_visible && !p.options.toolbar_context_command.empty() &&
      hit(p.element_bounds(p.toolbar_element)))
    return true;
  if (hit(p.button_bounds(p.toolbar_title)) ||
      hit(p.button_bounds(p.toolbar_more)))
    return true;
  if (p.title_bar.visible && hit(p.element_bounds(p.title_bar.root)))
    return true;
  if (hit(p.status.bounds(p.frame.framebuffer_scale)))
    return true;
  for (const auto &[mount, header] : p.headers)
    if (header.visible && hit(p.element_bounds(header.root)))
      return true;
  for (const auto &[mount, bc] : p.breadcrumbs)
    if (bc.visible && hit(p.element_bounds(bc.root)))
      return true;
  for (const auto &[oid, ov] : p.overlays)
    if (ov.visible && hit(p.element_bounds(ov.root)))
      return true;
  for (const auto &[mount, bar] : p.action_bars)
    if (bar.visible && hit(p.element_bounds(bar.root)))
      return true;
  for (const auto &[mount, list] : p.sash_controller.mounts())
    for (const auto &sash : list)
      if (sash.enabled && hit(sash.hit_rect))
        return true;
  return std::any_of(
      p.collections.begin(), p.collections.end(), [&](const auto &entry) {
        return hit(entry.second.bounds(p.frame.framebuffer_scale));
      });
}

// A list draws its focused state only while the workbench has keyboard focus,
// so an open Quick Pick, a blocking host dialog or the host's own focus shows
// it inactive, as VS Code's lists are when focus leaves them.
void Workbench::Impl::sync_list_focus() {
  const bool active =
      focused && !frame.blocked && !picker_open() && !modal_pane();
  bool changed = false;
  for (auto &[mount, collection] : collections)
    changed |= collection.sync_focus(active);
  if (changed)
    context->Update();
}

void Workbench::Impl::sync_navigation() {
  const bool above = frame.blocked || picker_open();
  const auto *modal = modal_pane();
  const bool covered = above || modal;
  if (focused || covered)
    for (auto *pane : mounted_panes) {
      if (pane != modal)
        pane->blur();
      else if (above)
        pane->cancel_press(); // Gets the input back with its focus.
    }
  if (pane_context)
    pane_context->GetDocument(0)->SetClass(
        "keyboard-navigation",
        keyboard_navigation && !above && (modal || !focused));
  const bool visible = focused && keyboard_navigation && !covered;
  document->SetClass("keyboard-navigation", visible);
  // RmlUi doesn't change :focus-visible when a press or key stays on the same
  // control.
  if (auto *target = context->GetFocusElement();
      target && (target->GetTagName() == "button" ||
                 (target->GetTagName() == "input" &&
                  target->GetAttribute<Rml::String>("type", "") == "checkbox")))
    target->SetPseudoClass("focus-visible", visible);
}

void Workbench::Impl::show_keyboard_navigation(bool keyboard) {
  keyboard_navigation = keyboard;
  sync_navigation();
}

bool Workbench::Impl::focus_button(Rml::Element *button, bool keyboard) {
  if (!button || frame.blocked || button->HasAttribute("disabled") ||
      !button->IsVisible(true) || !button->Focus(keyboard))
    return false;
  if (keyboard)
    button->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
  focused = true;
  show_keyboard_navigation(keyboard);
  return true;
}

bool Workbench::Impl::restore_button(std::string_view id, bool keyboard,
                                     bool reveal_collection) {
  if (id.empty())
    return false;
  if (focus_button(find_button(id), keyboard))
    return true;
  for (auto &[mount, collection] : collections) {
    if (!collection.focus(id, keyboard, reveal_collection))
      continue;
    focused = true;
    show_keyboard_navigation(keyboard);
    return true;
  }
  return false;
}

void Workbench::Impl::navigate_activity(CollectionNavigation direction) {
  const auto &buttons = activity_buttons;
  const auto current =
      std::find(buttons.begin(), buttons.end(), context->GetFocusElement());
  if (current == buttons.end())
    return;
  const bool horizontal = horizontal_activity_bar(activity_position);
  const bool forward = direction == (horizontal ? CollectionNavigation::Right
                                                : CollectionNavigation::Next);
  const bool backward =
      direction == (horizontal ? CollectionNavigation::Left
                               : CollectionNavigation::Previous);
  if (!forward && !backward && direction != CollectionNavigation::First &&
      direction != CollectionNavigation::Last)
    return;
  const auto count = buttons.size();
  const auto at = static_cast<std::size_t>(current - buttons.begin());
  const auto step =
      backward || direction == CollectionNavigation::Last ? count - 1 : 1;
  auto next = forward || backward                        ? (at + step) % count
              : direction == CollectionNavigation::First ? 0
                                                         : count - 1;
  for (std::size_t i = 0; i < count; ++i, next = (next + step) % count)
    if (focus_button(buttons[next]))
      break;
}

bool Workbench::keyboard_active() const {
  return impl_->focused && !impl_->frame.blocked && !modal_open();
}

bool Workbench::holds_keyboard() const {
  const auto &panes = impl_->mounted_panes;
  return keyboard_active() ||
         std::any_of(panes.begin(), panes.end(), [](const auto *pane) {
           return pane->keyboard_active();
         });
}

FocusOrigin Workbench::focus_origin() const {
  return impl_->keyboard_navigation ? FocusOrigin::Keyboard
                                    : FocusOrigin::Pointer;
}

void Workbench::set_focus_origin(FocusOrigin origin) {
  const bool keyboard = origin == FocusOrigin::Keyboard;
  if (quick_pick_open())
    impl_->quick_pick->show_keyboard_navigation(keyboard);
  if (origin != focus_origin())
    impl_->show_keyboard_navigation(keyboard);
}

bool Workbench::focus_section(Section section) {
  return focus_section(section, FocusOrigin::Keyboard);
}

bool Workbench::focus_section(Section section, FocusOrigin origin) {
  auto &p = *impl_;
  const bool keyboard = origin == FocusOrigin::Keyboard;
  for (const bool prefer_selected : {true, false}) {
    if (section == Section::Activity)
      for (std::size_t i = 0; i < p.activities.size(); ++i) {
        if ((!prefer_selected || p.activities[i].selected) &&
            p.focus_button(p.activity_buttons[i], keyboard))
          return true;
      }
    for (std::size_t i = 0; i != p.options.controls.size(); ++i) {
      if (p.options.controls[i].section == section &&
          (!prefer_selected || p.states[i].selected) &&
          p.focus_button(p.buttons[i], keyboard))
        return true;
    }
  }
  return section == Section::Toolbar &&
         p.focus_button(p.toolbar_more, keyboard);
}

bool Workbench::focus_control(std::string_view id) {
  return focus_control(id, FocusOrigin::Keyboard);
}

bool Workbench::focus_control(std::string_view id, FocusOrigin origin) {
  return impl_->restore_button(id, origin == FocusOrigin::Keyboard);
}

bool Workbench::activity_focused() const {
  const auto &p = *impl_;
  return p.focused && p.rail_visible &&
         belongs_to(p.context->GetFocusElement(), p.activity_element);
}

bool Workbench::toolbar_focused() const {
  const auto &p = *impl_;
  return p.focused &&
         belongs_to(p.context->GetFocusElement(), p.toolbar_element);
}

std::string_view Workbench::focused_control() const {
  const auto &p = *impl_;
  if (!p.focused)
    return {};
  const auto element = p.context->GetFocusElement();
  if (!element)
    return {};
  if (!element->GetId().empty() && p.find_button(element->GetId()) == element)
    return element->GetId();
  for (const auto &[mount, collection] : p.collections) {
    const auto id = collection.focused_id(element);
    if (!id.empty())
      return id;
  }
  return {};
}

void Workbench::clear_focus() {
  auto &p = *impl_;
  p.cancel_drag();
  p.menu_return.reset();
  p.status.release_pointer();
  for (auto &[mount, collection] : p.collections)
    collection.release_pointer();
  auto *element = p.context->GetFocusElement();
  if (p.focused && belongs_to(element, p.document))
    element->Blur();
  p.focused = false;
  p.sync_navigation();
}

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
    node.help = control_help(p.options, *element, node.name);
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

namespace {

Rect drop_edge(Rect box, bool horizontal, bool after, float scale) {
  const float thickness = std::max(2.f, 2.f * scale);
  if (horizontal) {
    if (after)
      box.x += box.width;
    box.width = thickness;
  } else {
    if (after)
      box.y += box.height;
    box.height = thickness;
  }
  return box;
}

} // namespace

Workbench::Impl::HeaderHit
Workbench::Impl::header_at(const Rml::Element *target) const {
  for (const auto &[mount, header] : headers) {
    if (!header.visible || !belongs_to(target, header.root))
      continue;
    for (std::size_t i = 0; i < header.items.size(); ++i) {
      if (!header.items[i].enabled || !belongs_to(target, header.buttons[i]))
        continue;
      const auto rect = button_bounds(header.buttons[i]);
      if (rect.width > 0 && rect.height > 0)
        return {&header.items[i], rect, mount, header.buttons[i], header.area};
    }
  }
  return {};
}

Workbench::Impl::HeaderHit
Workbench::Impl::header_at(float x, float y, bool include_disabled) const {
  // A heading is deliberately not a button. Hit-test its clipped box within the
  // topmost retained row.
  const auto *hover = context->GetHoverElement();
  for (const auto &[mount, header] : headers) {
    if (!header.visible || !belongs_to(hover, header.root))
      continue;
    for (std::size_t i = 0; i < header.items.size(); ++i) {
      const auto &item = header.items[i];
      if (!include_disabled && !item.enabled)
        continue;
      const auto rect = button_bounds(header.buttons[i]);
      if (point_in(rect, x, y))
        return {&item, rect, mount, header.buttons[i], header.area};
    }
    break;
  }
  return {};
}

Rml::Element *Workbench::Impl::activity_at(float x, float y) const {
  if (!rail_visible || activity_position == ActivityBarPosition::Hidden ||
      !belongs_to(context->GetHoverElement(), activity_element))
    return nullptr;
  for (auto *button : activity_buttons)
    if (point_in(button_bounds(button), x, y))
      return button;
  return nullptr;
}

std::string_view
Workbench::Impl::HeaderHit::dock_container(const ViewLayout &layout) const {
  if (!item || !item->enabled || item->editor ||
      (!item->is_title() && !part_tab(*item) && !item->stack_section()))
    return {};
  const auto view =
      item->view_tab().empty() ? item->single_view() : item->view_tab();
  const auto group = !item->drag_container.empty()
                         ? std::string_view(item->drag_container)
                     : !item->container_tab().empty() ? item->container_tab()
                                                      : layout.container(view);
  if (group.empty() ||
      (!view.empty() &&
       (!layout.visible(view) || layout.container(view) != group)) ||
      (item->stack_section() && !layout.stacked(group)))
    return {};
  const auto current = layout.container_area(group);
  if (!current || (area && current != area) || *current == ViewArea::Editor ||
      *current == ViewArea::Floating || layout.collapsed(*current) ||
      layout.preferred_view(group).empty())
    return {};
  return group;
}

std::string_view
Workbench::Impl::HeaderHit::drag_view(const ViewLayout &layout) const {
  // A lone view has no separate tab. If it cannot leave, its handle still moves
  // the enclosing group.
  const auto single = item->single_view();
  if (!single.empty())
    return layout.view_destinations(single).empty() ? std::string_view{}
                                                    : single;
  return item->drag_container.empty() ? item->view_tab() : std::string_view{};
}

bool Workbench::Impl::editor_drag_valid(const EditorDrag &editor) const {
  const auto at = headers.find(editor.mount);
  return at != headers.end() && at->second.visible &&
         std::any_of(at->second.items.begin(), at->second.items.end(),
                     [&](const auto &item) {
                       return item.enabled && item.draggable &&
                              item.editor_tab() == editor.view &&
                              item.pinned == editor.pinned;
                     });
}

bool Workbench::Impl::dock_drag_valid(const DockDrag &dock,
                                      const ViewLayout *layout) const {
  if (layout != dock.owner ||
      layout->contribution_revision() != dock.revision ||
      layout->container_area(dock.container) != dock.area)
    return false;
  auto *source = dock.source.get();
  if (belongs_to(source, activity_element)) {
    const auto box = button_bounds(source);
    return rail_visible && box.width > 0 && box.height > 0 &&
           layout->container_available(dock.container);
  }
  const auto hit = header_at(source);
  return hit.item && hit.item->draggable &&
         hit.dock_container(*layout) == dock.container;
}

bool Workbench::Impl::dock_drop_valid(const DockDrop &drop,
                                      const ViewLayout &layout) const {
  const auto [x, y] = last_pointer;
  const auto *view = std::get_if<ViewPlacement>(&drop.placement);
  const auto &target =
      view ? view->container
           : std::get<ContainerPlacement>(drop.placement).anchor_container;
  if (drop.surface == DropSurface::Activity) {
    const auto *button = activity_at(x, y);
    if (!button || button->GetId() != target)
      return false;
  } else {
    const auto hit = header_at(x, y, true);
    if (drop.surface == DropSurface::Header) {
      if (!hit.item || hit.dock_container(layout) != target ||
          (view && hit.item->view_tab() != view->anchor))
        return false;
    } else if ((hit.item && !hit.item->is_title()) || activity_at(x, y))
      return false;
  }
  return view ? layout.container_area(view->container) == drop.area &&
                    layout.can_place_view(*view)
              : layout.can_drop_container(
                    std::get<ContainerPlacement>(drop.placement));
}

std::optional<Workbench::Impl::DockDrop>
Workbench::Impl::dock_drop_at(const DockDrag &dock, const ViewLayout &layout,
                              float x, float y) const {
  const auto whole = dock.view.empty();
  const auto insert = [&](std::string_view group, std::string_view anchor,
                          Rect bounds, bool horizontal,
                          DropSurface surface) -> std::optional<DockDrop> {
    const auto area = layout.container_area(group);
    if (!area)
      return {};
    const bool after = horizontal ? x >= bounds.x + bounds.width * .5f
                                  : y >= bounds.y + bounds.height * .5f;
    if (whole) {
      ContainerPlacement placement{dock.container, *area, std::string(group),
                                   after};
      if (layout.can_drop_container(placement))
        return DockDrop{std::move(placement),
                        drop_edge(bounds, horizontal, after, frame.scale),
                        *area, surface};
    } else {
      ViewPlacement placement{dock.view, std::string(group),
                              std::string(anchor), after};
      if (layout.can_place_view(placement))
        return DockDrop{std::move(placement),
                        anchor.empty()
                            ? bounds
                            : drop_edge(bounds, horizontal, after, frame.scale),
                        *area, surface};
    }
    return {};
  };
  // A concrete tab owns its hit, including a rejection. Never turn a forbidden
  // insertion into an area append.
  if (const auto hit = header_at(x, y, true); hit.item) {
    const auto group = hit.dock_container(layout);
    if (group.empty())
      return {};
    auto target = insert(group, hit.item->view_tab(), hit.bounds,
                         !hit.item->stack_section(), DropSurface::Header);
    if (target || whole || !hit.item->is_title() || group == dock.container)
      return target;
  }
  if (auto *button = activity_at(x, y)) {
    const auto &id = button->GetId();
    if (layout.container_area(id) != ViewArea::PrimarySideBar ||
        !layout.container_available(id))
      return {};
    return insert(id, {}, button_bounds(button),
                  horizontal_activity_bar(activity_position),
                  DropSurface::Activity);
  }
  if (whole) {
    for (const auto &zone : container_drop_zones) {
      if (!point_in(zone.bounds, x, y))
        continue;
      ContainerPlacement placement{dock.container, zone.area, {}, false};
      if (layout.can_drop_container(placement))
        return DockDrop{std::move(placement), zone.bounds, zone.area};
      return {};
    }
  } else {
    for (const auto &zone : view_drop_zones) {
      if (!point_in(zone.bounds, x, y))
        continue;
      const auto area = layout.container_area(zone.container);
      if (!area || *area == ViewArea::Editor || *area == ViewArea::Floating ||
          (zone.home_area && area != zone.home_area) ||
          !layout.container_available(zone.container))
        return {};
      ViewPlacement placement{dock.view, zone.container, {}};
      if (!layout.can_place_view(placement)) {
        if (!zone.home_area || dock.container == zone.container)
          return {};
        placement.container = layout.home_in(dock.view, *zone.home_area);
        if (!layout.can_place_view(placement))
          return {};
      }
      return DockDrop{std::move(placement), zone.bounds, *area};
    }
  }
  return {};
}

void Workbench::Impl::clear_dock_preview() {
  if (auto *dock = dock_drag(); dock && dock->preview) {
    dock->preview.reset();
    indicate_drop({});
  }
}

void Workbench::Impl::invalidate_dock_surface(Rml::Element *root) {
  auto *dock = dock_drag();
  if (!dock)
    return;
  if (belongs_to(dock->source.get(), root))
    cancel_drag();
  else if (point_in(element_bounds(root), last_pointer.first,
                    last_pointer.second))
    clear_dock_preview();
}

void Workbench::Impl::cancel_drag(bool restore_focus) {
  if (!drag)
    return;
  // RmlUi can synthesize a click during release. Keep the drag guard installed
  // until it returns.
  drag->moved = true;
  context->ProcessMouseButtonUp(0, 0);
  indicate_drop({});
  if (restore_focus &&
      !restore_button(drag->previous_focus, keyboard_navigation)) {
    if (auto *element = context->GetFocusElement();
        belongs_to(element, document))
      element->Blur();
    focused = false;
    sync_navigation();
  }
  drag.reset();
}

void Workbench::Impl::indicate_drop(Rect box) {
  drop_indicator = box;
  if (!options.render_drop_indicator)
    return;
  if (box.width <= 0 || box.height <= 0) {
    if (drop_marker)
      drop_marker->SetProperty("display", "none");
    return;
  }
  if (!drop_marker) {
    auto marker = document->CreateElement("div");
    marker->SetClass("workbench-view-drop", true);
    drop_marker = document->AppendChild(std::move(marker));
  }
  drop_marker->RemoveProperty("display");
  place(drop_marker, box, frame.framebuffer_scale);
}

bool Workbench::Impl::sync_sash_classes(bool force) {
  const auto active_id = sash_controller.active_id();
  const auto hovered_id = sash_controller.hovered_id();
  if (!force && active_id == last_sash_active_id &&
      hovered_id == last_sash_hovered_id)
    return false;
  last_sash_active_id = active_id;
  last_sash_hovered_id = hovered_id;
  for (const auto &[mount, list] : sash_controller.mounts()) {
    const auto it = interactive_sashes.find(mount);
    if (it == interactive_sashes.end())
      continue;
    auto &elements = it->second.elements;
    for (std::size_t i = 0; i < list.size() && i < elements.size(); ++i) {
      elements[i]->SetClass("active", list[i].id == active_id);
      elements[i]->SetClass("hovered", list[i].id == hovered_id);
    }
  }
  return true;
}

void Workbench::Impl::sync_sash_cursor() {
  SashCursor desired = sash_controller.cursor();
  if (desired == SashCursor::Default && view_sash_hovered_or_active)
    desired = SashCursor::ResizeNS;
  if (desired == applied_sash_cursor)
    return;
  applied_sash_cursor = desired;
  system.SetMouseCursor(desired == SashCursor::ResizeEW   ? "ew-resize"
                        : desired == SashCursor::ResizeNS ? "ns-resize"
                                                          : "arrow");
}

void Workbench::Impl::act_on_window(Rml::Element *button) {
  if (button == title_bar.minimize)
    glfwIconifyWindow(window);
  else if (button == title_bar.maximize &&
           glfwGetWindowAttrib(window, GLFW_MAXIMIZED))
    glfwRestoreWindow(window);
  else if (button == title_bar.maximize)
    glfwMaximizeWindow(window);
  else if (button == title_bar.close)
    glfwSetWindowShouldClose(window, GLFW_TRUE);
}

void Workbench::Impl::ProcessEvent(Rml::Event &event) {
  if (event.GetCurrentElement() != document)
    return;
  const auto &type = event.GetType();
  if (drag && drag->moved && (type == "click" || type == "dblclick"))
    return;
  // Focus is not hover: a control that regains focus after a rebuild must not
  // show the pointer's tooltip. update_tooltip() reads keyboard focus itself.
  const auto observe_hover = [&](Rml::Element *button) {
    if (type == "mouseover")
      hover = button;
    if ((type == "mouseout" || type == "blur") && hover == button)
      hover = nullptr;
  };
  const auto observe_button = [&](Rml::Element *button,
                                  std::vector<std::string> &pending,
                                  std::string_view command) {
    if (type == "click" && !frame.blocked &&
        !button->HasAttribute("disabled") && button->IsVisible(true) &&
        pending.size() < 32)
      pending.emplace_back(command);
    observe_hover(button);
  };
  if (auto *item = status.handle(event)) {
    observe_hover(item);
    return;
  }
  for (auto &[mount, collection] : collections)
    if (collection.handle(event)) {
      hover = nullptr;
      return;
    }
  for (auto *target = event.GetTargetElement(); target && target != document;
       target = target->GetParentNode()) {
    if (target == toolbar_title &&
        (type == "mouseover" || type == "mouseout")) {
      hover = type == "mouseover" ? target : nullptr;
      return;
    }
    if (target->GetTagName() != "button")
      continue;
    if (title_bar.owns(target)) {
      if (const auto menu = title_bar.menu_at(target)) {
        if (type == "click" && !frame.blocked)
          request_menu(*menu, keyboard_navigation);
        observe_hover(target);
        return;
      }
      const auto at = std::find(title_bar.layout_buttons.begin(),
                                title_bar.layout_buttons.end(), target);
      if (at != title_bar.layout_buttons.end()) {
        const auto index =
            static_cast<std::size_t>(at - title_bar.layout_buttons.begin());
        observe_button(target, commands, title_bar.layout_ids[index]);
        return;
      }
      if (type == "click" && target->IsVisible(true))
        act_on_window(target);
      observe_hover(target);
      return;
    }
    if (target == toolbar_more ||
        std::find(buttons.begin(), buttons.end(), target) != buttons.end() ||
        std::find(activity_buttons.begin(), activity_buttons.end(), target) !=
            activity_buttons.end()) {
      observe_button(target, commands, target->GetId());
      return;
    }
    const auto index_in =
        [target](const auto &region) -> std::optional<std::size_t> {
      if (!region.visible || !belongs_to(target, region.root))
        return {};
      const auto at =
          std::find(region.buttons.begin(), region.buttons.end(), target);
      if (at == region.buttons.end())
        return {};
      return static_cast<std::size_t>(at - region.buttons.begin());
    };
    for (auto &[mount, header] : headers) {
      const auto index = index_in(header);
      if (!index)
        continue;
      const auto &item = header.items[*index];
      const bool keep = type == "dblclick" && item.preview;
      const bool toggle = event.GetParameter<int>("ctrl_key", 0) != 0;
      const bool extend = event.GetParameter<int>("shift_key", 0) != 0;
      if (!item.editor_tab().empty() &&
          (keep || (type == "click" && (toggle || extend)))) {
        if (!frame.blocked && item.enabled && target->IsVisible(true) &&
            editor_gestures.size() < 32)
          editor_gestures.push_back({mount,
                                     std::string(item.editor_tab()),
                                     {},
                                     false,
                                     mount,
                                     {},
                                     true,
                                     toggle,
                                     extend,
                                     keep});
        return;
      }
      observe_button(target, header.commands, item.id);
      return;
    }
    for (auto &[mount, bc] : breadcrumbs) {
      const auto index = index_in(bc);
      if (!index)
        continue;
      if (type == "click" && !frame.blocked &&
          !target->HasAttribute("disabled"))
        bc.activated = bc.items[*index].id;
      observe_hover(target);
      return;
    }
    for (auto &[oid, ov] : overlays) {
      const auto index = index_in(ov);
      if (!index)
        continue;
      if (type == "click" && !frame.blocked &&
          !target->HasAttribute("disabled")) {
        const auto &act = ov.button_actions[*index];
        pending_overlay_event = OverlayEvent{ov.spec.id, act, act.empty()};
      }
      observe_hover(target);
      return;
    }
    for (auto &[mount, bar] : action_bars) {
      const auto index = index_in(bar);
      if (!index)
        continue;
      observe_button(target, bar.commands, bar.items[*index].id);
      return;
    }
  }
}

Rml::Element *Workbench::Impl::hinted_row() const {
  auto *target = context->GetHoverElement();
  while (target && !target->IsClassSet("collection-row"))
    target = target->GetParentNode();
  return target && target->HasAttribute("data-help") ? target : nullptr;
}

Rml::Element *Workbench::Impl::tooltip_control() const {
  if (modal_pane())
    return nullptr;
  auto *focus =
      focused && keyboard_navigation ? context->GetFocusElement() : nullptr;
  return focus && focus->GetTagName() == "button" &&
                 !focus->IsClassSet("collection-row")
             ? focus
         : hover ? hover
                 : hinted_row();
}

void Workbench::Impl::update_tooltip(bool dismiss, bool pane_pass) {
  const bool modal = modal_pane() != nullptr;
  auto *tip = modal ? pane_tooltip : tooltip;
  auto *focus = focused && keyboard_navigation && !modal
                    ? context->GetFocusElement()
                    : nullptr;
  auto *target = focus && focus->GetTagName() == "button" &&
                         !focus->IsClassSet("collection-row") &&
                         focus->HasAttribute("aria-label")
                     ? focus
                 : hover || modal ? hover
                                  : hinted_row();
  // Mounted panes route input in their own context. Only controls that
  // supply a hint participate, never a whole pane or the text it contains.
  if (!target && pane_context && !picker_open() && !drag) {
    auto *pane_focus = (modal || !focused) && keyboard_navigation
                           ? pane_context->GetFocusElement()
                           : nullptr;
    if (pane_focus && pane_focus->HasAttribute("data-help")) {
      target = focus = pane_focus;
    } else {
      target = pane_context->GetHoverElement();
      while (target && !target->HasAttribute("data-help"))
        target = target->GetParentNode();
    }
  }
  const bool pane = target && target->GetContext() == pane_context;
  if (pane_pass && !pane && !pane_tooltip_active)
    return;
  pane_tooltip_active = pane;
  if (dismissed_tooltip.get() != target)
    dismissed_tooltip.reset();
  if (dismiss && target)
    dismissed_tooltip = target->GetObserverPtr();
  if (target != hover_tooltip_target.get()) {
    hover_tooltip_target =
        target ? target->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>{};
    hover_tooltip_since = std::chrono::steady_clock::now();
  }
  const auto anchor = button_bounds(target);
  if (dismissed_tooltip || frame.blocked || anchor.width <= 0 ||
      anchor.height <= 0 || title_bar.menu_at(target)) {
    tip->SetProperty("display", "none");
    return;
  }
  const bool activity = belongs_to(target, rail_element);
  const int delay_ms =
      activity ? options.activity_tooltip_delay_ms : options.tooltip_delay_ms;
  if (focus != target && delay_ms > 0) {
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - hover_tooltip_since)
            .count();
    if (elapsed < delay_ms) {
      tip->SetProperty("display", "none");
      return;
    }
  }
  const bool view_header = !activity && !belongs_to(target, toolbar_element);
  const auto caption = target->GetAttribute<Rml::String>("aria-label", "");
  const auto help = control_help(options, *target, caption);
  auto *label = target;
  if (help.empty() && target->IsClassSet("editor-tab"))
    for (auto *child = target->GetFirstChild(); child;
         child = child->GetNextSibling())
      if (child->IsClassSet("tab-title")) {
        label = child;
        break;
      }
  if (caption.empty() ||
      (view_header && help.empty() && !target->IsClassSet("has-icon") &&
       Rml::ElementUtilities::GetStringWidth(label, caption) <=
           label->GetBox().GetSize(Rml::BoxArea::Content).x)) {
    tip->SetProperty("display", "none");
    return;
  }
  const auto ratio = frame.framebuffer_scale;
  const auto scale = frame.scale * ratio;
  const bool rail_item =
      activity && activity_position == ActivityBarPosition::Side;
  tip->SetClass("activity-tooltip", activity);
  if (rail_item) {
    const float room = sidebar_position == SideBarPosition::Left
                           ? frame.width - anchor.x - anchor.width
                           : anchor.x;
    set_px(tip, "max-width",
           std::max(
               0.f,
               std::min(room * ratio - options.activity_tooltip_gap * scale,
                        design_metric(*document, "--size-popup-max") * scale)));
  } else
    tip->RemoveProperty("max-width");
  tip->SetProperty("display", "block");
  const auto &shown = help.empty() ? caption : help;
  const auto text =
      target->HasAttribute("data-icons") ? label_markup(shown) : escaped(shown);
  if (tip->GetInnerRML() != text) {
    tip->SetInnerRML(text);
    tip->SetAttribute("aria-label", target->HasAttribute("data-icons")
                                        ? strip_icons(shown)
                                        : shown);
  }
  tip->GetContext()->Update();
  const auto size = tip->GetBox().GetSize(Rml::BoxArea::Border);
  const float top = modal ? 0.f : top_bar_bottom * ratio,
              bottom = frame.height * ratio - size.y;
  if (bottom < top) {
    tip->SetProperty("display", "none");
    return;
  }
  const float gap = options.toolbar_tooltip_gap * scale;
  const float above = anchor.y * ratio - size.y - gap;
  const float below = (anchor.y + anchor.height) * ratio + gap;
  const auto fits = [=](float y) { return y >= top && y <= bottom; };
  const bool prefer_above =
      view_header ||
      (activity && activity_position == ActivityBarPosition::Bottom);
  const float preferred = prefer_above ? above : below;
  const float alternate = prefer_above ? below : above;
  float y = preferred;
  if (rail_item) {
    // Keep keyboard help in the header band, clear of the sidebar's editable
    // rows.
    const float center = (anchor.y + anchor.height / 2) * ratio - size.y / 2;
    const bool keyboard =
        focus == target && belongs_to(target, activity_element);
    y = std::clamp(keyboard ? rail.y * ratio : center, top, bottom);
  } else if (!fits(preferred)) {
    if (!fits(alternate)) {
      tip->SetProperty("display", "none");
      return;
    }
    y = alternate;
  }
  float x = anchor.x * ratio;
  if (rail_item)
    x += sidebar_position == SideBarPosition::Left
             ? anchor.width * ratio + options.activity_tooltip_gap * scale
             : -size.x - options.activity_tooltip_gap * scale;
  const float edge = design_metric(*tip, "--space-icon") * scale;
  const float min_x = (frame.width * ratio > size.x + 2.f * edge) ? edge : 0.f;
  const float max_x = std::max(min_x, frame.width * ratio - size.x - min_x);
  set_px(tip, "left", std::clamp(x, min_x, max_x));
  set_px(tip, "top", y);
}

void Workbench::input(const Input &input, const ViewLayout *views) {
  if (modal_open())
    return;
  auto &p = *impl_;
  const bool cancel = input.cancel_view_drag || input.escape || p.frame.blocked;
  if (p.drag && cancel) {
    p.cancel_drag(!p.frame.blocked);
    const bool inside = std::isfinite(input.x) && std::isfinite(input.y) &&
                        input.x >= 0 && input.y >= 0 &&
                        input.x < p.frame.width && input.y < p.frame.height;
    if (!inside) {
      p.last_pointer = {-10000.f, -10000.f};
      p.context->ProcessMouseMove(-10000, -10000, 0);
    }
    p.update_tooltip(true);
    p.context->Update();
    return;
  }
  if (p.drag && input.down)
    p.cancel_drag(true);
  if (!cancel && (input.down || input.middle_down || input.context_click))
    set_focus_origin(FocusOrigin::Pointer);
  const int mods = (input.ctrl ? Rml::Input::KM_CTRL : 0) |
                   (input.shift ? Rml::Input::KM_SHIFT : 0);
  // An outside pointer can arrive as a nonfinite value or a float sentinel.
  const bool inside = std::isfinite(input.x) && std::isfinite(input.y) &&
                      input.x >= 0 && input.y >= 0 && input.x < p.frame.width &&
                      input.y < p.frame.height;
  const auto ratio = p.frame.framebuffer_scale;
  const auto pointer =
      inside ? std::pair{input.x, input.y} : std::pair{-10000.f, -10000.f};
  const bool moved = pointer != std::exchange(p.last_pointer, pointer);
  const bool overlay = inside && overlay_contains(input.x, input.y);
  const bool sash_pointer_visible =
      inside && !p.drag && (p.sash_controller.active() || !overlay);
  const float sash_x =
      sash_pointer_visible ? input.x : std::numeric_limits<float>::quiet_NaN();
  const float sash_y =
      sash_pointer_visible ? input.y : std::numeric_limits<float>::quiet_NaN();
  const bool sash_consumed = p.sash_controller.handle_pointer(
      sash_x, sash_y, input.down, input.up, cancel, p.frame.blocked);
  const bool sash_changed = p.sync_sash_classes();
  p.sync_sash_cursor();
  if (sash_consumed) {
    if (moved || sash_changed)
      p.context->Update();
    return;
  }
  const bool hit = inside && contains(input.x, input.y);
  p.context->ProcessMouseMove(inside ? int(input.x * ratio) : -10000,
                              inside ? int(input.y * ratio) : -10000, mods);
  if (input.down && !cancel) {
    if (hit) {
      const auto header = p.header_at(input.x, input.y);
      if (!overlay && header.item && header.item->draggable &&
          !header.item->editor_tab().empty()) {
        p.drag = Impl::Drag{
            Impl::EditorDrag{std::string(header.item->editor_tab()),
                             std::string(header.mount), header.item->pinned},
            input.x, input.y, std::string(focused_control())};
      } else if (views && !overlay) {
        const auto start = [&](Rml::Element *source, std::string_view group,
                               std::string_view view) {
          const auto area = *views->container_area(group);
          ContainerPlacement container{std::string(group), area, {}};
          if (view.empty() ? !views->can_place_container(container)
                           : views->host_managed(view))
            return;
          p.drag = Impl::Drag{Impl::DockDrag{views,
                                             views->contribution_revision(),
                                             source->GetObserverPtr(),
                                             area,
                                             std::move(container.container),
                                             std::string(view),
                                             {}},
                              input.x, input.y, std::string(focused_control())};
        };
        if (header.item && header.item->draggable) {
          if (const auto group = header.dock_container(*views); !group.empty())
            start(header.element, group, header.drag_view(*views));
        } else if (auto *button = p.activity_at(input.x, input.y)) {
          const auto &id = button->GetId();
          if (views->container_area(id) == ViewArea::PrimarySideBar &&
              views->container_available(id))
            start(button, id, {});
        }
      }
      p.focused = true;
      p.context->ProcessMouseButtonDown(0, mods);
    } else
      clear_focus();
  }
  std::optional<EditorTabGesture> tab_drop;
  Rect marker;
  if (p.drag) {
    auto &drag = *p.drag;
    const bool detach = !inside && input.up && input.outside_editor_drop &&
                        std::isfinite(input.x) && std::isfinite(input.y);
    if (!drag.moved && (inside || detach)) {
      const float dx = input.x - drag.x, dy = input.y - drag.y;
      const float threshold = float(design::sash_hit) * p.frame.scale;
      drag.moved = dx * dx + dy * dy >= threshold * threshold;
    }
    if (auto *dock = p.dock_drag()) {
      if (!p.dock_drag_valid(*dock, views)) {
        p.cancel_drag(true);
      } else if (drag.moved) {
        if (!inside || overlay)
          p.clear_dock_preview();
        else if (moved)
          dock->preview = p.dock_drop_at(*dock, *views, input.x, input.y);
        // A stationary release must commit the indicated anchor or nothing,
        // never a replacement underneath.
        else if (dock->preview && !p.dock_drop_valid(*dock->preview, *views))
          p.clear_dock_preview();
        if (dock->preview)
          marker = dock->preview->marker;
        if (input.up && !dock->preview)
          p.cancel_drag(true);
      }
    } else {
      const auto &editor = std::get<Impl::EditorDrag>(drag.source);
      if (!p.editor_drag_valid(editor))
        p.cancel_drag(true);
      else if (inside && !overlay && drag.moved) {
        const auto hit_tab = p.header_at(input.x, input.y);
        const auto anchor =
            hit_tab.item ? hit_tab.item->editor_tab() : std::string_view{};
        if (!anchor.empty()) {
          const bool same_mount = hit_tab.mount == editor.mount;
          if (!same_mount || (anchor != editor.view &&
                              hit_tab.item->pinned == editor.pinned)) {
            const bool after =
                input.x >= hit_tab.bounds.x + hit_tab.bounds.width / 2;
            marker = drop_edge(hit_tab.bounds, true, after, p.frame.scale);
            tab_drop = EditorTabGesture{editor.mount,
                                        editor.view,
                                        std::string(anchor),
                                        after,
                                        std::string(hit_tab.mount),
                                        std::nullopt};
          }
        } else {
          bool dropped_on_header = false;
          for (const auto &[mount, hdr] : p.headers) {
            if (!hdr.visible || mount == editor.mount)
              continue;
            const bool is_editor_hdr =
                std::any_of(hdr.items.begin(), hdr.items.end(),
                            [](const auto &item) { return item.editor; });
            if (!is_editor_hdr)
              continue;
            const auto hbox = p.element_bounds(hdr.root);
            if (point_in(hbox, input.x, input.y)) {
              marker = hbox;
              marker.x += marker.width - std::max(2.f, 2 * p.frame.scale);
              marker.width = std::max(2.f, 2 * p.frame.scale);
              tab_drop = EditorTabGesture{editor.mount, editor.view, {}, false,
                                          mount,        std::nullopt};
              dropped_on_header = true;
              break;
            }
          }
          if (!dropped_on_header) {
            for (const auto &zone : p.editor_drop_zones) {
              if (!point_in(zone.bounds, input.x, input.y))
                continue;
              const bool own_group = zone.mount == editor.mount;
              if (own_group && !zone.allow_self_split)
                continue;
              const auto target = workbench_editor_drop_target(
                  zone.bounds, input.x, input.y, zone.allow_split);
              if (target.center && own_group)
                continue;
              marker = target.preview;
              tab_drop = EditorTabGesture{
                  editor.mount,
                  editor.view,
                  {},
                  false,
                  zone.mount,
                  target.center ? std::nullopt : std::optional{target.direction}};
              break;
            }
          }
        }
      } else if (detach && drag.moved) {
        tab_drop = EditorTabGesture{editor.mount,
                                    editor.view,
                                    {},
                                    false,
                                    {},
                                    {},
                                    false,
                                    input.ctrl,
                                    input.shift,
                                    false,
                                    std::pair{input.x, input.y}};
      }
    }
    if (!p.drag) {
      p.update_tooltip(true);
      p.context->Update();
      return;
    }
    p.indicate_drop(input.up ? Rect{} : marker);
  }
  if (input.up) {
    p.context->ProcessMouseButtonUp(0, mods);
    p.status.release_pointer();
    for (auto &[mount, collection] : p.collections)
      collection.release_pointer();
    if (auto *dock = p.dock_drag(); dock && dock->preview) {
      auto &placement = dock->preview->placement;
      if (auto *view = std::get_if<ViewPlacement>(&placement))
        p.pending_placement = std::move(*view);
      else
        p.pending_container_placement =
            std::move(std::get<ContainerPlacement>(placement));
    }
    if (tab_drop && p.editor_gestures.size() < 32)
      p.editor_gestures.push_back(std::move(*tab_drop));
    p.drag.reset();
  }
  if (input.middle_down) {
    p.middle_tab_press.reset();
    if (!p.frame.blocked && hit) {
      const auto header = p.header_at(input.x, input.y);
      if (header.item && !header.item->editor_tab().empty())
        p.middle_tab_press = std::pair{std::string(header.mount),
                                       std::string(header.item->editor_tab())};
    }
  }
  if (input.middle_up) {
    const auto pressed = std::exchange(p.middle_tab_press, std::nullopt);
    if (!p.frame.blocked && hit && pressed) {
      const auto header = p.header_at(input.x, input.y);
      if (header.item && header.mount == pressed->first &&
          header.item->editor_tab() == pressed->second) {
        if (const auto hdr = p.headers.find(pressed->first);
            hdr != p.headers.end() && hdr->second.commands.size() < 32)
          hdr->second.commands.push_back(
              view_header_id(ViewHeaderAction::EditorClose, pressed->second));
      }
    }
  }
  if (hit && !p.frame.blocked && input.wheel != 0)
    p.context->ProcessMouseWheel(-input.wheel, mods);
  if (keyboard_active() &&
      (input.tab || input.enter || input.space || input.context_key ||
       input.escape ||
       input.collection_navigation != CollectionNavigation::None))
    set_focus_origin(FocusOrigin::Keyboard);
  if (!p.drag && !p.frame.blocked &&
      ((input.context_click && hit) ||
       (input.context_key && keyboard_active()))) {
    auto *target = input.context_key ? p.context->GetFocusElement()
                                     : p.context->GetHoverElement();
    const auto header = p.header_at(target);
    const auto tab =
        header.item ? header.item->editor_tab() : std::string_view{};
    const bool status = p.status.owns(target);
    const bool toolbar = belongs_to(target, p.toolbar_element) ||
                         belongs_to(target, p.title_bar.layout) ||
                         header.mount == command_center_mount;
    const auto &command = status ? p.options.status_context_command
                                 : p.options.toolbar_context_command;
    if ((status || toolbar) && !command.empty()) {
      if (input.context_click) {
        while (target && target->GetTagName() != "button")
          target = target->GetParentNode();
        if (!p.focus_button(target, false))
          p.focus_button(status ? p.status.first_action() : p.toolbar_more,
                         false);
      }
      if (p.commands.size() < 32)
        p.commands.push_back(command);
    } else if (!tab.empty() && p.editor_gestures.size() < 32)
      p.editor_gestures.push_back(
          {std::string(header.mount), std::string(tab), {}});
    else
      for (auto &[mount, collection] : p.collections)
        if (collection.show_actions(target))
          break;
  }
  if (!p.drag && keyboard_active() && !p.menu_bar_key(input)) {
    if (status_bar_focused() &&
        input.collection_navigation != CollectionNavigation::None)
      p.focus_button(p.status.adjacent_action(p.context->GetFocusElement(),
                                              input.collection_navigation));
    else if (activity_focused() &&
             input.collection_navigation != CollectionNavigation::None)
      p.navigate_activity(input.collection_navigation);
    else if (input.collection_navigation != CollectionNavigation::None) {
      auto *focus = p.context->GetFocusElement();
      auto navigate_list = [&](const std::vector<Rml::Element *> &list) {
        const auto it = std::find(list.begin(), list.end(), focus);
        if (it == list.end() || list.empty())
          return false;
        const auto dir = input.collection_navigation;
        const bool forward = dir == CollectionNavigation::Right ||
                             dir == CollectionNavigation::Next;
        const bool backward = dir == CollectionNavigation::Left ||
                              dir == CollectionNavigation::Previous;
        if (!forward && !backward && dir != CollectionNavigation::First &&
            dir != CollectionNavigation::Last)
          return false;
        const auto count = list.size();
        const auto at = static_cast<std::size_t>(it - list.begin());
        const auto step =
            backward || dir == CollectionNavigation::Last ? count - 1 : 1;
        auto idx = forward || backward                  ? (at + step) % count
                   : dir == CollectionNavigation::First ? 0
                                                        : count - 1;
        for (std::size_t i = 0; i < count; ++i, idx = (idx + step) % count)
          if (p.focus_button(list[idx]))
            return true;
        return true;
      };
      bool navigated = false;
      if (p.toolbar_visible && belongs_to(focus, p.toolbar_element)) {
        std::vector<Rml::Element *> bar;
        for (auto *b : p.buttons)
          if (b && belongs_to(b, p.toolbar_element))
            bar.push_back(b);
        if (p.toolbar_more)
          bar.push_back(p.toolbar_more);
        navigated = navigate_list(bar);
      }
      if (!navigated) {
        for (const auto &[mount, bc] : p.breadcrumbs) {
          if (bc.visible && belongs_to(focus, bc.root)) {
            navigated = navigate_list(bc.buttons);
            break;
          }
        }
      }
      if (!navigated) {
        for (const auto &[mount, header] : p.headers) {
          if (header.visible && !header.editor_strip &&
              belongs_to(focus, header.root)) {
            std::vector<Rml::Element *> btns;
            for (std::size_t i = 0;
                 i < header.items.size() && i < header.buttons.size(); ++i)
              if (!header.items[i].is_title() && header.buttons[i])
                btns.push_back(header.buttons[i]);
            navigated = navigate_list(btns);
            break;
          }
        }
      }
      if (!navigated) {
        for (const auto &[mount, bar] : p.action_bars) {
          if (bar.visible && belongs_to(focus, bar.root)) {
            navigated = navigate_list(bar.buttons);
            break;
          }
        }
      }
      const auto count = p.editor_gestures.size();
      if (!navigated && (!input.ctrl || input.shift) &&
          editor_tab_key(input.collection_navigation, false)) {
        if (p.editor_gestures.size() != count) {
          p.editor_gestures.back().toggle = input.ctrl;
          p.editor_gestures.back().extend = input.shift;
        }
      } else if (!navigated) {
        for (auto &[mount, collection] : p.collections)
          if (collection.navigate(input.collection_navigation, focus))
            break;
      }
    }
    auto key = [&](bool pressed, Rml::Input::KeyIdentifier code) {
      if (pressed) {
        p.context->ProcessKeyDown(code, mods);
        p.context->ProcessKeyUp(code, mods);
      }
    };
    key(input.tab, Rml::Input::KI_TAB);
    key(input.enter, Rml::Input::KI_RETURN);
    if (input.space && input.ctrl && editor_header_focused()) {
      const auto hit = p.header_at(p.context->GetFocusElement());
      if (hit.item && !hit.item->editor_tab().empty() &&
          p.editor_gestures.size() < 32)
        p.editor_gestures.push_back({std::string(hit.mount),
                                     std::string(hit.item->editor_tab()),
                                     {},
                                     false,
                                     std::string(hit.mount),
                                     {},
                                     true,
                                     true,
                                     input.shift});
    } else
      key(input.space, Rml::Input::KI_SPACE);
  }
  // Focus that left the bar some other way, such as Tab, ends its return.
  if (p.menu_return && !p.focused_menu() && !p.active_menu())
    p.menu_return.reset();
  p.update_tooltip(input.escape || (p.drag && p.drag->moved));
  p.context->Update();
  p.sync_collection_rows();
}

bool Workbench::editor_tab_key(CollectionNavigation direction, bool move) {
  if (!keyboard_active() || direction == CollectionNavigation::None)
    return false;
  auto &p = *impl_;
  const auto hit = p.header_at(p.context->GetFocusElement());
  if (!hit.item || hit.item->editor_tab().empty() ||
      (move && !hit.item->draggable))
    return false;
  set_focus_origin(FocusOrigin::Keyboard);
  const bool previous = direction == CollectionNavigation::Previous;
  if (move && (previous || direction == CollectionNavigation::Next)) {
    const auto &zones = p.editor_drop_zones;
    const auto from =
        std::find_if(zones.begin(), zones.end(),
                     [&](const auto &zone) { return zone.mount == hit.mount; });
    if (from == zones.end() || zones.size() < 2)
      return false;
    const auto to =
        previous
            ? (from == zones.begin() ? std::prev(zones.end()) : std::prev(from))
            : (std::next(from) == zones.end() ? zones.begin()
                                              : std::next(from));
    if (p.editor_gestures.size() < 32)
      p.editor_gestures.push_back({std::string(hit.mount),
                                   std::string(hit.item->editor_tab()),
                                   {},
                                   false,
                                   to->mount});
    return true;
  }
  const bool first = !move && direction == CollectionNavigation::First;
  const bool last = !move && direction == CollectionNavigation::Last;
  const bool right = direction == CollectionNavigation::Right;
  if (!right && direction != CollectionNavigation::Left && !first && !last)
    return false;
  auto &header = p.headers.find(hit.mount)->second;
  const auto count = header.items.size();
  const auto from = static_cast<std::size_t>(hit.item - header.items.data());
  if (first || last) {
    for (std::size_t step = 0; step < count; ++step) {
      const std::size_t idx = first ? step : count - 1 - step;
      const auto &candidate = header.items[idx];
      if (candidate.editor_tab().empty() || !candidate.enabled)
        continue;
      if (idx != from && p.editor_gestures.size() < 32)
        p.editor_gestures.push_back({std::string(hit.mount),
                                     std::string(candidate.editor_tab()),
                                     {},
                                     false,
                                     std::string(hit.mount),
                                     {},
                                     true});
      break;
    }
    return true;
  }
  auto i = from;
  while (true) {
    if (move && (right ? i + 1 == count : i == 0))
      break;
    i = right ? (i + 1) % count : (i + count - 1) % count;
    if (i == from)
      break;
    const auto &candidate = header.items[i];
    if (candidate.editor_tab().empty() || !candidate.enabled)
      continue;
    if (move) {
      if (candidate.pinned == hit.item->pinned && p.editor_gestures.size() < 32)
        p.editor_gestures.push_back(
            {std::string(hit.mount), std::string(hit.item->editor_tab()),
             std::string(candidate.editor_tab()), right});
    } else if (p.editor_gestures.size() < 32) {
      p.editor_gestures.push_back({std::string(hit.mount),
                                   std::string(candidate.editor_tab()),
                                   {},
                                   false,
                                   std::string(hit.mount),
                                   {},
                                   true});
    }
    break;
  }
  return true;
}

std::vector<std::string> Workbench::take_commands() {
  std::vector<std::string> pending;
  pending.swap(impl_->commands);
  return pending;
}

} // namespace rmlui_visual
