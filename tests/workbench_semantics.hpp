#pragma once

#include "canvas_harness.hpp"
#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <RmlUi/Core/ElementUtilities.h>
#include <nlohmann/json.hpp>

namespace rmlui_visual::parity::semantics {

using Json = nlohmann::json;

inline void expect(std::string_view label, const Json& expected, const Json& actual) {
    if (expected != actual) throw std::runtime_error("native " + std::string(label) + ": expected " + expected.dump() +
        ", actual " + actual.dump());
}

inline const std::string& str(const Json& object, const char* key) {
    return object.at(key).get_ref<const std::string&>();
}

inline Rml::Element& visible(Rml::Element& parent, const char* selector) {
    auto* element = parent.QuerySelector(selector);
    expect(std::string(selector) + " visible", true, element && element->IsVisible(true) &&
        element->GetOffsetWidth() > 0 && element->GetOffsetHeight() > 0);
    return *element;
}

inline Rml::String single_line(Rml::Element& parent, const char* selector) {
    auto& element = visible(parent, selector);
    auto label = element.GetInnerRML();
    const auto width = Rml::ElementUtilities::GetStringWidth(&element, label);
    const auto height = element.GetComputedValues().line_height().value;
    const auto size = element.GetBox().GetSize();
    if (size.x + 1 < width || std::abs(size.y - height) > 1)
        throw std::runtime_error("native " + std::string(selector) + " " + label + ": expected one line at least " +
            std::to_string(width) + "px wide by " + Json(height).dump() + "px, actual " + Json::array({size.x, size.y}).dump());
    return label;
}

inline const AccessibleControl& node(const AccessibilityFrame& frame, AccessibleRole role, const std::string& name) {
    for (const auto& item : frame.controls) {
        if (item.role != role || item.name != name) continue;
        expect(name + " accessible bounds", true, item.bounds.width > 0 && item.bounds.height > 0);
        return item;
    }
    Json names = Json::array();
    for (const auto& item : frame.controls) if (item.role == role) names.push_back(item.name);
    const char* type = role == AccessibleRole::Tab ? "tab" : role == AccessibleRole::TabList ? "tablist" :
        role == AccessibleRole::Dialog ? "dialog" :
        role == AccessibleRole::Edit ? "textbox" : role == AccessibleRole::ProgressBar ? "progressbar" :
        role == AccessibleRole::Status ? "status" : "button";
    throw std::runtime_error(std::string("native accessible ") + type + ": expected " + name + ", actual " + names.dump());
}

inline void actionable(const AccessibleControl& control) {
    expect(control.name + " enabled, focusable, invokable", true, control.enabled && control.focusable && control.invokable);
}

template<class View>
inline AccessibilityFrame describe(CanvasHarness& h, const View& view) {
    h.frame();
    AccessibilityFrame frame;
    view.describe_accessibility(frame, h.workbench_frame().framebuffer_scale);
    h.workbench().describe_accessibility(frame);
    return frame;
}

inline void tabs(CanvasHarness& h, const Json& spec) {
    auto& workbench = h.workbench();
    EditorGroups<std::string> groups;
    const auto& items = spec.at("items");
    for (const auto& item : items) groups.open_background(str(item, "id"));
    std::vector<ViewHeaderItem> header;
    const auto present = [&](const char* step) {
        std::vector<EditorTab> tabs;
        for (const auto& item : items)
            tabs.push_back({str(item, "id"), str(item, "title"), groups.active() == str(item, "id"), false, true});
        header = editor_tab_header(tabs, "More", "Close", false);
        h.frame([&] { workbench.place_view_header(header, 0, 0, 640, 60, "editors", true); });
        AccessibilityFrame frame;
        workbench.describe_accessibility(frame);
        const auto& list = node(frame, AccessibleRole::TabList, str(spec, "label"));
        for (const auto& tab : tabs) {
            const auto& control = node(frame, AccessibleRole::Tab, tab.title);
            actionable(control);
            expect(tab.title + " tablist", list.id, control.parent);
            expect(tab.title + " selected state", true, control.selected.has_value());
            expect(tab.title + " selected", tab.title == str(spec, step), *control.selected);
            if (*control.selected && step == std::string_view("selected")) expect("tab focus", control.id, frame.focused);
        }
    };
    present("initial");
    const auto& target = items.at(spec.at("activate").get<std::size_t>());
    const auto command = view_header_id(ViewHeaderAction::View, str(target, "id"));
    expect("tab focus action", true, workbench.focus_control(view_mount_control_id("editors", command)));
    Input input;
    input.enter = true;
    workbench.input(input);
    const auto commands = workbench.take_view_commands("editors");
    expect("tab activation", Json::array({command}), commands);
    groups.open(std::string(view_tab_target(header, commands.front())));
    present("selected");
    workbench.hide_view_header("editors");
}

inline void table(CanvasHarness& h, const Json& spec) {
    TableModel model(str(spec, "viewId"));
    const auto& column = spec.at("column");
    model.set_columns({{str(column, "id"), str(column, "label")}});
    std::vector<TableRow> source;
    for (const auto& row : spec.at("rows")) source.push_back({str(row, "id"), {{str(row, "text"), {}}}});
    model.set_rows(std::move(source));
    for (const auto& id : spec.at("initialSelection")) model.select(id.get<std::string>(), true);
    Json events = Json::array();
    TableView view(h.body(), [&](std::string_view id, std::string_view row, std::string_view sort, bool ascending,
            std::string_view filter, std::size_t offset, std::size_t limit, bool ctrl, bool shift) {
        if (row.empty()) {
            events.push_back({{"viewId", std::string(id)}, {"query", {{"sortColumn", std::string(sort)},
                {"ascending", ascending}, {"filterText", std::string(filter)}, {"offset", offset}, {"limit", limit}}}});
            model.set_query({std::string(sort), std::string(filter), ascending, offset, limit});
        } else {
            events.push_back({{"viewId", std::string(id)}, {"rowId", std::string(row)}, {"ctrl", ctrl}, {"shift", shift}});
            model.select(row, ctrl, shift);
        }
    });
    const auto present = [&] {
        view.update(model.snapshot());
        h.context().Update();
        view.layout();
        h.frame();
    };
    present();
    visible(h.body(), ".rv-table-header button").DispatchEvent("click", {});
    expect("table sort payload", Json::array({spec.at("sort")}), events);
    present();
    auto& header = visible(h.body(), ".rv-table-header button");
    expect("table column label", str(column, "label"), single_line(header, ".rv-table-text"));
    expect("table ascending indicator", "ascending", header.GetAttribute<Rml::String>("aria-sort", ""));
    visible(header, ".icon");
    const auto labels = [&](bool selection) {
        Rml::ElementList rows;
        h.body().QuerySelectorAll(rows, ".rv-table-row");
        Json result = Json::array();
        for (auto* row : rows) {
            const bool selected = row->IsClassSet("selected");
            expect("table selection state", selected, row->GetAttribute<Rml::String>("aria-selected", "") == "true");
            if (!selection || selected) result.push_back(visible(*row, ".rv-table-cell").GetInnerRML());
        }
        return result;
    };
    expect("table sorted rows", spec.at("orderedLabels"), labels(false));
    visible(h.body(), ".rv-table-row").DispatchEvent("click", {{"ctrl_key", Rml::Variant(true)}});
    expect("table selection payload", Json::array({spec.at("sort"), spec.at("select")}), events);
    present();
    expect("table selected rows", spec.at("selectedLabels"), labels(true));
}

inline void jobs(CanvasHarness& h, const Json& spec) {
    Json events = Json::array();
    JobsViewPane view(h.body(), [&](std::string_view id, std::string_view job, std::string_view command) {
        events.push_back({{"viewId", std::string(id)}, {"jobId", std::string(job)}, {"command", std::string(command)}});
    });
    const auto& initial = spec.at("initial");
    JobsSnapshot snapshot{str(spec, "viewId"), 0, {{str(spec, "id"), str(spec, "label"), str(initial, "phase"),
        "", initial.at("fraction").get<double>(), true}}};
    auto& entry = snapshot.entries.front();
    const auto action_text = [&] {
        return single_line(h.body(), ".rv-job button .action-label") + " " + single_line(h.body(), ".rv-job strong");
    };
    std::string progress_id, live_id;
    const auto present = [&](const Json& expected, const char* action) {
        ++snapshot.revision;
        view.update(snapshot);
        const auto frame = describe(h, view);
        const auto& progress = node(frame, AccessibleRole::ProgressBar, str(spec, "label"));
        const auto& status = node(frame, AccessibleRole::Status, str(expected, "live"));
        const auto& button = node(frame, AccessibleRole::Button, str(spec, action));
        actionable(button);
        expect("job status live", true, status.live);
        expect("job progress range", true, progress.range.has_value());
        expect("job progress maximum", spec.at("maximum"), progress.range->maximum);
        expect("job progress value", expected.at("percent"), progress.range->value);
        if (!progress_id.empty()) {
            expect("job retained progress", progress_id, progress.id);
            expect("job retained live status", live_id, status.id);
            if (entry.running) expect("job command focus on progress", button.id, frame.focused);
        }
        progress_id = progress.id;
        live_id = status.id;
        expect("job visible action", spec.at(action), action_text());
        expect("job phase", expected.at("phase"), single_line(h.body(), ".rv-job-phase"));
        expect("job percent", expected.at("percent").dump() + "%", single_line(h.body(), ".rv-job-percent"));
        const auto width = visible(h.body(), ".rv-job-progress").GetOffsetWidth() * entry.fraction;
        const auto fill = visible(h.body(), ".rv-job-fill").GetOffsetWidth();
        if (std::abs(fill - width) > 1) expect("job fill width (+/-1 px)", width, fill);
        return button.id;
    };
    const auto cancel = present(initial, "cancelLabel");
    const auto viewport = h.context().GetDimensions();
    h.set_size(292, 48);
    h.frame();
    auto& pane = visible(h.body(), ".rv-jobs");
    expect("jobs constrained height scroll", true, pane.GetScrollHeight() > pane.GetClientHeight());
    expect("job action beside scrollbar", spec.at("cancelLabel"), action_text());
    expect("job focus Cancel", true, view.accessibility_request({AccessibleAction::Focus, cancel, {}}));
    h.set_size(viewport.x, viewport.y);
    const auto& running = spec.at("running");
    entry.fraction = running.at("fraction").get<double>();
    entry.phase = str(running, "phase");
    expect("job retained Cancel", cancel, present(running, "cancelLabel"));
    expect("job invoke Cancel", true, view.accessibility_request({AccessibleAction::Invoke, cancel, {}}));
    expect("job cancellation payload", Json::array({spec.at("cancel")}), events);
    entry.running = false;
    entry.cancelled = true;
    const auto dismiss = present(spec.at("cancelled"), "dismissLabel");
    expect("job stale Cancel", false, view.accessibility_request({AccessibleAction::Invoke, cancel, {}}));
    expect("job invoke Dismiss", true, view.accessibility_request({AccessibleAction::Invoke, dismiss, {}}));
    expect("job dismissal payload", Json::array({spec.at("cancel"), spec.at("dismiss")}), events);
    view.update({snapshot.view_id, snapshot.revision + 1, {}});
    const auto empty = describe(h, view);
    expect("job empty result", spec.at("empty"), visible(h.body(), ".rv-jobs-empty").GetInnerRML());
    expect("dismissed progress removed", true, std::none_of(empty.controls.begin(), empty.controls.end(),
        [&](const auto& control) { return control.id == progress_id; }));
}

inline void dialog(CanvasHarness& h, const Json& spec) {
    Json responses = Json::array();
    DialogOverlay view(h.body(), [&](const DialogResponse& response) {
        responses.push_back({{"dialogId", response.dialog_id}, {"actionId", response.action_id},
            {"cancelled", response.cancelled}, {"inputText", response.input_text}});
        if (!response.selected_path.empty()) responses.back()["selectedPath"] = response.selected_path;
    });
    DialogState state;
    state.open = true;
    state.kind = DialogKind::Prompt;
    state.id = str(spec, "id");
    state.title = str(spec, "title");
    for (const auto& action : spec.at("actions")) state.actions.push_back({str(action, "id"), str(action, "label"),
        action.at("primary").get<bool>(), action.at("destructive").get<bool>()});
    std::string live_id, previous_action;
    for (const auto& step : spec.at("steps")) {
        state.revision = step.at("revision").get<std::uint64_t>();
        state.message = str(step, "message");
        state.prompt_value = str(step, "initial");
        view.update(state);
        const auto frame = describe(h, view);
        expect("dialog modal", true, frame.modal);
        expect("dialog description", state.message, node(frame, AccessibleRole::Dialog, state.title).help);
        expect("dialog title", state.title, visible(h.body(), ".rv-dialog-title").GetInnerRML());
        expect("dialog message", state.message, single_line(h.body(), ".rv-dialog-message"));
        const auto& live = node(frame, AccessibleRole::Status, state.message);
        expect("dialog live message", true, live.live);
        if (!live_id.empty()) {
            expect("dialog retained message", live_id, live.id);
            expect("dialog stale action", false, view.accessibility_request({AccessibleAction::Invoke, previous_action, {}}));
        }
        live_id = live.id;
        const auto& input = node(frame, AccessibleRole::Edit, str(spec, "input"));
        expect("dialog input focus", input.id, frame.focused);
        expect("dialog input editable", true, input.enabled && input.focusable && !input.read_only);
        expect("dialog initial value", state.prompt_value, input.value);
        expect("dialog SetValue", true, view.accessibility_request({AccessibleAction::SetValue, input.id, str(step, "edit")}));
        const auto changed = describe(h, view);
        expect("dialog edited value", step.at("edit"), node(changed, AccessibleRole::Edit, input.name).value);
        const auto& button = node(changed, AccessibleRole::Button, str(step, "button"));
        actionable(button);
        expect("dialog button focus", true, view.accessibility_request({AccessibleAction::Focus, button.id, {}}));
        expect("dialog focused action", button.id, describe(h, view).focused);
        expect("dialog invoke", true, view.accessibility_request({AccessibleAction::Invoke, button.id, {}}));
        expect("dialog repeated action", false, view.accessibility_request({AccessibleAction::Invoke, button.id, {}}));
        expect("dialog " + button.name + " payload", Json::array({step.at("response")}), responses);
        responses.clear();
        const auto sent = describe(h, view);
        for (const auto& action : state.actions) {
            const auto selector = "[data-dialog-action=" + action.id + "] .action-label";
            expect("dialog action label", action.label, single_line(h.body(), selector.c_str()));
            const auto& control = node(sent, AccessibleRole::Button, action.label);
            expect("dialog " + action.label + " unavailable after response", true, !control.enabled && !control.invokable);
        }
        previous_action = button.id;
    }
    state.open = false;
    view.update(state);
    expect("dialog modal after close", false, describe(h, view).modal);
    expect("dialog visible after close", false, h.body().QuerySelector(".rv-dialog") != nullptr);
}

inline void check_semantics(const nlohmann::json& fixture) {
    CanvasHarness h{1, 640, 480};
    h.add_content_sheet(workbench_views_stylesheet);
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    tabs(h, fixture.at("tabs"));
    table(h, fixture.at("table"));
    jobs(h, fixture.at("job"));
    dialog(h, fixture.at("dialog"));
}

}
