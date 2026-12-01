#include <rmlui_visual/canvas.hpp>

#include "canvas_element.hpp"
#include "canvas_scene.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <tuple>
#include <utility>

namespace rmlui_visual {

namespace {

CanvasPoint pointer(const Rml::Event& event) {
    return {event.GetParameter<float>("mouse_x", 0.f), event.GetParameter<float>("mouse_y", 0.f)};
}

bool held(const Rml::Event& event, const char* modifier) { return event.GetParameter<int>(modifier, 0) != 0; }

CanvasKey canvas_key(int identifier) {
    switch (identifier) {
    case Rml::Input::KI_ESCAPE: return CanvasKey::Escape;
    case Rml::Input::KI_DELETE: return CanvasKey::Delete;
    case Rml::Input::KI_BACK: return CanvasKey::Backspace;
    case Rml::Input::KI_RETURN:
    case Rml::Input::KI_NUMPADENTER: return CanvasKey::Enter;
    case Rml::Input::KI_SPACE: return CanvasKey::Space;
    case Rml::Input::KI_LEFT: return CanvasKey::Left;
    case Rml::Input::KI_RIGHT: return CanvasKey::Right;
    case Rml::Input::KI_UP: return CanvasKey::Up;
    case Rml::Input::KI_DOWN: return CanvasKey::Down;
    case Rml::Input::KI_HOME: return CanvasKey::Home;
    case Rml::Input::KI_END: return CanvasKey::End;
    default: return CanvasKey::Other;
    }
}

bool meets(const PixelBox& a, const PixelBox& b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}

}

std::vector<const SceneLayer*> CanvasScene::drawing_order() const {
    std::vector<const SceneLayer*> order;
    for (const auto& [name, layer] : layers_) order.push_back(&layer);
    std::stable_sort(order.begin(), order.end(), [](const SceneLayer* a, const SceneLayer* b) {
        return a->order < b->order;
    });
    return order;
}

const CanvasItem* CanvasScene::find(std::string_view id) const {
    for (const auto& [name, layer] : layers_) {
        const auto found = layer.positions.find(id);
        if (found != layer.positions.end()) return &(*layer.items)[found->second];
    }
    return nullptr;
}

const ContentRect* CanvasScene::content_bounds(std::string_view id) const {
    for (const auto& [name, layer] : layers_) {
        const auto found = layer.positions.find(id);
        if (found != layer.positions.end()) return &layer.index.bounds[found->second];
    }
    return nullptr;
}

// Each layer's query reaches as far past the point as its items draw past their points, plus the slop, so only the
// items near the point are tested; the topmost layer and the last item win.
const CanvasItem* CanvasScene::hit(const CanvasPlacement& placement, CanvasPoint framebuffer) const {
    if (!placement.visible(framebuffer)) return nullptr;
    const CanvasPoint scene{framebuffer.x - placement.base_x, framebuffer.y - placement.base_y};
    const auto space = tile_at(placement, scene);
    const CanvasPoint q{scene.x - space.ox, scene.y - space.oy};
    const double slop = canvas_hit_slop * placement.ratio;
    std::vector<std::size_t> found;
    const auto order = drawing_order();
    for (auto layer = order.rbegin(); layer != order.rend(); ++layer) {
        const double grow = (*layer)->extent_dp * placement.ratio + slop + canvas_fixed_extent_px;
        (*layer)->index.query({(scene.x - grow) / placement.sx, (scene.y - grow) / placement.sy,
            (scene.x + grow) / placement.sx, (scene.y + grow) / placement.sy}, found);
        const auto& items = *(*layer)->items;
        for (auto k = found.size(); k-- > 0;) {
            const auto& item = items[found[k]];
            if (item.hit_testable && hits_item(space, item, q, slop)) return &item;
        }
    }
    return nullptr;
}

std::vector<std::string> CanvasScene::hit_rect(const CanvasPlacement& placement, const PixelBox& framebuffer) const {
    const auto& clip = placement.clip;
    const PixelBox rect{std::max(framebuffer.left, static_cast<double>(clip.Left())),
        std::max(framebuffer.top, static_cast<double>(clip.Top())),
        std::min(framebuffer.right, static_cast<double>(clip.Right())),
        std::min(framebuffer.bottom, static_cast<double>(clip.Bottom()))};
    if (!(rect.left < rect.right) || !(rect.top < rect.bottom)) return {};
    std::vector<std::string> out;
    std::vector<std::size_t> found;
    for (const auto* layer : drawing_order()) {
        const double grow = layer->extent_dp * placement.ratio + canvas_fixed_extent_px;
        layer->index.query({(rect.left - placement.base_x - grow) / placement.sx,
            (rect.top - placement.base_y - grow) / placement.sy, (rect.right - placement.base_x + grow) / placement.sx,
            (rect.bottom - placement.base_y + grow) / placement.sy}, found);
        for (const auto k : found) {
            const auto& item = (*layer->items)[k];
            if (item.hit_testable && meets(item_box(placement, item), rect)) out.push_back(item.id);
        }
    }
    return out;
}

// The item's pixels in the tile of its first point, which draws them.
PixelBox CanvasScene::item_box(const CanvasPlacement& placement, const CanvasItem& item) const {
    const auto& first = item.points[0];
    const auto space = tile_at(placement, {first.x * placement.sx, first.y * placement.sy});
    const auto box = item_pixel_box(space, item);
    const double x = space.ox + placement.base_x, y = space.oy + placement.base_y;
    return {box.left + x, box.top + y, box.right + x, box.bottom + y};
}

// An accessible item's place for keyboard steps: its points' bounds, a Marker grown by half its size at the view's
// scale, so markers of different sizes on one line share a row.
std::optional<std::string> CanvasScene::neighbour(std::string_view from, CanvasKey direction,
        const CanvasView& view) const {
    struct Entry {
        ContentRect bounds;
        CanvasPoint centre;
        std::size_t draw = 0;
        const std::string* id = nullptr;
    };
    std::vector<Entry> entries;
    for (const auto* layer : drawing_order())
        for (std::size_t k = 0; k < layer->items->size(); ++k) {
            const auto& item = (*layer->items)[k];
            if (item.accessible_name.empty()) continue;
            auto bounds = layer->index.bounds[k];
            if (item.shape == CanvasShape::Marker) {
                const double half_x = item.size_dp / 2.0 / view.scale_x, half_y = item.size_dp / 2.0 / view.scale_y;
                bounds = {bounds.left - half_x, bounds.top - half_y, bounds.right + half_x, bounds.bottom + half_y};
            }
            const CanvasPoint centre{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
            entries.push_back({bounds, centre, entries.size(), &item.id});
        }
    const auto at = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) { return *entry.id == from; });
    if (at == entries.end()) return {};
    const auto& origin = *at;
    // The best entry by a key, among those a filter admits; never from itself.
    const auto best = [&](auto admits, auto key) -> std::optional<std::string> {
        const Entry* chosen = nullptr;
        for (const auto& entry : entries) {
            if (&entry == &origin || !admits(entry)) continue;
            if (!chosen || key(entry) < key(*chosen)) chosen = &entry;
        }
        if (!chosen) return {};
        return *chosen->id;
    };
    const auto same_row = [&](const Entry& e) {
        return e.bounds.top <= origin.bounds.bottom && origin.bounds.top <= e.bounds.bottom;
    };
    // Within the row, by centre x, then top, then drawing order.
    const auto along = [](const Entry& e) { return std::make_tuple(e.centre.x, e.bounds.top, e.draw); };
    const auto order = [](const Entry& e) { return std::make_tuple(e.bounds.top, e.bounds.left, e.draw); };
    const auto distance = [&](const Entry& e) {
        return std::make_tuple(std::abs(e.centre.y - origin.centre.y), std::abs(e.centre.x - origin.centre.x), e.draw);
    };
    switch (direction) {
    case CanvasKey::Left:
        return best([&](const Entry& e) { return same_row(e) && along(e) < along(origin); }, [&](const Entry& e) {
            const auto [x, top, draw] = along(e);
            return std::make_tuple(-x, -top, ~draw);
        });
    case CanvasKey::Right:
        return best([&](const Entry& e) { return same_row(e) && along(origin) < along(e); }, along);
    case CanvasKey::Home: return best([&](const Entry& e) { return order(e) < order(origin); }, order);
    case CanvasKey::End:
        return best([&](const Entry& e) { return order(origin) < order(e); }, [&](const Entry& e) {
            const auto [top, left, draw] = order(e);
            return std::make_tuple(-top, -left, ~draw);
        });
    case CanvasKey::Up: return best([&](const Entry& e) { return e.centre.y < origin.centre.y; }, distance);
    case CanvasKey::Down: return best([&](const Entry& e) { return e.centre.y > origin.centre.y; }, distance);
    default: return {};
    }
}

std::optional<CanvasPlacement> Canvas::Impl::placement() const {
    if (!element || !element->IsVisible(true)) return {};
    return canvas_placement(*element, view);
}

CanvasPoint Canvas::Impl::view_point(CanvasPoint framebuffer) const {
    const auto* context = element->GetContext();
    const double ratio = context ? context->GetDensityIndependentPixelRatio() : 1;
    const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {(framebuffer.x - offset.x) / ratio, (framebuffer.y - offset.y) / ratio};
}

double Canvas::Impl::slop_px() const {
    const auto* context = element->GetContext();
    return canvas_drag_slop * (context ? context->GetDensityIndependentPixelRatio() : 1);
}

CanvasEvent Canvas::Impl::pointer_event(CanvasEventType type, CanvasPoint point, const Rml::Event& event) const {
    CanvasEvent out;
    out.type = type;
    out.view = point;
    out.content = view.to_content(point);
    out.shift = held(event, "shift_key");
    out.ctrl = held(event, "ctrl_key");
    out.alt = held(event, "alt_key");
    return out;
}

// RmlUi sends mousedown to the topmost element under the pointer, so a press on a widget or on another element over
// the canvas has another target and never gets here.
void Canvas::Impl::begin_press(Rml::Event& event) {
    const int button = event.GetParameter<int>("button", 0);
    if (press.active && press.button == 0 && button != 0) return;
    const auto at = placement();
    const auto framebuffer = pointer(event);
    if (!at || !at->visible(framebuffer)) return;
    // A press still in progress lost its release, which went to another element.
    cancel_press();
    const auto* item = scene.hit(*at, framebuffer);
    press.active = true;
    press.button = button;
    press.item = item ? item->id : std::string();
    press.start = press.last = at->view(framebuffer);
    press.start_px = framebuffer;
    auto down = pointer_event(CanvasEventType::Down, press.start, event);
    down.item = press.item;
    down.button = button;
    events.push_back(std::move(down));
}

// RmlUi sends drag events to the element the primary press started on, wherever the pointer is, until the release.
void Canvas::Impl::move(Rml::Event& event) {
    if (!element->IsVisible(true)) return cancel_press();
    const auto framebuffer = pointer(event);
    press.last = view_point(framebuffer);
    if (!press.dragging) {
        if (!(std::hypot(framebuffer.x - press.start_px.x, framebuffer.y - press.start_px.y) > slop_px())) return;
        press.dragging = true;
    }
    auto drag = pointer_event(CanvasEventType::Drag, press.last, event);
    drag.item = press.item;
    drag.start = press.start;
    events.push_back(std::move(drag));
}

void Canvas::Impl::release(Rml::Event& event) {
    if (!element->IsVisible(true)) return cancel_press();
    const auto framebuffer = pointer(event);
    auto up = pointer_event(CanvasEventType::Up, view_point(framebuffer), event);
    up.item = std::move(press.item);
    up.button = press.button;
    up.start = press.start;
    const bool click = !press.dragging &&
        !(std::hypot(framebuffer.x - press.start_px.x, framebuffer.y - press.start_px.y) > slop_px());
    const int clicks = press.button == 0 && press.double_click ? 2 : 1;
    press = {};
    last_click.reset();
    events.push_back(up);
    if (click) {
        if (up.button == 0 && clicks == 1) last_click = up.item;
        up.type = CanvasEventType::Click;
        up.clicks = clicks;
        events.push_back(std::move(up));
    }
    leave_after_press();
}

void Canvas::Impl::cancel_press() {
    if (!press.active) return;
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
    if (!element) return;
    events.push_back(std::move(up));
    leave_after_press();
}

// RmlUi sends dblclick to the element under the pointer during the second press, after its mousedown.
void Canvas::Impl::double_click(Rml::Event&) {
    if (press.active && press.button == 0 && last_click && *last_click == press.item) press.double_click = true;
}

void Canvas::Impl::queue_move(CanvasEvent move) {
    if (queued_move) events.erase(events.begin() + static_cast<std::ptrdiff_t>(*queued_move));
    queued_move = events.size();
    events.push_back(std::move(move));
}

// A move over the canvas with no press in progress; Drag reports the moves of a press.
void Canvas::Impl::hover(Rml::Event& event) {
    if (press.active) return;
    const auto framebuffer = pointer(event);
    const auto at = placement();
    const auto* item = at ? scene.hit(*at, framebuffer) : nullptr;
    auto move = pointer_event(CanvasEventType::Move, view_point(framebuffer), event);
    if (item) move.item = item->id;
    hovering = true;
    queue_move(std::move(move));
}

void Canvas::Impl::leave(Rml::Event& event) {
    leave_point = view_point(pointer(event));
    if (press.active) pending_leave = true;
    else if (hovering) {
        pending_leave = true;
        leave_after_press();
    }
}

void Canvas::Impl::leave_after_press() {
    if (!std::exchange(pending_leave, false) || !hovering) return;
    hovering = false;
    CanvasEvent move;
    move.type = CanvasEventType::Move;
    move.view = leave_point;
    move.content = view.to_content(leave_point);
    move.left = true;
    queue_move(std::move(move));
}

// The canvas never scrolls: RmlUi scrolls the closest scrollable container only while the event propagates, and it
// asks the same way before a middle press starts autoscrolling.
void Canvas::Impl::wheel(Rml::Event& event) {
    event.StopPropagation();
    if (event.GetParameter<bool>("autoscroll", false)) return;
    const auto at = placement();
    const auto framebuffer = pointer(event);
    if (!at || !at->visible(framebuffer)) return;
    auto wheel = pointer_event(CanvasEventType::Wheel, at->view(framebuffer), event);
    wheel.wheel_x = event.GetParameter<float>("wheel_delta_x", 0.f);
    wheel.wheel_y = event.GetParameter<float>("wheel_delta_y", 0.f);
    events.push_back(std::move(wheel));
}

const CanvasItem* Canvas::Impl::focused_target() const {
    const auto* item = scene.find(focused);
    return item && !item->accessible_name.empty() ? item : nullptr;
}

void Canvas::Impl::key(Rml::Event& event) {
    const auto* item = focused_target();
    CanvasEvent out;
    out.key = canvas_key(event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN));
    out.type = out.key == CanvasKey::Enter && item ? CanvasEventType::Activate : CanvasEventType::Key;
    out.shift = held(event, "shift_key");
    out.ctrl = held(event, "ctrl_key");
    out.alt = held(event, "alt_key");
    if (item) {
        const auto& bounds = *scene.content_bounds(item->id);
        out.content = {(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
        out.view = view.to_view(out.content);
        out.item = item->id;
    }
    events.push_back(std::move(out));
}

void Canvas::Impl::process(Rml::Event& event) {
    if (!element) return;
    // A widget's own events bubble through the canvas and stay the widget's, except that a release anywhere ends the
    // canvas's press.
    const bool own = event.GetTargetElement() == element;
    switch (event.GetId()) {
    case Rml::EventId::Mousedown:
        if (own) begin_press(event);
        break;
    case Rml::EventId::Mouseup:
        if (press.active && event.GetParameter<int>("button", -1) == press.button) release(event);
        break;
    case Rml::EventId::Dragstart:
    case Rml::EventId::Drag:
        if (press.active && press.button == 0) move(event);
        break;
    // RmlUi sends the mouseup to the element under the pointer and then the drag's end to the canvas, so a release
    // outside the canvas ends the press here.
    case Rml::EventId::Dragend:
        if (press.active && press.button == 0) release(event);
        break;
    case Rml::EventId::Mousescroll:
        if (own) wheel(event);
        break;
    case Rml::EventId::Keydown:
        if (own) key(event);
        break;
    case Rml::EventId::Blur:
        if (own) cancel_press();
        break;
    case Rml::EventId::Dblclick:
        if (own) double_click(event);
        break;
    case Rml::EventId::Mousemove:
        if (own) hover(event);
        break;
    case Rml::EventId::Mouseover:
        if (own) pending_leave = false;
        break;
    case Rml::EventId::Mouseout:
        if (own) leave(event);
        break;
    default: break;
    }
}

std::optional<std::string> Canvas::hit(CanvasPoint view) const {
    const auto at = impl_->placement();
    if (!at) return {};
    const auto* item = impl_->scene.hit(*at, at->framebuffer(view));
    if (!item) return {};
    return item->id;
}

std::vector<std::string> Canvas::hit_rect(Rect view) const {
    const auto at = impl_->placement();
    if (!at) return {};
    const auto a = at->framebuffer({view.x, view.y}), b = at->framebuffer({view.x + view.width, view.y + view.height});
    return impl_->scene.hit_rect(*at, {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x),
        std::max(a.y, b.y)});
}

std::optional<Rect> Canvas::item_bounds(std::string_view id) const {
    if (!impl_->element) return {};
    const auto* item = impl_->scene.find(id);
    const auto at = canvas_placement(*impl_->element, impl_->view);
    if (!item || !at) return {};
    const auto box = impl_->scene.item_box(*at, *item);
    const auto a = at->view({box.left, box.top}), b = at->view({box.right, box.bottom});
    return Rect{static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(b.x - a.x),
        static_cast<float>(b.y - a.y)};
}

std::vector<CanvasEvent> Canvas::take_events() {
    impl_->queued_move.reset();
    return std::exchange(impl_->events, {});
}

std::string_view Canvas::focused_item() const {
    const auto* item = impl_->focused_target();
    return item ? std::string_view(item->id) : std::string_view();
}

bool Canvas::focus_item(std::string_view id) {
    const auto* item = impl_->scene.find(id);
    if (!item || item->accessible_name.empty()) return false;
    impl_->focused = std::string(id);
    return true;
}

std::optional<std::string> Canvas::neighbour(std::string_view from, CanvasKey direction) const {
    return impl_->scene.neighbour(from, direction, impl_->view);
}

}
