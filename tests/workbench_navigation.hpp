#pragma once

#include "canvas_harness.hpp"

#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/table_view.hpp>
#include <rmlui_visual/widget_manager.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <nlohmann/json.hpp>

#include <cmath>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual::parity::navigation {

using Json = nlohmann::json;

inline const std::string& text(const Json& value) { return value.get_ref<const std::string&>(); }

inline void expect(const std::string& step, const Json& expected, const Json& actual) {
    if (expected != actual)
        throw std::runtime_error("native navigation " + step + ": expected " + expected.dump() + ", actual " + actual.dump());
}

inline std::string label(Rml::Element* control) {
    if (!control) return "<no focus>";
    const auto name = control->GetAttribute<Rml::String>("aria-label", "");
    return name.empty() ? control->GetInnerRML() : name;
}

inline void check_navigation(const nlohmann::json& fixture) {
    struct Rename final : Rml::EventListener {
        DialogState state;
        void ProcessEvent(Rml::Event&) override { state.open = true; }
    } rename;
    CanvasHarness h{1, fixture.at("width").get<int>(), fixture.at("height").get<int>()};
    auto& wb = h.workbench();
    const auto& frame = h.workbench_frame();
    auto* window = glfwGetCurrentContext();
    GlfwInputOptions options;
    options.modal_open = [&] { return rename.state.open; };
    GlfwInput router(window, wb, h.context(), std::move(options));
    const auto send = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, send);
    expect("GLFW keyboard router installed", true, send != nullptr);
    const auto press = [&](std::string_view key, int mods = 0) {
        static const std::map<std::string_view, int> keys{
            {"F6", GLFW_KEY_F6}, {"Enter", GLFW_KEY_ENTER}, {"Tab", GLFW_KEY_TAB}, {"Escape", GLFW_KEY_ESCAPE},
            {"ArrowLeft", GLFW_KEY_LEFT}, {"ArrowRight", GLFW_KEY_RIGHT}, {"ArrowDown", GLFW_KEY_DOWN},
            {"ArrowUp", GLFW_KEY_UP}, {"Backspace", GLFW_KEY_BACKSPACE}, {"F10", GLFW_KEY_F10}, {"Home", GLFW_KEY_HOME}};
        if (key.substr(0, 4) == "Alt+") { mods |= GLFW_MOD_ALT; key.remove_prefix(4); }
        if (key.substr(0, 6) == "Shift+") { mods |= GLFW_MOD_SHIFT; key.remove_prefix(6); }
        const auto code = keys.at(key);
        send(window, code, 0, GLFW_PRESS, mods);
        send(window, code, 0, GLFW_RELEASE, mods);
    };
    auto* chrome = Rml::GetContext("rmlui-visual-workbench");
    expect("workbench document", true, chrome && chrome->GetDocument(0));
    auto& doc = *chrome->GetDocument(0);
    h.add_content_sheet(workbench_views_stylesheet);
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    std::string markup;
    append_view_button(markup, "rename", "Rename");
    h.body().SetInnerRML(markup);
    auto* button = h.body().QuerySelector("[data-action=rename]");
    button->SetProperty("position", "absolute");
    button->SetProperty("left", "80dp");
    button->SetProperty("top", "80dp");
    button->AddEventListener("click", &rename);
    wb.set_activity({{"explorer", "Explorer", "$(view_sidebar)", true}});
    wb.place_rail(0, 0, static_cast<float>(frame.height));
    wb.place_toolbar(wb.rail_width(), 0, frame.width - wb.rail_width(), {}, "More Actions", true);
    h.frame();
    for (const auto& step : fixture.at("regions")) {
        press(text(step.at("key")));
        expect("C03 " + text(step.at("key")) + " focus", step.at("focus"), label(chrome->GetFocusElement()));
    }

    const auto& pick = fixture.at("picker");
    auto* invoker = chrome->GetFocusElement();
    std::vector<CommandContribution> items;
    for (const auto& item : pick.at("items"))
        items.push_back({text(item.at("id")), text(item.at("title")), {}, {}, item.at("enabled").get<bool>()});
    const auto picker_focus = [&](const std::string& step, const Json& selected) {
        expect("C03 picker " + step + " no action", false, wb.take_quick_pick_result().has_value());
        expect("C03 picker " + step + " open", true, wb.quick_pick_open());
        wb.place_quick_pick(items, {0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)});
        wb.render_quick_pick(frame.width, frame.height);
        auto* context = Rml::GetContext("rmlui-visual-quick-pick");
        auto* focus = context ? context->GetFocusElement() : nullptr;
        expect("C03 picker " + step + " focus", pick.at("placeholder"), label(focus));
        const auto id = focus->GetAttribute<Rml::String>("aria-activedescendant", "");
        if (selected.is_null()) {
            expect("C03 picker " + step + " no active descendant", "", id);
            return;
        }
        auto* row = focus->GetOwnerDocument()->GetElementById(id);
        expect("C03 picker " + step + " selection", selected,
            label(row && row->IsVisible(true) && row->IsClassSet("selected") ? row->QuerySelector(".quick-pick-label") : nullptr));
    };
    const auto open_picker = [&] {
        press("Enter");
        expect("C03 toolbar Enter", Json::array({toolbar_overflow_id}), wb.take_commands());
        wb.open_quick_pick({text(pick.at("placeholder")), "No results", QuickPickPresentation::Search});
        picker_focus("initial", pick.at("initial"));
        expect("C03 picker empty query", "", wb.quick_pick_query());
    };
    const auto restored = [&] {
        expect("C03 picker closed", false, wb.quick_pick_open());
        expect("C03 picker return", pick.at("restore"), label(chrome->GetFocusElement()));
        expect("C03 picker restored invoker", true, wb.keyboard_active() && chrome->GetFocusElement() == invoker);
        expect("C03 picker no toolbar dispatch", Json::array(), wb.take_commands());
    };
    open_picker();
    const auto& disabled = pick.at("disabled");
    const auto row_box = wb.quick_pick_bounds(text(disabled.at("id")));
    expect("C03 picker disabled row visible", true, row_box.width > 0 && row_box.height > 0);
    const auto cx = row_box.x + row_box.width / 2, cy = row_box.y + row_box.height / 2;
    wb.input_quick_pick({{cx, cy, 0, true}});
    wb.input_quick_pick({{cx, cy, 0, false, true}});
    picker_focus("disabled click", pick.at("initial"));
    const auto character = glfwSetCharCallback(window, nullptr);
    glfwSetCharCallback(window, character);
    expect("GLFW text router installed", true, character != nullptr);
    for (const unsigned char ch : text(disabled.at("query"))) character(window, ch);
    picker_focus("disabled filter", nullptr);
    expect("C03 picker query", disabled.at("query"), wb.quick_pick_query());
    AccessibilityFrame filtered;
    wb.describe_accessibility(filtered);
    Json matches = Json::array();
    for (const auto& row : filtered.controls) {
        if (row.role != AccessibleRole::ListItem) continue;
        matches.push_back(row.name);
        expect("C03 picker disabled match", true, !row.enabled && row.selected == false &&
            row.bounds.width > 0 && row.bounds.height > 0);
    }
    expect("C03 picker only disabled match", Json::array({disabled.at("title")}), matches);
    press("ArrowDown");
    picker_focus("disabled ArrowDown", nullptr);
    press("Enter");
    picker_focus("disabled Enter", nullptr);
    for (const auto& step : pick.at("beforeEscape")) {
        press(text(step.at("key")));
        picker_focus(text(step.at("key")), step.at("selection"));
    }
    press("Escape");
    const auto dismissal = wb.take_quick_pick_result();
    expect("C03 picker Escape without action", true, dismissal && dismissal->dismissed());
    restored();
    open_picker();
    press("ArrowDown");
    picker_focus("down", pick.at("down"));
    press("Enter");
    const auto result = wb.take_quick_pick_result();
    expect("C03 picker Enter", pick.at("accept"), result ? result->id : "<no action>");
    restored();

    const auto& modal = fixture.at("modal");
    std::vector<bool> cancelled;
    DialogOverlay dialog(h.body(), [&](const DialogResponse& answer) { cancelled.push_back(answer.cancelled); });
    wb.clear_focus();
    expect("C03 focus Rename", true, button->Focus(true));
    rename.state.id = "rename";
    rename.state.kind = DialogKind::Prompt;
    rename.state.title = "Rename";
    press("Enter");
    dialog.update(rename.state);
    h.frame();
    expect("C03 modal initial focus", modal.at("initial"), label(h.context().GetFocusElement()));
    for (const auto& step : modal.at("steps")) {
        press(text(step.at("key")));
        expect("C03 modal " + text(step.at("key")) + " focus", step.at("focus"), label(h.context().GetFocusElement()));
    }
    press("Escape");
    expect("C03 modal Escape", Json::array({modal.at("cancelled")}), cancelled);
    rename.state.open = false;
    dialog.update(rename.state);
    h.frame();
    expect("C03 modal return", modal.at("restore"), label(h.context().GetFocusElement()));
    expect("C03 modal restored invoker", true, h.context().GetFocusElement() == button);
    button->SetProperty("display", "none");
    wb.set_toolbar_visible(false);

    ViewLayout layout{{}};
    ActionRegistry actions;
    ContextKeyService keys;
    RmlPanes panes;
    std::map<std::string, TableView> tables;
    TableView* pending_focus = nullptr;
    WorkbenchController views{layout, actions, keys};
    for (const auto& tab : fixture.at("tabs")) {
        const auto& id = text(tab);
        auto* pane = panes.create(id, h.body());
        expect("C03 mount editor " + id, true, pane != nullptr);
        panes.set_visible(id, false);
        auto& table = tables.try_emplace(id, *pane, TableView::Interaction{}).first->second;
        table.update({id, {{"name", "Name"}}, {{id, {{id, {}}}}}, 1, 1});
        ViewPaneDescriptor view;
        view.id = view.title = id;
        view.default_area = ViewArea::Editor;
        view.on_layout = [&, id](const Rect& box) { panes.place(id, box); };
        view.on_visibility_changed = [&, id](bool visible) { panes.set_visible(id, visible); };
        // As in Studio, a table accepts the focus request before it has been laid out.
        view.on_focus = [&, target = &table] { pending_focus = target; return true; };
        views.register_view(std::move(view));
    }
    const auto draw = [&] {
        h.frame([&] {
            const auto parts = views.present(wb, frame, {}, {}, false);
            views.dispatch(wb);
            views.place_editors(wb, parts.editor);
            h.context().Update();
            for (auto& [id, table] : tables)
                if (panes.element(id)->IsVisible(true)) table.layout();
            if (auto* target = std::exchange(pending_focus, nullptr))
                expect("C03 table accepts content focus", true, target->focus());
        });
    };
    const auto inspect = [&](const std::string& step, const Json& groups, const Json& selected, const Json& active,
            std::string_view pinned = {}) {
        Json order = Json::array(), selection = Json::array(), visible = Json::array();
        Rml::Element* focused_tab = nullptr;
        Rml::ElementList headers;
        doc.GetElementsByClassName(headers, "editor-tabs");
        float right = 0;
        for (auto* header : headers) {
            if (!header->IsVisible(true)) continue;
            Rml::ElementList tabs;
            header->GetElementsByClassName(tabs, "editor-tab");
            auto& group = order.emplace_back(Json::array());
            for (auto* tab : tabs) {
                const auto box = wb.bounds(tab->GetId());
                expect(step + " visible left-to-right tab " + label(tab), true, box.width > 0 && box.x >= right - 1);
                right = box.x + box.width;
                const auto name = label(tab);
                group.push_back(name);
                auto* pane = panes.element(name);
                expect(step + " mounted editor " + name, true, pane != nullptr);
                if (pane->IsVisible(true)) visible.push_back(name);
                expect(step + " pinned " + name, name == pinned, tab->IsClassSet("pinned"));
                if (tab->IsClassSet("selected")) {
                    selection.push_back(name);
                    if (name == text(active)) focused_tab = tab;
                }
            }
        }
        expect(step + " groups", groups, order);
        expect(step + " selected", selected, selection);
        expect(step + " visible editors", selected, visible);
        expect(step + " active", active, views.editors().active());
        expect(step + " focus", active, label(wb.keyboard_active() ? chrome->GetFocusElement() : nullptr));
        expect(step + " active tab owns keyboard", true, focused_tab && chrome->GetFocusElement() == focused_tab);
    };
    const auto enter_strip = [&](const std::string& id) {
        auto* grid = panes.element(id)->QuerySelector(".rv-table-viewport");
        expect("C03 " + id + " table owns focus", true,
            grid && grid->IsVisible(true) && !wb.keyboard_active() && h.context().GetFocusElement() == grid);
        press("F6");
    };
    const auto& initial = text(fixture.at("initial"));
    views.request_focus(initial);
    draw();
    enter_strip(initial);
    const auto first = Json::array({fixture.at("tabs")});
    inspect("C03 F6 to tab strip", first, Json::array({initial}), initial);
    for (const auto& step : fixture.at("navigation")) {
        press(text(step.at("key")));
        draw();
        inspect("C03 " + text(step.at("key")), first, Json::array({step.at("active")}), step.at("active"));
    }

    const auto tab_box = [&](const Json& tab) {
        const auto group = views.editors().location(text(tab));
        expect("C09 open tab " + text(tab), true, group.has_value());
        return wb.bounds(view_mount_control_id("workbench.editors." + std::to_string(*group),
            view_header_id(ViewHeaderAction::View, text(tab))));
    };
    const auto body_box = [&](const Json& tab) {
        auto* pane = panes.element(text(tab));
        expect("C09 visible editor " + text(tab), true, pane && pane->IsVisible(true));
        const auto origin = pane->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = pane->GetBox().GetSize(Rml::BoxArea::Border);
        return Rect{origin.x, origin.y, size.x, size.y};
    };
    const auto marker = [&]() -> Rml::Element* {
        auto* cue = doc.QuerySelector(".workbench-view-drop");
        return cue && cue->IsVisible(true) ? cue : nullptr;
    };
    for (const auto& step : fixture.at("drags")) {
        const auto& cue = text(step.at("cue"));
        const auto& spec = fixture.at("cues").at(cue);
        const bool escape = step.at("escape").get<bool>();
        const auto what = "C09 drag " + text(step.at("tab")) + " " + cue + (escape ? " Escape" : " drop");
        const auto from = tab_box(step.at("tab"));
        const auto to = cue == "before" || cue == "after" ? tab_box(step.at("over")) : body_box(step.at("over"));
        const auto x = to.x + to.width * spec.at("x").get<float>();
        const auto y = to.y + to.height * spec.at("y").get<float>();
        wb.input({from.x + from.width / 2, from.y + from.height / 2, 0, true});
        wb.input({x, y});
        h.frame();
        auto* target = marker();
        expect(what + " visible target", true, target != nullptr);
        const auto pos = target->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = target->GetBox().GetSize(Rml::BoxArea::Border);
        expect(what + " target covers drop row", true, size.x > 0 && pos.y <= y && pos.y + size.y >= y);
        const auto edge = [&](const char* name, float origin, float extent, float actual) {
            const float expected = origin + extent * spec.at(name).get<float>();
            if (std::abs(expected - actual) > fixture.at("cueTolerancePx").get<float>())
                expect(what + " target " + name + " px", expected, actual);
        };
        edge("left", to.x, to.width, pos.x);
        edge("right", to.x, to.width, pos.x + size.x);
        edge("top", to.y, to.height, pos.y);
        edge("bottom", to.y, to.height, pos.y + size.y);
        if (escape) {
            press("Escape");
            expect(what + " target before release", false, marker() != nullptr);
            inspect(what + " before release", step.at("groups"), step.at("selected"), step.at("active"));
        }
        wb.input({x, y, 0, false, true});
        draw();
        expect(what + " target after release", false, marker() != nullptr);
        inspect(what, step.at("groups"), step.at("selected"), step.at("active"));
        if (step.value("cycleFocus", false)) {
            press("Enter");
            draw();
            enter_strip(text(step.at("active")));
            inspect("C03 F6 after split", step.at("groups"), step.at("selected"), step.at("active"));
        }
    }
    int locks = GLFW_MOD_CAPS_LOCK | GLFW_MOD_NUM_LOCK;
    for (const auto& step : fixture.at("moves")) {
        press(text(step.at("key")), std::exchange(locks, 0));
        draw();
        inspect("C09 " + text(step.at("key")), step.at("groups"), step.at("selected"), step.at("active"));
    }

    const auto menu_key = [&](std::string_view key) {
        press(key);
        draw();
        expect("C03 tab menu open", true, wb.quick_pick_open());
        wb.render_quick_pick(frame.width, frame.height);
        AccessibilityFrame menu;
        wb.describe_accessibility(menu);
        std::string focused;
        std::size_t count = 0;
        for (auto& item : menu.controls) {
            if (item.role != AccessibleRole::MenuItem || !item.enabled) continue;
            ++count;
            if (item.id != menu.focused || item.bounds.width <= 0 || item.bounds.height <= 0) continue;
            expect("C03 tab menu single focus", true, focused.empty());
            focused = std::move(item.name);
        }
        expect("C03 tab menu visible focused item", false, focused.empty());
        return std::pair{std::move(focused), count};
    };
    const auto select_item = [&](std::string_view first_key, const std::string& title) {
        auto [focused, count] = menu_key(first_key);
        for (std::size_t i = 1; i < count && focused != title; ++i)
            focused = menu_key("ArrowDown").first;
        expect("C03 tab menu " + title, title, focused);
    };
    const auto& pinned = fixture.at("pinned");
    const auto select_pin = [&] {
        for (const auto& step : fixture.at("tabMenu")) {
            const auto& key = text(step.at("key"));
            expect("C03 tab menu " + key, step.at("focus"), menu_key(key).first);
        }
        select_item("ArrowDown", text(pinned.at("action")));
    };
    select_pin();
    press("Escape");
    draw();
    expect("C03 tab menu Escape", false, wb.quick_pick_open());
    const auto& last = fixture.at("moves").back();
    inspect("C03 tab menu Escape", last.at("groups"), last.at("selected"), last.at("active"));
    expect("C03 Escape did not pin", true, views.editors().pins().empty());
    select_pin();
    for (const auto& step : pinned.at("steps")) {
        const auto what = "C09 pinned " + text(step.at("key"));
        press(text(step.at("key")));
        draw();
        expect(what + " menu closed", false, wb.quick_pick_open());
        inspect(what, pinned.at("groups"), step.at("selected"), step.at("active"), text(pinned.at("tab")));
        expect(what + " pinned tab", Json::array({pinned.at("tab")}), views.editors().pins());
    }

    const auto& close = fixture.at("groupClose");
    const auto& reopen = close.at("reopen");
    for (const auto& action : close.at("actions")) {
        const auto what = "C09 " + text(action);
        select_item("Shift+F10", text(action));
        press("Enter");
        draw();
        expect(what + " menu closed", false, wb.quick_pick_open());
        expect(what + " closed pane hidden", false, panes.element(text(reopen.at("active")))->IsVisible(true));
        // Native editor commands focus the table first; F6 must return to its selected tab.
        enter_strip(text(close.at("active")));
        inspect(what, close.at("groups"), close.at("selected"), close.at("active"), text(pinned.at("tab")));

        const auto recovery = what + " / " + text(reopen.at("action"));
        expect(recovery + " available", true, views.can_reopen_closed_editor());
        expect(recovery, true, views.reopen_closed_editor());
        draw();
        enter_strip(text(reopen.at("active")));
        inspect(recovery, pinned.at("groups"), reopen.at("selected"), reopen.at("active"), text(pinned.at("tab")));
        expect(recovery + " history consumed", false, views.can_reopen_closed_editor());
    }
}

} // namespace rmlui_visual::parity::navigation
