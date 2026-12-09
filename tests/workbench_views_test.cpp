#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_menu.hpp>
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>

#include <string>
#include <vector>

using namespace rmlui_visual;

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
    TableView table(h.body(), [&](std::string_view view, std::string_view row, std::string_view column, bool asc,
            std::string_view filter, std::size_t offset, std::size_t, bool ctrl, bool shift) {
        check(view == "records", "table emits its view ID");
        events.push_back({std::string(row), std::string(column), std::string(filter), offset, asc, ctrl, shift});
    });
    TableSnapshot snapshot;
    snapshot.view_id = "records";
    snapshot.columns = {{"name", "Name"}, {"value", "Value", true, false}};
    snapshot.total_rows = snapshot.total_unfiltered = 1000;
    for (std::size_t i = 0; i < 100; ++i)
        snapshot.rows.push_back({"row-" + std::to_string(i), {{"Row " + std::to_string(i), {}}, {"42", 42.0}}});
    table.update(snapshot);
    h.context().Update();
    table.layout();
    h.context().Update();

    auto* viewport = h.body().QuerySelector(".rv-table-viewport");
    Rml::ElementList rows;
    viewport->QuerySelectorAll(rows, ".rv-table-row");
    check(!rows.empty() && rows.size() < snapshot.rows.size(), "only viewport rows are mounted");
    rows.front()->DispatchEvent("click", {{"ctrl_key", Rml::Variant(true)}, {"shift_key", Rml::Variant(true)}});
    check(events.size() == 1 && events.back().row == "row-0" && events.back().ctrl && events.back().shift,
        "table forwards row and modifiers");
    viewport->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_DOWN))}});
    check(events.back().row == "row-1", "keyboard advances to the next row");
    auto* heading = h.body().QuerySelector(".rv-table-header button");
    heading->DispatchEvent("click", {});
    check(events.back().column == "name" && events.back().ascending, "sortable header emits ascending query");
    auto* filter = static_cast<Rml::ElementFormControlInput*>(h.body().QuerySelector(".rv-table-filter"));
    filter->SetValue("match");
    filter->DispatchEvent("change", {});
    check(events.back().filter == "match" && events.back().offset == 0, "filter resets the query window");
    filter->Focus();
    filter->SetValue("match more");
    filter->DispatchEvent("change", {});
    snapshot.query.filter_text = "match";
    ++snapshot.revision;
    table.update(snapshot);
    check(filter->GetValue() == "match more", "older query acknowledgement preserves a newer draft");
    check(heading->Focus(), "column header can take focus");
    snapshot.columns[0].label = "Updated name";
    snapshot.query.filter_text = "match more";
    ++snapshot.revision;
    table.update(snapshot);
    check(h.context().GetFocusElement() == heading && h.body().QuerySelector(".rv-table-header button") == heading,
        "column identity and focus survive a snapshot");
    h.context().Update();
    viewport->SetScrollTop(10000.f);
    table.layout();
    check(events.back().offset > 100, "scrolling beyond the current page requests its window");
}

void jobs_and_dialog_dispatch_commands_and_one_response_per_revision() {
    CanvasHarness h{1, 640, 480};
    h.add_content_sheet(workbench_views_stylesheet);
    std::vector<std::string> commands;
    JobsViewPane jobs(h.body(), [&](std::string_view view, std::string_view id, std::string_view command) {
        check(view == "tasks", "jobs emit their view ID");
        commands.push_back(std::string(id) + ":" + std::string(command));
    });
    jobs.update({"tasks", 1, {
        {"running", "Build", "Working", "", 0.4, true, false, true, false},
        {"finished", "Export", "Done", "Failed", 1.0, false, false, false, true},
    }});
    check(h.body().QuerySelector(".rv-job-fill") && h.body().QuerySelector(".rv-job-error"),
        "jobs render progress and errors");
    Rml::ElementList buttons;
    h.body().QuerySelectorAll(buttons, ".rv-job button");
    check(buttons.size() == 2, "running and finished jobs have commands");
    for (auto* button : buttons) button->DispatchEvent("click", {});
    check(commands == std::vector<std::string>{"running:cancel", "finished:dismiss"}, "job commands are dispatched");

    std::vector<DialogResponse> responses;
    DialogOverlay dialog(h.body(), [&](const DialogResponse& response) { responses.push_back(response); });
    DialogState state;
    state.id = "request";
    state.open = true;
    state.kind = DialogKind::Prompt;
    state.prompt_value = "Initial";
    state.actions = {{"apply", "Apply", true, false}};
    dialog.update(state);
    auto* input = static_cast<Rml::ElementFormControlInput*>(h.body().QuerySelector(".rv-dialog-input"));
    check(input && input->GetValue() == "Initial", "prompt renders the initial text");
    input->SetValue("Updated");
    input->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_RETURN))}});
    h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
    check(responses.size() == 1 && responses[0].action_id == "apply" && responses[0].input_text == "Updated",
        "Enter submits the prompt once");
    ++state.revision;
    state.kind = DialogKind::File;
    state.default_path = "output.bin";
    dialog.update(state);
    input = static_cast<Rml::ElementFormControlInput*>(h.body().QuerySelector(".rv-dialog-input"));
    input->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_ESCAPE))}});
    check(responses.size() == 2 && responses[1].cancelled && responses[1].selected_path == "output.bin",
        "Escape cancels the new file revision");
    ++state.revision;
    state.open = true;
    state.actions = {{"apply", "Apply", true, true}, {"cancel", "Cancel", false, false}};
    dialog.update(state);
    auto* cancel = h.body().QuerySelector("[data-dialog-action=cancel]");
    const auto before = responses.size();
    check(cancel && cancel->Focus(), "Cancel can take focus");
    cancel->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_RETURN))}});
    check(responses.size() == before + 1 && responses.back().cancelled && responses.back().action_id == "cancel",
        "Enter activates the focused Cancel action");
    state.open = false;
    dialog.update(state);
    state.open = true;
    dialog.update(state);
    h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
    h.body().QuerySelector(".rv-dialog button")->DispatchEvent("click", {});
    check(responses.size() == before + 2 && responses.back().action_id == "apply" && !responses.back().cancelled,
        "closing and reopening with the same ID and revision allows one new response");

}

void context_menu_stays_in_bounds_and_closes() {
    CanvasHarness h{1, 640, 480};
    h.add_content_sheet(workbench_views_stylesheet);
    ActionRegistry actions;
    int calls = 0;
    actions.add_contextual({"inspect", "Inspect"}, [&](const ActionContext& target) {
        check(target.item == "record", "menu keeps the originating action target");
        ++calls;
    });
    ContextMenu menu(h.body(), actions);
    const Rect bounds{0, 0, 350, 250};
    const auto open = [&] { menu.open(349, 249, bounds, {{"inspect", ""}}, {"records", "", "record"}); };
    open();
    h.context().Update();
    auto* popup = h.body().QuerySelector(".rv-context-menu");
    check(popup && menu.is_open(), "menu is visible");
    const auto position = popup->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = popup->GetBox().GetSize(Rml::BoxArea::Border);
    check(position.x + size.x <= bounds.width + 1.f && position.y + size.y <= bounds.height + 1.f,
        "menu fits inside the requested bounds");
    popup->QuerySelector("button")->DispatchEvent("click", {});
    check(calls == 1 && !menu.is_open(), "menu invokes the action and closes");
    open();
    popup->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(Rml::Input::KI_ESCAPE))}});
    check(!menu.is_open(), "Escape closes the menu");
    open();
    h.body().QuerySelector(".rv-context-overlay")->DispatchEvent("mousedown", {});
    check(!menu.is_open() && calls == 1, "click outside closes without invoking an action");
    menu.open(20, 20, bounds, {{"inspect", "First"}, {"inspect", "Disabled", false}, {"inspect", "Last"}},
        {"records", "", "record"});
    Rml::ElementList buttons;
    popup->QuerySelectorAll(buttons, "button");
    const auto key = [&](Rml::Input::KeyIdentifier value) {
        h.context().GetFocusElement()->DispatchEvent("keydown", {{"key_identifier", Rml::Variant(int(value))}});
    };
    check(buttons.size() == 3 && h.context().GetFocusElement() == buttons[0], "first enabled menu item takes focus");
    key(Rml::Input::KI_DOWN);
    check(h.context().GetFocusElement() == buttons[2], "Down skips a disabled menu item");
    key(Rml::Input::KI_DOWN);
    check(h.context().GetFocusElement() == buttons[0], "Down wraps");
    key(Rml::Input::KI_UP);
    check(h.context().GetFocusElement() == buttons[2], "Up wraps");
    key(Rml::Input::KI_HOME);
    check(h.context().GetFocusElement() == buttons[0], "Home focuses first");
    key(Rml::Input::KI_END);
    check(h.context().GetFocusElement() == buttons[2], "End focuses last");
    key(Rml::Input::KI_RETURN);
    check(!menu.is_open() && calls == 2, "Enter invokes the focused action");
}

}

int main() {
    return run_cases("workbench_views_test.cpp", {
        {"table", table_renders_the_window_and_dispatches_interactions},
        {"jobs and dialog", jobs_and_dialog_dispatch_commands_and_one_response_per_revision},
        {"context menu", context_menu_stays_in_bounds_and_closes},
    });
}
