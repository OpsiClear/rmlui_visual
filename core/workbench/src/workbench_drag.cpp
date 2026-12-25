#include "workbench_input_internal.hpp"

#include <algorithm>
#include <utility>

namespace rmlui_visual {

namespace workbench_input {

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

} // namespace workbench_input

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
                        workbench_input::drop_edge(bounds, horizontal, after,
                                                   frame.scale),
                        *area, surface};
    } else {
      ViewPlacement placement{dock.view, std::string(group),
                              std::string(anchor), after};
      if (layout.can_place_view(placement))
        return DockDrop{std::move(placement),
                        anchor.empty()
                            ? bounds
                            : workbench_input::drop_edge(bounds, horizontal,
                                                         after, frame.scale),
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

} // namespace rmlui_visual
