#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include "workbench_views_harness.hpp"
#include "workbench_hosts.hpp"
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

void native_group_tabs_insert_by_id_not_by_area() {
  DockReplay p;
  auto &wb = p.wb;
  auto &layout = p.layout;
  constexpr auto panel = ViewArea::Panel;
  layout.add_container("one", panel, "Output");
  layout.add_container("two", panel, "Diagnostics and warnings");
  layout.add_container("three", panel, "Other");
  layout.add_view({"a", panel, true, "Build"}, "one");
  layout.add_view({"b", panel, true, "Tests"}, "one");
  layout.add_view({"c", panel}, "two");
  layout.add_view({"d", panel}, "two");
  layout.add_view({"e", panel}, "three");
  ViewHeader header{layout, panel};
  const auto group = [&](const char *id) {
    return p.tab("panel", ViewHeaderAction::Container, id);
  };
  const auto mixed = [&](float width) {
    wb.place_view_header(header.present(), 64, 56, width, 0, "panel", true,
                         panel);
    auto *doc = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    Rml::ElementList dividers;
    doc->GetElementsByClassName(dividers, "tab-group-divider");
    check(dividers.size() == 1 && dividers.front()->IsVisible(true),
          "a single divider must separate the visible groups from their views");
    auto *line = dividers.front();
    const auto origin = line->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = line->GetBox().GetSize(Rml::BoxArea::Border);
    const auto view =
        p.tab("panel", ViewHeaderAction::View, layout.selected(panel));
    const auto first = group("one");
    float end = first.x + first.width;
    for (const auto *id : {"two", "three"}) {
      const auto next = wb.bounds(view_mount_control_id(
          "panel", view_header_id(ViewHeaderAction::Container, id)));
      if (next.width > 0)
        end = std::max(end, next.x + next.width);
    }
    check(size.x > 0 && size.y > 0 &&
              line->GetComputedValues().border_left_color().alpha > 0 &&
              std::abs(end - origin.x) < .5f &&
              std::abs(origin.x - view.x) < .5f && size.x == 1,
          "the divider must occupy the first view's leading border without "
          "opening a gap between hit targets");
  };
  mixed(210);
  check(wb.bounds(
              view_mount_control_id(
                  "panel", view_header_id(ViewHeaderAction::Container, "two")))
                .width == 0,
        "the long inactive group goes to overflow before the selection");
  mixed(800);
  const auto first = group("one"), second = group("two"),
             third = group("three");
  wb.set_container_drop_zones({{panel, {64, 56, 800, 280}}});
  const auto before = layout.serialize();
  p.press(second);
  p.release(second, .51f);
  check(p.no_move() && wb.take_view_commands("panel") ==
                           std::vector<std::string>{view_header_id(
                               ViewHeaderAction::Container, "two")},
        "a small motion on an inactive tab still invokes it once");
  p.press(second);
  check(p.hover(third).width == 0 && p.hover(first, .75f).width == 0,
        "both no-op gaps must reject the hit instead of appending to the "
        "enclosing area");
  const auto cue = p.hover(first);
  check(cue.width > 0 && cue.width < first.width && cue.x == first.x &&
            layout.serialize() == before && !wb.take_container_placement(),
        "the leading edge previews insertion without selecting or moving "
        "anything");
  p.release(first);
  const auto move = wb.take_container_placement();
  check(move && move->container == "two" && move->anchor_container == "one" &&
            !move->after && layout.place_container(*move) &&
            layout.containers(panel) ==
                std::vector<std::string_view>{"two", "one", "three"} &&
            layout.selected_container(panel) == "two" && p.no_move() &&
            wb.take_view_commands("panel").empty(),
        "the inactive container and both of its views move together exactly "
        "once");

  mixed(800);
  const auto single = group("three");
  p.press(single);
  const auto destination = group("one");
  p.release(destination);
  const auto child = wb.take_view_placement();
  check(child && child->view == "e" && child->container == "one" &&
            layout.place_view(*child) && layout.container("e") == "one" &&
            p.no_move(),
        "the tab of a lone relocatable view moves just that view");
}

void native_headings_and_legacy_tabs_share_rail_order() {
  DockReplay p;
  constexpr auto left = ViewArea::PrimarySideBar,
                 right = ViewArea::SecondarySideBar;
  auto &layout = p.layout;
  auto &wb = p.wb;
  ContainerPolicy sidebars;
  sidebars.sidebars_only = true;
  layout.add_container("project", left, "Files", sidebars);
  layout.add_container("history", left, "History", sidebars);
  layout.add_container("details", right, "Details", sidebars);
  layout.add_container("outline", right, "Outline", sidebars);
  layout.add_view({"files", left, true, "Files", {}, true}, "project");
  layout.add_view({"log", left}, "history");
  layout.add_view({"metadata", right, true, "Metadata", {}, true}, "details");
  layout.add_view({"tree", right}, "outline");
  std::vector<ActivityItem> activities{{"project", "Files", "$(search)", true},
                                       {"history", "History", "$(search)"}};
  activities.back().separator_before = true;
  wb.set_activity(activities);
  wb.set_container_drop_zones({{left, {60, 40, 280, 340}},
                               {right, {530, 40, 340, 340}},
                               {ViewArea::Panel, {60, 400, 810, 120}}});
  ViewHeader header{layout, left};
  wb.place_view_header(header.present(), 60, 40, 280, 0, "primary", true, left);
  const auto title = p.tab("primary", ViewHeaderAction::Title, "project");
  auto items = mounted_view_tabs(layout, {"metadata", "tree"}, "metadata");
  for (auto &tab : items)
    tab.drag_container = layout.container(tab.view_tab());
  const auto present = [&] {
    wb.place_view_header(items, 530, 40, 340, 0, "secondary", true, right);
  };
  present();
  const auto tree = p.tab("secondary", ViewHeaderAction::View, "tree");
  const auto files = wb.bounds("project");
  const auto before = layout.serialize();
  check(wb.focus_control(view_mount_control_id(
            "secondary", view_header_id(ViewHeaderAction::View, "tree"))) &&
            wb.focused_view_tab() == "tree" &&
            layout.selected(right) == "metadata" &&
            layout.serialize() == before,
        "Move Focused View must find the inactive tab without selecting it");
  p.press(title);
  p.release(title, .5f);
  check(p.no_move() && wb.take_view_commands("primary").empty(),
        "the heading is not a click command");
  p.press(title);
  check(p.hover({100, 420, 200, 60}).width == 0,
        "the Panel must not offer to accept a sidebar-only group");
  const auto cue = p.hover(tree, .75f);
  check(cue.width > 0 && cue.x == tree.x + tree.width &&
            layout.serialize() == before,
        "a plain title can preview its whole group after an inactive sidebar "
        "tab");
  Input escape;
  escape.escape = true;
  wb.input(escape, &layout);
  p.release(tree, .75f);
  check(p.no_move() && layout.serialize() == before,
        "Escape cancels without waiting for release or changing the layout");

  ViewHeader groups{layout, right};
  wb.place_view_header(groups.present(), 530, 150, 340, 0, "groups", true,
                       right);
  const auto fixed = p.tab("groups", ViewHeaderAction::Container, "details");
  p.press(fixed);
  const Rect body{100, 130, 160, 120};
  check(p.hover(body).width == 280 && layout.serialize() == before,
        "a fixed child leaves its singleton tab available to move the group "
        "into the opposite area");
  p.release(body);
  const auto append = wb.take_container_placement();
  check(append && append->container == "details" && append->area == left &&
            append->anchor_container.empty() && p.no_move(),
        "the sidebar body receives a whole-group append rather than a "
        "disallowed child move");

  p.press(tree);
  check(p.hover({560, 220, 150, 80}).width == 0,
        "the last group cannot append to its own area again");
  const auto gap = files.y + files.height;
  check(p.hover({files.x, gap, files.width, wb.bounds("history").y - gap})
                .width == 0,
        "the separator between activities is not a drag target");
  const auto rail = p.hover(files, .5f, .75f);
  check(rail.height > 0 && rail.y == files.y + files.height &&
            rail.width == files.width,
        "a legacy view tab opted into group drag uses the lower edge of the "
        "vertical rail");
  p.release(files, .5f, .75f);
  const auto move = wb.take_container_placement();
  check(
      move && move->anchor_container == "project" && move->after &&
          layout.place_container(*move) &&
          layout.containers(left) ==
              std::vector<std::string_view>{"project", "outline", "history"} &&
          wb.take_view_commands("secondary").empty() && p.no_move(),
      "rail insertion took the whole group without invoking the underlying "
      "view");
}

void controller_revalidates_queued_dock_input() {
  DockReplay p;
  auto &layout = p.layout;
  constexpr auto side = ViewArea::PrimarySideBar;
  layout.add_container("files", side);
  layout.add_container("history", side);
  layout.add_container("outline", side);
  layout.add_view({"tree", side}, "files");
  layout.add_view({"recent", side}, "history");
  layout.add_view({"older", side}, "history");
  layout.add_view({"symbols", side}, "outline");
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);

  check(layout.select_container(side, "history"),
        "Select the sibling of the first rail button");
  layout.set_collapsed(side, true);
  const auto collapsed = layout.serialize();
  check(layout.can_drop_container({"files", side}) &&
            !controller.can_dock_container("files", side) &&
            !controller.dock_container("files", side) &&
            layout.serialize() == collapsed,
        "A named move to the current area must not append, select, or expand a "
        "live container");

  layout.set_collapsed(side, false);
  p.wb.set_activity(controller.activity_bar().present());
  p.wb.place_view_header(controller.header(side).present(), 64, 56, 720, 0,
                         "primary", true, side);
  const auto files = p.wb.bounds("files"), history = p.wb.bounds("history");
  const auto older = p.tab("primary", ViewHeaderAction::View, "older");
  const auto reorder = [&] {
    p.press(files);
    check(p.hover(history, .5f, .75f).height > 0,
          "The rail offers insertion after History");
    p.release(history, .5f, .75f);
  };

  const auto before = layout.serialize();
  p.press(files);
  p.release(files, .5f);
  p.press(older);
  p.release(older, .5f);
  p.press(older);
  check(p.hover(files).width > 0,
        "The Files button accepts a view from History");
  p.release(files);
  reorder();
  check(controller.enter_zen_mode(),
        "Enter Zen after input but before dispatch");
  controller.dispatch(p.wb);
  check(p.no_move() && controller.exit_zen_mode(),
        "Zen consumes pending view and container drops");
  controller.dispatch(p.wb);
  check(layout.serialize() == before && controller.pending_focus().empty(),
        "Queued rail and header clicks and drops cannot run in Zen or replay "
        "on exit");

  reorder();
  controller.dispatch(p.wb);
  check(layout.containers(side) ==
                std::vector<std::string_view>{"history", "files", "outline"} &&
            layout.selected(side) == "tree",
        "A fresh same-area drag still inserts at its chosen rail anchor");
}

void native_drag_invalidations_do_not_fall_through() {
  DockReplay p;
  constexpr auto side = ViewArea::SecondarySideBar, panel = ViewArea::Panel;
  auto &wb = p.wb;
  auto &layout = p.layout;
  layout.add_container("output", panel);
  layout.add_container("shared", side);
  layout.add_container("private", side);
  layout.add_view({"alpha", panel}, "output");
  layout.add_view({"beta", panel, true, "Beta", {"shared"}}, "output");
  layout.add_view({"dest", side}, "shared");
  layout.add_view({"other", side}, "shared");
  layout.add_view({"private-tab", side}, "private");
  auto source = mounted_view_tabs(layout, {"alpha", "beta"}, "alpha");
  auto targets =
      mounted_view_tabs(layout, {"dest", "other", "private-tab"}, "dest");
  targets[1].enabled = false;
  const auto mount_source = [&] {
    wb.place_view_header(source, 64, 60, 300, 0, "panel", true, panel);
  };
  const auto mount_targets = [&] {
    wb.place_view_header(targets, 470, 60, 380, 0, "side", true, side);
  };
  mount_source();
  mount_targets();
  const Rect zone{470, 60, 380, 350};
  wb.set_view_drop_zones({{"shared", zone, side}});
  const auto tab = [&](const char *id) {
    return p.tab("side", ViewHeaderAction::View, id);
  };
  const auto beta = p.tab("panel", ViewHeaderAction::View, "beta"),
             dest = tab("dest");
  const auto before = layout.serialize();
  const auto start = [&] {
    p.press(beta);
    const auto marker = p.hover(dest);
    check(marker.width > 0 && marker.x == dest.x && !wb.take_view_placement() &&
              layout.serialize() == before,
          "an inactive view must preview without changing the visible view");
  };
  const auto cancelled = [&] {
    p.release(dest);
    check(p.no_move() && wb.take_view_commands("panel").empty() &&
              layout.serialize() == before,
          "a stale pointer release cannot activate, append, or move a "
          "replacement");
  };
  start();
  check(p.hover(tab("private-tab")).width == 0 &&
            p.hover(tab("other")).width == 0,
        "a forbidden or disabled tab must mask the otherwise legal area "
        "beneath it");
  p.release(tab("other"));
  check(p.no_move(), "a disabled tab did not submit an area drop");

  start();
  targets.front().enabled = false;
  mount_targets();
  check(wb.view_drop_indicator().width == 0,
        "disabling the target clears the cue before the next event");
  targets.front().enabled = true;
  mount_targets();
  cancelled();
  start();
  source.back().draggable = false;
  mount_source();
  source.back().draggable = true;
  mount_source();
  cancelled();
  start();
  layout.set_container_available("shared", false);
  layout.set_container_available("shared", true);
  cancelled();
  start();
  wb.hide_view_header("panel");
  mount_source();
  cancelled();
  start();
  wb.clear_focus();
  cancelled();
  {
    auto *window = glfwGetCurrentContext();
    GlfwInputOptions options;
    options.layout = [&] { return &layout; };
    GlfwInput router(window, wb, p.harness.context(), std::move(options));
    const auto focus = glfwSetWindowFocusCallback(window, nullptr);
    glfwSetWindowFocusCallback(window, focus);
    const auto iconify = glfwSetWindowIconifyCallback(window, nullptr);
    glfwSetWindowIconifyCallback(window, iconify);
    check(focus && iconify,
          "native focus and visibility events must reach the pointer capture");
    start();
    focus(window, GLFW_FALSE);
    cancelled();
    start();
    iconify(window, GLFW_TRUE);
    cancelled();
  }
  start();
  const auto replacement = layout;
  wb.input({dest.x, dest.y, 0, false, true}, &replacement);
  check(
      p.no_move(),
      "a different host with the same contribution IDs cannot inherit a drag");
  start();
  auto blocked = p.harness.workbench_frame();
  blocked.blocked = true;
  wb.update(blocked, {});
  wb.update(p.harness.workbench_frame(), {});
  cancelled();
  start();
  wb.open_quick_pick({"Choose", "Empty"});
  wb.close_quick_pick();
  cancelled();
  start();
  const auto body = p.hover(zone);
  check(body.width == zone.width && body.height == zone.height,
        "the open side body previews an append");
  wb.set_view_drop_zones({});
  p.release(zone);
  check(p.no_move(), "a removed area cannot accept the drop");
  start();
  p.release(dest);
  const auto move = wb.take_view_placement();
  check(move && move->view == "beta" && move->anchor == "dest" &&
            !move->after && layout.place_view(*move) &&
            layout.views("shared") ==
                std::vector<std::string_view>{"beta", "dest", "other"} &&
            layout.selected(side) == "beta" && p.no_move(),
        "the next fresh drag commits once at its visible anchor");
}

void native_stack_drag_keeps_selection_until_dispatch() {
  DockReplay p;
  constexpr auto side = ViewArea::PrimarySideBar;
  p.layout.add_container("tools", side, "Tools", {}, true);
  p.layout.add_view({"first", side}, "tools");
  p.layout.add_view({"second", side}, "tools");
  ViewStack stack{p.layout, "tools"};
  const auto &sections = stack.present(p.wb, {80, 50, 360, 420}, 1, {});
  const auto handle = [&](std::size_t i) {
    const auto &section = sections.at(i);
    return p.tab(section.mount, ViewHeaderAction::StackSection, section.view);
  };
  const auto first = handle(0), second = handle(1);
  const auto before = p.layout.serialize();
  p.press(second);
  stack.dispatch(p.wb);
  const auto cue = p.hover(first, .5f, .25f);
  stack.dispatch(p.wb);
  check(cue.height > 0 && cue.y == first.y && cue.width == first.width &&
            p.layout.serialize() == before,
        "press and hover on a stack preview a horizontal edge without changing "
        "preference or expansion");
  p.release(first, .5f, .25f);
  stack.dispatch(p.wb);
  const auto move = p.wb.take_view_placement();
  check(move && p.layout.serialize() == before && p.layout.place_view(*move) &&
            p.layout.views("tools") ==
                std::vector<std::string_view>{"second", "first"} &&
            p.layout.preferred_view("tools") == "second" &&
            !p.layout.view_collapsed("second"),
        "the section moves only at commit and neither toggles nor loses its "
        "focus target");
}

void fixed_editor_uses_its_full_slot() {
  const auto loaded = load_workbench_manifest_json(R"({
        "ui": {
            "schemaVersion": 1,
            "contributions": {"views": [
                {"id":"canvas", "title":"Canvas", "defaultArea":"Editor", "fixedContainer":true, "openByDefault":true}
            ]},
            "views": {"canvas":{"kind":"custom"}}
        },
        "layout": {"layoutControls":[], "hideSingleEditorTab":true, "compoundEditorHeader":true, "breadcrumbHeight":64}
    })");
  check(loaded.manifest.has_value(), loaded.error.c_str());
  WorkbenchRegistration registration{*loaded.manifest};
  Options options;
  registration.configure(options);
  CanvasHarness h{1, 800, 500, std::move(options)};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController views{layout, actions, keys};
  registration.register_workbench(views, actions);
  Rect content;
  int focused = 0;
  registration.register_views(views, [&](ViewPaneDescriptor &view) {
    view.on_layout = [&](const Rect &body) { content = body; };
    view.on_focus = [&] {
      ++focused;
      return true;
    };
    return true;
  });
  const Rect area{50, 40, 600, 350};
  const auto place = [&] { views.place_editors(wb, area); };
  const auto tabs = [&] {
    return wb.view_header_bounds("workbench.editors.0");
  };
  views.request_focus("canvas");
  place();
  check(tabs().height == 0 && focused == 1 && content.x == area.x &&
            content.y == area.y && content.width == area.width &&
            content.height == area.height,
        "a fixed canvas takes the full slot and focus");

  const float row = loaded.manifest->layout.breadcrumb_height / 2;
  const auto body = workbench_view_body(content, 2 * row);
  wb.place_action_bar(
      "tools", {area.x, area.y + row, area.width, row},
      {{"overview", "Overview", "", "", true, true, true, ToolbarRole::Choice},
       {"fit", "Fit"}},
      false, true);
  wb.place_breadcrumbs("path", {area.x, area.y, area.width, row},
                       {{"home", "Home"}});
  const auto fit = wb.bounds("action-bar:tools:fit"),
             home = wb.bounds(breadcrumb_control_id("path", "home"));
  check(home.height >= 24 && home.y >= area.y &&
            home.y + home.height <= area.y + row && fit.height >= 24 &&
            fit.y >= area.y + row && fit.y + fit.height <= body.y &&
            std::abs(fit.x + fit.width - area.x - area.width) < 1 &&
            body.y == area.y + 64 && body.height == area.height - 64,
        "two rows stay above the canvas and a right-aligned command reaches "
        "the slot edge");
  AccessibilityFrame frame;
  wb.describe_accessibility(frame);
  const auto &choice =
      parity::semantics::node(frame, AccessibleRole::Button, "Overview");
  const auto &command =
      parity::semantics::node(frame, AccessibleRole::Button, "Fit");
  check(choice.checked == true && !choice.selected && !command.checked &&
            !command.selected,
        "header commands are buttons, with pressed state only on choices and "
        "toggles");
  check(views.cycle_focus(wb, 1) &&
            wb.focused_control() == breadcrumb_control_id("path", "home") &&
            views.focus_region(wb) == WorkbenchRegion::Editor,
        "keyboard entry follows the compound header's visual order");

  views.set_editor_dirty("canvas", true);
  place();
  check(tabs().height > 0 && content.y == area.y + tabs().height,
        "a modified fixed editor exposes its tab state");
  views.set_editor_dirty("canvas", false);
  ViewPaneDescriptor other;
  other.id = other.title = "Other";
  other.default_area = ViewArea::Editor;
  views.register_view(std::move(other));
  place();
  check(tabs().height > 0 && wb.focus_view_header("workbench.editors.0"),
        "multiple editors retain a focusable strip");
  check(views.split_editor("Other", SplitDirection::Right),
        "split the other editor");
  place();
  check(
      tabs().height > 0 &&
          wb.view_header_bounds("workbench.editors.1").height > 0,
      "both sides of a split retain their tab even with a single editor each");
  views.unregister_view("Other");
  place();
  check(tabs().height == 0 && content.height == area.height,
        "closing the split restores the full fixed editor");
  views.register_view(loaded.manifest->view("canvas"));
  place();
  check(tabs().height > 0 && wb.focus_view_header("workbench.editors.0"),
        "without host focus the tab stays reachable");
}

void split_gestures_and_narrow_tab_close() {
  DockReplay p;
  auto &wb = p.wb;
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController views{p.layout, actions, keys};
  views.set_hide_single_editor_tab(true);
  Rect left, right;
  bool visible = false, focused = false, returned = false;
  ViewPaneDescriptor canvas;
  canvas.id = canvas.title = "Canvas";
  canvas.default_area = ViewArea::Editor;
  canvas.fixed_container = true;
  canvas.on_layout = [&](const Rect &box) { left = box; };
  canvas.on_focus = [&] {
    returned = true;
    return true;
  };
  views.register_view(std::move(canvas));
  ViewPaneDescriptor detail;
  detail.id = detail.title = "Detail";
  detail.default_area = ViewArea::Editor;
  detail.open_by_default = false;
  detail.on_layout = [&](const Rect &box) { right = box; };
  detail.on_visibility_changed = [&](bool shown) { visible = shown; };
  detail.on_focus = [&] {
    focused = visible && right.width > 0;
    return focused;
  };
  views.register_view(std::move(detail));
  constexpr Rect area{80, 50, 600, 400};
  check(views.open_editor_beside("Detail", "Canvas", SplitDirection::Right),
        "could not open the side editor");
  views.place_editors(wb, area);
  check(focused && left.x < right.x,
        "a new editor received focus before it had visible content");
  p.press(p.tab("workbench.editors.1", ViewHeaderAction::View, "Detail"));
  check(wb.view_drag_active() && p.hover(right, .9f).width == 0,
        "a non-copyable editor advertised a split of its only tab");
  check(p.hover(left, .5f, .9f).height > 0,
        "the fixed editor refused a drop from another group");
  p.release(left, .5f, .9f);
  views.dispatch(wb);
  views.place_editors(wb, area);
  check(right.y > left.y && right.x == left.x &&
            views.editors().location("Detail") == 1 &&
            wb.view_header_focused("workbench.editors.1"),
        "an edge drop did not rotate the split and keep focus on its tab");

  check(views.open_editor_beside("Detail", "Canvas", SplitDirection::Right),
        "could not restore side-by-side placement");
  views.place_editors(wb, {80, 50, 108, 400});
  const auto close = view_header_id(ViewHeaderAction::EditorClose, "Detail");
  check(wb.open_view_header_overflow("workbench.editors.1") &&
            wb.quick_pick_bounds(close).height > 0,
        "a narrow editor lost its only Close action");
  wb.input_quick_pick({{}, {}, {QuickPickKey::End, QuickPickKey::Accept}});
  views.dispatch(wb);
  views.place_editors(wb, area);
  check(!visible && returned && views.editors().active() == "Canvas" &&
            left.width == area.width && left.height == area.height,
        "closing the narrow editor failed to return focus and space to the canvas");
}

void present_reports_the_open_editor_groups() {
  CanvasHarness h{1, 900, 600};
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController views{layout, actions, keys};
  for (const auto *id : {"Canvas", "Detail"}) {
    ViewPaneDescriptor editor;
    editor.id = editor.title = id;
    editor.default_area = ViewArea::Editor;
    views.register_view(std::move(editor));
  }
  const auto split = [&] {
    views.present(h.workbench(), h.workbench_frame(), WorkbenchInsets{});
    return keys.truthy(ctx_multiple_editor_groups);
  };
  check(!split() && keys.truthy(ctx_editor_has_document),
        "tabs in one group were presented as a split");
  check(views.open_editor_beside("Detail", "Canvas", SplitDirection::Right) &&
            split(),
        "a presented split did not reach the context keys");
  check(views.close_editor("Detail") && !split(),
        "a closed split stayed in the context keys");
}

void docked_editors_share_pixel_edges() {
  CanvasHarness h{1, 1000, 500};
  h.set_size(1000, 500);
  auto &wb = h.workbench();
  wb.set_color_customizations(
      {{"sideBar.border", ThemeColor{20, 110, 210, 1}}});
  ViewLayout layout{{}};
  layout.set_activity_bar_position(ActivityBarPosition::Hidden);
  const auto primary = ViewArea::PrimarySideBar,
             secondary = ViewArea::SecondarySideBar;
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController views{layout, actions, keys};
  Rect left, right, scene;
  const auto add = [&](const char *name, ViewArea area, Rect &body) {
    ViewPaneDescriptor view;
    view.id = view.title = name;
    view.default_area = area;
    view.on_layout = [&body](const Rect &box) { body = box; };
    views.register_view(std::move(view));
  };
  add("Tree", primary, left);
  add("Properties", secondary, right);
  add("One", ViewArea::Editor, scene);
  add("Two", ViewArea::Editor, scene);
  layout.extent(primary).fraction = .1528f;
  layout.extent(secondary).fraction = .1766f;

  const auto place = [&](const Frame &frame) {
    const auto editor = views.present(wb, frame, {}).editor;
    const float bar =
        wb.place_toolbar(editor.x, editor.y, editor.width, {}, "More", true);
    views.place_editors(wb, workbench_view_body(editor, bar));
  };
  const auto draw = [&] { h.frame([&] { place(h.workbench_frame()); }); };
  const auto tab = [&](const char *name) {
    return wb.bounds(view_mount_control_id(
        "workbench.editors.0", view_header_id(ViewHeaderAction::View, name)));
  };
  const auto saved = layout.serialize();
  draw();
  const auto strip = wb.view_header_bounds("workbench.editors.0");
  check(left.width == 152 && right.x == 824 && right.width == 176 &&
            scene.x == 153 && scene.width == 670 && strip.x == scene.x &&
            strip.width == scene.width && strip.y + strip.height == scene.y,
        "the editor texture and tab strip occupy exactly the space between the "
        "two dividers");
  const float tab_width = design_metric(h.body(), "--size-editor-tab");
  const float pad = design_metric(h.body(), "--space-2");
  check(tab("One").x == scene.x && tab("Two").x == left.width + tab_width &&
            wb.bounds(toolbar_overflow_id).x == left.width + pad,
        "the sash counts toward the first control inset only");
  const auto ink = h.theme_color("sideBar.border");
  for (int x : {152, 823})
    for (int y : {1, int(strip.y) + 1, int(scene.y) + 1})
      check(h.pixel(x, y) == ink,
            "a dock divider vanished under the toolbar, tabs or content");
  check(layout.serialize() == saved,
        "pixel placement changed the saved splits");

  wb.input({152.5f, 100, 0, true});
  check(wb.sash_active(), "the visible sidebar divider cannot be dragged");
  wb.input({152.8f, 100, 0, false, true});
  views.dispatch(wb);
  draw();
  check(left.width == 153 && scene.x == 154,
        "a fractional drag started at the rounded content width");
  layout.set_collapsed(primary, true);
  draw();
  check(scene.x == 0 && tab("Two").x == tab_width &&
            wb.bounds(toolbar_overflow_id).x == pad,
        "hiding a dock left a stale inset on the toolbar or tab strip");

  layout.set_sidebar_position(SideBarPosition::Right);
  Frame frame{800, 400, 1.2f, 1.25f};
  wb.update(frame, {});
  place(frame);
  const auto px = [&](float value) {
    return std::round(value * frame.framebuffer_scale);
  };
  check(px(right.width) == 176 && px(scene.x) == 178 &&
            px(scene.width) == 822 &&
            px(wb.view_header_bounds("workbench.editors.0").width) == 822,
        "a swapped sidebar at fractional DPI and zoom did not reserve one "
        "rounded stroke");
  layout.set_collapsed(secondary, true);
  place(frame);
  check(scene.x == 0 && scene.width == frame.width,
        "hidden sidebars left divider space in the editor");
}

void native_host_surfaces_are_isolated() {
  using test_hosts::Profile;
  struct Client : test_hosts::Host {
    using Host::Host;
    WorkbenchController views{layout, actions, keys, nullptr,
                              test_hosts::tools};
    std::shared_ptr<const ColorTheme> theme =
        std::make_shared<const ColorTheme>(resolve_ui_config_theme(config));
    bool compact = false;
  };
  Client writer{Profile::Writer}, reader{Profile::Reader};

  // RmlUi has one runtime owner. Keep both hosts live and alternate them on the
  // same retained mounts.
  CanvasHarness h{1, 1200, 540};
  auto &wb = h.workbench();
  const auto command = [](std::string_view id) {
    return view_header_id(ViewHeaderAction::Command, id);
  };
  const auto draw = [&](Client &host, std::initializer_list<const char *> order,
                        const char *label, bool can_copy) {
    auto frame = h.workbench_frame();
    frame.scale = static_cast<float>(
        std::get<double>(host.settings.value(scale_setting)));
    frame.appearance.text_size = ui_text_scale(host.settings);
    frame.appearance.compact = host.compact;
    wb.set_color_theme(host.theme);
    wb.update(frame, {});
    host.views.present(wb, frame, {});
    h.context().Update();
    wb.render(frame.width, frame.height, h.context());

    const auto panel = wb.view_header_bounds();
    check(panel.width > 0 && panel.height > 0, "host panel mounted");
    expect("painted panel background", h.theme_color("panel.background"),
           h.pixel(int(panel.x + panel.width / 2),
                   int(panel.y + panel.height / 2)));
    float right = panel.x;
    for (const auto *id : order) {
      const auto box = wb.bounds(command(id));
      check(box.width > 0 && box.height > 0 && box.x >= right &&
                box.x + box.width <= panel.x + panel.width,
            "panel tools occupy distinct hit targets in contribution order");
      right = box.x + box.width;
    }
    auto *context = Rml::GetContext("rmlui-visual-workbench");
    auto *doc = context ? context->GetDocument("workspace") : nullptr;
    auto *open = doc ? doc->GetElementById(command("open")) : nullptr;
    auto *copy = doc ? doc->GetElementById(command("copy")) : nullptr;
    check(open && open->GetInnerRML() == label, "host-specific action title");
    check(copy && copy->HasAttribute("disabled") == !can_copy,
          "host-specific enabled state");
    return copy->GetComputedValues().font_size();
  };
  const auto click = [&](Client &host, const char *id) {
    const auto target = wb.bounds(command(id));
    Input pointer;
    pointer.x = target.x + target.width / 2;
    pointer.y = target.y + target.height / 2;
    for (const bool down : {true, false}) {
      pointer.down = down;
      pointer.up = !down;
      host.views.input(wb, pointer);
    }
    host.views.dispatch(wb);
  };
  const auto show_reader = [&] {
    const auto font =
        draw(reader, {"copy", "open", "share"}, "Open book", false);
    const auto primary = wb.view_header_bounds("primary"),
               secondary = wb.view_header_bounds("secondary");
    check(primary.width > 0 && secondary.width > 0 &&
              secondary.x + secondary.width <= primary.x &&
              wb.view_header_bounds().y < primary.y,
          "reader shows right sidebar below top panel");
    check(wb.theme_type() == ColorThemeType::Light &&
              wb.bounds(command("save")).width == 0,
          "reader shows light theme without writer-only tool");
    return font;
  };

  const auto writer_font =
      draw(writer, {"save", "open", "copy"}, "Open draft", true);
  const auto primary = wb.view_header_bounds("primary"),
             secondary = wb.view_header_bounds("secondary");
  check(primary.width > 0 && secondary.width > 0 &&
            primary.x + primary.width <= secondary.x &&
            wb.view_header_bounds().y > primary.y,
        "writer shows left sidebar above bottom panel");
  check(wb.theme_type() == ColorThemeType::Dark &&
            wb.bounds(command("share")).width == 0,
        "writer shows dark theme without reader-only tool");
  click(writer, "copy");
  const auto reader_font = show_reader();
  check(reader_font > writer_font * 1.25f,
        "reader text enlargement applies in addition to zoom");
  const auto reader_open = wb.bounds(command("open"));
  click(reader, "copy");
  click(reader, "open");
  expect("disabled reader action and reader dispatch",
         std::vector<std::string>{"open"}, reader.invoked);
  expect("writer dispatch", std::vector<std::string>{"copy"}, writer.invoked);

  expect("writer font after reader", writer_font,
         draw(writer, {"save", "open", "copy"}, "Open draft", true));
  const float height = wb.view_header_bounds().height;
  writer.keys.set("showExtra", false);
  writer.layout.set_collapsed(ViewArea::PrimarySideBar, true);
  writer.compact = true;
  check(wb.reload(), "rebuild writer chrome");
  draw(writer, {"open", "copy"}, "Open draft", true);
  check(wb.view_header_bounds("primary").width == 0 &&
            wb.view_header_bounds("secondary").width > 0 &&
            wb.view_header_bounds().height < height &&
            wb.bounds(command("save")).width == 0,
        "rebuilt writer applies compact density, sidebar collapse and hidden "
        "action");
  click(writer, "open");
  expect("rebuilt writer dispatch", std::vector<std::string>{"copy", "open"},
         writer.invoked);
  expect("reader font after writer rebuild", reader_font, show_reader());
  expect("reader hit target after writer rebuild", reader_open.x,
         wb.bounds(command("open")).x);
  expect("writer did not dispatch to reader", std::vector<std::string>{"open"},
         reader.invoked);
}

void controller_dispatches_activity_panels_and_preserves_unhandled_commands() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout({
      {"v1", ViewArea::PrimarySideBar, true, "View One"},
      {"v2", ViewArea::PrimarySideBar, true, "View Two"},
  });
  layout.add_container("c1", ViewArea::PrimarySideBar, "First");
  layout.add_container("c2", ViewArea::PrimarySideBar, "Second");
  layout.move_view("v1", "c1", 0);
  layout.move_view("v2", "c2", 0);

  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container(
      {"c1", "First", "$(search)", ViewArea::PrimarySideBar, {}, false, true});
  controller.register_container(
      {"c2", "Second", "$(layers)", ViewArea::PrimarySideBar, {}, false, true});
  controller.set_container_badge("c2", "3", true);

  controller.present(wb, h.workbench_frame(), WorkbenchInsets{});
  const auto second_box = wb.bounds("c2");
  check(second_box.width > 0 && second_box.height > 0,
        "second activity destination placed");

  // Click c2 to switch active container to c2, then click c2 again to collapse
  // sidebar.
  wb.input({second_box.x + second_box.width / 2,
            second_box.y + second_box.height / 2, 0, true},
           &layout);
  wb.input({second_box.x + second_box.width / 2,
            second_box.y + second_box.height / 2, 0, false, true},
           &layout);
  controller.dispatch(wb);
  check(layout.selected_container(ViewArea::PrimarySideBar) == "c2" &&
            !layout.collapsed(ViewArea::PrimarySideBar),
        "clicking second activity button selects c2");
  check(controller.take_unhandled_commands().empty(),
        "activity activation is consumed by controller");

  controller.present(wb, h.workbench_frame(), WorkbenchInsets{});
  wb.input({second_box.x + second_box.width / 2,
            second_box.y + second_box.height / 2, 0, true},
           &layout);
  wb.input({second_box.x + second_box.width / 2,
            second_box.y + second_box.height / 2, 0, false, true},
           &layout);
  controller.dispatch(wb);
  check(layout.collapsed(ViewArea::PrimarySideBar),
        "clicking active activity button collapses PrimarySideBar");
  check(controller.take_unhandled_commands().empty(),
        "activity collapse is consumed cleanly");
}

void tool_help_stays_out_of_compact_captions() {
  const auto loaded = load_workbench_manifest_json(R"({
    "ui":{"schemaVersion":1,"contributions":{"actions":[
      {"id":"fit","title":"Fit","category":"View","shortcut":"Ctrl+0"}
    ]}},
    "layout":{"layoutControls":[],"toolHelp":{
      "fit":"Frame <all> objects & links","files":"Browse project files"
    }}
  })");
  check(loaded.manifest.has_value(), loaded.error.c_str());
  WorkbenchRegistration registration{*loaded.manifest};
  Options options;
  registration.configure(options);
  CanvasHarness h{1, 640, 400, std::move(options)};
  auto &wb = h.workbench();
  wb.set_activity({{"files", "Files", "$(folder)", true}});
  wb.set_activity_compact(true);
  wb.place_rail(0, 0, 400);
  check(wb.focus_section(Section::Activity), "Compact rail receives focus");
  wb.input({-1, -1});
  AccessibilityFrame rail;
  wb.describe_accessibility(rail);
  check(parity::semantics::node(rail, AccessibleRole::Tab, "Files").help ==
                "Files\nBrowse project files" &&
            parity::semantics::node(rail, AccessibleRole::Text,
                                    "Files\nBrowse project files")
                    .id == "tooltip",
        "Keyboard help explains the icon without renaming its destination");
  wb.clear_focus();
  std::vector<ActionBarItem> items{{"fit", "Fit all", "$(search)", "", true,
                                    false, false, ToolbarRole::Command}};
  wb.place_action_bar("view", {80, 50, 320, 40}, items);
  const auto button = wb.bounds("action-bar:view:fit");
  wb.input({button.x + button.width / 2, button.y + button.height / 2});
  AccessibilityFrame frame;
  wb.describe_accessibility(frame);
  const auto &fit =
      parity::semantics::node(frame, AccessibleRole::Button, "Fit all");
  check(fit.help == "Fit all (Ctrl+0)\nFrame <all> objects & links" &&
            parity::semantics::node(frame, AccessibleRole::Text, fit.help).id ==
                "tooltip",
        "The tooltip combines the live label, binding and literal help");
  items.front().enabled = false;
  items.front().disabled_reason = "No objects";
  wb.place_action_bar("view", {80, 50, 320, 40}, items);
  AccessibilityFrame disabled;
  wb.describe_accessibility(disabled);
  check(parity::semantics::node(disabled, AccessibleRole::Button, "Fit all")
                .help == "Fit all · No objects",
        "A current disabled reason takes priority over default help");
}

void floating_action_bar_with_labels() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  std::vector<ActionBarItem> items = {
      {"fit", "Fit", "$(search)", "", true, false, true},
      {"link", "Connect", "$(layers)", "", true, true, true},
  };
  const float h1 = wb.place_action_bar("hud", {24, 520, 220, 28}, items, true);
  check(h1 > 0.f, "Floating labeled action bar laid out non-zero height");
  const Rect fit_btn = wb.bounds("action-bar:hud:fit");
  check(fit_btn.width > 30.f,
        "Icon+label action button expands wider than icon-only");
  wb.input({fit_btn.x + fit_btn.width * 0.5f, fit_btn.y + fit_btn.height * 0.5f,
            0, true},
           nullptr);
  wb.input({fit_btn.x + fit_btn.width * 0.5f, fit_btn.y + fit_btn.height * 0.5f,
            0, false, true},
           nullptr);
  const auto cmds = wb.take_action_bar_commands("hud");
  check(cmds.size() == 1u && cmds.front() == "fit",
        "Clicking floating action bar dispatches command");

  // Verify strict zero-overflow inside a narrow slot (overflowing buttons are
  // hidden cleanly).
  std::vector<ActionBarItem> many = {
      {"b1", "One", "$(search)", "", true, false, true},
      {"b2", "Two", "$(layers)", "", true, false, true},
      {"b3", "Three", "$(search)", "", true, false, true},
      {"b4", "Four", "$(layers)", "", true, false, true},
      {"b5", "Five", "$(search)", "", true, false, true},
      {"b6", "Six", "$(layers)", "", true, false, true},
  };
  const Rect narrow{40.f, 80.f, 110.f, 28.f};
  wb.place_action_bar("narrow_hud", narrow, many, true, true);
  for (const auto &item : many) {
    const Rect br = wb.bounds("action-bar:narrow_hud:" + item.id);
    check(br.width <= 0.f || br.x + br.width <= narrow.x + narrow.width + 1.f,
          "No visible action bar button may bleed past slot right edge");
  }
  check(h.log.empty(), "Floating action bar logged no RmlUi errors");
}

} // namespace

int main() {
  return run_cases("workbench_views_dock_test.cpp", {
          {"native group drag and tab seam",
           native_group_tabs_insert_by_id_not_by_area},
          {"native title, tab and rail drag",
           native_headings_and_legacy_tabs_share_rail_order},
          {"controller queued dock input",
           controller_revalidates_queued_dock_input},
          {"native drag invalidation",
           native_drag_invalidations_do_not_fall_through},
          {"native stack drag",
           native_stack_drag_keeps_selection_until_dispatch},
          {"single fixed editor slot", fixed_editor_uses_its_full_slot},
          {"split gestures and narrow tab close", split_gestures_and_narrow_tab_close},
          {"presented editor groups", present_reports_the_open_editor_groups},
          {"docked editor pixel edges", docked_editors_share_pixel_edges},
          {"native host surface isolation", native_host_surfaces_are_isolated},
          {"controller activity switching and badges",
           controller_dispatches_activity_panels_and_preserves_unhandled_commands},
          {"compact tool help", tool_help_stays_out_of_compact_captions},
          {"floating action bar with labels", floating_action_bar_with_labels},
  });
}
