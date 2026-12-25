#include "workbench_input_internal.hpp"

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <chrono>

namespace rmlui_visual {

namespace workbench_input {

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

} // namespace workbench_input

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
  const auto help = workbench_input::control_help(options, *target, caption);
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

} // namespace rmlui_visual
