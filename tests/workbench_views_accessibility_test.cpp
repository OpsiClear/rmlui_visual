#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/table_pane.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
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

void announcements_reach_screen_readers() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  const auto spoken = [&](AccessibilityFrame frame = {}) {
    wb.describe_accessibility(frame);
    std::vector<AccessibleControl> found;
    for (const auto &control : frame.controls)
      if (control.live && control.id.rfind("announcement/", 0) == 0)
        found.push_back(control);
    check(found.size() < 2, "a frame carries one announcement");
    return found.empty()
               ? AccessibleControl{"", "", "", AccessibleRole::Text, {}}
               : found.front();
  };
  wb.announce({});
  check(spoken().id.empty(), "nothing is announced without a text");
  wb.announce("All notes removed");
  const auto first = spoken();
  check(first.name == "All notes removed" && first.parent.empty(),
        "an announcement is a live control of the window");
  wb.announce({});
  check(spoken().id == first.id,
        "a host can pass on an empty text in every frame");

  AccessibilityFrame dialog;
  dialog.modal = true;
  dialog.controls.emplace_back("dialog", "", "Close?", AccessibleRole::Dialog,
                               Rect{0, 0, 200, 100});
  check(spoken(dialog).parent == "dialog",
        "it stays within the host's modal, where alone it is read");
  wb.open_quick_pick({"Run a command", "No results"});
  wb.place_quick_pick({{"plant", "Plant a row"}}, {0, 0, 640, 480});
  check(spoken().id == first.id && !spoken().parent.empty(),
        "an open picker does not hide it");

  wb.announce("Saved");
  check(spoken().name == "All notes removed\nSaved",
        "texts of one frame are read together");
  wb.publish_accessibility();
  check(spoken().id.empty(), "nobody who connects later hears old news");
  wb.announce("All notes removed");
  check(spoken().name == first.name && spoken().id != first.id,
        "the same text is announced again");
}

void closing_parts_give_the_keyboard_to_the_editor() {
  CanvasHarness h{1, 1000, 600};
  auto &wb = h.workbench();
  constexpr auto primary = ViewArea::PrimarySideBar, panel = ViewArea::Panel;
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController controller{layout, actions, keys};
  int focused = 0;
  ViewPaneDescriptor canvas;
  canvas.id = canvas.title = "canvas";
  canvas.default_area = ViewArea::Editor;
  canvas.on_focus = [&] {
    ++focused;
    return true;
  };
  controller.register_view(std::move(canvas));
  ViewPaneDescriptor files;
  files.id = files.title = "files";
  files.default_area = primary;
  files.collection = [rows = std::make_shared<const CollectionSnapshot>(
                          CollectionSnapshot{"files",
                                             "Files",
                                             CollectionState::Ready,
                                             {},
                                             {{"one", "One"}}})] {
    return rows;
  };
  controller.register_view(std::move(files));
  TablePane table(wb, [](auto &&...) {}, {});
  table.update(mounted_records());
  ViewPaneDescriptor records;
  records.id = records.title = "records";
  records.default_area = panel;
  records.on_layout = [&](const Rect &box) { table.place(box); };
  records.on_visibility_changed = [&](bool shown) { table.set_visible(shown); };
  records.on_focus = [&] {
    table.focus();
    return true;
  };
  controller.register_view(std::move(records));
  const auto present = [&] {
    h.frame([&] {
      const auto geometry =
          controller.present(wb, h.workbench_frame(), WorkbenchInsets{});
      controller.place_editors(wb, geometry.editor);
    });
  };
  // Whether the change makes the editor take the keyboard.
  const auto handed = [&](auto &&change) {
    const int before = focused;
    change();
    present();
    present();
    return focused == before + 1 && !wb.holds_keyboard();
  };
  layout.set_collapsed(primary, false);
  layout.set_collapsed(panel, false);
  present();

  const auto toggle = [&](ViewArea area) {
    check(controller.toggle_area(area), "the part opens or closes");
  };
  check(wb.focus_collection("files") && handed([&] { toggle(primary); }),
        "a closing side bar gives the editor the keyboard of its list");
  check(!handed([&] { toggle(primary); }), "opening a part takes nothing");
  table.focus();
  check(wb.holds_keyboard() && !wb.keyboard_active() &&
            handed([&] { toggle(panel); }),
        "a closing panel gives the editor the keyboard of a mounted pane");
  toggle(panel);
  present();

  const auto zen = [&] {
    check(controller.zen_mode() ? controller.exit_zen_mode()
                                : controller.enter_zen_mode(),
          "Zen Mode starts or ends");
  };
  check(wb.focus_collection("files") && handed(zen) && !handed(zen) &&
            wb.collection_focused("files"),
        "Zen Mode hands over the keyboard of a list and gives it back");
  table.focus();
  check(handed(zen) && !handed(zen) && table.keyboard_active(),
        "it does so for a mounted pane as well");
  const auto tools = [&] {
    wb.place_action_bar("tools", {400, 20, 200, 30}, {{"fit", "Fit"}});
  };
  tools();
  check(wb.focus_control("action-bar:tools:fit") && !handed(zen) &&
            !handed(zen) && wb.focused_control() == "action-bar:tools:fit",
        "a control that Zen Mode leaves in place keeps the keyboard");

  check(wb.focus_collection("files") && !handed([&] { toggle(panel); }) &&
            wb.collection_focused("files"),
        "a part without the keyboard closes without moving it");
  wb.clear_focus();
  check(!handed([&] { toggle(primary); }),
        "the host's content keeps a keyboard that it has already");
  toggle(primary);
  toggle(panel);
  layout.extent(panel).maximized = true;
  present();
  check(wb.focus_collection("files") && !handed([&] { toggle(primary); }) &&
            table.keyboard_active(),
        "a maximized panel takes over instead of the editors that it covers");
  layout.extent(panel).maximized = false;
  toggle(primary);
  present();

  const auto dock = [&](ViewArea area) {
    check(controller.dock_container(layout.container("files"), area),
          "the view moves");
  };
  check(wb.focus_collection("files") && !handed([&] { dock(panel); }) &&
            wb.collection_focused("files"),
        "a view that moves keeps the keyboard of its list");
  dock(primary);
  present();
  check(wb.focus_view_header(controller.region(primary).mount()) &&
            controller.focused_view(wb) == "files" &&
            !handed([&] { dock(panel); }) &&
            controller.focused_view(wb) == "files",
        "and that of its header");
}

void activity_icons_lead_into_the_view_they_open() {
  CanvasHarness h{1, 1000, 600};
  auto &wb = h.workbench();
  constexpr auto primary = ViewArea::PrimarySideBar;
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController controller{layout, actions, keys};
  controller.register_layout_actions("menubar.view", "palette");
  for (const std::string id : {"files", "map", "series", "notes"})
    controller.register_container(
        {id, id, "$(folder)", primary, {}, id == "series"});
  int focused = 0;
  const auto add = [&](std::string id, std::string container) {
    ViewPaneDescriptor view;
    view.id = view.title = id;
    view.container = container;
    if (id == "canvas")
      view.on_focus = [&] {
        ++focused;
        return true;
      };
    else if (id != "text")
      view.collection =
          [rows = std::make_shared<const CollectionSnapshot>(
               CollectionSnapshot{id,
                                  id,
                                  CollectionState::Ready,
                                  {},
                                  {{"one", "One"}, {"two", "Two"}}})] {
            return rows;
          };
    controller.register_view(std::move(view));
  };
  add("tree", "files");
  add("canvas", "map");
  add("runs", "series");
  add("facts", "series");
  add("text", "notes");
  const auto present = [&] {
    h.frame([&] {
      const auto geometry =
          controller.present(wb, h.workbench_frame(), WorkbenchInsets{});
      controller.place_editors(wb, geometry.editor);
    });
  };
  const auto input = [&](const Input &event) {
    controller.input(wb, event);
    controller.dispatch(wb);
    present();
  };
  const auto click = [&](std::string_view control) {
    const auto box = wb.bounds(control);
    check(box.width > 0, "the icon is in view");
    const float x = box.x + box.width / 2, y = box.y + box.height / 2;
    input({x, y, 0, true});
    input({x, y, 0, false, true});
  };
  const auto move = [&](CollectionNavigation step) {
    Input key{-1, -1};
    key.collection_navigation = step;
    input(key);
  };
  const auto enter = [&] {
    Input key{-1, -1};
    key.enter = true;
    input(key);
  };
  const auto current = [&](std::string_view view, std::string_view row) {
    return wb.focused_control() == collection_control_id(view, row, view);
  };
  present();

  click("map");
  check(focused == 1 && !wb.keyboard_active(),
        "a click leads into the host's own content");
  click("files");
  check(current("tree", "one"), "and to the current row of a list");
  move(CollectionNavigation::Next);
  click("series");
  check(current("runs", "one"), "a stacked list comes before its header");
  click("files");
  check(current("tree", "two"), "a list keeps its current row");

  click("files");
  check(layout.collapsed(primary) && wb.focused_control() == "files",
        "a click that closes the side bar stays on the icon");
  enter();
  check(!layout.collapsed(primary) && current("tree", "two"),
        "Enter leads into the view as well");
  check(wb.focus_section(Section::Activity), "the icons take the keyboard");
  move(CollectionNavigation::Next);
  check(wb.focused_control() == "map" &&
            layout.selected_container(primary) == "files" && focused == 1,
        "an arrow key only moves along the icons");

  click("notes");
  check(wb.view_header_focused(controller.region(primary).mount()),
        "a view without content of its own leads to its header");

  controller.set_horizontal_activity_bar_mode(
      HorizontalActivityBarMode::InlineHeader);
  check(actions.invoke("workbench.activityBar.top"), "the icons move up");
  present();
  const auto icon = [&](std::string_view container) {
    return view_mount_control_id(
        controller.region(primary).mount(),
        view_header_id(ViewHeaderAction::Container, container));
  };
  click(icon("files"));
  check(current("tree", "two"), "an icon in the header leads there as well");
  check(wb.focus_control(icon("files")), "the icon takes the keyboard");
  move(CollectionNavigation::Next);
  check(wb.focused_control() == icon("map") && focused == 1,
        "an arrow key only moves along these icons");
  enter();
  check(focused == 2 && !wb.keyboard_active(),
        "Enter on one leads into its view");
  layout.set_view_collapsed("runs", true);
  layout.set_view_collapsed("facts", true);
  click(icon("series"));
  check(controller.focused_view(wb) == "runs" && !wb.collection_focused(),
        "a collapsed view leads to its header");
}

void f6_reaches_the_content_between_two_rounds() {
  CanvasHarness h{1, 1000, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService keys;
  WorkbenchController controller{layout, actions, keys};
  for (const auto &[id, area] :
       {std::pair{"canvas", ViewArea::Editor},
        std::pair{"files", ViewArea::PrimarySideBar},
        std::pair{"facts", ViewArea::SecondarySideBar},
        std::pair{"log", ViewArea::Panel}}) {
    ViewPaneDescriptor view;
    view.id = view.title = id;
    view.default_area = area;
    controller.register_view(std::move(view));
  }
  const auto present = [&] {
    h.frame([&] {
      const auto geometry =
          controller.present(wb, h.workbench_frame(), WorkbenchInsets{});
      controller.place_editors(wb, geometry.editor);
    });
  };
  auto *window = glfwGetCurrentContext();
  GlfwInputOptions options;
  options.controller = &controller;
  GlfwInput router(window, wb, h.context(), std::move(options));
  const auto key = glfwSetKeyCallback(window, nullptr);
  glfwSetKeyCallback(window, key);
  present();
  using Region = WorkbenchRegion;
  const std::vector<Region> parts{Region::ActivityBar, Region::PrimarySideBar,
                                  Region::Editor, Region::SecondarySideBar,
                                  Region::Panel};
  for (const int mods : {0, GLFW_MOD_SHIFT}) {
    // The content comes first and last, so two rounds have it in between.
    std::vector<Region> expected;
    for (int round = 0; round < 2; ++round) {
      if (mods)
        expected.insert(expected.end(), parts.rbegin(), parts.rend());
      else
        expected.insert(expected.end(), parts.begin(), parts.end());
      expected.push_back(Region::None);
    }
    std::vector<Region> visited;
    for (std::size_t i = 0; i < expected.size(); ++i) {
      key(window, GLFW_KEY_F6, 0, GLFW_PRESS, mods);
      key(window, GLFW_KEY_F6, 0, GLFW_RELEASE, mods);
      present();
      visited.push_back(controller.focus_region(wb));
    }
    check(visited == expected,
          "F6 visits every part once and then gives the content a turn");
  }
}

void retained_assistant_survives_reload_and_routes_input() {
  CanvasHarness h{1, 1080, 840};
  auto &wb = h.workbench();
  const auto pixels = h.workbench_frame();
  auto frame = pixels;
  std::vector<AgentCommand> commands;
  AgentPane pane(
      wb, [&](const AgentCommand &request) { commands.push_back(request); });
  AgentSnapshot snapshot;
  snapshot.providers = {
      {"codex", "Codex"}, {"second", "Second"}, {"other", "Other"}};
  const Rect bounds{140, 36, 370, 320};
  pane.set_visible(true);
  pane.place(bounds);
  pane.update(snapshot);
  const auto draw = [&] {
    wb.render(pixels.width, pixels.height);
    AccessibilityFrame tree;
    wb.describe_accessibility(tree);
    return tree;
  };
  const auto click = [&](const Rect &box, bool inside = true) {
    QuickPickInput event;
    event.pointer = {box.x + box.width / 2, box.y + box.height / 2, 0, true};
    check(pane.input(event) == inside,
          "the pane claims only presses over its controls and open options");
    event.pointer.down = false;
    event.pointer.up = true;
    check(pane.input(event) == inside, "the same surface owns the release");
  };
  using parity::semantics::node;
  glClearColor(1, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  const auto underlay = h.pixel(80, 180);
  auto tree = draw();
  expect("retained pane does not clear host content", underlay,
         h.pixel(80, 180));
  expect("retained pane background", h.theme_color("sideBar.background"),
         h.pixel(142, 38));
  const auto send = node(tree, AccessibleRole::Button, "Send message (Enter)");
  check(send.bounds.width >= 24 && send.bounds.width == send.bounds.height,
        "the send icon keeps a full square target without a caption");
  QuickPickInput hover;
  hover.pointer = {send.bounds.x + send.bounds.width / 2,
                   send.bounds.y + send.bounds.height / 2};
  pane.input(hover);
  expect("a disabled send icon explains its shortcut on hover", send.name,
         node(draw(), AccessibleRole::Text, send.name).name);
  pane.input({{-1, -1}});
  wb.set_focus_origin(FocusOrigin::Keyboard);
  const auto &create = node(tree, AccessibleRole::Button, "New conversation");
  check(pane.accessibility_request({AccessibleAction::Focus, create.id, {}}),
        "keyboard focus can enter the assistant tools");
  expect("a focused tool shows the same workbench help", create.name,
         node(draw(), AccessibleRole::Text, create.name).name);
  click(node(tree, AccessibleRole::Edit, "Message the assistant").bounds);
  pane.input({{}, U"replace me"});
  QuickPickInput select_all{{}, {}, {QuickPickKey::A}};
  select_all.pointer.ctrl = true;
  pane.input(select_all);
  pane.input({{}, U"first line"});
  QuickPickInput newline{{}, {}, {QuickPickKey::Accept}};
  newline.pointer.shift = true;
  pane.input(newline);
  pane.input({{}, U"second"});
  check(pane.keyboard_active() && pane.caret() && !wb.keyboard_active() &&
            commands.empty(),
        "Shift+Enter edits the focused draft without dispatching or activating "
        "chrome");

  check(wb.reload(), "reload while editing");
  frame.light = true;
  frame.framebuffer_scale = 2;
  frame.width /= 2;
  frame.height /= 2;
  wb.update(frame, {});
  pane.place(bounds, frame.framebuffer_scale);
  tree = draw();
  expect("retained pane follows light theme and scale",
         h.theme_color("sideBar.background"), h.pixel(284, 76));
  const auto &edit = node(tree, AccessibleRole::Edit, "Message the assistant");
  check(tree.focused == edit.id && edit.value == "first line\nsecond",
        "reload preserves pane focus and draft");
  click(node(tree, AccessibleRole::CheckBox, "Include the current selection")
            .bounds);
  pane.focus();
  pane.input({{}, U" line", {QuickPickKey::Accept}});
  check(commands.size() == 1 && commands.front().op == "send" &&
            commands.front().selection &&
            commands.front().text == "first line\nsecond line",
        "scaled pointer and Enter submit the complete draft once");

  click(node(tree, AccessibleRole::List, "Provider").bounds);
  tree = draw();
  click(node(tree, AccessibleRole::ListItem, "Other").bounds);
  check(commands.size() == 2 && commands.back().op == "configure" &&
            commands.back().provider == "other",
        "the mounted provider dropdown receives real pointer input");
  pane.focus();
  pane.input({{}, U"draft"});
  wb.open_quick_pick({"Search", "No results"});
  pane.input({{}, {}, {QuickPickKey::Accept}});
  check(!pane.keyboard_active() && !pane.caret() && commands.size() == 2,
        "Quick Pick owns modal input");
  wb.close_quick_pick();
  pane.focus();
  click({80, 180, 1, 1}, false);
  check(!pane.keyboard_active(),
        "an outside press returns keyboard ownership to the host");
  pane.set_visible(false);
  tree = draw();
  check(std::none_of(tree.controls.begin(), tree.controls.end(),
                     [](const auto &item) {
                       return item.name == "Message the assistant";
                     }),
        "hiding the Assistant also removes it from the accessibility tree");
}

void assistant_permissions_follow_live_registrations() {
  CanvasHarness h{1, 680, 640};
  h.add_content_sheet(workbench_views_stylesheet);
  std::vector<AgentCommand> commands;
  AgentPane pane(h.body(), [&](const AgentCommand &request) {
    commands.push_back(request);
  });
  AgentSnapshot snapshot;
  snapshot.tools = {
      {"route", "run_command", "Run an application command", "builtin",
       "default", "ask", true},
      {"py-17", "measure_region", std::string(400, 'x'), "python", "default",
       "ask"},
  };
  for (int i = 0; i < 20; ++i)
    snapshot.messages.push_back({"user", std::to_string(i)});
  const Rect bounds{60, 40, 246, 420};
  pane.place(bounds);
  pane.set_visible(true);
  AccessibilityFrame tree;
  const auto draw = [&] {
    h.frame();
    tree = {};
    pane.describe_accessibility(tree, 1);
  };
  const auto publish = [&] {
    ++snapshot.revision;
    pane.update(snapshot);
    draw();
  };
  using Role = AccessibleRole;
  using Action = AccessibleAction;
  using parity::semantics::node;
  using parity::semantics::visible;
  const auto has = [&](const char *name) {
    return std::any_of(tree.controls.begin(), tree.controls.end(),
                       [&](const auto &item) { return item.name == name; });
  };
  const auto click = [&](Role role, const char *name) {
    const auto box = node(tree, role, name).bounds;
    h.context().ProcessMouseMove(int(box.x + box.width / 2),
                                 int(box.y + box.height / 2), 0);
    h.context().ProcessMouseButtonDown(0, 0);
    h.context().ProcessMouseButtonUp(0, 0);
    draw();
  };
  const auto key = [&](Rml::Input::KeyIdentifier code) {
    h.context().ProcessKeyDown(code, 0);
    h.context().ProcessKeyUp(code, 0);
    draw();
  };

  publish();
  pane.focus();
  h.context().ProcessTextInput("keep this draft");
  draw();
  click(Role::CheckBox, "Include the current selection");
  auto &history = visible(h.body(), ".rv-agent-log");
  history.SetScrollTop(32);
  const auto top = history.GetScrollTop();
  click(Role::Button, "Tool permissions");
  check(!has("Message the assistant") &&
            tree.focused == node(tree, Role::List, "Tool access").id &&
            node(tree, Role::List, "Tool access").value == "Standard",
        "settings replace the chat and focus tool access");
  const auto &defaults = node(tree, Role::Button, "Reset permissions");
  check(!defaults.enabled &&
            !pane.accessibility_request({Action::Invoke, defaults.id, {}}),
        "standard access with no overrides cannot dispatch a no-op reset");
  click(Role::List, "Permission");
  check(has("Block") && !has("Allow for session"),
        "dispatch tools cannot be granted session access");
  key(Rml::Input::KI_ESCAPE);
  check(!has("Block") && has("Back to chat"), "Escape closes just the picker");
  click(Role::List, "Tool");
  click(Role::ListItem, "measure_region");
  check(has("Python · measure_region") &&
            node(tree, Role::List, "Tool").value == "measure_region" &&
            commands.empty(),
        "choosing a registration displays its origin without changing policy");
  auto &description = visible(h.body(), ".rv-agent-description");
  check(description.GetScrollHeight() > description.GetClientHeight() &&
            description.GetScrollWidth() <= description.GetClientWidth() + 1,
        "a long unbroken description scrolls vertically");
  key(Rml::Input::KI_TAB);
  key(Rml::Input::KI_DOWN);
  check(description.GetScrollTop() > 0,
        "keyboard users can read the full tool description");
  key(Rml::Input::KI_TAB);
  check(tree.focused == node(tree, Role::List, "Permission").id,
        "Tab reaches the inspected tool's permission");
  key(Rml::Input::KI_DOWN);
  key(Rml::Input::KI_DOWN);
  key(Rml::Input::KI_DOWN);
  check(commands.empty(),
        "navigating past Allow to Block does not grant access");
  key(Rml::Input::KI_RETURN);
  check(commands.size() == 1 && commands.back().op == "permission" &&
            commands.back().tool == "py-17" && commands.back().rule == "deny",
        "Enter commits the rule by registration id");
  snapshot.tools[1].rule = snapshot.tools[1].effective = "deny";
  publish();
  check(has("Effective: Blocked") &&
            node(tree, Role::Button, "Reset permissions").enabled,
        "the host's effective rule is announced and can be reset even under "
        "Standard");
  click(Role::List, "Tool access");
  click(Role::ListItem, "Ask every time");
  check(commands.size() == 2 && commands.back().op == "access" &&
            commands.back().access == "ask",
        "the mode picker sends an access change");
  snapshot.access = "ask";
  publish();
  click(Role::List, "Permission");
  const auto stale = node(tree, Role::ListItem, "Allow for session").id;
  snapshot.tools[1] = {"remote-2", "measure_region", "Measure a region",
                       "remote",   "default",        "ask"};
  publish();
  check(!has("Permission") &&
            !pane.accessibility_request({Action::Select, stale, {}}),
        "a replacement with the same name cannot inherit a pending edit");
  click(Role::List, "Tool");
  click(Role::ListItem, "measure_region");
  click(Role::List, "Permission");
  check(has("Remote SDK · measure_region") &&
            !pane.accessibility_request({Action::Select, stale, {}}) &&
            pane.accessibility_request(
                {Action::Select,
                 node(tree, Role::ListItem, "Allow for session").id,
                 {}}) &&
            commands.size() == 3 && commands.back().tool == "remote-2" &&
            commands.back().rule == "allow",
        "assistive changes apply only to the newly chosen registration");
  snapshot.tools[1].rule = "allow";
  publish();
  check(has("Effective: Ask every time") &&
            node(tree, Role::List, "Permission").value == "Allow for session",
        "a restrictive mode leaves the stored rule visible");
  const auto reset = node(tree, Role::Button, "Reset permissions").id;
  pane.place({60, 40, 212, 138});
  draw();
  check(pane.accessibility_request({Action::Focus, reset, {}}),
        "offscreen settings can receive focus");
  draw();
  auto &panel = visible(h.body(), ".rv-agent-content");
  check(panel.GetScrollTop() > 0 &&
            panel.GetScrollWidth() <= panel.GetClientWidth() + 1,
        "short, narrow settings scroll to focused controls without horizontal "
        "clipping");
  click(Role::Button, "Reset permissions");
  check(commands.size() == 4 && commands.back().op == "resetPermissions",
        "reset restores all session defaults");
  pane.place(bounds);
  snapshot.phase = "running";
  snapshot.access = "standard";
  snapshot.tools[1].rule = "default";
  publish();
  check(!node(tree, Role::List, "Tool access").enabled &&
            !node(tree, Role::List, "Permission").enabled &&
            node(tree, Role::List, "Tool").enabled &&
            !pane.accessibility_request({Action::Invoke, reset, {}}),
        "the catalog remains inspectable but not editable while running");
  key(Rml::Input::KI_ESCAPE);
  check(
      tree.focused == node(tree, Role::Button, "Tool permissions").id &&
          commands.size() == 4 &&
          node(tree, Role::Edit, "Message the assistant").value ==
              "keep this draft" &&
          node(tree, Role::CheckBox, "Include the current selection").checked ==
              true &&
          history.GetScrollTop() == top,
      "closing settings restores focus, draft, context and reading position "
      "without cancelling a request");
  click(Role::Button, "Tool permissions");
  snapshot.phase = "approval";
  snapshot.approval = AgentApproval{"review-1", "measure_region", "{}"};
  publish();
  check(has("Approve") && has("Reject") && !has("Back to chat"),
        "a new approval returns to the chat immediately");
  const auto grant = node(tree, Role::Button, "Allow for session").id;
  click(Role::Button, "Allow for session");
  check(commands.size() == 5 && commands.back().op == "allow" &&
            commands.back().approval == "review-1",
        "session consent addresses only the reviewed call");
  snapshot.approval = AgentApproval{"review-2", "run_command", "{}"};
  publish();
  check(!has("Allow for session") &&
            !pane.accessibility_request({Action::Invoke, grant, {}}),
        "the previous grant cannot approve a new, approval-only command");
  snapshot.approval = AgentApproval{"review-3", "measure_region", "{}"};
  snapshot.access = "ask";
  publish();
  check(!has("Allow for session"), "Ask every time omits the session grant");
  snapshot.approval.reset();
  snapshot.phase = "idle";
  snapshot.tools.clear();
  publish();
  click(Role::Button, "Tool permissions");
  check(!has("Permission") &&
            node(tree, Role::List, "Tool").value == "No tools registered",
        "removing the last tool leaves no stale permission selector");
  snapshot.tools.push_back(
      {"host-3", "host_summary", "Read a summary", "host", "default", "ask"});
  publish();
  check(has("Host · host_summary") && has("Permission"),
        "the open catalog receives new host registrations");
  click(Role::Button, "Back to chat");
  snapshot.tools.clear();
  snapshot.access.clear();
  publish();
  check(!has("Tool permissions") && has("Message the assistant"),
        "old snapshots still present the chat without controls");
}

void assistant_requires_explicit_confirmation_to_skip_approvals() {
  CanvasHarness h{1, 720, 600};
  auto &wb = h.workbench();
  const auto &pixels = h.workbench_frame();
  std::vector<AgentCommand> commands;
  AgentPane pane(
      wb, [&](const AgentCommand &request) { commands.push_back(request); });
  AgentSnapshot snapshot;
  snapshot.tools = {{"cmd", "run_command", "Run a command", "builtin",
                     "default", "ask", true}};
  pane.place({140, 36, 246, 520});
  pane.set_visible(true);
  AccessibilityFrame tree;
  const auto draw = [&] {
    wb.render(pixels.width, pixels.height);
    tree = {};
    wb.describe_accessibility(tree);
  };
  const auto publish = [&] {
    ++snapshot.revision;
    pane.update(snapshot);
    draw();
  };
  using Role = AccessibleRole;
  using Action = AccessibleAction;
  using parity::semantics::node;
  const auto has = [&](const char *name) {
    return std::any_of(tree.controls.begin(), tree.controls.end(),
                       [&](const auto &item) { return item.name == name; });
  };
  const auto click = [&](Role role, const char *name) {
    const auto box = node(tree, role, name).bounds;
    QuickPickInput event;
    event.pointer = {box.x + box.width / 2, box.y + box.height / 2, 0, true};
    check(pane.input(event), "permission control owns its press");
    event.pointer.down = false;
    event.pointer.up = true;
    check(pane.input(event), "permission control owns its release");
    draw();
  };
  const auto key = [&](QuickPickKey code) {
    pane.input({{}, {}, {code}});
    draw();
  };
  constexpr auto dangerous = "Dangerously skip permissions";
  constexpr auto confirm = "Enable without prompts";

  publish();
  click(Role::Button, "Tool permissions");
  click(Role::List, "Tool access");
  check(!has(dangerous) && !has("Restore approvals"),
        "the host must make dangerous access available");
  check(tree.focused == node(tree, Role::List, "Tool access").id,
        "clicking the displayed value focuses the picker");
  key(QuickPickKey::Dismiss);
  snapshot.dangerous_available = true;
  publish();
  key(QuickPickKey::Down);
  key(QuickPickKey::Down);
  key(QuickPickKey::Down);
  const auto &preview = node(tree, Role::List, "Tool access");
  check(tree.focused == preview.id && preview.expanded == true &&
            preview.value == dangerous && commands.empty(),
        "arrows after pointer focus only preview access choices");
  key(QuickPickKey::Accept);
  const auto old_confirm = node(tree, Role::Button, confirm).id;
  check(tree.focused == node(tree, Role::Button, "Cancel").id &&
            !has("Tool access") && commands.empty(),
        "a keyboard choice opens a warning focused on Cancel without changing "
        "access");
  key(QuickPickKey::Dismiss);
  const auto &access = node(tree, Role::List, "Tool access");
  check(tree.focused == access.id && access.value == "Standard" &&
            !has(confirm) && commands.empty(),
        "Escape cancels the intent without closing settings or changing the "
        "mode");
  click(Role::List, "Tool access");
  click(Role::ListItem, dangerous);
  check(tree.focused == node(tree, Role::Button, "Cancel").id &&
            !pane.accessibility_request({Action::Invoke, old_confirm, {}}),
        "a stale confirmation cannot enable a later pointer choice");
  key(QuickPickKey::Accept);
  check(!has(confirm) &&
            tree.focused == node(tree, Role::List, "Tool access").id &&
            node(tree, Role::List, "Tool access").expanded == false &&
            commands.empty(),
        "Enter on Cancel does not also open the newly focused picker");
  click(Role::List, "Tool access");
  click(Role::ListItem, dangerous);
  snapshot.tools.push_back(
      {"new", "custom", "Custom tool", "remote", "default", "ask"});
  publish();
  check(!has(confirm) && has("Tool access") && commands.empty(),
        "catalog changes invalidate outstanding consent");
  click(Role::List, "Tool access");
  click(Role::ListItem, dangerous);
  click(Role::Button, confirm);
  check(commands.size() == 1 &&
            commands.back().op == "dangerouslySkipPermissions" &&
            commands.back().access.empty() && !has(confirm),
        "only explicit confirmation sends the dedicated command, exactly once");
  snapshot.access = "dangerous";
  for (auto &item : snapshot.tools)
    item.effective = "allow";
  publish();
  check(
      has("Approvals skipped") && has("Effective: Allowed") &&
          !has("Built-in · run_command · Requires approval") &&
          node(tree, Role::List, "Tool access").value == dangerous,
      "the warning and effective tool state reflect the host's active policy");
  click(Role::List, "Permission");
  check(!has("Allow for session"),
        "skipping ordinary reviews does not unlock dispatcher session grants");
  key(QuickPickKey::Dismiss);
  key(QuickPickKey::Dismiss);
  pane.place({140, 36, 212, 158});
  snapshot.phase = "running";
  publish();
  const auto &restore = node(tree, Role::Button, "Restore approvals");
  check(!restore.enabled &&
            !pane.accessibility_request({Action::Invoke, restore.id, {}}),
        "the active policy cannot be changed during a run");
  const auto stop = std::find_if(
      tree.controls.begin(), tree.controls.end(), [](const auto &item) {
        return item.name == "Stop the current request (Escape)";
      });
  check(stop != tree.controls.end() &&
            pane.accessibility_request({Action::Focus, stop->id, {}}),
        "Stop remains reachable under the warning");
  draw();
  check(node(tree, Role::Button, "Stop the current request (Escape)").enabled &&
            node(tree, Role::Status, "Approvals skipped").live,
        "scrolling a short chat to Stop keeps the warning visible");
  snapshot.phase = "idle";
  publish();
  click(Role::Button, "Restore approvals");
  check(commands.size() == 2 && commands.back().op == "access" &&
            commands.back().access == "standard",
        "the chat shortcut returns to Standard without resetting individual "
        "permissions");
  snapshot.access = "standard";
  publish();
  check(!has("Approvals skipped") && !has("Restore approvals"),
        "restoring standard access clears the warning");
}

} // namespace

int main() {
  return run_cases("workbench_views_accessibility_test.cpp", {
          {"announcements", announcements_reach_screen_readers},
          {"keyboard of closing parts",
           closing_parts_give_the_keyboard_to_the_editor},
          {"Activity Bar focus", activity_icons_lead_into_the_view_they_open},
          {"F6 rounds", f6_reaches_the_content_between_two_rounds},
          {"retained Assistant mount",
           retained_assistant_survives_reload_and_routes_input},
          {"Assistant tool permissions",
           assistant_permissions_follow_live_registrations},
          {"Assistant dangerous access confirmation",
           assistant_requires_explicit_confirmation_to_skip_approvals},
  });
}
