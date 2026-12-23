#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/node_graph.hpp>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Input.h>
#include <nlohmann/json.hpp>

#include "../core/workbench/src/collection_view.hpp"
#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>

namespace {
using namespace rmlui_visual;
using Json = nlohmann::json;

GraphScene graph_scene(const Json& input) {
    GraphScene scene;
    scene.width = input.at("width");
    scene.height = input.at("height");
    const auto box = [](auto& target, const Json& source) {
        target.id = source.at("id").get<std::string>();
        target.title = source.at("label").get<std::string>();
        target.parent_group_id = source.value("groupId", "");
        target.x = source.at("x");
        target.y = source.at("y");
        target.width = source.at("width");
        target.height = source.at("height");
    };
    for (const auto& item : input.at("nodes")) box(scene.nodes.emplace_back(), item);
    for (const auto& item : input.at("groups")) {
        auto& g = scene.groups.emplace_back();
        box(g, item);
        g.kind = item.at("shape") == "frame" ? GraphGroupKind::Frame : GraphGroupKind::Backdrop;
        g.header_height = item.at("headerHeight");
        g.auto_fit = g.collapsible = false;
    }
    for (const auto& item : input.at("edges")) {
        auto& e = scene.edges.emplace_back();
        e.id = item.at("id").get<std::string>();
        e.src_node = item.at("source").get<std::string>();
        e.dst_node = item.at("target").get<std::string>();
        e.style = item.at("route") == "timeline" ? GraphEdgeStyle::TimelineStep : GraphEdgeStyle::OrthogonalStep;
        for (const auto& p : item.at("points")) e.waypoints.push_back({p.at("x"), p.at("y")});
    }
    for (const auto& item : input.at("guides")) {
        const auto kind = item.at("kind") == "bar" ? GraphGuideKind::ActivationBar : GraphGuideKind::FinalNode;
        scene.guides.push_back({kind, "", item.at("x"), item.at("y"), item.at("x2"), item.at("y2"),
            item.at("width"), item.at("height"), GraphColorRole::Neutral, item.at("nodeId").get<std::string>()});
    }
    return scene;
}

Json graph_frame(const NodeGraphView& view) {
    const auto& scene = view.scene();
    Json frame;
    for (const auto& n : scene.nodes) frame["nodes"][n.id] = {n.x, n.y, n.width, n.height};
    for (const auto& g : scene.groups) frame["groups"][g.id] = {g.x, g.y, g.width, g.height};
    for (const auto& g : scene.guides) frame["guides"].push_back({g.x, g.y, g.x2, g.y2, g.width, g.height});
    for (const auto& e : scene.edges) {
        Json points = Json::array();
        for (const auto& p : e.waypoints) points.push_back({p.x, p.y});
        frame["edges"][e.id] = {{"visible", view.edge_visible(e.id)}, {"points", std::move(points)}};
    }
    return frame;
}

Json graph(CanvasHarness& h, const Json& fixture) {
    NodeGraphOptions options;
    options.snap_to_grid = options.show_minimap = false;
    NodeGraphView view(h.body(), "graph", options);
    h.body().SetProperty("display", "block");
    for (auto* element : {&h.body(), view.canvas().element()}) {
        element->SetProperty("width", "100%");
        element->SetProperty("height", "100%");
    }
    view.set_scene(graph_scene(fixture.at("scene")));
    h.frame();
    view.restore_view({{0, 0}, 1, 1});
    h.frame();
    const auto top = view.canvas().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    auto& context = h.context();
    const auto move = [&](const Json& start, int dx = 0, int dy = 0) {
        context.ProcessMouseMove(static_cast<int>(std::lround(top.x)) + start[0].get<int>() + dx,
            static_cast<int>(std::lround(top.y)) + start[1].get<int>() + dy, 0);
    };
    Json trace;
    for (const auto& gesture : fixture.at("gestures")) {
        const auto name = gesture.at("name").get<std::string>();
        auto& frames = trace[name]["frames"];
        const auto capture = [&] {
            view.update();
            h.frame();
            const auto& fixed = view.scene().edges.front();
            if ((!fixed.waypoints.empty()) != gesture.at("fixedAuthored").at(frames.size()))
                throw std::runtime_error(name + ": unexpected stationary route at frame " + std::to_string(frames.size()));
            frames.push_back(graph_frame(view));
        };
        const auto& start = gesture.at("grab");
        move(start);
        context.ProcessMouseButtonDown(0, 0);
        for (const auto& delta : gesture.at("moves")) {
            move(start, delta[0], delta[1]);
            capture();
        }
        if (gesture.at("cancel").get<bool>()) {
            context.ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
            context.ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
        }
        context.ProcessMouseButtonUp(0, 0);
        capture();
        const auto* a = find_graph_node(view.scene(), "a");
        check(a && Json{a->x, a->y} == gesture.at("settledA"), "Unexpected nested card location on release");
        view.take_events();
        if (gesture.contains("pick")) {
            move(gesture.at("pick"));
            context.ProcessMouseButtonDown(0, 0);
            context.ProcessMouseButtonUp(0, 0);
            view.update();
            for (const auto& event : view.take_events()) {
                if (event.type == NodeGraphEventType::SelectionChanged && event.guide_index)
                    trace[name]["pick"] = {event.selection.at(0), *event.guide_index};
            }
            check(trace[name]["pick"] == Json{"a", 0}, "Translated interval did not select its owner");
        }
    }
    return trace;
}

Json collection(Workbench& wb, const Json& fixture) {
    const auto& source = fixture.at("snapshot");
    CollectionSnapshot rows;
    rows.id = source.at("id").get<std::string>();
    rows.label = source.at("label").get<std::string>();
    rows.scope = source.at("scope").get<std::string>();
    rows.state = CollectionState::Ready;
    rows.row_activation = source.at("rowActivation");
    rows.primary_id = source.at("primaryId").get<std::string>();
    rows.selected_ids = source.at("selectedIds").get<std::vector<std::string>>();
    for (const auto& row : source.at("rows")) {
        auto& item = rows.rows.emplace_back();
        item.id = row.at("id").get<std::string>();
        item.title = row.at("title").get<std::string>();
        item.disabled_reason = row.value("disabledReason", "");
    }
    const Rect box{100, 100, 320, 180};
    wb.place_collection(rows, box, rows.id);
    Json trace = Json::array();
    for (const auto& step : fixture.at("steps")) {
        if (step.contains("publish")) {
            rows.row_activation = step.value("rowActivation", rows.row_activation);
            rows.primary_id = step.at("publish").get<std::string>();
            rows.selected_ids = {rows.primary_id};
            wb.place_collection(rows, box, rows.id);
        } else if (step.contains("click")) {
            const auto row = wb.bounds(collection_control_id(rows.id, step.at("row").get<std::string>(), rows.id));
            check(row.width > 0 && row.height > 0, "Missing collection hit target");
            const auto x = row.x + row.width / 2, y = row.y + row.height / 2;
            wb.input({x, y, 0, true});
            wb.input({x, y, 0, false, true});
        } else {
            Input key{-1, -1};
            const auto& value = step.at("key");
            if (value == "Home") key.collection_navigation = CollectionNavigation::First;
            else if (value == "Enter") key.enter = true;
            else if (value == " ") key.space = true;
            else throw std::runtime_error("Unknown collection key");
            wb.input(key);
        }
        Json events = Json::array();
        while (const auto event = wb.take_collection_interaction(rows.id)) {
            check(event->action == CollectionAction::Select || event->action == CollectionAction::Activate,
                "Unexpected collection action");
            events.push_back((event->action == CollectionAction::Activate ? "activate:" : "select:") + event->row);
        }
        if (events != step.at("events")) throw std::runtime_error(step.dump() + ": got " + events.dump());
        trace.push_back({{"events", std::move(events)}, {"selected", wb.collection_selection(rows.id)}});
    }
    return trace;
}

// What marks the start of each row, and whether a screen reader gets the words for it. The web checks the same rows.
void marks(Workbench& wb, const Json& fixture) {
    CollectionSnapshot rows;
    rows.id = rows.label = "marks";
    rows.state = CollectionState::Ready;
    for (const auto& row : fixture.at("rows")) {
        auto& item = rows.rows.emplace_back();
        item.id = row.at("id").get<std::string>();
        item.title = row.at("title").get<std::string>();
        item.detail = row.value("detail", "");
        item.icon = row.value("icon", "");
        item.icon_label = row.value("iconLabel", "");
        item.separated = row.value("separated", false);
        if (row.value("layout", "") == "Wrapped") item.layout = CollectionRowLayout::Wrapped;
        if (row.contains("color"))
            item.color = static_cast<std::uint32_t>(
                std::stoul(row.at("color").get<std::string>().substr(1), nullptr, 16));
    }
    const auto hex = [](Rml::Colourb color) {
        char text[8];
        std::snprintf(text, sizeof(text), "#%02x%02x%02x", color.red, color.green, color.blue);
        return std::string(text);
    };
    for (const bool tree : {false, true}) {
        rows.tree = tree;
        wb.place_collection(rows, {100, 100, 320, 180}, rows.id);
        AccessibilityFrame frame;
        wb.describe_accessibility(frame);
        Rml::ElementList drawn;
        Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace")
            ->GetElementById(std::string(CollectionView::root_id) + "-" + rows.id)
            ->GetElementsByClassName(drawn, "collection-row");
        check(drawn.size() == rows.rows.size(), "Not every marked row is mounted");
        Json actual = Json::array();
        for (std::size_t i = 0; i < drawn.size(); ++i) {
            const auto& row = rows.rows[i];
            Json found{{"row", row.id}};
            if (auto* icon = drawn[i]->QuerySelector(".collection-icon .icon")) {
                found["icon"] = icon->GetAttribute<Rml::String>("name", "");
                if (row.color) found["color"] = hex(icon->GetComputedValues().color());
            }
            if (auto* swatch = drawn[i]->QuerySelector(".collection-icon .collection-swatch"))
                found["swatch"] = hex(swatch->GetComputedValues().background_color());
            const auto spoken = std::any_of(frame.controls.begin(), frame.controls.end(), [&](const auto& control) {
                return (control.role == AccessibleRole::ListItem || control.role == AccessibleRole::TreeItem) &&
                    control.name.rfind(row.title, 0) == 0 &&
                    (control.name + control.help).find(row.icon_label) != std::string::npos;
            });
            if (!row.icon_label.empty() && spoken) found["spoken"] = row.icon_label;
            const auto above = i ? drawn[i - 1]->GetAbsoluteTop() + drawn[i - 1]->GetOffsetHeight() : 0;
            const auto gap = i ? std::lround(drawn[i]->GetAbsoluteTop() - above) : 0;
            if (gap) found["gap"] = gap;
            actual.push_back(std::move(found));
        }
        if (actual != fixture.at("expected")) throw std::runtime_error("marks: got " + actual.dump());
    }
    wb.hide_collection(rows.id);
}

Json dialog(CanvasHarness& h, const Json& fixture) {
    const auto& source = fixture.at("state");
    DialogState state;
    state.id = source.at("id").get<std::string>();
    state.title = source.at("title").get<std::string>();
    state.message = source.at("message").get<std::string>();
    state.kind = DialogKind::Prompt;
    state.revision = source.at("revision");
    state.open = source.at("open");
    state.prompt_value = source.at("promptValue").get<std::string>();
    for (const auto& a : source.at("actions"))
        state.actions.push_back({a.at("id").get<std::string>(), a.at("label").get<std::string>(),
            a.at("primary"), a.at("destructive")});
    double now = 0;
    Json trace = Json::array(), responses = Json::array();
    DialogOverlay overlay(h.body(), [&](const DialogResponse& r) {
        responses.push_back({r.dialog_id, r.action_id, r.input_text, r.cancelled});
    }, [&] { return now; });
    overlay.update(state);
    const auto input = [&] {
        return static_cast<Rml::ElementFormControlInput*>(h.body().QuerySelector(".rv-dialog-input"));
    };
    const auto button = [&] { return h.body().QuerySelector("[data-dialog-action=apply]"); };
    for (const auto& step : fixture.at("steps")) {
        check(input() && button(), "Prompt controls are not mounted");
        if (step.contains("edit")) input()->SetValue(step.at("edit").get<std::string>());
        else if (step.contains("wait")) now += step.at("wait").get<double>();
        else if (step.at("input") == "Enter") {
            h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
            h.context().ProcessKeyUp(Rml::Input::KI_RETURN, 0);
        } else if (step.at("input") == "click") button()->DispatchEvent("click", {});
        else throw std::runtime_error("Unknown prompt action");
        h.context().Update();
        const bool locked = button()->HasAttribute("disabled");
        if (locked != step.at("locked") || responses.size() != step.at("responses"))
            throw std::runtime_error(step.dump() + ": responses " + responses.dump());
        trace.push_back({{"locked", locked}, {"readOnly", input()->HasAttribute("disabled") || input()->HasAttribute("readonly")},
            {"alert", h.body().QuerySelector(".rv-dialog-error") != nullptr},
            {"focused", h.context().GetFocusElement() == input()}, {"text", input()->GetValue()},
            {"responses", responses.size()}});
    }
    return {{"steps", std::move(trace)}, {"responses", std::move(responses)}};
}
} // namespace

int main() {
    try {
        std::ifstream input(RMLUI_VISUAL_INTERACTION_CASES);
        const auto cases = Json::parse(input);
        const auto& scene = cases.at("graph").at("scene");
        CanvasHarness harness(1, scene.at("width"), scene.at("height"));
        Json trace;
        trace["graph"] = graph(harness, cases.at("graph"));
        trace["collection"] = collection(harness.workbench(), cases.at("collection"));
        marks(harness.workbench(), cases.at("marks"));
        trace["dialog"] = dialog(harness, cases.at("dialog"));
        std::cout << trace << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "interaction_view_test: " << error.what() << '\n';
        return 1;
    }
}
