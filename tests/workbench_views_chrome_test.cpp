#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include "../core/workbench/src/collection_view.hpp"
#include "workbench_views_harness.hpp"
#include "workbench_semantics.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

using namespace rmlui_visual;
using namespace workbench_views_test;

namespace {

void activity_focus_follows_input() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  wb.set_activity({{"files", "Files", "$(search)", true},
                   {"search", "Search", "$(search)"}});
  wb.place_rail(0, 0, 480);
  auto *context = Rml::GetContext("rmlui-visual-workbench");
  const auto indicator = [&](const char *selector) {
    context->Update();
    auto *button = context->GetFocusElement();
    auto *part = button ? button->QuerySelector(selector) : nullptr;
    check(part != nullptr, "the focused activity has an indicator");
    return part->IsVisible(true);
  };
  check(wb.focus_section(Section::Activity) && indicator(".focus-ring"),
        "keyboard entry outlines the active activity");
  const auto box = wb.bounds("files");
  Input pointer{box.x + box.width / 2, box.y + box.height / 2};
  pointer.down = true;
  wb.input(pointer);
  check(wb.focused_control() == "files",
        "pressing the glyph focuses its activity button");
  check(!indicator(".focus-ring") && indicator(".active-indicator"),
        "pressing the focused activity keeps only its stripe");
  pointer.down = false;
  pointer.up = true;
  wb.input(pointer);
  check(wb.take_commands() == std::vector<std::string>{"files"},
        "the pointer activates the activity once");
  wb.set_activity({{"search", "Search", "$(search)", true}});
  check(
      wb.focused_control() == "search" && !indicator(".focus-ring") &&
          indicator(".active-indicator"),
      "replacing the clicked activity transfers focus without a keyboard ring");
  AccessibilityFrame accessible;
  wb.describe_accessibility(accessible);
  check(accessible.focused == "control/search",
        "the replacement stays focused for assistive technology");
  Input key{-1, -1};
  key.enter = true;
  wb.input(key);
  wb.input({100, 200});
  check(wb.take_commands() == std::vector<std::string>{"search"} &&
            indicator(".focus-ring"),
        "Enter activates the replacement and pointer movement leaves its "
        "keyboard ring intact");
  wb.open_quick_pick({"Search", "No results"});
  wb.place_quick_pick({}, {0, 0, 640, 480});
  wb.input_quick_pick({{-1, -1, 0, true}, {}, {}});
  const auto dismissed = wb.take_quick_pick_result();
  check(dismissed && dismissed->dismissed() &&
            wb.focused_control() == "search" && !indicator(".focus-ring"),
        "a pointer dismissal returns focus without restoring an old keyboard "
        "ring");
  key.enter = false;
  key.collection_navigation = CollectionNavigation::Next;
  wb.input(key);
  check(indicator(".focus-ring"), "an arrow key shows keyboard focus even when "
                                  "the activity doesn't change");
}

void labeled_activity_tracks_live_destinations() {
  const auto loaded = load_workbench_manifest_json(R"({
    "ui": {
      "schemaVersion": 1,
      "contributions": {
        "containers": [
          {"id":"files", "title":"Files", "activityIcon":"folder", "defaultArea":"PrimarySideBar", "views":["tree"]},
          {"id":"issues", "title":"Issues", "activityIcon":"search", "defaultArea":"PrimarySideBar", "views":["list"]},
          {"id":"inspect", "title":"Inspector", "defaultArea":"SecondarySideBar", "views":["info"]}
        ],
        "views": [
          {"id":"tree", "title":"Tree", "defaultArea":"PrimarySideBar", "openByDefault":true},
          {"id":"list", "title":"Issues", "defaultArea":"PrimarySideBar", "openByDefault":true},
          {"id":"info", "title":"Info", "defaultArea":"SecondarySideBar", "openByDefault":true}
        ]
      }
    },
    "layout": {"layoutControls":[], "primaryContainer":"files", "activityBarLabels":true}
  })");
  check(loaded.manifest.has_value(), loaded.error.c_str());
  WorkbenchRegistration registration{*loaded.manifest};
  Options options;
  registration.configure(options);
  CanvasHarness h{1, 800, 500, std::move(options)};
  auto &wb = h.workbench();
  auto frame = h.workbench_frame();
  frame.framebuffer_scale = 2;
  frame.appearance.reduced_motion = true;
  wb.update(frame, {});
  wb.set_toolbar_visible(false);
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController views{layout, actions, keys};
  const std::string localized = "Fichiers";
  registration.register_workbench(views, actions,
                                  [&](ContainerDescriptor &container) {
                                    if (container.id == "files")
                                      container.title = localized;
                                    return true;
                                  });
  registration.register_views(views);
  views.set_container_badge("issues", "17", true);
  std::string context = "Issues · First project";
  const auto present = [&] {
    return views.present(wb, frame, {}, [&](std::string_view caption) {
      return caption == layout.view_title("list") ? context
                                                  : std::string(caption);
    });
  };
  const auto geometry = present();
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  const auto &visible = parity::semantics::visible;
  const auto rect = [&](Rml::Element &element) {
    const auto at = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return Rect{at.x / frame.framebuffer_scale, at.y / frame.framebuffer_scale,
                size.x / frame.framebuffer_scale,
                size.y / frame.framebuffer_scale};
  };
  const auto width = design_metric(*doc, "--size-rail-labeled");
  const auto pitch = design_metric(*doc, "--size-rail-labeled-item");
  const auto files = wb.bounds("files");
  check(geometry.activity_bar.width == width && geometry.work_area.x == width &&
            files.height == pitch && wb.bounds("issues").y == files.y + pitch &&
            parity::semantics::single_line(*doc, "#files .activity-label") ==
                localized,
        "a labeled rail reserves its full logical width and fits a translated "
        "title at 2x");
  const auto icon = rect(visible(*doc, "#issues .icon"));
  const auto badge = rect(visible(*doc, "#issues .activity-badge"));
  const auto label = rect(visible(*doc, "#issues .activity-label"));
  const auto issues = wb.bounds("issues");
  const auto centered = [&](Rect part) {
    return std::abs(part.x + part.width / 2 - (issues.x + issues.width / 2)) <
           1;
  };
  check(centered(icon) && centered(label) && badge.x >= icon.x + icon.width &&
            label.y >= std::max(icon.y + icon.height, badge.y + badge.height) &&
            label.y + label.height <= issues.y + issues.height,
        "the icon, alert count and one-line title have separate space inside "
        "the target");
  check(wb.focus_section(Section::Activity) && wb.focused_control() == "files",
        "keyboard entry still chooses the selected destination");
  const std::string title = "Éléments <A> & B — Workspace files";
  auto destinations = views.activity_bar().present();
  destinations.front().title = title;
  wb.set_activity(destinations);
  auto &caption = visible(*doc, "#files .activity-label");
  AccessibilityFrame accessible;
  wb.describe_accessibility(accessible);
  const auto &node =
      parity::semantics::node(accessible, AccessibleRole::Tab, title);
  check(accessible.focused == node.id && node.selected == true &&
            caption.GetBox().GetSize().x <
                Rml::ElementUtilities::GetStringWidth(&caption, title) &&
            caption.GetComputedValues().text_overflow() ==
                Rml::Style::TextOverflow::Ellipsis &&
            caption.GetParentNode()->GetAttribute<Rml::String>("title", "") ==
                title,
        "a long localized caption keeps its full tooltip and accessible name "
        "without losing focus");
  Input click{label.x + label.width / 2, label.y + label.height / 2};
  click.down = true;
  wb.input(click, &layout);
  click.down = false;
  click.up = true;
  wb.input(click, &layout);
  views.dispatch(wb);
  present();
  check(layout.selected_container(ViewArea::PrimarySideBar) == "issues" &&
            visible(*doc, "#issues .active-indicator").IsVisible(true),
        "the title activates the same destination as its icon");
  context = "Issues · Second project";
  present();
  AccessibilityFrame updated;
  wb.describe_accessibility(updated);
  check(parity::semantics::single_line(*doc, "#issues .activity-label") ==
                "Issues" &&
            doc->GetElementById("issues")->GetAttribute<Rml::String>(
                "title", "") == "Issues" &&
            parity::semantics::node(updated, AccessibleRole::Tab, "Issues")
                    .selected == true &&
            parity::semantics::node(updated, AccessibleRole::Text, context)
                    .parent == "header/primary",
        "a merged view heading updates without renaming its destination or "
        "tooltip");
  check(layout.place_container({"inspect", ViewArea::PrimarySideBar}),
        "Inspector can join the primary destinations");
  layout.set_sidebar_position(SideBarPosition::Right);
  const auto right = present().activity_bar;
  check(right.x + width == frame.width &&
            parity::semantics::single_line(*doc, "#inspect .activity-label") ==
                "Inspector",
        "a moved container gains a title on the right-hand rail");
  wb.set_activity_compact(true);
  present();
  check(wb.rail_width() == design_metric(*doc, "--size-rail-compact") &&
            !doc->QuerySelector("#inspect .activity-label")->IsVisible(true),
        "explicit compact mode restores icon-only geometry");
  wb.set_activity_compact(false);
  layout.set_activity_bar_position(ActivityBarPosition::Top);
  present();
  check(wb.rail_width() == 0 &&
            wb.bounds("inspect").width == wb.rail_height() &&
            !doc->QuerySelector("#inspect .activity-label")->IsVisible(true),
        "the horizontal strip stays icon-only");
  layout.set_activity_bar_position(ActivityBarPosition::Side);
  frame.height = static_cast<int>(2 * pitch);
  wb.update(frame, {});
  present();
  check(wb.focus_section(Section::Activity), "focus returns to the side rail");
  Input next{-1, -1};
  next.collection_navigation = CollectionNavigation::Last;
  wb.input(next);
  check(
      wb.focused_control() == "inspect" &&
          wb.bounds("inspect").height == pitch &&
          rect(visible(*doc, "#inspect .activity-label")).y < frame.height,
      "End scrolls the entire last labeled destination into a short viewport");
}

void activity_separators_preserve_navigation() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  auto frame = h.workbench_frame();
  frame.appearance.reduced_motion = true;
  wb.update(frame, {});
  wb.set_color_customizations(
      {{"descriptionForeground",
        wb.theme_color("activityBar.background").value()}});
  wb.set_toolbar_visible(false);
  std::vector<ActivityItem> items{{"files", "Files", "$(search)", true},
                                  {"search", "Search", "$(search)"}};
  wb.set_activity(items);
  wb.place_rail(0, 0, 480);
  const auto first = wb.bounds("files");
  check(wb.bounds("search").y == first.y + first.height &&
            wb.focus_section(Section::Activity),
        "ungrouped destinations touch and the selected tab takes focus");
  items.back().separator_before = true;
  wb.set_activity(items);
  check(wb.focused_control() == "files",
        "changing only the grouping preserves keyboard focus");
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  const auto check_side = [&] {
    Rml::ElementList lines;
    doc->GetElementsByClassName(lines, "activity-separator");
    check(lines.size() == 1 && lines.front()->IsVisible(true),
          "one divider separates the two activities");
    auto *line = lines.front();
    const auto a = wb.bounds("files"), b = wb.bounds("search");
    const auto half = design_metric(*line, "--space-2"),
               inset = design_metric(*line, "--space-3");
    const auto origin = line->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto ink = line->GetComputedValues().border_top_color();
    const auto fallback = h.theme_color("activityBar.foreground");
    check(ink.red == fallback[0] && ink.green == fallback[1] &&
              ink.blue == fallback[2] && ink.alpha == fallback[3],
          "a divider that would blend into the rail uses its readable "
          "foreground");
    check(a.height > 0 && a.height == b.height &&
              b.y == a.y + a.height + 2 * half &&
              origin.y == a.y + a.height + half && origin.x == a.x + inset &&
              line->GetBox().GetSize(Rml::BoxArea::Border).x ==
                  a.width - 2 * inset &&
              ink.alpha > 0,
          "the visible rule is inset and centered between full-size activity "
          "buttons");
  };
  check_side();
  wb.set_activity_position(ActivityBarPosition::Top);
  wb.place_rail({0, 0, 480, wb.rail_height()});
  const auto top = wb.bounds("files");
  auto *divider = doc->QuerySelector(".activity-separator");
  check(top.width > 0 && wb.bounds("search").x == top.x + top.width &&
            (!divider || !divider->IsVisible(true)),
        "a horizontal strip has no divider or gap");
  wb.set_activity_position(ActivityBarPosition::Side, SideBarPosition::Right);
  wb.set_activity_compact(true);
  wb.place_rail(500, 0, 480);
  check_side();
  const auto height = wb.bounds("files").height;
  wb.place_rail(500, 0, 2 * height);
  check(wb.bounds("search").height < height,
        "the divider participates in the scrollable extent");
  Input next{-1, -1};
  next.collection_navigation = CollectionNavigation::Next;
  wb.input(next);
  AccessibilityFrame accessible;
  wb.describe_accessibility(accessible);
  check(wb.bounds("search").height == height &&
            accessible.focused == "control/search" &&
            parity::semantics::node(accessible, AccessibleRole::Tab, "Search")
                    .id == accessible.focused &&
            std::count_if(accessible.controls.begin(),
                          accessible.controls.end(),
                          [](const auto &control) {
                            return control.parent == "activity";
                          }) == 2,
        "one arrow crosses the divider, reveals the clipped activity and "
        "exposes only the two named tabs");
}

void header_toggle_keeps_its_name_and_updates_its_state() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  std::vector<ViewHeaderItem> items{
      {ViewHeaderAction::Command, "details", "Details", 0}};
  auto &item = items.front();
  item.command_role = ToolbarRole::Toggle;
  item.glyph = "$(dock_to_right)";
  item.help = "Details (Ctrl+D)";
  const auto present = [&] {
    const auto side = wb.control_size();
    wb.place_view_header(items, 600, 8, side, side, "actions");
  };
  present();
  check(wb.focus_view_header("actions"),
        "the header toggle accepts keyboard focus");
  wb.input({-1, -1});
  AccessibilityFrame frame;
  wb.describe_accessibility(frame);
  const auto &off =
      parity::semantics::node(frame, AccessibleRole::Button, "Details");
  check(
      off.checked == false && !off.selected && off.help == item.help &&
          frame.focused == off.id &&
          parity::semantics::node(frame, AccessibleRole::Text, item.help).id ==
              "tooltip",
      "an unchecked header button has a separate shortcut tooltip, not a tab "
      "selection");
  Input key{-1, -1};
  key.space = true;
  wb.input(key);
  check(wb.take_view_commands("actions") == std::vector<std::string>{item.id},
        "Space invokes the focused header toggle once");
  item.selected = true;
  present();
  item.help = "Details (F9)";
  present();
  AccessibilityFrame changed;
  wb.describe_accessibility(changed);
  const auto &on =
      parity::semantics::node(changed, AccessibleRole::Button, "Details");
  check(
      on.checked == true && on.help == item.help && changed.focused == on.id,
      "a changed shortcut reaches the checked button without disturbing focus");
  item.command_role = ToolbarRole::Command;
  item.help.clear();
  present();
  AccessibilityFrame plain;
  wb.describe_accessibility(plain);
  const auto &command =
      parity::semantics::node(plain, AccessibleRole::Button, "Details");
  check(!command.checked && command.help == item.title,
        "a plain command inherits neither the toggle nor its shortcut");
}

void pointer_focus_never_shows_a_tooltip() {
  for (const int delay : {0, 1}) {
    Options options;
    options.tooltip_delay_ms = delay;
    CanvasHarness h{1, 640, 480, std::move(options)};
    auto &wb = h.workbench();
    std::vector<ViewHeaderItem> items{
        {ViewHeaderAction::Command, "actions", "View actions", 0}};
    items.front().glyph = "$(more_horiz)";
    const auto present = [&] {
      const auto side = wb.control_size();
      wb.place_view_header(items, 400, 40, 4 * side, side, "actions");
    };
    // Outlast the delay, then let the host's frame refresh the tooltip.
    const auto settle = [&] {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      wb.update(h.workbench_frame(), {});
      return wb.bounds("tooltip").width > 0;
    };
    present();
    const auto id = view_mount_control_id(
        "actions", view_header_id(ViewHeaderAction::Command, "actions"));
    check(wb.focus_control(id), "the header command accepts keyboard focus");
    if (!delay)
      wb.input({1, 1});
    check(settle(), "keyboard focus shows the command's tooltip");

    check(wb.focus_control(id, FocusOrigin::Pointer),
          "the header command accepts pointer focus");
    wb.input({1, 1});
    check(!settle() && wb.focused_control() == id,
          "pointer focus keeps the control but hides the keyboard tooltip");
    items.push_back({ViewHeaderAction::Command, "other", "Other", 0});
    items.back().glyph = "$(search)";
    present();
    wb.input({1, 1});
    check(!settle() && wb.focused_control() == id,
          "focus restored after a rebuild shows no tooltip away from the "
          "pointer");

    const auto button = wb.bounds(id);
    const Input over{button.x + button.width / 2, button.y + button.height / 2};
    wb.input(over);
    check(settle(), "the pointer still shows the command's tooltip");
    wb.input({1, 1});
    check(!settle(), "leaving the command hides its tooltip");

    const auto other = wb.bounds(view_mount_control_id(
        "actions", view_header_id(ViewHeaderAction::Command, "other")));
    wb.input({other.x + other.width / 2, other.y + other.height / 2});
    check(settle(), "the pointer shows the second command's tooltip");
    items.pop_back();
    h.frame(present);
    check(wb.bounds("tooltip").width == 0,
          "the frame that removes a command also removes its tooltip");
  }
}

void status_labels_fit_separate_icon_and_text_runs() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  StatusBarSnapshot bar{"files",
                        "Status Bar",
                        {{"sync", R"(File\$(save)$(check)Ready)", "Compact"}}};
  Rect slot{0, 452, 640, 28};
  wb.place_status_bar(slot, bar);
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  auto *button = doc->GetElementById(status_control_id("sync"));
  auto *left = button->GetFirstChild();
  auto *right = button->GetLastChild();
  check(left && right && left->GetInnerRML() == "File$(save)" &&
            left->GetClientWidth() >=
                Rml::ElementUtilities::GetStringWidth(left, "File$(save)") &&
            right->GetClientWidth() >=
                Rml::ElementUtilities::GetStringWidth(right, "Ready"),
        "an inline icon leaves both its literal neighbours readable, including "
        "an escaped token");

  slot.width = button->GetBox().GetSize(Rml::BoxArea::Margin).x;
  bar.items.front().label = R"(File\$(save) $(check) Ready)";
  wb.place_status_bar(slot, bar);
  check(button->QuerySelector(".icon") &&
            button->GetLastChild()->GetInnerRML() == "Ready",
        "spaces around an icon must not force a compact reading when the same "
        "visible label fits");
}

void status_navigation_and_hover_dismissal() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  const Rect slot{0, 452, 640, 28};
  StatusBarSnapshot bar{"files",
                        "Status Bar",
                        {
                            {"save", "Save", "", "Save changes"},
                            {"progress", "Idle", "", "", "", false},
                            {"run", "Run", "", "Run task"},
                            {"locked", "Read only", "", "", "", true, false},
                        }};
  wb.place_status_bar(slot, bar);
  check(wb.focus_status_bar(),
        "status commands can be reached with the keyboard");
  Input key{-1, -1};
  wb.input(key);
  check(wb.focused_control() == status_control_id("save") &&
            wb.bounds("tooltip").width > 0,
        "keyboard focus exposes help for the first action");
  key.escape = true;
  wb.input(key);
  key.escape = false;
  wb.input(key);
  check(wb.focused_control() == status_control_id("save") &&
            wb.bounds("tooltip").width == 0,
        "Escape keeps focus and dismisses the hover until the target changes");
  key.collection_navigation = CollectionNavigation::Last;
  wb.input(key);
  check(wb.focused_control() == status_control_id("run") &&
            wb.bounds("tooltip").width > 0,
        "End skips a disabled final item and shows help for the new action");
  const auto save = wb.bounds(status_control_id("save"));
  const float x = save.x + save.width / 2, y = save.y + save.height / 2;
  wb.input({x, y, 0, true});
  wb.input({x, y, 0, false, true});
  check(wb.focused_control() == status_control_id("save"),
        "pressing the label focuses its status action");
  key.collection_navigation = CollectionNavigation::Right;
  wb.input(key);
  check(wb.focused_control() == status_control_id("run"),
        "Right from a clicked status label moves to the next action");
  key.collection_navigation = CollectionNavigation::First;
  wb.input(key);
  check(wb.focused_control() == status_control_id("save"),
        "Home returns to the first action");
  bar.items.front().enabled = false;
  wb.place_status_bar(slot, bar);
  check(wb.focused_control() == status_control_id("run"),
        "focus moves to an available action when a command disables");
  bar.items.erase(bar.items.begin() + 2);
  wb.place_status_bar(slot, bar);
  check(
      !wb.keyboard_active(),
      "removing the last available action releases keyboard input to the host");
}

void layout_state_and_tracker_enforce_reference_invariants() {
  ViewLayout layout({
      {"files", ViewArea::PrimarySideBar, true, "Files"},
      {"props", ViewArea::SecondarySideBar, true, "Properties"},
      {"term", ViewArea::Panel, true, "Terminal"},
  });
  ActivityBar activity(layout, {{"files", "$(files)"}});
  activity.set_fallback_glyph("$(view_sidebar)");

  const ViewLayoutRegistryView registry{layout};
  check(registry.selected(ViewArea::PrimarySideBar) == "files" &&
            registry.containers(ViewArea::SecondarySideBar).size() == 1,
        "L0 ViewLayoutRegistryView mirrors ViewLayout state");

  LayoutStateModel state(layout.activity_bar_position());
  const LayoutStateView state_view{layout, state};
  check(state_view.activity_bar_position() == ActivityBarPosition::Side &&
            state_view.remembered_activity_bar_position() ==
                ActivityBarPosition::Side,
        "LayoutStateModel initializes remembered bar position");

  state.set_activity_bar_position(layout, ActivityBarPosition::Top);
  check(state.remembered_activity_bar_position() == ActivityBarPosition::Top &&
            layout.activity_bar_position() == ActivityBarPosition::Top,
        "Non-hidden position updates remembered bar position");
  check(state.toggle_activity_bar_visibility(layout) ==
                ActivityBarPosition::Hidden &&
            layout.activity_bar_position() == ActivityBarPosition::Hidden &&
            state.remembered_activity_bar_position() ==
                ActivityBarPosition::Top,
        "Toggling off remembers previous non-hidden ActivityBarPosition");
  check(state.enter_zen(layout),
        "Enter Zen with an already hidden Activity Bar");
  state.set_activity_bar_position(layout, ActivityBarPosition::Bottom);
  check(
      state.toggle_activity_bar_visibility(layout) ==
              ActivityBarPosition::Hidden &&
          layout.activity_bar_position() == ActivityBarPosition::Hidden &&
          state.remembered_activity_bar_position() == ActivityBarPosition::Top,
      "Zen freezes both the configured and remembered Activity Bar positions");
  check(
      state.exit_zen(layout) &&
          state.toggle_activity_bar_visibility(layout) ==
              ActivityBarPosition::Top &&
          layout.activity_bar_position() == ActivityBarPosition::Top,
      "Toggling back on after Zen restores the remembered ActivityBarPosition");

  VisibleContainersTracker tracker;
  for (const auto pos :
       {ActivityBarPosition::Side, ActivityBarPosition::Top,
        ActivityBarPosition::Bottom, ActivityBarPosition::Hidden}) {
    state.set_activity_bar_position(layout, pos);
    for (const auto mode : {HorizontalActivityBarMode::ExternalStrip,
                            HorizontalActivityBarMode::InlineHeader}) {
      const auto plan = tracker.compute_activity_bar_plan(layout, activity,
                                                          state, mode, true);
      const int active_presentations = int(plan.show_external_rail) +
                                       int(plan.show_horizontal_strip) +
                                       int(plan.show_inline_bar);
      check(active_presentations <= 1,
            "Activity Bar rail, horizontal strip, and inline header are "
            "mutually exclusive");
      if (pos == ActivityBarPosition::Hidden) {
        check(active_presentations == 0 && plan.items.empty(),
              "Hidden suppresses all Activity Bar modes");
      } else if (pos == ActivityBarPosition::Side) {
        check(plan.show_external_rail && !plan.show_inline_bar &&
                  !plan.items.empty(),
              "Side shows dedicated vertical rail");
      } else if (mode == HorizontalActivityBarMode::InlineHeader) {
        check(plan.show_inline_bar && !plan.show_external_rail &&
                  !plan.show_horizontal_strip && plan.items.empty(),
              "InlineHeader shows composite bar inside primary header without "
              "external rail");
      } else {
        check(plan.show_horizontal_strip && !plan.show_inline_bar &&
                  !plan.items.empty(),
              "ExternalStrip shows dedicated horizontal activity strip");
      }
    }
  }

  state.set_activity_bar_position(layout, ActivityBarPosition::Bottom);
  layout.set_collapsed(ViewArea::PrimarySideBar, true);
  check(!tracker
             .compute_activity_bar_plan(layout, activity, state,
                                        HorizontalActivityBarMode::InlineHeader,
                                        true)
             .show_inline_bar,
        "Inline header bar stays hidden while PrimarySideBar is collapsed");
  layout.set_collapsed(ViewArea::PrimarySideBar, false);

  check(tracker.panel_actions_allowed(layout, false),
        "Panel actions allowed when Panel is open and populated");
  layout.set_collapsed(ViewArea::Panel, true);
  check(!tracker.panel_actions_allowed(layout, false),
        "Panel actions gated when Panel is collapsed");
  layout.set_collapsed(ViewArea::Panel, false);

  layout.set_collapsed(ViewArea::SecondarySideBar, true);
  check(state.enter_zen(layout) && !state.enter_zen(layout),
        "Zen entry captures snapshot once");
  check(state_view.zen_mode() && state_view.chrome_suppressed() &&
            state_view.activity_bar_position() == ActivityBarPosition::Hidden &&
            !tracker.panel_actions_allowed(layout, state.chrome_suppressed()),
        "Zen suppresses activity bar and panel actions");
  check(layout.move_container("props", ViewArea::PrimarySideBar),
        "Move props into PrimarySideBar");
  check(state.exit_zen(layout) && !state.exit_zen(layout),
        "Zen exit restores non-zen state once");
  check(layout.activity_bar_position() == ActivityBarPosition::Bottom &&
            !layout.collapsed(ViewArea::PrimarySideBar) &&
            layout.collapsed(ViewArea::SecondarySideBar),
        "Zen exit restores ActivityBarPosition and the saved collapsed "
        "SecondarySideBar preference");
  const auto &snapshot = state.zen_snapshot();
  check(
      !snapshot.active &&
          snapshot.activity_bar_position == ActivityBarPosition::Hidden &&
          std::all_of(snapshot.area_collapsed.begin(),
                      snapshot.area_collapsed.end(),
                      [](bool value) { return value; }),
      "An inactive snapshot no longer exposes the last session's saved chrome");
  check(tracker.collapse_empty_regions(layout) == 0,
        "Empty SecondarySideBar is already collapsed");
}

void controller_container_commands_respect_provider_policy() {
  constexpr auto primary = ViewArea::PrimarySideBar,
                 secondary = ViewArea::SecondarySideBar,
                 panel = ViewArea::Panel;
  ContainerPolicy sidebars, fixed, managed;
  sidebars.sidebars_only = true;
  fixed.fixed_area = true;
  managed.host_managed = true;
  ViewLayout layout({{"tree", primary},
                     {"borrowed", primary},
                     {"props", secondary},
                     {"log", panel},
                     {"task", primary}},
                    {{"explorer", primary, {"tree", "borrowed"}},
                     {"guest", primary, {}},
                     {"inspector", secondary, {"props"}, "Inspector", sidebars},
                     {"terminal", panel, {"log"}, "Terminal", fixed},
                     {"jobs", primary, {"task"}, "Jobs", managed}});
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  const auto reject_dock = [&](std::string_view id, ViewArea area) {
    const auto before = layout.serialize();
    const auto revision = layout.contribution_revision();
    check(!controller.can_dock_container(id, area) &&
              !controller.dock_container(id, area) &&
              layout.serialize() == before &&
              layout.contribution_revision() == revision,
          "Rejected docking must not move, reveal, or even briefly reactivate "
          "a provider");
  };

  for (const auto *id : {"unknown", "jobs"}) {
    check(!controller.can_close_container(id) &&
              !controller.close_container(id),
          "Unknown and host-managed containers cannot be withdrawn by a user "
          "command");
    reject_dock(id, secondary);
  }
  reject_dock("inspector", panel);
  check(controller.can_close_container("inspector") &&
            controller.close_container("inspector") &&
            !controller.can_close_container("inspector") &&
            !controller.close_container("inspector"),
        "Only a live provider can be withdrawn");
  layout.set_collapsed(secondary, true);
  reject_dock("inspector", panel);
  check(!layout.container_available("inspector") &&
            layout.container_area("inspector") == secondary &&
            controller.can_dock_container("inspector", secondary) &&
            controller.dock_container("inspector", secondary) &&
            layout.selected(secondary) == "props",
        "Reopening at a dormant sidebar's saved location expands it");

  check(controller.close_container("terminal"),
        "Withdraw a fixed-area provider");
  reject_dock("terminal", primary);
  check(controller.dock_container("terminal", panel) &&
            layout.selected(panel) == "log",
        "A fixed-area provider can return to its home");
  check(layout.move_view("borrowed", "guest", 0) &&
            layout.set_container_available("guest", false) &&
            controller.close_container("explorer"),
        "Withdraw both a guest container and its only view's provider");
  reject_dock("guest", secondary);
  layout.set_collapsed(panel, true);
  check(controller.can_dock_container("explorer", panel) &&
            controller.dock_container("explorer", panel) &&
            layout.selected(panel) == "tree" &&
            layout.container_area("explorer") == panel,
        "Reopening in another allowed area selects the returned provider and "
        "expands the destination");
  check(controller.dock_container("guest", secondary) &&
            layout.selected(secondary) == "borrowed",
        "A dormant group can reopen once its imported view is available again");
}

void controller_layout_commands_follow_live_visibility() {
  constexpr auto primary = ViewArea::PrimarySideBar,
                 secondary = ViewArea::SecondarySideBar,
                 panel = ViewArea::Panel;
  ViewLayout layout({{"files", primary},
                     {"outline", primary},
                     {"props", secondary},
                     {"term", panel}});
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_layout_actions("menubar.view", "palette");
  const auto panel_choices = [&](bool allowed) {
    for (const auto *id :
         {"workbench.panel.position.right", "workbench.panel.align.editor"}) {
      const auto status = actions.status(id);
      check(status.visible == allowed && status.enabled == allowed,
            "Panel position and alignment require an open, unsuppressed Panel");
      if (!allowed)
        check(!actions.invoke(id), "Hidden Panel choices cannot be invoked");
    }
  };

  panel_choices(true);
  check(controller.toggle_area(panel) && layout.collapsed(panel),
        "Collapse a populated Panel");
  panel_choices(false);
  check(controller.area_status(panel).enabled &&
            controller.toggle_area(panel) && layout.selected(panel) == "term",
        "The independent Panel toggle remains available while the Panel is "
        "collapsed");
  panel_choices(true);

  check(actions.invoke("workbench.activityBar.top") &&
            controller.close_container("outline") &&
            controller.toggle_area(primary) &&
            controller.can_dock_container("outline", primary) &&
            controller.can_dock_container("props", primary) &&
            controller.can_close_container("files"),
        "Prepare a closed provider, collapsed sidebar and otherwise available "
        "layout commands");
  const auto menu = actions.capture_actions("menubar.view");
  const auto before = layout.serialize();
  const auto revision = layout.contribution_revision();
  check(controller.enter_zen_mode(),
        "Enter native Zen with a layout menu already captured");
  for (const auto area : dock_areas) {
    const auto status = controller.area_status(area);
    check(!status.enabled && !status.checked && !controller.show_area(area) &&
              !controller.toggle_area(area),
          "Zen disables both reveal and toggle for every populated dock area");
  }
  for (const auto &target : menu) {
    check(!actions.status(target.id()).enabled && !actions.invoke(target),
          "Even previously captured Activity Bar, sidebar and Panel choices "
          "must respect Zen");
  }
  panel_choices(false);
  check(
      controller.toggle_activity_bar_visibility() == ActivityBarPosition::Top &&
          !controller.can_dock_container("props", primary) &&
          !controller.dock_container("props", primary) &&
          !controller.can_dock_container("outline", primary) &&
          !controller.dock_container("outline", primary) &&
          !controller.can_close_container("files") &&
          !controller.close_container("files"),
      "Zen rejects visibility changes, relocation, reopening, and withdrawal");
  check(layout.serialize() == before &&
            layout.contribution_revision() == revision &&
            controller.exit_zen_mode() && layout.serialize() == before,
        "Rejected commands leave the underlying layout and providers intact");
  panel_choices(true);
  check(actions.invoke("workbench.panel.align.editor") &&
            layout.panel_alignment() == PanelAlignment::EditorWidth &&
            actions.invoke("workbench.panel.position.right") &&
            layout.panel_position() == PanelPosition::Right &&
            !actions.status("workbench.panel.align.left").visible &&
            !actions.invoke("workbench.panel.align.left"),
        "Restored Panel choices work, but a vertical Panel still cannot be "
        "aligned horizontally");

  controller.set_editor_only(true);
  check(controller.area_status(primary).enabled &&
            controller.toggle_area(primary) &&
            layout.selected(primary) == "files" &&
            controller.toggle_area(panel) && layout.selected(panel) == "term" &&
            actions.invoke("workbench.activityBar.bottom") &&
            layout.activity_bar_position() == ActivityBarPosition::Bottom,
        "Host editor-only presentation still allows reveal shortcuts and "
        "Activity Bar preferences");
}

void controller_unified_regions_inline_bar_and_zen_mode() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_layout_actions("menubar.view", "palette");

  controller.register_container(
      {"explorer", "Explorer", "$(search)", ViewArea::PrimarySideBar});
  controller.register_container(
      {"outline", "Outline", "$(layers)", ViewArea::PrimarySideBar});
  controller.register_container(
      {"inspector", "Inspector", "$(tune)", ViewArea::SecondarySideBar});
  controller.register_container(
      {"terminal", "Terminal", "$(terminal)", ViewArea::Panel});

  auto add_simple = [&](const char *id, const char *container,
                        const char *title, ViewArea area) {
    ViewPaneDescriptor d;
    d.id = id;
    d.container = container;
    d.title = title;
    d.default_area = area;
    d.collection = [id = std::string(id), title = std::string(title)]() {
      return std::make_shared<CollectionSnapshot>(CollectionSnapshot{
          id, title, CollectionState::Ready, {}, {{"row", "Item"}}});
    };
    controller.register_view(std::move(d));
  };
  add_simple("files_view", "explorer", "Files", ViewArea::PrimarySideBar);
  add_simple("outline_view", "outline", "Outline", ViewArea::PrimarySideBar);
  add_simple("props_view", "inspector", "Inspector",
             ViewArea::SecondarySideBar);
  add_simple("term_view", "terminal", "Terminal", ViewArea::Panel);

  check(&controller.region(ViewArea::PrimarySideBar).header() ==
                &controller.header(ViewArea::PrimarySideBar) &&
            controller.region(ViewArea::PrimarySideBar).mount() == "primary" &&
            controller.region(ViewArea::SecondarySideBar).mount() ==
                "secondary" &&
            controller.region(ViewArea::Panel).mount().empty(),
        "Unified PaneRegionPart array exposes backward-compatible headers and "
        "mount names");

  const WorkbenchLayout side_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(controller.should_show_external_rail() &&
            !controller.should_show_inline_bar() &&
            side_geom.activity_bar.width > 0.f &&
            !controller.region(ViewArea::PrimarySideBar).inline_bar_visible() &&
            controller.region(ViewArea::PrimarySideBar)
                .header()
                .items()
                .front()
                .is_title(),
        "Side mode displays external rail and textual primary title");

  controller.set_horizontal_activity_bar_mode(
      HorizontalActivityBarMode::InlineHeader);
  check(actions.invoke("workbench.activityBar.top"),
        "Switch Activity Bar to Top");
  const WorkbenchLayout top_inline_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(!controller.should_show_external_rail() &&
            controller.should_show_inline_bar() &&
            controller.region(ViewArea::PrimarySideBar).inline_bar_visible() &&
            !controller.region(ViewArea::PrimarySideBar)
                 .external_strip_visible() &&
            top_inline_geom.activity_bar.width == 0.f &&
            top_inline_geom.activity_bar.height == 0.f &&
            !controller.region(ViewArea::PrimarySideBar)
                 .header()
                 .items()
                 .front()
                 .container_tab()
                 .empty() &&
            controller.region(ViewArea::PrimarySideBar)
                    .header()
                    .items()
                    .front()
                    .glyph == "$(search)",
        "Top InlineHeader mode embeds icon container tabs in PrimarySideBar "
        "header and removes external rail");

  check(actions.invoke("workbench.activityBar.hidden"),
        "Switch Activity Bar to Hidden");
  const WorkbenchLayout hidden_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(!controller.should_show_external_rail() &&
            !controller.should_show_inline_bar() &&
            !controller.region(ViewArea::PrimarySideBar).inline_bar_visible() &&
            hidden_geom.activity_bar.width == 0.f &&
            hidden_geom.activity_bar.height == 0.f &&
            controller.region(ViewArea::PrimarySideBar)
                .header()
                .items()
                .front()
                .is_title(),
        "Hidden mode suppresses both external rail and inline icons without "
        "leaking container icon tabs");

  check(controller.toggle_activity_bar_visibility() ==
                ActivityBarPosition::Top &&
            controller.should_show_inline_bar() &&
            !controller.should_show_external_rail(),
        "toggle_activity_bar_visibility restores previously remembered Top "
        "position");

  check(controller.enter_zen_mode(), "Enter Zen Mode via WorkbenchController");
  const WorkbenchLayout zen_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(zen_geom.primary_sidebar.width == 0.f &&
            zen_geom.secondary_sidebar.width == 0.f &&
            zen_geom.panel.height == 0.f &&
            zen_geom.activity_bar.width == 0.f &&
            zen_geom.activity_bar.height == 0.f &&
            !controller.should_show_external_rail() &&
            !controller.should_show_inline_bar() &&
            !controller.tracker().panel_actions_allowed(
                layout, controller.chrome_suppressed()),
        "Zen Mode suppresses all docked regions, rails, inline bars, and panel "
        "actions");

  check(controller.exit_zen_mode(), "Exit Zen Mode via WorkbenchController");
  const WorkbenchLayout restored_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(restored_geom.primary_sidebar.width > 0.f &&
            restored_geom.secondary_sidebar.width > 0.f &&
            restored_geom.panel.height > 0.f &&
            controller.should_show_inline_bar() &&
            controller.tracker().panel_actions_allowed(
                layout, controller.chrome_suppressed()),
        "Exiting Zen Mode restores previous docked regions and Top "
        "InlineHeader bar");

  const auto saved = layout.serialize();
  auto narrow = h.workbench_frame();
  narrow.width = 768;
  const auto primary = ViewArea::PrimarySideBar,
             secondary = ViewArea::SecondarySideBar;
  const auto compact = controller.present(wb, narrow, {}, {}, true, false);
  check(compact.primary_sidebar.width > 0 &&
            compact.secondary_sidebar.width == 0 &&
            controller.area_status(primary).checked &&
            !controller.area_status(secondary).checked,
        "the constrained layout shows only the primary sidebar and reports "
        "the Inspector as hidden");
  check(controller.toggle_area(secondary),
        "toggling the hidden Inspector reveals it");
  const auto inspector = controller.present(wb, narrow, {}, {}, true, false);
  check(inspector.primary_sidebar.width == 0 &&
            inspector.secondary_sidebar.width > 0 &&
            !controller.area_status(primary).checked &&
            controller.area_status(secondary).checked &&
            layout.serialize() == saved,
        "the Inspector takes the available slot without collapsing Explorer");
  check(controller.show_area(primary), "reveal Explorer in the same slot");
  const auto explorer = controller.present(wb, narrow, {}, {}, true, false);
  check(explorer.primary_sidebar.width > 0 &&
            explorer.secondary_sidebar.width == 0 &&
            controller.area_status(primary).checked &&
            !controller.area_status(secondary).checked &&
            layout.serialize() == saved,
        "revealing Explorer switches back without changing the saved layout");
  const auto wide =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wide.primary_sidebar.width > 0 && wide.secondary_sidebar.width > 0 &&
            controller.area_status(primary).checked &&
            controller.area_status(secondary).checked &&
            layout.serialize() == saved,
        "both sidebars return when space permits");

  check(controller.dock_container("inspector", ViewArea::PrimarySideBar) &&
            !layout.collapsed(ViewArea::SecondarySideBar) &&
            controller.enter_zen_mode(),
        "Moving the last Inspector leaves the empty sidebar's expansion "
        "preference intact");
  check(layout.set_container_available("terminal", false),
        "Provider cleanup is permitted during native Zen");
  layout.set_collapsed(ViewArea::SecondarySideBar, true);
  check(controller.exit_zen_mode(), "Exit Zen after the provider change");
  const auto vacant =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(!controller.area_status(ViewArea::SecondarySideBar).enabled &&
            !layout.collapsed(ViewArea::SecondarySideBar) &&
            vacant.secondary_sidebar.width == 0.f &&
            !layout.container_available("terminal") &&
            !layout.collapsed(ViewArea::Panel) && vacant.panel.height == 0.f,
        "Zen restores expansion for empty regions without reserving space or "
        "resurrecting withdrawn providers");
  check(layout.set_container_available("terminal", true),
        "The provider returns without a user toggle");
  const auto returned =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(returned.panel.height > 0.f &&
            layout.selected(ViewArea::Panel) == "term_view",
        "The saved expansion preference makes the returning provider "
        "physically visible");
}

} // namespace

int main() {
  return run_cases("workbench_views_chrome_test.cpp", {
          {"activity focus follows input", activity_focus_follows_input},
          {"labeled activity destinations",
           labeled_activity_tracks_live_destinations},
          {"activity group separators",
           activity_separators_preserve_navigation},
          {"header toggle semantics",
           header_toggle_keeps_its_name_and_updates_its_state},
          {"pointer focus never shows a tooltip",
           pointer_focus_never_shows_a_tooltip},
          {"status labels fit separate icon and text runs",
           status_labels_fit_separate_icon_and_text_runs},
          {"status navigation and hover dismissal",
           status_navigation_and_hover_dismissal},
          {"layout state and tracker enforce reference invariants",
           layout_state_and_tracker_enforce_reference_invariants},
          {"controller container commands and provider policy",
           controller_container_commands_respect_provider_policy},
          {"controller layout command visibility",
           controller_layout_commands_follow_live_visibility},
          {"controller unified regions inline bar and zen mode",
           controller_unified_regions_inline_bar_and_zen_mode},
  });
}
