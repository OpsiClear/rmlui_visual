#include "node_graph_overlay.hpp"

#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmlui_visual {
namespace {

bool inside(const Rml::Element *target, const Rml::Element *parent) {
  for (; target; target = target->GetParentNode())
    if (target == parent)
      return true;
  return false;
}

void remove(Rml::ObserverPtr<Rml::Element> &observer) {
  if (observer && observer->GetParentNode())
    observer->GetParentNode()->RemoveChild(observer.get());
  observer.reset();
}

Rml::Element *append(Rml::Element &parent, const char *name,
                     const std::string &text = {}) {
  auto &document = *parent.GetOwnerDocument();
  auto element = document.CreateElement("div");
  element->SetClass(name, true);
  if (!text.empty())
    element->AppendChild(document.CreateTextNode(text));
  return parent.AppendChild(std::move(element));
}

void px(Rml::Element &element, Rml::PropertyId key, float value) {
  const auto *old = element.GetLocalProperty(key);
  if (!old || old->unit != Rml::Unit::PX || old->Get<float>() != value)
    element.SetProperty(key, Rml::Property(value, Rml::Unit::PX));
}

// RmlUi positions absolute children from padding; Canvas reports content dp.
Rect local_box(Rml::Element &element, Rect box) {
  const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Content) -
                      element.GetAbsoluteOffset(Rml::BoxArea::Padding);
  const float ratio = element.GetContext()->GetDensityIndependentPixelRatio();
  return {offset.x + box.x * ratio, offset.y + box.y * ratio, box.width * ratio,
          box.height * ratio};
}

Rect viewport(Rml::Element &element) {
  const auto at = element.GetAbsoluteOffset(Rml::BoxArea::Content);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Content);
  const auto window = element.GetContext()->GetDimensions();
  auto clip = Rml::Rectanglei::FromCorners({0, 0}, window);
  Rml::Rectanglei ancestors;
  if (Rml::ElementUtilities::GetClippingRegion(&element, ancestors, nullptr,
                                               true))
    clip = clip.Intersect(ancestors);
  const float left = std::max(at.x, static_cast<float>(clip.Left()));
  const float top = std::max(at.y, static_cast<float>(clip.Top()));
  const float right = std::min(at.x + size.x, static_cast<float>(clip.Right()));
  const float bottom =
      std::min(at.y + size.y, static_cast<float>(clip.Bottom()));
  const auto origin = element.GetAbsoluteOffset(Rml::BoxArea::Padding);
  return {left - origin.x, top - origin.y, right - left, bottom - top};
}

std::string description(const GraphNode &node) {
  std::string text;
  const auto add = [&](const std::string &value, const char *separator = "\n") {
    if (value.empty())
      return;
    if (!text.empty())
      text += separator;
    text += value;
  };
  add(node.header_tag);
  add(node.badge, " · ");
  add(node.callout_badge, " · ");
  if (node.subtitle != node.title)
    add(node.subtitle);
  if (node.full_description != node.subtitle &&
      node.full_description != node.title)
    add(node.full_description);
  for (const auto &row : node.rows) {
    add(row.key);
    add(row.value, row.key.empty() ? "\n" : ": ");
    add(row.badge, row.key.empty() && row.value.empty() ? "\n" : " · ");
  }
  return text;
}

// The host may have claimed a click by opening its own menu before update()
// drains the canvas queue. Do not steal its focus or cover it with a card.
bool host_popup_active(Rml::Element &element) {
  for (auto *focus = element.GetContext()->GetFocusElement(); focus;
       focus = focus->GetParentNode()) {
    if (focus == &element)
      return false;
    const auto role = focus->GetAttribute<Rml::String>("role", "");
    if (role == "menu" || role == "dialog")
      return !inside(&element, focus);
  }
  return false;
}

} // namespace

struct NodeGraphOverlay::Menu {
  ActionRegistry actions;
  ContextMenu popup;
  std::optional<Command> command;

  Menu(Rml::Element &element, const std::string &node, CanvasPoint point,
       const std::string &secondary)
      : popup(element, actions) {
    std::vector<ContextMenuItem> items;
    const auto add = [&](const char *id, const std::string &label, bool host) {
      ActionDefinition action;
      action.id = id;
      action.title = label;
      actions.add_contextual(std::move(action),
                             [this, host](const ActionContext &ctx) {
                               command = Command{ctx.item, host};
                             });
      items.push_back({id, {}});
    };
    add("zoom", message("Zoom to Node"), false);
    if (!secondary.empty())
      add("secondary", secondary, true);
    ActionContext context;
    context.item = node;
    const auto at = local_box(element, {static_cast<float>(point.x),
                                        static_cast<float>(point.y), 0, 0});
    popup.open(at.x, at.y, viewport(element), items, std::move(context));
  }
};

NodeGraphOverlay::NodeGraphOverlay(Canvas &canvas) : canvas_(canvas) {}
NodeGraphOverlay::~NodeGraphOverlay() {
  listen(false);
  reset();
}

void NodeGraphOverlay::listen(bool enabled) {
  auto *element = canvas_.element();
  auto *context = enabled && element ? element->GetContext() : nullptr;
  auto *root = context ? context->GetRootElement() : nullptr;
  if (root == input_root_.get())
    return;
  for (const char *event : {"keydown", "mousedown", "dragstart", "dragend"}) {
    if (input_root_)
      input_root_->RemoveEventListener(event, this, true);
    if (root)
      root->AddEventListener(event, this, true);
  }
  input_root_ =
      root ? root->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>{};
  drag_owner_.reset();
}

void NodeGraphOverlay::reset() {
  clear_details();
  remove(ring_);
  menu_.reset();
}

void NodeGraphOverlay::remove_card() { remove(card_); }

bool NodeGraphOverlay::card_active() const {
  if (!card_)
    return false;
  auto *context = card_->GetContext();
  return context && (inside(context->GetHoverElement(), card_.get()) ||
                     inside(context->GetFocusElement(), card_.get()));
}

void NodeGraphOverlay::clear_details() {
  remove_card();
  node_.clear();
  item_.clear();
  leave_at_.reset();
  dismissed_ = keyboard_ = false;
}

bool NodeGraphOverlay::details_visible() const {
  return card_ && card_->IsVisible(true);
}

void NodeGraphOverlay::request_details(const std::string &node,
                                       const std::string &item, bool keyboard,
                                       int delay_ms) {
  if (menu_open())
    return;
  leave_at_.reset();
  if (item == item_ && (dismissed_ || keyboard == keyboard_))
    return;
  clear_details();
  node_ = node;
  item_ = item;
  keyboard_ = keyboard;
  due_ = Clock::now() + std::chrono::milliseconds(delay_ms);
}

void NodeGraphOverlay::leave(bool outside) {
  if (keyboard_ || item_.empty())
    return;
  if (!card_ || outside) {
    clear_details();
    return;
  }
  // Allow the pointer to cross the small gap into the scrollable card.
  if (!leave_at_)
    leave_at_ = Clock::now() + std::chrono::milliseconds(160);
}

void NodeGraphOverlay::ProcessEvent(Rml::Event &event) {
  // A drag can start on another canvas and cross into this editor. The
  // receiving canvas only sees ordinary pointer moves, never the press.
  if (event.GetId() == Rml::EventId::Dragstart) {
    if (card_ && inside(event.GetTargetElement(), card_.get()))
      return;
    drag_owner_ = event.GetTargetElement()->GetObserverPtr();
    clear_details();
    return;
  }
  if (event.GetId() == Rml::EventId::Dragend) {
    drag_owner_.reset();
    return;
  }
  if (event.GetId() == Rml::EventId::Mousedown) {
    if (!item_.empty() && !inside(event.GetTargetElement(), card_.get()))
      clear_details();
    return;
  }
  if (!card_)
    return;
  const int key = event.GetParameter<int>("key_identifier", 0);
  if (key == Rml::Input::KI_APPS ||
      (key == Rml::Input::KI_F10 && event.GetParameter<int>("shift_key", 0))) {
    clear_details();
  } else if (key == Rml::Input::KI_ESCAPE) {
    event.StopPropagation();
    remove_card();
    dismissed_ = true;
  } else if ((key == Rml::Input::KI_PRIOR || key == Rml::Input::KI_NEXT) &&
             inside(event.GetTargetElement(), canvas_.element()) &&
             card_->GetScrollHeight() > card_->GetClientHeight()) {
    event.StopPropagation();
    const float page = card_->GetClientHeight();
    card_->SetScrollTop(card_->GetScrollTop() +
                        (key == Rml::Input::KI_NEXT ? page : -page));
  }
}

void NodeGraphOverlay::show(const GraphNode &node, Rect box,
                            bool menu_enabled) {
  auto &element = *canvas_.element();
  if (host_popup_active(element)) {
    clear_details();
    return;
  }
  const auto area = viewport(element);
  if (area.width <= 0 || area.height <= 0)
    return;
  const auto anchor = local_box(element, box);
  const float right = area.x + area.width, bottom = area.y + area.height;
  if (anchor.x >= right || anchor.x + anchor.width <= area.x ||
      anchor.y >= bottom || anchor.y + anchor.height <= area.y)
    return;
  auto *context = element.GetContext();
  const float ratio = context->GetDensityIndependentPixelRatio();
  const float gap = design_metric(element, "--space-2") * ratio;
  const float lines = design_metric(element, "--line-body") * ratio;
  const auto &title = !node.title.empty()             ? node.title
                      : !node.accessible_name.empty() ? node.accessible_name
                                                      : node.id;
  auto text = description(node);
  card_ = append(element, "rv-node-details")->GetObserverPtr();
  auto &card = *card_.get();
  card.SetAttribute("role", "tooltip");
  append(card, "rv-node-details-title", title);
  if (!text.empty())
    append(card, "rv-node-details-body", text);
  if (menu_enabled) {
    const std::string hint(
        localize("Right-click or Shift+F10 for Zoom to Node"));
    append(card, "rv-node-details-hint", hint);
    if (!text.empty())
      text += '\n';
    text += hint;
  }
  card.SetAttribute("aria-label", text.empty() ? title : title + "\n" + text);
  using Id = Rml::PropertyId;
  px(card, Id::Left, area.x);
  px(card, Id::Top, area.y);
  px(card, Id::MaxWidth,
     std::min(area.width, static_cast<float>(design::card_max_width) * ratio));
  px(card, Id::MaxHeight,
     std::min(area.height, std::max(area.height / 2, 5 * lines)));
  element.GetOwnerDocument()->UpdateDocument();
  const auto size = card.GetBox().GetSize(Rml::BoxArea::Border);
  const float below = anchor.y + anchor.height + gap;
  const float above = anchor.y - gap - size.y;
  float x = anchor.x, y = below;
  if (below + size.y > bottom) {
    if (above >= area.y) {
      y = above;
    } else if (anchor.x + anchor.width + gap + size.x <= right ||
               anchor.x - gap - size.x >= area.x) {
      x = anchor.x + anchor.width + gap + size.x <= right
              ? anchor.x + anchor.width + gap
              : anchor.x - gap - size.x;
      y = anchor.y;
    } else if (anchor.y - area.y > bottom - anchor.y - anchor.height) {
      y = above;
    }
  }
  const float card_x = std::clamp(x, area.x, std::max(area.x, right - size.x));
  float card_y = std::clamp(y, area.y, std::max(area.y, bottom - size.y));
  // A zoomed-in node can fill the viewport. Clamping against its bounds
  // alone would cover the pointer and intercept the user's next drag.
  if (!keyboard_) {
    const float pointer_scale =
        element.GetContext()->GetDensityIndependentPixelRatio();
    const float pointer_x = static_cast<float>(pointer_.x) * pointer_scale;
    const float pointer_y = static_cast<float>(pointer_.y) * pointer_scale;
    if (card_x <= pointer_x && pointer_x <= card_x + size.x &&
        card_y <= pointer_y && pointer_y <= card_y + size.y) {
      const float room_above = pointer_y - area.y - pointer_scale;
      const float room_below = bottom - pointer_y - pointer_scale;
      const float room = std::max(room_above, room_below);
      if (room > 0) {
        if (room < size.y)
          px(card, Id::MaxHeight, room);
        card_y = room_above > room_below
                     ? pointer_y - pointer_scale - std::min(size.y, room)
                     : pointer_y + pointer_scale;
      }
    }
  }
  px(card, Id::Left, card_x);
  px(card, Id::Top, card_y);
}

void NodeGraphOverlay::open_menu(const std::string &node, CanvasPoint point,
                                 const std::string &secondary) {
  auto *element = canvas_.element();
  if (!element || !element->GetContext() || !element->IsVisible(true) ||
      host_popup_active(*element))
    return;
  clear_details();
  menu_ = std::make_unique<Menu>(*element, node, point, secondary);
}

bool NodeGraphOverlay::menu_open() const {
  return menu_ && menu_->popup.is_open();
}

bool NodeGraphOverlay::menu_closed() const { return menu_ && !menu_open(); }

std::optional<NodeGraphOverlay::Command> NodeGraphOverlay::take_command() {
  auto closed = std::move(menu_);
  return std::move(closed->command);
}

void NodeGraphOverlay::update_focus(Rml::Element &element) {
  const auto item = canvas_.focused_item();
  if (item.empty() || element.GetContext()->GetFocusElement() != &element) {
    remove(ring_);
    return;
  }
  const auto box = canvas_.item_bounds(item);
  if (!box) {
    remove(ring_);
    return;
  }
  if (!ring_)
    ring_ = append(element, "rv-node-focus")->GetObserverPtr();
  const auto rect = local_box(element, *box);
  const float gap = static_cast<float>(design::gap) *
                    element.GetContext()->GetDensityIndependentPixelRatio();
  px(*ring_.get(), Rml::PropertyId::Left, rect.x - gap);
  px(*ring_.get(), Rml::PropertyId::Top, rect.y - gap);
  px(*ring_.get(), Rml::PropertyId::Width, rect.width + 2 * gap);
  px(*ring_.get(), Rml::PropertyId::Height, rect.height + 2 * gap);
}

void NodeGraphOverlay::update(const GraphScene &scene,
                              std::string_view readable_node,
                              bool menu_enabled) {
  auto *element = canvas_.element();
  auto *context = element ? element->GetContext() : nullptr;
  if (!context || !element->IsVisible(true)) {
    reset();
    return;
  }
  if (menu_open() && (context->GetFocusElement() == element ||
                      !inside(context->GetFocusElement(), element)))
    menu_->popup.close();
  update_focus(*element);
  if (item_.empty() || dismissed_)
    return;
  if (!keyboard_ && readable_node == node_) {
    clear_details();
    return;
  }
  if (card_active()) {
    leave_at_.reset();
    return;
  }
  if (card_ && !leave_at_)
    return;
  const auto now = Clock::now();
  const auto deadline = leave_at_.value_or(due_);
  if (now < deadline) {
    context->RequestNextUpdate(
        std::chrono::duration<double>(deadline - now).count());
    return;
  }
  if (!leave_at_) {
    if (const auto box = canvas_.item_bounds(item_))
      if (const auto *node = find_graph_node(scene, node_))
        show(*node, *box, menu_enabled);
  }
  if (leave_at_ || !card_)
    clear_details();
}

void NodeGraphOverlay::describe_accessibility(AccessibilityFrame &frame,
                                              std::string_view parent,
                                              float scale) const {
  if (frame.modal)
    return;
  if (menu_open()) {
    menu_->popup.describe_accessibility(frame, scale);
    return;
  }
  const auto start = frame.controls.size();
  canvas_.describe_accessibility(frame, parent, scale);
  if (!details_visible() || frame.controls.size() == start)
    return;
  const auto list = frame.controls[start].id;
  const auto at = card_->GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = card_->GetBox().GetSize(Rml::BoxArea::Border);
  frame.controls
      .emplace_back(
          list + "/details", list,
          card_->GetAttribute<Rml::String>("aria-label", ""),
          AccessibleRole::Text,
          Rect{at.x / scale, at.y / scale, size.x / scale, size.y / scale})
      .live = keyboard_;
}

bool NodeGraphOverlay::handle_accessibility(
    const AccessibilityRequest &request) {
  return menu_open() ? menu_->popup.accessibility_request(request)
                     : canvas_.handle_accessibility(request);
}

} // namespace rmlui_visual
