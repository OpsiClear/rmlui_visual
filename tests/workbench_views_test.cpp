#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/agent_pane.hpp>
#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/preferences_editor.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/table_pane.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_manifest.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include "../core/workbench/src/collection_view.hpp"
#include "../core/workbench/src/system_fonts.hpp"
#include "../core/workbench/src/text_font_engine.hpp"
#include "canvas_harness.hpp"
#include "check.hpp"
#include "workbench_chrome.hpp"
#include "workbench_hosts.hpp"
#include "workbench_navigation.hpp"
#include "workbench_semantics.hpp"
#include "workbench_states.hpp"
#include "workbench_visual.hpp"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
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
using Json = nlohmann::json;

namespace {

void collection_accessibility_replaces_a_multi_selection() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "objects", h.workbench_frame());
  CollectionSnapshot rows{"objects",
                          "Objects",
                          CollectionState::Ready,
                          {},
                          {{"a", "Alpha"}, {"b", "Beta"}}};
  rows.multiple = true;
  rows.scope = "one";
  const Rect box{0, 0, 320, 160};
  view.present(rows, box, h.workbench_frame(), true);
  view.select_rows("a", [](std::string_view row) { return row == "a"; });
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  const auto &a =
      parity::semantics::node(frame, AccessibleRole::ListItem, "Alpha");
  const auto &b =
      parity::semantics::node(frame, AccessibleRole::ListItem, "Beta");
  std::vector<AccessibilityRequest> changes{
      {AccessibleAction::RemoveSelection, a.id, {}},
      {AccessibleAction::AddSelection, b.id, {}}};
  auto requests = changes;
  check(view.submit_accessibility(requests),
        "the mounted collection accepted the selection replacement");
  const auto remove = view.take_interaction(), add = view.take_interaction();
  check(remove && remove->ctrl && remove->row == "a" && add && add->ctrl &&
            add->row == "b" && !view.take_interaction(),
        "a native selection replacement removes Alpha and adds Beta exactly "
        "once");
  check(view.submit_accessibility(changes),
        "the replacement was queued before rebinding");
  rows.scope = "two";
  view.present(rows, box, h.workbench_frame(), true);
  check(!view.take_interaction(), "a replacement document with the same row "
                                  "IDs does not inherit pending toggles");
}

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

struct DockReplay {
  CanvasHarness harness{1, 900, 560};
  Workbench &wb = harness.workbench();
  ViewLayout layout{{}};

  DockReplay() {
    wb.set_toolbar_visible(false);
    wb.place_rail(0, 0, 560);
  }

  Rect tab(std::string_view mount, ViewHeaderAction action,
           std::string_view id) const {
    const auto box =
        wb.bounds(view_mount_control_id(mount, view_header_id(action, id)));
    check(box.width > 0 && box.height > 0,
          "the requested dock handle must be on screen");
    return box;
  }

  void press(Rect box) {
    wb.input({box.x + box.width / 2, box.y + box.height / 2, 0, true}, &layout);
  }

  Rect hover(Rect box, float x = .25f, float y = .5f) {
    wb.input({box.x + x * box.width, box.y + y * box.height}, &layout);
    return wb.view_drop_indicator();
  }

  void release(Rect box, float x = .25f, float y = .5f) {
    wb.input({box.x + x * box.width, box.y + y * box.height, 0, false, true},
             &layout);
  }

  bool no_move() {
    return !wb.view_drag_active() && wb.view_drop_indicator().width == 0 &&
           !wb.take_view_placement() && !wb.take_container_placement() &&
           wb.take_editor_tab_gestures().empty();
  }
};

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

void require_fields(const Json &object, const char *path,
                    std::initializer_list<const char *> fields) {
  for (const auto &[name, value] : object.items())
    if (std::find(fields.begin(), fields.end(), name) == fields.end())
      throw std::runtime_error(std::string(path) + ": unexpected field " +
                               name);
  for (const auto *name : fields)
    if (!object.contains(name))
      throw std::runtime_error(std::string(path) + ": missing field " + name);
}

template <typename T>
void expect(const std::string &what, const T &expected, const T &actual) {
  if (expected != actual)
    throw std::runtime_error(what + ": expected " + Json(expected).dump() +
                             ", got " + Json(actual).dump());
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

TableSnapshot mounted_records() {
  TableSnapshot page;
  page.view_id = "records";
  page.columns = {{"name", "Name", false, true, 140},
                  {"score", "Score", true},
                  {"notes", "Notes", false, true, 420}};
  for (int i = 0; i < 30; ++i) {
    const auto id = std::to_string(i);
    page.rows.push_back(
        {id, {{"Row " + id, {}}, {id, double(i)}, {"Text", {}}}});
  }
  page.total_rows = page.total_unfiltered = page.rows.size();
  return page;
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
  pane.place({140, 36, 246, 420});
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

struct WorkbenchChecks {
  CanvasHarness &h;
  const Json &fixture;

  void control(const std::string &name, Rml::Element *element) const {
    if (!element)
      throw std::runtime_error(name +
                               ": expected a rendered control, got none");
    expect(name + " visible", true, element->IsVisible(true));
    const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
    if (!(size.x > 0 && size.y > 0))
      throw std::runtime_error(name + ": expected a nonempty box, got " +
                               std::to_string(size.x) + " x " +
                               std::to_string(size.y));

    const auto &metrics = fixture.at("metrics");
    if (const auto it = metrics.find(name); it != metrics.end()) {
      const auto &token = it->get_ref<const std::string &>();
      try {
        const float px = design_metric(h.body(), token) *
                         h.context().GetDensityIndependentPixelRatio();
        expect(name + " height in px (" + token + ")", px, size.y);
      } catch (const std::invalid_argument &error) {
        throw std::runtime_error(name + ": " + error.what());
      }
    }

    const auto &backgrounds = fixture.at("backgrounds");
    if (const auto it = backgrounds.find(name); it != backgrounds.end()) {
      const auto &role = it->get_ref<const std::string &>();
      const auto expected = h.workbench().theme_color(role);
      if (!expected)
        throw std::runtime_error(
            name + ": expected a resolved background, got no color for " +
            role);
      const auto actual = element->GetComputedValues().background_color();
      expect(name + " background (" + role + ")", css_color(*expected),
             css_color({double(actual.red), double(actual.green),
                        double(actual.blue), actual.alpha / 255.0}));
    }
  }

  void context_menu() const {
    const auto &spec = fixture.at("menu");
    std::vector<ContextMenuItem> items;
    std::vector<std::string> invoked;
    ActionRegistry actions;
    for (const auto &item : spec.at("items").get_ref<const Json::array_t &>()) {
      require_fields(item, "menu.items", {"id", "label", "enabled"});
      items.push_back({item.at("id").get<std::string>(),
                       item.at("label").get<std::string>(),
                       item.at("enabled").get<bool>()});
      const auto &entry = items.back();
      actions.add({entry.action_id, entry.label},
                  [&invoked, id = entry.action_id] { invoked.push_back(id); });
    }
    ContextMenu menu(h.body(), actions);
    menu.open(20, 20, {0, 0, 640, 480}, items);
    h.frame();
    auto *popup = h.body().QuerySelector(".rv-context-menu");
    control("menu", popup);
    Rml::ElementList buttons;
    popup->QuerySelectorAll(buttons, ".rv-context-item");
    expect("menu item count", items.size(), buttons.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
      control("menuItem", buttons[i]);
      expect("menu " + items[i].action_id + " label", items[i].label,
             parity::semantics::single_line(*buttons[i], ".rv-context-label"));
      expect("menu " + items[i].action_id + " enabled", items[i].enabled,
             !buttons[i]->HasAttribute("disabled"));
    }

    const auto focus = [&](const std::string &step, const Json &expected) {
      expect("menu open after " + step, true, menu.is_open());
      expect("menu invocations after " + step, std::vector<std::string>{},
             invoked);
      const auto at = std::find(buttons.begin(), buttons.end(),
                                h.context().GetFocusElement());
      const auto &id = expected.get_ref<const std::string &>();
      if (at == buttons.end())
        throw std::runtime_error("menu focus after " + step + ": expected " +
                                 id + ", got no focused item");
      expect("menu focus after " + step, id,
             items[static_cast<std::size_t>(at - buttons.begin())].action_id);
    };
    const auto press = [&](Rml::Input::KeyIdentifier key) {
      h.context().ProcessKeyDown(key, 0);
      h.context().ProcessKeyUp(key, 0);
      h.context().Update();
    };
    focus("open", spec.at("initialFocus"));
    const auto &steps = spec.at("steps").get_ref<const Json::array_t &>();
    check(!steps.empty(),
          "menu.steps: expected keyboard navigation, got no steps");
    for (const auto &step : steps) {
      require_fields(step, "menu.steps", {"key", "focus"});
      const auto &key = step.at("key").get_ref<const std::string &>();
      if (key == "ArrowUp")
        press(Rml::Input::KI_UP);
      else if (key == "ArrowDown")
        press(Rml::Input::KI_DOWN);
      else if (key == "Home")
        press(Rml::Input::KI_HOME);
      else if (key == "End")
        press(Rml::Input::KI_END);
      else
        throw std::runtime_error("menu.steps: unexpected key " + key);
      focus(key, step.at("focus"));
    }
    press(Rml::Input::KI_RETURN);
    expect("menu open after Enter", false, menu.is_open());
    const auto *remaining = h.body().QuerySelector(".rv-context-menu");
    expect("menu visible after Enter", false,
           remaining && remaining->IsVisible(true));
    expect("menu actions after Enter",
           std::vector<std::string>{spec.at("accept").get<std::string>()},
           invoked);
  }

  void run() const {
    {
      TableView table(h.body(), {});
      TableSnapshot snapshot;
      snapshot.view_id = "records";
      snapshot.columns = {{"name", "Name"}};
      snapshot.rows = {{"row", {{"Sample", {}}}}};
      snapshot.total_rows = snapshot.total_unfiltered = snapshot.rows.size();
      table.update(snapshot);
      h.context().Update();
      table.layout();
      h.frame();
      control("tableRow", h.body().QuerySelector(".rv-table-row"));
      control("tableFilter", h.body().QuerySelector(".rv-table-filter"));
    }
    {
      JobsViewPane jobs(h.body(), {});
      jobs.update(
          {"tasks", 1, {{"running", "Build", "Working", "", 0.4, true}}});
      h.frame();
      control("jobProgress", h.body().QuerySelector(".rv-job-progress"));
      control("jobFill", h.body().QuerySelector(".rv-job-fill"));
    }
    {
      DialogOverlay dialog(h.body(), {});
      DialogState state;
      state.id = "request";
      state.open = true;
      state.kind = DialogKind::Prompt;
      dialog.update(state);
      h.frame();
      control("dialogInput", h.body().QuerySelector(".rv-dialog-input"));
    }
    context_menu();
  }
};

Json read_fixture(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("Cannot open fixture: " + path);
  return Json::parse(input);
}

void workbench_ui_matches_fixture(const char *path) {
  const auto fixture = read_fixture(path);
  require_fields(fixture, "workbench_ui",
                 {"themes", "metrics", "backgrounds", "menu"});
  require_fields(
      fixture.at("metrics"), "metrics",
      {"tableRow", "tableFilter", "menuItem", "dialogInput", "jobProgress"});
  require_fields(fixture.at("backgrounds"), "backgrounds",
                 {"tableFilter", "menu", "dialogInput", "jobFill"});
  require_fields(fixture.at("menu"), "menu",
                 {"items", "initialFocus", "steps", "accept"});

  const auto &names = contract::builtin_themes;
  const auto &catalog = builtin_color_themes();
  const Settings settings(workbench_appearance_settings());
  const auto &picker = *settings.find(theme_setting);
  check(fixture.at("themes").size() == names.size() &&
            catalog.size() == names.size() &&
            picker.choices.size() == names.size(),
        "the UI and native settings must cover every built-in theme");
  std::array<bool, contract::builtin_themes.size()> seen{};
  CanvasHarness h{1, 640, 480};
  h.add_content_sheet(workbench_views_stylesheet);
  h.body().SetProperty("height", "100%");
  for (const auto &entry :
       fixture.at("themes").get_ref<const Json::array_t &>()) {
    const auto &name = entry.get_ref<const std::string &>();
    const auto at = std::find(names.begin(), names.end(), name);
    const auto index = static_cast<std::size_t>(at - names.begin());
    if (at == names.end() || seen[index])
      throw std::runtime_error("Unexpected or duplicate theme " + name);
    seen[index] = true;
    const auto &theme = catalog[index];
    const auto &choice = picker.choices[index];
    check(find_builtin_color_theme(choice) == theme.theme &&
              PreferencesEditor::choice_label(picker, choice) == theme.label,
          "a settings row shows or selects the wrong palette");
    h.set_theme(theme.theme);
    for (const float ratio : {1.f, 2.f}) {
      if (h.context().GetDensityIndependentPixelRatio() != ratio)
        h.set_dp_ratio(ratio);
      try {
        expect("theme type", builtin_color_theme(theme.theme).type,
               h.workbench().theme_type());
        check(h.workbench().theme_label() == theme.label,
              "the active label did not follow the theme");
        WorkbenchChecks{h, fixture}.run();
      } catch (const std::exception &error) {
        throw std::runtime_error(name + " at " + std::to_string(ratio) +
                                 "x: " + error.what());
      }
    }
  }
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

void opengl_clear_preserves_filtered_tooltip_transparency() {
  CanvasHarness h{1, 900, 600};
  h.body().SetProperty("display", "block");
  h.body().SetProperty("width", "100%");
  h.body().SetProperty("height", "100%");
  h.body().SetProperty("background-color", "#336699");

  StatusBarSnapshot sb;
  sb.id = "test.status";
  sb.label = "Status";
  sb.items = {
      {"zoom", "100%", "", "Fit Diagram", "fit", true, true, false,
       StatusAlignment::Right},
  };
  const Rect sb_slot{0.f, 575.f, 900.f, 25.f};
  auto &wb = h.workbench();
  h.frame([&] { wb.place_status_bar(sb_slot, sb); });

  const Rect btn = wb.bounds(status_control_id("zoom"));
  check(btn.width > 0.f && btn.height > 0.f, "Status bar button bounds exist");
  wb.input({btn.x + btn.width * 0.5f, btn.y + btn.height * 0.5f, 0.f});
  h.frame([&] { wb.place_status_bar(sb_slot, sb); });

  const Rect tip = wb.bounds("tooltip");
  check(tip.width > 0.f && tip.width < 280.f && tip.height > 0.f &&
            tip.height < 48.f,
        "Status tooltip stays compact instead of filling large box");

  auto near_px = [](std::uint8_t a, std::uint8_t b) {
    return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= 3;
  };
  const auto bg_far = h.pixel(120, 300);
  const int outside_x = std::clamp(static_cast<int>(tip.x) - 24, 16, 880);
  const int outside_y = std::clamp(static_cast<int>(tip.y) - 24, 48, 560);
  const auto bg_near_tip = h.pixel(outside_x, outside_y);
  check(near_px(bg_far[0], 51) && near_px(bg_far[1], 102) &&
            near_px(bg_far[2], 153),
        "Content background renders expected #336699 color");
  check(near_px(bg_near_tip[0], 51) && near_px(bg_near_tip[1], 102) &&
            near_px(bg_near_tip[2], 153),
        "Filtered #tooltip layer preserves transparent surroundings over "
        "content");
  check(h.log.empty(), "Tooltip GL clear test logged no RmlUi errors");
}

void closed_picker_leaves_no_pixels_in_a_shadow() {
  const CollectionSnapshot files{
      "files", "Files", CollectionState::Ready, {}, {{"one", "One"}}};
  std::vector<std::string> ids;
  for (int i = 0; i < 20; ++i)
    ids.push_back("Command " + std::to_string(i));
  std::vector<CommandContribution> commands;
  for (const auto &id : ids)
    commands.push_back({id, id});
  OverlayWidgetSpec notice;
  notice.id = "notice";
  notice.title = "Saved";
  const auto pixels = [&](bool after_picker) {
    CanvasHarness h{1, 640, 480};
    auto &wb = h.workbench();
    const auto frame = [&](bool notify) {
      h.frame([&] {
        // Its clipping region is still in effect when the notice is drawn.
        wb.place_collection(files, {0, 0, 160, 480}, "files");
        if (notify)
          wb.place_overlay(notice, {0, 0, 640, 480});
      });
    };
    frame(false);
    if (after_picker) {
      wb.open_quick_pick({"Run a command", "No matching commands"});
      wb.place_quick_pick(commands, {180, 0, 440, 480});
      wb.render_quick_pick(640, 480);
      wb.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
      wb.take_quick_pick_result();
    }
    frame(true);
    return h.pixels();
  };
  check(pixels(true) == pixels(false),
        "a notice where a picker was looks like any other");
}

void collection_honors_snapshot_primary_id() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "nav", h.workbench_frame());
  const Rect box{0, 0, 280, 160};

  CollectionSnapshot s1{"nav",
                        "Views",
                        CollectionState::Ready,
                        {},
                        {{"r1", "First"}, {"r2", "Second"}, {"r3", "Third"}}};
  s1.primary_id = "r2";
  s1.selected_ids = {"r2"};
  view.present(s1, box, h.workbench_frame(), false);
  check(view.selection() == "r2",
        "CollectionView honors snapshot.primary_id on initial present");

  CollectionSnapshot s2 = s1;
  s2.primary_id = "r3";
  s2.selected_ids = {"r3"};
  view.present(s2, box, h.workbench_frame(), false);
  check(view.selection() == "r3",
        "CollectionView updates selection when snapshot.primary_id changes");
}

void controller_hides_inactive_sidebar_collections() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container({"explorer",
                                 "Explorer",
                                 "$(search)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 true,
                                 true});
  controller.register_container({"outline",
                                 "Outline",
                                 "$(layers)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 false,
                                 true});

  auto reg_col = [&](const char *id, const char *container, const char *title) {
    ViewPaneDescriptor d;
    d.id = id;
    d.container = container;
    d.title = title;
    d.default_area = ViewArea::PrimarySideBar;
    d.fixed_container = true;
    d.collection = [id = std::string(id), title = std::string(title)]() {
      return std::make_shared<CollectionSnapshot>(CollectionSnapshot{
          id, title, CollectionState::Ready, {}, {{"row1", "Row One"}}});
    };
    controller.register_view(std::move(d));
  };
  reg_col("views", "explorer", "Views");
  reg_col("groups", "explorer", "Subsystems");
  reg_col("outline_view", "outline", "Outline View");

  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("views").width > 0.f &&
            wb.collection_bounds("groups").width > 0.f,
        "Initial stacked Explorer views are visible");
  check(wb.collection_bounds("outline_view").width <= 0.f,
        "Inactive Outline collection is initially hidden");

  const Rect outline_btn = wb.bounds("outline");
  wb.input({outline_btn.x + outline_btn.width * 0.5f,
            outline_btn.y + outline_btn.height * 0.5f, 0, true},
           &layout);
  wb.input({outline_btn.x + outline_btn.width * 0.5f,
            outline_btn.y + outline_btn.height * 0.5f, 0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("outline_view").width > 0.f,
        "Outline collection appears after clicking Outline activity");
  check(wb.collection_bounds("views").width <= 0.f &&
            wb.collection_bounds("groups").width <= 0.f,
        "Stacked Explorer collections are hidden when switching to Outline");

  const Rect exp_btn = wb.bounds("explorer");
  wb.input({exp_btn.x + exp_btn.width * 0.5f, exp_btn.y + exp_btn.height * 0.5f,
            0, true},
           &layout);
  wb.input({exp_btn.x + exp_btn.width * 0.5f, exp_btn.y + exp_btn.height * 0.5f,
            0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.collection_bounds("views").width > 0.f &&
            wb.collection_bounds("groups").width > 0.f,
        "Explorer collections reappear when switching back to Explorer");
  check(wb.collection_bounds("outline_view").width <= 0.f,
        "Outline collection hides when switching back to Explorer");
}

void controller_stack_sash_and_square_collection_rows() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container({"explorer",
                                 "Explorer",
                                 "$(search)",
                                 ViewArea::PrimarySideBar,
                                 {},
                                 true,
                                 true});
  for (const char *id : {"views", "groups"}) {
    ViewPaneDescriptor d;
    d.id = id;
    d.container = "explorer";
    d.title = id;
    d.default_area = ViewArea::PrimarySideBar;
    d.fixed_container = true;
    d.collection = [id = std::string(id)]() {
      return std::make_shared<CollectionSnapshot>(CollectionSnapshot{
          id, id, CollectionState::Ready, {}, {{"r1", "Row One"}}});
    };
    controller.register_view(std::move(d));
  }

  h.frame([&] {
    controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  });

  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  Rml::ElementList rows;
  doc->QuerySelectorAll(rows, ".workbench-collection .collection-row");
  check(!rows.empty(), "Mounted collection rows exist");
  check(rows.front()->IsClassSet("collection-row"),
        "Mounted collection rows carry expected class");

  const Rect top_box = wb.collection_bounds("views");
  const Rect bot_box = wb.collection_bounds("groups");
  check(top_box.width > 0.f && bot_box.y > top_box.y + top_box.height,
        "Stacked collections are separated by ViewStack section header");
  const auto &stack_sections = controller.stack_for("explorer").sections();
  check(stack_sections.size() == 2 &&
            std::abs(stack_sections[1].header.y -
                     (stack_sections[0].body.y +
                      stack_sections[0].body.height)) <= 1.f,
        "Stacked ViewStack section header sits flush without carving a blank "
        "sash gap");
  const float sx = top_box.x + top_box.width * 0.5f;
  const float sy = top_box.y + top_box.height;
  check(controller.stack_sash_contains(sx, sy),
        "Controller detects ViewStack sash at boundary between sections");

  const float initial_top_weight = layout.stack_weight("views");
  check(controller.input(wb, {sx, sy, 0.f, true}, 0),
        "Controller captures pointer down on ViewStack sash");
  check(controller.stack_resizing(),
        "ViewStack enters resizing state on sash press");
  check(controller.input(wb, {sx, sy + 40.f, 0.f, false, false}, 0),
        "Controller routes sash drag");
  check(controller.input(wb, {sx, sy + 40.f, 0.f, false, true}, 0),
        "Controller completes sash drag");
  check(!controller.stack_resizing(),
        "ViewStack exits resizing state on release");
  check(layout.stack_weight("views") > initial_top_weight,
        "Dragging ViewStack sash downward increases top weight");
}

void controller_primary_sidebar_never_orphans_containers() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_layout_actions("menubar.view", "palette");

  // 1. Empty PrimarySideBar -> zero activity strip width; Panel actions hidden
  // when no Panel views exist.
  const WorkbenchLayout empty_geom =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(empty_geom.activity_bar.width <= 0.f,
        "Empty PrimarySideBar does not reserve a blank Activity Bar strip");
  check(!actions.status("workbench.panel.position.bottom").visible &&
            !actions.status("workbench.panel.align.editor").visible,
        "Panel layout actions are hidden when no Panel views are registered");
  check(!controller.area_status(ViewArea::SecondarySideBar).enabled &&
            !controller.toggle_area(ViewArea::SecondarySideBar),
        "Empty SecondarySideBar disables toggle_area cleanly");

  // 2. Register a PrimarySideBar view WITHOUT calling register_container() ->
  // fallback Activity Bar destination.
  ViewPaneDescriptor implicit_primary;
  implicit_primary.id = "host.left_tree";
  implicit_primary.container = "host.left_container";
  implicit_primary.title = "Left Tree";
  implicit_primary.default_area = ViewArea::PrimarySideBar;
  implicit_primary.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.left_tree",
                           "Left Tree",
                           CollectionState::Ready,
                           {},
                           {{"r1", "Row 1"}}});
  };
  controller.register_view(std::move(implicit_primary));

  // 3. Register a movable SecondarySideBar container even with
  // show_in_activity_bar=false and glyph=$(tune).
  controller.register_container({"host.inspector",
                                 "Inspector",
                                 "$(tune)",
                                 ViewArea::SecondarySideBar,
                                 {},
                                 false,
                                 false});
  ViewPaneDescriptor insp;
  insp.id = "host.insp_view";
  insp.container = "host.inspector";
  insp.title = "Inspector";
  insp.default_area = ViewArea::SecondarySideBar;
  insp.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.insp_view",
                           "Inspector",
                           CollectionState::Ready,
                           {},
                           {{"i1", "Item 1"}}});
  };
  controller.register_view(std::move(insp));

  const WorkbenchLayout with_left =
      controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(with_left.activity_bar.width > 0.f &&
            wb.bounds("host.left_container").width > 0.f,
        "Implicit PrimarySideBar container receives fallback Activity Bar "
        "button");
  check(wb.bounds("host.inspector").width <= 0.f,
        "SecondarySideBar container stays off Activity Bar while in "
        "SecondarySideBar");
  check(controller.area_status(ViewArea::PrimarySideBar).enabled &&
            controller.area_status(ViewArea::PrimarySideBar).checked,
        "area_status reports enabled & checked for populated open "
        "PrimarySideBar");

  // 4. Move Inspector into PrimarySideBar -> immediately gains Activity Bar
  // button with its glyph.
  check(layout.place_container({"host.inspector", ViewArea::PrimarySideBar}),
        "Movable Inspector container docks into PrimarySideBar");
  layout.select_container(ViewArea::PrimarySideBar, "host.left_container");
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  const Rect insp_btn = wb.bounds("host.inspector");
  check(insp_btn.width > 0.f,
        "Moved PrimarySideBar container appears on Activity Bar");

  wb.input({insp_btn.x + insp_btn.width * 0.5f,
            insp_btn.y + insp_btn.height * 0.5f, 0, true},
           &layout);
  wb.input({insp_btn.x + insp_btn.width * 0.5f,
            insp_btn.y + insp_btn.height * 0.5f, 0, false, true},
           &layout);
  controller.dispatch(wb);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(layout.selected_container(ViewArea::PrimarySideBar) ==
                "host.inspector" &&
            wb.collection_bounds("host.insp_view").width > 0.f,
        "Clicking moved container Activity Bar icon activates it");

  // 5. Move Inspector back to SecondarySideBar -> leaves Activity Bar;
  // toggle_area works symmetrically.
  check(layout.place_container({"host.inspector", ViewArea::SecondarySideBar}),
        "Inspector returns to SecondarySideBar");
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  check(wb.bounds("host.inspector").width <= 0.f,
        "Returned SecondarySideBar container leaves Activity Bar");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            layout.collapsed(ViewArea::PrimarySideBar),
        "toggle_area collapses PrimarySideBar cleanly");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            !layout.collapsed(ViewArea::PrimarySideBar),
        "toggle_area expands PrimarySideBar cleanly");

  // 6. Closing the only PrimarySideBar view keeps area_status enabled
  // (unchecked) and toggle_area reopens it.
  layout.close("host.left_tree");
  const ActionStatus closed_stat =
      controller.area_status(ViewArea::PrimarySideBar);
  check(closed_stat.enabled && !closed_stat.checked,
        "Closed PrimarySideBar view keeps toggle enabled and unchecked");
  check(controller.toggle_area(ViewArea::PrimarySideBar) &&
            layout.selected(ViewArea::PrimarySideBar) == "host.left_tree",
        "toggle_area reopens closed PrimarySideBar view");

  // 7. Dynamic badge callback on ContainerDescriptor surfaces live badge in
  // ActivityBar without direct add_destination.
  int badge_n = 7;
  controller.register_container(
      {"host.badge_box",
       "Badges",
       "$(notifications)",
       ViewArea::PrimarySideBar,
       {},
       false,
       true,
       [&badge_n] { return std::to_string(badge_n); }});
  ViewPaneDescriptor badge_view;
  badge_view.id = "host.badge_view";
  badge_view.container = "host.badge_box";
  badge_view.title = "Badges";
  badge_view.default_area = ViewArea::PrimarySideBar;
  badge_view.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"host.badge_view",
                           "Badges",
                           CollectionState::Ready,
                           {},
                           {{"b1", "Alert"}}});
  };
  controller.register_view(std::move(badge_view));
  const auto items_with_badge = controller.activity_bar().present();
  const auto badge_it = std::find_if(
      items_with_badge.begin(), items_with_badge.end(),
      [](const ActivityItem &item) { return item.id == "host.badge_box"; });
  check(badge_it != items_with_badge.end() && badge_it->badge == "7",
        "ContainerDescriptor dynamic badge surfaced on ActivityBar");
}

void collection_hides_unreadable_narrow_detail_slivers() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "narrowtest", h.workbench_frame());
  CollectionSnapshot snap{"narrowtest",
                          "Narrow Test",
                          CollectionState::Ready,
                          {},
                          {
                              {"long",
                               "Extremely Long Architecture Overview Label "
                               "That Fills A Narrow Strip",
                               "Verified Static"},
                              {"short", "Node", "OK"},
                          }};
  view.present(snap, {0.f, 0.f, 180.f, 120.f}, h.workbench_frame(), false);
  auto *root =
      doc->GetElementById(std::string(CollectionView::root_id) + "-narrowtest");
  check(root != nullptr, "Narrow CollectionView mounted root");
  Rml::ElementList narrow_details;
  root->GetElementsByClassName(narrow_details, "collection-detail");
  check(narrow_details.size() == 2 &&
            narrow_details[0]->IsClassSet("detail-hidden"),
        "Unreadable narrow detail sliver is hidden cleanly via .detail-hidden");

  view.present(snap, {0.f, 0.f, 520.f, 120.f}, h.workbench_frame(), false);
  Rml::ElementList wide_details;
  root->GetElementsByClassName(wide_details, "collection-detail");
  check(wide_details.size() == 2 &&
            !wide_details[0]->IsClassSet("detail-hidden") &&
            wide_details[0]->GetBox().GetSize(Rml::BoxArea::Border).x >= 18.f,
        "Widening CollectionView restores previously hidden detail text");

  for (int i = 0; i < 20; ++i)
    snap.rows.push_back({"row:" + std::to_string(i), "Other"});
  snap.rows.push_back({"last", snap.rows.front().title, "Verified Static"});
  view.present(snap, {0, 0, 180, 120}, h.workbench_frame(), true);
  check(view.focus(collection_control_id("narrowtest", "last", "narrowtest"),
                   true) &&
            root->GetContext()->GetFocusElement()->QuerySelector(
                ".collection-detail.detail-hidden"),
        "keyboard reveal fits a newly mounted row before the next placement");
}

void collection_keeps_short_details_and_counts_at_fractional_scales() {
  for (const float ratio : {1.f, 1.1f, 1.25f, 1.75f}) {
    const auto require = [&](bool condition, const std::string &message) {
      if (!condition)
        throw std::runtime_error(message + " at scale " +
                                 std::to_string(ratio));
    };
    // RmlUi's own ellipsis rule: the line must fit the content and padding.
    const auto complete = [](Rml::Element &element, const std::string &text) {
      const auto &box = element.GetBox();
      return Rml::ElementUtilities::GetStringWidth(&element, text) <=
             box.GetSize().x +
                 box.GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Right);
    };
    CanvasHarness h{ratio, 900, 700};
    CollectionView view;
    auto *doc =
        Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
    view.attach(*doc, "short", h.workbench_frame());
    auto *root =
        doc->GetElementById(std::string(CollectionView::root_id) + "-short");
    const auto part = [&](const char *selector) -> Rml::Element & {
      auto *element = root->QuerySelector(selector);
      require(element != nullptr, std::string("missing ") + selector);
      return *element;
    };
    CollectionSnapshot snap{"short",
                            "Short",
                            CollectionState::Ready,
                            {},
                            {{"find", "Find in project", "Ctrl+P"},
                             {"role", "Role", "Actor"},
                             {"runs", "Recordings", "12"},
                             {"issues", "Open issues", "1"}}};
    snap.tree = true;
    snap.rows[2].badge = "1427";
    // Layout rounds down only for some text widths, which change with scale.
    for (std::size_t i = 1; i <= 10; ++i)
      snap.rows.push_back(
          {"width:" + std::to_string(i), "Width", std::string(i, 'l')});
    const float wide = 420 * ratio;
    view.present(snap, {20, 20, wide, 660}, h.workbench_frame(), true);

    Rml::ElementList texts;
    root->GetElementsByClassName(texts, "collection-detail");
    require(texts.size() == snap.rows.size(), "not every detail is mounted");
    for (std::size_t i = 0; i < texts.size(); ++i)
      require(!texts[i]->IsClassSet("detail-hidden") &&
                  complete(*texts[i], snap.rows[i].detail),
              "a roomy row cut \"" + snap.rows[i].detail + "\"");
    Rml::ElementList titles;
    root->GetElementsByClassName(titles, "collection-title");
    require(titles.size() == snap.rows.size(), "not every title is mounted");
    for (std::size_t i = 0; i < titles.size(); ++i)
      require(titles[i]->GetBox().GetSize().x > 0 &&
                  complete(*titles[i], snap.rows[i].title),
              "a roomy row cut its title \"" + snap.rows[i].title + "\"");
    texts.insert(texts.end(), titles.begin(), titles.end());
    auto &count = part(".collection-badge span");
    require(complete(count, snap.rows[2].badge), "a roomy row cut its badge");
    texts.push_back(&count);

    h.frame();
    const auto drawn = h.pixels();
    const auto stride = static_cast<std::size_t>(h.workbench_frame().width);
    for (auto *element : texts) {
      const auto at = element->GetAbsoluteOffset(Rml::BoxArea::Content);
      const auto size = element->GetBox().GetSize();
      // RmlUi rounds the text's origin, and layout can leave its width a
      // fraction short of a whole pixel.
      const auto left = static_cast<std::size_t>(std::lround(at.x)),
                 top = static_cast<std::size_t>(std::lround(at.y)),
                 width = static_cast<std::size_t>(std::lround(size.x)),
                 height = static_cast<std::size_t>(std::lround(size.y));
      const auto *corner = &drawn[4 * (top * stride + left)];
      bool ink = false;
      for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x)
          ink |= !std::equal(corner, corner + 4,
                             &drawn[4 * ((top + y) * stride + left + x)]);
      require(ink, "no ink for \"" + element->GetInnerRML() + "\"");
    }
    // Clipped overflow never draws an ellipsis, so it is the complete text.
    // RmlUi regenerates the text only on layout, which min-width triggers.
    for (auto *element : texts) {
      element->SetProperty("text-overflow", "clip");
      element->SetProperty("min-width", "1px");
    }
    h.frame();
    require(h.pixels() == drawn,
            "a title, short detail or count was abbreviated");

    snap.rows = {{"only", "Open issues", "High confidence"}};
    const auto resize = [&](float width) {
      view.present(snap, {20, 20, width, 200}, h.workbench_frame(), true);
    };
    resize(wide);
    const float chrome = wide - part(".collection-label").GetOffsetWidth();
    // The margin box is the space a part takes in the row, without its slack.
    const auto space = [&](const char *selector) {
      return part(selector).GetBox().GetSize(Rml::BoxArea::Margin).x;
    };
    const float name = space(".collection-title");
    require(name > 0, "the title has no width");
    const auto keeps_name = [&] {
      return std::abs(space(".collection-title") - name) < .1f &&
             complete(part(".collection-title"), snap.rows[0].title);
    };
    const float gap = part(".collection-detail")
                          .GetBox()
                          .GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Left);
    resize(chrome + name + space(".collection-detail") - 10 * ratio);
    auto &detail = part(".collection-detail");
    require(keeps_name() && !detail.IsClassSet("detail-hidden") &&
                !complete(detail, snap.rows[0].detail),
            "a readable detail did not give way before the title");
    resize(chrome + name + gap + 10 * ratio);
    require(keeps_name() && detail.IsClassSet("detail-hidden"),
            "an unreadable detail fragment stayed beside the title");
    resize(wide);
    require(!detail.IsClassSet("detail-hidden") &&
                complete(detail, snap.rows[0].detail),
            "widening did not restore the complete detail");

    snap.rows[0].detail = "1";
    resize(wide);
    resize(chrome + name + space(".collection-detail"));
    auto &single = part(".collection-detail");
    require(keeps_name() && !single.IsClassSet("detail-hidden") &&
                complete(single, "1"),
            "a complete one-digit count was hidden for being narrow");

    snap.tree = false;
    snap.rows = {{"long", "A name far longer than this narrow list can show"}};
    snap.rows[0].badge = "12";
    resize(160 * ratio);
    auto &title = part(".collection-title");
    require(complete(part(".collection-badge span"), "12") &&
                !complete(title, snap.rows[0].title) &&
                title.GetBox().GetSize().x >=
                    design_metric(*root, "--size-icon-s") * ratio &&
                title.GetAbsoluteLeft() + title.GetOffsetWidth() <=
                    part(".collection-badge").GetAbsoluteLeft(),
            "a long name squeezed the short count beside it");
  }
}

void collection_stacks_and_wraps_tree_labels() {
  CanvasHarness h{1, 720, 520};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "notes", h.workbench_frame());
  const std::string token = "org.example.component:abcdefghijklmno-1234567890:"
                            "abcdefghijklmno-1234567890";
  CollectionSnapshot snap{
      "notes",
      "Notes",
      CollectionState::Ready,
      {},
      {{"group", "Group"},
       {"summary", token,
        "Confidence and a description that cannot fit beside the title",
        "group", 1},
       {"text", token, "Read the full text before moving to the next item",
        "group", 1},
       {"after", "After", {}, "group", 1}}};
  snap.tree = true;
  snap.rows[0].expanded = true;
  snap.rows[1].badge = "11 cases";
  const auto box = [&](std::string_view row) {
    return view.bounds(collection_control_id("notes", row, "notes"), 1);
  };
  const Rect narrow{10, 10, 220, 480};
  view.present(snap, narrow, h.workbench_frame(), true);
  const float pitch = box("summary").height;
  snap.rows[1].layout = CollectionRowLayout::Stacked;
  snap.rows[2].layout = CollectionRowLayout::Wrapped;
  view.present(snap, narrow, h.workbench_frame(), true);
  auto *root =
      doc->GetElementById(std::string(CollectionView::root_id) + "-notes");
  Rml::ElementList rows;
  root->GetElementsByClassName(rows, "collection-row");
  check(rows.size() == 4 && box("group").height == pitch &&
            box("after").height == pitch,
        "a layout-only snapshot change leaves its ordinary siblings at the "
        "original pitch");
  auto *title = rows[1]->QuerySelector(".collection-title");
  auto *detail = rows[1]->QuerySelector(".collection-detail");
  auto *badge = rows[1]->QuerySelector(".collection-badge");
  check(badge->GetBox().GetSize(Rml::BoxArea::Content).x >=
            Rml::ElementUtilities::GetStringWidth(badge, snap.rows[1].badge),
        "a stacked row leaves room for the complete multi-word count badge");
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  check(std::any_of(frame.controls.begin(), frame.controls.end(),
                    [&](const AccessibleControl &item) {
                      return item.role == AccessibleRole::TreeItem &&
                             item.name == token &&
                             item.help.find(snap.rows[1].detail) !=
                                 std::string::npos &&
                             item.help.find("11 cases") != std::string::npos;
                    }),
        "the stacked row exposes both its description and case count");
  check(
      box("summary").height > pitch &&
          title->GetOffsetWidth() > narrow.width / 2 &&
          title->GetAbsoluteLeft() == detail->GetAbsoluteLeft() &&
          title->GetOffsetWidth() == detail->GetOffsetWidth() &&
          title->GetAbsoluteTop() + title->GetOffsetHeight() <=
              detail->GetAbsoluteTop() &&
          detail->GetAbsoluteTop() + detail->GetOffsetHeight() <=
              box("text").y &&
          title->GetAbsoluteLeft() + title->GetOffsetWidth() <=
              badge->GetAbsoluteLeft(),
      "a long title and description have separate full lines beside the badge");
  auto *text = rows[2]->QuerySelector(".collection-title");
  const auto &lines =
      static_cast<Rml::ElementText *>(text->GetFirstChild())->GetLines();
  std::string rendered;
  for (const auto &line : lines) {
    rendered += line.text;
    check(Rml::ElementUtilities::GetStringWidth(text, line.text) <=
              text->GetOffsetWidth(),
          "even an unbroken identifier stays inside the label");
  }
  auto *prose = rows[2]->QuerySelector(".collection-detail");
  const float tall = box("text").height;
  check(lines.size() > 1 && rendered == token && tall > box("summary").height &&
            prose->GetOffsetHeight() > prose->GetLineHeight() &&
            prose->GetAbsoluteTop() + prose->GetOffsetHeight() <=
                box("after").y,
        "wrapping preserves the complete identifier and makes room for the "
        "description and following row");
  view.present(snap, {10, 10, 640, 480}, h.workbench_frame(), true);
  check(box("text").height < tall &&
            box("after").y == box("text").y + box("text").height,
        "a wider panel gives back unused lines without leaving a gap");
}

void collection_rows_show_icons() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  constexpr auto mount = "story";
  constexpr std::uint32_t green = 0x2ea043;
  CollectionSnapshot snap{
      mount,
      "Story",
      CollectionState::Ready,
      {},
      {{"story", "As a grower, I want to plant a row of beans"},
       {"open", "Open the garden", "It is shown", "story", 1},
       {"plant", "Plant a row", {}, "story", 1},
       {"bed", "North bed", {}, "story", 1}}};
  auto &rows = snap.rows;
  rows[0].expanded = true;
  rows[0].icon = "$(school)";
  rows[0].layout = CollectionRowLayout::Wrapped;
  rows[1].icon = "$(check_circle)";
  rows[1].icon_label = "Done";
  rows[1].color = green;
  rows[2].icon = "$(radio_button_unchecked)";
  rows[2].icon_label = "Not done";
  rows[2].disabled_reason = "Open a garden first.";
  rows[3].color = green;
  const auto place = [&](float width = 600) {
    wb.place_collection(snap, {20, 20, width, 400}, mount);
  };
  const auto box = [&](std::string_view row) {
    return wb.bounds(collection_control_id(mount, row, mount));
  };
  const auto elements = [&] {
    Rml::ElementList found;
    Rml::GetContext("rmlui-visual-workbench")
        ->GetDocument("workspace")
        ->GetElementById(std::string(CollectionView::root_id) + "-" + mount)
        ->GetElementsByClassName(found, "collection-row");
    check(found.size() == rows.size(), "every row is mounted");
    return found;
  };
  const auto tooltip = [&] {
    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    for (const auto &control : frame.controls)
      if (control.id == "tooltip")
        return control.name;
    return std::string();
  };
  const auto hover = [&](std::string_view row) {
    const auto at = box(row);
    wb.input({at.x + at.width / 2, at.y + at.height / 2});
    return tooltip();
  };

  for (const bool tree : {true, false}) {
    snap.tree = tree;
    place();
    const auto drawn = elements();
    auto &icon =
        parity::semantics::visible(*drawn[1], ".collection-icon .icon");
    parity::semantics::visible(*drawn[3], ".collection-icon .collection-swatch");
    const auto left = [&](std::size_t row) {
      return parity::semantics::visible(*drawn[row], ".collection-title")
          .GetAbsoluteLeft();
    };
    check(icon.GetAttribute<Rml::String>("name", "") == "check_circle" &&
              icon.GetComputedValues().color() ==
                  Rml::Colourb(0x2e, 0xa0, 0x43) &&
              !drawn[1]->QuerySelector(".collection-swatch") &&
              left(1) == left(3) && left(1) == left(2),
          "an icon takes the swatch's place and the row's color");

    AccessibilityFrame frame;
    wb.describe_accessibility(frame);
    const auto role = tree ? AccessibleRole::TreeItem : AccessibleRole::ListItem;
    check(parity::semantics::node(frame, role, "Open the garden, Done").help ==
                  "It is shown" &&
              drawn[1]->GetAttribute<Rml::String>("aria-label", "") ==
                  "Open the garden, Done, It is shown",
          "the row's name says what its icon means");
    parity::semantics::node(frame, role, "North bed");
    check(hover("open") == "Done" &&
              hover("plant") == "Not done · Open a garden first." &&
              hover("bed").empty(),
          "the pointer explains an icon and why a row is unavailable");
    wb.input({-1, -1});
    check(wb.focus_control(collection_control_id(mount, "open", mount)) &&
              tooltip().empty(),
          "a focused row has no tooltip, as its name already says this");
  }

  snap.tree = true;
  place();
  check(box("story").height == box("bed").height,
        "a wrapped row with one line is as high as the others");
  place(240);
  auto &story = *elements()[0];
  auto &title = parity::semantics::visible(story, ".collection-title");
  const float line = title.GetAbsoluteTop() + title.GetLineHeight() / 2;
  check(title.GetOffsetHeight() > title.GetLineHeight(), "the title wraps");
  for (const auto *mark : {".collection-disclosure .icon", ".collection-icon"}) {
    auto &glyph = parity::semantics::visible(story, mark);
    check(std::abs(glyph.GetAbsoluteTop() + glyph.GetOffsetHeight() / 2 -
                   line) <= 1,
          "the marks stay beside the first line of a wrapped title");
  }
  auto &branch =
      parity::semantics::visible(story, ".collection-disclosure .icon");
  const auto target = design_metric(h.body(), "--size-pointer-target");
  check(branch.GetOffsetWidth() >= target && branch.GetOffsetHeight() >= target,
        "the disclosure of a wrapped row keeps its target size");
  const float x = branch.GetAbsoluteLeft() + target / 2,
              y = branch.GetAbsoluteTop() + 1;
  wb.input({x, y, 0, true});
  wb.input({x, y, 0, false, true});
  const auto toggle = wb.take_collection_interaction(mount);
  check(toggle && toggle->action == CollectionAction::ToggleBranch,
        "the target works up to its edge");

  auto bad = snap;
  for (const auto *icon : {"$(not_an_icon)", "x"}) {
    bad.rows[1].icon = icon;
    std::string problem;
    try {
      wb.place_collection(bad, {20, 20, 240, 400}, mount);
    } catch (const std::invalid_argument &error) {
      problem = error.what();
    }
    check(problem.find(icon) != std::string::npos,
          "an unknown icon is refused by name");
  }
  rows[2].icon = "$(check_circle)";
  rows[2].icon_label = "Done";
  place();
  check(parity::semantics::visible(*elements()[2], ".collection-icon .icon")
                .GetAttribute<Rml::String>("name", "") == "check_circle",
        "a row updates when only its icon changes");
}

void collection_rows_can_start_a_new_part() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  constexpr auto mount = "facts";
  CollectionSnapshot snap{mount, "Facts", CollectionState::Ready, {}, {}};
  for (int i = 0; i < 60; ++i)
    snap.rows.push_back({std::to_string(i), "Row " + std::to_string(i)});
  const Rect area{20, 20, 300, 200};
  const auto place = [&] { wb.place_collection(snap, area, mount); };
  const auto box = [&](int row) {
    return wb.bounds(collection_control_id(mount, std::to_string(row), mount));
  };
  const auto press = [&](float x, float y) {
    wb.input({x, y, 0, true});
    wb.input({x, y, 0, false, true});
    return wb.take_collection_interaction(mount);
  };
  place();
  const float height = box(0).height;
  snap.rows[0].separated = snap.rows[3].separated = snap.rows[59].separated =
      true;
  for (const bool tree : {false, true}) {
    snap.tree = tree;
    place();
    const auto above = box(2), row = box(3);
    const float gap = row.y - above.y - above.height;
    check(box(0).y == area.y && box(1).y == area.y + height && gap > 4 &&
              gap < 12 && row.height == height &&
              box(4).y == row.y + row.height,
          "only a row that is not the first gets space above it");
    auto *line =
        Rml::GetContext("rmlui-visual-workbench")
            ->GetDocument("workspace")
            ->GetElementById(std::string(CollectionView::root_id) + "-" + mount)
            ->QuerySelector(".collection-separator");
    check(line && line->IsVisible(true) &&
              std::abs(line->GetAbsoluteTop() + .5f -
                       (above.y + above.height + gap / 2)) <= .5f &&
              std::abs(line->GetOffsetWidth() - row.width) <= 2,
          "a line in the middle of the space spans the list");
    check(!press(row.x + row.width / 2, row.y - gap / 2) &&
              press(row.x + row.width / 2, row.y + 1)->row == "3",
          "the space belongs to no row");
  }
  AccessibilityFrame frame;
  wb.describe_accessibility(frame);
  const auto &named =
      parity::semantics::node(frame, AccessibleRole::TreeItem, "Row 3");
  check(named.bounds.y == box(3).y && named.bounds.height == height,
        "a screen reader gets the bounds of the row itself");

  check(wb.focus_control(collection_control_id(mount, "59", mount)),
        "a row further down takes focus");
  const auto last = box(59);
  check(std::abs(last.y + last.height - area.y - area.height) <= 1 &&
            last.height == height,
        "scrolling reaches the end of the last row");
  wb.focus_control(collection_control_id(mount, "0", mount));
  check(box(0).y == area.y, "and the start again");
}

void collection_keeps_nested_focus_and_scoped_disclosures() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *context = Rml::GetContext("rmlui-visual-workbench");
  view.attach(*context->GetDocument("workspace"), "runs", h.workbench_frame());
  CollectionTree tree("runs", false, true);
  std::vector<CollectionRow> rows{{"other", "Other"},
                                  {"work", "Workload"},
                                  {"run", "Recording", {}, "work"},
                                  {"path", "Path", {}, "run"},
                                  {"call", "Invocation", {}, "path"}};
  for (int i = 0; i < 16; ++i)
    rows.push_back({"other:" + std::to_string(i), "Other"});
  tree.replace(rows);
  const Rect area{10, 20, 220, 80};
  const auto present = [&] {
    view.present(tree.snapshot({}, "Runs", "Empty", "No matches", false, "job"),
                 area, h.workbench_frame(), true);
  };
  const auto id = [](std::string_view row) {
    return collection_control_id("runs", row, "runs");
  };
  const auto focused = [&](std::string_view row) {
    return view.focused_id(context->GetFocusElement()) == id(row) &&
           view.bounds(id(row), 1).height > 0;
  };
  const auto arrow = [&](CollectionNavigation key) {
    return view.navigate(key, context->GetFocusElement());
  };
  present();
  check(view.select("call") && view.focus(id("call"), true),
        "focus the selected nested invocation");
  tree.toggle("run");
  present();
  check(focused("run") && view.selection() == "call" &&
            !view.bounds(id("call"), 1).height,
        "external collapse returns focus to the surviving recording without "
        "changing the hidden selection");
  check(arrow(CollectionNavigation::Right), "expand the focused recording");
  const auto expand = view.take_interaction();
  check(expand && expand->action == CollectionAction::ToggleBranch &&
            expand->row == "run" && expand->scope == "job",
        "keyboard disclosure retains the provider scope");
  tree.toggle(expand->row);
  present();
  check(arrow(CollectionNavigation::Right) && focused("path") &&
            arrow(CollectionNavigation::Right) && focused("call") &&
            view.selection() == "call",
        "keyboard descent reaches the reselected invocation");
  rows.insert(rows.begin() + 4, {"sibling", "Sibling", {}, "path"});
  for (int i = 0; i < 8; ++i)
    rows.insert(rows.begin() + 4,
                {"new:" + std::to_string(i), "New", {}, "path"});
  tree.replace(rows);
  present();
  check(focused("call") && view.selection() == "call",
        "a visible cursor stays visible when siblings move it past the old "
        "viewport");
  check(arrow(CollectionNavigation::Left) && focused("path") &&
            arrow(CollectionNavigation::Left),
        "Left reaches the parent before requesting collapse");
  tree.toggle("path");
  present();
  check(!view.take_interaction() && focused("path"),
        "a provider refresh that already collapsed the path cannot replay the "
        "pending toggle and reopen it");
}

void collection_contains_long_nested_badges() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *doc =
      Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace");
  view.attach(*doc, "runs", h.workbench_frame());
  CollectionTree tree("runs");
  std::vector<CollectionRow> rows{{"work", "Workload"},
                                  {"run", "Recording", {}, "work"},
                                  {"path", "Path", {}, "run"},
                                  {"call", "Invocation", "Detail", "path"}};
  rows.back().badge = "123456789 invocations in 123456789 recordings";
  rows.back().disabled_reason = "Recording unavailable";
  const Rect area{10, 20, 200, 400};
  for (const auto layout :
       {CollectionRowLayout::Inline, CollectionRowLayout::Stacked,
        CollectionRowLayout::Wrapped}) {
    rows.back().layout = layout;
    tree.replace(rows);
    view.present(tree.snapshot({}, "Runs", "Empty", "No matches"), area,
                 h.workbench_frame(), true);
    auto *root = doc->GetElementById("rmlui-collection-runs");
    auto *badge = root->QuerySelector(".collection-badge");
    auto *label = badge->GetParentNode()->QuerySelector(".collection-label");
    check(label->GetOffsetWidth() >= design_metric(*root, "--size-icon-s") &&
              label->GetAbsoluteLeft() + label->GetOffsetWidth() <=
                  badge->GetAbsoluteLeft() &&
              badge->GetAbsoluteLeft() + badge->GetOffsetWidth() <=
                  area.x + area.width,
          "a long nested count leaves space for the label and stays inside "
          "the collection");
  }
  AccessibilityFrame frame;
  view.describe_accessibility(frame, 1, nullptr);
  const auto &call =
      parity::semantics::node(frame, AccessibleRole::TreeItem, "Invocation");
  check(call.help.find(rows.back().disabled_reason) != std::string::npos &&
            call.help.find(rows.back().badge) != std::string::npos,
        "an abbreviated count remains available alongside the disabled reason");
}

void collection_scrolls_mixed_height_rows() {
  CanvasHarness h{1, 640, 480};
  CollectionView view;
  auto *context = Rml::GetContext("rmlui-visual-workbench");
  view.attach(*context->GetDocument("workspace"), "mixed", h.workbench_frame());
  CollectionSnapshot snap{"mixed", "Mixed", CollectionState::Ready};
  for (int i = 0; i < 80; ++i) {
    CollectionRow row{std::to_string(i), "Record", "Description"};
    if (i % 2)
      row.layout = CollectionRowLayout::Stacked;
    snap.rows.push_back(std::move(row));
  }
  snap.rows[61].layout = CollectionRowLayout::Wrapped;
  snap.rows[61].detail = std::string(100, 'W');
  const Rect area{10, 20, 180, 100};
  const auto id = [](std::string_view row) {
    return collection_control_id("mixed", row, "mixed");
  };
  const auto box = [&](std::string_view row) {
    return view.bounds(id(row), 1);
  };
  view.present(snap, area, h.workbench_frame(), true);
  const float pitch = box("0").height;
  check(view.focus(id("61"), true) && box("61").y == area.y &&
            box("61").height == area.height && view.viewport().first > 0 &&
            view.viewport().rendered_rows < 10 && view.selection() == "0",
        "revealing an unmeasured tall row starts at its top without mounting "
        "the full list or changing selection");
  check(view.navigate(CollectionNavigation::Next, context->GetFocusElement()) &&
            box("62").height == pitch &&
            box("62").y + pitch == area.y + area.height,
        "keyboard navigation reveals the entire row after tall content");
  check(view.select("62"), "select the keyboard cursor");
  snap.rows.insert(snap.rows.begin(), CollectionRow{"new", "Inserted"});
  view.present(snap, area, h.workbench_frame(), true);
  check(view.selection() == "62" &&
            view.focused_id(context->GetFocusElement()) == id("62") &&
            box("62").y + pitch == area.y + area.height,
        "inserting a row preserves the fractional scroll anchor, selection and "
        "focus by ID");
  check(view.navigate(CollectionNavigation::Last, context->GetFocusElement()) &&
            box("79").height > pitch &&
            box("79").y + box("79").height == area.y + area.height,
        "End reaches the full final stacked row after scrolling past wrapped "
        "content");
  check(view.scroll_to("3") && box("3").y == area.y &&
            view.selection() == "62" &&
            view.focused_id(context->GetFocusElement()) == id("79") &&
            !view.scroll_to("missing") && box("3").y == area.y,
        "scrolling to a row keeps the selection and the focus");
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

void collection_separates_selection_from_activation() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  CollectionTree tree("nav", false, true);
  CollectionRow unavailable{"missing", "Missing"};
  unavailable.disabled_reason = "Unavailable";
  tree.replace(
      {{"folder", "Folder"}, {"file", "File", {}, "folder"}, unavailable});
  const Rect box{100, 100, 320, 180};
  const auto snapshot =
      tree.snapshot("", "Navigation", "Empty", "No matches", false, "project");
  wb.place_collection(snapshot, box, "nav");
  const auto click = [&](Rect row) {
    check(row.width > 0 && row.height > 0, "the collection target is visible");
    const auto x = row.x + row.width / 2, y = row.y + row.height / 2;
    wb.input({x, y, 0, true});
    wb.input({x, y, 0, false, true});
    return wb.take_collection_interaction("nav");
  };
  const auto file = wb.bounds(collection_control_id("nav", "file", "nav"));
  const auto select = click(file);
  check(select && select->action == CollectionAction::Select &&
            select->row == "file" && wb.collection_selection("nav") == "file",
        "the first click selects the file without opening it");
  auto confirmed = std::make_shared<CollectionSnapshot>(*snapshot);
  confirmed->primary_id = "file";
  confirmed->selected_ids = {"file"};
  wb.place_collection(confirmed, box, "nav");
  const auto open = click(file);
  check(open && open->action == CollectionAction::Activate &&
            open->row == "file" && open->scope == "project" &&
            !wb.take_collection_interaction("nav"),
        "a double-click opens once across the provider's selection update");

  const auto disclosure =
      wb.bounds(collection_disclosure_id("nav", "folder", "nav"));
  const auto target = design_metric(h.body(), "--size-pointer-target");
  check(disclosure.width >= target && disclosure.height >= target,
        "tree branch target is smaller than a pointer hit");
  for (int i = 0; i < 2; ++i) {
    const auto toggle = click(disclosure);
    check(toggle && toggle->action == CollectionAction::ToggleBranch &&
              toggle->row == "folder" && toggle->scope == "project" &&
              wb.collection_selection("nav") == "file",
          "both clicks on a disclosure only toggle its branch");
  }
  Input key{-1, -1};
  key.collection_navigation = CollectionNavigation::First;
  wb.input(key);
  key.collection_navigation = CollectionNavigation::None;
  key.enter = true;
  wb.input(key);
  const auto enter = wb.take_collection_interaction("nav");
  check(enter && enter->action == CollectionAction::Activate &&
            enter->row == "folder" && enter->scope == "project",
        "Enter opens the keyboard cursor rather than the previous selection");
  key.enter = false;
  key.space = true;
  wb.input(key);
  const auto space = wb.take_collection_interaction("nav");
  check(space && space->action == CollectionAction::Select &&
            space->row == "folder",
        "Space still selects");

  const auto disabled =
      wb.bounds(collection_control_id("nav", "missing", "nav"));
  check(!click(disabled) && !click(disabled),
        "a disabled row neither selects nor opens on double-click");
  key.space = false;
  key.enter = true;
  wb.input(key);
  check(!wb.take_collection_interaction("nav") &&
            wb.collection_selection("nav") == "folder",
        "Enter on a disabled row leaves selection alone");

  auto legacy = *confirmed;
  legacy.row_activation = false;
  wb.place_collection(legacy, box, "nav");
  key.enter = false;
  key.collection_navigation = CollectionNavigation::First;
  wb.input(key);
  key.collection_navigation = CollectionNavigation::None;
  key.enter = true;
  wb.input(key);
  const auto legacy_enter = wb.take_collection_interaction("nav");
  check(legacy_enter && legacy_enter->action == CollectionAction::Select &&
            legacy_enter->row == "folder",
        "turning off row activation restores Enter's selection behavior");
  const auto first = click(file), second = click(file);
  check(first && first->action == CollectionAction::Select && second &&
            second->action == CollectionAction::Select &&
            second->row == "file" && !wb.take_collection_interaction("nav"),
        "without activation the second click selects rather than opening");
  key.enter = false;
  key.space = key.ctrl = key.shift = true;
  wb.input(key);
  const auto modified = wb.take_collection_interaction("nav");
  check(modified && modified->action == CollectionAction::Select &&
            modified->row == "file" && modified->ctrl && modified->shift,
        "Space retains selection modifiers without activation");
  check(!click(disabled), "a select-only list still blocks disabled clicks");
  wb.input(key);
  check(!wb.take_collection_interaction("nav") &&
            wb.collection_selection("nav") == "file",
        "Space cannot select a disabled row");
}

void collection_empties_while_its_scrollbar_shows() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  const Rect box{100, 100, 320, 120};
  CollectionSnapshot list{"nav", "Files", CollectionState::Ready};
  for (int i = 0; i < 40; ++i)
    list.rows.push_back({"row-" + std::to_string(i), "Row " + std::to_string(i)});
  wb.place_collection(list, box, "nav");
  wb.render(640, 480);
  const CollectionSnapshot empty{"nav", "Files", CollectionState::Empty,
                                 "No files"};
  wb.place_collection(empty, box, "nav");
  wb.render(640, 480);
  AccessibilityFrame tree;
  wb.describe_accessibility(tree);
  check(parity::semantics::node(tree, AccessibleRole::Text, "No files")
                .bounds.height > 0 &&
            std::none_of(tree.controls.begin(), tree.controls.end(),
                         [](const auto &item) {
                           return item.role == AccessibleRole::Button;
                         }),
        "an emptied list shows its message and offers no action");
}

void collection_rejects_invalid_tree_updates() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  CollectionTree tree("nav");
  const CollectionRow root{"folder", "Folder"},
      file{"file", "File", {}, "folder"};
  tree.replace({file, root});
  const auto snapshot = tree.snapshot("", "Files", "Empty", "No matches");
  const Rect box{100, 100, 320, 180};
  wb.place_collection(snapshot, box, "nav");
  check(wb.select_collection_row("file", "nav") && wb.focus_collection("nav"),
        "the child can precede its parent in provider data");
  const auto reject = [&](std::vector<CollectionRow> rows) {
    auto invalid = *snapshot;
    invalid.rows = std::move(rows);
    try {
      wb.place_collection(invalid, box, "nav");
      check(false, "a malformed tree replaced the active projection");
    } catch (const std::invalid_argument &) {
      check(wb.collection_focused("nav") &&
                wb.collection_selection("nav") == "file" &&
                wb.bounds(collection_control_id("nav", "file", "nav")).height >
                    0,
            "rejecting malformed rows preserves selection, focus and content");
    }
  };
  reject({file});
  reject({root, root});
  reject({{"", "No ID"}});
  reject({{"folder", "Folder", {}, "folder"}});
  const CollectionRow loop{"folder", "Folder", {}, "file"};
  reject({file, loop});
  reject({{"visible", "Visible"}, file, loop});
}

void collection_preserves_click_across_intervening_identical_shared_snapshot() {
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  ViewLayout layout{{}};
  ActionRegistry actions;
  ContextKeyService context;
  WorkbenchController controller(layout, actions, context);
  controller.register_container(
      {"explorer", "Explorer", "$(search)", ViewArea::PrimarySideBar});

  std::vector<CollectionInteraction> interactions;
  ViewPaneDescriptor pane;
  pane.id = "nav";
  pane.container = "explorer";
  pane.title = "Navigation";
  pane.default_area = ViewArea::PrimarySideBar;
  pane.collection = []() {
    return std::make_shared<CollectionSnapshot>(
        CollectionSnapshot{"nav",
                           "Navigation",
                           CollectionState::Ready,
                           {},
                           {{"r1", "First"}, {"r2", "Second"}}});
  };
  pane.on_interaction = [&](const CollectionInteraction &ix) {
    interactions.push_back(ix);
  };
  controller.register_view(std::move(pane));

  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  const Rect row_box = wb.bounds(collection_control_id("nav", "r2", "nav"));
  check(row_box.width > 0.f && row_box.height > 0.f,
        "Collection row r2 has valid bounds");

  const float cx = row_box.x + row_box.width * 0.5f;
  const float cy = row_box.y + row_box.height * 0.5f;
  wb.input({cx, cy, 0.f, true}, &layout);
  controller.present(wb, h.workbench_frame(), {}, {}, true, false);
  wb.input({cx, cy, 0.f, false, true}, &layout);
  controller.dispatch(wb);

  check(interactions.size() == 1 &&
            interactions.front().action == CollectionAction::Select &&
            interactions.front().row == "r2",
        "Click completes even when a frame between mousedown and mouseup "
        "returns an identical shared snapshot");
}

// The Settings panel of a host with settings of its own, kept in memory.
struct SettingsPanel {
  using Key = QuickPickKey;
  using Action = AccessibleAction;

  CanvasHarness h{1, 1000, 800};
  std::string save_problem;
  int saves = 0;
  SettingsStore store{[this](SettingScope, const std::vector<std::string> &) {
    if (!save_problem.empty())
      throw std::runtime_error(save_problem);
    ++saves;
  }};
  SettingsPane pane{h.workbench(), store};
  Frame frame = h.workbench_frame();
  AccessibilityFrame tree;

  SettingsPanel() {
    select_language("en");
    store.define(definitions());
    draw();
  }
  ~SettingsPanel() { select_language("en"); }

  static std::vector<SettingDefinition> definitions() {
    auto all = framework_settings({std::string(compact_rail_setting)});
    const auto add = [&](const char *id, const char *title,
                         const char *category,
                         SettingValue initial) -> SettingDefinition & {
      auto &item = all.emplace_back();
      item.id = id;
      item.title = title;
      item.category = category;
      item.initial = std::move(initial);
      item.owner = "Garden";
      return item;
    };
    auto &snap = add("garden.snap", "Snap to rows", "Beds", "off");
    snap.choices = {"off", "on"};
    snap.toggle = true;
    snap.keywords = "align";
    auto &pattern = add("garden.pattern", "Pattern", "Beds", "dots");
    pattern.choices = {"dots", "lines", "waves"};
    pattern.choice_labels = {
        "Dots", "Lines", "Waves that follow the slope from the gate to the well"};
    auto &spacing = add("garden.spacing", "Row spacing", "Beds", 28.);
    spacing.range = SettingRange{18, 96};
    spacing.step = 2;
    spacing.unit = "px";
    spacing.description = "The distance between two rows of plants.";
    add("garden.slope", "Slope", "Beds", .2).step = .1;
    add("garden.author", "Author", "Export", "Ada");
    add("garden.folder", "Folder", "Export", "");
    return all;
  }

  void draw() {
    auto &wb = h.workbench();
    wb.update(frame, {});
    pane.present(frame);
    const auto pixels = [&](int length) {
      return static_cast<int>(length * frame.framebuffer_scale);
    };
    wb.render(pixels(frame.width), pixels(frame.height), h.context());
    tree = {};
    pane.describe_accessibility(tree, frame.framebuffer_scale);
  }
  void open() {
    pane.open();
    draw();
  }

  // A control by its ID inside the panel.
  const AccessibleControl *find(std::string_view id) const {
    for (const auto &control : tree.controls) {
      const auto slash = control.id.find('/', control.id.find('/') + 1);
      if (slash != std::string::npos && control.id.substr(slash + 1) == id)
        return &control;
    }
    return nullptr;
  }
  const AccessibleControl &at(std::string_view id) const {
    if (const auto *control = find(id))
      return *control;
    throw std::runtime_error("the panel shows no " + std::string(id));
  }
  bool focused(std::string_view id) const { return at(id).id == tree.focused; }
  const std::string &text(std::string_view id) const {
    return std::get<std::string>(store.settings().value(id));
  }
  double number(std::string_view id) const {
    return std::get<double>(store.settings().value(id));
  }

  void press(Key key, bool shift = false) {
    QuickPickInput event;
    event.pointer.shift = shift;
    event.keys = {key};
    check(pane.input(event), "the open panel takes every key");
    draw();
  }
  void type(std::u32string_view text) {
    pane.input({{}, text, {}});
    draw();
  }
  QuickPickInput hover(std::string_view id) {
    const auto box = at(id).bounds;
    if (!(box.width > 0 && box.height > 0))
      throw std::runtime_error(std::string(id) + " is not in view");
    QuickPickInput event;
    event.pointer = {box.x + box.width / 2, box.y + box.height / 2};
    pane.input(event);
    draw();
    return event;
  }
  void click(std::string_view id) {
    auto event = hover(id);
    event.pointer.down = true;
    pane.input(event);
    draw();
    event.pointer.down = false;
    event.pointer.up = true;
    pane.input(event);
    draw();
  }
  bool request(Action action, std::string_view id, std::string value = {}) {
    const bool done =
        pane.accessibility_request({action, at(id).id, std::move(value)});
    draw();
    return done;
  }
  // Types a text over a field's old one and stays in the field.
  void replace(std::string_view id, std::u32string_view text) {
    check(request(Action::Focus, id), "a field takes the focus");
    type(text);
  }

  Rml::Element &root() const {
    return *Rml::GetContext("rmlui-visual-panes")->GetDocument(0);
  }
};

void settings_panel_saves_and_refuses_typed_values() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  check(p.focused("search"), "the panel opens with the focus in the search");

  p.replace("garden.spacing", U"48");
  check(p.number("garden.spacing") == 28, "typing alone saves nothing");
  p.press(Key::Accept);
  check(p.number("garden.spacing") == 48 && p.focused("garden.spacing") &&
            p.find("garden.spacing/modified"),
        "Enter saves a number, marks its row and stays in the field");
  p.replace("garden.spacing", U"960");
  p.press(Key::Accept);
  check(p.number("garden.spacing") == 48 &&
            p.at("garden.spacing").value == "960" &&
            p.at("garden.spacing/problem").name ==
                "Enter a number from 18 to 96.",
        "a number out of range stays in the field, unsaved, with the reason");
  p.press(Key::Backspace);
  check(p.number("garden.spacing") == 48 && !p.find("garden.spacing/problem"),
        "the reason goes as soon as the text is valid");
  p.press(Key::Tab);
  check(p.number("garden.spacing") == 96 && !p.focused("garden.spacing"),
        "leaving a field saves it");

  p.request(Action::Focus, "garden.spacing");
  p.press(Key::Up);
  check(p.number("garden.spacing") == 96, "a step stays within the range");
  p.press(Key::Down);
  check(p.number("garden.spacing") == 94, "Down takes one step");
  p.request(Action::Focus, "garden.slope");
  p.press(Key::Up);
  check(p.number("garden.slope") == .3 && p.at("garden.slope").value == "0.3",
        "a step leaves no noise of binary fractions");
  p.replace("garden.slope", U"2,5");
  p.press(Key::Accept);
  check(p.number("garden.slope") == 2.5,
        "a comma can stand before the decimals");
  p.replace("garden.slope", U"steep");
  p.press(Key::Accept);
  check(p.number("garden.slope") == 2.5 &&
            p.at("garden.slope/problem").name == "Enter a number.",
        "a word is no number");
  p.pane.close();
  p.open();
  check(p.at("garden.slope").value == "2.5" && !p.find("garden.slope/problem"),
        "closing drops a draft that cannot be saved");

  p.replace("garden.author", U"Grace");
  p.press(Key::Tab);
  check(p.text("garden.author") == "Grace" && p.focused("garden.folder"),
        "Tab saves one text and goes on to the next");
  p.type(U"beds/");
  p.store.set("garden.snap", "on");
  p.draw();
  check(p.at("garden.folder").value == "beds/" &&
            p.text("garden.folder").empty() &&
            p.at("garden.snap").checked == true,
        "a draft outlives a change elsewhere, which shows at once");
  p.type(U"new");
  p.pane.close();
  check(p.text("garden.author") == "Grace" &&
            p.text("garden.folder") == "beds/new",
        "closing saves a valid draft, and each field keeps its own text");
  p.open();
  check(!p.request(Action::SetValue, "garden.folder", std::string(1025, 'x')) &&
            p.text("garden.folder") == "beds/new" &&
            p.at("garden.folder/problem").live,
        "a text over the limit is refused");

  p.save_problem = "The disk is full.";
  p.request(Action::SetValue, "garden.author", "Linus");
  check(p.text("garden.author") == "Linus" && p.at("status").live &&
            p.at("status").name.find("The disk is full.") != std::string::npos,
        "a failed save keeps the change and tells why");
  p.save_problem.clear();
  p.request(Action::SetValue, "garden.author", "Grace");
  check(!p.find("status"), "the next save clears the message");
}

Rect border_box(Rml::Element &element) {
  const auto at = element.GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  return {at.x, at.y, size.x, size.y};
}

// Whether a box lies inside another, give or take a rounded pixel.
bool holds(Rect outer, Rect inner) {
  return inner.x >= outer.x - 1 && inner.y >= outer.y - 1 &&
         inner.x + inner.width <= outer.x + outer.width + 1 &&
         inner.y + inner.height <= outer.y + outer.height + 1;
}

void settings_panel_previews_choices_before_saving() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  p.open();
  p.type(U"beds");
  p.click("garden.snap");
  check(p.text("garden.snap") == "on" && p.at("garden.snap").checked == true &&
            p.focused("garden.snap"),
        "a click checks a box");
  auto &row = *p.root().QuerySelector(".rv-setting:not(.rv-hidden)");
  const auto title = row.QuerySelector(".rv-setting-title")
                         ->GetAbsoluteOffset(Rml::BoxArea::Border);
  QuickPickInput press;
  press.pointer = {title.x + 5, title.y + 5, 0, true};
  p.pane.input(press);
  press.pointer.down = false;
  press.pointer.up = true;
  p.pane.input(press);
  p.draw();
  check(p.text("garden.snap") == "off" && p.focused("garden.snap"),
        "a click on the title does the same");
  p.click("garden.snap");
  QuickPickInput space;
  space.pointer.space = true;
  p.pane.input(space);
  p.draw();
  check(p.text("garden.snap") == "off", "Space clears it");
  p.press(Key::Accept);
  check(p.text("garden.snap") == "on", "Enter checks it");

  p.click("garden.pattern");
  check(p.at("garden.pattern").expanded == true, "a click opens the choices");
  p.press(Key::Down);
  check(p.at("garden.pattern/lines").selected == true &&
            p.text("garden.pattern") == "dots",
        "an arrow key only previews a choice");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("garden.pattern").expanded == false &&
            p.at("garden.pattern").value == "Dots" &&
            p.text("garden.pattern") == "dots",
        "Escape takes the preview back and leaves the panel open");
  p.press(Key::Down);
  p.press(Key::Accept);
  check(p.text("garden.pattern") == "lines" &&
            p.at("garden.pattern").value == "Lines" &&
            p.at("garden.pattern").expanded == false,
        "Enter saves the previewed choice");
  // Hovering redraws, which replaces the described controls. Read them only after it.
  const auto tooltip = [&] {
    p.hover("garden.pattern");
    auto &tip = *p.root().QuerySelector(".rv-pane-tooltip");
    return tip.IsVisible() ? tip.GetInnerRML() : std::string();
  };
  const auto explains_its_value = [&] {
    const auto shown = tooltip();
    return shown == p.at("garden.pattern").value;
  };
  p.click("garden.pattern");
  p.click("garden.pattern/waves");
  check(p.text("garden.pattern") == "waves" && explains_its_value(),
        "a value that is cut off shows whole in a tooltip");
  p.pane.close();
  p.open();
  p.type(U"beds");
  check(explains_its_value(), "and does so as soon as the panel opens");
  p.click("garden.pattern");
  p.click("garden.pattern/dots");
  check(p.text("garden.pattern") == "dots" &&
            !p.find("garden.pattern/modified") && tooltip().empty(),
        "a click saves a choice, and the default counts as unmodified");
}

void settings_panel_follows_new_definitions() {
  SettingsPanel p;
  p.open();
  p.replace("garden.author", U"Grace");
  auto all = SettingsPanel::definitions();
  auto &hives = all.emplace_back();
  hives.id = "extension.bees.hives";
  hives.title = "Hives";
  hives.category = "Bees";
  hives.owner = "Beekeeper";
  hives.initial = 2.;
  p.store.define(all);
  p.draw();
  check(p.at(hives.id).value == "2" && p.at("garden.author").value == "Grace" &&
            p.text("garden.author") == "Grace" && p.focused("garden.author"),
        "a new extension adds its row and disturbs neither edit nor focus");
  // A reload removes the extension and adds the next version of it.
  p.request(AccessibleAction::Focus, hives.id);
  hives.title = "Beehives";
  p.store.define(SettingsPanel::definitions());
  p.store.define(all);
  p.draw();
  check(p.at(hives.id).name == "Beehives" && p.focused(hives.id),
        "a reload between two frames updates the row in place");
  p.store.define(SettingsPanel::definitions());
  p.draw();
  check(!p.find(hives.id) && p.focused("search"),
        "the search takes the focus of a row that goes away");
}

void settings_panel_searches_and_resets() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  const auto sections = [&] {
    return std::count_if(p.tree.controls.begin(), p.tree.controls.end(),
                         [](const auto &control) {
                           return control.role == AccessibleRole::ListItem;
                         });
  };
  p.open();
  const auto all = sections();
  p.type(U"align");
  check(p.find("garden.snap") && !p.find("garden.pattern") &&
            !p.find(theme_setting) && sections() == 1 &&
            p.at("found").name == "1 setting found",
        "a keyword finds its setting and hides the other rows and sections");
  p.click("clear");
  check(p.at("search").value.empty() && p.focused("search") &&
            p.find(theme_setting) && !p.find("found") && sections() == all,
        "the clear button brings every row back");

  p.type(U"@modified");
  check(p.at("found").name == "No matching settings" && sections() == 0,
        "nothing is modified at first");
  p.click("clear-search");
  check(p.focused("search") && sections() == all,
        "the empty result offers to clear the search");
  p.store.set("garden.spacing", 40.);
  p.store.set(density_setting, "compact");
  p.request(Action::SetValue, "search", "@modified");
  check(p.at("found").name == "2 settings found" &&
            p.at("garden.spacing/reset").name == "Reset Row spacing" &&
            p.at("garden.spacing").help.find("Modified") != std::string::npos,
        "@modified lists the changed settings");
  p.click("garden.spacing/reset");
  check(p.number("garden.spacing") == 28 && p.focused("garden.spacing") &&
            !p.find("garden.spacing/modified") &&
            p.at("found").name == "2 settings found",
        "a reset row stays with the focus until the query changes");
  p.request(Action::SetValue, "search", "");
  p.request(Action::Focus, density_setting);
  p.click(std::string(density_setting) + "/reset");
  check(p.text(density_setting) == "default" &&
            !p.find(std::string(density_setting) + "/reset") &&
            p.focused(density_setting),
        "the focus moves from the vanished button to its control");
}

void settings_panel_filters_and_resets_modified_settings() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  p.click("modified");
  check(p.at("search").value == "@modified" &&
            p.at("modified").checked == true && p.focused("modified") &&
            p.at("found").name == "No matching settings" &&
            !p.find("reset-all"),
        "the filter button searches for modified settings, of which there are "
        "none yet");
  p.press(Key::Accept);
  check(p.at("search").value.empty() && p.at("modified").checked == false,
        "it takes the filter back");
  p.request(Action::SetValue, "search", "beds  @Modified");
  check(p.at("modified").checked == true, "a typed filter presses it too");
  p.click("modified");
  check(p.at("search").value == "beds", "the other words stay");

  p.store.set("garden.spacing", 30.);
  p.store.set("garden.pattern", "lines");
  p.store.set(density_setting, "compact");
  p.store.set(previous_theme_setting, "abyss");
  p.request(Action::SetValue, "search", "@modified");
  check(p.at("found").name == "3 settings found" &&
            !p.find(previous_theme_setting) &&
            p.at("reset-all").name == "Reset All",
        "the count leaves out what the panel never shows");
  p.request(Action::Focus, "garden.spacing");
  p.press(Key::Down);
  check(p.number("garden.spacing") == 28 && p.focused("garden.spacing") &&
            !p.find("garden.spacing/modified"),
        "a value that passes its default keeps its row and the focus");
  p.press(Key::Down);

  const auto values = [&] {
    return std::tuple(p.number("garden.spacing"), p.text("garden.pattern"),
                      p.text(density_setting));
  };
  const auto changed = std::tuple(26., std::string("lines"), std::string("compact"));
  const auto defaults = std::tuple(28., std::string("dots"), std::string("default"));
  p.saves = 0;
  p.click("reset-all");
  check(values() == defaults && p.saves == 1 &&
            p.text(previous_theme_setting) == "abyss",
        "Reset All resets the results in one save, and nothing else");
  check(p.at("reset-all").name == "Undo: Reset All" && p.focused("reset-all") &&
            p.find("garden.pattern") && p.at("found").name == "3 settings found",
        "the rows stay, and the button offers to undo");
  p.press(Key::Accept);
  check(values() == changed && p.saves == 2 &&
            p.at("reset-all").name == "Reset All" && p.focused("reset-all"),
        "Undo brings every value back in one save");

  auto twice = p.hover("reset-all");
  for (int i = 0; i < 2; ++i) {
    twice.pointer.down = true;
    twice.pointer.up = false;
    p.pane.input(twice);
    twice.pointer.down = false;
    twice.pointer.up = true;
    p.pane.input(twice);
  }
  p.draw();
  check(values() == defaults && p.at("reset-all").name == "Undo: Reset All",
        "a double click resets once");
  p.store.set("garden.author", "Grace");
  p.draw();
  check(p.at("reset-all").name == "Reset All" && p.find("garden.author"),
        "a change elsewhere ends the offer to undo");
  p.click("reset-all");
  p.request(Action::SetValue, "search", "beds @modified");
  check(p.at("found").name == "No matching settings" && !p.find("reset-all"),
        "so does another query");

  p.store.set("garden.snap", "on");
  p.draw();
  const auto top = p.at("garden.snap").bounds.y;
  p.click("garden.snap/reset");
  check(!p.find("reset-all") && p.at("garden.snap").bounds.y == top,
        "a row stays in its place when there is nothing left to reset");

  p.store.set("garden.spacing", 40.);
  p.store.set("garden.author", "Grace");
  p.store.set("garden.pattern", "waves");
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.request(Action::SetValue, "search", "@modified row spacing");
  p.click("reset-all");
  check(p.number("garden.spacing") == 28 && p.text("garden.author") == "Grace",
        "Reset All leaves modified settings outside the results alone");
  p.request(Action::SetValue, "search", "@modified");
  p.request(Action::Invoke, "scope/workspace");
  check(p.at("found").name == "1 setting found", "the workspace has one value");
  const auto pattern = [&](SettingScope scope) {
    const auto *value =
        p.store.settings().override_value(scope, "garden.pattern");
    return value ? std::get<std::string>(*value) : std::string();
  };
  p.request(Action::Invoke, "reset-all");
  check(pattern(SettingScope::Workspace).empty() &&
            pattern(SettingScope::User) == "waves",
        "Reset All belongs to the scope shown");
  p.request(Action::Invoke, "reset-all");
  check(pattern(SettingScope::Workspace) == "lines", "and so does Undo");
}

void settings_panel_enters_a_section_by_keyboard() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.open();
  const auto entry = [&](std::string_view name) {
    for (const auto &control : p.tree.controls)
      if (control.role == AccessibleRole::ListItem && control.name == name)
        return control.id.substr(control.id.rfind("sections/"));
    throw std::runtime_error("no section " + std::string(name));
  };
  const auto beds = entry("Beds");
  p.request(Action::Focus, entry("General"));
  for (int i = 0; i < 6 && !p.focused(beds); ++i)
    p.press(Key::Down);
  QuickPickInput space;
  space.pointer.space = true;
  p.pane.input(space);
  p.draw();
  check(p.focused(beds) && p.at(beds).selected == true,
        "arrow keys and Space only scroll to a section");
  p.press(Key::Tab);
  check(p.focused("garden.snap"), "Tab goes on to its first setting");
  p.press(Key::Tab);
  p.press(Key::Tab, true);
  p.press(Key::Tab, true);
  check(p.focused(beds), "Shift+Tab leads back to the section");

  p.store.set("garden.snap", "on");
  p.draw();
  p.press(Key::Accept);
  check(p.focused("garden.snap") && p.text("garden.snap") == "on",
        "Enter does the same, and passes the button that resets it");
  p.press(Key::Tab, true);
  check(p.focused("garden.snap/reset"), "which Shift+Tab reaches");
  p.press(Key::Tab, true);
  check(p.focused(beds), "before the section");

  p.request(Action::Focus, "garden.slope");
  p.press(Key::Tab);
  p.press(Key::Tab, true);
  check(p.focused("garden.slope"),
        "between two rows Shift+Tab takes back a Tab across sections");

  p.frame.width = 500;
  p.draw();
  const std::string option = beds;
  p.request(Action::Expand, "sections");
  check(p.request(Action::Select, option), "a narrow window has a menu instead");
  p.request(Action::Focus, "sections");
  p.press(Key::Tab);
  check(p.focused("garden.snap/reset") || p.focused("garden.snap"),
        "from which Tab enters the chosen section");
  p.press(Key::Tab, true);
  if (!p.focused("sections"))
    p.press(Key::Tab, true);
  check(p.focused("sections"), "and Shift+Tab returns to it");
}

void settings_panel_finds_choices_by_key() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  p.open();
  const std::string theme = theme_setting, language = language_setting;
  const auto menu = [&](std::string_view label) {
    Rml::ElementList menus;
    p.root().GetElementsByTagName(menus, "select");
    for (auto *element : menus)
      if (element->GetAttribute<Rml::String>("aria-label", "") == label)
        return static_cast<Rml::ElementFormControlSelect *>(element);
    throw std::runtime_error("no list " + std::string(label));
  };
  // The option that the keys reached, which must be in view.
  const auto reached = [&](std::string_view label) {
    p.draw();
    auto *option = menu(label)->GetOption(menu(label)->GetSelection());
    check(holds(border_box(*option->GetParentNode()), border_box(*option)),
          "the open list scrolls to the option");
    return option->GetInnerRML();
  };
  // A phrase ends after a pause, so its events come without a frame between.
  const auto type = [&](std::initializer_list<std::u32string_view> events) {
    for (const auto text : events) {
      QuickPickInput event;
      if (text == U" ") {
        event.pointer.space = true;
        p.pane.input(event);
      }
      event.pointer.space = false;
      event.text = text;
      p.pane.input(event);
    }
  };
  const auto &themes = builtin_color_themes();
  p.click(theme);
  p.press(Key::End);
  check(reached("Color theme") == themes.back().label &&
            p.text(theme_setting).empty(),
        "End goes to the last choice of an open list and saves nothing");
  p.press(Key::Home);
  check(reached("Color theme").find("Default") == 0, "Home goes to the first");
  type({U"m", U"onokai d"});
  check(reached("Color theme") == "Monokai Dimmed",
        "typed letters find a choice");
  p.press(Key::Home);
  type({U"s"});
  const auto first = reached("Color theme");
  type({U"s"});
  check(first == "Solarized Dark" &&
            reached("Color theme") == "Solarized Light",
        "the same letter again goes to the next one");
  p.press(Key::Home);
  type({U"dark", U" ", U"h"});
  check(reached("Color theme") == "Dark High Contrast" &&
            p.at(theme).expanded == true && p.text(theme_setting).empty(),
        "a space within a name does not choose");
  p.press(Key::Accept);
  check(p.text(theme_setting) == "hc-dark" && p.at(theme).expanded == false,
        "Enter chooses what the letters found");

  p.request(AccessibleAction::Focus, language);
  type({U"deu"});
  check(reached("Display language") == "Deutsch" &&
            p.at(language).expanded == true && p.text(language_setting) == "auto",
        "letters open a closed list");
  p.press(Key::Dismiss);
  check(p.at(language).expanded == false && p.at(language).value != "Deutsch",
        "Escape takes the preview back");
  p.request(AccessibleAction::Focus, "garden.snap");
  type({U"d"});
  check(p.at("search").value.empty() && p.text("garden.snap") == "off",
        "letters elsewhere do nothing");
}

void settings_panel_tells_the_scopes_apart() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  p.open();
  check(!p.find("scope"), "a host without workspace values offers no scopes");
  const auto help = [&](std::string_view text) {
    return p.at("garden.pattern").help.find(text) != std::string::npos;
  };
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.draw();
  check(p.at("scope/user").selected == true &&
            p.at("garden.pattern").value == "Dots" &&
            !p.find("garden.pattern/reset") &&
            help("This workspace uses Lines instead."),
        "the user's own value shows, with the workspace's named below");
  p.request(Action::SetValue, "search", "@modified");
  check(!p.find("garden.pattern") && p.find("clear-search"),
        "the user has modified nothing");
  p.request(Action::Invoke, "scope/workspace");
  check(p.find("garden.pattern") && p.at("found").name == "1 setting found",
        "the workspace has");
  p.request(Action::SetValue, "search", "");
  p.request(Action::Invoke, "scope/workspace");
  check(p.at("garden.pattern").value == "Lines" &&
            p.request(Action::Invoke, "garden.pattern/reset") &&
            p.text("garden.pattern") == "dots" && p.find("scope"),
        "a reset removes the workspace's last value and keeps the scopes in "
        "view");
  p.request(Action::SetValue, "garden.author", "Bed team");
  check(p.store.settings().override_value(SettingScope::Workspace,
                                          "garden.author") &&
            !p.store.settings().override_value(SettingScope::User,
                                               "garden.author"),
        "an edit goes to the selected scope");

  p.replace("garden.folder", U"shared");
  p.request(Action::Invoke, "scope/user");
  check(p.store.settings().override_value(SettingScope::Workspace,
                                          "garden.folder") &&
            p.text("garden.folder") == "shared" &&
            p.at("garden.folder").value.empty(),
        "a change of the scope first saves the draft in the old one");
  p.store.set("garden.pattern", "lines", SettingScope::Session);
  p.draw();
  check(p.at("garden.pattern").value == "Lines" &&
            !p.find("garden.pattern/modified") &&
            help("Set for this session only."),
        "a session value shows as such and not as modified");
  p.request(Action::Expand, "garden.pattern");
  p.request(Action::Select, "garden.pattern/dots");
  check(p.text("garden.pattern") == "dots" &&
            !p.store.settings().override_value(SettingScope::Session,
                                               "garden.pattern") &&
            !help("session"),
        "a choice ends the session value");

  p.frame.contrast.emplace();
  p.draw();
  check(p.at(theme_setting).help.find("Your choice is kept.") !=
            std::string::npos,
        "the theme's row tells when the system's colors replace it");
}

void settings_panel_closes_in_steps_and_returns_the_focus() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  auto &wb = p.h.workbench();
  wb.set_activity({{"files", "Files", "$(search)", true}});
  wb.place_rail(0, 0, 480);
  p.draw();
  check(wb.focus_section(Section::Activity) && !wb.modal_open(),
        "an Activity Bar button has the focus");
  p.open();
  check(wb.modal_open() && !wb.keyboard_active() && p.pane.caret(),
        "the open panel takes the keyboard from the workbench");
  p.type(U"pattern");
  p.click("garden.pattern");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("garden.pattern").expanded == false &&
            p.at("search").value == "pattern",
        "the first Escape closes the open list");
  p.press(Key::Dismiss);
  check(p.pane.is_open() && p.at("search").value.empty() &&
            p.focused("search"),
        "the next one clears the search");
  p.press(Key::Dismiss);
  check(!p.pane.is_open() && !wb.modal_open() &&
            wb.focused_control() == "files" && !p.pane.input({}),
        "the last one closes the panel, and the button has the focus again");
  p.open();
  p.click("close");
  check(!p.pane.is_open() && wb.bounds("tooltip").width == 0,
        "a click on Close leaves no tooltip of that button");

  TablePane table(wb, [](auto &&...) {}, {});
  table.place({80, 40, 480, 300});
  table.set_visible(true);
  table.update(mounted_records(), "Records");
  p.draw();
  AccessibilityFrame tree;
  wb.describe_accessibility(tree);
  const auto filter =
      parity::semantics::node(tree, AccessibleRole::Edit, "Filter rows").id;
  const auto filter_text = [&] {
    AccessibilityFrame now;
    wb.describe_accessibility(now);
    return parity::semantics::node(now, AccessibleRole::Edit, "Filter rows")
        .value;
  };
  table.accessibility_request({AccessibleAction::Focus, filter, {}});
  table.input({{}, U"Row", {}});
  check(filter_text() == "Row", "a table's filter takes text");
  p.open();
  table.input({{}, U"x", {}});
  p.type(U"slope");
  check(p.at("search").value == "slope", "the search has the focus now");
  p.pane.close();
  p.draw();
  table.input({{}, U" 1", {}});
  check(filter_text() == "Row 1",
        "a covered field takes no text and continues where it was");
}

void settings_panel_takes_all_input_of_the_window() {
  SettingsPanel p;
  auto &wb = p.h.workbench();
  wb.set_activity({{"files", "Files", "$(search)", true}});
  wb.place_rail(0, 0, 480);

  struct Counter final : Rml::EventListener {
    int events = 0;
    void ProcessEvent(Rml::Event &) override { ++events; }
  } content;
  auto &body = p.h.body();
  body.SetInnerRML("<input type=\"text\" id=\"note\" style=\"display: block; "
                   "width: 900px; height: 700px;\"/>");
  auto *note = static_cast<Rml::ElementFormControlInput *>(
      body.GetOwnerDocument()->GetElementById("note"));
  for (const char *type : {"mousedown", "mouseup", "click", "mousemove",
                           "mousescroll", "keydown", "keyup", "textinput"})
    body.AddEventListener(type, &content, true);

  int shortcuts = 0;
  GlfwInputOptions options;
  options.key = [&](int, int action, int) {
    shortcuts += action == GLFW_PRESS;
    return false;
  };
  options.cycle_focus = [&](int) { ++shortcuts; };
  auto *window = glfwGetCurrentContext();
  GlfwInput router(window, wb, p.h.context(), std::move(options));
  const auto key = glfwSetKeyCallback(window, nullptr);
  glfwSetKeyCallback(window, key);
  const auto character = glfwSetCharCallback(window, nullptr);
  glfwSetCharCallback(window, character);
  const auto cursor = glfwSetCursorPosCallback(window, nullptr);
  glfwSetCursorPosCallback(window, cursor);
  const auto wheel = glfwSetScrollCallback(window, nullptr);
  glfwSetScrollCallback(window, wheel);
  // A key held long enough to repeat.
  const auto tap = [&](int code, int mods = 0) {
    for (const int action : {GLFW_PRESS, GLFW_REPEAT, GLFW_RELEASE})
      key(window, code, 0, action, mods);
    p.h.context().Update();
    p.draw();
  };
  const auto write = [&](unsigned code) {
    character(window, code);
    p.h.context().Update();
    p.draw();
  };
  // GlfwInput reads the position of a press from the real cursor, so presses go
  // to the panel and to the workbench directly.
  const auto click = [&](float x, float y, auto &&send) {
    Input pointer;
    pointer.x = x;
    pointer.y = y;
    for (const bool down : {true, false}) {
      pointer.down = down;
      pointer.up = !down;
      send(pointer);
    }
    p.draw();
  };

  p.h.frame();
  note->Focus();
  tap(GLFW_KEY_A);
  write('a');
  cursor(window, 500, 400);
  check(note->GetValue() == "a" && shortcuts == 1 && content.events > 0,
        "without the panel the content has the input");

  p.open();
  content.events = shortcuts = 0;
  for (const char32_t code : U"beds")
    if (code)
      write(code);
  tap(GLFW_KEY_F6);
  tap(GLFW_KEY_P, GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
  tap(GLFW_KEY_ENTER);
  check(p.at("search").value == "beds" && p.focused("search"),
        "typed text goes to the search");
  cursor(window, 500, 400);
  wheel(window, 0, -1);
  tap(GLFW_KEY_ESCAPE);
  check(p.pane.is_open(), "a held Escape only clears the search");
  tap(GLFW_KEY_ESCAPE);
  check(!p.pane.is_open() && content.events == 0 && shortcuts == 0 &&
            note->GetValue() == "a",
        "neither the content nor the host's shortcuts see any of it");
  write('b');
  check(note->GetValue() == "ab", "the content's field has the focus again");

  p.open();
  const auto rail = wb.bounds("files");
  const float x = rail.x + rail.width / 2, y = rail.y + rail.height / 2;
  const auto to_workbench = [&](const Input &pointer) { wb.input(pointer); };
  click(x, y, to_workbench);
  check(p.pane.is_open() && wb.contains(500, 5) && wb.take_commands().empty(),
        "the workbench claims the whole window and does nothing with it");
  click(x, y, [&](const Input &pointer) { p.pane.input({pointer, {}, {}}); });
  check(!p.pane.is_open() && wb.take_commands().empty(),
        "a click beside the panel only closes it");
  click(x, y, to_workbench);
  check(wb.take_commands() == std::vector<std::string>{"files"} &&
            !wb.contains(500, 5),
        "the next click reaches the workbench");
}

void settings_panel_follows_the_language() {
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  const auto draw = [&] {
    apply_framework_settings(p.store.settings(), {}, p.h.workbench(), p.frame);
    p.draw();
  };
  const auto choose = [&](const char *language) {
    const std::string id = language_setting;
    p.request(Action::Expand, id);
    p.request(Action::Select, id + "/" + language);
    draw();
  };
  p.open();
  p.replace("garden.author", U"Gr");
  choose("de");
  check(current_language() == "de" &&
            p.at("search").name == localize("Search settings") &&
            p.at("search").name != "Search settings" &&
            p.at(scale_setting).name == localize("Interface scale") &&
            p.at(scale_setting).name != "Interface scale" &&
            p.at(language_setting).value == "Deutsch",
        "a chosen language renames the open panel");
  check(p.text("garden.author") == "Gr" && p.focused(language_setting),
        "the switch keeps the edits and the focus");
  p.request(Action::SetValue, "search", std::string(localize("Interface scale")));
  check(p.find(scale_setting) && !p.find("garden.snap"),
        "the search finds the translated title");
  p.request(Action::SetValue, "search", "Interface scale");
  check(p.find(scale_setting) && !p.find("garden.snap"),
        "and still the English one");

  p.request(Action::SetValue, "search", "");
  p.request(Action::Expand, density_setting);
  select_language(pseudo_language);
  p.draw();
  check(p.at(density_setting).expanded == false,
        "a switch closes a list in the old language");
  const std::set<std::string_view> data{language_setting, theme_setting};
  for (const auto &control : p.tree.controls) {
    if (control.name.find("\302\253") == std::string::npos)
      throw std::runtime_error(control.id + " keeps \"" + control.name + "\"");
    if (control.role == AccessibleRole::List && control.id != p.tree.controls[0].id + "/sections" &&
        !data.count(std::string_view(control.id).substr(control.id.find_last_of('/') + 1)) &&
        control.value.find('%') == std::string::npos &&
        control.value.find("\302\253") == std::string::npos)
      throw std::runtime_error(control.id + " keeps \"" + control.value + "\"");
  }
}

// Reports text that sticks out of its own box or out of the panel.
void check_text_fits(Rml::Element &element, Rect panel) {
  const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  if (auto *text = dynamic_cast<Rml::ElementText *>(&element)) {
    if (text->GetText().empty())
      return;
    auto &parent = *element.GetParentNode();
    for (const auto &line : text->GetLines()) {
      const float right =
          offset.x + line.position.x +
          static_cast<float>(
              Rml::ElementUtilities::GetStringWidth(text, line.text));
      if (right > panel.x + panel.width + 1 ||
          parent.GetScrollWidth() > parent.GetClientWidth() + 1)
        throw std::runtime_error("\"" + line.text + "\" is cut off");
    }
    return;
  }
  // A field scrolls its text, and a list elides its value.
  if (!element.IsVisible() || element.GetTagName() == "input" ||
      element.GetTagName() == "select")
    return;
  if (offset.x < panel.x - 1 || offset.x + size.x > panel.x + panel.width + 1)
    throw std::runtime_error(element.GetAddress() + " leaves the panel");
  for (int i = 0; i < element.GetNumChildren(); ++i)
    check_text_fits(*element.GetChild(i), panel);
}

void settings_panel_fits_every_window() {
  SettingsPanel p;
  using Key = SettingsPanel::Key;
  using Action = SettingsPanel::Action;
  p.store.set("garden.spacing", 40.);
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.open();
  p.request(Action::SetValue, "garden.slope", "steep");
  struct Case {
    int width, height;
    float scale, text;
    std::string_view language;
    bool narrow;
    float pixels = 1;  // Framebuffer pixels per unit of the window.
  };
  for (const auto &c : {Case{1000, 800, 1, 1, "en", false},
                        Case{1000, 800, 1.1f, 1, "de", false},
                        Case{1000, 800, 1.75f, 1, "ru", true},
                        Case{1000, 800, 1, 1.3f, "fr", false},
                        Case{360, 640, 1, 1, "de", true},
                        Case{360, 640, 1, 1.3f, "pt-BR", true},
                        Case{720, 800, 2, 1, pseudo_language, true},
                        Case{500, 400, 1, 1, "nl", true, 2}}) {
    try {
      select_language(c.language);
      p.h.set_size(int(c.width * c.pixels), int(c.height * c.pixels));
      p.frame.width = c.width;
      p.frame.height = c.height;
      p.frame.scale = c.scale;
      p.frame.framebuffer_scale = c.pixels;
      p.frame.appearance.text_size = c.text;
      p.draw();
      const Rect window{0, 0, float(c.width), float(c.height)};
      const auto panel = p.tree.controls.at(0).bounds;
      check(holds(window, panel) && panel.width >= .8f * std::min(c.width, 640),
            "the panel uses the window and stays inside it");
      check((p.at("sections").value.empty() == false) == c.narrow,
            "a narrow window has a list of sections above the rows");
      check_text_fits(*p.root().QuerySelector(".rv-settings"),
                      {panel.x * c.pixels, panel.y * c.pixels,
                       panel.width * c.pixels, panel.height * c.pixels});

      const auto listed = p.store.settings().search("");
      Rml::ElementList rows;
      p.root().GetElementsByClassName(rows, "rv-setting");
      check(rows.size() == listed.size() &&
                listed.size() == p.store.settings().definitions().size() - 1,
            "every setting but the hidden one has a row");
      for (auto *row : rows) {
        const auto info = border_box(*row->QuerySelector(".rv-setting-info")),
                   control =
                       border_box(*row->QuerySelector(".rv-setting-control"));
        check(control.x >= info.x + info.width - 1 ||
                  control.y >= info.y + info.height - 1,
              "a control stays clear of its title and description");
      }

      // From the first section, Tab goes through every control, brings it into
      // view and returns.
      p.request(Action::SetValue, "search", "");
      p.request(Action::Focus, "search");
      const auto list = border_box(*p.root().QuerySelector(".rv-settings-rows"));
      std::set<std::string> reached;
      do {
        p.press(Key::Tab);
        auto *row = Rml::GetContext("rmlui-visual-panes")->GetFocusElement();
        while (row && !row->IsClassSet("rv-setting"))
          row = row->GetParentNode();
        check(!row || border_box(*row).height > list.height ||
                  holds(list, border_box(*row)),
              "a focused control shows its description");
        const auto at = std::find_if(
            p.tree.controls.begin(), p.tree.controls.end(),
            [&](const auto &control) { return control.id == p.tree.focused; });
        check(at != p.tree.controls.end() && at->bounds.width > 0 &&
                  at->bounds.height > 0 && holds(panel, at->bounds),
              "a focused control is in view");
        check(reached.insert(at->id).second, "Tab visits a control once");
      } while (!p.focused("search"));
      for (const auto *item : listed)
        check(reached.count(p.at(item->id).id), "Tab reaches every setting");
      check(reached.count(p.at("close").id) &&
                reached.count(p.at("modified").id) &&
                reached.count(p.at("garden.spacing/reset").id),
            "Tab reaches the buttons");

      const Rect framebuffer{panel.x * c.pixels, panel.y * c.pixels,
                             panel.width * c.pixels, panel.height * c.pixels};
      p.request(Action::SetValue, "search", "@modified");
      check_text_fits(*p.root().QuerySelector(".rv-settings"), framebuffer);
      check(holds(panel, p.at("reset-all").bounds) &&
                p.at("reset-all").bounds.height > 0,
            "the line above the rows has room for Reset All");
      p.request(Action::SetValue, "search", "");

      expect("panel background", p.h.theme_color("editorWidget.background"),
             p.h.pixel(int((panel.x + panel.width / 2) * c.pixels),
                       int((panel.y + 3) * c.pixels)));
      check(p.h.pixel(1, 1) != p.h.theme_color("editorWidget.background"),
            "the window around the panel is not the panel");
    } catch (const std::exception &error) {
      throw std::runtime_error(std::string(c.language) + " in " +
                               std::to_string(c.width) + " x " +
                               std::to_string(c.height) + " at " +
                               std::to_string(c.scale) + ": " + error.what());
    }
  }
}

// Compares every text below an element with what is painted behind it. Text
// outside the clip was not painted.
void check_legible(Rml::Element &element, const Rect &clip,
                   const parity::states::Probe &probe, double opacity = 1) {
  // An unavailable command is dimmed on purpose. The reason below it is not.
  if (!element.IsVisible() ||
      (element.IsClassSet("quick-pick-caption") &&
       element.GetParentNode()->IsClassSet("unavailable")))
    return;
  const auto &style = element.GetComputedValues();
  opacity *= style.opacity();
  const auto &tag = element.GetTagName();
  const bool field = tag == "input" || tag == "select";
  std::string text = field ? tag : "";
  for (int i = 0; i < element.GetNumChildren() && !field; ++i) {
    if (auto *node = dynamic_cast<Rml::ElementText *>(element.GetChild(i)))
      text += node->GetText();
    else
      check_legible(*element.GetChild(i), clip, probe, opacity);
  }
  if (text.empty())
    return;
  // The corner of a line has no ink. A field's text starts after its padding.
  const auto at = element.GetAbsoluteOffset(field ? Rml::BoxArea::Border
                                                  : Rml::BoxArea::Content);
  const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
  const float x = at.x + (field ? 4 : 0),
              y = at.y + (field ? size.y / 2 : 1);
  if (x < clip.x || y < clip.y || x >= clip.x + clip.width ||
      y >= clip.y + clip.height)
    return;
  const auto ink = style.color();
  probe.contrast("\"" + text + "\"", "text",
                 {ink.red, ink.green, ink.blue, ink.alpha}, probe.pixel(x, y),
                 opacity);
}

void settings_panel_is_legible_in_every_theme() {
  const auto fixture =
      read_fixture(RMLUI_VISUAL_PARITY_DIR "/workbench_states.json");
  SettingsPanel p;
  using Action = SettingsPanel::Action;
  p.store.set("garden.pattern", "lines", SettingScope::Workspace);
  p.store.set("garden.spacing", 40.);
  p.open();
  // Shows an invalid draft and a problem below the rows too.
  p.request(Action::SetValue, "garden.slope", "steep");
  p.save_problem = "The disk is full.";
  p.request(Action::SetValue, "garden.author", "Linus");
  p.press(SettingsPanel::Key::Tab);
  auto &panel = *p.root().QuerySelector(".rv-settings");
  auto &list = *p.root().QuerySelector(".rv-settings-rows");
  for (const auto &info : builtin_color_themes()) {
    p.h.set_theme(info.theme);
    const parity::states::Probe probe{p.h, fixture, std::string(info.label)};
    const auto legible = [&] {
      for (auto *part : {".rv-settings-header", ".rv-settings-search",
                         ".rv-settings-sections", ".rv-settings-found",
                         ".rv-settings-status"})
        check_legible(*panel.QuerySelector(part), border_box(panel), probe);
      check_legible(list, border_box(list), probe);
    };
    for (const char *query : {"", "@modified", "no such setting"}) {
      p.request(Action::SetValue, "search", query);
      for (float next = 0; next < list.GetScrollHeight();
           next += list.GetClientHeight()) {
        list.SetScrollTop(next);
        p.draw();
        legible();
      }
    }
    p.hover("clear-search");
    legible();
    p.request(Action::SetValue, "search", "@modified");
    for (const char *part : {"reset-all", "scope/workspace", "sections/0"}) {
      if (!p.find(part))
        continue;
      p.hover(part);
      legible();
    }

    // The ring takes the place of a border. What is around it is painted
    // already.
    std::size_t rings = 0;
    for (const char *kind :
         {".rv-table-filter", ".rv-table-clear", ".rv-settings-header button",
          ".rv-settings-search button.square", ".rv-settings-scope button",
          ".rv-settings-found button", ".rv-settings-entry.selected",
          ".rv-setting:not(.rv-hidden) .rv-setting-reset",
          ".rv-setting:not(.rv-hidden) .rv-setting-field"}) {
      auto *element = panel.QuerySelector(kind);
      if (!element || !element->Focus(true))
        throw std::runtime_error(std::string("no focus on ") + kind);
      element->GetOwnerDocument()->UpdateDocument();
      const auto ink = element->GetComputedValues().border_top_color();
      const auto box = border_box(*element);
      // The clear button is inside the field, whose own border is above it.
      const float y = element->IsClassSet("rv-table-clear") ? box.y + 3 : box.y - 2;
      probe.contrast(kind, "focus", {ink.red, ink.green, ink.blue, ink.alpha},
                     probe.pixel(box.x + box.width / 2, y));
      ++rings;
    }
    check(rings == 9, "every kind of control was compared");
  }
}

void quick_pick_is_legible_in_every_theme() {
  auto fixture = read_fixture(RMLUI_VISUAL_PARITY_DIR "/workbench_states.json");
  // The GPU rounds the translucent fill of a selected row by up to one step.
  fixture["minimumContrast"]["text"] = 4.45;
  CanvasHarness h{1, 900, 600};
  auto &wb = h.workbench();
  std::vector<CommandContribution> items{
      {"plant", "Plant a row", "Beds", "Ctrl+P"},
      {"water", "Water the beds", "Beds", "Ctrl+W"},
      {"sell", "Sell the harvest", "Market"}};
  for (auto &item : items)
    item.detail = "Every bed";
  items.back().enabled = false;
  items.back().disabled_reason = "Nothing is ripe yet";
  for (const bool grouped : {true, false}) {
    QuickPickPrompt prompt{"Run a command", "No matching commands"};
    prompt.grouped = grouped;
    for (const auto &info : builtin_color_themes()) {
      h.set_theme(info.theme);
      const parity::states::Probe probe{h, fixture, std::string(info.label)};
      wb.open_quick_pick(prompt);
      const auto draw = [&] {
        h.frame();
        wb.place_quick_pick(items, {100, 40, 700, 500});
        wb.render_quick_pick(900, 600);
      };
      draw();
      auto &surface = *Rml::GetContext("rmlui-visual-quick-pick")
                           ->GetDocument(0)
                           ->GetElementById("quick-pick");
      check_legible(surface, border_box(surface), probe);
      const auto row = wb.quick_pick_bounds("water");
      wb.input_quick_pick({{row.x + 5, row.y + 5}, {}, {}});
      draw();
      check_legible(surface, border_box(surface), probe);
      wb.close_quick_pick();
    }
  }
}

// The browser derives the same colors for the same themes.
void corrected_colors_match_the_web() {
  const auto token = [](BuiltinTheme id, const std::string &name) {
    const auto &theme = builtin_color_theme(id);
    const auto sheet = design_tokens_stylesheet(
        resolve_colors(vscode_color_registry(), theme), theme.type);
    const auto key = "--workbench-contrast-" + name + ": ";
    const auto from = sheet.find(key) + key.size();
    return sheet.substr(from, sheet.find(';', from) - from);
  };
  const std::string raw = "var(--vscode-focusBorder)";
  expect("a legible color", raw, token(BuiltinTheme::Dark2026, "dialog-focus"));
  expect("a focus ring", std::string("#546fc0ff"),
         token(BuiltinTheme::MonokaiDimmed, "dialog-focus"));
  expect("a light focus ring", std::string("#997e60ff"),
         token(BuiltinTheme::SolarizedLight, "dialog-focus"));
  expect("an error", std::string("#c6413aff"),
         token(BuiltinTheme::LightModern, "dialog-error"));
  expect("a picker heading", std::string("#686f77ff"),
         token(BuiltinTheme::LightModern, "quick-pick-heading"));
  expect("a picker detail", std::string("#6b6b6bff"),
         token(BuiltinTheme::QuietLight, "quick-pick-detail"));
  expect("a selected picker row", std::string("#616161ff"),
         token(BuiltinTheme::SolarizedLight, "quick-pick-selection"));
  expect("a placeholder", std::string("#565e5dff"),
         token(BuiltinTheme::SolarizedLight, "placeholder"));
}

void interface_scale_resizes_the_text_of_every_view() {
  SettingsPanel p;
  auto &wb = p.h.workbench();
  p.h.add_content_sheet(workbench_views_stylesheet);
  TablePane table(wb, [](auto &&...) {}, {});
  table.place({80, 40, 480, 300});
  table.set_visible(true);
  table.update(mounted_records(), "Records");
  JobsViewPane jobs(p.h.body(), [](auto &&...) {});
  jobs.update({"tasks", 1, {{"import", "Import", "Reading", "", .4, true}}});
  DialogOverlay dialog(p.h.body(), [](auto &&) {});
  DialogState question;
  question.id = "close";
  question.open = true;
  question.title = "Close the garden?";
  question.message = "Your last change is not saved.";
  question.actions = {{"close", "Close", true, false}};
  dialog.update(question);
  p.open();
  wb.open_quick_pick({"Run a command", "No matching commands"});

  constexpr auto chrome = "rmlui-visual-workbench", panes = "rmlui-visual-panes",
                 picker = "rmlui-visual-quick-pick", content = "canvas-test";
  const std::pair<const char *, const char *> texts[] = {
      {panes, ".rv-settings-heading"},
      {panes, ".rv-settings-search .rv-table-filter"},
      {panes, ".rv-settings-entry"},
      {panes, ".rv-settings-category"},
      {panes, ".rv-setting-title"},
      {panes, ".rv-setting-hint"},
      {panes, ".rv-setting-control select"},
      {panes, ".rv-setting-field"},
      {panes, ".rv-setting-unit"},
      {panes, ".rv-table-row .rv-table-cell"},
      {panes, ".rv-pane-tooltip"},
      {picker, "#quick-pick-search"},
      {picker, ".quick-pick-row .quick-pick-label"},
      {chrome, "#toolbar"},
      {chrome, "#tooltip"},
      {content, ".rv-dialog-title"},
      {content, ".rv-dialog-message"},
      {content, ".rv-job-heading strong"},
  };
  std::vector<std::pair<float, float>> normal;
  for (const float scale : {1.f, 2.f}) {
    p.frame.scale = scale;
    p.h.set_dp_ratio(scale);
    p.draw();
    wb.place_quick_pick({{"plant", "Plant a row", "Garden"}},
                        {200, 40, 600, 400});
    p.h.context().Update();
    for (std::size_t i = 0; i < std::size(texts); ++i) {
      const auto &[context, selector] = texts[i];
      const auto *element =
          Rml::GetContext(context)->GetDocument(0)->QuerySelector(selector);
      if (!element)
        throw std::runtime_error(std::string("no ") + selector);
      const auto &style = element->GetComputedValues();
      const std::pair size{style.font_size(), style.line_height().value};
      if (scale == 1)
        normal.push_back(size);
      else if (std::abs(size.first - 2 * normal[i].first) > .1f ||
               std::abs(size.second - 2 * normal[i].second) > .1f)
        throw std::runtime_error(
            std::string(selector) + " goes from " +
            std::to_string(normal[i].first) + " to " +
            std::to_string(size.first) + " px, with lines of " +
            std::to_string(normal[i].second) + " and " +
            std::to_string(size.second) + " px");
    }
  }
}

void framework_settings_apply_over_the_hosts_defaults() {
  CanvasHarness h{1, 640, 480};
  auto &wb = h.workbench();
  select_language("en");
  SettingsStore store;
  store.define(framework_settings());
  auto garden = std::make_shared<ColorTheme>(
      builtin_color_theme(BuiltinTheme::Light2026));
  garden->label = "Garden";
  garden->colors["editor.background"] = {10, 60, 20};
  const auto background = [&] {
    return css_color(*wb.theme_color("editor.background"));
  };
  Frame frame = h.workbench_frame();
  frame.appearance.compact = true;
  const auto apply = [&](bool system_reduces_motion = false) {
    apply_framework_settings(store.settings(),
                             {garden, 1.5f, system_reduces_motion}, wb, frame);
    wb.update(frame, {});
  };
  store.set(scale_setting, "200%");
  apply();
  apply();
  check(frame.scale == 3, "the scale multiplies the host's own, once");
  expect("the host's own theme", css_color({10, 60, 20}), background());
  check(!frame.appearance.compact && frame.appearance.text_size == 1 &&
            !frame.appearance.reduced_motion,
        "the settings own density, text size and motion");
  apply(true);
  check(frame.appearance.reduced_motion,
        "the system's reduced motion stays on");

  store.set(theme_setting, "dark");
  store.set(text_size_setting, "130%");
  store.set(density_setting, "compact");
  store.set(reduced_motion_setting, "on");
  store.set(language_setting, "fr");
  apply();
  check(wb.theme_type() == ColorThemeType::Dark &&
            background() == css_color(builtin_color_theme(BuiltinTheme::Dark2026)
                                          .colors.at("editor.background")) &&
            frame.appearance.compact && frame.appearance.reduced_motion &&
            std::abs(frame.appearance.text_size - 1.3f) < 1e-6f &&
            current_language() == "fr",
        "every core setting takes effect");
  store.reset(theme_setting);
  apply();
  expect("the default brings the host's theme back", css_color({10, 60, 20}),
         background());

  store.define({});
  frame.scale = 1.25f;
  apply();
  check(frame.scale == 1.25f && frame.appearance.compact &&
            current_language() == "fr",
        "a host without these settings keeps control of them");
  select_language("en");
}

void installed_fonts_draw_every_language() {
  CanvasHarness h{1, 640, 200};
  struct English {
    ~English() { select_language("en"); }
  } restore;
  const auto show = [&](std::string_view text, std::string_view attributes) {
    h.body().SetInnerRML("<div style=\"font-size: 64px; color: white;\"" +
                         std::string(attributes) + ">" + std::string(text) +
                         "</div>");
    h.frame();
    return h.pixels();
  };
  select_language("en");
  const auto missing = show("\xef\xbf\xbe", ""); // No font draws U+FFFE.
  check(font_covers_language("en") && font_covers_language("de"),
        "the bundled font has the letters of Western Europe");
  for (const auto &info : locales()) {
    const auto letters = language_letters(info.locale);
    // A computer without a font for a language cannot choose it.
    if (letters.empty() || !font_covers_language(info.locale))
      continue;
    std::set<std::vector<std::uint8_t>> shapes{missing};
    for (const char32_t letter : letters) {
      const auto text = Rml::StringUtilities::ToUTF8(
          static_cast<Rml::Character>(letter));
      const auto drawn =
          show(text, " lang=\"" + std::string(info.locale) + "\"");
      if (drawn == missing || drawn == show(" ", ""))
        throw std::runtime_error(std::string(info.locale) + " lacks " + text);
    }
  }

  // The same character, as Chinese and as Japanese readers write it.
  const auto own_font = [](std::string_view region) {
    for (const auto *font : system_fonts(region))
      if (font->language == region && !find_system_font(font->regular).empty())
        return true;
    return false;
  };
  if (!own_font("zh-CN") || !own_font("ja"))
    return;
  constexpr auto character = "直";
  const auto chinese = show(character, " lang=\"zh-CN\""),
             japanese = show(character, " lang=\"ja\"");
  check(chinese != japanese, "a language tag selects the regional shape");
  select_language("zh-CN");
  check(show(character, "") == chinese,
        "text without a tag has the shape of the interface language");
  select_language("ja");
  h.frame();
  check(h.pixels() == japanese,
        "a switch of the language redraws text that stays the same");
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  return run_cases(
      "workbench_views_test.cpp",
      {
          {"Settings typed values",
           settings_panel_saves_and_refuses_typed_values},
          {"Settings choices", settings_panel_previews_choices_before_saving},
          {"Settings definitions", settings_panel_follows_new_definitions},
          {"Settings search and reset", settings_panel_searches_and_resets},
          {"Settings modified filter",
           settings_panel_filters_and_resets_modified_settings},
          {"Settings section keyboard",
           settings_panel_enters_a_section_by_keyboard},
          {"Settings list keys", settings_panel_finds_choices_by_key},
          {"Settings scopes", settings_panel_tells_the_scopes_apart},
          {"Settings Escape and focus return",
           settings_panel_closes_in_steps_and_returns_the_focus},
          {"Settings input isolation",
           settings_panel_takes_all_input_of_the_window},
          {"Settings language switch", settings_panel_follows_the_language},
          {"Settings layout", settings_panel_fits_every_window},
          {"Settings contrast", settings_panel_is_legible_in_every_theme},
          {"Quick Pick contrast", quick_pick_is_legible_in_every_theme},
          {"corrected colors", corrected_colors_match_the_web},
          {"interface scale", interface_scale_resizes_the_text_of_every_view},
          {"framework settings",
           framework_settings_apply_over_the_hosts_defaults},
          {"fonts for every language", installed_fonts_draw_every_language},
          {"native host surface isolation", native_host_surfaces_are_isolated},
          {"docked editor pixel edges", docked_editors_share_pixel_edges},
          {"single fixed editor slot", fixed_editor_uses_its_full_slot},
          {"split gestures and narrow tab close", split_gestures_and_narrow_tab_close},
          {"presented editor groups", present_reports_the_open_editor_groups},
          {"retained Assistant mount",
           retained_assistant_survives_reload_and_routes_input},
          {"Assistant tool permissions",
           assistant_permissions_follow_live_registrations},
          {"Assistant dangerous access confirmation",
           assistant_requires_explicit_confirmation_to_skip_approvals},
          {"workbench UI parity",
           [&] { workbench_ui_matches_fixture(argv[1]); }},
          {"native chrome",
           [] {
             parity::chrome::check_chrome(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_chrome.json"));
           }},
          {"native navigation",
           [] {
             parity::navigation::check_navigation(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_navigation.json"));
           }},
          {"native semantics",
           [] {
             parity::semantics::check_semantics(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_semantics.json"));
           }},
          {"native states",
           [] {
             parity::states::check_states(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_states.json"));
           }},
          {"native screenshot",
           [] {
             parity::visual::check_visual(read_fixture(
                 RMLUI_VISUAL_PARITY_DIR "/workbench_visual.json"));
           }},
          {"collection accessibility replacement",
           collection_accessibility_replaces_a_multi_selection},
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
          {"announcements", announcements_reach_screen_readers},
          {"activity focus follows input", activity_focus_follows_input},
          {"labeled activity destinations",
           labeled_activity_tracks_live_destinations},
          {"activity group separators",
           activity_separators_preserve_navigation},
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
          {"header toggle semantics",
           header_toggle_keeps_its_name_and_updates_its_state},
          {"status labels fit separate icon and text runs",
           status_labels_fit_separate_icon_and_text_runs},
          {"status navigation and hover dismissal",
           status_navigation_and_hover_dismissal},
          {"controller activity switching and badges",
           controller_dispatches_activity_panels_and_preserves_unhandled_commands},
          {"compact tool help", tool_help_stays_out_of_compact_captions},
          {"floating action bar with labels", floating_action_bar_with_labels},
          {"opengl clear preserves filtered tooltip transparency",
           opengl_clear_preserves_filtered_tooltip_transparency},
          {"closed picker pixels", closed_picker_leaves_no_pixels_in_a_shadow},
          {"collection honors snapshot primary_id",
           collection_honors_snapshot_primary_id},
          {"controller hides inactive sidebar collections",
           controller_hides_inactive_sidebar_collections},
          {"controller stack sash and square collection rows",
           controller_stack_sash_and_square_collection_rows},
          {"controller primary sidebar never orphans containers",
           controller_primary_sidebar_never_orphans_containers},
          {"collection hides unreadable narrow detail slivers",
           collection_hides_unreadable_narrow_detail_slivers},
          {"pointer focus never shows a tooltip",
           pointer_focus_never_shows_a_tooltip},
          {"collection keeps short details and counts at fractional scales",
           collection_keeps_short_details_and_counts_at_fractional_scales},
          {"collection stacks and wraps tree labels",
           collection_stacks_and_wraps_tree_labels},
          {"collection row icons", collection_rows_show_icons},
          {"collection parts", collection_rows_can_start_a_new_part},
          {"collection retains nested focus and scoped disclosures",
           collection_keeps_nested_focus_and_scoped_disclosures},
          {"collection contains long nested badges",
           collection_contains_long_nested_badges},
          {"collection scrolls mixed height rows",
           collection_scrolls_mixed_height_rows},
          {"layout state and tracker enforce reference invariants",
           layout_state_and_tracker_enforce_reference_invariants},
          {"controller container commands and provider policy",
           controller_container_commands_respect_provider_policy},
          {"controller layout command visibility",
           controller_layout_commands_follow_live_visibility},
          {"keyboard of closing parts",
           closing_parts_give_the_keyboard_to_the_editor},
          {"Activity Bar focus", activity_icons_lead_into_the_view_they_open},
          {"F6 rounds", f6_reaches_the_content_between_two_rounds},
          {"controller unified regions inline bar and zen mode",
           controller_unified_regions_inline_bar_and_zen_mode},
          {"collection separates selection from activation",
           collection_separates_selection_from_activation},
          {"collection empties while its scrollbar shows",
           collection_empties_while_its_scrollbar_shows},
          {"collection rejects invalid tree updates",
           collection_rejects_invalid_tree_updates},
          {"collection preserves click across intervening identical shared "
           "snapshot",
           collection_preserves_click_across_intervening_identical_shared_snapshot},
      });
}
