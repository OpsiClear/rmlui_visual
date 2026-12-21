#include <rmlui_visual/canvas.hpp>

#include "canvas_impl.hpp"
#include "canvas_scene.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <tuple>
#include <utility>

namespace rmlui_visual {

namespace {

CanvasPoint pointer(const Rml::Event &event) {
  return {event.GetParameter<float>("mouse_x", 0.f),
          event.GetParameter<float>("mouse_y", 0.f)};
}

bool held(const Rml::Event &event, const char *modifier) {
  return event.GetParameter<int>(modifier, 0) != 0;
}

CanvasKey canvas_key(int identifier) {
  switch (identifier) {
  case Rml::Input::KI_ESCAPE:
    return CanvasKey::Escape;
  case Rml::Input::KI_DELETE:
    return CanvasKey::Delete;
  case Rml::Input::KI_BACK:
    return CanvasKey::Backspace;
  case Rml::Input::KI_RETURN:
  case Rml::Input::KI_NUMPADENTER:
    return CanvasKey::Enter;
  case Rml::Input::KI_SPACE:
    return CanvasKey::Space;
  case Rml::Input::KI_LEFT:
    return CanvasKey::Left;
  case Rml::Input::KI_RIGHT:
    return CanvasKey::Right;
  case Rml::Input::KI_UP:
    return CanvasKey::Up;
  case Rml::Input::KI_DOWN:
    return CanvasKey::Down;
  case Rml::Input::KI_HOME:
    return CanvasKey::Home;
  case Rml::Input::KI_END:
    return CanvasKey::End;
  case Rml::Input::KI_APPS:
    return CanvasKey::Menu;
  case Rml::Input::KI_F10:
    return CanvasKey::F10;
  default:
    return CanvasKey::Other;
  }
}

bool meets(const PixelBox &a, const PixelBox &b) {
  return a.left <= b.right && b.left <= a.right && a.top <= b.bottom &&
         b.top <= a.bottom;
}

} // namespace

std::vector<const SceneLayer *> CanvasScene::drawing_order() const {
  std::vector<const SceneLayer *> order;
  for (const auto &[name, layer] : layers_)
    order.push_back(&layer);
  std::stable_sort(order.begin(), order.end(),
                   [](const SceneLayer *a, const SceneLayer *b) {
                     return a->order < b->order;
                   });
  return order;
}

const CanvasItem *CanvasScene::find(std::string_view id) const {
  for (const auto &[name, layer] : layers_) {
    const auto found = layer.positions.find(id);
    if (found != layer.positions.end())
      return &(*layer.items)[found->second];
  }
  return nullptr;
}

CanvasLayer CanvasScene::layer_items(std::string_view id) const {
  for (const auto &[name, layer] : layers_)
    if (layer.positions.count(id))
      return layer.items;
  return nullptr;
}

const ContentRect *CanvasScene::content_bounds(std::string_view id) const {
  for (const auto &[name, layer] : layers_) {
    const auto found = layer.positions.find(id);
    if (found != layer.positions.end())
      return &layer.index.bounds[found->second];
  }
  return nullptr;
}

// Each layer's query reaches as far past the point as its items draw past their
// points, plus the slop, so only the items near the point are tested; the
// topmost layer and the last item win.
const CanvasItem *CanvasScene::hit(const CanvasPlacement &placement,
                                   CanvasPoint framebuffer) const {
  if (!placement.visible(framebuffer))
    return nullptr;
  const CanvasPoint scene{framebuffer.x - placement.base_x,
                          framebuffer.y - placement.base_y};
  const auto space = tile_at(placement, scene);
  const CanvasPoint q{scene.x - space.ox, scene.y - space.oy};
  const double slop = canvas_hit_slop * placement.ratio;
  std::vector<std::size_t> found;
  const auto order = drawing_order();
  for (auto layer = order.rbegin(); layer != order.rend(); ++layer) {
    const double grow =
        (*layer)->extent_dp * placement.ratio + slop + canvas_fixed_extent_px;
    (*layer)->index.query(
        {(scene.x - grow) / placement.sx, (scene.y - grow) / placement.sy,
         (scene.x + grow) / placement.sx, (scene.y + grow) / placement.sy},
        found);
    const auto &items = *(*layer)->items;
    for (auto k = found.size(); k-- > 0;) {
      const auto &item = items[found[k]];
      if (item.hit_testable && hits_item(space, item, q, slop))
        return &item;
    }
  }
  return nullptr;
}

std::vector<std::string>
CanvasScene::hit_rect(const CanvasPlacement &placement,
                      const PixelBox &framebuffer) const {
  const auto &clip = placement.clip;
  const PixelBox rect{
      std::max(framebuffer.left, static_cast<double>(clip.Left())),
      std::max(framebuffer.top, static_cast<double>(clip.Top())),
      std::min(framebuffer.right, static_cast<double>(clip.Right())),
      std::min(framebuffer.bottom, static_cast<double>(clip.Bottom()))};
  if (!(rect.left < rect.right) || !(rect.top < rect.bottom))
    return {};
  std::vector<std::string> out;
  std::vector<std::size_t> found;
  for (const auto *layer : drawing_order()) {
    const double grow =
        layer->extent_dp * placement.ratio + canvas_fixed_extent_px;
    layer->index.query({(rect.left - placement.base_x - grow) / placement.sx,
                        (rect.top - placement.base_y - grow) / placement.sy,
                        (rect.right - placement.base_x + grow) / placement.sx,
                        (rect.bottom - placement.base_y + grow) / placement.sy},
                       found);
    for (const auto k : found) {
      const auto &item = (*layer->items)[k];
      if (item.hit_testable && meets(item_box(placement, item), rect))
        out.push_back(item.id);
    }
  }
  return out;
}

std::vector<std::pair<const CanvasItem *, PixelBox>>
CanvasScene::accessible_items(const CanvasPlacement &placement) const {
  const auto &clip = placement.clip;
  const PixelBox rect{
      static_cast<double>(clip.Left()), static_cast<double>(clip.Top()),
      static_cast<double>(clip.Right()), static_cast<double>(clip.Bottom())};
  std::vector<std::pair<const CanvasItem *, PixelBox>> out;
  if (!(rect.left < rect.right) || !(rect.top < rect.bottom))
    return out;
  std::vector<std::size_t> found;
  for (const auto *layer : drawing_order()) {
    const double grow =
        layer->extent_dp * placement.ratio + canvas_fixed_extent_px;
    layer->index.query({(rect.left - placement.base_x - grow) / placement.sx,
                        (rect.top - placement.base_y - grow) / placement.sy,
                        (rect.right - placement.base_x + grow) / placement.sx,
                        (rect.bottom - placement.base_y + grow) / placement.sy},
                       found);
    for (const auto k : found) {
      const auto &item = (*layer->items)[k];
      if (item.accessible_name.empty())
        continue;
      const auto box = item_box(placement, item);
      const PixelBox clipped{
          std::max(box.left, rect.left), std::max(box.top, rect.top),
          std::min(box.right, rect.right), std::min(box.bottom, rect.bottom)};
      if (clipped.left < clipped.right && clipped.top < clipped.bottom)
        out.emplace_back(&item, clipped);
    }
  }
  return out;
}

bool CanvasScene::selected(std::string_view id) const {
  return std::binary_search(selection_.begin(), selection_.end(), id,
                            std::less<>());
}

const NeighborOrder &CanvasScene::neighbor_order() const {
  if (neighbors_)
    return *neighbors_;
  auto &order = neighbors_.emplace();
  const auto top_left = [](const NeighborEntry &e) {
    return std::make_tuple(e.bounds.top, e.bounds.left, e.draw);
  };
  for (const auto *layer : drawing_order())
    for (std::size_t k = 0; k < layer->items->size(); ++k) {
      const auto &item = (*layer->items)[k];
      ++canvas_neighbor_visits;
      if (item.accessible_name.empty())
        continue;
      NeighborEntry entry;
      entry.bounds = layer->index.bounds[k];
      if (item.shape == CanvasShape::Marker)
        entry.marker_dp = item.size_dp / 2.0;
      entry.centre = {(entry.bounds.left + entry.bounds.right) / 2,
                      (entry.bounds.top + entry.bounds.bottom) / 2};
      entry.draw = order.entries.size();
      entry.id = &item.id;
      order.half_height = std::max(
          order.half_height, (entry.bounds.bottom - entry.bounds.top) / 2);
      order.marker_dp = std::max(order.marker_dp, entry.marker_dp);
      if (order.entries.empty() ||
          top_left(entry) < top_left(order.entries[order.first]))
        order.first = order.entries.size();
      if (order.entries.empty() ||
          top_left(order.entries[order.last]) < top_left(entry))
        order.last = order.entries.size();
      order.entries.push_back(entry);
    }
  if (order.entries.empty())
    return order;
  const auto first = *order.entries[order.first].id,
             last = *order.entries[order.last].id;
  std::sort(order.entries.begin(), order.entries.end(),
            [](const NeighborEntry &a, const NeighborEntry &b) {
              return std::make_tuple(a.centre.y, a.centre.x, a.draw) <
                     std::make_tuple(b.centre.y, b.centre.x, b.draw);
            });
  for (std::size_t k = 0; k < order.entries.size(); ++k) {
    order.positions.emplace(*order.entries[k].id, k);
    if (*order.entries[k].id == first)
      order.first = k;
    if (*order.entries[k].id == last)
      order.last = k;
  }
  return order;
}

// The accessible items sorted by centre y make a step cost its row or the
// adjacent row: a row's members have their centres within the largest half
// height of its extent.
std::optional<std::string> CanvasScene::neighbor(std::string_view from,
                                                 CanvasKey direction,
                                                 const CanvasView &view) const {
  const auto &order = neighbor_order();
  const auto found = order.positions.find(from);
  if (found == order.positions.end())
    return {};
  const auto &entries = order.entries;
  const auto index = found->second;
  const auto &origin = entries[index];
  const auto id = [&](std::size_t k) -> std::optional<std::string> {
    if (k == index)
      return {};
    return *entries[k].id;
  };
  const auto by_y = [](const NeighborEntry &e, double y) {
    return e.centre.y < y;
  };
  const auto y_by = [](double y, const NeighborEntry &e) {
    return y < e.centre.y;
  };
  switch (direction) {
  case CanvasKey::Home:
    return id(order.first);
  case CanvasKey::End:
    return id(order.last);
  case CanvasKey::Left:
  case CanvasKey::Right: {
    // A Marker's extent grows by half its size at the view's scale.
    const auto extent = [&](const NeighborEntry &e) {
      const double half = e.marker_dp / view.scale_y;
      return std::pair<double, double>{e.bounds.top - half,
                                       e.bounds.bottom + half};
    };
    const auto [top, bottom] = extent(origin);
    const double reach = order.half_height + order.marker_dp / view.scale_y;
    const auto low =
        std::lower_bound(entries.begin(), entries.end(), top - reach, by_y);
    const auto high =
        std::upper_bound(low, entries.end(), bottom + reach, y_by);
    // Within the row, by centre x, then top, then drawing order.
    const auto along = [](const NeighborEntry &e) {
      return std::make_tuple(e.centre.x, e.bounds.top, e.draw);
    };
    const NeighborEntry *chosen = nullptr;
    for (auto e = low; e != high; ++e) {
      ++canvas_neighbor_visits;
      const auto [e_top, e_bottom] = extent(*e);
      if (&*e == &origin || e_top > bottom || top > e_bottom)
        continue;
      const bool right = direction == CanvasKey::Right;
      if (right ? !(along(origin) < along(*e)) : !(along(*e) < along(origin)))
        continue;
      if (!chosen ||
          (right ? along(*e) < along(*chosen) : along(*chosen) < along(*e)))
        chosen = &*e;
    }
    if (!chosen)
      return {};
    return *chosen->id;
  }
  case CanvasKey::Up:
  case CanvasKey::Down: {
    // The nearest centre above or below is the adjacent group of equal centre
    // y; the nearest in x wins there.
    auto begin = entries.begin(), end = entries.end();
    if (direction == CanvasKey::Up) {
      end = std::lower_bound(entries.begin(), entries.end(), origin.centre.y,
                             by_y);
      if (end == entries.begin())
        return {};
      begin = std::lower_bound(entries.begin(), end, std::prev(end)->centre.y,
                               by_y);
    } else {
      begin = std::upper_bound(entries.begin(), entries.end(), origin.centre.y,
                               y_by);
      if (begin == entries.end())
        return {};
      end = std::upper_bound(begin, entries.end(), begin->centre.y, y_by);
    }
    const NeighborEntry *chosen = nullptr;
    const auto key = [&](const NeighborEntry &e) {
      return std::pair(std::abs(e.centre.x - origin.centre.x), e.draw);
    };
    for (auto e = begin; e != end; ++e) {
      ++canvas_neighbor_visits;
      if (!chosen || key(*e) < key(*chosen))
        chosen = &*e;
    }
    return *chosen->id;
  }
  default:
    return {};
  }
}

std::optional<CanvasPlacement> CanvasImpl::placement() const {
  if (!element || !element->IsVisible(true))
    return {};
  return canvas_placement(*element, view);
}

CanvasPoint CanvasImpl::view_point(CanvasPoint framebuffer) const {
  const auto *context = element->GetContext();
  const double ratio = context ? context->GetDensityIndependentPixelRatio() : 1;
  const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Content);
  return {(framebuffer.x - offset.x) / ratio,
          (framebuffer.y - offset.y) / ratio};
}

double CanvasImpl::slop_px() const {
  const auto *context = element->GetContext();
  return canvas_drag_slop *
         (context ? context->GetDensityIndependentPixelRatio() : 1);
}

CanvasEvent CanvasImpl::pointer_event(CanvasEventType type, CanvasPoint point,
                                      const Rml::Event &event) const {
  CanvasEvent out;
  out.type = type;
  out.view = point;
  out.content = view.to_content(point);
  out.shift = held(event, "shift_key");
  out.ctrl = held(event, "ctrl_key");
  out.alt = held(event, "alt_key");
  return out;
}

// RmlUi sends mousedown to the topmost element under the pointer, so a press on
// a widget or on another element over the canvas has another target and never
// gets here.
void CanvasImpl::begin_press(Rml::Event &event) {
  const int button = event.GetParameter<int>("button", 0);
  if (press.active && press.button == 0 && button != 0)
    return;
  const auto at = placement();
  const auto framebuffer = pointer(event);
  if (!at || !at->visible(framebuffer))
    return;
  // A press still in progress lost its release, which went to another element.
  cancel_press();
  const auto *item = scene.hit(*at, framebuffer);
  press.active = true;
  press.button = button;
  press.item = item ? item->id : std::string();
  press.start = press.last = last_pointer = at->view(framebuffer);
  press.start_px = framebuffer;
  auto down = pointer_event(CanvasEventType::Down, press.start, event);
  down.item = press.item;
  down.button = button;
  events.push_back(std::move(down));
}

// RmlUi sends drag events to the element the primary press started on, wherever
// the pointer is, until the release.
void CanvasImpl::move(Rml::Event &event) {
  if (!element->IsVisible(true))
    return cancel_press();
  const auto framebuffer = pointer(event);
  press.last = last_pointer = view_point(framebuffer);
  if (!press.dragging) {
    if (!(std::hypot(framebuffer.x - press.start_px.x,
                     framebuffer.y - press.start_px.y) > slop_px()))
      return;
    press.dragging = true;
  }
  // Non-primary movement disqualifies a click but is not a captured drag.
  if (press.button != 0)
    return;
  auto drag = pointer_event(CanvasEventType::Drag, press.last, event);
  drag.item = press.item;
  drag.start = press.start;
  events.push_back(std::move(drag));
}

void CanvasImpl::release(Rml::Event &event) {
  if (!element->IsVisible(true))
    return cancel_press();
  const auto framebuffer = pointer(event);
  auto up = pointer_event(CanvasEventType::Up, view_point(framebuffer), event);
  up.item = std::move(press.item);
  up.button = press.button;
  up.start = press.start;
  const bool click =
      !press.dragging &&
      !(std::hypot(framebuffer.x - press.start_px.x,
                   framebuffer.y - press.start_px.y) > slop_px());
  const int clicks = press.button == 0 && press.double_click ? 2 : 1;
  press = {};
  last_click.reset();
  events.push_back(up);
  if (click) {
    if (up.button == 0 && clicks == 1)
      last_click = up.item;
    up.type = CanvasEventType::Click;
    up.clicks = clicks;
    events.push_back(std::move(up));
  }
  leave_after_press();
}

void CanvasImpl::cancel_press() {
  if (!press.active)
    return;
  CanvasEvent up;
  up.type = CanvasEventType::Up;
  up.view = press.last;
  up.content = view.to_content(press.last);
  up.start = press.start;
  up.item = std::move(press.item);
  up.button = press.button;
  up.cancelled = true;
  press = {};
  last_click.reset();
  if (!element)
    return;
  events.push_back(std::move(up));
  leave_after_press();
}

// RmlUi sends dblclick to the element under the pointer during the second
// press, after its mousedown.
void CanvasImpl::double_click(Rml::Event &) {
  if (press.active && press.button == 0 && last_click &&
      *last_click == press.item)
    press.double_click = true;
}

void CanvasImpl::queue_move(CanvasEvent move) {
  if (!events.empty() && events.back().type == CanvasEventType::Move &&
      !events.back().left)
    events.back() = std::move(move);
  else
    events.push_back(std::move(move));
}

// RmlUi's Drag only tracks the primary button. Remember a secondary excursion
// beyond click slop even if the release returns to the exact press position.
void CanvasImpl::hover(Rml::Event &event) {
  if (press.active) {
    if (press.button != 0 && !press.dragging)
      move(event);
    return;
  }
  const auto framebuffer = pointer(event);
  const auto at = placement();
  const auto *item = at ? scene.hit(*at, framebuffer) : nullptr;
  auto move =
      pointer_event(CanvasEventType::Move, view_point(framebuffer), event);
  if (item)
    move.item = item->id;
  hovering = true;
  last_pointer = move.view;
  queue_move(std::move(move));
}

void CanvasImpl::leave(Rml::Event &event) {
  leave_point = view_point(pointer(event));
  // RmlUi sends the release of a button other than the primary one to the
  // element under the pointer, which may lie outside the canvas or its context,
  // so that press ends where the pointer leaves.
  if (press.active && press.button != 0)
    cancel_press();
  if (press.active)
    pending_leave = true;
  else if (hovering) {
    pending_leave = true;
    leave_after_press();
  }
}

// RmlUi sends mouseout only at the next pointer move, so a hide reports the
// leave itself, where the pointer was last.
void CanvasImpl::check_visibility() {
  if (!element || element->IsVisible(true))
    return;
  cancel_press();
  if (!hovering)
    return;
  leave_point = last_pointer;
  pending_leave = true;
  leave_after_press();
}

void CanvasImpl::leave_after_press() {
  if (!std::exchange(pending_leave, false) || !hovering)
    return;
  hovering = false;
  CanvasEvent move;
  move.type = CanvasEventType::Move;
  move.view = leave_point;
  move.content = view.to_content(leave_point);
  move.left = true;
  queue_move(std::move(move));
}

// The canvas never scrolls: RmlUi scrolls the closest scrollable container only
// while the event propagates, and it asks the same way before a middle press
// starts autoscrolling.
void CanvasImpl::wheel(Rml::Event &event) {
  event.StopPropagation();
  if (event.GetParameter<bool>("autoscroll", false))
    return;
  const auto at = placement();
  const auto framebuffer = pointer(event);
  if (!at || !at->visible(framebuffer))
    return;
  auto wheel =
      pointer_event(CanvasEventType::Wheel, at->view(framebuffer), event);
  wheel.wheel_x = event.GetParameter<float>("wheel_delta_x", 0.f);
  wheel.wheel_y = event.GetParameter<float>("wheel_delta_y", 0.f);
  events.push_back(std::move(wheel));
}

const CanvasItem *CanvasImpl::focused_target() const {
  const auto *item = scene.find(focused);
  return item && !item->accessible_name.empty() ? item : nullptr;
}

CanvasEvent CanvasImpl::item_event(CanvasEventType type,
                                   const CanvasItem *item) const {
  CanvasEvent out;
  out.type = type;
  if (!item)
    return out;
  const auto &bounds = *scene.content_bounds(item->id);
  out.content = {(bounds.left + bounds.right) / 2,
                 (bounds.top + bounds.bottom) / 2};
  out.view = view.to_view(out.content);
  out.item = item->id;
  return out;
}

void CanvasImpl::key(Rml::Event &event) {
  const auto *item = focused_target();
  const auto key = canvas_key(
      event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN));
  auto out =
      item_event(key == CanvasKey::Enter && item ? CanvasEventType::Activate
                                                 : CanvasEventType::Key,
                 item);
  out.key = key;
  out.shift = held(event, "shift_key");
  out.ctrl = held(event, "ctrl_key");
  out.alt = held(event, "alt_key");
  events.push_back(std::move(out));
}

void CanvasImpl::set_element_focused(bool focused) {
  if (!element || focused == element_focused)
    return;
  // Focus that moves to a widget on the canvas sends the canvas no blur, so the
  // loss ends the press here.
  if (!focused)
    cancel_press();
  element_focused = focused;
  auto out = item_event(CanvasEventType::Focus, focused_target());
  out.left = !focused;
  events.push_back(std::move(out));
}

// The canvas compares the context's focus element before it queues an event and
// when the host takes them, so a Focus event keeps its place among the others.
// Listening to focus would not do: RmlUi sends it only to the elements that
// enter the focus chain, so focus moving from a widget on the canvas to the
// canvas sends the canvas nothing.
void CanvasImpl::sync_focus() {
  if (!element)
    return;
  auto *context = element->GetContext();
  set_element_focused(context && context->GetFocusElement() == element);
}

void CanvasImpl::process(Rml::Event &event) {
  if (!element)
    return;
  // A widget's own events bubble through the canvas and stay the widget's,
  // except that a release anywhere ends the canvas's press.
  const bool own = event.GetTargetElement() == element;
  // While RmlUi sends blur, the context still names the canvas as the focus
  // element.
  if (event.GetId() != Rml::EventId::Blur)
    sync_focus();
  switch (event.GetId()) {
  case Rml::EventId::Mousedown:
    if (own)
      begin_press(event);
    break;
  case Rml::EventId::Mouseup:
    if (press.active && event.GetParameter<int>("button", -1) == press.button)
      release(event);
    break;
  case Rml::EventId::Dragstart:
  case Rml::EventId::Drag:
    if (press.active && press.button == 0)
      move(event);
    break;
  // RmlUi sends the mouseup to the element under the pointer and then the
  // drag's end to the canvas, so a release outside the canvas ends the press
  // here.
  case Rml::EventId::Dragend:
    if (press.active && press.button == 0)
      release(event);
    break;
  case Rml::EventId::Mousescroll:
    if (own)
      wheel(event);
    break;
  case Rml::EventId::Keydown:
    if (own)
      key(event);
    break;
  case Rml::EventId::Blur:
    if (!own)
      break;
    cancel_press();
    set_element_focused(false);
    break;
  case Rml::EventId::Dblclick:
    if (own)
      double_click(event);
    break;
  case Rml::EventId::Mousemove:
    if (own)
      hover(event);
    break;
  case Rml::EventId::Mouseover:
    if (own)
      pending_leave = false;
    break;
  case Rml::EventId::Mouseout:
    if (own)
      leave(event);
    break;
  default:
    break;
  }
}

std::optional<std::string> Canvas::hit(CanvasPoint view) const {
  const auto at = impl_->placement();
  if (!at)
    return {};
  const auto *item = impl_->scene.hit(*at, at->framebuffer(view));
  if (!item)
    return {};
  return item->id;
}

std::vector<std::string> Canvas::hit_rect(Rect view) const {
  const auto at = impl_->placement();
  if (!at)
    return {};
  const auto a = at->framebuffer({view.x, view.y}),
             b = at->framebuffer({view.x + view.width, view.y + view.height});
  return impl_->scene.hit_rect(*at, {std::min(a.x, b.x), std::min(a.y, b.y),
                                     std::max(a.x, b.x), std::max(a.y, b.y)});
}

std::optional<Rect> Canvas::item_bounds(std::string_view id) const {
  if (!impl_->element)
    return {};
  const auto *item = impl_->scene.find(id);
  const auto at = canvas_placement(*impl_->element, impl_->view);
  if (!item || !at)
    return {};
  const auto box = impl_->scene.item_box(*at, *item);
  const auto a = at->view({box.left, box.top}),
             b = at->view({box.right, box.bottom});
  return Rect{static_cast<float>(a.x), static_cast<float>(a.y),
              static_cast<float>(b.x - a.x), static_cast<float>(b.y - a.y)};
}

std::vector<CanvasEvent> Canvas::take_events() {
  impl_->sync_focus();
  return std::exchange(impl_->events, {});
}

std::string_view Canvas::focused_item() const {
  const auto *item = impl_->focused_target();
  return item ? std::string_view(item->id) : std::string_view();
}

bool Canvas::focus_item(std::string_view id) {
  const auto *item = impl_->scene.find(id);
  if (!item || item->accessible_name.empty())
    return false;
  impl_->focused = std::string(id);
  return true;
}

void Canvas::clear_item_focus() { impl_->focused.clear(); }

std::optional<std::string> Canvas::neighbor(std::string_view from,
                                            CanvasKey direction) const {
  return impl_->scene.neighbor(from, direction, impl_->view);
}

} // namespace rmlui_visual
