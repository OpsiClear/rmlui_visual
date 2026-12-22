#pragma once

#include "canvas_harness.hpp"
#include "workbench_visual.hpp"

#include <rmlui_visual/dialog_overlay.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <rmlui_visual/workbench_views_stylesheet.hpp>
#include <RmlUi/Core/ElementUtilities.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace rmlui_visual::parity::chrome {

using Json = nlohmann::json;

struct Window {
    CanvasHarness& h;
    const Json& fixture;
    const Json& metrics;
    int width, height;
    float scale;
    Workbench& wb = h.workbench();
    int pixels_x = int(width * scale), pixels_y = int(height * scale);

    [[noreturn]] void fail(const std::string& surface, const std::string& expected, const std::string& actual) const {
        throw std::runtime_error("native chrome " + std::to_string(width) + "px @" + Json(scale).dump() +
            "x zoom " + metrics.at("zoom").dump() + " " + surface + ": expected " + expected + ", actual " + actual);
    }

    template<class T, class U>
    void expect(const std::string& surface, const T& expected, const U& actual) const {
        if (expected != actual) fail(surface, Json(expected).dump(), Json(actual).dump());
    }

    void measure(const char* surface, float expected, float actual, const char* tolerance = "roundingPx") const {
        const auto limit = fixture.at(tolerance).get<float>();
        if (!(std::abs(actual - expected) <= limit))
            fail(surface, Json(expected).dump() + " +/- " + Json(limit).dump() + " logical px", Json(actual).dump());
    }

    static std::string describe(Rect r) { return Json::array({r.x, r.y, r.width, r.height}).dump(); }

    void inside(const std::string& surface, Rect r) const {
        const float slack = fixture.at("roundingPx");
        if (!(r.width > 0 && r.height > 0 && r.x >= -slack && r.y >= -slack &&
                r.x + r.width <= width + slack && r.y + r.height <= height + slack))
            fail(surface, "nonempty bounds inside " + std::to_string(width) + "x" + std::to_string(height), describe(r));
    }

    void separate(const char* surface, Rect a, Rect b) const {
        if (std::min(a.x + a.width, b.x + b.width) - std::max(a.x, b.x) > .01f &&
            std::min(a.y + a.height, b.y + b.height) - std::max(a.y, b.y) > .01f)
            fail(surface, "disjoint controls", describe(a) + " and " + describe(b));
    }

    // Read the unclipped layout box, not Workbench::bounds (which already intersects the parent).
    Rect box(const std::string& surface, Rml::Element* element, bool interactive = true) const {
        if (!element || !element->IsVisible(true)) fail(surface, "visible control", element ? "hidden" : "missing");
        const auto pos = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element->GetBox().GetSize(Rml::BoxArea::Border);
        const Rect r{pos.x / scale, pos.y / scale, size.x / scale, size.y / scale};
        inside(surface, r);
        if (interactive) {
            const float target = fixture.at("pointerTarget").get<float>();
            if (r.width < target || r.height < target)
                fail(surface, "minimum target " + std::to_string(target), describe(r));
            const auto center = pos + size * .5f;
            const float inset = 2 * scale;
            const Rml::Vector2f points[]{center, {pos.x + inset, center.y}, {pos.x + size.x - inset, center.y},
                {center.x, pos.y + inset}, {center.x, pos.y + size.y - inset}};
            for (const auto point : points) {
                auto* hit = element->GetContext()->GetElementAtPoint(point);
                auto* node = hit;
                while (node && node != element) node = node->GetParentNode();
                if (!node) fail(surface + " hit", describe(r), hit ? hit->GetTagName() + "#" + hit->GetId() : "none");
            }
        }
        return r;
    }

    void click(Rect target, bool popup = false) const {
        Input pointer;
        pointer.x = target.x + target.width * .8f;
        pointer.y = target.y + target.height * .5f;
        for (const bool down : {true, false}) {
            pointer.down = down;
            pointer.up = !down;
            if (popup) wb.input_quick_pick({pointer, {}, {}});
            else wb.input(pointer);
        }
    }

    // A centered wrapper can still contain an empty line or off-center text. RmlUi positions
    // each text run at its baseline, so check the actual line and its font metrics.
    void centered_line(Rml::Element* block, Rect row) const {
        auto* text = dynamic_cast<Rml::ElementText*>(block->GetFirstChild());
        expect("one rendered text line", std::size_t{1}, text ? text->GetLines().size() : 0u);
        const auto& font = Rml::GetFontEngineInterface()->GetFontMetrics(text->GetFontFaceHandle());
        const auto baseline = text->GetAbsoluteOffset().y + text->GetLines().front().position.y;
        measure("text centered in row", row.y + row.height / 2, (baseline + (font.descent - font.ascent) / 2) / scale);
    }

    void menu(Rml::ElementDocument& doc, Rect viewport) const {
        const auto& menu = fixture.at("menu");
        const auto id = menu.at("action").get<std::string>();
        const auto label = menu.at("label").get<std::string>();
        const auto anchor = box("File menu trigger", doc.GetElementById(menu_bar_title("file")));
        click(anchor);
        const auto request = wb.take_menu_bar_request();
        expect("File menu request", std::string("file"), request ? request->menu : "none");
        expect("File menu open", true, wb.open_menu_bar_menu(*request, {"File", ""}));
        const auto popup = wb.place_view_menu({{id, label, {}, "Ctrl+S"}, {"open", "Open", {}, "Ctrl+O"},
            {"close", "Close"}}, request->anchor, viewport);
        wb.render_quick_pick(pixels_x, pixels_y);
        if (width == fixture.at("splitWidth").get<int>() && metrics.at("zoom") == 1) {
            const auto* flag = std::getenv("RMLUI_VISUAL_SCREENSHOTS");
            if (flag && std::string_view(flag) == "1") visual::publish("menu.native.png", h.pixels(), pixels_x, pixels_y);
        }
        inside("File menu", popup);
        measure("menu left", anchor.x, popup.x, "anchorTolerancePx");
        measure("menu top", anchor.y + anchor.height, popup.y, "anchorTolerancePx");
        auto* menu_doc = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
        auto* row = menu_doc->QuerySelector(".quick-pick-row");
        const auto item = box(label, row);
        const auto plain = box("menu item without a shortcut", row->GetNextSibling()->GetNextSibling());
        measure("shortcut adds no row height", plain.height, item.height);
        measure("menu hit area", item.height, wb.quick_pick_bounds(id).height);
        auto* name = row->QuerySelector(".quick-pick-label");
        auto* shortcut = row->QuerySelector(".quick-pick-shortcut > span");
        const auto caption = box("menu label", name, false);
        const auto hint = box("menu shortcut", shortcut, false);
        separate("menu label and shortcut", caption, hint);
        measure("shortcut ends at content edge", (row->GetAbsoluteOffset().x + row->GetBox().GetSize().x) / scale,
            hint.x + hint.width);
        measure("shortcut occupies only its line", shortcut->GetLineHeight() / scale,
            wb.quick_pick_bounds(id, QuickPickPart::Shortcut).height);
        centered_line(name, item);
        centered_line(shortcut, item);
        click(hint, true);
        const auto result = wb.take_quick_pick_result();
        expect("menu click", id, result ? result->id : "none");
    }

    void picker() const {
        const QuickPickPrompt prompt{"Search", "No results", QuickPickPresentation::Picker, "Open selected"};
        const QuickPickHeader header{{{"installed", "Installed"}, {"discover", "Discover"}, {"updates", "Updates (12)"},
            {"refresh", "Refresh"}, {"close", "Close", 1}}, "Choose extensions to open"};
        const std::vector<CommandContribution> items{{"a", "Alpha", {}, {}}, {"b", "Beta", {}, {}}, {"c", "Gamma", {}, {}}};
        wb.open_quick_pick(prompt);
        wb.update_quick_pick(prompt, header);
        Rect limits{0, 0, 240, float(height)};
        wb.place_quick_pick(items, limits);
        auto* context = Rml::GetContext("rmlui-visual-quick-pick");
        const float slack = fixture.at("roundingPx");
        Rect previous;
        for (const auto& control : header.controls) {
            wb.input_quick_pick({{}, {}, {QuickPickKey::Tab}});
            auto* focused = context->GetFocusElement();
            const auto button = box(control.label, focused);
            expect("picker tab order", control.label, focused->GetInnerRML());
            const auto ink = Rml::ElementUtilities::GetStringWidth(focused, control.label);
            expect("picker caption fits", true, focused->GetBox().GetSize().x + 1 >= ink);
            measure("picker action line height", focused->GetComputedValues().line_height().value / scale,
                focused->GetBox().GetSize().y / scale);
            expect("picker action inside popup", true, button.x + button.width <= limits.width + slack);
            if (previous.width > 0) {
                separate("picker actions", previous, button);
                expect("picker group order", true, button.y >= previous.y + previous.height - slack ||
                    (control.row == 0 && std::abs(button.y - previous.y) <= slack &&
                        button.x >= previous.x + previous.width - slack));
            }
            previous = button;
        }
        limits.height = 200;
        wb.place_quick_pick(items, limits);
        const auto last = wb.quick_pick_bounds("close");
        const auto field = wb.quick_pick_bounds();
        expect("picker focused action survives resize", true, last.height >= previous.height - slack &&
            last.y + last.height <= field.y + slack);
        wb.input_quick_pick({{}, {}, {QuickPickKey::Down, QuickPickKey::Down, QuickPickKey::ToggleSelection, QuickPickKey::Tab}});
        const auto selected = wb.quick_pick_bounds("c");
        const auto submit = wb.quick_pick_bounds({}, QuickPickPart::AcceptSelection);
        expect("short picker results and submit", true, field.height > 0 && selected.height > 0 && submit.height > 0 &&
            selected.y >= field.y + field.height && submit.y >= selected.y + selected.height - slack &&
            submit.y + submit.height <= limits.height + slack);
        click(submit, true);
        const auto result = wb.take_quick_pick_result();
        expect("picker submission", std::vector<std::string>{"c"}, result ? result->ids : std::vector<std::string>{});
    }

    template<class Press>
    void providers(const Press& press) const {
        auto input = std::make_shared<QuickInput>();
        input->initial_prefix = ">";
        input->providers = {
            {"", "Quick Open", {}, {}, [](auto, const auto& add) { add({"editor", "Editor"}); }},
            {">", "Commands", {}, {}, [](auto, const auto& add) {
                for (std::size_t i = 0; i < 49; ++i) {
                    const auto id = std::to_string(i);
                    const auto shortcut = i == 0 ? "Ctrl+Shift+9" : i == 24 ? "Ctrl+Shift+K Ctrl+Shift+P" : "";
                    add({id, "Record " + id, {}, shortcut, i % 24 == 0,
                        {}, i % 24 ? "Read only" : "", {}, 49 - i, i == 0});
                }
            }},
        };
        wb.open_quick_pick({"Commands", "No results", QuickPickPresentation::Search, {}, input});
        const auto place = [&] { wb.place_quick_pick({}, {0, 0, 240, 200}); };
        place();
        auto* context = Rml::GetContext("rmlui-visual-quick-pick");
        auto* doc = context->GetDocument(0);
        auto* field = doc->GetElementById("quick-pick-search");
        auto* help = doc->GetElementById("quick-pick-help");
        separate("input and provider help", box("input", field), box("provider help", help));
        expect("editable command prefix", std::string(">"), std::string(wb.quick_pick_query()));
        const auto mark = box("current item", doc->QuerySelector(".quick-pick-row.selected .menu-check"), false);
        const auto caption = box("checked label", doc->QuerySelector(".quick-pick-row.selected .quick-pick-label"), false);
        auto* shortcut = doc->QuerySelector(".quick-pick-row.selected .quick-pick-shortcut");
        const auto binding = box("checked shortcut", shortcut, false);
        const auto line = shortcut->GetLineHeight() / scale;
        const auto ink = Rml::ElementUtilities::GetStringWidth(shortcut, "Ctrl+Shift+9");
        const bool fits = ink <= shortcut->GetBox().GetSize().x;
        measure("checked shortcut wraps only when necessary", fits ? line : 2 * line, binding.height);
        if (fits) centered_line(shortcut->GetFirstChild(), caption);
        expect("check precedes label and shortcut", true, mark.x + mark.width <= caption.x &&
            caption.x + caption.width <= binding.x + .01f);
        const auto page = [&](int key, const char* id) {
            press(key);
            place();
            auto* row = doc->QuerySelector(".quick-pick-row.selected");
            const auto rect = box("paged record", row, false);
            const auto visible = wb.quick_pick_bounds(id);
            measure("page skips disabled records", rect.y, visible.y);
            measure("page reveals selected record", rect.height, visible.height);
        };
        page(GLFW_KEY_PAGE_DOWN, "24");
        const auto chord = wb.quick_pick_bounds("24", QuickPickPart::Shortcut);
        auto* wrapped = doc->QuerySelector(".quick-pick-row.selected .quick-pick-shortcut > span");
        auto* text = dynamic_cast<Rml::ElementText*>(wrapped->GetFirstChild());
        expect("long shortcut wraps", true, text && text->GetLines().size() > 1);
        measure("only real lines increase shortcut height", line * text->GetLines().size(), chord.height);
        expect("long shortcut leaves room for the command", true,
            chord.width + .01f >= binding.width && chord.width < wb.quick_pick_bounds("24").width / 2);
        page(GLFW_KEY_PAGE_DOWN, "48");
        page(GLFW_KEY_PAGE_UP, "24");
        press(GLFW_KEY_TAB);
        expect("Tab reaches provider help", true, context->GetFocusElement() == help);
        press(GLFW_KEY_ENTER);
        place();
        expect("help prefix", std::string("?"), std::string(wb.quick_pick_query()));
        expect("help returns to input", true, context->GetFocusElement() == field);
        press(GLFW_KEY_BACKSPACE);
        place();
        expect("Backspace returns to Quick Open", true, wb.quick_pick_query().empty() && wb.quick_pick_bounds("editor").height > 0);
        wb.close_quick_pick();
    }

    template<class Press>
    void dialog(Frame& frame, const Press& press) const {
        frame.blocked = true;
        wb.update(frame, {});
        std::vector<std::string> replies;
        DialogOverlay overlay(h.body(), [&](const DialogResponse& response) { replies.push_back(response.action_id); });
        const auto& spec = fixture.at("dialog");
        DialogState state;
        state.id = "save";
        state.kind = DialogKind::Confirm;
        state.open = true;
        spec.at("title").get_to(state.title);
        spec.at("message").get_to(state.message);
        for (const auto& item : spec.at("actions"))
            state.actions.push_back({item.at("id"), item.at("label"), item.at("primary"), item.at("destructive")});
        overlay.update(state);
        h.context().Update();
        wb.render(pixels_x, pixels_y, h.context());
        box("dialog", h.body().QuerySelector(".rv-dialog"), false);
        const auto message = box("dialog message", h.body().QuerySelector(".rv-dialog-message"), false);
        std::vector<Rect> buttons;
        for (auto it = state.actions.rbegin(); it != state.actions.rend(); ++it) {
            if (it != state.actions.rbegin()) press(GLFW_KEY_TAB, GLFW_MOD_SHIFT);
            auto* focused = h.context().GetFocusElement();
            expect("dialog keyboard focus", it->id, focused ? focused->GetAttribute<Rml::String>("data-dialog-action", "") : "none");
            const auto bounds = box("dialog " + it->label, focused);
            auto* label = focused->QuerySelector(".action-label");
            const auto caption = box("dialog label", label, false);
            centered_line(label, bounds);
            if (it->destructive) {
                expect("warning description", std::string("Destructive action"),
                    focused->GetAttribute<Rml::String>("aria-description", ""));
                const auto warning = box("discard warning", focused->QuerySelector(".icon"), false);
                separate("warning and label", warning, caption);
                expect("discard caption fits", true, caption.x + caption.width <= bounds.x + bounds.width);
            }
            const auto text = Rml::ElementUtilities::GetStringWidth(focused, it->label);
            const auto content = focused->GetBox().GetSize();
            if (content.x + 1 < text)
                fail("dialog " + it->label, "content width >= " + std::to_string(text) + " px", Json(content.x).dump());
            measure("dialog action line height", focused->GetComputedValues().line_height().value / scale, content.y / scale);
            separate("dialog message and action", message, bounds);
            for (auto other : buttons) separate("dialog buttons", bounds, other);
            buttons.push_back(bounds);
        }
        press(GLFW_KEY_ENTER);
        expect("dialog Enter", std::vector<std::string>{"cancel"}, replies);
        ++state.revision;
        state.actions.pop_back();
        state.actions.back().primary = true;
        overlay.update(state);
        h.context().Update();
        press(GLFW_KEY_ENTER);
        expect("destructive primary is never implicit", std::vector<std::string>{"cancel", "cancel"}, replies);
    }

    void run(bool enlarged) const {
        Frame frame;
        frame.width = width;
        frame.height = height;
        frame.framebuffer_scale = scale;
        frame.scale = metrics.at("zoom");
        frame.appearance.text_size = metrics.at("textSize");
        frame.appearance.reduced_motion = true;
        h.set_size(pixels_x, pixels_y);
        h.set_dp_ratio(scale * frame.scale);
        wb.clear_focus();
        wb.update(frame, {});
        auto* context = Rml::GetContext("rmlui-visual-workbench");
        auto* doc = context ? context->GetDocument("workspace") : nullptr;
        if (!doc) fail("workbench", "mounted document", "none");
        const Rect viewport{0, 0, float(width), float(height)};
        TitleBarContent title;
        title.app_icon = "$(search)";
        title.menus = {{"file", fixture.at("menu").at("title"), "menubar.file"}};
        title.labels = {"Quick Open", "Search", "Command Palette", "Commands"};
        if (!enlarged && width == fixture.at("splitWidth").get<int>()) {
            auto compact = frame;
            compact.appearance.compact = true;
            wb.update(compact, {});
            const auto top = wb.place_title_bar(title);
            wb.place_toolbar(0, top, viewport.width, {}, "More Actions", true);
            auto* dense = context->GetDocument("workspace");
            const float strip = design_metric(*dense, "--size-divided-row");
            wb.place_status_bar({0, viewport.height - strip, viewport.width, strip},
                {"status", "Status Bar", {{"short", "I"}}});
            box("compact menu", dense->GetElementById(menu_bar_title("file")));
            box("compact toolbar", dense->GetElementById(toolbar_overflow_id));
            box("compact Quick Open", dense->QuerySelector(".command-center-search"));
            box("compact Command Palette", dense->QuerySelector(".command-center .view-command.has-icon"));
            box("compact status action", dense->GetElementById(status_control_id("short")));
            wb.update(frame, {});
            doc = context->GetDocument("workspace");
        }
        wb.set_activity({{"explorer", fixture.at("navigation"), "$(search)"}, {"lookup", "Search (Ctrl+2)", "$(search)"}});
        const WorkbenchLayout layout(viewport, {wb.place_title_bar(title), wb.rail_width(),
            design_metric(*doc, "--size-divided-row") * frame.scale});
        wb.place_rail(layout.activity_bar);
        wb.place_status_bar(layout.status_bar, {"status", "Status Bar", {
            {"ready", "Ready"},
            {"history", std::string(256, 'W')},
            {"older", std::string(256, 'W')},
            {"locked", "Read only", {}, {}, {}, true, false},
            {"summary", std::string(256, 'X') + " | 2 selected", "2 selected", {}, {}, false, true, false, StatusAlignment::Right},
            {"fit", "Fit", {}, {}, {}, true, true, false, StatusAlignment::Right},
        }});
        const auto& area = layout.editor;
        const auto toolbar = wb.place_toolbar(area.x, area.y, area.width, {}, "More Actions", true);
        EditorGroups<std::string> groups;
        const auto& tabs = fixture.at("tabs");
        for (const auto& tab : tabs) groups.open_background(tab.get_ref<const std::string&>());
        const bool split = width >= fixture.at("splitWidth").get<int>();
        if (split) {
            groups.split_group(0, SplitDirection::Right, tabs.back().get_ref<const std::string&>());
            groups.focus(0);
        }
        std::vector<SashDescriptor> sashes;
        const auto panes = groups.layout_groups(workbench_view_body(area, toolbar), frame.scale, &sashes);
        wb.place_sashes("editor", sashes);
        for (const auto& [index, pane] : panes) {
            const auto& group = groups.group(index);
            std::vector<EditorTab> entries;
            for (const auto& id : group.tabs) entries.push_back({id, id, id == group.selected, false, true});
            ViewHeaderItem action{ViewHeaderAction::Command, "split", "Split Editor Right", 1};
            action.glyph = "$(splitscreen)";
            wb.place_view_header(editor_tab_header(entries, "More", "Close", false, {action}),
                pane.x, pane.y, pane.width, pane.height, index ? "right" : "left", true);
        }
        h.context().Update();
        wb.render(pixels_x, pixels_y, h.context());
        const auto search = box("Quick Open", doc->QuerySelector(".command-center-search"));
        const auto palette = box("Command Palette", doc->QuerySelector(".command-center .view-command.has-icon"));
        separate("command center actions", search, palette);
        const auto activity = box("navigation", doc->GetElementById("explorer"));
        const auto tool = box("toolbar", doc->GetElementById(toolbar_overflow_id));
        const auto status = box("status bar", doc->QuerySelector(".workbench-status"), false);
        const auto ready = box("status action", doc->GetElementById(status_control_id("ready")));
        auto* summary = doc->GetElementById(status_control_id("summary"));
        const auto reading = box("compact status reading", summary, false);
        const auto fit = box("right status action", doc->GetElementById(status_control_id("fit")));
        separate("status action and reading", ready, reading);
        separate("status reading and fit", reading, fit);
        auto* caption = summary->QuerySelector(".status-text");
        expect("visible summary", std::string("2 selected"), caption ? caption->GetInnerRML() : "");
        expect("summary fits", true, caption->GetScrollWidth() <= caption->GetClientWidth() + 1);
        const auto history = box("long status action", doc->GetElementById(status_control_id("history")));
        separate("long action and compact reading", history, reading);
        expect("no clipped overflow target", false, doc->GetElementById(status_control_id("older"))->IsVisible(true));
        measure("toolbar button width", metrics.at("toolbarButton"), tool.width);
        measure("toolbar button height", metrics.at("toolbarButton"), tool.height);
        measure("status width", float(width), status.width);
        measure("status height", metrics.at("statusHeight"), status.height);
        measure("status bottom", float(height), status.y + status.height);
        const auto first = tabs.front().get<std::string>();
        const auto id = [&](ViewHeaderAction action) { return view_mount_control_id("left", view_header_id(action, first)); };
        auto* tab = doc->GetElementById(id(ViewHeaderAction::View));
        const auto label = box("selected tab", tab);
        const auto close = box("tab close", doc->GetElementById(id(ViewHeaderAction::EditorClose)));
        const auto split_id = view_mount_control_id("left", view_header_id(ViewHeaderAction::Command, "split"));
        const auto split_button = box("tab strip action", doc->GetElementById(split_id));
        separate("navigation and tab", activity, label);
        separate("tab and close", label, close);
        separate("close and strip action", close, split_button);
        measure("tab width", metrics.at("tabWidth"), label.width + close.width);
        measure("tab close position", label.x + label.width, close.x);
        measure("tab height", metrics.at("tabHeight"), label.height);
        measure("tab close width", metrics.at("tabClose"), close.width);
        measure("tab close height", metrics.at("tabHeight"), close.height);
        measure("tab text", metrics.at("tabFont"), tab->GetComputedValues().font_size() / scale);
        const auto underlined = [](Rml::Element* button) {
            auto* line = button->QuerySelector(".tab-indicator");
            return line && line->IsVisible(true) && line->GetComputedValues().background_color().alpha > 0;
        };
        expect("selected tab underline with alternatives", true, underlined(tab));
        wb.input({label.x + label.width / 2, label.y + label.height / 2});
        expect("selected tab hover keeps a single accent", true,
            tab->IsPseudoClassSet("hover") && tab->GetComputedValues().background_color().alpha == 0);
        expect("selected tab hover preserves underline", true, underlined(tab));
        wb.input({-1, -1});
        const float ink = float(Rml::ElementUtilities::GetStringWidth(tab, first));
        if (ink <= 0 || ink > tab->GetBox().GetSize().x)
            fail("tab text fit", "positive width up to " + Json(tab->GetBox().GetSize().x).dump(), Json(ink).dump());
        if (split) {
            const auto single = view_header_id(ViewHeaderAction::View, groups.group(1).selected);
            auto* solo = doc->GetElementById(view_mount_control_id("right", single));
            box("single editor tab", solo);
            expect("single tab underline despite close and strip actions", false, underlined(solo));
            auto* sash = doc->QuerySelector(".workbench-sash");
            const auto line = box("editor sash", sash, false);
            measure("sash width", metrics.at("sashWidth"), line.width);
            const float radius = fixture.at("sashHitWidth").get<float>() * frame.scale / 2;
            for (const float side : {-1.f, 1.f}) {
                const float x = line.x + line.width / 2, y = line.y + line.height / 2;
                wb.input({x + side * (radius + 1), y});
                expect("outside sash hit", false, wb.sash_cursor() == SashCursor::ResizeEW);
                wb.input({x + side * (radius - 1), y});
                expect("inside sash hit", true, wb.sash_cursor() == SashCursor::ResizeEW);
            }
            expect("hovered sash painted", true, sash->GetComputedValues().background_color().alpha > 0);
        }
        auto* window = glfwGetCurrentContext();
        GlfwInputOptions options;
        options.modal_open = [&] { return frame.blocked; };
        GlfwInput router(window, wb, h.context(), std::move(options));
        const auto send = glfwSetKeyCallback(window, nullptr);
        glfwSetKeyCallback(window, send);
        expect("GLFW keyboard router installed", true, send != nullptr);
        const auto press = [&](int key, int mods = 0) {
            send(window, key, 0, GLFW_PRESS, mods);
            send(window, key, 0, GLFW_RELEASE, mods);
            if (frame.blocked) h.context().Update();
        };
        const auto cycle = [&](const std::string& target, int mods = 0) {
            press(GLFW_KEY_F6, mods);
            expect(mods ? "Shift+F6 focus" : "F6 focus", target, std::string(wb.focused_control()));
        };
        cycle("explorer");
        press(GLFW_KEY_DOWN);
        expect("arrow to second destination", std::string("lookup"), std::string(wb.focused_control()));
        auto* help = doc->GetElementById("tooltip");
        const auto hint = box("keyboard destination hint", help, false);
        expect("destination shortcut", std::string("Search (Ctrl+2)"), help->GetAttribute<Rml::String>("aria-label", ""));
        const Rect content{area.x, area.y + metrics.at("tabHeight").get<float>(), area.width, area.height};
        separate("destination help and editable sidebar rows", hint, content);
        press(GLFW_KEY_ESCAPE);
        expect("Escape dismisses help", false, help->IsVisible(true));
        expect("Escape preserves destination focus", std::string("lookup"), std::string(wb.focused_control()));
        press(GLFW_KEY_UP);
        expect("arrow to first destination", std::string("explorer"), std::string(wb.focused_control()));
        press(GLFW_KEY_ENTER);
        expect("navigation Enter", std::vector<std::string>{"explorer"}, wb.take_commands());
        cycle(toolbar_overflow_id);
        cycle(tab->GetId());
        cycle(status_control_id("ready"));
        press(GLFW_KEY_RIGHT);
        expect("long action reachable", status_control_id("history"), std::string(wb.focused_control()));
        press(GLFW_KEY_RIGHT);
        expect("Right skips hidden, disabled and read-only items", status_control_id("fit"), std::string(wb.focused_control()));
        press(GLFW_KEY_LEFT);
        expect("Left returns to preceding action", status_control_id("history"), std::string(wb.focused_control()));
        press(GLFW_KEY_HOME);
        expect("Home returns to first action", status_control_id("ready"), std::string(wb.focused_control()));
        press(GLFW_KEY_F6);
        expect("F6 returns to content", false, wb.keyboard_active());
        cycle(status_control_id("ready"), GLFW_MOD_SHIFT);
        cycle(tab->GetId(), GLFW_MOD_SHIFT);
        cycle(toolbar_overflow_id, GLFW_MOD_SHIFT);
        cycle(tab->GetId());
        wb.render(pixels_x, pixels_y, h.context());
        const auto color = tab->GetComputedValues().border_top_color();
        expect("tab focus ring color", h.theme_color("focusBorder"),
            std::array<std::uint8_t, 4>{color.red, color.green, color.blue, color.alpha});
        measure("focus ring thickness", metrics.at("focusRing"), tab->GetBox().GetEdge(Rml::BoxArea::Border, Rml::BoxEdge::Top) / scale);
        if (enlarged) {
            click(label);
            expect("tab click", std::vector<std::string>{view_header_id(ViewHeaderAction::View, first)},
                wb.take_view_commands("left"));
            click(close);
        } else {
            press(GLFW_KEY_TAB);
            const auto close_id = id(ViewHeaderAction::EditorClose);
            expect("Tab to close", close_id, std::string(wb.focused_control()));
            box("focused close", context->GetFocusElement());
            std::size_t steps = 0;
            while (wb.focused_control() != split_id && steps < 2 * tabs.size() + 2) {
                press(GLFW_KEY_TAB);
                box("tab strip keyboard focus", context->GetFocusElement());
                ++steps;
            }
            expect("Tab to Split Editor", split_id, std::string(wb.focused_control()));
            for (std::size_t i = 0; i < steps; ++i) press(GLFW_KEY_TAB, GLFW_MOD_SHIFT);
            expect("Shift+Tab to close", close_id, std::string(wb.focused_control()));
            press(GLFW_KEY_ENTER);
        }
        expect("close command", std::vector<std::string>{view_header_id(ViewHeaderAction::EditorClose, first)},
            wb.take_view_commands("left"));
        click(ready);
        const auto invocations = wb.take_status_actions();
        expect("status click count", std::size_t{1}, invocations.size());
        expect("status click", std::string("ready"), invocations.front().id);
        menu(*doc, viewport);
        picker();
        providers(press);
        if (!enlarged) dialog(frame, press);
    }
};

inline void check_chrome(const nlohmann::json& fixture) {
    const auto height = fixture.at("height").get<int>();
    const auto split = fixture.at("splitWidth").get<int>();
    const auto& widths = fixture.at("widths");
    const auto& scales = fixture.at("scales");
    const auto max_scale = scales.back().get<float>();
    CanvasHarness h{1, std::max(widths.back().get<int>(), int(split * max_scale)), int(height * max_scale)};
    h.add_content_sheet(workbench_views_stylesheet);
    h.body().SetProperty("width", "100%");
    h.body().SetProperty("height", "100%");
    for (const auto& width : widths) Window{h, fixture, fixture.at("standard"), width.get<int>(), height, 1}.run(false);
    for (const auto& scale : scales) Window{h, fixture, fixture.at("enlarged"), split, height, scale.get<float>()}.run(true);
}

} // namespace rmlui_visual::parity::chrome
