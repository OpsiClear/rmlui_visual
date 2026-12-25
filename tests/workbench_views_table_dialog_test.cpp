#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/table_pane.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include "workbench_views_harness.hpp"
#include "workbench_semantics.hpp"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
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

void table_renders_the_window_and_dispatches_interactions() {
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  h.body().SetProperty("height", "100%");
  struct Interaction {
    std::string row;
    std::string column;
    std::string filter;
    std::size_t offset;
    bool ascending, ctrl, shift;
  };
  std::vector<Interaction> events;
  TableView table(h.body(), [&](std::string_view view, std::string_view row,
                                std::string_view column, bool asc,
                                std::string_view filter, std::size_t offset,
                                std::size_t, bool ctrl, bool shift) {
    check(view == "records", "table emits its view ID");
    events.push_back({std::string(row), std::string(column),
                      std::string(filter), offset, asc, ctrl, shift});
  });
  TableSnapshot snapshot;
  snapshot.view_id = "records";
  snapshot.columns = {{"name", "Name"}, {"value", "Value", true, false}};
  snapshot.total_rows = snapshot.total_unfiltered = 1000;
  for (std::size_t i = 0; i < 100; ++i)
    snapshot.rows.push_back({"row-" + std::to_string(i),
                             {{"Row " + std::to_string(i), {}}, {"42", 42.0}}});
  table.update(snapshot);
  h.context().Update();
  table.layout();
  h.context().Update();

  auto *viewport = h.body().QuerySelector(".rv-table-viewport");
  Rml::ElementList rows;
  viewport->QuerySelectorAll(rows, ".rv-table-row");
  check(!rows.empty() && rows.size() < snapshot.rows.size(),
        "only viewport rows are mounted");
  rows.front()->DispatchEvent("click", {{"ctrl_key", Rml::Variant(true)},
                                        {"shift_key", Rml::Variant(true)}});
  check(events.size() == 1 && events.back().row == "row-0" &&
            events.back().ctrl && events.back().shift,
        "table forwards row and modifiers");
  viewport->DispatchEvent(
      "keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_DOWN))}});
  check(events.back().row == "row-1", "keyboard advances to the next row");
  snapshot.primary_id = "row-3";
  snapshot.selected_ids = {snapshot.primary_id};
  snapshot.rows[3].selected = true;
  ++snapshot.revision;
  table.update(snapshot);
  h.context().Update();
  AccessibilityFrame selected;
  table.describe_accessibility(selected, 1.f);
  check(std::any_of(selected.controls.begin(), selected.controls.end(),
                    [&](const AccessibleControl &control) {
                      return control.id == selected.focused &&
                             control.role == AccessibleRole::ListItem &&
                             control.selected.value_or(false) &&
                             control.name == "Row 3, 42";
                    }),
        "a newly published primary becomes the focused row");
  check(std::any_of(
            selected.controls.begin(), selected.controls.end(),
            [](const AccessibleControl &control) {
              return control.role == AccessibleRole::Status && control.live &&
                     control.name ==
                         "1000 rows · Loaded 1–100 · 1 selected overall" &&
                     control.bounds.width > 0 && control.bounds.height > 0;
            }),
        "the toolbar visibly reports the entire result, not the mounted page");
  viewport->DispatchEvent(
      "keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_DOWN))}});
  check(events.back().row == "row-4",
        "keyboard navigation resumes at the published primary");
  viewport->DispatchEvent(
      "keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_HOME))}});
  check(events.back().row == "row-0", "Home returns to the first row");
  auto *heading = h.body().QuerySelector(".rv-table-header button");
  heading->DispatchEvent("click", {});
  check(events.back().column == "name" && events.back().ascending,
        "sortable header emits ascending query");
  heading->DispatchEvent("click", {});
  check(events.back().column == "name" && !events.back().ascending &&
            heading->GetAttribute<Rml::String>("aria-sort", "") == "descending",
        "a second activation reverses the pending sort and its indicator");
  snapshot.query.sort_column = events.back().column;
  snapshot.query.ascending = events.back().ascending;
  auto *filter = static_cast<Rml::ElementFormControlInput *>(
      h.body().QuerySelector(".rv-table-filter"));
  filter->SetValue("match");
  filter->DispatchEvent("change", {});
  check(events.back().filter == "match" && events.back().offset == 0,
        "filter resets the query window");
  filter->Focus();
  filter->SetValue("match more");
  filter->DispatchEvent("change", {});
  snapshot.query.filter_text = "match";
  ++snapshot.revision;
  table.update(snapshot);
  check(filter->GetValue() == "match more",
        "older query acknowledgement preserves a newer draft");
  h.context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
  check(filter->GetValue().empty() && events.back().filter.empty() &&
            events.back().column == "name" && !events.back().ascending,
        "Escape clears the filter without losing the sort");
  filter->SetValue("match more");
  filter->DispatchEvent("change", {});
  h.context().Update();
  AccessibilityFrame filtered;
  table.describe_accessibility(filtered, 1.f);
  const auto clear =
      std::find_if(filtered.controls.begin(), filtered.controls.end(),
                   [](const AccessibleControl &c) {
                     return c.name == "Clear filter" && c.invokable;
                   });
  check(clear != filtered.controls.end() &&
            table.accessibility_request(
                {AccessibleAction::Invoke, clear->id, {}}) &&
            filter->GetValue().empty() && events.back().filter.empty() &&
            h.context().GetFocusElement() == filter,
        "the accessible clear action returns focus to the filter");
  filter->SetValue("match more");
  filter->DispatchEvent("change", {});
  check(heading->Focus(), "column header can take focus");
  snapshot.columns[0].label = "Updated name";
  snapshot.query.filter_text = "match more";
  ++snapshot.revision;
  table.update(snapshot);
  check(h.context().GetFocusElement() == heading &&
            h.body().QuerySelector(".rv-table-header button") == heading,
        "column identity and focus survive a snapshot");
  h.context().Update();
  const auto interactions = events.size();
  const auto press = [&](Rml::Input::KeyIdentifier key, int modifiers = 0) {
    h.context().ProcessKeyDown(key, modifiers);
    h.context().ProcessKeyUp(key, modifiers);
    h.context().Update();
  };
  const auto width = [](Rml::Element *element) {
    return element->GetBox().GetSize(Rml::BoxArea::Border).x;
  };
  auto *line = heading->GetParentNode();
  auto *value = line->GetChild(1);
  press(Rml::Input::KI_RIGHT);
  check(h.context().GetFocusElement() == heading && width(heading) == 128.f &&
            width(viewport->QuerySelector(".rv-table-row")->GetChild(0)) ==
                128.f &&
            width(value) == 120.f,
        "Right widens only the focused header and its visible cells");
  AccessibilityFrame resized;
  table.describe_accessibility(resized, 1.f);
  check(!resized.focused.empty() &&
            std::any_of(resized.controls.begin(), resized.controls.end(),
                        [](const AccessibleControl &control) {
                          return control.role == AccessibleRole::Status &&
                                 control.live && control.bounds.width > 0 &&
                                 control.name ==
                                     "Updated name column width: 128 pixels";
                        }),
        "keyboard resizing announces the column and logical width");
  const auto &count = parity::semantics::visible(h.body(), ".rv-table-count");
  check(count.GetInnerRML() ==
                "1000 of 1000 rows · Loaded 1–100 · 1 selected overall" &&
            heading->GetAttribute<Rml::String>("title", "")
                    .find("Updated name column width: 128 pixels") == 0,
        "resizing leaves the result count visible and confines layout guidance "
        "to the column");
  check(value->Focus(), "a non-sortable column can be resized by keyboard");
  press(Rml::Input::KI_LEFT, Rml::Input::KM_SHIFT);
  check(width(value) == 119.f,
        "Shift+Left narrows a column by one logical pixel");
  std::swap(snapshot.columns[0], snapshot.columns[1]);
  for (auto &row : snapshot.rows)
    std::swap(row.cells[0], row.cells[1]);
  snapshot.columns[1].width_dp = 160.f;
  ++snapshot.revision;
  table.update(snapshot);
  h.context().Update();
  check(
      h.context().GetFocusElement() == value && line->GetChild(0) == value &&
          width(value) == 119.f && width(heading) == 128.f &&
          width(viewport->QuerySelector(".rv-table-row")->GetChild(1)) == 128.f,
      "focus and widths follow column IDs after reordering a refreshed table");
  check(table.accessibility_request(
            {AccessibleAction::Focus, resized.focused, {}}) &&
            h.context().GetFocusElement() == heading,
        "the accessible header ID still targets the same column");
  press(Rml::Input::KI_HOME);
  check(width(heading) == 160.f && width(value) == 119.f &&
            events.size() == interactions,
        "Home follows the latest host width without sorting, filtering, or "
        "selecting");
  h.set_dp_ratio(2.f);
  table.layout();
  h.context().Update();
  press(Rml::Input::KI_RIGHT);
  check(width(heading) == 336.f && width(value) == 238.f &&
            width(viewport->QuerySelector(".rv-table-row")->GetChild(1)) ==
                336.f &&
            heading->GetAttribute<Rml::String>("title", "")
                    .find("Updated name column width: 168 pixels") == 0 &&
            count.GetInnerRML().find("pixels") == std::string::npos,
        "density scales resized cells while the announcement stays in logical "
        "pixels");
  const auto scaled = parity::semantics::describe(h, table);
  check(
      parity::semantics::node(scaled, AccessibleRole::Status,
                              "Updated name column width: 168 pixels")
          .live,
      "the focused column announces its logical rather than framebuffer width");
  viewport->SetScrollTop(10000.f);
  table.layout();
  check(events.back().offset > 100,
        "scrolling beyond the current page requests its window");
}

void table_reveals_clipped_columns_and_distinguishes_empty_filters() {
  CanvasHarness h{1, 320, 240};
  h.add_content_sheet(workbench_views_stylesheet);
  h.body().SetProperty("height", "100%");
  int interactions = 0;
  TableView table(h.body(), [&](auto...) { ++interactions; });
  TableSnapshot snapshot;
  snapshot.view_id = "records";
  snapshot.columns = {{"name", "Name"},
                      {"notes", "Notes", false, true, 460.f},
                      {"area", "Area", true}};
  snapshot.rows = {{"one", {{"Record", {}}, {"Long notes", {}}, {"42", 42.}}}};
  snapshot.total_rows = snapshot.total_unfiltered = 1;
  const auto present = [&] {
    ++snapshot.revision;
    table.update(snapshot);
    h.context().Update();
    table.layout();
    h.context().Update();
  };
  const auto press = [&](Rml::Input::KeyIdentifier key, int modifiers = 0) {
    h.context().ProcessKeyDown(key, modifiers);
    h.context().ProcessKeyUp(key, modifiers);
    h.context().Update();
  };
  present();
  auto &grid = parity::semantics::visible(h.body(), ".rv-table-viewport");
  auto &header = parity::semantics::visible(h.body(), ".rv-table-header");
  const auto end = grid.GetScrollWidth() - grid.GetClientWidth();
  const auto frame = parity::semantics::describe(h, table);
  const auto &next = parity::semantics::node(frame, AccessibleRole::Button,
                                             "Show next columns");
  check(end > 0 && next.invokable &&
            !parity::semantics::node(frame, AccessibleRole::Button,
                                     "Show previous columns")
                 .enabled,
        "clipped columns expose the available direction");
  check(table.accessibility_request({AccessibleAction::Invoke, next.id, {}}) &&
            grid.GetScrollLeft() > 0 && h.context().GetFocusElement() == &grid,
        "the pan action reveals more columns and focuses the grid");
  press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
  check(grid.GetScrollLeft() == end && header.GetScrollLeft() == end,
        "Ctrl+Right reveals the final measurement");
  press(Rml::Input::KI_LEFT);
  check(grid.GetScrollLeft() < end,
        "Left pans the grid without resizing a column");
  press(Rml::Input::KI_LEFT, Rml::Input::KM_CTRL);
  check(grid.GetScrollLeft() == 0, "Ctrl+Left returns to the first column");
  auto &first = parity::semantics::visible(header, "button");
  check(first.Focus(), "the first header accepts focus");
  press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
  check(h.context().GetFocusElement() ==
                first.GetParentNode()->GetLastChild() &&
            grid.GetScrollLeft() == end && !interactions,
        "the last header is reachable without sorting, selecting or requesting "
        "another row page");

  snapshot.rows.clear();
  snapshot.total_rows = 0;
  snapshot.query.filter_text = "missing";
  present();
  check(parity::semantics::visible(h.body(), ".rv-table-count").GetInnerRML() ==
                "0 of 1 row" &&
            parity::semantics::visible(h.body(), ".rv-table-empty")
                    .GetInnerRML()
                    .find("Clear the filter") != std::string::npos,
        "an empty filter offers a way back to existing rows");
  snapshot.total_unfiltered = 0;
  present();
  check(parity::semantics::visible(h.body(), ".rv-table-empty").GetInnerRML() ==
            "No results yet.",
        "a truly empty source does not promise rows if the filter is cleared");
}

void mounted_table_routes_input_and_scopes_queries() {
  CanvasHarness h{1, 1280, 900};
  auto &wb = h.workbench();
  const auto pixels = h.workbench_frame();
  auto frame = pixels;
  frame.width /= 2;
  frame.height /= 2;
  frame.framebuffer_scale = 2;
  wb.update(frame, {});
  std::vector<std::string> actions, rows;
  std::vector<TableQuery> queries;
  bool toggled = false, extended = false;
  TablePane pane(
      wb,
      [&](std::string_view, std::string_view row, std::string_view column,
          bool ascending, std::string_view filter, std::size_t offset,
          std::size_t limit, bool ctrl, bool shift) {
        if (row.empty())
          queries.push_back({std::string(column), std::string(filter),
                             ascending, offset, limit});
        else {
          rows.emplace_back(row);
          toggled = ctrl;
          extended = shift;
        }
      },
      [&](std::string_view id) { actions.emplace_back(id); });
  const auto draw = [&] {
    wb.render(pixels.width, pixels.height);
    AccessibilityFrame tree;
    wb.describe_accessibility(tree);
    return tree;
  };
  const auto click = [&](Rect box, bool ctrl = false, bool shift = false) {
    QuickPickInput event;
    event.pointer = {box.x + box.width / 2, box.y + box.height / 2, 0, true};
    event.pointer.ctrl = ctrl;
    event.pointer.shift = shift;
    check(pane.input(event), "a visible table control captures its press");
    event.pointer.down = false;
    event.pointer.up = true;
    check(pane.input(event), "the table captures its release");
  };
  using parity::semantics::node;
  auto page = mounted_records();
  page.rows[0].selected = true;
  page.primary_id = "0";
  page.selected_ids = {page.primary_id};
  std::vector<ActionBarItem> sources{{"current", "Current", {}, {}, true, true},
                                     {"saved", "Saved"}};
  const std::vector<ActionBarItem> commands{
      {"open", "Open"}, {"share", "Share", {}, "Choose a file", false}};
  const Rect box{72, 30, 480, 307};
  pane.place(box, frame.framebuffer_scale);
  pane.set_toolbar(sources, commands, "From the current file");
  pane.set_visible(true);
  pane.update(page, "Current values");
  auto tree = draw();
  const auto current = node(tree, AccessibleRole::Button, "Current");
  const auto saved = node(tree, AccessibleRole::Button, "Saved");
  const auto disabled = node(tree, AccessibleRole::Button, "Share");
  const auto summary =
      node(tree, AccessibleRole::Status, "From the current file");
  const auto grid = node(tree, AccessibleRole::List, "Rows");
  check(current.selected.value_or(false) && !saved.selected.value_or(true) &&
            current.invokable &&
            disabled.bounds.x > saved.bounds.x + saved.bounds.width &&
            !disabled.enabled && !disabled.invokable && !disabled.focusable &&
            disabled.help == "Choose a file",
        "source choices and disabled commands expose their state");
  check(summary.bounds.y >= saved.bounds.y + saved.bounds.height &&
            node(tree, AccessibleRole::Edit, "Filter rows").bounds.y >=
                summary.bounds.y + summary.bounds.height &&
            node(tree, AccessibleRole::Status,
                 "30 rows · 1 selected overall · Current values")
                .live,
        "the toolbar and summary precede the filter and the labeled count "
        "includes a single selection");
  expect("active source underline", h.theme_color("panelTitle.activeBorder"),
         h.pixel(int(2 * current.bounds.x + current.bounds.width),
                 int(2 * (current.bounds.y + current.bounds.height - 1))));
  for (const auto &item : tree.controls) {
    if (item.role != AccessibleRole::ListItem)
      continue;
    const auto &row = item.bounds;
    check(row.x >= grid.bounds.x && row.y >= grid.bounds.y &&
              row.x + row.width <= grid.bounds.x + grid.bounds.width &&
              row.y + row.height <= grid.bounds.y + grid.bounds.height,
          "real row targets exclude clipped cells and scrollbars");
  }
  click(disabled.bounds);
  check(!pane.accessibility_request(
            {AccessibleAction::Invoke, disabled.id, {}}) &&
            actions.empty(),
        "a disabled command rejects both pointer and accessibility activation");
  click(saved.bounds);
  check(pane.accessibility_request({AccessibleAction::Focus, current.id, {}}),
        "an enabled source takes keyboard focus");
  pane.input({{}, {}, {QuickPickKey::Accept}});
  check(actions == std::vector<std::string>{"saved", "current"} &&
            wb.focus_origin() == FocusOrigin::Keyboard,
        "pointer and keyboard choose each source exactly once");
  click(node(tree, AccessibleRole::ListItem, "Row 1, 1, Text").bounds, true,
        true);
  check(toggled && extended && rows == std::vector<std::string>{"1"} &&
            wb.focus_origin() == FocusOrigin::Pointer,
        "the scaled row target forwards both modifiers");
  pane.input({{}, {}, {QuickPickKey::Down}});
  check(!toggled && !extended && rows == std::vector<std::string>{"1", "2"},
        "keyboard navigation follows the click");

  const auto column = node(tree, AccessibleRole::Button, "Name");
  click(column.bounds);
  check(!queries.empty() && queries.back().sort_column == "name" &&
            queries.back().ascending,
        "a mounted header starts a sort");
  check(pane.accessibility_request({AccessibleAction::Focus, column.id, {}}),
        "the header accepts keyboard resizing");
  pane.input({{}, {}, {QuickPickKey::Right}});
  tree = draw();
  check(node(tree, AccessibleRole::Button, "Name").value ==
            "column width: 148 pixels",
        "resize uses logical pixels");
  click(node(tree, AccessibleRole::Button, "Show next columns").bounds);
  tree = draw();
  check(node(tree, AccessibleRole::Button, "Show previous columns").enabled,
        "the pan button reveals clipped columns");
  click(node(tree, AccessibleRole::Edit, "Filter rows").bounds);
  pane.input({{}, U"draft β"});
  pane.update(page, "Renamed");
  tree = draw();
  const auto edit = node(tree, AccessibleRole::Edit, "Filter rows");
  check(pane.keyboard_active() && !wb.keyboard_active() && pane.caret() &&
            tree.focused == edit.id && edit.value == "draft β" &&
            queries.back().filter_text == edit.value &&
            queries.back().sort_column == "name" &&
            node(tree, AccessibleRole::Status,
                 "30 rows · 1 selected overall · Renamed")
                .live,
        "unacknowledged committed text, caret and sort survive a same-revision "
        "caption change");

  std::swap(sources[0].selected, sources[1].selected);
  pane.set_toolbar(sources, commands);
  page.columns[0] = {"batch", "Batch"};
  page.query = {"batch", "stored", false};
  page.primary_id.clear();
  page.selected_ids.clear();
  page.rows.clear();
  page.total_rows = 0;
  ++page.revision;
  pane.update(page, "Saved values", "Nothing saved.");
  tree = draw();
  check(node(tree, AccessibleRole::Button, "Saved").selected.value_or(false) &&
            node(tree, AccessibleRole::Edit, "Filter rows").value == "stored" &&
            !node(tree, AccessibleRole::Button, "Show previous columns")
                 .enabled &&
            node(tree, AccessibleRole::Status,
                 "No rows match this filter. Clear the filter to see all rows.")
                .live &&
            !pane.accessibility_request(
                {AccessibleAction::SetValue, edit.id, "obsolete"}),
        "a new schema replaces the focused draft and pan and retires the old "
        "accessibility targets");
  pane.input({{}, {}, {QuickPickKey::Dismiss}});
  check(queries.back().filter_text.empty() &&
            queries.back().sort_column == "batch" && !queries.back().ascending,
        "Escape clears only the active source's filter");
  page.query.filter_text.clear();
  page.total_unfiltered = 0;
  ++page.revision;
  pane.update(page, "Saved values", "Nothing saved.");
  tree = draw();
  check(node(tree, AccessibleRole::Status, "Nothing saved.").live &&
            node(tree, AccessibleRole::Button, "Current").enabled,
        "an empty source retains the choices and uses the host hint instead of "
        "filter guidance");
  wb.open_quick_pick({"Search", "No matches"});
  pane.input({{}, U"ignored"});
  check(!pane.keyboard_active() && !pane.caret() &&
            queries.back().filter_text.empty(),
        "modal input preempts the mounted filter");
  wb.close_quick_pick();
}

void mounted_table_releases_capture_and_pending_navigation() {
  CanvasHarness h{1, 900, 540};
  auto &wb = h.workbench();
  auto frame = h.workbench_frame();
  frame.appearance.reduced_motion = false;
  wb.update(frame, {});
  using parity::semantics::node;
  const auto draw = [&] {
    wb.render(h.workbench_frame().width, h.workbench_frame().height);
    AccessibilityFrame tree;
    wb.describe_accessibility(tree);
    return tree;
  };
  std::vector<std::string> selected, invoked;
  std::vector<std::size_t> requests;
  TablePane pane(
      wb,
      [&](std::string_view, std::string_view row, std::string_view, bool,
          std::string_view, std::size_t first, std::size_t, bool, bool) {
        if (row.empty())
          requests.push_back(first);
        else
          selected.emplace_back(row);
      },
      [&](std::string_view id) { invoked.emplace_back(id); });
  auto page = mounted_records();
  page.rows.resize(1);
  page.query.limit = 1;
  const Rect box{48, 30, 218, 300};
  pane.place(box);
  pane.set_toolbar(
      {{"active", "Active items"}, {"history", "History"}},
      {{"export", "Export selected rows"}},
      "This status wraps inside a narrow panel without covering any row.");
  pane.set_visible(true);
  pane.update(page);
  pane.focus();
  pane.input({{}, {}, {QuickPickKey::End}});
  check(!requests.empty() && requests.back() > 0 && selected.empty(),
        "navigation requests an unloaded last row without selecting it");
  page = mounted_records();
  page.columns[0] = {"other", "Other"};
  ++page.revision;
  pane.update(page);
  auto tree = draw();
  const auto first = node(tree, AccessibleRole::ListItem, "Row 0, 0, Text");
  const auto action =
      node(tree, AccessibleRole::Button, "Export selected rows");
  const auto history = node(tree, AccessibleRole::Button, "History");
  check(selected.empty() && first.bounds.y > action.bounds.y &&
            action.bounds.y >= history.bounds.y + history.bounds.height &&
            action.bounds.x + action.bounds.width <= box.x + box.width,
        "a narrow toolbar wraps in order and a pending row cannot select in a "
        "different source");

  QuickPickInput pointer;
  pointer.pointer = {action.bounds.x + action.bounds.width / 2,
                     action.bounds.y + action.bounds.height / 2, 0, true};
  check(pane.input(pointer), "an action press is captured before hiding");
  pane.set_visible(false);
  tree = draw();
  check(!pane.keyboard_active() && !pane.caret() &&
            !pane.accessibility_request(
                {AccessibleAction::Invoke, action.id, {}}) &&
            std::none_of(tree.controls.begin(), tree.controls.end(),
                         [](const auto &c) { return c.name == "Filter rows"; }),
        "hidden tables neither own input nor expose controls");
  pane.set_visible(true);
  pointer.pointer.down = false;
  pointer.pointer.up = true;
  pane.input(pointer);
  check(invoked.empty(),
        "a release after reopening does not activate a canceled press");
  const Rect short_box{box.x, box.y, box.width, 78};
  pane.place(short_box);
  tree = draw();
  check(std::none_of(
            tree.controls.begin(), tree.controls.end(),
            [](const auto &c) { return c.role == AccessibleRole::ListItem; }),
        "a clipped grid has no phantom row targets behind the toolbar");
  pane.focus();
  tree = draw();
  const auto revealed =
      node(tree, AccessibleRole::ListItem, "Row 0, 0, Text").bounds;
  check(revealed.y >= short_box.y &&
            revealed.y + revealed.height <= short_box.y + short_box.height,
        "grid focus scrolls a short pane to expose a real data row");
  const auto wheel = [&](Rect target, float delta) {
    QuickPickInput event;
    event.pointer = {target.x + target.width / 2, target.y + target.height / 2,
                     delta};
    check(pane.input(event),
          "the scrolled table captures a wheel over its visible content");
    return draw();
  };
  tree = wheel(revealed, -32);
  const auto bottom =
      node(tree, AccessibleRole::ListItem, "Row 29, 29, Text").bounds;
  check(bottom.height == first.bounds.height && selected.empty(),
        "a wheel reaches the full last row without selecting");
  tree = wheel(bottom, 32);
  const auto command =
      node(tree, AccessibleRole::Button, "Export selected rows").bounds;
  pointer.pointer = {command.x + command.width / 2,
                     command.y + command.height / 2, 0, true};
  pane.input(pointer);
  pointer.pointer.down = false;
  pointer.pointer.up = true;
  pane.input(pointer);
  check(invoked == std::vector<std::string>{"export"},
        "unused upward travel reaches the pane toolbar and the next click "
        "stays on its target");
  tree = wheel(command, -32);
  check(
      node(tree, AccessibleRole::ListItem, "Row 0, 0, Text").bounds.height ==
          first.bounds.height,
      "scrolling the toolbar exposes the grid without bypassing the first row");
  pane.focus();
  pane.set_toolbar({}, {});
  pane.place({48, 30, 440, 260});
  tree = draw();
  check(node(tree, AccessibleRole::Edit, "Filter rows").bounds.y <
                history.bounds.y + history.bounds.height &&
            std::none_of(
                tree.controls.begin(), tree.controls.end(),
                [&](const auto &c) { return c.id == action.id; }),
        "removing contributions reclaims the top of the pane at the same "
        "revision");
  page.total_rows = page.total_unfiltered = 90;
  page.query.offset = 60;
  page.query.limit = 30;
  page.primary_id = "29";
  page.selected_ids = {page.primary_id};
  page.rows.back().selected = true;
  ++page.revision;
  requests.clear();
  pane.update(page);
  pane.reveal_primary();
  tree = draw();
  const auto target = node(tree, AccessibleRole::ListItem, "Row 29, 29, Text");
  check(target.selected.value_or(false) && tree.focused == target.id &&
            selected.empty() && requests.empty(),
        "an explicit primary reveal reaches the end of a host-supplied page "
        "without requesting the old window or selecting");
  pane.place({48, 30, 440, 180});
  tree = draw();
  check(
      node(tree, AccessibleRole::ListItem, "Row 29, 29, Text").bounds.height ==
              target.bounds.height &&
          selected.empty() && requests.empty(),
      "a shorter dock keeps the active row fully visible without a query");
  {
    AgentPane agent(wb, [](const AgentCommand &) {});
    agent.place({500, 30, 380, 360});
    agent.set_visible(true);
    agent.update({});
    agent.focus();
    check(agent.keyboard_active() && !pane.keyboard_active(),
          "the two mounts share keyboard ownership");
    pane.focus();
    check(pane.keyboard_active() && !agent.keyboard_active(),
          "grid focus returns from a sibling mount");
  }
  tree = draw();
  const auto edit = node(tree, AccessibleRole::Edit, "Filter rows");
  check(pane.accessibility_request({AccessibleAction::Focus, edit.id, {}}) &&
            pane.keyboard_active(),
        "destroying a sibling leaves the retained context active");
  h.close();
  AccessibilityFrame detached;
  pane.describe_accessibility(detached, 1);
  check(detached.controls.empty() && !pane.keyboard_active() && !pane.caret() &&
            !pane.input(pointer) &&
            !pane.accessibility_request(
                {AccessibleAction::SetValue, edit.id, "late"}),
        "workbench-first teardown detaches the live filter and rejects late "
        "input");
}

void view_buttons_center_rendered_lines_across_wrapped_rows() {
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  std::string markup = "<div class='rv-view-actions'>";
  append_view_button(markup, "pick", "Pg & Hwy");
  append_view_button(markup, "compare", "Compare", true);
  append_view_button(markup, "open", "Open recording");
  append_view_button(markup, "i", "I", true);
  h.body().SetInnerRML(markup + "</div>");
  auto &row = *h.body().GetFirstChild();
  Rml::ElementList buttons;
  row.QuerySelectorAll(buttons, "button");
  check(buttons.size() == 4, "all four view actions are present");
  for (float ratio : {1.f, 1.5f, 2.f}) {
    h.set_dp_ratio(ratio);
    row.RemoveProperty("width");
    h.frame();
    // Leave room for the first two measured captions plus the gap, but not a third.
    const auto pair_width = buttons[0]->GetBox().GetSize(Rml::BoxArea::Border).x +
                            buttons[1]->GetBox().GetSize(Rml::BoxArea::Border).x +
                            2 * design_metric(row, "--space-2") * ratio;
    row.SetProperty("width", std::to_string(pair_width) + "px");
    for (bool touch : {false, true}) {
      for (auto *button : buttons) {
        if (touch)
          button->SetProperty("min-height", "var(--size-touch-target)");
        else
          button->RemoveProperty("min-height");
      }
      h.frame();
      const auto height = design_metric(row, touch ? "--size-touch-target" : "--size-control") * ratio;
      const auto minimum = design_metric(row, "--size-pointer-target") * ratio;
      const auto top = buttons.front()->GetAbsoluteTop();
      if (buttons[1]->GetAbsoluteTop() != top ||
          buttons[2]->GetAbsoluteTop() < top + height)
        throw std::runtime_error("expected two actions before wrap at scale " +
                                 std::to_string(ratio) + ", row width " +
                                 std::to_string(row.GetBox().GetSize().x) + ", height " +
                                 std::to_string(height) + ", tops " + std::to_string(top) +
                                 "/" + std::to_string(buttons[1]->GetAbsoluteTop()) +
                                 "/" + std::to_string(buttons[2]->GetAbsoluteTop()));
      for (auto *button : buttons) {
        const auto size = button->GetBox().GetSize(Rml::BoxArea::Border);
        const auto center = button->GetAbsoluteOffset(Rml::BoxArea::Border) +
                            size * .5f;
        // Two borders take whole pixels, which adds one at a scale of 1.5.
        check(size.x >= minimum && size.y >= minimum &&
                  std::abs(size.y - height) <= 1 &&
                  h.context().GetElementAtPoint(center) == button,
              "the caption hits its entire button at the scaled target size");
        auto &label = parity::semantics::visible(*button, ".action-label");
        auto *text = dynamic_cast<Rml::ElementText *>(label.GetFirstChild());
        check(text && text->GetLines().size() == 1 &&
                  text->GetText() == button->GetAttribute<Rml::String>("aria-label", ""),
              "each accessible name matches a rendered single-line caption");
        const auto &font = Rml::GetFontEngineInterface()->GetFontMetrics(
            text->GetFontFaceHandle());
        const auto baseline = text->GetAbsoluteOffset().y +
                              text->GetLines().front().position.y;
        const auto mid = baseline + (font.descent - font.ascent) * .5f;
        const auto x = label.GetAbsoluteOffset().x + label.GetBox().GetSize().x * .5f;
        check(std::abs(mid - center.y) <= 1 && std::abs(x - center.x) <= 1,
              "the text line and caption are centered inside the border box");
      }
    }
  }
}

void jobs_and_dialog_dispatch_commands_and_one_response_per_revision() {
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  std::vector<std::string> commands;
  JobsViewPane jobs(h.body(), [&](std::string_view view, std::string_view id,
                                  std::string_view command) {
    check(view == "tasks", "jobs emit their view ID");
    commands.push_back(std::string(id) + ":" + std::string(command));
  });
  jobs.update(
      {"tasks",
       1,
       {
           {"running", "Build", "Working", "", 0.4, true, false, true, false},
           {"finished", "Export", "Done", "Failed", 1.0, false, false, false,
            true},
       }});
  check(h.body().QuerySelector(".rv-job-fill") &&
            h.body().QuerySelector(".rv-job-error"),
        "jobs render progress and errors");
  Rml::ElementList buttons;
  h.body().QuerySelectorAll(buttons, ".rv-job button");
  check(buttons.size() == 2, "running and finished jobs have commands");
  for (auto *button : buttons)
    button->DispatchEvent("click", {});
  check(commands ==
            std::vector<std::string>{"running:cancel", "finished:dismiss"},
        "job commands are dispatched");
  auto *icon = h.body().QuerySelector(".rv-job-icon .icon");
  check(icon && icon->GetParentNode()->GetAttribute<Rml::String>("title", "") ==
                    "Failed",
        "the failed job shows its error indicator");
  jobs.update(
      {"tasks",
       2,
       {
           {"running", "Build", "Working", "", 0.7, true, false, true, false},
           {"finished", "Export", "Done", "", 1.0, false, false, false, true},
       }});
  icon = h.body().QuerySelector(".rv-job-icon .icon");
  check(icon &&
            icon->GetParentNode()->GetAttribute<Rml::String>("title", "") ==
                "Completed" &&
            !h.body().QuerySelector(".rv-job-error"),
        "recovery replaces the error indicator and detail");

  std::vector<DialogResponse> responses;
  double now_ms = 0;
  DialogOverlay dialog(
      h.body(),
      [&](const DialogResponse &response) { responses.push_back(response); },
      [&] { return now_ms; });
  DialogState state;
  state.id = "request";
  state.open = true;
  state.kind = DialogKind::Prompt;
  state.prompt_value = "Initial";
  state.actions = {{"apply", "Apply", true, false}};
  dialog.update(state);
  auto *input = static_cast<Rml::ElementFormControlInput *>(
      h.body().QuerySelector(".rv-dialog-input"));
  check(input && input->GetValue() == "Initial",
        "prompt renders the initial text");
  input->SetValue("Updated");
  input->DispatchEvent("keydown", {{"key_identifier",
                                    Rml::Variant(int(Rml::Input::KI_RETURN))}});
  h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
  check(responses.size() == 1 && responses[0].action_id == "apply" &&
            responses[0].input_text == "Updated",
        "Enter submits the prompt once");
  ++state.revision;
  state.kind = DialogKind::File;
  state.default_path = "output.bin";
  dialog.update(state);
  input = static_cast<Rml::ElementFormControlInput *>(
      h.body().QuerySelector(".rv-dialog-input"));
  input->DispatchEvent("keydown", {{"key_identifier",
                                    Rml::Variant(int(Rml::Input::KI_ESCAPE))}});
  check(responses.size() == 2 && responses[1].cancelled &&
            responses[1].selected_path == "output.bin",
        "Escape cancels the new file revision");
  ++state.revision;
  state.open = true;
  state.actions = {{"apply", "Apply", true, true},
                   {"cancel", "Cancel", false, false}};
  dialog.update(state);
  auto *cancel = h.body().QuerySelector("[data-dialog-action=cancel]");
  const auto before = responses.size();
  h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_RETURN, 0);
  check(responses.size() == before &&
            h.context().GetFocusElement() ==
                h.body().QuerySelector(".rv-dialog-input"),
        "Enter in the path field cannot implicitly overwrite a file");
  check(cancel && cancel->Focus(), "Cancel can take focus");
  cancel->DispatchEvent(
      "keydown",
      {{"key_identifier", Rml::Variant(int(Rml::Input::KI_RETURN))}});
  check(responses.size() == before + 1 && responses.back().cancelled &&
            responses.back().action_id == "cancel",
        "Enter activates the focused Cancel action");
  state.open = false;
  dialog.update(state);
  state.open = true;
  dialog.update(state);
  h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
  h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
  check(responses.size() == before + 2 &&
            responses.back().action_id == "apply" &&
            !responses.back().cancelled,
        "closing and reopening with the same ID and revision allows one new "
        "response");

  ++state.revision;
  state.kind = DialogKind::Confirm;
  state.actions = {{"keep", "Keep"}, {"discard", "Discard", false, true}};
  dialog.update(state);
  auto *keep = h.body().QuerySelector("[data-dialog-action=keep]");
  auto *discard = h.body().QuerySelector("[data-dialog-action=discard]");
  check(keep && discard && h.context().GetFocusElement() == keep,
        "without a primary, focus starts at the first action");
  AccessibilityFrame modal;
  dialog.describe_accessibility(modal, 1);
  const auto discard_id = modal.controls.back().id;
  check(modal.controls.back().help == "Destructive action",
        "the last action warns before discarding");
  check(dialog.accessibility_request(
            {AccessibleAction::Focus, modal.controls.front().id, {}}),
        "assistive navigation can reach the dialog before its controls");
  h.context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_TAB, 0);
  check(h.context().GetFocusElement() == keep,
        "Tab from the dialog itself does not skip the first action");
  h.context().ProcessKeyDown(Rml::Input::KI_TAB, Rml::Input::KM_SHIFT);
  h.context().ProcessKeyUp(Rml::Input::KI_TAB, Rml::Input::KM_SHIFT);
  check(h.context().GetFocusElement() == discard,
        "Shift+Tab stays in the modal and wraps to the last action");
  h.context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
  check(responses.size() == before + 3 &&
            responses.back().action_id == "discard",
        "Space runs the focused action once");
  state.open = false;
  dialog.update(state);
  state.open = true;
  dialog.update(state);
  check(
      !dialog.accessibility_request({AccessibleAction::Invoke, discard_id, {}}),
      "a closed modal's command cannot discard a later request with the same "
      "ID and revision");
  h.context().ProcessKeyDown(Rml::Input::KI_NUMPADENTER, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_NUMPADENTER, 0);
  check(responses.size() == before + 4 && responses.back().action_id == "keep",
        "keypad Enter runs the focused action");

  ++state.revision;
  state.kind = DialogKind::Prompt;
  state.actions = {{"apply", "Apply", true, false}};
  dialog.update(state);
  input = static_cast<Rml::ElementFormControlInput *>(
      h.body().QuerySelector(".rv-dialog-input"));
  auto *apply = h.body().QuerySelector("[data-dialog-action=apply]");
  auto *backdrop = h.body().QuerySelector(".rv-dialog-overlay");
  input->SetValue("Keep this edit");
  const auto sent = responses.size();
  const auto press = [&](Rml::Input::KeyIdentifier key) {
    h.context().ProcessKeyDown(key, 0);
    h.context().ProcessKeyUp(key, 0);
  };
  press(Rml::Input::KI_RETURN);
  h.context().Update();
  now_ms = 4999;
  auto stale = state;
  --stale.revision;
  stale.open = false;
  dialog.update(stale);
  dialog.update(state);
  backdrop->DispatchEvent("click", {});
  h.context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
  check(responses.size() == sent + 1 && input->IsDisabled() &&
            apply->HasAttribute("disabled"),
        "a pending reply ignores stale close, Escape and backdrop");
  now_ms = 5000;
  h.context().Update();
  check(!input->IsDisabled() && !apply->HasAttribute("disabled") &&
            h.context().GetFocusElement() == input &&
            input->GetValue() == "Keep this edit" &&
            h.body().QuerySelector(".rv-dialog-error"),
        "a frame unlocks the edited prompt at the deadline and restores focus");
  dialog.describe_accessibility(modal, 1);
  check(modal.controls.back().invokable &&
            std::any_of(modal.controls.begin(), modal.controls.end(),
                        [](const auto &control) {
                          return control.live &&
                                 control.name.find("Try again") !=
                                     std::string::npos;
                        }),
        "assistive clients can discover the failure and invoke a retry");
  backdrop->DispatchEvent("click", {{"button", Rml::Variant(1)}});
  press(Rml::Input::KI_ESCAPE); // Held across the deadline.
  press(Rml::Input::KI_RETURN);
  check(responses.size() == sent + 1,
        "timeout, held Escape and implicit Enter never send a retry");
  check(apply->Focus(), "retry action takes focus");
  press(Rml::Input::KI_SPACE);
  apply->DispatchEvent("click", {});
  check(responses.size() == sent + 2 && responses.back().action_id == "apply" &&
            responses.back().input_text == "Keep this edit" &&
            !h.body().QuerySelector(".rv-dialog-error"),
        "the explicit retry sends the retained edit exactly once");
  now_ms = 5500;
  ++state.revision;
  dialog.update(state);
  press(Rml::Input::KI_RETURN);
  now_ms = 10000;
  h.context().Update();
  backdrop->DispatchEvent("click", {});
  check(responses.size() == sent + 3,
        "a previous deadline cannot release the replacement request");
  now_ms = 10500;
  backdrop->DispatchEvent("click", {});
  check(responses.size() == sent + 4 && responses.back().cancelled,
        "a backdrop click can cancel after a timeout");
  now_ms = 15500;
  press(Rml::Input::KI_ESCAPE);
  check(responses.size() == sent + 5 && responses.back().cancelled,
        "a fresh Escape can retry a lost cancellation");

  state.open = false;
  dialog.update(state);
  state.open = true;
  DialogOverlay *replacement = nullptr;
  DialogOverlay replace(h.body(), [&](const DialogResponse &response) {
    responses.push_back(response);
    ++state.revision;
    replacement->update(state);
  });
  replacement = &replace;
  replace.update(state);
  h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
  press(Rml::Input::KI_RETURN);
  check(responses.size() == sent + 6,
        "a held Enter cannot answer a synchronous replacement request");
  press(Rml::Input::KI_RETURN);
  check(responses.size() == sent + 7,
        "the old callback cannot leave its replacement locked");
}

void context_menu_stays_in_bounds_and_closes() {
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  ActionRegistry actions;
  int calls = 0;
  actions.add_contextual({"inspect", "Inspect", {}, "Ctrl+I"},
                         [&](const ActionContext &target) {
                           check(target.item == "record",
                                 "menu keeps the originating action target");
                           ++calls;
                         });
  ContextMenu menu(h.body(), actions);
  const Rect bounds{0, 0, 350, 250};
  const auto open = [&] {
    menu.open(349, 249, bounds, {{"inspect", ""}}, {"records", "", "record"});
  };
  open();
  h.context().Update();
  auto *popup = h.body().QuerySelector(".rv-context-menu");
  check(popup && menu.is_open(), "menu is visible");
  const auto position = popup->GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = popup->GetBox().GetSize(Rml::BoxArea::Border);
  check(position.x + size.x <= bounds.width + 1.f &&
            position.y + size.y <= bounds.height + 1.f,
        "menu fits inside the requested bounds");
  auto &button = parity::semantics::visible(*popup, ".rv-context-item");
  check(parity::semantics::single_line(button, ".rv-context-label") ==
                "Inspect" &&
            parity::semantics::single_line(button, ".rv-context-shortcut") ==
                "Ctrl+I",
        "the menu lays out both the action name and shortcut");
  const auto center = [](Rml::Element &element) {
    return element.GetAbsoluteOffset().y + element.GetBox().GetSize().y / 2;
  };
  check(std::abs(center(button) - center(*button.GetFirstChild())) < 1 &&
            std::abs(center(button) - center(*button.GetLastChild())) < 1 &&
            button.GetOffsetHeight() >= 24,
        "context menu shortcut and label are centered in one full hit target");
  button.DispatchEvent("click", {});
  check(calls == 1 && !menu.is_open(), "menu invokes the action and closes");
  open();
  popup->DispatchEvent("keydown", {{"key_identifier",
                                    Rml::Variant(int(Rml::Input::KI_ESCAPE))}});
  check(!menu.is_open(), "Escape closes the menu");
  open();
  h.body().QuerySelector(".rv-context-overlay")->DispatchEvent("mousedown", {});
  check(!menu.is_open() && calls == 1,
        "click outside closes without invoking an action");

  auto *origin = h.body().AppendChild(
      h.body().GetOwnerDocument()->CreateElement("button"));
  origin->SetClass("rv-view-button", true);
  origin->SetInnerRML("<span class='action-label'>Actions</span>");
  h.context().Update();
  check(origin->Focus(true), "a menu can be opened by a focused button");
  actions.add(
      {"locked", "Archive"}, [&] { ++calls; },
      [] { return ActionStatus{true, false, false, "Read only"}; });
  ActionDefinition toggle{"preview", "Add preview"};
  toggle.toolbar.role = ToolbarRole::Toggle;
  bool preview = false;
  actions.add(
      toggle, [&] { preview = !preview; },
      [&] { return ActionStatus{true, true, preview, {}}; });
  const auto show = [&] {
    menu.open(
        20, 40, bounds,
        {{"inspect", ""}, {"locked", ""}, {"preview", "$(add) Add preview"}},
        {"records", "", "record"});
    h.context().Update();
  };
  show();
  AccessibilityFrame frame;
  menu.describe_accessibility(frame, 1);
  check(frame.modal && frame.controls.size() == 4 &&
            frame.focused == frame.controls[1].id,
        "menu replaces the host tree and focuses the first command");
  const auto &disabled = frame.controls[2];
  check(!disabled.enabled && !disabled.invokable &&
            disabled.help == "Read only" &&
            !menu.accessibility_request(
                {AccessibleAction::Invoke, disabled.id, {}}),
        "unavailable menu actions explain their state and refuse invocation");
  const auto &add = frame.controls[3];
  check(add.name == "Add preview" && add.checked == false,
        "checkbox name omits the icon and reports its unchecked state");
  h.context().ProcessTextInput("a");
  AccessibilityFrame typed;
  menu.describe_accessibility(typed, 1);
  check(typed.focused == add.id,
        "typing skips the disabled first match and finds the unadorned label");
  h.context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_TAB, 0);
  check(!menu.is_open() && h.context().GetFocusElement() == origin,
        "Tab dismisses a context menu without losing its origin");
  show();
  check(!menu.accessibility_request({AccessibleAction::Toggle, add.id, {}}),
        "a retained provider cannot toggle a reopened menu");
  h.context().ProcessKeyDown(Rml::Input::KI_UP, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_UP, 0);
  h.context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
  h.context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
  check(!menu.is_open() && preview && calls == 1,
        "Up wraps to the last enabled action and Space checks it");
  show();
  AccessibilityFrame reopened;
  menu.describe_accessibility(reopened, 1);
  check(reopened.controls.back().checked == true &&
            menu.accessibility_request(
                {AccessibleAction::Toggle, reopened.controls.back().id, {}}) &&
            !preview && !menu.is_open() &&
            h.context().GetFocusElement() == origin,
        "assistive toggle activates the same command and restores the menu "
        "origin");

  actions.add({"export", "Export the selected records", {}, "Ctrl+Shift+K Ctrl+Shift+P"},
              [&] { ++calls; });
  menu.open(0, 0, {0, 0, 160, 250}, {{"export", ""}});
  h.context().Update();
  auto &wrapped = parity::semantics::visible(*popup, ".rv-context-item");
  for (const auto *selector : {".rv-context-label", ".rv-context-shortcut"}) {
    auto &block = parity::semantics::visible(wrapped, selector);
    auto *text = dynamic_cast<Rml::ElementText *>(block.GetFirstChild());
    check(text && text->GetLines().size() > 1 &&
              block.GetOffsetHeight() <= wrapped.GetOffsetHeight(),
          "context menu grows to include wrapped labels and shortcuts");
  }
}

void menu_typeahead_moves_focus_without_filtering() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  auto *window = glfwGetCurrentContext();
  GlfwInput router(window, wb, h.context());
  const auto key = glfwSetKeyCallback(window, nullptr);
  glfwSetKeyCallback(window, key);
  const auto character = glfwSetCharCallback(window, nullptr);
  glfwSetCharCallback(window, character);
  wb.set_activity({{"files", "Files", "$(search)", true}});
  wb.place_rail(0, 0, 480);
  check(wb.focus_section(Section::Activity),
        "a focused activity can open the menu");
  const Rect anchor{300, 20, 32, 24}, limits{0, 0, 640, 480};
  const std::vector<CommandContribution> rows{
      {"zoom", "Zoom"},
      {"locked", "Add file", {}, {}, false},
      {"other", "Readd file"},
      {"folder", "$(folder_open) Add folder"},
      {"archive", "$(check_circle) Archive", {}, {}, true, {}, {}, {}, 0, true},
      {"file", "$(visibility_off) Hide Add file"},
      {"doc", "$(save) Document", {}, {}, true, {}, {}, {}, 0, true},
      {"pin", "Épingler"}};
  const auto open = [&] {
    wb.open_quick_pick({"Actions", {}, QuickPickPresentation::Menu});
    wb.place_view_menu(rows, anchor, limits);
  };
  const auto focused = [&](const char *label, const char *icon,
                           bool checked = false) {
    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    const auto &item =
        parity::semantics::node(frame, AccessibleRole::MenuItem, label);
    check(item.id == frame.focused && item.enabled,
          "typing focuses an enabled item by its visible name");
    auto *doc = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
    auto &row = parity::semantics::visible(*doc, ".quick-pick-row.selected");
    auto &glyph = parity::semantics::visible(row, ".menu-check .icon");
    check(glyph.GetAttribute<Rml::String>("name", "") == icon &&
              !row.QuerySelector(".quick-pick-label .icon"),
          "menu icons and checks occupy a single marker slot");
    check(item.checked.value_or(false) == checked,
          "a menu marker preserves the item's checked state");
  };

  open();
  character(window, 'a');
  focused("Add folder", "folder_open");
  character(window, 'A');
  focused("Archive", "check_circle", true);
  character(window, 'd');
  focused("Add folder", "folder_open");
  wb.input_quick_pick({{}, {}, {QuickPickKey::Home}});
  character(window, 'd');
  focused("Document", "check", true);
  QuickPickInput shortcut{{}, U"a"};
  shortcut.pointer.ctrl = true;
  wb.input_quick_pick(shortcut);
  wb.input_quick_pick({{}, U"a", {}, true});
  focused("Document", "check", true);

  wb.input_quick_pick({{}, U"Add"});
  key(window, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
  character(window, ' ');
  key(window, GLFW_KEY_SPACE, 0, GLFW_RELEASE, 0);
  character(window, 'f');
  character(window, 'i');
  focused("Hide Add file", "visibility_off");
  check(wb.quick_pick_query().empty() &&
            wb.quick_pick_bounds("locked").height > 0 &&
            wb.quick_pick_bounds("zoom").height > 0 &&
            !wb.take_quick_pick_result(),
        "a space refines the label without activation or filtering");
  character(window, 'e');
  character(window, U'\u0301');
  wb.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
  const auto pin = wb.take_quick_pick_result();
  check(
      pin && pin->id == "pin" && wb.focused_control() == "files",
      "a decomposed initial finds the composed label and Enter restores focus");

  open();
  wb.input_quick_pick({{}, U"ADD FILE", {QuickPickKey::Accept}});
  const auto file = wb.take_quick_pick_result();
  check(file && file->id == "file",
        "a word match outranks a substring after reopening");
  open();
  key(window, GLFW_KEY_SPACE, 0, GLFW_PRESS, 0);
  const auto action = wb.take_quick_pick_result(true);
  character(window, ' ');
  key(window, GLFW_KEY_SPACE, 0, GLFW_REPEAT, 0);
  character(window, ' ');
  key(window, GLFW_KEY_SPACE, 0, GLFW_RELEASE, 0);
  check(action && action->id == "zoom" && !wb.take_quick_pick_result(),
        "only the first Space press activates, not its text event or a key "
        "repeat");

  const auto plain = wb.place_view_menu(
      {{"width", "Open the containing folder", {}, "Alt+F1"}}, anchor, limits);
  const auto marked = wb.place_view_menu(
      {{"width", "$(folder_open) Open the containing folder", {}, "Alt+F1"}},
      anchor, limits);
  check(std::abs(plain.width - marked.width) < 1,
        "menu width measures the caption without the icon token");
  auto *doc = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
  parity::semantics::single_line(*doc, ".quick-pick-label");
  parity::semantics::single_line(*doc, ".quick-pick-shortcut > span");

  wb.place_view_menu(
      {{"wrap", "Open the containing folder", {}, "Ctrl+Shift+K Ctrl+Shift+P"}},
      anchor, {0, 0, 170, 480});
  auto &row = parity::semantics::visible(*doc, ".quick-pick-row");
  for (const auto *selector :
       {".quick-pick-label", ".quick-pick-shortcut > span"}) {
    auto &block = parity::semantics::visible(row, selector);
    auto *text = dynamic_cast<Rml::ElementText *>(block.GetFirstChild());
    check(text && text->GetLines().size() > 1 &&
              std::abs(block.GetOffsetHeight() -
                       text->GetLines().size() * block.GetLineHeight()) < 1 &&
              block.GetOffsetHeight() <= row.GetOffsetHeight(),
          "narrow menu wraps real lines within the item instead of clipping");
  }
}

void grouped_picker_heads_its_categories() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  const std::vector<CommandContribution> rows{
      {"open", "Open a garden", "Getting started", {}, true, {}, {}, "2 steps", 3},
      {"plant", "Plant a row", "Getting started", {}, true, {}, {}, {}, 2},
      {"share", "Share the harvest", "Later", {}, true, {}, {}, {}, 1}};
  const auto place = [&] { wb.place_quick_pick(rows, {0, 0, 640, 480}); };
  const auto open = [&](bool grouped) {
    QuickPickPrompt prompt{"Choose a story", "No matching stories"};
    prompt.grouped = grouped;
    wb.open_quick_pick(prompt);
    place();
  };
  const auto headed = [&](std::string_view id) {
    return wb.quick_pick_bounds(id, QuickPickPart::Separator).height > 0;
  };
  const auto row = [&](const char *name) {
    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    return parity::semantics::node(frame, AccessibleRole::ListItem, name);
  };
  const auto top = [&](std::string_view id) {
    return wb.quick_pick_bounds(id).y;
  };

  open(true);
  auto *doc = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
  check(headed("open") && !headed("plant") && headed("share") &&
            !doc->QuerySelector(".quick-pick-category"),
        "each group has one heading, and its rows do not repeat it");
  check(top("open") < top("plant") && top("plant") < top("share"),
        "without a query the priorities order the rows");
  check(row("Open a garden").help == "Getting started · 2 steps" &&
            row("Plant a row").help == "Getting started",
        "a screen reader hears the heading with the row");

  wb.input_quick_pick({{}, U"a"});
  place();
  check(!headed("open") && !headed("plant") && !headed("share") &&
            doc->QuerySelector(".quick-pick-category") &&
            row("Getting started · Plant a row").help.empty(),
        "ranked results name their group instead");
  wb.input_quick_pick({{}, {}, {QuickPickKey::Backspace}});
  place();
  check(headed("open") && headed("share"), "clearing the query groups again");

  open(false);
  check(!headed("open") && headed("share") &&
            row("Getting started · Plant a row").help.empty(),
        "other pickers separate their categories and keep the prefix");
}

} // namespace

int main() {
  return run_cases("workbench_views_table_dialog_test.cpp", {
          {"table", table_renders_the_window_and_dispatches_interactions},
          {"table navigation and empty results",
           table_reveals_clipped_columns_and_distinguishes_empty_filters},
          {"mounted table input and source scope",
           mounted_table_routes_input_and_scopes_queries},
          {"mounted table capture and lifecycle",
           mounted_table_releases_capture_and_pending_navigation},
          {"view button alignment",
           view_buttons_center_rendered_lines_across_wrapped_rows},
          {"jobs and dialog",
           jobs_and_dialog_dispatch_commands_and_one_response_per_revision},
          {"context menu", context_menu_stays_in_bounds_and_closes},
          {"menu typeahead", menu_typeahead_moves_focus_without_filtering},
          {"grouped picker", grouped_picker_heads_its_categories},
  });
}
