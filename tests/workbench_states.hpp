#pragma once

#include "canvas_harness.hpp"
#include "../apps/studio/src/studio_stylesheet.hpp"

#include <rmlui_visual/jobs_view_pane.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual::parity::states {

using Json = nlohmann::json;

struct Probe {
    CanvasHarness& h;
    const Json& fixture;
    std::string theme;

    void expect(const std::string& label, const Json& expected, const Json& actual) const {
        if (expected != actual)
            throw std::runtime_error("native " + theme + " " + label + ": expected " + expected.dump() +
                ", actual " + actual.dump());
    }

    Rml::Element& visible(Rml::Element& root, const char* selector) const {
        auto* node = root.QuerySelector(selector);
        expect(selector, "visible", node && node->IsVisible(true) ? "visible" : node ? "hidden" : "missing");
        const auto size = node->GetBox().GetSize(Rml::BoxArea::Border);
        expect(std::string(selector) + " positive bounds", true, size.x > 0 && size.y > 0);
        return *node;
    }

    static Rml::Vector2f center(Rml::Element& node) {
        return node.GetAbsoluteOffset(Rml::BoxArea::Border) + node.GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
    }

    Color pixel(float x, float y) const {
        const auto i = int(std::lround(x)), j = int(std::lround(y));
        const auto& frame = h.workbench_frame();
        if (i < 0 || j < 0 || i >= frame.width || j >= frame.height)
            throw std::runtime_error("native " + theme + " contrast: expected onscreen pixel, actual " +
                std::to_string(i) + "," + std::to_string(j));
        return h.pixel(i, j);
    }

    void contrast(const std::string& label, const char* kind, Color ink, Color paper, double opacity = 1) const {
        const auto luminance = [&](double alpha) {
            const auto linear = [&](int i) {
                const auto s = (paper[i] + alpha * (ink[i] - paper[i])) / 255.;
                return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * linear(0) + 0.7152 * linear(1) + 0.0722 * linear(2);
        };
        const auto a = luminance(opacity * ink[3] / 255.) + 0.05, b = luminance(0) + 0.05;
        const auto ratio = std::max(a, b) / std::min(a, b);
        const auto minimum = fixture.at("minimumContrast").at(kind).get<double>();
        if (!(ratio >= minimum))
            throw std::runtime_error("native " + theme + " " + label + " " + kind + " contrast: expected >= " +
                std::to_string(minimum) + ":1, actual " + std::to_string(ratio) + ":1 (" + Json(ink).dump() +
                " over " + Json(paper).dump() + ")");
    }

    // WCAG uses the ink before glyph antialiasing. The framebuffer supplies the actual composited backdrop.
    void text(const std::string& label, Rml::Element& node, const Json& expected, Color paper) const {
        const bool placeholder = node.IsPseudoClassSet("placeholder-shown");
        expect(label, expected, placeholder ? node.GetAttribute<Rml::String>("placeholder", "") : node.GetInnerRML());
        const auto& style = node.GetComputedValues();
        const auto ink = style.color();
        contrast(label, "text", {ink.red, ink.green, ink.blue, ink.alpha}, paper, style.opacity());
    }

    void collection(Rml::Element& chrome) const {
        auto& wb = h.workbench();
        const auto& source = fixture.at("collection");
        const auto& action = source.at("action");
        CollectionSnapshot snapshot;
        snapshot.id = "sources";
        snapshot.label = "Sources";
        const auto present = [&](CollectionState state, const char* step) {
            snapshot.state = state;
            snapshot.message = source.at(step).get<std::string>();
            h.frame([&] { wb.place_collection(snapshot, {0, 0, 480, 160}, "", ViewArea::Editor); });
            auto& region = visible(chrome, ".workbench-collection");
            const std::string label = std::string("collection ") + step;
            expect(label + " busy", state == CollectionState::Loading ? "true" : "false",
                region.GetAttribute<Rml::String>("aria-busy", ""));
            auto& status = visible(region, ".collection-status");
            expect(label + " role", state == CollectionState::Error ? "alert" : "status",
                status.GetAttribute<Rml::String>("role", ""));
            text(label, status, source.at(step), pixel(3, center(status).y));
            const auto& style = status.GetComputedValues();
            expect(label + " marker", state != CollectionState::Empty,
                style.border_left_width() > 0 && style.border_left_color().alpha > 0);
            if (!snapshot.empty_action) {
                expect(label + " action visible", false, region.QuerySelector("button") != nullptr);
                return;
            }
            auto& button = visible(region, "button");
            const bool enabled = snapshot.empty_action->enabled;
            expect(label + " action", action.at("label"), button.GetInnerRML());
            expect(label + " enabled", enabled, !button.HasAttribute("disabled"));
            expect(label + " action below message", true,
                button.GetAbsoluteTop() >= status.GetAbsoluteTop() + status.GetOffsetHeight());
            const auto ink = Rml::ElementUtilities::GetStringWidth(&button, snapshot.empty_action->label);
            const auto content = button.GetBox().GetSize();
            expect(label + " action fits its label", true, ink > 0 && std::abs(content.x - ink) <= 1);
            expect(label + " single-line action", true,
                std::abs(content.y - button.GetComputedValues().line_height().value) <= 1);
            expect(label + " no collection scroll", true, region.GetScrollHeight() <= region.GetClientHeight());
            const auto point = center(button);
            if (!enabled) text("disabled action", button, action.at("label"),
                pixel(button.GetAbsoluteOffset(Rml::BoxArea::Border).x + 4, point.y));
            const auto click = [&](float x) {
                Input pointer;
                pointer.x = x;
                pointer.y = point.y;
                pointer.down = true;
                wb.input(pointer);
                pointer.down = false;
                pointer.up = true;
                wb.input(pointer);
                return wb.take_collection_interaction("");
            };
            expect(label + " blank space beside action", false, click(center(region).x).has_value());
            const auto event = click(point.x);
            expect(label + " activation", enabled ? action.at("id") : Json(nullptr), event ? Json(event->row) : Json(nullptr));
        };
        CollectionEmptyAction refresh{action.at("id").get<std::string>(), action.at("label").get<std::string>(), false};
        snapshot.empty_action = refresh;
        present(CollectionState::Empty, "empty");
        snapshot.empty_action.reset();
        present(CollectionState::Loading, "loading");
        refresh.enabled = true;
        snapshot.empty_action = refresh;
        present(CollectionState::Error, "error");

        snapshot.empty_action->label = "Run another analysis...";
        h.frame([&] { wb.place_collection(snapshot, {0, 0, 112, 160}, "", ViewArea::Editor); });
        auto& narrow = visible(chrome, ".collection-empty-action");
        expect("constrained action wraps inside its hit box", true,
            narrow.GetBox().GetSize().y > narrow.GetComputedValues().line_height().value &&
            narrow.GetScrollWidth() <= narrow.GetClientWidth());
        wb.hide_collection();
    }

    void table() const {
        const auto& data = fixture.at("table");
        std::string selected;
        TableView view(h.body(), [&](std::string_view, std::string_view row, auto&&...) { selected = row; });
        TableSnapshot snapshot;
        snapshot.view_id = "table";
        snapshot.columns = {{"name", data.at("column").get<std::string>()}};
        snapshot.rows = {{"source", {{data.at("row").get<std::string>(), {}}}}};
        snapshot.total_rows = snapshot.total_unfiltered = 1;
        view.update(snapshot);
        h.context().Update();
        view.layout();
        h.frame();
        auto& filter = visible(h.body(), ".rv-table-filter");
        const auto x = filter.GetAbsoluteOffset(Rml::BoxArea::Border).x, y = center(filter).y;
        const auto border = pixel(x, y);
        contrast("table filter", "boundary", border, pixel(x - 2, y));
        text("table placeholder", filter, data.at("placeholder"), pixel(x + 4, y));
        auto& row = visible(h.body(), ".rv-table-row");
        expect("table default selection", "false", row.GetAttribute<Rml::String>("aria-selected", ""));
        const auto row_paper = [&](Rml::Element& line) {
            return pixel(line.GetAbsoluteOffset(Rml::BoxArea::Border).x + 4, center(line).y);
        };
        text("table default row", visible(row, ".rv-table-cell"), data.at("row"), row_paper(row));
        filter.Focus(true);
        h.frame();
        expect("table filter keyboard focus", true, h.context().GetFocusElement() == &filter);
        const auto ring = pixel(x, y);
        expect("table filter changed on focus", true, ring != border);
        contrast("table filter outside", "focus", ring, pixel(x - 2, y));
        contrast("table filter inside", "focus", ring, pixel(x + 4, y));
        const auto point = center(row);
        h.context().ProcessMouseMove(int(point.x), int(point.y), 0);
        h.context().ProcessMouseButtonDown(0, 0);
        h.context().ProcessMouseButtonUp(0, 0);
        h.context().ProcessMouseLeave();
        expect("table row click", "source", selected);
        snapshot.primary_id = selected;
        snapshot.rows.front().selected = true;
        ++snapshot.revision;
        view.update(snapshot);
        h.frame();
        auto& active = visible(h.body(), ".rv-table-row");
        expect("table row selection", "true", active.GetAttribute<Rml::String>("aria-selected", ""));
        expect("table grid focus", true, h.context().GetFocusElement() == &visible(h.body(), ".rv-table-viewport"));
        const auto fill = row_paper(active);
        text("table selected row", visible(active, ".rv-table-cell"), data.at("row"), fill);
        const auto bottom = active.GetAbsoluteOffset(Rml::BoxArea::Border).y + active.GetBox().GetSize(Rml::BoxArea::Border).y;
        contrast("table selected row", "focus", pixel(center(active).x, bottom - 1), fill);
    }

    void job() const {
        const auto& data = fixture.at("job");
        const auto fraction = data.at("fraction").get<double>();
        Json commands = Json::array();
        JobsViewPane view(h.body(), [&](auto, auto, std::string_view command) { commands.emplace_back(command); });
        h.frame();
        auto& pane = visible(h.body(), ".rv-jobs");
        expect("unpublished jobs are busy", "true", pane.GetAttribute<Rml::String>("aria-busy", ""));
        expect("loading jobs", "Loading jobs...", visible(pane, ".rv-jobs-empty").GetInnerRML());
        view.update({"jobs", 1, {{"import", data.at("label").get<std::string>(), data.at("phase").get<std::string>(),
            "", fraction, true}}});
        h.frame();
        auto& job = visible(h.body(), ".rv-job");
        auto& label = visible(job, ".rv-job-heading strong");
        const auto paper = pixel(job.GetAbsoluteOffset(Rml::BoxArea::Border).x + 4, center(label).y);
        text("job heading", label, data.at("label"), paper);
        text("job phase", visible(job, ".rv-job-phase"), data.at("phase"), paper);
        auto& bar = visible(job, ".rv-job-progress");
        const auto start = bar.GetAbsoluteOffset(Rml::BoxArea::Border).x, width = bar.GetBox().GetSize().x;
        const auto bar_y = center(bar).y;
        const auto filled = visible(bar, ".rv-job-fill").GetBox().GetSize().x;
        if (std::abs(filled - fraction * width) > 1) expect("job progress width", fraction * width, filled);
        contrast("job progress", "boundary", pixel(start + width * float(fraction / 2), bar_y),
            pixel(start + width * float((1 + fraction) / 2), bar_y));
        auto& button = visible(job, "button");
        const auto point = center(button);
        const auto x = button.GetAbsoluteOffset(Rml::BoxArea::Border).x + button.GetBox().GetSize(Rml::BoxArea::Border).x - 1;
        const auto appearance = [&](const std::string& state) {
            const auto fill = pixel(x - 4, point.y), edge = pixel(x, point.y);
            text("job action " + state, visible(button, ".action-label"), data.at("action"), fill);
            contrast("job action " + state, "boundary", edge, pixel(x + 2, point.y));
            return std::pair{fill, edge};
        };
        const auto normal = appearance("default");
        h.context().ProcessMouseMove(int(point.x), int(point.y), 0);
        h.frame();
        expect("job action hover", true, button.IsPseudoClassSet("hover"));
        const auto hover = appearance("hover");
        expect("job action hover feedback", true, hover != normal);
        h.context().ProcessMouseButtonDown(0, 0);
        h.frame();
        expect("job action pressed", true, button.IsPseudoClassSet("active"));
        expect("job action pressed feedback", true, appearance("pressed").first != hover.first);
        expect("job action before release", Json::array(), commands);
        h.context().ProcessMouseButtonUp(0, 0);
        h.frame();
        expect("job action released", false, button.IsPseudoClassSet("active"));
        expect("job action on release", Json::array({data.at("command")}), commands);
        h.context().ProcessMouseLeave();
        view.update({"jobs", 2, {{"import", "Import", "Waiting for slot", "", 0, false}}});
        h.frame();
        expect("queued phase", "Waiting for slot - Queued", visible(pane, ".rv-job-phase").GetInnerRML());
        expect("queued job has no stale Cancel", false, pane.QuerySelector("button") != nullptr);
        expect("queued progress not fabricated", false, bar.IsVisible(true));
        AccessibilityFrame queued;
        view.describe_accessibility(queued, 1);
        expect("queued job not announced as progress", false, std::any_of(queued.controls.begin(), queued.controls.end(),
            [](const auto& control) { return control.role == AccessibleRole::ProgressBar; }));

        const auto failure = "Could not read " + std::string(144, 'x');
        view.update({"jobs", 3, {{"import", "Import", "Reading", failure, fraction, false, false, false, true}}});
        h.frame();
        auto& error = visible(pane, ".rv-job-error");
        expect("job failure", failure, error.GetInnerRML());
        expect("job failure announced", "alert", error.GetAttribute<Rml::String>("role", ""));
        expect("job failure wraps", true, error.GetScrollWidth() <= error.GetClientWidth() + 1);
        auto& dismiss = visible(pane, "button");
        expect("job failure action", "Dismiss Import", dismiss.GetAttribute<Rml::String>("aria-label", ""));
        expect("job failure action focus", true, dismiss.Focus(true));
        h.context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
        h.context().ProcessKeyUp(Rml::Input::KI_RETURN, 0);
        expect("job keyboard dismissal", Json::array({data.at("command"), "dismiss"}), commands);
        view.update({"jobs", 4, {}});
        h.frame();
        expect("resolved jobs", "No jobs.", visible(pane, ".rv-jobs-empty").GetInnerRML());
        expect("resolved jobs clear busy", "false", pane.GetAttribute<Rml::String>("aria-busy", ""));
        expect("resolved jobs clear the error", false, pane.QuerySelector(".rv-job-error") != nullptr);
    }
};

inline void check_states(const nlohmann::json& fixture) {
    const auto& size = fixture.at("viewport");
    CanvasHarness h{1, size.at("width").get<int>(), size.at("height").get<int>()};
    h.add_content_sheet(studio_stylesheet);
    h.add_content_sheet(workbench_views_stylesheet);
    h.workbench().place_rail({});
    h.workbench().set_toolbar_visible(false);
    auto* context = Rml::GetContext("rmlui-visual-workbench");
    if (!context || !context->GetDocument(0)) throw std::runtime_error("native states: expected workbench, actual none");
    auto& chrome = *context->GetDocument(0);
    const std::pair<const char*, BuiltinTheme> themes[] = {
        {"Dark2026", BuiltinTheme::Dark2026}, {"Light2026", BuiltinTheme::Light2026},
        {"HighContrastDark", BuiltinTheme::HighContrastDark}, {"HighContrastLight", BuiltinTheme::HighContrastLight}};
    for (const auto& [name, theme] : themes) {
        h.set_theme(theme);
        h.body().SetClassNames(chrome.GetClassNames());
        Probe probe{h, fixture, name};
        probe.expect("theme class", true, chrome.IsClassSet(fixture.at("themes").at(name).get<std::string>()));
        probe.collection(chrome);
        probe.table();
        probe.job();
    }
}

} // namespace rmlui_visual::parity::states
