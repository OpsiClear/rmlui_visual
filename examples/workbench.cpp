#include <rmlui_visual/workbench.hpp>
#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/canvas_diagnostics.hpp>
#include <rmlui_visual/canvas_navigation.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/color_theme_loader.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/editor_groups.hpp>
#include <rmlui_visual/glfw_input.hpp>
#include <rmlui_visual/grid.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/media_widgets.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/render_backend.hpp>
#include <rmlui_visual/rml_panes.hpp>
#include <rmlui_visual/settings.hpp>
#include <rmlui_visual/split_view.hpp>
#include <rmlui_visual/title_bar.hpp>
#include <rmlui_visual/view_stack.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <rmlui_visual/widget_manager.hpp>
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/web_bridge.hpp>
#include <charconv>
#endif
#include <RmlUi/Core.h>
// Windows headers come before GLFW's, which then keeps their APIENTRY.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <process.h>
#else
#include <unistd.h>
#endif
#include <GLFW/glfw3.h>
#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <clocale>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

namespace {
using namespace rmlui_visual;

void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

struct TempDirectory {
    std::filesystem::path path;

    explicit TempDirectory(std::string_view prefix) {
        static std::atomic<std::uint64_t> counter{0};
#ifdef _WIN32
        const auto pid = static_cast<std::uint64_t>(_getpid());
#else
        const auto pid = static_cast<std::uint64_t>(getpid());
#endif
        const auto base = std::filesystem::temp_directory_path();
        std::error_code base_ec;
        std::filesystem::create_directories(base, base_ec);
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 64; ++attempt) {
            auto candidate = base / (std::string(prefix) + std::to_string(pid) + "_" +
                std::to_string(stamp) + "_" + std::to_string(++counter));
            std::error_code ec;
            if (std::filesystem::create_directory(candidate, ec)) {
                path = std::move(candidate);
                return;
            }
            if (ec && ec != std::errc::file_exists)
                throw std::filesystem::filesystem_error("TempDirectory: failed to create directory", candidate, ec);
        }
        throw std::runtime_error("TempDirectory: could not create a unique temporary directory");
    }

    ~TempDirectory() noexcept {
        if (path.empty()) return;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;
    std::filesystem::path operator/(const std::filesystem::path& child) const { return path / child; }
};

// RmlUi messages that a check's workbench logs outside document loading. The checks expect none.
std::vector<std::string> logged_messages;

// Fails with the first message logged since the last call.
void check_no_messages() {
    if (logged_messages.empty()) return;
    const auto message = "RmlUi logged an unexpected message: " + logged_messages.front();
    logged_messages.clear();
    throw std::runtime_error(message);
}

Options sample_options(const std::vector<unsigned char>& font) {
    Options options;
    options.controls = {
        {"explore", Section::Activity, 0, "E"},
        {"find", Section::Activity, 0, "F"},
        {"theme", Section::Utility, 0, "T"},
        {"toggle-details", Section::Toolbar, 0, "D"},
        {"reset", Section::Toolbar, 1, "R"},
        {"inspect", Section::Toolbar, 0, "I"},
    };
    options.fonts = {{font.data(), font.size(), "Workbench Sans"}};
    return options;
}

// The sample options for a check, which records RmlUi messages for check_no_messages().
Options check_options(const std::vector<unsigned char>& font) {
    auto options = sample_options(font);
    options.log = [](std::string_view message) { logged_messages.emplace_back(message); };
    return options;
}

ViewLayout sample_views() {
    return ViewLayout({
        {"explore", ViewArea::PrimarySideBar},
        {"find", ViewArea::PrimarySideBar},
        {"inspect", ViewArea::SecondarySideBar, false},
        {"details", ViewArea::Panel, false},
    });
}

void verify_models() {
    {
        ContextKeyService keys;
        keys.set("n", 100.0);
        for (const auto expression : {"n >= 1e+2", "n >= 1E+2", "n >= 1e2", "n >= 100", "n > 1e-2"}) {
            const auto clause = WhenClause::parse(expression);
            check(clause && clause->evaluate(keys), "when_clause_accepts_signed_exponents: valid exponent was refused");
        }
        check(!WhenClause::parse("n >= 1e+") && !WhenClause::parse("n >= 1e++2") && !WhenClause::parse("n >= 1e+ 2"),
            "a malformed exponent was accepted");
    }
    {
        for (const auto& invalid : {std::string(1025, 'x'), std::string("x\0y", 3)}) {
            bool rejected = false;
            try { Settings settings({{"choice", "Choice", {}, std::string("ok"), {"ok", invalid}}}); }
            catch (const std::invalid_argument&) { rejected = true; }
            check(rejected, "setting_rejects_unselectable_choices: an invalid choice was advertised");
        }
        const std::string limit(1024, 'x');
        Settings valid({{"choice", "Choice", {}, std::string("ok"), {"ok", limit}}});
        check(valid.set(SettingScope::User, "choice", limit), "a choice at the size limit was rejected");
    }
    {
        CollectionTree tree("tree");
        const std::vector<CollectionRow> rows{{"P", "Parent"}, {"C", "Needle", {}, "P"}};
        tree.replace(rows);
        const auto filtered = tree.snapshot("needle", "Tree", "Empty", "No matches");
        check(filtered->filtering && filtered->rows.size() == 2, "filtered tree setup");
        tree.replace(rows);
        check(!tree.toggle("P"), "filtered_tree_refresh_preserves_disclosure_state: toggle changed filtered state");
        const auto unfiltered = tree.snapshot("", "Tree", "Empty", "No matches");
        check(unfiltered->rows.size() == 2 && unfiltered->rows.front().expanded == true,
            "clearing the filter lost the expanded parent");
        check(tree.toggle("P") && tree.snapshot("", "Tree", "Empty", "No matches")->rows.size() == 1,
            "unfiltered disclosure no longer works");
    }
    {
        for (const auto alignment : {PanelAlignment::FullWidth, PanelAlignment::EditorWidth}) {
            ViewLayout legacy({});
            legacy.add_container("Output", ViewArea::Panel);
            legacy.add_view({"Log", ViewArea::Panel}, "Output");
            legacy.set_panel_alignment(alignment);
            const auto saved = legacy.serialize();
            check(saved.find(alignment == PanelAlignment::FullWidth ? "rmlui-visual-layout/1" : "rmlui-visual-layout/2") == 0,
                "legacy snapshot setup");
            ViewLayout current({});
            current.add_container("Output", ViewArea::Panel, {}, {}, true);
            current.add_view({"Log", ViewArea::Panel}, "Output");
            current.add_container("New", ViewArea::Panel, {}, {}, true);
            current.add_view({"NewLog", ViewArea::Panel}, "New");
            check(current.restore(saved) && !current.stacked("Output") && current.stacked("New"),
                "legacy_layout_restores_named_containers_as_tabs: legacy container used new defaults");
        }
    }
    {
        ViewLayout views({});
        views.add_container("Temporary", ViewArea::PrimarySideBar);
        views.add_container("Permanent", ViewArea::PrimarySideBar);
        views.add_view({"T1", ViewArea::PrimarySideBar}, "Temporary");
        views.add_view({"T2", ViewArea::PrimarySideBar}, "Temporary");
        views.add_view({"A", ViewArea::PrimarySideBar}, "Permanent");
        check(views.remove_container("Temporary"), "sibling order setup");
        views.add_view({"B", ViewArea::PrimarySideBar}, "Permanent");
        views.reset();
        check(views.views("Permanent") == std::vector<std::string_view>{"A", "B"},
            "removing_another_container_preserves_default_sibling_order: reset reordered siblings");
    }
    {
        for (const auto position : {SideBarPosition::Left, SideBarPosition::Right}) {
            ViewLayout views({{"Primary", ViewArea::PrimarySideBar}, {"Secondary", ViewArea::SecondarySideBar}});
            views.set_sidebar_position(position);
            const bool primary_right = position == SideBarPosition::Right;
            const auto left = primary_right ? ViewArea::SecondarySideBar : ViewArea::PrimarySideBar;
            const auto right = primary_right ? ViewArea::PrimarySideBar : ViewArea::SecondarySideBar;
            views.extent(left).fraction = .4f;
            views.extent(right).fraction = 0;
            const auto before = WorkbenchLayout::compose({0, 0, 1000, 800}, {}, views, 1);
            check((primary_right ? before.primary_sidebar : before.secondary_sidebar).width == 60, "sidebar minimum setup");
            check(before.apply_sash_delta(views, primary_right ? "sash.primary" : "sash.secondary", 0, 1), "sidebar drag refused");
            const auto after = WorkbenchLayout::compose({0, 0, 1000, 800}, {}, views, 1);
            check((primary_right ? after.primary_sidebar : after.secondary_sidebar).width == 60,
                "sidebar_sash_preserves_composed_minimum: zero delta moved the sash");
        }
    }
    {
        ViewLayout views({{"Primary", ViewArea::PrimarySideBar}, {"Secondary", ViewArea::SecondarySideBar}});
        views.set_sidebar_position(SideBarPosition::Right);
        const auto saved = views.serialize();
        const auto place = [&](float width) {
            return WorkbenchLayout::compose({12, 0, width, 600}, {}, views, 1.1f);
        };
        const auto exact = place(924);
        check(exact.primary_sidebar.width == 242 && exact.secondary_sidebar.width == 242 &&
            exact.editor.width == 440 && exact.secondary_sidebar.x == 12 &&
            exact.primary_sidebar.x == exact.editor.x + exact.editor.width,
            "fractional zoom hid a dock or reversed the physical edges");
        check(exact.apply_sash_delta(views, "sash.primary", -20, 1.1f) && views.serialize() == saved,
            "dragging beyond the canvas reserve replaced a saved width");
        const auto narrow = place(923);
        check(narrow.primary_sidebar.width > 0 && narrow.secondary_sidebar.width == 0 &&
            place(593).primary_sidebar.width == 0 && views.serialize() == saved,
            "a constrained workspace squeezed the editor or forgot a dock");
    }
    {
        QuickPick pick;
        std::vector<CommandContribution> commands{{"needle", "Needle"}, {"spare", "Spare"}, {"match", "Needle"}};
        pick.update("", commands);
        check(pick.toggle(0, commands) && pick.toggle(1, commands), "borrowed query setup");
        const std::string_view query = pick.checked().front();
        commands.erase(commands.begin());
        pick.update(query, commands);
        check(pick.results() == std::vector<std::size_t>{1} && pick.selected() == 1,
            "quick_pick_owns_query_before_pruning_checks: query changed while pruning");
        check(pick.checked() == std::vector<std::string>{"spare"}, "checked IDs were not pruned");
    }
    {
        QuickPick pick;
        std::vector<CommandContribution> commands{{"A", "A"}, {"B", "B"}};
        pick.update("", commands);
        commands.pop_back();
        pick.move(1, commands);
        check(pick.selected() == 0, "quick_pick_navigation_survives_a_shrinking_snapshot: selected a removed row");
        commands.clear();
        pick.move(-1, commands);
        check(!pick.selected(), "quick pick retained a selection after all rows disappeared");
    }
    {
        for (const auto position : {SideBarPosition::Left, SideBarPosition::Right}) {
            WorkbenchLayout layout({0, 0, 1000, 800});
            layout.sidebar_position = position;
            layout.place_sidebars(300, 100);
            check(layout.primary_sidebar.width == 300 && layout.secondary_sidebar.width == 100,
                "explicit_sidebar_widths_follow_sidebar_identity: widths were exchanged");
            layout.restore_sidebars(.3f, .1f);
            check(layout.primary_sidebar.width == 300 && layout.secondary_sidebar.width == 100,
                "restored sidebar widths were exchanged");
        }
    }
    {
        Grid grid("A");
        check(grid.split("A", SplitDirection::Right, "B", .7f), "constrained grid setup");
        const auto leaves = grid.layout({0, 0, 116, 100}, 1);
        check(leaves.size() == 2 && std::abs(leaves[0].bounds.width - 48) < .01f &&
            std::abs(leaves[1].bounds.width - 62) < .01f,
            "constrained_splits_fill_feasible_space: grid left unused space");
        for (const bool reverse : {false, true}) {
            std::vector<SplitPane> panes{{"A", 40, 40, 1}, {"B", 60, 100, 3}};
            if (reverse) std::reverse(panes.begin(), panes.end());
            SplitView split(Orientation::Horizontal, panes);
            const auto layout = split.layout({0, 0, 116, 100}, 1);
            check(layout.panes.size() == 2 && std::abs(layout.panes[reverse ? 1 : 0].second.width - 40) < .01f &&
                std::abs(layout.panes[reverse ? 0 : 1].second.width - 70) < .01f,
                "constrained_splits_fill_feasible_space: split exceeded a feasible bound");
            panes = {{"A", 70, 100, 1}, {"B", 0, 20, 1}};
            if (reverse) std::reverse(panes.begin(), panes.end());
            SplitView opposed(Orientation::Horizontal, panes);
            const auto bounded = opposed.layout({0, 0, 106, 100}, 1);
            check(std::abs(bounded.panes[reverse ? 1 : 0].second.width - 80) < .01f &&
                std::abs(bounded.panes[reverse ? 0 : 1].second.width - 20) < .01f,
                "opposing minimum and maximum constraints were locked too early");
        }
        SplitView zero(Orientation::Horizontal, {{"A", 0, 0, 1}, {"B", 0, 0, 1}});
        check(zero.layout({0, 0, 106, 100}, 1).panes.front().second.width == 0, "zero bounds became nonfinite");
    }
    {
        ViewLayout views({{"Log", ViewArea::Panel}});
        views.set_panel_alignment(PanelAlignment::EditorWidth);
        for (const float delta : {0.f, -10.f}) {
            // Above the panel's minimum height, so the drag alone sets the height.
            views.extent(ViewArea::Panel).fraction = .375f;
            const auto before = WorkbenchLayout::compose({0, 0, 1000, 800}, {}, views, 1);
            check(before.panel.height == 300 && before.editor.height == 500, "panel drag setup");
            check(before.apply_sash_delta(views, "sash.panel", delta, 1), "panel drag refused");
            const auto after = WorkbenchLayout::compose({0, 0, 1000, 800}, {}, views, 1);
            check(std::abs(after.panel.height - (300 - delta)) < .01f,
                "editor_width_panel_drag_uses_original_height: panel jumped");
        }
    }
    {
        const auto session = [](bool tools) {
            ViewLayout layout({});
            layout.add_container("Home", ViewArea::PrimarySideBar);
            layout.add_view({"V", ViewArea::PrimarySideBar}, "Home");
            if (tools) {
                layout.add_container("Tools", ViewArea::PrimarySideBar);
                layout.add_view({"A", ViewArea::PrimarySideBar}, "Tools");
                layout.add_view({"B", ViewArea::PrimarySideBar}, "Tools");
            }
            return layout;
        };
        auto first = session(true);
        check(first.move_view("V", "Tools", 1), "portable placement setup");
        auto absent = session(false);
        check(absent.restore(first.serialize()) && absent.container("V") == "Home", "missing container fallback");
        auto restored = session(true);
        check(restored.restore(absent.serialize()) && restored.container("V") == "Tools" &&
            restored.views("Tools") == std::vector<std::string_view>{"A", "V", "B"},
            "known_view_returns_to_restored_container: saved placement was lost");
        check(absent.move_view("V", "Home", 0), "explicit fallback placement");
        check(restored.restore(absent.serialize()) && restored.container("V") == "Home",
            "explicit placement did not clear the dormant destination");
    }
    {
        for (const bool inherited : {false, true}) {
            ContextKeyService ready, blocked;
            ready.set("ready", true);
            blocked.set("ready", false);
            ContextKeyService child(&ready);
            ActionRegistry actions;
            actions.use_context_keys(inherited ? &child : &ready);
            int called = 0;
            ActionDefinition definition;
            definition.id = "run";
            definition.title = "Run";
            definition.enablement = "ready";
            actions.add(definition, [&] { ++called; });
            const auto target = actions.capture_action("run");
            check(actions.status("run").enabled && target, "context replacement setup");
            ready = blocked;
            check(!actions.invoke("run") && !actions.invoke(*target) && called == 0,
                "replacing_context_invalidates_action_status: stale enablement");
        }
    }
    {
        SplitView split(Orientation::Horizontal, {{"A", 40.f, 400.f, 1.f}, {"B", 40.f, 400.f, 3.f}});
        check(!split.reset_sash(std::string::npos), "split_rejects_missing_sash_index: reset accepted a missing sash");
        check(!split.resize_sash(std::string::npos, 10, 400, 1), "split_rejects_missing_sash_index: resize accepted a missing sash");
        check(split.pane("A")->weight == 1 && split.pane("B")->weight == 3,
            "split_rejects_missing_sash_index: refusal changed weights");
    }
    auto views = sample_views();
    views.reveal("find");
    views.reveal("inspect");
    views.reveal("details");
    check(views.selected(ViewArea::PrimarySideBar) == "find" &&
        views.selected(ViewArea::SecondarySideBar) == "inspect" &&
        views.selected(ViewArea::Panel) == "details", "View contributions changed other regions' selection");
    views.close("explore");
    views.set_collapsed(ViewArea::PrimarySideBar, true);
    check(!views.visible("find") && views.open("find") && views.visible("inspect"),
        "Collapsing a sidebar closed a view or hid the other sidebar");
    views.reveal("find");
    check(views.visible("find") && !views.visible("explore"), "Revealing a view reopened a closed sibling");
    views.place("inspect", ViewArea::Panel);
    views.reveal("inspect");
    check(views.selected(ViewArea::Panel) == "inspect" && views.selected(ViewArea::PrimarySideBar) == "find",
        "Moving a view changed the independent sidebar selection");

    const std::vector<CommandContribution> commands = {
        {"sample.inspect", "Inspect details", "View", "", false},
        {"sample.details", "Show details", "View", "Ctrl+D"},
        {"sample.clear", "Clear details", "Editor", ""},
    };
    QuickPick pick;
    pick.update("VIEW details", commands);
    check(pick.results().size() == 2 && pick.selected() == 1,
        "Quick pick needs to match multiple terms and skip unavailable commands");
    pick.move(1, commands);
    check(pick.selected() == 1, "Keyboard selection moved to a disabled command");
    pick.update("details", commands);
    check(pick.selected() == 2, "Search should select the first available result");
    pick.move(1, commands);
    check(pick.selected() == 1, "Keyboard selection did not advance to another command");
    pick.update("missing command", commands);
    check(pick.results().empty() && !pick.selected(), "No match must not retain any selection");

    ViewLayout grouped({{"events",ViewArea::Panel},{"details",ViewArea::Panel},{"index",ViewArea::PrimarySideBar}},
        {{"output",ViewArea::Panel,{"details","events"}}});
    check(grouped.selected_container(ViewArea::Panel) == "output" && grouped.selected(ViewArea::Panel) == "details",
        "Container must honor its contributed order");
    grouped.reveal("events");
    grouped.set_view_collapsed("details",true);
    check(grouped.selected(ViewArea::Panel) == "events" && grouped.visible("details") && grouped.view_collapsed("details"),
        "Collapsing a child must leave it registered and preserve the other child's selection");
    check(grouped.move_view("events","index",1) && grouped.container("events") == "index" &&
        grouped.area("events") == ViewArea::PrimarySideBar,"Move a view into an existing container");
    grouped.reset_view_location("events");
    check(grouped.views("output") == std::vector<std::string_view>{"details","events"},"Reset one view's location and order");

    const std::vector<ViewContribution> contributions = {
        {"index",ViewArea::PrimarySideBar}, {"search",ViewArea::PrimarySideBar},
        {"details",ViewArea::Panel}, {"events",ViewArea::Panel}, {"extra\nreadout",ViewArea::Floating}
    };
    const std::vector<ContainerContribution> containers = {{"output",ViewArea::Panel,{"details","events"}}};
    ViewLayout saved(contributions,containers);
    saved.move_container("search",ViewArea::PrimarySideBar,0);
    saved.move_view("details","output",1);
    saved.reveal("details");
    saved.set_view_collapsed("events",true);
    saved.close("extra\nreadout");
    saved.set_collapsed(ViewArea::Panel,true);
    saved.extent(ViewArea::Panel)={.375f,true};
    const auto snapshot=saved.serialize();
    check(snapshot.find_first_of("\r\n")==std::string::npos,"Stable IDs cannot extend a preference line");
    ViewLayout reopened(contributions,containers);
    check(reopened.restore(snapshot) && reopened.serialize()==snapshot,"Portable layout round trip");
    check(reopened.preferred(ViewArea::PrimarySideBar)=="search" && reopened.preferred(ViewArea::Panel)=="details" &&
        reopened.views("output")==std::vector<std::string_view>{"events","details"} && reopened.view_collapsed("events") &&
        !reopened.open("extra\nreadout") && reopened.collapsed(ViewArea::Panel) &&
        reopened.extent(ViewArea::Panel).fraction==.375f && reopened.extent(ViewArea::Panel).maximized,
        "Restore region order, preferred child, hidden views and panel size");
    ViewLayout replacement({{"index",ViewArea::PrimarySideBar},{"notes",ViewArea::PrimarySideBar}});
    check(replacement.restore(snapshot) && replacement.selected(ViewArea::PrimarySideBar)=="index" &&
        replacement.open("notes"),"Missing contributions fall back and new contributions retain their defaults");
    check(!reopened.restore(snapshot.substr(0,snapshot.size()-2)) && reopened.serialize()==snapshot,
        "Truncated layout must not partially change state");

    PanelSize panel;
    panel.resize(150,600);
    const auto normal=panel.height(600,120,180);
    panel.maximized=true;
    check(panel.height(600,120,180) == 600,"Maximize panel");
    panel.maximized=false;
    check(normal == 150 && panel.height(600,120,180) == normal,"Restore the resized panel");

    ActionRegistry actions;
    bool available=false;
    int invoked=0;
    actions.add({"sample.output","Output","View",{}, {}, {{"palette",1,0},{"panel",0,0}}},
        [&]{++invoked;},[&]{return ActionStatus{true,available,false,available?"":"Waiting for source"};});
    const auto item=actions.actions_at("palette");
    const auto described=actions.describe("sample.output");
    check(item.size()==1 && item.front().group==1 && described &&
        described->status.disabled_reason==item.front().status.disabled_reason &&
        item.front().status.disabled_reason=="Waiting for source" &&
        !actions.invoke("sample.output") && invoked==0,"Disabled command must stay discoverable and refuse invocation");
    available=true;
    check(actions.actions_at("panel").front().status.enabled && actions.invoke("sample.output") &&
        invoked==1,"Two surfaces must use one binding and live status");
    check(actions.remove("sample.output") && actions.actions_at("palette").empty() &&
        !actions.describe("sample.output") && !actions.invoke("sample.output"),"Removing a contribution must retire all placements");

    // ContextKeyService & WhenClause
    ContextKeyService root_ctx;
    root_ctx.set("panelPosition", std::string("bottom"));
    root_ctx.set("editorGroupCount", 2.0);
    root_ctx.set("sideBarVisible", true);
    check(root_ctx.revision() == 3, "Context inserts did not advance revision");
    root_ctx.set("panelPosition", "bottom");
    root_ctx.set("editorGroupCount", ContextValue{2.0});
    root_ctx.set(ctx_sidebar_visible, true);
    check(root_ctx.revision() == 3 && !root_ctx.remove("missing"), "No-op context update advanced revision");
    root_ctx.set_string(ctx_panel_position, "right");
    check(root_ctx.revision() == 4 && root_ctx.get(ctx_panel_position) == ContextValue{std::string("right")},
        "String context update did not store the new value");
    root_ctx.set(ctx_panel_position, "bottom");
    ContextKeyService transient;
    transient.clear();
    transient.set("", true);
    check(transient.revision() == 0, "Empty context operations changed revision");
    transient.set("value", false);
    check(transient.remove("value") && transient.revision() == 2, "Context removal failed to advance revision");
    transient.set("value", true);
    transient.clear();
    transient.clear();
    check(transient.revision() == 4, "Context clear revision did not reflect the mutation");

    ContextKeyService child_ctx(&root_ctx);
    child_ctx.set("focusedView", std::string("notes.outline"));
    const auto clause = WhenClause::parse("sideBarVisible && (panelPosition == 'bottom' || panelPosition == 'left') && focusedView in 'notes.draft, notes.outline' && editorGroupCount != 1");
    check(clause && clause->evaluate(child_ctx), "WhenClause failed compound expression evaluation");
    check(!WhenClause::parse("a && (b"), "Malformed WhenClause should fail to parse");
    const auto compare = [&](std::string_view expression, bool expected) {
        const auto condition = WhenClause::parse(expression);
        check(condition && condition->evaluate(child_ctx) == expected, "Unexpected numeric or membership result");
    };
    compare("editorGroupCount > 1 && editorGroupCount >= 2 && editorGroupCount < 3 && editorGroupCount <= 2", true);
    compare("sideBarVisible >= 1 && editorGroupCount > true", true);
    compare("editorGroupCount >= '2' || missing < 1 || panelPosition > 0", false);
    compare("panelPosition not in 'left, right' && missing not in 'left' && editorGroupCount not in '2'", true);
    compare("panelPosition not in 'bottom, right'", false);
    check(!WhenClause::parse("panelPosition not 'left'"), "Malformed negated membership parsed");
    actions.use_context_keys(&child_ctx);
    int ctx_hits = 0;
    actions.add({"ctx.only", "Context Action", "View", {}, {}, {{"palette", 0, 0}}, "focusedView == 'notes.outline'", "sideBarVisible"},
        [&] { ++ctx_hits; });
    check(actions.status("ctx.only").visible && actions.status("ctx.only").enabled && actions.invoke("ctx.only") && ctx_hits == 1,
        "ActionRegistry when/enablement failed when active");
    child_ctx.set("sideBarVisible", false);
    check(actions.status("ctx.only").visible && !actions.status("ctx.only").enabled && !actions.invoke("ctx.only"),
        "ActionRegistry enablement did not disable action");
    child_ctx.set("focusedView", std::string("other"));
    check(!actions.status("ctx.only").visible && actions.actions_at("palette").empty(),
        "ActionRegistry when clause did not hide action");

    // SplitView & Grid
    SplitView split(Orientation::Horizontal, {{"left", 40.f, 400.f, 1.f}, {"right", 40.f, 400.f, 1.f}});
    auto split_res = split.layout({0, 0, 400, 200}, 1.f, "test");
    check(split_res.panes.size() == 2 && split_res.sashes.size() == 1, "SplitView did not create panes and sash");
    check(split.resize_sash(0, 60.f, 400.f, 1.f), "SplitView resize_sash failed");
    split_res = split.layout({0, 0, 400, 200}, 1.f, "test");
    check(split_res.panes[0].second.width > split_res.panes[1].second.width + 80.f, "SplitView resize did not shift weights");
    split.reset_sash(0);
    split_res = split.layout({0, 0, 400, 200}, 1.f, "test");
    check(std::abs(split_res.panes[0].second.width - split_res.panes[1].second.width) < 1.f, "SplitView reset_sash failed");

    Grid grid("0");
    check(grid.split("0", SplitDirection::Right, "1") && grid.split("1", SplitDirection::Down, "2"),
        "Grid failed N-way horizontal + vertical split");
    std::vector<SashDescriptor> grid_sashes;
    const auto grid_leaves = grid.layout({0, 0, 800, 600}, 1.f, &grid_sashes);
    check(grid_leaves.size() == 3 && grid_sashes.size() == 2, "Grid layout did not emit 3 leaves and 2 sashes");
    check(grid.neighbor("0", SplitDirection::Right, {0, 0, 800, 600}, 1.f) == "1", "Grid neighbor lookup failed");
    const auto grid_saved = grid.serialize();
    Grid grid_restored;
    check(grid_restored.restore(grid_saved) && grid_restored.serialize() == grid_saved, "Grid serialization round-trip failed");
    check(grid.remove("1") && grid.leaf_count() == 2 && !grid.contains("1"), "Grid remove did not collapse leaf");

    // ViewLayout v4 & EditorGroups N-way split
    auto v4 = sample_views();
    v4.set_panel_position(PanelPosition::Right);
    v4.set_activity_bar_position(ActivityBarPosition::Top);
    v4.set_sidebar_position(SideBarPosition::Right);
    const auto v4_saved = v4.serialize();
    check(v4_saved.rfind("rmlui-visual-layout/4 ", 0) == 0, "ViewLayout did not emit v4 for non-default chrome");
    auto v4_reopened = sample_views();
    check(v4_reopened.restore(v4_saved) && v4_reopened.panel_position() == PanelPosition::Right &&
        v4_reopened.activity_bar_position() == ActivityBarPosition::Top &&
        v4_reopened.sidebar_position() == SideBarPosition::Right, "ViewLayout v4 restore failed");

    v4.reveal("details");
    for (auto position : {PanelPosition::Left, PanelPosition::Right}) {
        v4.set_panel_position(position);
        const auto layout = WorkbenchLayout::compose({30, 40, 900, 600}, {24, 42, 24}, v4, 1.f);
        check(layout.panel.width > 0 && (position == PanelPosition::Left
            ? layout.panel.x + layout.panel.width <= layout.dock_area.x
            : layout.dock_area.x + layout.dock_area.width <= layout.panel.x),
            "Side panel overlaps the dock");
    }

    EditorGroups<std::string> canonical;
    check(canonical.is_canonical_two_column(), "Empty editor lost its canonical leaf");
    canonical.open("left");
    canonical.open("right");
    check(canonical.split_with_tab("right", 0, SplitDirection::Right) && canonical.is_canonical_two_column(),
        "Equal horizontal groups should be canonical");
    std::vector<SashDescriptor> columns;
    canonical.layout_groups({0, 0, 800, 600}, 1.f, &columns);
    check(columns.size() == 1 && canonical.resize_sash(columns[0].id, 32.f, {0, 0, 800, 600}, 1.f) &&
        !canonical.is_canonical_two_column(), "Resized editor was treated as an exact equal split");
    check(canonical.reset_sash(columns[0].id) && canonical.is_canonical_two_column(),
        "Resetting the editor sash did not restore equal columns");
    check(canonical.close("left") && canonical.is_canonical_two_column(), "Right-only editor lost canonical identity");

    EditorGroups<std::string> eg;
    eg.open("a");
    eg.open("b");
    eg.open("c");
    check(eg.split_with_tab("b", 0, SplitDirection::Down) && eg.active_groups().size() == 2 && eg.focused() == 1,
        "EditorGroups split_with_tab failed");
    check(!eg.is_canonical_two_column(), "Vertical editor split was treated as canonical");
    check(eg.split_with_tab("c", 1, SplitDirection::Right) && eg.active_groups().size() == 3,
        "EditorGroups third group split failed");
    check(eg.close("b") && eg.active_groups().size() == 2, "Closing last tab in a split group did not collapse group");
    check(eg.close("c") && eg.group_count() == 2 && eg.is_canonical_two_column(),
        "Closing trailing third group did not compact back to canonical layout");
    EditorGroups<std::string> malformed_eg;
    check(!malformed_eg.restore_grid(
              {{{"a"}, "a"}, {{"b"}, "b"}}, 0, {}, "rmlui-visual-grid/1 L 616263") &&
          !malformed_eg.restore_grid(
              {{{"a"}, "a"}, {{"b"}, "b"}}, 0, {}, "rmlui-visual-grid/1 L 3939393939393939393939393939393939393939"),
        "Malformed grid leaf ID must fail restore_grid without throwing");

    // 2. WhenClause regex + parent/child revision invalidation + Grid dotted prefix & min_leaf_size + SashController reset.
    const auto regex_clause = WhenClause::parse("focusedView =~ /^notes\\.out/i");
    check(regex_clause && !WhenClause::parse("focusedView =~ /[unclosed/"),
        "WhenClause regex parser did not accept valid pattern or reject malformed regex");
    child_ctx.set("focusedView", std::string("Notes.Outline"));
    check(regex_clause->evaluate(child_ctx), "WhenClause regex failed case-insensitive match");
    root_ctx.set("parentGate", false);
    int gate_hits = 0;
    actions.add({"ctx.gate", "Gate", "View", {}, {}, {}, "parentGate"}, [&] { ++gate_hits; });
    check(!actions.status("ctx.gate").visible, "Parent context key did not gate child action");
    root_ctx.set("parentGate", true);
    check(actions.status("ctx.gate").visible && actions.invoke("ctx.gate") && gate_hits == 1,
        "Parent context revision did not invalidate cached action status");

    Grid dotted_grid("a");
    check(dotted_grid.split("a", SplitDirection::Right, "b") && dotted_grid.split("b", SplitDirection::Down, "c"),
        "Dotted prefix grid setup failed");
    std::vector<SashDescriptor> dotted_sashes;
    const auto min_leaves = dotted_grid.layout({0, 0, 120, 120}, 1.f, &dotted_sashes, "editor.grid", 48.f);
    check(min_leaves.size() == 3 && !dotted_sashes.empty(), "Dotted prefix grid layout failed");
    check(dotted_grid.resize_sash(dotted_sashes.front().id, 20.f, {0, 0, 120, 120}, 1.f, 48.f) &&
          dotted_grid.reset_sash(dotted_sashes.front().id),
        "Grid resize/reset failed with dotted sash prefix");
    Grid clamped_grid("left");
    clamped_grid.split("left", SplitDirection::Right, "right", 0.1f);
    clamped_grid.resize_sash("grid:0", -200.f, {0, 0, 200, 100}, 1.f, 48.f);
    const auto clamped_leaves = clamped_grid.layout({0, 0, 200, 100}, 1.f, nullptr, "grid", 48.f);
    check(clamped_leaves.size() == 2 && clamped_leaves[0].bounds.width >= 47.5f,
        "Grid::layout ignored min_leaf_size floor");

    SashController sash_ctrl;
    sash_ctrl.set_sashes("m", {{"s0", Orientation::Vertical, {10, 0, 10, 100}, {14, 0, 2, 100}, true}});
    check(sash_ctrl.handle_pointer(15.f, 20.f, true, false, false, false) && sash_ctrl.active(),
        "SashController failed to start drag");
    sash_ctrl.set_sashes("m", {});
    check(!sash_ctrl.active(), "SashController kept active drag after sash removal");

    for (auto side : {PanelPosition::Left, PanelPosition::Right}) {
        auto side_views = sample_views();
        side_views.set_panel_position(side);
        side_views.set_collapsed(ViewArea::Panel, true);
        const auto side_layout = WorkbenchLayout::compose({0, 0, 900, 600}, {24, 48, 24}, side_views, 1.f);
        const auto strip = side_layout.view_drop_area(ViewArea::Panel, PanelAlignment::FullWidth, 1.f);
        check(strip.width > 0.f && strip.height >= side_layout.work_area.height - 1.f &&
            (side == PanelPosition::Left ? strip.x == side_layout.work_area.x
                                         : strip.x + strip.width == side_layout.work_area.x + side_layout.work_area.width),
            "Collapsed side panel did not produce vertical edge drop strip");
    }
}

using Pixel = std::array<unsigned char, 4>;
using Rgb = std::array<int, 3>;

Pixel read_pixel(const Frame& frame, float x, float y) {
    Pixel pixel{};
    glReadPixels(static_cast<int>(x), frame.height - 1 - static_cast<int>(y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE,
        pixel.data());
    return pixel;
}

bool close_to(const Pixel& pixel, const Rgb& rgb) {
    return std::abs(pixel[0] - rgb[0]) <= 2 && std::abs(pixel[1] - rgb[1]) <= 2 && std::abs(pixel[2] - rgb[2]) <= 2;
}

Rgb rgb(const ThemeColor& color) {
    return {int(std::lround(color.r)), int(std::lround(color.g)), int(std::lround(color.b))};
}

// The pixel a translucent color draws over an opaque one: straight alpha blending.
Rgb over(const ThemeColor& top, const ThemeColor& beneath) {
    const auto blend = [&](double above, double below) { return int(std::lround(below + (above - below) * top.a)); };
    return {blend(top.r, beneath.r), blend(top.g, beneath.g), blend(top.b, beneath.b)};
}

// Renders a frame with the toolbar placed and returns its background pixel right of the buttons.
Pixel toolbar_pixel(Workbench& workbench, const Frame& frame, const std::vector<ControlState>& states) {
    workbench.update(frame, states);
    workbench.place_rail(0, 0, static_cast<float>(frame.height));
    workbench.place_toolbar(240, 0, 660);
    const auto reset = workbench.bounds("reset");
    glViewport(0, 0, frame.width, frame.height);
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(frame.width, frame.height);
    return read_pixel(frame, 880, reset.y + reset.height * .5f);
}

// Loads a theme that an unpacked VS Code extension contributes: the one whose ID is given, or the first. Prints the
// extension's or the file's error and the file's diagnostics.
std::optional<ColorTheme> load_theme_folder(const std::filesystem::path& folder, std::string_view id) {
    const auto extension = read_theme_extension(folder);
    if (!extension.error.empty()) {
        std::fprintf(stderr, "%s\n", extension.error.c_str());
        return std::nullopt;
    }
    const auto found = std::find_if(extension.themes.begin(), extension.themes.end(),
        [&](const ThemeContribution& theme) { return id.empty() || theme.id == id; });
    if (found == extension.themes.end()) {
        std::fprintf(stderr, "The extension contributes no theme with the ID \"%.*s\".\n", int(id.size()), id.data());
        return std::nullopt;
    }
    auto load = load_color_theme(found->file, found->type, found->label);
    for (const auto& diagnostic : load.diagnostics) std::fprintf(stderr, "%s\n", diagnostic.c_str());
    if (!load.theme) std::fprintf(stderr, "%s\n", load.error.c_str());
    return std::move(load.theme);
}

// A theme read from an extension folder recolors the side bar. In --check mode the folder is the test fixture
// extension, or the one --theme names.
void verify_theme_folder(GLFWwindow* window, const std::vector<unsigned char>& font,
        const std::filesystem::path& folder, std::string_view id) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    const Frame frame{900, 600};
    const auto builtin = toolbar_pixel(workbench, frame, states);
    auto loaded = load_theme_folder(folder, id);
    check(loaded.has_value(), "The theme extension folder did not load");
    const auto found = loaded->colors.find("sideBar.background");
    check(found != loaded->colors.end(), "The theme extension's theme has no side bar color");
    const auto side_bar = found->second;
    workbench.set_color_theme(std::make_shared<const ColorTheme>(std::move(*loaded)));
    const auto pixel = toolbar_pixel(workbench, frame, states);
    check(!close_to(builtin, rgb(side_bar)) && close_to(pixel, rgb(side_bar)) &&
        workbench.theme_color("sideBar.background") == side_bar,
        "A theme loaded from an extension folder did not recolor the side bar");
    check_no_messages();
    std::puts("A theme loaded from an extension folder recolored the side bar");
}

// The six classes a theme type sets on a document body, in a fixed order.
std::string theme_classes(Rml::Element* body) {
    std::string classes;
    for (const char* name : {"vs", "vs-dark", "hc-black", "hc-light", "light", "contrast"})
        if (body && body->IsClassSet(name)) classes += (classes.empty() ? "" : " ") + std::string(name);
    return classes;
}

// Retained elements must take the new theme without a reload, so each frame switches the theme on the same
// workbench and reads a toolbar pixel, which draws sideBar.background.
void verify_theme_pixels(Workbench& workbench, const std::vector<ControlState>& states) {
    const auto surface = [&](const Frame& frame, const char* expected, const char* message) {
        const auto pixel = toolbar_pixel(workbench, frame, states);
        const auto color = workbench.theme_color("sideBar.background");
        check(color && *color == *parse_theme_color(expected) && close_to(pixel, rgb(*color)), message);
    };
    Frame frame{900, 600};
    surface(frame, "#191a1b", "The dark toolbar is not Dark 2026's sideBar.background");
    frame.light = true;
    surface(frame, "#fafafd", "Switching to light did not recolor the toolbar with Light 2026");
    frame.contrast = ContrastColors{0x101010, 0xffff00, 0x00ffff, 0x000000, 0x808080};
    surface(frame, "#101010", "Switching to high contrast did not recolor the toolbar with the window color");
    frame.contrast.reset();
    frame.light = false;
    surface(frame, "#191a1b", "Leaving high contrast did not restore Dark 2026");
}

// A loaded theme, customizations and high contrast recolor the live workbench and Quick Pick, and the body classes
// follow the theme type.
void verify_color_themes(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    auto* body = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    // Each pixel is read before the color it is compared with, because a frame can change the theme.
    Frame frame{900, 600};
    auto pixel = toolbar_pixel(workbench, frame, states);
    check(close_to(pixel, rgb(color("sideBar.background"))) && theme_classes(body) == "vs-dark",
        "Dark 2026 did not set vs-dark");
    frame.light = true;
    toolbar_pixel(workbench, frame, states);
    check(theme_classes(body) == "vs light", "Light 2026 did not set vs and light");
    frame.light = false;
    frame.contrast = ContrastColors{0x000000, 0xffffff, 0xffff00, 0x000000, 0xa0a0a0};
    toolbar_pixel(workbench, frame, states);
    check(theme_classes(body) == "hc-black contrast", "Dark contrast colors did not set hc-black and contrast");
    frame.contrast = ContrastColors{0xffffff, 0x000000, 0x0000ff, 0xffffff, 0x606060};
    toolbar_pixel(workbench, frame, states);
    check(theme_classes(body) == "hc-light contrast", "Light contrast colors did not set hc-light and contrast");
    frame.contrast.reset();

    // A theme file is written at check time. The second key is not a registered ID, so it gets no variable.
    const TempDirectory directory{"rmlui_visual_color_theme_"};
    const auto file = directory / "check-color-theme.json";
    std::ofstream(file, std::ios::binary) << R"({"colors": {"sideBar.background": "#123456",)"
        R"( "quickInput.background": "#123456", "check.unregistered": "#ff0000"}})";
    auto loaded = load_color_theme(file, ColorThemeType::Dark, "Check");
    check(loaded.theme.has_value(), "The check theme file did not load");
    const auto theme = std::make_shared<const ColorTheme>(std::move(*loaded.theme));
    workbench.set_color_theme(theme);
    check(close_to(toolbar_pixel(workbench, frame, states), {0x12, 0x34, 0x56}) &&
        color("sideBar.background") == *parse_theme_color("#123456") && theme_classes(body) == "vs-dark",
        "A loaded theme did not recolor the toolbar");
    const auto& sheet = workbench.theme_stylesheet();
    check(sheet.find("--vscode-sideBar-background: #123456ff;") != std::string::npos &&
        sheet.find("--size-row: 25dp;") != std::string::npos && sheet.find("unregistered") == std::string::npos &&
        !workbench.theme_color("check.unregistered"),
        "The theme stylesheet lacks a variable or has an unregistered one");
    check(!workbench.theme_color("nope"), "An unknown color ID has a color");
    workbench.set_color_customizations({{"sideBar.background", parse_theme_color("#654321")}});
    check(close_to(toolbar_pixel(workbench, frame, states), {0x65, 0x43, 0x21}),
        "A customization did not win over the theme");
    // A default customization hides the theme's color, so the registry's dark default applies.
    workbench.set_color_customizations({{"sideBar.background", std::nullopt}});
    check(close_to(toolbar_pixel(workbench, frame, states), {0x25, 0x25, 0x26}),
        "A default customization did not restore the registry default");
    // Contrast colors win over the host theme and customize after the host, so a host customization of an ID they
    // set loses, while one of another ID stays.
    workbench.set_color_customizations({{"sideBar.background", parse_theme_color("#654321")},
        {"badge.foreground", parse_theme_color("#abcdef")}});
    frame.contrast = ContrastColors{0x101010, 0xffff00, 0x00ffff, 0x000000, 0x808080};
    check(close_to(toolbar_pixel(workbench, frame, states), {0x10, 0x10, 0x10}) &&
        theme_classes(body) == "hc-black contrast" && color("badge.foreground") == *parse_theme_color("#abcdef"),
        "Contrast colors did not win over the host theme and its customizations");
    frame.contrast.reset();
    workbench.set_color_customizations({});
    check(close_to(toolbar_pixel(workbench, frame, states), {0x12, 0x34, 0x56}),
        "Leaving contrast lost the host theme");

    // The Quick Pick surface draws quickInput.background and takes a changed theme while it stays open.
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    auto* picker = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
    const auto picker_pixel = [&] {
        workbench.update(frame, states);
        workbench.place_quick_pick({{"alpha", "Alpha", "", ""}}, {0, 0, 900, 600});
        glViewport(0, 0, frame.width, frame.height);
        glClearColor(1, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        workbench.render_quick_pick(frame.width, frame.height);
        const auto field = workbench.quick_pick_bounds();
        return read_pixel(frame, field.x - 4, field.y + field.height * .5f);
    };
    check(close_to(picker_pixel(), {0x12, 0x34, 0x56}) && theme_classes(picker) == "vs-dark",
        "The Quick Pick did not open with the host theme");
    workbench.set_color_theme(nullptr);
    frame.light = true;
    pixel = picker_pixel();
    check(close_to(pixel, rgb(color("quickInput.background"))) && theme_classes(picker) == "vs light",
        "The open Quick Pick did not take Light 2026");
    frame.light = false;
    workbench.close_quick_pick();

    // translucent_colors_blend: Dark 2026's list.hoverBackground is #ffffff14, so a hovered row must blend it over the
    // list's sideBar.background instead of drawing it opaque or dropping it.
    workbench.update(frame, states);
    const CollectionSnapshot list{"blend", "Blend", CollectionState::Ready, {}, {{"a", "Alpha"}, {"b", "Beta"}}};
    workbench.place_collection(list, {300, 200, 300, 200}, "blend");
    const auto row = workbench.bounds(collection_control_id("blend", "b", "blend"));
    check(row.width > 0 && row.height > 0, "The blend collection has no second row");
    const float x = row.x + row.width - 12, y = row.y + row.height * .5f;
    workbench.input({x, y});
    glViewport(0, 0, frame.width, frame.height);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(frame.width, frame.height);
    const auto hover = color("list.hoverBackground");
    check(hover.a < 1 && close_to(read_pixel(frame, x, y), over(hover, color("sideBar.background"))),
        "translucent_colors_blend: a hovered row did not blend list.hoverBackground over sideBar.background");
    workbench.hide_collection("blend");

    // A row class that select_collection_rows() sets after the frame's placements shows in that frame's pixels,
    // because render() updates the workbench's context first.
    workbench.input({-1, -1});
    CollectionSnapshot many{"many", "Many", CollectionState::Ready, {}, {{"a", "Alpha"}, {"b", "Beta"}}};
    many.multiple = true;
    const auto draw_many = [&](std::string_view selected) {
        workbench.update(frame, states);
        workbench.place_collection(many, {300, 200, 300, 200}, "many");
        workbench.select_collection_rows(selected, [selected](std::string_view id) { return id == selected; },
            "many");
        glViewport(0, 0, frame.width, frame.height);
        glClear(GL_COLOR_BUFFER_BIT);
        workbench.render(frame.width, frame.height);
    };
    draw_many("a");
    const auto beta = workbench.bounds(collection_control_id("many", "b", "many"));
    check(beta.width > 0 && beta.height > 0, "The multi-select collection has no second row");
    const auto selected_row = over(color("list.inactiveSelectionBackground"), color("sideBar.background"));
    const float beta_x = beta.x + beta.width - 12, beta_y = beta.y + beta.height * .5f;
    check(!close_to(read_pixel(frame, beta_x, beta_y), selected_row),
        "A row that select_collection_rows() left unselected drew the selection background");
    draw_many("b");
    check(close_to(read_pixel(frame, beta_x, beta_y), selected_row),
        "A row that select_collection_rows() selected after the placements did not draw selected in that frame");
    workbench.hide_collection("many");

    // A high-contrast host theme without contrast colors sets the classes and defines every variable the sheets read.
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::HighContrastDark)));
    pixel = toolbar_pixel(workbench, frame, states);
    check(close_to(pixel, rgb(color("sideBar.background"))) && theme_classes(body) == "hc-black contrast",
        "A high-contrast host theme did not set hc-black and contrast");
    workbench.set_color_theme(nullptr);
    check(close_to(toolbar_pixel(workbench, frame, states), {0x19, 0x1a, 0x1b}) && theme_classes(body) == "vs-dark",
        "Clearing the host theme did not return to Dark 2026");
    check_no_messages();
    std::puts("Color themes, customizations and contrast recolored the live workbench and Quick Pick");
}

// Clears to magenta, renders the workbench and, when it is open, the Quick Pick.
void render_frame(Workbench& workbench, const Frame& frame) {
    glViewport(0, 0, frame.width, frame.height);
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    workbench.render(frame.width, frame.height);
    if (workbench.quick_pick_open()) workbench.render_quick_pick(frame.width, frame.height);
}

// Two editor tabs, the first active.
std::vector<ViewHeaderItem> probe_editor_tabs() {
    return editor_tab_header({{"doc-1", "Main", true, false, true}, {"doc-2", "Notes", false, false, true}}, "More",
        "Close", false);
}

// The pixels of a box within 48 per channel of a color, such as the cores of glyphs drawn in that color.
int pixels_near(const Frame& frame, const Rect& box, const ThemeColor& color) {
    const int x = static_cast<int>(box.x), y = static_cast<int>(box.y);
    const int width = static_cast<int>(box.width), height = static_cast<int>(box.height);
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
    glReadPixels(x, frame.height - y - height, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    const auto target = rgb(color);
    int count = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4)
        count += std::abs(pixels[i] - target[0]) <= 48 && std::abs(pixels[i + 1] - target[1]) <= 48 &&
            std::abs(pixels[i + 2] - target[2]) <= 48;
    return count;
}

// An alert badge draws in activityWarningBadge.*, as VS Code's warning badge does. A theme that leaves
// activityWarningBadge.background undefined, as High Contrast does, shows the activity bar's badge background.
void verify_activity_badges(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    const Frame frame{900, 600};
    workbench.update(frame, {});
    std::vector<ActivityItem> items{{"act-1", "Explorer", "E", true, "3", false}, {"act-2", "Search", "S", true, "!", true}};
    workbench.set_activity(items);
    workbench.place_rail(0, 0, 600);
    const auto expect_activity = [&](bool selected, std::optional<bool> expanded) {
        AccessibilityFrame tree;
        workbench.describe_accessibility(tree);
        const auto find = [&](const char* id) {
            return std::find_if(tree.controls.begin(), tree.controls.end(), [id](const auto& node) { return node.id == id; });
        };
        const auto explorer = find("control/act-1"), search = find("control/act-2");
        check(explorer != tree.controls.end() && search != tree.controls.end() && explorer->selected == selected &&
            !explorer->expanded && search->invokable && search->expanded == expanded &&
            (expanded ? !search->selected && !search->can_collapse && search->role == AccessibleRole::Button :
                search->selected == false && search->role == AccessibleRole::Tab),
            "The rail exposed competing selections or lost the auxiliary destination's visibility");
    };
    expect_activity(true, {});
    check(workbench.focus_control("act-2"), "Could not focus the second activity");
    items[1].expanded = true;
    workbench.set_activity(items);
    expect_activity(true, true);
    items[0].selected = false;
    items[1].expanded = false;
    workbench.set_activity(items);
    expect_activity(false, false);
    items[0].badge = "5";
    workbench.set_activity(items);
    check(workbench.focused_control() == "act-2" && workbench.reload() && workbench.focused_control() == "act-2",
        "Refreshing an activity badge or reloading the document lost the focused destination");
    expect_activity(false, false);
    workbench.clear_focus();
    const auto alert_badge_pixel = [&] {
        render_frame(workbench, frame);
        Rml::ElementList badges;
        Rml::GetContext("rmlui-visual-workbench")->GetDocument(0)->GetElementsByClassName(badges, "activity-badge");
        const auto alert = std::find_if(badges.begin(), badges.end(),
            [](Rml::Element* badge) { return badge->IsClassSet("alert"); });
        check(alert != badges.end(), "The alert activity badge is missing");
        const auto offset = (*alert)->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = (*alert)->GetBox().GetSize(Rml::BoxArea::Border);
        return read_pixel(frame, offset.x + 3, offset.y + size.y * .5f);
    };
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    check(close_to(alert_badge_pixel(), rgb(color("activityWarningBadge.background"))),
        "An alert activity badge does not draw activityWarningBadge.background");
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::HighContrastDark)));
    workbench.set_color_customizations({{"activityBarBadge.background", parse_theme_color("#3a5a7a")}});
    check(!workbench.theme_color("activityWarningBadge.background") &&
        close_to(alert_badge_pixel(), {0x3a, 0x5a, 0x7a}),
        "Without activityWarningBadge.background an alert badge does not draw activityBarBadge.background");
    check_no_messages();
    std::puts("Alert badges drew the warning badge colors");
}

// Give roles distinct colors so a part reading a neighbor's ID can't pass just because a theme happens to match.
void verify_part_colors(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    const char* const parts[] = {"activityBar.background", "activityBar.border", "sideBar.background",
        "sideBarSectionHeader.border", "editor.background", "editorGroupHeader.tabsBackground",
        "panelTitle.activeBorder", "toolbar.hoverBackground", "statusBar.background", "statusBar.border", "statusBarItem.hoverBackground",
        "statusBarItem.activeBackground", "list.inactiveSelectionBackground", "list.hoverBackground",
        "quickInput.background", "quickInputList.focusBackground", "menu.background", "menu.selectionBorder",
        "menu.selectionBackground", "editorWidget.border"};
    ColorCustomizations distinct;
    double step = 0;
    for (const char* id : parts) {
        distinct[id] = ThemeColor{40 + 6 * step, 200 - 5 * step, 70 + 4 * step, 1};
        ++step;
    }
    // Text colors lie outside the range above, so the pixels near one of them are glyphs drawn in it. The section
    // header background is translucent, as its registry default is.
    distinct["descriptionForeground"] = ThemeColor{250, 250, 0, 1};
    distinct["foreground"] = ThemeColor{0, 0, 255, 1};
    distinct["statusBar.foreground"] = ThemeColor{0, 255, 255, 1};
    distinct["statusBarItem.hoverForeground"] = ThemeColor{255, 128, 0, 1};
    distinct["sideBarSectionHeader.background"] = ThemeColor{128, 128, 128, .2};
    distinct["menu.border"] = std::nullopt;
    workbench.set_color_customizations(distinct);
    const Frame frame{900, 600};
    const auto expect = [&](float x, float y, const char* id, const char* message) {
        const auto pixel = read_pixel(frame, x, y);
        const auto color = workbench.theme_color(id);
        check(color && *color == *distinct[id] && close_to(pixel, rgb(*color)), message);
    };

    workbench.update(frame, states);
    workbench.place_rail(0, 0, 600);
    workbench.place_toolbar(240, 0, 660);
    workbench.place_view_header({{ViewHeaderAction::View, "probe", "Probe", 0, true}}, 60, 100, 300, 60, "part-side");
    workbench.place_view_header({{ViewHeaderAction::StackSection, "section", "Section", 0}}, 60, 200, 300, 25,
        "part-section", true);
    workbench.place_view_header(probe_editor_tabs(), 400, 100, 480, 60, "part-editor", true);
    const CollectionSnapshot list{"parts", "Parts", CollectionState::Ready, {}, {{"a", "Alpha"}, {"b", "Beta"}}};
    workbench.place_collection(list, {400, 300, 300, 150}, "parts");
    check(workbench.select_collection_row("a", "parts"), "Row a of the parts collection was not selected");
    workbench.place_status_bar({0, 575, 900, 25}, {"parts/status", "Status Bar", {{"ready", "Ready"}}});
    render_frame(workbench, frame);

    const auto rail = workbench.rail_width();
    expect(20, 300, "activityBar.background", "The activity bar does not draw activityBar.background");
    expect(rail - .5f, 300, "activityBar.border", "The activity bar's edge does not draw activityBar.border");
    const auto side = workbench.view_header_bounds("part-side");
    expect(side.x + side.width - 10, side.y + side.height * .5f, "sideBar.background",
        "A side bar header does not draw sideBar.background");
    const auto section_header = workbench.view_header_bounds("part-section");
    expect(section_header.x + 4, section_header.y + .5f, "sideBarSectionHeader.border",
        "A section header does not draw sideBarSectionHeader.border along its top");
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    check(close_to(read_pixel(frame, section_header.x + section_header.width - 10,
        section_header.y + section_header.height * .5f),
        over(color("sideBarSectionHeader.background"), color("sideBar.background"))),
        "A section header does not draw sideBarSectionHeader.background over sideBar.background");
    // A view sash is invisible at rest, as VS Code's sashes are; the section headers carry the separator.
    workbench.place_view_sashes("part-sash", {{60, 120, 300, 1}});
    render_frame(workbench, frame);
    expect(200, 120.5f, "sideBar.background", "A resting view sash draws a line");
    workbench.place_view_sashes("part-sash", {});
    const auto tab_bounds = [&](ViewHeaderAction action, const char* id) {
        return workbench.bounds(view_mount_control_id("part-editor", view_header_id(action, id)));
    };
    const auto active = tab_bounds(ViewHeaderAction::View, "doc-1");
    const auto inactive = tab_bounds(ViewHeaderAction::View, "doc-2");
    const auto last_close = tab_bounds(ViewHeaderAction::EditorClose, "doc-2");
    check(active.width > 0 && inactive.width > 0 && last_close.width > 0, "The probe editor tabs have no bounds");
    const auto active_close = tab_bounds(ViewHeaderAction::EditorClose, "doc-1");
    for (const auto& box : {active, active_close, inactive, last_close}) {
        expect(box.x + 4, box.y + box.height * .5f, "editorGroupHeader.tabsBackground",
            "A tab or close button draws a fill over its strip");
        expect(box.x + box.width * .5f, box.y + .5f, "editorGroupHeader.tabsBackground",
            "A tab or close button draws a top border");
        expect(box.x + box.width * .5f, box.y + box.height - 1.5f,
            box.x == active.x ? "panelTitle.activeBorder" : "editorGroupHeader.tabsBackground",
            "The selection underline is missing or extends beyond the active label");
    }
    check(pixels_near(frame, active, color("foreground")) > 0 &&
        pixels_near(frame, inactive, color("descriptionForeground")) > 0,
        "Active and inactive tabs do not use the foreground and muted text colors");
    const float strip = last_close.x + last_close.width + 20;
    expect(strip, inactive.y + inactive.height * .5f, "editorGroupHeader.tabsBackground",
        "The editor tab strip does not draw editorGroupHeader.tabsBackground");
    const auto row = workbench.bounds(collection_control_id("parts", "a", "parts"));
    expect(row.x + row.width - 12, row.y + row.height * .5f, "list.inactiveSelectionBackground",
        "A selected row of a list without focus does not draw list.inactiveSelectionBackground");
    expect(550, 430, "sideBar.background", "A collection in a side bar does not draw sideBar.background");
    expect(600, 575.5f, "statusBar.border", "The status bar does not draw statusBar.border along its top");
    expect(600, 590, "statusBar.background", "The status bar does not draw statusBar.background");

    const auto point = [&](const Rect& box) { workbench.input({box.x + box.width * .5f, box.y + box.height * .5f}); };
    point(inactive);
    render_frame(workbench, frame);
    expect(inactive.x + 4, inactive.y + inactive.height * .5f, "toolbar.hoverBackground",
        "A hovered inactive tab does not draw the shared hover color");
    check(pixels_near(frame, inactive, color("foreground")) > 0 &&
        pixels_near(frame, inactive, color("descriptionForeground")) == 0,
        "Hover did not brighten the inactive tab");
    point(active);
    render_frame(workbench, frame);
    expect(active.x + 4, active.y + active.height * .5f, "editorGroupHeader.tabsBackground",
        "Hover gave the selected tab a second highlight");
    point(active_close);
    render_frame(workbench, frame);
    expect(active_close.x + 3, active_close.y + active_close.height * .5f, "toolbar.hoverBackground",
        "Hovering the close action did not highlight its target");
    expect(active.x + 4, active.y + active.height * .5f, "editorGroupHeader.tabsBackground",
        "Hovering the close action highlighted the label too");
    // A hovered status item draws statusBarItem.hoverForeground on statusBarItem.hoverBackground, and a pressed one
    // statusBarItem.activeBackground.
    const auto status_item = workbench.bounds(status_control_id("ready"));
    point(status_item);
    render_frame(workbench, frame);
    expect(status_item.x + 2, status_item.y + status_item.height * .5f, "statusBarItem.hoverBackground",
        "A hovered status item does not draw statusBarItem.hoverBackground");
    check(pixels_near(frame, status_item, color("statusBarItem.hoverForeground")) > 0 &&
        pixels_near(frame, status_item, color("statusBar.foreground")) == 0,
        "A hovered status item does not draw statusBarItem.hoverForeground");
    const float status_x = status_item.x + status_item.width * .5f, status_y = status_item.y + status_item.height * .5f;
    workbench.input({status_x, status_y, 0, true});
    render_frame(workbench, frame);
    expect(status_item.x + 2, status_item.y + status_item.height * .5f, "statusBarItem.activeBackground",
        "A pressed status item does not draw statusBarItem.activeBackground");
    workbench.input({status_x, status_y, 0, false, true});
    workbench.take_status_actions();
    workbench.input({380, 250});

    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}, {"beta", "Beta", "", ""}}, {0, 0, 900, 600});
    render_frame(workbench, frame);
    const auto field = workbench.quick_pick_bounds();
    expect(field.x - 4, field.y + field.height * .5f, "quickInput.background",
        "The Quick Pick does not draw quickInput.background");
    const auto pick = workbench.quick_pick_bounds("alpha");
    expect(pick.x + pick.width - 8, pick.y + pick.height * .5f, "quickInputList.focusBackground",
        "The selected Quick Pick row does not draw quickInputList.focusBackground");
    workbench.close_quick_pick();
    // Pointer and keyboard share the menu fill. Only keyboard selection gets an outline.
    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    const auto menu = workbench.place_view_menu({{"a", "Go", "", ""}, {"b", "Stop", "", ""}}, {800, 10, 20, 20},
        {0, 0, 900, 600});
    render_frame(workbench, frame);
    expect(menu.x + menu.width * .5f, menu.y + 2, "menu.background", "A view menu does not draw menu.background");
    expect(menu.x + menu.width * .5f, menu.y + .5f, "editorWidget.border",
        "Without menu.border a view menu does not draw editorWidget.border");
    const auto item = workbench.quick_pick_bounds("a");
    expect(item.x + item.width - 8, item.y + item.height * .5f, "menu.selectionBackground",
        "A selected menu item does not draw menu.selectionBackground");
    // Moving within the keyboard selection is not a new selection. Entering a different row is.
    const auto outlined = [&](const Rect& row) {
        return close_to(read_pixel(frame, row.x + row.width * .5f, row.y + .5f), rgb(color("menu.selectionBorder")));
    };
    check(!outlined(item), "A menu opened with the pointer outlines its first item");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Down}});
    render_frame(workbench, frame);
    const auto next_item = workbench.quick_pick_bounds("b");
    check(outlined(next_item), "A keyboard-selected menu item does not draw menu.selectionBorder");
    workbench.input_quick_pick({{next_item.x + next_item.width * .5f, next_item.y + next_item.height * .5f}});
    render_frame(workbench, frame);
    check(outlined(next_item), "Pointer movement within a row erased its keyboard focus");
    workbench.input_quick_pick({{item.x + item.width * .5f, item.y + item.height * .5f}});
    render_frame(workbench, frame);
    check(!outlined(next_item) && !outlined(item), "A hover selection kept a keyboard outline");
    workbench.close_quick_pick();
    // VS Code draws a part border that the theme leaves undefined in contrastBorder, in any theme type.
    for (const char* id : {"activityBar.border", "sideBar.border", "statusBar.border"}) distinct[id] = std::nullopt;
    distinct["contrastBorder"] = ThemeColor{250, 0, 250, 1};
    workbench.set_color_customizations(distinct);
    workbench.place_sashes("part-split", {{"split", Orientation::Vertical, {378, 300, 4, 100}, {380, 300, 1, 100}}});
    render_frame(workbench, frame);
    check(!workbench.theme_color("activityBar.border") && !workbench.theme_color("sideBar.border") &&
        !workbench.theme_color("statusBar.border"), "The part borders the check leaves undefined have a color");
    const auto contrast_border = rgb(color("contrastBorder"));
    check(close_to(read_pixel(frame, rail - .5f, 300), contrast_border),
        "Without activityBar.border the activity bar's edge does not draw contrastBorder");
    check(close_to(read_pixel(frame, 380.5f, 350), contrast_border),
        "Without sideBar.border a sash does not draw contrastBorder");
    check(close_to(read_pixel(frame, 600, 575.5f), contrast_border),
        "Without statusBar.border the status bar does not draw contrastBorder along its top");
    workbench.place_sashes("part-split", {});
    check_no_messages();
    std::puts("Each part drew the VS Code color ID of its counterpart");
}

// A layout with a tabbed and a single-view container in each side bar and the panel, and a stacked secondary container.
ViewLayout title_row_views() {
    ViewLayout layout(std::vector<ViewContribution>{});
    layout.add_container("explorer", ViewArea::PrimarySideBar, "Explorer");
    layout.add_view({"files", ViewArea::PrimarySideBar, true, "Files"}, "explorer");
    layout.add_view({"outline", ViewArea::PrimarySideBar, true, "Outline"}, "explorer");
    layout.add_container("finder", ViewArea::PrimarySideBar, "Search");
    layout.add_view({"find", ViewArea::PrimarySideBar, true, "Find"}, "finder");
    layout.add_container("terminal", ViewArea::Panel, "Terminal");
    layout.add_view({"shell", ViewArea::Panel, true, "Shell"}, "terminal");
    layout.add_container("output", ViewArea::Panel, "Output");
    layout.add_view({"log", ViewArea::Panel, true, "Log"}, "output");
    layout.add_view({"trace", ViewArea::Panel, true, "Trace"}, "output");
    layout.add_container("chat", ViewArea::SecondarySideBar, "Chat", {}, true);
    layout.add_view({"ask", ViewArea::SecondarySideBar, true, "Ask"}, "chat");
    layout.add_view({"history", ViewArea::SecondarySideBar, true, "History"}, "chat");
    layout.reveal("files");
    layout.reveal("log");
    layout.reveal("ask");
    return layout;
}

bool has_container_tabs(const std::vector<ViewHeaderItem>& items) {
    return std::any_of(items.begin(), items.end(), [](const auto& item) { return !item.container_tab().empty(); });
}

// Every area has one title row, as VS Code's parts do. A primary side bar shows its containers as icons in place of an
// activity bar on top and names its container otherwise; a panel shows text tabs; the view menu opens as a popup.
void verify_title_row_model() {
    {
        for (const auto area : {ViewArea::Panel, ViewArea::SecondarySideBar}) {
            ViewLayout layout({});
            layout.add_container("Output", area, "Output", {}, true);
            layout.add_view({"Log", area}, "Output");
            ViewHeader header(layout, area);
            const auto& items = header.present();
            check(items.size() == 2 && items.front().container_tab() == "Output" && items.front().selected &&
                items.front().title == "Output" && items.back().id == view_header_id(ViewHeaderAction::Menu, "Log"),
                "sole_stacked_container_has_a_title: missing container tab");
        }
    }
    auto layout = title_row_views();
    ViewHeader primary(layout, ViewArea::PrimarySideBar);
    auto items = primary.present();
    check(!items.empty() && items.front().is_title() && items.front().title == "Explorer" &&
        items.front().id == view_header_id(ViewHeaderAction::Title, "explorer") && !has_container_tabs(items) &&
        std::all_of(items.begin(), items.end(), [](const auto& item) { return item.row == 0 && !item.menu_entry; }),
        "A primary side bar beside the activity bar did not present one row with a Title item and no container tabs");
    check(std::count_if(items.begin(), items.end(), [](const auto& item) { return !item.view_tab().empty(); }) == 2 &&
        items.back().is_menu() && items.back().glyph == "$(more_horiz)",
        "A tabbed container's view tabs and view menu are not in its title row");
    check(!primary.invoke(items.front().id), "The Title item acted as a control");

    layout.set_activity_bar_position(ActivityBarPosition::Top);
    const auto geometry = WorkbenchLayout::compose({0, 0, 900, 600}, {35, 48, 25}, layout, 1);
    check(geometry.activity_bar.width == 0 && geometry.activity_bar.height == 0 && geometry.work_area.y == 35 &&
        geometry.work_area.height == 540, "The activity bar on top still reserves a strip");
    primary.use_container_glyphs([](std::string_view id) {
        return std::string(id == "explorer" ? "$(folder)" : "$(search)");
    });
    items = primary.present();
    std::vector<std::string> icons;
    for (const auto& item : items) if (!item.container_tab().empty()) icons.push_back(item.glyph);
    check(icons == std::vector<std::string>{"$(folder)", "$(search)"} &&
        std::none_of(items.begin(), items.end(), [](const auto& item) { return item.is_title(); }),
        "With the activity bar on top the title row does not hold one icon per container");
    layout.set_activity_bar_position(ActivityBarPosition::Hidden);
    items = primary.present();
    check(!items.empty() && items.front().is_title() && items.front().title == "Explorer" && !has_container_tabs(items),
        "A primary side bar did not name its container under a hidden activity bar, or showed container tabs");
    layout.set_activity_bar_position(ActivityBarPosition::Side);

    ViewHeader panel(layout, ViewArea::Panel);
    items = panel.present();
    check(std::count_if(items.begin(), items.end(), [](const auto& item) { return !item.container_tab().empty(); }) == 2 &&
        std::count_if(items.begin(), items.end(), [](const auto& item) { return !item.view_tab().empty(); }) == 2 &&
        std::all_of(items.begin(), items.end(), [](const auto& item) {
            return item.row == 0 && (item.container_tab().empty() || item.glyph.empty());
        }), "A panel's container and view tabs are not text tabs in one title row");

    ViewLayout lone(std::vector<ViewContribution>{});
    lone.add_container("problems", ViewArea::Panel, "Problems");
    lone.add_view({"problem-list", ViewArea::Panel, true, "Problems"}, "problems");
    lone.add_container("console", ViewArea::Panel, "Console");
    lone.add_view({"console-log", ViewArea::Panel, true, "Console"}, "console");
    lone.reveal("console-log");
    ViewHeader lone_panel(lone, ViewArea::Panel);
    const auto& lone_items = lone_panel.present();
    check(std::count_if(lone_items.begin(), lone_items.end(), [](const auto& item) {
        return !item.view_tab().empty() || !item.container_tab().empty();
    }) == 2, "A panel with two single-view containers does not show exactly two tabs");

    const auto menu = view_header_id(ViewHeaderAction::Menu, "log");
    const auto collapse = view_header_id(ViewHeaderAction::Collapse, "log");
    check(panel.invoke(menu), "The panel's view menu did not open");
    items = panel.present();
    const auto entry = std::find_if(items.begin(), items.end(), [&](const auto& item) { return item.id == collapse; });
    check(entry != items.end() && entry->menu_entry && std::count_if(items.begin(), items.end(),
        [](const auto& item) { return !item.menu_entry; }) == std::count_if(items.begin(), items.end(),
        [](const auto& item) { return item.row == 0; }), "The view menu's entries are not marked for its popup");
    check(panel.invoke(view_header_id(ViewHeaderAction::Later, "log")) &&
        layout.views("output") == std::vector<std::string_view>{"trace", "log"},
        "A view menu entry did not move its view");
    items = panel.present();
    check(std::none_of(items.begin(), items.end(), [](const auto& item) { return item.menu_entry; }),
        "Choosing a view menu entry left the menu open");

    // An editor strip's actions follow its overflow in the tabs' row, blocked with the strip.
    std::vector<ViewHeaderItem> actions;
    actions.emplace_back(ViewHeaderAction::Command, "split", "Split Editor", 0).glyph = "$(add)";
    const auto strip = editor_tab_header({{"doc-1", "Main", true, false, true}}, "More", "Close", true, actions);
    check(strip.size() == 4 && strip[2].is_overflow() && strip[3].is_command() && strip[3].row == strip[0].row &&
        !strip[3].enabled && editor_tab_header({}, "More", "Close", false, actions).empty(),
        "An editor strip's actions do not follow its overflow in its row");
    bool refused = false;
    try {
        editor_tab_header({{"doc-1", "Main", true, false, true}}, "More", "Close", false,
            {ViewHeaderItem(ViewHeaderAction::Menu, "doc-1", "Menu", 1)});
    } catch (const std::invalid_argument&) { refused = true; }
    check(refused, "An editor strip accepted an action that is not a command");
    std::puts("Title rows held a title or one tab per container, view tabs, actions and a menu with popup entries");
}

void verify_title_rows(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    ColorCustomizations distinct;
    double step = 0;
    for (const char* id : {"sideBar.background", "panel.background", "panelTitle.activeBorder",
             "sideBarSectionHeader.border", "editorGroupHeader.tabsBackground", "tab.border"}) {
        distinct[id] = ThemeColor{40 + 12 * step, 200 - 10 * step, 70 + 8 * step, 1};
        ++step;
    }
    distinct["sideBarSectionHeader.background"] = ThemeColor{128, 128, 128, .2};
    workbench.set_color_customizations(distinct);
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    const auto expect = [&](const Frame& frame, float x, float y, const char* id, const char* message) {
        check(close_to(read_pixel(frame, x, y), rgb(color(id))), message);
    };
    const Frame frame{900, 600};
    workbench.update(frame, states);
    auto layout = title_row_views();
    ViewHeader primary(layout, ViewArea::PrimarySideBar);
    const auto control = [](const char* mount, ViewHeaderAction action, std::string_view target) {
        return view_mount_control_id(mount, view_header_id(action, target));
    };
    const auto place_primary = [&] {
        return workbench.place_view_header(primary.present(), 60, 40, 300, 400, "primary", true,
            ViewArea::PrimarySideBar);
    };
    auto* document = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    const auto metric = [&](const char* name) { return design_metric(*document, name) * frame.scale; };
    const float header_height = metric("--size-view-header"), control_size = metric("--size-control");
    const float inset = metric("--space-3"), gap = metric("--space-2");
    const auto icon_target = [&](Rect box) { return box.width == control_size && box.height == control_size; };
    check(place_primary() == header_height, "The primary side bar does not occupy one view header row");
    const auto primary_row = workbench.view_header_bounds("primary");
    const auto title = workbench.bounds(control("primary", ViewHeaderAction::Title, "explorer"));
    const auto more = workbench.bounds(control("primary", ViewHeaderAction::Menu, "files"));
    auto* label = document->GetElementById(control("primary", ViewHeaderAction::Title, "explorer"));
    check(label && title.width > 0 && title.height == header_height &&
        std::abs(label->GetAbsoluteOffset(Rml::BoxArea::Content).x - primary_row.x - inset - gap) < 1 &&
        icon_target(more) && std::abs(primary_row.x + primary_row.width - more.x - more.width - inset) < 1 &&
        std::abs(more.y + more.height * .5f - primary_row.y - header_height * .5f) < 1,
        "The side bar title inset or its trailing menu target is misaligned");

    // A container marks selection only when it stands in for the selected view.
    const float border = metric("--border-width"), indicator = metric("--border-indicator");
    const float tab_inset = metric("--space-tab-inset");
    const auto check_indicator = [&](Rect box, const char* surface, bool marked = true) {
        check(box.width > 2 * tab_inset && box.height == header_height, "The tab is missing or does not fill its row");
        const float center = box.x + box.width * .5f, bottom = box.y + box.height - border;
        for (float offset = .5f; offset < indicator; ++offset) {
            expect(frame, center, bottom - offset, marked ? "panelTitle.activeBorder" : surface,
                marked ? "The selected tab has no full underline" : "A second tab draws a selection underline");
            expect(frame, box.x + tab_inset * .5f, bottom - offset, surface, "The underline starts at the left edge");
            expect(frame, box.x + box.width - tab_inset * .5f, bottom - offset, surface, "The underline reaches the right edge");
        }
        expect(frame, center, bottom - indicator - .5f, surface, "The selection mark is too thick");
        expect(frame, center, box.y + .5f, surface, "The tab draws a top border");
    };
    layout.set_activity_bar_position(ActivityBarPosition::Top);
    primary.use_container_glyphs([](std::string_view id) {
        return std::string(id == "explorer" ? "$(folder)" : "$(search)");
    });
    layout.reveal("find");
    check(place_primary() == header_height, "Container icons changed the title row height");
    for (const char* id : {"explorer", "finder"}) {
        auto* tab = document->GetElementById(control("primary", ViewHeaderAction::Container, id));
        Rml::ElementList icons;
        if (tab) tab->GetElementsByClassName(icons, "icon");
        check(tab && icons.size() == 1 && icons.front()->GetBox().GetSize().x == metric("--size-icon-s") &&
            tab->GetAttribute<Rml::String>("aria-label", "") != "", "A container tab lacks a small icon or name");
    }
    render_frame(workbench, frame);
    check_indicator(workbench.bounds(control("primary", ViewHeaderAction::Container, "finder")), "sideBar.background");
    check_indicator(workbench.bounds(control("primary", ViewHeaderAction::Container, "explorer")), "sideBar.background", false);
    layout.reveal("files");
    layout.set_activity_bar_position(ActivityBarPosition::Side);
    place_primary();

    // Panel tabs are text with an inset underline and no fill, on panel.background.
    ViewHeader panel(layout, ViewArea::Panel);
    const auto place_panel = [&] {
        return workbench.place_view_header(panel.present(), 400, 300, 480, 200, "panel", true, ViewArea::Panel);
    };
    check(place_panel() == header_height, "The panel does not occupy one view header row");
    render_frame(workbench, frame);
    const auto selected = workbench.bounds(control("panel", ViewHeaderAction::View, "log"));
    const auto row = workbench.view_header_bounds("panel");
    check_indicator(selected, "panel.background");
    check_indicator(workbench.bounds(control("panel", ViewHeaderAction::Container, "output")), "panel.background", false);
    expect(frame, selected.x + 4, selected.y + selected.height * .5f, "panel.background",
        "The selected panel tab draws a fill");
    expect(frame, row.x + row.width * .6f, row.y + 3, "panel.background", "A panel title row does not draw panel.background");

    // The view menu opens as a popup under its button; its entries never join the row.
    const auto menu = view_header_id(ViewHeaderAction::Menu, "log");
    const auto collapse = view_header_id(ViewHeaderAction::Collapse, "log");
    check(panel.invoke(menu) && place_panel() == header_height && workbench.quick_pick_open(),
        "Opening the view menu did not open a popup");
    const auto entry = workbench.quick_pick_bounds(collapse);
    const auto button = workbench.bounds(view_mount_control_id("panel", menu));
    check(entry.height > 0 && entry.y >= button.y + button.height && workbench.bounds(view_mount_control_id("panel",
        collapse)).width == 0 && workbench.quick_pick_bounds().width == 0,
        "The view menu's options are not in a popup under its button");
    check(!workbench.take_quick_pick_result(), "The host received the view menu's result");
    workbench.input_quick_pick({{entry.x + entry.width * .5f, entry.y + entry.height * .5f, 0, true}});
    workbench.input_quick_pick({{entry.x + entry.width * .5f, entry.y + entry.height * .5f, 0, false, true}});
    auto commands = workbench.take_view_commands("panel");
    check(commands == std::vector<std::string>{collapse} && !workbench.quick_pick_open() && panel.invoke(collapse) &&
        layout.view_collapsed("log"), "A view menu entry did not reach the header's dispatch");
    place_panel();
    check(!workbench.quick_pick_open(), "The view menu reopened after its choice");
    check(panel.invoke(menu) && place_panel() > 0 && workbench.quick_pick_open(), "The view menu did not reopen");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    commands = workbench.take_view_commands("panel");
    check(commands == std::vector<std::string>{menu} && panel.invoke(menu) && place_panel() > 0 &&
        !workbench.quick_pick_open(), "Dismissing the view menu did not close it");
    // One menu at a time: a header whose menu cannot open asks its host once to close it.
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    check(panel.invoke(menu), "The view menu did not toggle");
    place_panel();
    place_panel();
    check(workbench.take_view_commands("panel") == std::vector<std::string>{menu}, "A blocked view menu stayed open");
    workbench.close_quick_pick();
    check(panel.invoke(menu), "The blocked view menu did not close");
    layout.set_view_collapsed("log", false);
    // A menu that lost the Quick Pick to another picker, on a header the host no longer places, does not keep the
    // other headers' menus closed. Its header still asks its host once to close it.
    place_panel();
    check(panel.invoke(menu) && place_panel() > 0 && workbench.quick_pick_open(), "The panel's view menu did not open");
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.close_quick_pick();
    const auto primary_menu = view_header_id(ViewHeaderAction::Menu, "files");
    check(primary.invoke(primary_menu) && place_primary() > 0 && workbench.quick_pick_open(),
        "A stale view menu on a header that is no longer placed blocked another header's menu");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    check(workbench.take_view_commands("primary") == std::vector<std::string>{primary_menu} &&
        primary.invoke(primary_menu) && workbench.take_view_commands("panel") == std::vector<std::string>{menu} &&
        panel.invoke(menu), "The stale and the dismissed view menus did not ask their hosts to close them");
    place_primary();
    place_panel();
    check(!workbench.quick_pick_open(), "A closed view menu reopened");

    // A stack's headers use one list row with a chevron twisty. The first draws no line above it; the others draw
    // sideBarSectionHeader.border across their whole header, order buttons included.
    ViewStack stack(layout, "chat");
    const auto sections = stack.present(workbench, {60, 440, 300, 150}, 1);
    check(sections.size() == 2, "The stack presented the wrong sections");
    for (const auto& section : sections) {
        auto* twisty = document->GetElementById(view_mount_control_id(section.mount,
            view_header_id(ViewHeaderAction::StackSection, section.view)));
        Rml::ElementList icons;
        if (twisty) twisty->GetElementsByClassName(icons, "icon");
        check(workbench.view_header_bounds(section.mount).height == section.header.height &&
            section.header.height == metric("--size-divided-row") && icons.size() == 1,
            "A section header does not occupy one row with a chevron icon");
    }
    render_frame(workbench, frame);
    const auto first = sections[0].header, second = sections[1].header;
    check(close_to(read_pixel(frame, first.x + first.width - 2, first.y + .5f),
        over(color("sideBarSectionHeader.background"), color("sideBar.background"))),
        "The first section draws a line above it");
    expect(frame, second.x + second.width - 2, second.y + .5f, "sideBarSectionHeader.border",
        "A section's line does not span its order buttons");

    // Only the selected label draws an underline, not the overflow, spacer or actions.
    workbench.place_view_header(probe_editor_tabs(), 400, 100, 130, 60, "strip", true);
    render_frame(workbench, frame);
    const auto overflow = workbench.bounds(view_mount_control_id("strip", view_header_id(ViewHeaderAction::Overflow, {})));
    check(overflow.width > 0, "The narrow editor strip shows no More button");
    expect(frame, overflow.x + overflow.width * .5f, overflow.y + overflow.height - .5f,
        "editorGroupHeader.tabsBackground", "The overflow adds a second line to the strip");

    // Actions keep their hit targets and stay at the strip's end while tabs move to the overflow.
    const auto place_actions = [&](float width) {
        std::vector<ViewHeaderItem> actions;
        actions.emplace_back(ViewHeaderAction::Command, "split", "Split Editor", 0).glyph = "$(add)";
        actions.emplace_back(ViewHeaderAction::Command, "more", "More Actions", 0).glyph = "$(more_horiz)";
        actions.emplace_back(ViewHeaderAction::Command, "close", "Close Group", 0).glyph = "$(close)";
        workbench.place_view_header(editor_tab_header({{"doc-1", "Main", true, false, true},
            {"doc-2", "Notes", false, false, true}}, "More", "Close", false, std::move(actions)), 400, 100, width, 60,
            "strip", true);
    };
    place_actions(480);
    render_frame(workbench, frame);
    const auto strip = workbench.view_header_bounds("strip");
    const auto split = workbench.bounds(control("strip", ViewHeaderAction::Command, "split"));
    const auto actions_more = workbench.bounds(control("strip", ViewHeaderAction::Command, "more"));
    const auto actions_last = workbench.bounds(control("strip", ViewHeaderAction::Command, "close"));
    auto* split_button = document->GetElementById(control("strip", ViewHeaderAction::Command, "split"));
    check(split_button && split_button->IsClassSet("has-icon") &&
        split_button->GetAttribute<Rml::String>("aria-label", "") == "Split Editor" &&
        icon_target(split) && icon_target(actions_more) && icon_target(actions_last) &&
        actions_more.x - split.x - split.width == gap && actions_last.x - actions_more.x - actions_more.width == gap &&
        std::abs(strip.x + strip.width - actions_last.x - actions_last.width - inset) < 1 &&
        split.y > strip.y && split.y + split.height < strip.y + strip.height,
        "An editor strip's icon actions lost their square targets, spacing or trailing inset");
    check_indicator(workbench.bounds(control("strip", ViewHeaderAction::View, "doc-1")), "editorGroupHeader.tabsBackground");
    expect(frame, split.x + split.width * .5f, strip.y + strip.height - .5f, "editorGroupHeader.tabsBackground",
        "An underline extends under editor actions");
    expect(frame, strip.x + strip.width - 4, strip.y + strip.height - .5f, "editorGroupHeader.tabsBackground",
        "An underline extends to the strip's end");
    workbench.input({split.x + split.width * .5f, split.y + split.height * .5f});
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, split.x + split.width * .5f, split.y + 2),
        over(color("toolbar.hoverBackground"), color("editorGroupHeader.tabsBackground"))),
        "A hovered editor action does not draw toolbar.hoverBackground");
    workbench.input({10, 590});
    place_actions(200);
    check(icon_target(workbench.bounds(control("strip", ViewHeaderAction::Command, "split"))) &&
        icon_target(workbench.bounds(control("strip", ViewHeaderAction::Command, "close"))) &&
        workbench.bounds(control("strip", ViewHeaderAction::View, "doc-2")).width == 0 &&
        workbench.bounds(control("strip", ViewHeaderAction::Overflow, {})).width > 0,
        "A narrow editor strip hid its actions before its tabs");

    // Leave room for the overflow and just one action. The others follow the tabs in the menu.
    place_actions(inset + overflow.width + 1.5f * (control_size + gap));
    const auto overflow_id = control("strip", ViewHeaderAction::Overflow, {});
    const auto action_hidden = [&](const char* id) {
        return workbench.bounds(control("strip", ViewHeaderAction::Command, id)).width == 0;
    };
    check(!action_hidden("split") && action_hidden("more") && action_hidden("close") &&
        workbench.bounds(control("strip", ViewHeaderAction::View, "doc-1")).width == 0 &&
        workbench.bounds(overflow_id).width > 0, "The strip did not keep its overflow and first action");
    const auto open_overflow = [&] {
        check(workbench.take_view_commands("strip") == std::vector<std::string>{
            view_header_id(ViewHeaderAction::Overflow, {})} && workbench.open_view_header_overflow("strip") &&
            workbench.quick_pick_open(), "The editor strip's overflow did not open its menu");
    };
    check(workbench.focus_control(overflow_id), "The editor strip's overflow cannot take focus");
    Input enter;
    enter.enter = true;
    workbench.input(enter);
    open_overflow();
    auto* picker = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0);
    Rml::ElementList checks, first_row_checks;
    picker->GetElementsByClassName(checks, "icon");
    if (auto* first = picker->GetElementById("quick-pick-row-0"))
        first->GetElementsByClassName(first_row_checks, "icon");
    const auto menu_row = [&](const char* id, QuickPickPart part = QuickPickPart::Row) {
        return workbench.quick_pick_bounds(view_header_id(ViewHeaderAction::Command, id), part);
    };
    // The selected tab hides together with its close button, which therefore leads the actions.
    const auto close_tab = view_header_id(ViewHeaderAction::EditorClose, "doc-1");
    check(workbench.quick_pick_bounds(view_header_id(ViewHeaderAction::View, "doc-1")).height > 0 &&
        checks.size() == 1 && first_row_checks.size() == 1 && workbench.quick_pick_bounds(close_tab).y >
        workbench.quick_pick_bounds(view_header_id(ViewHeaderAction::View, "doc-2")).y &&
        workbench.quick_pick_bounds(close_tab, QuickPickPart::Separator).height > 0 &&
        menu_row("more").y > workbench.quick_pick_bounds(close_tab).y && menu_row("close").height > 0 &&
        menu_row("split").height == 0,
        "The overflow menu does not list the hidden tabs, the selected one checked, its Close and the hidden actions");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::End, QuickPickKey::Accept}});
    check(workbench.take_view_commands("strip") == std::vector<std::string>{
        view_header_id(ViewHeaderAction::Command, "close")} && !workbench.quick_pick_open() &&
        workbench.focused_control() == overflow_id, "A hidden action chosen by keyboard did not report its own ID");
    const auto more_button = workbench.bounds(overflow_id);
    workbench.input({more_button.x + 5, more_button.y + 5, 0, true});
    workbench.input({more_button.x + 5, more_button.y + 5, 0, false, true});
    open_overflow();
    const auto more_entry = menu_row("more");
    workbench.input_quick_pick({{more_entry.x + 5, more_entry.y + more_entry.height * .5f, 0, true}});
    workbench.input_quick_pick({{more_entry.x + 5, more_entry.y + more_entry.height * .5f, 0, false, true}});
    check(workbench.take_view_commands("strip") == std::vector<std::string>{
        view_header_id(ViewHeaderAction::Command, "more")} && !workbench.quick_pick_open(),
        "A hidden action chosen by pointer did not report its own ID");
    workbench.input({10, 590});
    workbench.hide_view_header("strip");

    // A single-view container's tab stands for its view: dragging it onto another container moves the view.
    ViewLayout lone(std::vector<ViewContribution>{});
    lone.add_container("problems", ViewArea::Panel, "Problems");
    lone.add_view({"problem-list", ViewArea::Panel, true, "Problems"}, "problems");
    lone.add_container("console", ViewArea::Panel, "Console");
    lone.add_view({"console-log", ViewArea::Panel, true, "Console"}, "console");
    lone.reveal("console-log");
    ViewHeader lone_panel(lone, ViewArea::Panel);
    const auto place_lone = [&] {
        workbench.place_view_header(lone_panel.present(), 400, 300, 480, 200, "panel", true, ViewArea::Panel);
    };
    place_lone();
    const auto from = workbench.bounds(control("panel", ViewHeaderAction::Container, "console"));
    const auto onto = workbench.bounds(control("panel", ViewHeaderAction::Container, "problems"));
    check(from.width > 0 && onto.width > 0 && workbench.bounds(control("panel", ViewHeaderAction::View,
        "console-log")).width == 0, "The single-view containers' tabs are missing or doubled");
    workbench.input({from.x + from.width * .5f, from.y + from.height * .5f, 0, true}, &lone);
    workbench.input({onto.x + onto.width * .5f, onto.y + onto.height * .5f}, &lone);
    check(workbench.view_drag_active(), "Dragging a single-view container's tab did not drag its view");
    workbench.input({onto.x + onto.width * .5f, onto.y + onto.height * .5f, 0, false, true}, &lone);
    const auto placement = workbench.take_view_placement();
    check(placement && placement->view == "console-log" && lone.place_view(*placement) &&
        lone.container("console-log") == "problems", "Dragging a single-view container's tab did not move its view");
    workbench.take_view_commands("panel");
    workbench.input({10, 590});

    // The moved view now shares the container, so its selected child owns the accent and keyboard focus.
    const auto selected_id = control("panel", ViewHeaderAction::View, "problem-list");
    // The first view tab's left edge holds the short line that divides it from the container tabs. A box around the
    // tab would also draw above that line and on the right edge.
    const auto check_unboxed = [&](const char* message) {
        place_lone();
        render_frame(workbench, frame);
        const auto tab = workbench.bounds(selected_id);
        check(tab.width > 0, "The selected panel tab is missing");
        const float middle = tab.y + tab.height * .5f;
        expect(frame, tab.x + .5f, middle, "tab.border", "No line divides a panel's container tabs from its view tabs");
        expect(frame, tab.x + .5f, tab.y + 2.5f, "panel.background", message);
        expect(frame, tab.x + tab.width - .5f, middle, "panel.background", message);
        return tab;
    };
    lone.add_container("terminal", ViewArea::Panel, "Terminal");
    lone.add_view({"terminal-only", ViewArea::Panel, true, "Terminal"}, "terminal");
    lone.reveal("problem-list");
    const auto plain = check_unboxed("A selected panel tab draws a visible border");
    workbench.set_color_customizations({});
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::HighContrastDark)));
    const auto contrast = check_unboxed("A selected panel tab under high contrast gained a box");
    check(contrast.width == plain.width && contrast.height == plain.height,
        "A selected panel tab under high contrast changed size");
    check_indicator(contrast, "panel.background");
    check(workbench.focus_control(selected_id), "The selected panel tab could not take focus");
    workbench.update(frame, states);
    render_frame(workbench, frame);
    expect(frame, contrast.x + indicator - .5f, contrast.y + contrast.height * .5f, "focusBorder",
        "High contrast keyboard focus did not outline the selected panel tab");
    workbench.clear_focus();
    workbench.set_color_theme(nullptr);
    workbench.hide_view_header("panel");
    check_no_messages();
    std::puts("Title rows, flat tabs, section headers and view menu popup passed");
}

// A title row too narrow for its tabs keeps every container and view reachable: the view menu lists the omitted tabs
// first, so a keyboard or pointer user can still select each one. The Menu button always stays inside the row.
void verify_narrow_title_rows(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    workbench.update(Frame{900, 600}, states);
    ViewLayout layout(std::vector<ViewContribution>{});
    for (const char* id : {"files", "search", "debug"}) {
        layout.add_container(id, ViewArea::PrimarySideBar, std::string(id) + " container");
        layout.add_view({std::string(id) + "-view", ViewArea::PrimarySideBar, true, std::string(id) + " view"}, id);
    }
    layout.add_container("tabs", ViewArea::Panel, "Tabs");
    for (const char* id : {"one", "two", "three", "four"})
        layout.add_view({id, ViewArea::Panel, true, std::string("Panel view ") + id}, "tabs");
    layout.reveal("files-view");
    layout.reveal("one");
    layout.set_activity_bar_position(ActivityBarPosition::Top);
    ViewHeader primary(layout, ViewArea::PrimarySideBar), panel(layout, ViewArea::Panel);
    primary.use_container_glyphs([](std::string_view id) {
        return std::string(id == "files" ? "$(folder)" : id == "search" ? "$(search)" : "$(bug_report)");
    });
    struct Region { ViewHeader& header; const char* mount; ViewArea area; float y, width; };
    // Each step selects one container or view through its tab when the tab shows, and through the menu otherwise.
    const auto reach = [&](const Region& region, std::string_view item, bool keyboard) {
        const auto place = [&] {
            workbench.place_view_header(region.header.present(), 40, region.y, region.width, 300, region.mount, true,
                region.area);
        };
        const auto dispatch = [&] {
            for (const auto& command : workbench.take_view_commands(region.mount)) region.header.invoke(command);
            place();
        };
        const auto press = [&](const std::string& control) {
            if (keyboard) {
                check(workbench.focus_control(control), "A title row control took no keyboard focus");
                Input enter;
                enter.enter = true;
                workbench.input(enter);
            } else {
                const auto box = workbench.bounds(control);
                workbench.input({box.x + box.width * .5f, box.y + box.height * .5f, 0, true});
                workbench.input({box.x + box.width * .5f, box.y + box.height * .5f, 0, false, true});
            }
            dispatch();
        };
        place();
        const auto control = view_mount_control_id(region.mount, std::string(item));
        if (workbench.bounds(control).width > 0) return press(control);
        // The menu lists the omitted container tabs, then the omitted view tabs, before its own entries.
        std::vector<std::string> omitted;
        for (const bool containers : {true, false})
            for (const auto& entry : region.header.items())
                if ((containers ? !entry.container_tab().empty() : !entry.view_tab().empty()) &&
                        workbench.bounds(view_mount_control_id(region.mount, entry.id)).width == 0)
                    omitted.push_back(entry.id);
        const auto menu = std::find_if(region.header.items().begin(), region.header.items().end(),
            [](const auto& entry) { return entry.is_menu(); });
        check(menu != region.header.items().end(), "The title row has no view menu");
        const auto menu_control = view_mount_control_id(region.mount, menu->id);
        const auto row = workbench.view_header_bounds(region.mount), button = workbench.bounds(menu_control);
        check(button.width > 0 && button.x + button.width <= row.x + row.width + .5f, "The view menu left its row");
        press(menu_control);
        const auto entry = workbench.quick_pick_bounds(item);
        check(workbench.quick_pick_open() && entry.height > 0, "An omitted tab is missing from the view menu");
        if (keyboard) {
            const auto at = std::find(omitted.begin(), omitted.end(), item);
            std::vector<QuickPickKey> keys(static_cast<std::size_t>(at - omitted.begin()), QuickPickKey::Down);
            keys.push_back(QuickPickKey::Accept);
            workbench.input_quick_pick({{}, {}, keys});
        } else {
            workbench.input_quick_pick({{entry.x + entry.width * .5f, entry.y + entry.height * .5f, 0, true}});
            workbench.input_quick_pick({{entry.x + entry.width * .5f, entry.y + entry.height * .5f, 0, false, true}});
        }
        dispatch();
        check(!workbench.quick_pick_open(), "Choosing an omitted tab left the view menu open");
    };
    const Region top{primary, "primary", ViewArea::PrimarySideBar, 40, 80};
    const Region tabs{panel, "panel", ViewArea::Panel, 200, 200};
    for (const bool keyboard : {true, false}) {
        for (const char* id : {"debug", "search", "files"}) {
            reach(top, view_header_id(ViewHeaderAction::Container, id), keyboard);
            check(layout.selected_container(ViewArea::PrimarySideBar) == id,
                "A container in a narrow title row is unreachable");
        }
        for (const char* id : {"four", "two", "three", "one"}) {
            reach(tabs, view_header_id(ViewHeaderAction::View, id), keyboard);
            check(layout.selected(ViewArea::Panel) == id, "A view tab in a narrow title row is unreachable");
        }
    }
    // The menu lists the omitted tabs apart from its own entries, and checks the selected one.
    workbench.place_view_header(panel.present(), 40, 200, 200, 300, "panel", true, ViewArea::Panel);
    check(panel.invoke(view_header_id(ViewHeaderAction::Menu, "one")), "The panel's view menu did not open");
    workbench.place_view_header(panel.present(), 40, 200, 200, 300, "panel", true, ViewArea::Panel);
    check(workbench.quick_pick_bounds(view_header_id(ViewHeaderAction::Collapse, "one"), QuickPickPart::Separator)
        .height > 0, "The view menu does not separate the omitted tabs from its entries");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    for (const auto& command : workbench.take_view_commands("panel")) panel.invoke(command);

    // A host that keeps compact = false gets the same fitted row: the menu stays inside it.
    workbench.place_view_header(panel.present(), 40, 400, 200, 300, "loose", false, ViewArea::Panel);
    const auto loose = workbench.view_header_bounds("loose");
    const auto loose_menu = workbench.bounds(view_mount_control_id("loose",
        view_header_id(ViewHeaderAction::Menu, "one")));
    const auto fitted = workbench.view_header_bounds("panel");
    check(fitted.height > 0 && loose.height == fitted.height && loose_menu.width > 0 &&
        loose_menu.x + loose_menu.width <= loose.x + loose.width + .5f,
        "A non-compact title row pushed its view menu out of the row");
    check_no_messages();
    std::puts("Narrow title rows kept every container and view reachable by keyboard and pointer through the view menu");
}

// High-contrast themes outline the selected item in contrastActiveBorder instead of filling it, as VS Code's do. A
// foreground they leave undefined takes the color its part inherits in VS Code, never #00000000. Contrast colors fill
// the Quick Pick's selected row with the highlight, so its highlight-text label stays legible.
void verify_contrast_outlines(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::HighContrastDark)));
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    Frame frame{900, 600};
    workbench.update(frame, states);
    workbench.place_rail(0, 0, 600);
    const CollectionSnapshot list{"outline", "Outline", CollectionState::Ready, {}, {{"a", "Alpha"}, {"b", "Beta"}}};
    workbench.place_collection(list, {400, 300, 300, 150}, "outline");
    check(workbench.select_collection_row("a", "outline"), "Row a of the outline collection was not selected");
    workbench.place_view_header(probe_editor_tabs(), 400, 100, 480, 60, "outline-editor", true);
    render_frame(workbench, frame);
    const auto outline = rgb(color("contrastActiveBorder"));
    const auto row = workbench.bounds(collection_control_id("outline", "a", "outline"));
    check(close_to(read_pixel(frame, row.x + row.width * .5f, row.y + .5f), outline),
        "A selected row under a high-contrast theme has no contrastActiveBorder outline");
    check(!workbench.theme_color("list.activeSelectionBackground") &&
        close_to(read_pixel(frame, row.x + row.width - 12, row.y + row.height * .5f), rgb(color("sideBar.background"))),
        "A high-contrast selection drew a fill where the theme defines none");
    const auto tab = workbench.bounds(view_mount_control_id("outline-editor",
        view_header_id(ViewHeaderAction::View, "doc-1")));
    check(close_to(read_pixel(frame, tab.x + tab.width * .5f, tab.y + tab.height - 1.5f), rgb(color("panelTitle.activeBorder"))),
        "The selected high-contrast editor tab lost its accent underline");
    const auto close = workbench.bounds(view_mount_control_id("outline-editor",
        view_header_id(ViewHeaderAction::EditorClose, "doc-1")));
    const auto strip = rgb(color("editor.background"));
    check(close_to(read_pixel(frame, tab.x + 4, tab.y + .5f), strip) &&
        close_to(read_pixel(frame, close.x + close.width - .5f, close.y + close.height * .5f), strip),
        "High contrast drew a selected box across the editor label and close action");
    // Keyboard focus draws twice as wide as the selection outline, since high contrast gives both the same color.
    check(workbench.focus_collection("outline"), "The outline collection did not take focus");
    Input next;
    next.collection_navigation = CollectionNavigation::Next;
    workbench.input(next);
    render_frame(workbench, frame);
    const auto focused = workbench.bounds(collection_control_id("outline", "b", "outline"));
    const auto focus_edge = read_pixel(frame, focused.x + focused.width * .5f, focused.y + 1.5f);
    check(close_to(focus_edge, rgb(color("list.focusOutline"))) &&
        close_to(read_pixel(frame, row.x + row.width * .5f, row.y + 1.5f), rgb(color("sideBar.background"))),
        "A focused row under a high-contrast theme looks like a selected one");
    workbench.clear_focus();
    // A pressed status item keeps its hover fill under high contrast, as in VS Code.
    workbench.place_status_bar({0, 575, 900, 25}, {"outline/status", "Status Bar", {{"ready", "Ready"}}});
    const auto status_item = workbench.bounds(status_control_id("ready"));
    const float status_x = status_item.x + status_item.width * .5f, status_y = status_item.y + status_item.height * .5f;
    workbench.input({status_x, status_y});
    workbench.input({status_x, status_y, 0, true});
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, status_item.x + 2, status_y),
        over(color("statusBarItem.hoverBackground"), color("editor.background"))),
        "A pressed status item under a high-contrast theme drew statusBarItem.activeBackground");
    workbench.input({status_x, status_y, 0, false, true});
    workbench.take_status_actions();
    workbench.place_status_bar({}, {});
    const auto declares = [&](const char* declaration) {
        return workbench.theme_stylesheet().find(declaration) != std::string::npos;
    };
    check(!workbench.theme_color("sideBar.foreground") &&
        declares("--vscode-sideBar-foreground: var(--vscode-foreground);") &&
        declares("--vscode-sideBarSectionHeader-foreground: var(--vscode-sideBar-foreground);") &&
        declares("--vscode-list-activeSelectionForeground: var(--vscode-foreground);"),
        "A foreground the theme leaves undefined is transparent instead of inherited");

    workbench.set_color_theme(nullptr);
    frame.contrast = ContrastColors{0x000000, 0xffffff, 0x00ffff, 0x000000, 0xa0a0a0};
    workbench.update(frame, states);
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}, {"beta", "Beta", "", ""}}, {0, 0, 900, 600});
    render_frame(workbench, frame);
    const auto pick = workbench.quick_pick_bounds("alpha");
    check(close_to(read_pixel(frame, pick.x + pick.width - 8, pick.y + pick.height * .5f), {0x00, 0xff, 0xff}),
        "Contrast colors did not fill the selected Quick Pick row with the highlight");
    workbench.close_quick_pick();
    check_no_messages();
    std::puts("High contrast outlined selections and kept undefined foregrounds visible");
}

// Exercise alpha blending independently for keyboard focus and the selection underline.
void verify_states(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    std::vector<ControlState> states(options.controls.size());
    states[0].selected = true;
    Workbench workbench(window, std::move(options));
    ColorCustomizations distinct;
    double step = 0;
    for (const char* id : {"activityBar.background", "activityBar.activeBorder", "sideBar.background",
            "editor.background", "list.activeSelectionBackground", "list.inactiveSelectionBackground",
            "list.focusOutline", "list.hoverBackground", "quickInput.background", "quickInputList.focusBackground",
            "menu.background", "editorGroupHeader.tabsBackground", "statusBar.background",
            "statusBarItem.hoverBackground", "notificationsWarningIcon.foreground", "list.focusBackground",
            "list.focusAndSelectionOutline", "menu.selectionBackground"}) {
        distinct[id] = ThemeColor{30 + 12 * step, 220 - 11 * step, 60 + 9 * step, 1};
        ++step;
    }
    // A text color outside the range above, so the pixels near it are glyphs drawn in it.
    distinct["list.inactiveSelectionForeground"] = ThemeColor{255, 255, 0, 1};
    distinct["panelTitle.activeBorder"] = ThemeColor{15, 190, 230, .7};
    workbench.set_color_customizations(distinct);
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        check(found.has_value(), "A registered color the check reads has no value");
        return *found;
    };
    const Frame frame{900, 600};
    const auto pixel = [&](float x, float y) { return read_pixel(frame, x, y); };
    const auto is = [&](const Pixel& value, const char* id) { return close_to(value, rgb(color(id))); };
    const auto middle = [](const Rect& box) { return std::pair{box.x + box.width * .5f, box.y + box.height * .5f}; };
    // The two pixels at an item's left edge match its middle on the same line, so no rail or gap runs down the edge.
    const auto rail_free = [&](const Rect& box) {
        const auto [x, y] = middle(box);
        const auto center = pixel(x, y);
        const Rgb fill{center[0], center[1], center[2]};
        return close_to(pixel(box.x + .5f, y), fill) && close_to(pixel(box.x + 1.5f, y), fill);
    };
    // A frame starts with update(), which applies the focus and class changes made since the last frame.
    const auto draw = [&] {
        workbench.update(frame, states);
        render_frame(workbench, frame);
    };

    workbench.update(frame, states);
    workbench.place_rail(0, 0, 600);
    workbench.place_toolbar(240, 0, 660);
    draw();

    // no_left_rails: a selected row is one fill from edge to edge. A list without focus selects with
    // list.inactiveSelectionBackground and list.inactiveSelectionForeground; a focused list with
    // list.activeSelectionBackground. Its focused row outlines in list.focusOutline, or in list.focusAndSelectionOutline
    // when it is also selected, and fills with list.focusBackground when it is not.
    const CollectionSnapshot list{"states", "States", CollectionState::Ready, {}, {{"a", "Alpha"}, {"b", "Beta"}}};
    workbench.place_collection(list, {400, 300, 300, 150}, "states");
    check(workbench.select_collection_row("a", "states"), "Row a of the states collection was not selected");
    draw();
    const auto row = workbench.bounds(collection_control_id("states", "a", "states"));
    const auto next_row = workbench.bounds(collection_control_id("states", "b", "states"));
    check(rail_free(row), "no_left_rails: a selected collection row draws a left rail");
    const auto [row_x, row_y] = middle(row);
    check(is(pixel(row_x, row_y), "list.inactiveSelectionBackground"),
        "A selected row of a list without focus does not draw list.inactiveSelectionBackground");
    check(pixels_near(frame, row, color("list.inactiveSelectionForeground")) > 0,
        "A selected row of a list without focus does not draw list.inactiveSelectionForeground");
    check(workbench.focus_collection("states"), "The states collection did not take focus");
    draw();
    check(is(pixel(row_x, row_y), "list.activeSelectionBackground"),
        "A selected row of a focused list does not draw list.activeSelectionBackground");
    check(is(pixel(row_x, row.y + .5f), "list.focusAndSelectionOutline") &&
        is(pixel(row_x, row.y + 1.5f), "list.activeSelectionBackground"),
        "The focused, selected row has no 1 px list.focusAndSelectionOutline outline");
    // The Quick Pick takes focus from the list, as VS Code's quick input does, and returns it when it closes.
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}}, {0, 0, 900, 120});
    draw();
    check(is(pixel(row_x, row_y), "list.inactiveSelectionBackground") &&
        is(pixel(row_x, row.y + .5f), "list.inactiveSelectionBackground"),
        "A list under an open Quick Pick still draws its focused state");
    workbench.close_quick_pick();
    draw();
    check(is(pixel(row_x, row_y), "list.activeSelectionBackground"),
        "A list did not draw its focused state again after the Quick Pick closed");
    Input next;
    next.x = next.y = -1;
    next.collection_navigation = CollectionNavigation::Next;
    workbench.input(next);
    draw();
    const auto [next_x, next_y] = middle(next_row);
    check(is(pixel(next_x, next_y), "list.focusBackground") && is(pixel(next_x, next_row.y + .5f), "list.focusOutline") &&
        is(pixel(row_x, row_y), "list.activeSelectionBackground") &&
        is(pixel(row_x, row.y + .5f), "list.activeSelectionBackground"),
        "A focused row that is not selected does not fill with list.focusBackground inside list.focusOutline");
    // Without list.focusBackground the focused row has no fill. Without list.focusAndSelectionOutline a focused,
    // selected row outlines in list.focusOutline.
    distinct["list.focusBackground"] = std::nullopt;
    distinct["list.focusAndSelectionOutline"] = std::nullopt;
    workbench.set_color_customizations(distinct);
    draw();
    check(!workbench.theme_color("list.focusBackground") && is(pixel(next_x, next_y), "sideBar.background"),
        "A focused row fills although list.focusBackground is undefined");
    next.collection_navigation = CollectionNavigation::Previous;
    workbench.input(next);
    draw();
    check(!workbench.theme_color("list.focusAndSelectionOutline") && is(pixel(row_x, row.y + .5f), "list.focusOutline"),
        "Without list.focusAndSelectionOutline a focused, selected row does not outline in list.focusOutline");
    workbench.clear_focus();
    draw();
    check(is(pixel(row_x, row_y), "list.inactiveSelectionBackground"),
        "A list that lost focus kept list.activeSelectionBackground");
    workbench.hide_collection("states");

    // no_left_rails: the selected Quick Pick row is a quickInputList.focusBackground fill without a rail.
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}, {"beta", "Beta", "", ""}}, {0, 0, 900, 600});
    draw();
    const auto pick = workbench.quick_pick_bounds("alpha");
    check(is(pixel(middle(pick).first, middle(pick).second), "quickInputList.focusBackground") && rail_free(pick),
        "no_left_rails: a selected Quick Pick row draws a left rail");
    const auto hovered = workbench.quick_pick_bounds("beta");
    workbench.input_quick_pick({{middle(hovered).first, middle(hovered).second}});
    draw();
    check(is(pixel(hovered.x + hovered.width - 8, middle(hovered).second), "list.hoverBackground") &&
        is(pixel(middle(pick).first, middle(pick).second), "quickInputList.focusBackground"),
        "A hovered Quick Pick row does not draw list.hoverBackground beside the selected row");
    // A match thickens its strokes, as VS Code bolds it, so it stays distinct where its color equals the label's.
    workbench.update_quick_pick({"Search", "No results", QuickPickPresentation::Search}, {}, "al");
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}, {"beta", "Beta", "", ""}}, {0, 0, 900, 600});
    draw();
    Rml::ElementList matches;
    Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementsByClassName(matches, "quick-pick-match");
    check(!matches.empty() && std::all_of(matches.begin(), matches.end(),
        [](Rml::Element* match) { return match->GetComputedValues().has_font_effect(); }),
        "A Quick Pick match is not thickened");
    workbench.close_quick_pick();
    // Hovering a menu item moves the selection to it, as VS Code's menus focus the hovered item, so one item is filled.
    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    workbench.place_view_menu({{"a", "Go", "", ""}, {"b", "Stop", "", ""}}, {800, 10, 20, 20}, {0, 0, 900, 600});
    draw();
    const auto first = workbench.quick_pick_bounds("a"), second = workbench.quick_pick_bounds("b");
    // A pointer resting over an item when the menu opens does not take the selection; only a moved pointer does.
    workbench.input_quick_pick({{middle(second).first, middle(second).second}});
    draw();
    check(is(pixel(first.x + first.width - 8, middle(first).second), "menu.selectionBackground") &&
        is(pixel(second.x + second.width - 8, middle(second).second), "menu.background"),
        "A resting pointer took the menu selection");
    workbench.input_quick_pick({{middle(second).first + 1, middle(second).second}});
    draw();
    check(is(pixel(second.x + second.width - 8, middle(second).second), "menu.selectionBackground") &&
        is(pixel(first.x + first.width - 8, middle(first).second), "menu.background"),
        "Hovering a menu item did not move the selection to it");
    check(rail_free(second), "A selected menu item draws a left rail");
    workbench.close_quick_pick();

    // activity_indicator_full_height: the selected destination's indicator is 2 px wide and spans its item.
    const auto item = workbench.bounds("explore");
    check(item.width > 0 && item.height > 0, "The explore activity has no bounds");
    bool spans = true;
    for (const float y : {item.y + .5f, item.y + 1.5f, item.y + item.height - 1.5f, item.y + item.height - .5f})
        spans = spans && is(pixel(item.x + .5f, y), "activityBar.activeBorder") &&
            is(pixel(item.x + 1.5f, y), "activityBar.activeBorder");
    check(spans && is(pixel(item.x + 2.5f, item.y + .5f), "activityBar.background"),
        "activity_indicator_full_height: the activity indicator is not 2 px along its item's full height");
    // Hover changes only the icon color, as VS Code's activity bar does.
    const auto other = workbench.bounds("find");
    workbench.input({other.x + other.width * .5f, other.y + other.height * .5f});
    draw();
    check(is(pixel(other.x + 4, other.y + 4), "activityBar.background"), "A hovered activity item draws a fill");
    workbench.input({380, 250});
    // Inline activity controls share the same single selection and independent roving focus as supplied destinations.
    states[1].selected = true;
    check(workbench.focus_section(Section::Activity), "The selected activity item did not take keyboard focus");
    draw();
    const auto ring = [&](const Rect& box, const char* token, float thickness) {
        const auto [x, y] = middle(box);
        const auto ink = over(color(token), color("activityBar.background"));
        return close_to(pixel(box.x + 3.5f, y), ink) && close_to(pixel(box.x + box.width - 3.5f, y), ink) &&
            close_to(pixel(x, box.y + 3.5f), ink) && close_to(pixel(x, box.y + box.height - 3.5f), ink) &&
            close_to(pixel(x, box.y + 2.5f + thickness), ink) && is(pixel(x, box.y + 3.5f + thickness), "activityBar.background");
    };
    check(is(pixel(item.x + .5f, middle(item).second), "activityBar.activeBorder") && ring(item, "focusBorder", 1) &&
        is(pixel(other.x + .5f, middle(other).second), "activityBar.background"),
        "Focus replaced the primary stripe or a second selected flag painted another stripe");
    Input next_destination{380, 250};
    next_destination.collection_navigation = CollectionNavigation::Next;
    workbench.input(next_destination);
    draw();
    check(workbench.focused_control() == "find" && ring(other, "focusBorder", 1) &&
        is(pixel(item.x + .5f, middle(item).second), "activityBar.activeBorder") &&
        is(pixel(item.x + 3.5f, middle(item).second), "activityBar.background") &&
        is(pixel(other.x + .5f, middle(other).second), "activityBar.background"),
        "Keyboard navigation painted a second active stripe instead of moving only the inset ring");
    states[0].visible = false;
    states[1].expanded = true;
    draw();
    const auto auxiliary = workbench.bounds("find");
    AccessibilityFrame activity;
    workbench.describe_accessibility(activity);
    check(is(pixel(auxiliary.x + .5f, middle(auxiliary).second), "activityBar.background") &&
        std::any_of(activity.controls.begin(), activity.controls.end(), [](const auto& node) {
            return node.id == "control/find" && !node.selected && node.expanded == true && node.invokable;
        }), "Hiding the primary control promoted an expanded auxiliary activity to selected");
    states[0].visible = true;
    workbench.clear_focus();

    // The accent blends with the strip, not with a selected-tab fill.
    workbench.place_view_header(probe_editor_tabs(), 400, 100, 480, 60, "states-editor", true);
    draw();
    const auto tab = workbench.bounds(view_mount_control_id("states-editor",
        view_header_id(ViewHeaderAction::View, "doc-1")));
    check(is(pixel(middle(tab).first, tab.y + .5f), "editorGroupHeader.tabsBackground") &&
        close_to(pixel(middle(tab).first, tab.y + tab.height - 1.5f),
            over(color("panelTitle.activeBorder"), color("editorGroupHeader.tabsBackground"))),
        "The selected tab did not blend its accent over the flat strip");

    // A hovered status item fills its whole rectangle.
    workbench.place_status_bar({0, 575, 900, 25}, {"states/status", "Status Bar", {{"ready", "Ready"}}});
    const auto status_item = workbench.bounds(status_control_id("ready"));
    workbench.input({middle(status_item).first, middle(status_item).second});
    draw();
    check(is(pixel(status_item.x + .5f, status_item.y + .5f), "statusBarItem.hoverBackground") &&
        is(pixel(status_item.x + status_item.width - .5f, status_item.y + status_item.height - .5f),
            "statusBarItem.hoverBackground"),
        "A hovered status item does not fill its whole rectangle");
    workbench.input({380, 250});
    workbench.place_status_bar({}, {});

    // toast_has_severity_icon: a toast shows its severity as a $(warning) icon instead of a stripe.
    OverlayWidgetSpec toast;
    toast.id = "states-toast";
    toast.title = "Notice";
    toast.message = "Check";
    toast.severity = OverlaySeverity::Warning;
    toast.anchor = OverlayAnchor::BottomRight;
    toast.dismissible = true;
    workbench.place_overlay(toast, {0, 0, 900, 600});
    draw();
    auto* toast_root = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0)->GetElementById(
        "rmlui-overlay-states-toast");
    check(toast_root != nullptr, "The states toast is missing");
    Rml::ElementList icons;
    toast_root->GetElementsByClassName(icons, "icon");
    // The close button's $(close) icon is the other one.
    const auto severity_icons = std::count_if(icons.begin(), icons.end(), [](Rml::Element* icon) {
        return icon->GetParentNode()->IsClassSet("overlay-head");
    });
    const auto& computed = toast_root->GetComputedValues();
    check(severity_icons == 1 && icons.size() == 2 && computed.border_left_width() == computed.border_right_width() &&
        computed.border_left_color() == computed.border_right_color(),
        "toast_has_severity_icon: a warning toast does not have one icon and no left stripe");
    const auto offset = icons.front()->GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = icons.front()->GetBox().GetSize(Rml::BoxArea::Border);
    check(std::abs(size.x - 16) < .5f && std::abs(icons.front()->GetComputedValues().font_size() - 18) < .5f &&
        pixels_near(frame, {offset.x, offset.y, size.x, size.y}, color("notificationsWarningIcon.foreground")) > 0,
        "A warning toast's icon is not an 18 px glyph in a 16 px slot drawn in notificationsWarningIcon.foreground");
    workbench.hide_overlay("states-toast");

    // focus_outline: a keyboard-focused toolbar button draws a 1 px focusBorder outline on its edge.
    check(workbench.focus_control("reset"), "The reset button did not take keyboard focus");
    draw();
    const auto reset = workbench.bounds("reset");
    check(close_to(pixel(reset.x + .5f, middle(reset).second), over(color("focusBorder"), color("sideBar.background"))) &&
        is(pixel(reset.x + 1.5f, middle(reset).second), "sideBar.background"),
        "focus_outline: a keyboard-focused toolbar button has no 1 px focusBorder outline");
    workbench.clear_focus();

    // Both contrast themes keep the primary stripe while widening only the keyboard ring.
    workbench.set_color_customizations({});
    for (const auto theme : {BuiltinTheme::HighContrastDark, BuiltinTheme::HighContrastLight}) {
        workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(theme)));
        draw();
        const auto selected = workbench.bounds("explore");
        check(is(pixel(selected.x + .5f, middle(selected).second), "activityBar.activeBorder") &&
            is(pixel(selected.x + 1.5f, middle(selected).second), "activityBar.activeBorder") &&
            is(pixel(selected.x + 2.5f, middle(selected).second), "activityBar.background"),
            "A contrast theme lost the primary activity stripe or shifted it off the edge");
        check(workbench.focus_control("find"), "The auxiliary activity did not take contrast keyboard focus");
        draw();
        const auto focused = workbench.bounds("find");
        check(ring(focused, "contrastActiveBorder", 2) &&
            is(pixel(focused.x + .5f, middle(focused).second), "activityBar.background") &&
            is(pixel(selected.x + .5f, middle(selected).second), "activityBar.activeBorder"),
            "High contrast keyboard focus obscured or duplicated the activity selection");
        workbench.clear_focus();
    }
    workbench.set_color_theme(nullptr);
    check_no_messages();
    std::puts("States drew fills and thin outlines without rails");
}

struct BackendCounts {
    int frames = 0, ended = 0, clears = 0, draws = 0, layers = 0, width = 0, height = 0;
    bool destroyed = false, throw_clear = false;
    int malformed_textures = 0, icon_textures = 0;
};

class RecordingBackend final : public RenderBackend {
    struct Interface final : Rml::RenderInterface {
        BackendCounts& counts;
        Rml::CompiledGeometryHandle next_geometry = 0;
        Rml::TextureHandle next_texture = 0;

        explicit Interface(BackendCounts& recorded) : counts(recorded) {}
        Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override {
            return ++next_geometry;
        }
        void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override { ++counts.draws; }
        void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
        Rml::TextureHandle LoadTexture(Rml::Vector2i&, const Rml::String&) override { return 0; }
        Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> pixels, Rml::Vector2i size) override {
            if (size.x == 2 && size.y == 2) {
                ++counts.icon_textures;
                if (pixels.size() != 16) ++counts.malformed_textures;
            }
            return ++next_texture;
        }
        void ReleaseTexture(Rml::TextureHandle) override {}
        void EnableScissorRegion(bool) override {}
        void SetScissorRegion(Rml::Rectanglei) override {}
        Rml::LayerHandle PushLayer() override { return ++counts.layers; }
        void CompositeLayers(Rml::LayerHandle, Rml::LayerHandle, Rml::BlendMode,
                Rml::Span<const Rml::CompiledFilterHandle>) override {}
        void PopLayer() override {}
        Rml::CompiledFilterHandle CompileFilter(const Rml::String&, const Rml::Dictionary&) override { return 1; }
        void ReleaseFilter(Rml::CompiledFilterHandle) override {}
    };

    std::shared_ptr<BackendCounts> counts_;
    Interface interface_;

public:
    explicit RecordingBackend(std::shared_ptr<BackendCounts> counts)
        : counts_(std::move(counts)), interface_(*counts_) {}
    ~RecordingBackend() override { counts_->destroyed = true; }
    Rml::RenderInterface& render_interface() override { return interface_; }
    void begin_frame(int width, int height) override {
        ++counts_->frames;
        counts_->width = width;
        counts_->height = height;
    }
    void end_frame() override { ++counts_->ended; }
    void clear() override {
        ++counts_->clears;
        if (std::exchange(counts_->throw_clear, false)) throw std::runtime_error("Clear failed");
    }
};

// "$(name)" in a glyph or label renders a Material Symbols icon; other text stays literal.
// Lists, breadcrumbs and built-in glyphs as VS Code draws them: one-line rows with an inline description, an 8 px
// indent per level, a 16 px twisty and icon slot, no list border or surface, one-line breadcrumbs that ellipsize, and
// icons in place of the text glyphs the workbench used to draw.
void verify_lists_and_breadcrumbs(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    const Frame frame{900, 600};
    workbench.update(frame, states);
    workbench.place_rail(0, 0, 600);
    workbench.place_toolbar(240, 0, 660);
    auto* document = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    const auto left = [](Rml::Element* element) { return element->GetAbsoluteLeft(); };
    const auto right = [](Rml::Element* element) {
        return element->GetAbsoluteLeft() + element->GetBox().GetSize(Rml::BoxArea::Border).x;
    };
    const auto width = [](Rml::Element* element) { return element->GetBox().GetSize(Rml::BoxArea::Border).x; };
    const auto about = [](float value, float expected) { return std::abs(value - expected) <= .5f; };
    const auto by_class = [](Rml::Element* root, const char* name) {
        Rml::ElementList found;
        if (root) root->GetElementsByClassName(found, name);
        return found;
    };
    const auto first = [&](Rml::Element* root, const char* name, const char* message) {
        const auto found = by_class(root, name);
        check(!found.empty(), message);
        return found.front();
    };
    // The UTF-8 text of an icon span for a Material Symbols name.
    const auto icon_text = [](std::string_view name) {
        const auto code = static_cast<std::uint32_t>(*icon_codepoint(name));
        std::string text;
        if (code < 0x10000) {
            text += static_cast<char>(0xE0 | (code >> 12));
        } else {
            text += static_cast<char>(0xF0 | (code >> 18));
            text += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        }
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
        return text;
    };
    const auto shows_icon = [&](Rml::Element* element, std::string_view name) {
        const auto icons = by_class(element, "icon");
        if (icons.size() != 1 || !about(width(icons.front()), 16)) return false;
        if (icons.front()->GetTagName() == "rv-symbol")
            return icons.front()->GetAttribute<Rml::String>("name", "") == name;
        if (icons.front()->GetNumChildren() != 1) return false;
        auto* text = rmlui_dynamic_cast<Rml::ElementText*>(icons.front()->GetChild(0));
        return text && text->GetText() == icon_text(name);
    };

    // A long breadcrumb shrinks to one line, and its label ends in an ellipsis.
    const auto target = design_metric(*document, "--size-pointer-target");
    const auto strip = design_metric(*document, "--size-divided-row");
    const auto pitch = design_metric(*document, "--size-row");
    const std::string long_label = "A breadcrumb label much longer than the room the bar leaves for it";
    workbench.place_breadcrumbs("crumbs", {300, 100, 260, strip},
        {{"root", "Notes"}, {"long", long_label}, {"tail", "Heading"}});
    workbench.render(frame.width, frame.height);
    auto* item = document->GetElementById(breadcrumb_control_id("crumbs", "long"));
    check(item != nullptr, "The long breadcrumb item is missing");
    const auto item_box = workbench.bounds(breadcrumb_control_id("crumbs", "long"));
    const auto tail_box = workbench.bounds(breadcrumb_control_id("crumbs", "tail"));
    check(item_box.height >= target && item_box.y >= 100 && item_box.y + item_box.height <= 100 + strip,
        "A long breadcrumb item does not fit a full hit target in one line");
    check(tail_box.width >= target && tail_box.x + tail_box.width <= 560 && tail_box.y + tail_box.height <= 100 + strip,
        "The breadcrumb after a long item left the bar");
    const auto& computed = item->GetComputedValues();
    check(computed.text_overflow() == Rml::Style::TextOverflow::Ellipsis &&
        computed.white_space() == Rml::Style::WhiteSpace::Nowrap &&
        computed.overflow_x() == Rml::Style::Overflow::Hidden && item->GetScrollWidth() > item->GetClientWidth(),
        "A long breadcrumb label does not end in an ellipsis");
    check(about(computed.font_size(), 13), "Breadcrumb text is not 13 px");
    const auto separators = by_class(document->GetElementById("rmlui-breadcrumbs-crumbs"), "breadcrumb-sep");
    check(separators.size() == 2 && std::all_of(separators.begin(), separators.end(), [&](Rml::Element* separator) {
        return shows_icon(separator, "chevron_right");
    }), "Breadcrumb separators are not 16 px $(chevron_right) icons");

    // A breadcrumb bar attached under the pointer stacks above a part placed before it, so it takes the click.
    workbench.place_view_header({{ViewHeaderAction::View, "under", "Under", 0, true}}, 300, 400, 260, 0, "under");
    workbench.input({430, 411});
    workbench.place_breadcrumbs("over", {300, 400, 260, strip}, {{"top", "Top"}});
    workbench.take_view_commands("under");
    const auto top = workbench.bounds(breadcrumb_control_id("over", "top"));
    const float top_x = top.x + top.width * .5f, top_y = top.y + top.height * .5f;
    workbench.input({top_x, top_y, 0, true});
    workbench.input({top_x, top_y, 0, false, true});
    check(workbench.take_breadcrumb_activation("over") == std::optional<std::string>("top") &&
        workbench.take_view_commands("under").empty(),
        "A breadcrumb bar attached under the pointer lost the click to a part beneath it");
    workbench.input({-1, -1});
    workbench.hide_breadcrumbs("over");
    workbench.hide_view_header("under");

    // A row with a description is one line: the description follows the label after 0.5 em, at 0.9 em and
    // 70 % opacity.
    const CollectionSnapshot flat{"flat", "Flat", CollectionState::Ready, {}, {{"a", "Alpha", "A description"},
        {"b", "Beta"}}};
    workbench.place_collection(flat, {300, 200, 300, 150}, "flat");
    workbench.render(frame.width, frame.height);
    check(workbench.bounds(collection_control_id("flat", "a", "flat")).height == pitch &&
        workbench.bounds(collection_control_id("flat", "b", "flat")).height == pitch,
        "A collection row with a description is not one line");
    auto* flat_root = document->GetElementById("rmlui-collection-flat");
    auto* flat_row = by_class(flat_root, "collection-row").front();
    auto* title = first(flat_row, "collection-title", "A collection row has no title");
    auto* description = first(flat_row, "collection-detail", "A collection row has no description");
    check(std::abs(description->GetAbsoluteTop() + description->GetBox().GetSize().y * .5f -
        (title->GetAbsoluteTop() + title->GetBox().GetSize().y * .5f)) <= 1.5f &&
        std::abs(left(description) - right(title) - 5.85f) <= 1.f,
        "A row description is not on the label's line 0.5 em after it");
    check(std::abs(description->GetComputedValues().font_size() - 11.7f) <= .1f &&
        std::abs(description->GetComputedValues().opacity() - .7f) <= .01f,
        "A row description is not 0.9 em at 70 % opacity");
    // A list has no border. It paints the background of the part it sits in, as VS Code's parts do beneath their
    // lists: the side bar's by default, or the panel's or the editor's when it is placed there.
    const auto& list_values = flat_root->GetComputedValues();
    check(list_values.border_top_width() == 0 && list_values.border_left_width() == 0, "A collection draws a border");
    ColorCustomizations surfaces;
    surfaces["sideBar.background"] = ThemeColor{20, 120, 40, 1};
    surfaces["panel.background"] = ThemeColor{120, 30, 60, 1};
    surfaces["editor.background"] = ThemeColor{40, 60, 140, 1};
    workbench.set_color_customizations(surfaces);
    const auto surface = [&](const char* id) { return rgb(*workbench.theme_color(id)); };
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, 450, 330), surface("sideBar.background")),
        "A collection in a side bar does not paint sideBar.background");
    workbench.place_collection(flat, {300, 200, 300, 150}, "flat", ViewArea::Panel);
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, 450, 330), surface("panel.background")),
        "A collection in the panel does not paint panel.background");
    workbench.place_collection(flat, {300, 200, 300, 150}, "flat", ViewArea::Editor);
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, 450, 330), surface("editor.background")),
        "A collection in the editor area does not paint editor.background");
    workbench.place_collection(flat, {300, 200, 300, 150}, "flat", ViewArea::SecondarySideBar);
    render_frame(workbench, frame);
    check(close_to(read_pixel(frame, 450, 330), surface("sideBar.background")),
        "A collection moved to a side bar kept another part's background");
    workbench.set_color_customizations({});
    workbench.hide_collection("flat");

    // A tree indents 8 px per level, then shows a disclosure and a 16 px icon slot 6 px before the label.
    const CollectionSnapshot tree{"tree", "Tree", CollectionState::Ready, {}, {
        {"p", "Parent", "", "", 0, true}, {"c", "Child", "note", "p", 1, std::nullopt, 0x3366cc},
        {"q", "Other", "", "", 0, false}}, true};
    workbench.place_collection(tree, {300, 200, 300, 150}, "tree");
    workbench.render(frame.width, frame.height);
    const auto tree_rows = by_class(document->GetElementById("rmlui-collection-tree"), "collection-row");
    check(tree_rows.size() == 3, "The tree did not mount its three rows");
    auto* parent_twisty = first(tree_rows[0], "collection-disclosure", "A tree row has no twisty");
    auto* child_twisty = first(tree_rows[1], "collection-disclosure", "A tree row has no twisty");
    auto* closed_twisty = first(tree_rows[2], "collection-disclosure", "A tree row has no twisty");
    check(shows_icon(parent_twisty, "expand_more") && shows_icon(closed_twisty, "chevron_right") &&
        by_class(child_twisty, "icon").empty() && about(width(child_twisty), target) &&
        about(width(first(parent_twisty, "icon", "Missing tree disclosure icon")), 16),
        "Tree twisties must center a 16 px icon in a full pointer target");
    check(about(left(child_twisty) - left(parent_twisty), 8), "A tree level does not indent 8 px");
    auto* slot = first(tree_rows[1], "collection-icon", "A row with a color has no icon slot");
    auto* child_title = first(tree_rows[1], "collection-title", "A tree row has no title");
    check(about(width(slot), 16) && about(left(slot), right(child_twisty)) && about(left(child_title), right(slot) + 6),
        "A row's icon slot is not 16 px with a 6 px gap before its label");
    for (auto* row : tree_rows)
        check(about(row->GetBox().GetSize(Rml::BoxArea::Border).y, pitch), "A tree row is not one line");

    // A pin and a modified marker belong to the title; neither can displace the close icon.
    std::vector<EditorTab> tabs{{"doc-1", "Main", true, true, true},
        {"doc-2", "Notes", false, false, true, true}, {"doc-3", "Plain", false, false, true}};
    const auto place_tabs = [&](float space) {
        workbench.place_view_header(editor_tab_header(tabs, "More", "Close", false), 240, 40, space, 60, "glyph-tabs", true);
        workbench.update(frame, states);
    };
    const auto tab_control = [&](const char* id, ViewHeaderAction action = ViewHeaderAction::View) {
        return document->GetElementById(view_mount_control_id("glyph-tabs", view_header_id(action, id)));
    };
    const auto visible_icon = [&](Rml::Element* element, std::string_view name) {
        if (!shows_icon(element, name)) return false;
        auto* icon = first(element, "icon", "Missing tab icon");
        return icon->IsVisible(true) && icon->GetComputedValues().color().alpha > 0;
    };
    const auto check_modified = [&](Rml::Element* tab) {
        auto* marker = first(tab, "tab-modified", "Missing modified marker");
        auto* title = first(tab, "tab-title", "Missing editor title");
        check(marker->IsVisible(true) && marker->GetInnerRML() == "*" && width(marker) > 0 &&
            left(marker) >= right(title) && left(marker) - right(title) < 4 && right(marker) <= right(tab),
            "The modified marker is clipped, overlaps the title or is detached from it");
    };
    place_tabs(600);
    auto* pinned = tab_control("doc-1");
    auto* pinned_close = tab_control("doc-1", ViewHeaderAction::EditorClose);
    check(visible_icon(pinned, "push_pin") && pinned->GetInnerRML().find("Main") != std::string::npos,
        "A pinned tab did not show its pin alongside its title");
    check_modified(tab_control("doc-2"));
    for (const auto* id : {"doc-1", "doc-2", "doc-3"})
        check(visible_icon(tab_control(id, ViewHeaderAction::EditorClose), "close"),
            "A clean, pinned or modified tab lacks a visible close icon");
    const auto pinned_box = workbench.bounds(pinned_close->GetId());
    workbench.input({pinned_box.x + pinned_box.width * .5f, pinned_box.y + pinned_box.height * .5f});
    workbench.update(frame, states);
    check(visible_icon(pinned_close, "close") && visible_icon(pinned, "push_pin"),
        "Hovering the close action changed the pin or close icon");
    workbench.input({-1, -1});
    check(workbench.focus_control(pinned_close->GetId()), "The pinned tab's close action did not take keyboard focus");
    tabs[0].dirty = true;
    tabs[1].dirty = false;
    place_tabs(600);
    check(workbench.focused_control() == pinned_close->GetId() && visible_icon(pinned_close, "close") &&
        !first(tab_control("doc-2"), "tab-modified", "Missing marker")->IsVisible(true),
        "Saving or modifying a tab left a stale marker or displaced the focused close action");
    check_modified(tab_control("doc-1"));
    workbench.clear_focus();
    tabs.resize(1);
    tabs[0].title = long_label;
    place_tabs(120);
    check_modified(tab_control("doc-1"));
    check(visible_icon(tab_control("doc-1", ViewHeaderAction::EditorClose), "close"),
        "A clipped modified and pinned title hid its close action");
    tabs[0].pinned_sizing = PinnedTabSizing::Shrink;
    place_tabs(120);
    check_modified(tab_control("doc-1"));
    check(visible_icon(tab_control("doc-1"), "push_pin") &&
        visible_icon(tab_control("doc-1", ViewHeaderAction::EditorClose), "close"),
        "A shortened pinned tab lost its pin or close action");
    tabs[0].pinned_sizing = PinnedTabSizing::Compact;
    place_tabs(120);
    auto* compact = tab_control("doc-1");
    auto* compact_close = tab_control("doc-1", ViewHeaderAction::EditorClose);
    auto* compact_marker = first(compact, "tab-modified", "Missing marker");
    check(visible_icon(compact, "push_pin") && compact_marker->IsVisible(true) && compact_marker->GetInnerRML() == "*" &&
        left(compact_marker) >= right(first(compact, "icon", "Missing pin")) && right(compact_marker) <= left(compact_close) &&
        visible_icon(compact_close, "close") && workbench.focus_control(compact_close->GetId()),
        "Compact mode did not keep the pin, modified marker and focusable close action separate");
    workbench.clear_focus();
    place_tabs(50);
    check(!tab_control("doc-1")->IsVisible(true) && !tab_control("doc-1", ViewHeaderAction::EditorClose)->IsVisible(true) &&
        tab_control("", ViewHeaderAction::Overflow)->IsVisible(true),
        "An undersized editor strip separated the tab from its close action instead of offering More");
    OverlayWidgetSpec notice;
    notice.id = "glyph-notice";
    notice.title = "Notice";
    notice.dismissible = true;
    workbench.place_overlay(notice, {0, 0, 900, 600});
    check(shows_icon(document->GetElementById(overlay_control_id("glyph-notice")), "close"),
        "An overlay's close button is not a $(close) icon");
    workbench.place_breadcrumbs("crumbs", {300, 100, 260, strip}, {{"root", "Notes"}, {"tail", "Heading"}});
    std::vector<std::string> texts;
    const std::function<void(Rml::Element*)> collect = [&](Rml::Element* element) {
        if (auto* text = rmlui_dynamic_cast<Rml::ElementText*>(element)) texts.push_back(text->GetText());
        for (int i = 0; i < element->GetNumChildren(true); ++i) collect(element->GetChild(i));
    };
    collect(document);
    for (const auto& text : texts) {
        // Multiplication sign, ellipsis, single angle quote, minus, diamond and check mark.
        for (const char* glyph : {"\xC3\x97", "\xE2\x80\xA6", "\xE2\x80\xBA", "\xE2\x88\x92", "\xE2\x97\x86",
                "\xE2\x9C\x93"})
            check(text.find(glyph) == std::string::npos, "A built-in text glyph remains in the document");
        const auto start = text.find_first_not_of(" \t\n");
        const auto trimmed = start == std::string::npos ? std::string{} :
            text.substr(start, text.find_last_not_of(" \t\n") + 1 - start);
        check(trimmed != "+", "A built-in + glyph remains in the document");
    }
    check_no_messages();
    std::puts("Lists, breadcrumbs and built-in glyphs drew as VS Code's");
}

void verify_icons(GLFWwindow* window, const std::vector<unsigned char>& font) {
    const auto document = [] { return Rml::GetContext("rmlui-visual-workbench")->GetDocument(0); };
    const auto icons_in = [](Rml::Element* root) {
        Rml::ElementList found;
        root->GetElementsByClassName(found, "icon");
        return found;
    };
    const auto icon_height = [](Rml::Element* icon) { return icon->GetBox().GetSize(Rml::BoxArea::Border).y; };
    // The icon box sits in the middle of its control: equal gaps above and below, within one pixel.
    const auto centered = [&](Rml::Element* control, const char* what) {
        check(control != nullptr, what);
        const auto icons = icons_in(control);
        check(icons.size() == 1, what);
        const float top = icons.front()->GetAbsoluteTop() - control->GetAbsoluteTop();
        const float bottom = control->GetAbsoluteTop() + control->GetBox().GetSize(Rml::BoxArea::Border).y -
            (icons.front()->GetAbsoluteTop() + icon_height(icons.front()));
        check(std::abs(top - bottom) <= 1.f, what);
    };
    for (const float scale : {1.f, 2.f}) {
        Frame frame{900, 600};
        frame.scale = scale;
        {
            auto options = sample_options(font);
            options.controls.push_back({"icon-tool", Section::Toolbar, 0, "$(search)"});
            Workbench workbench(window, std::move(options));
            workbench.update(frame, std::vector<ControlState>(7));
            workbench.place_rail(0, 0, 600);
            workbench.place_toolbar(240, 0, 660);
            auto* button = document()->GetElementById("icon-tool");
            check(button && button->GetInnerRML().find('$') == std::string::npos && icons_in(button).size() == 1,
                "A toolbar glyph $(search) did not become an icon span");
            check(icon_height(icons_in(button).front()) == 16.f * scale, "A toolbar icon is not 16 px tall");
            centered(button, "A toolbar icon is not vertically centered");
            const auto bounds = workbench.bounds("icon-tool");
            glViewport(0, 0, frame.width, frame.height);
            glClearColor(1, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            workbench.render(frame.width, frame.height);
            const int width = static_cast<int>(bounds.width), height = static_cast<int>(bounds.height);
            std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
            glReadPixels(static_cast<int>(bounds.x), frame.height - static_cast<int>(bounds.y) - height, width, height,
                GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            bool drawn = false;
            for (std::size_t i = 4; i < pixels.size(); i += 4)
                drawn = drawn || !std::equal(pixels.begin(), pixels.begin() + 3, pixels.begin() + i);
            check(drawn, "The toolbar icon drew no pixel over the toolbar background");
        }
        {
            auto options = sample_options(font);
            options.controls.clear();
            Workbench workbench(window, std::move(options));
            workbench.update(frame, {});
            workbench.set_activity({{"act-icon", "Search", "$(search)"}});
            workbench.place_rail(0, 0, 600);
            auto* activity = document()->GetElementById("act-icon");
            const auto spans = activity ? icons_in(activity) : Rml::ElementList{};
            check(spans.size() == 1 && icon_height(spans.front()) == 24.f * scale, "An activity icon is not 24 px tall");
            centered(activity, "An activity icon is not vertically centered");

            const Rect slot{0, 600 - 24 * scale, 900, 24 * scale};
            workbench.place_status_bar(slot, {"icons/status", "Status Bar", {{"ok", "$(check) Ready"}, {"bad", "$(nope) Ready"}}});
            auto* ok = document()->GetElementById(status_control_id("ok"));
            check(ok && icons_in(ok).size() == 1 && ok->GetInnerRML().find("Ready") != std::string::npos &&
                ok->GetInnerRML().find('$') == std::string::npos,
                "A status label $(check) Ready did not render one icon and text");
            centered(ok, "A status icon is not vertically centered");
            auto* bad = document()->GetElementById(status_control_id("bad"));
            check(bad && icons_in(bad).empty() && bad->GetInnerRML().find("$(nope) Ready") != std::string::npos,
                "An unknown status icon name did not show literally");
        }
    }
    // Status text must draw: ink right of the icon, and a long label in a narrow slot stays truncated inside it.
    {
        auto options = sample_options(font);
        options.controls.clear();
        Workbench workbench(window, std::move(options));
        const Frame frame{900, 600};
        workbench.update(frame, {});
        const auto render_status = [&](const Rect& slot, const StatusBarSnapshot& snapshot) {
            workbench.place_status_bar(slot, snapshot);
            glViewport(0, 0, frame.width, frame.height);
            glClearColor(1, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            workbench.render(frame.width, frame.height);
        };
        using Pixel = std::array<unsigned char, 4>;
        const auto pixel = [&](int x, int y) {
            Pixel value{};
            glReadPixels(x, frame.height - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
            return value;
        };
        const auto ink = [&](float left, float right, const Rect& slot) {
            const auto background = pixel(static_cast<int>(slot.x) + 1, static_cast<int>(slot.y + slot.height) - 2);
            int count = 0;
            for (int y = static_cast<int>(slot.y) + 3; y < static_cast<int>(slot.y + slot.height) - 3; ++y)
                for (int x = static_cast<int>(left); x < static_cast<int>(right); ++x) count += pixel(x, y) != background;
            return count;
        };
        const Rect slot{0, 576, 900, 24};
        render_status(slot, {"ink/status", "Status Bar", {{"utf", "UTF-8"}, {"ready", "$(check) Ready"}}});
        const auto bounds_of = [&](const char* id) {
            auto* element = document()->GetElementById(status_control_id(id));
            check(element != nullptr, "A status item is missing");
            return element;
        };
        auto* utf = bounds_of("utf");
        check(ink(utf->GetAbsoluteLeft() + 2, utf->GetAbsoluteLeft() + utf->GetBox().GetSize(Rml::BoxArea::Border).x - 2, slot) > 20,
            "A status item UTF-8 drew no text");
        auto* ready = bounds_of("ready");
        const auto icons = icons_in(ready);
        check(icons.size() == 1, "A status item $(check) Ready has no icon");
        const float after_icon = icons.front()->GetAbsoluteLeft() + icons.front()->GetBox().GetSize(Rml::BoxArea::Border).x;
        check(ink(after_icon + 1, ready->GetAbsoluteLeft() + ready->GetBox().GetSize(Rml::BoxArea::Border).x - 2, slot) > 20,
            "A status item $(check) Ready drew no text right of its icon");
        const Rect narrow{0, 576, 90, 24};
        render_status(narrow, {"ink/narrow", "Status Bar",
            {{"long", "$(check) A long status label that cannot fit in this slot"}}});
        check(ink(2, narrow.width - 2, narrow) > 20, "A long status label drew no text in a narrow slot");
        int stray = 0;
        for (int y = 576; y < 600; ++y)
            for (int x = static_cast<int>(narrow.width) + 1; x < 900; ++x) stray += pixel(x, y) != Pixel{255, 0, 255, 255};
        check(stray == 0, "A truncated status label spilled outside its slot");
    }
    // A host stylesheet replaces the default one, but the icon rule still applies.
    {
        const TempDirectory directory{"rmlui_visual_icon_sheet_"};
        const auto markup = directory / "workspace.rml";
        const auto stylesheet = directory / "workspace.rcss";
        auto options = sample_options(font);
        options.controls.clear();
        std::ofstream(markup, std::ios::binary) <<
            "<rml><head><title>Workbench</title></head><body id=\"workspace\" schema=\"1\" style=\"font-family: " <<
            options.fonts.front().family << "\"><div id=\"activity\" class=\"activity\"><div id=\"activity-views\" "
            "class=\"activity-views\" /><div class=\"activity-utilities\" /></div><div id=\"toolbar\" class=\"toolbar\">"
            "<div class=\"toolbar-group\" /></div><div id=\"tooltip\" /></body></rml>";
        std::ofstream(stylesheet, std::ios::binary) << "body { position: absolute; width: 100%; height: 100%; margin: 0; }\n";
        options.document = DocumentFiles{markup, stylesheet};
        Workbench workbench(window, std::move(options));
        workbench.update(Frame{900, 600}, {});
        const std::vector<ActionBarItem> items{{"go", "Go", "$(search)"}};
        workbench.place_action_bar("custom", {0, 0, 200, 32}, items);
        auto* bar = document()->GetElementById("action-bar:custom:go");
        check(bar && icons_in(bar).size() == 1 && icon_height(icons_in(bar).front()) == 16.f,
            "A custom stylesheet lost the 16 px icon rule");
    }
    // A host document leaves its control elements empty, and the workbench renders each Control::glyph into them.
    {
        const TempDirectory directory{"rmlui_visual_host_glyphs_"};
        const auto markup = directory / "workspace.rml";
        const auto stylesheet = directory / "workspace.rcss";
        auto options = sample_options(font);
        options.controls.clear();
        options.controls.push_back({"host-empty", Section::Toolbar, 0, "$(search)"});
        options.controls.push_back({"host-filled", Section::Toolbar, 0, "$(search)"});
        std::ofstream(markup, std::ios::binary) <<
            "<rml><head><title>Workbench</title></head><body id=\"workspace\" schema=\"1\" style=\"font-family: " <<
            options.fonts.front().family << "\"><div id=\"activity\" class=\"activity\"><div id=\"activity-views\" "
            "class=\"activity-views\" /><div class=\"activity-utilities\" /></div><div id=\"toolbar\" class=\"toolbar\">"
            "<div class=\"toolbar-group\"><button id=\"host-empty\" /><button id=\"host-filled\"><b>Mine</b></button>"
            "</div></div><div id=\"tooltip\" /></body></rml>";
        std::ofstream(stylesheet, std::ios::binary) << "body { position: absolute; width: 100%; height: 100%; margin: 0; }\nbutton { display: block; width: 40dp; height: 40dp; }\n";
        options.document = DocumentFiles{markup, stylesheet};
        Workbench workbench(window, std::move(options));
        workbench.update(Frame{900, 600}, std::vector<ControlState>(2));
        workbench.place_toolbar(240, 0, 660);
        auto* empty = document()->GetElementById("host-empty");
        auto* filled = document()->GetElementById("host-filled");
        check(empty && icons_in(empty).size() == 1, "An empty control element in a host document did not get its glyph");
        check(empty && empty->IsClassSet("has-icon"), "A host control with an icon glyph did not get has-icon");
        centered(empty, "A host control icon is not vertically centered");
        check(filled && icons_in(filled).empty() && filled->GetInnerRML().find("Mine") != std::string::npos,
            "A control element with children lost the host's markup");
    }
    // A checked menu row shows one check icon, and checked and unchecked labels start at the same x.
    {
        auto options = sample_options(font);
        options.controls.clear();
        Workbench workbench(window, std::move(options));
        workbench.update(Frame{900, 600}, {});
        workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
        workbench.place_view_menu({{"on", "Shown", "", "", true, "", "", "", 0, true}, {"off", "Hidden", "", ""}},
            {800, 10, 20, 20}, {0, 0, 900, 600});
        auto* menu = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById("quick-pick");
        check(menu && icons_in(menu).size() == 1, "A checked menu row did not show exactly one check icon");
        const auto label_left = [&](const char* id) {
            auto* row = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById(id);
            Rml::ElementList labels;
            if (row) row->GetElementsByClassName(labels, "quick-pick-label");
            check(labels.size() == 1, "A menu row has no label");
            return labels.front()->GetAbsoluteLeft();
        };
        check(label_left("quick-pick-row-0") == label_left("quick-pick-row-1"),
            "Checked and unchecked menu labels do not start at the same x");
        workbench.close_quick_pick();
        // A menu sized to its longest label spends the check slot too, so that label shows in full.
        for (const std::size_t length : {24, 28, 32, 36}) {
            workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
            const std::string wide(length, 'm');
            workbench.place_view_menu({{"w", wide, "", "", true, "", "", "", 0, true}, {"n", "Short", "", ""}},
                {800, 10, 20, 20}, {0, 0, 900, 600});
            auto* row = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById("quick-pick-row-0");
            Rml::ElementList labels;
            if (row) row->GetElementsByClassName(labels, "quick-pick-label");
            check(labels.size() == 1 && labels.front()->GetScrollWidth() <= labels.front()->GetClientWidth(),
                "A menu was too narrow for its longest label next to the check slot");
            workbench.close_quick_pick();
        }
    }
    // An unknown icon in a header or action bar throws before any state changes, so later frames stay consistent.
    {
        auto options = sample_options(font);
        options.controls.clear();
        Workbench workbench(window, std::move(options));
        workbench.update(Frame{900, 600}, {});
        std::vector<ViewHeaderItem> good, bad;
        good.emplace_back(ViewHeaderAction::Command, "a", "Alpha", 0).glyph = "$(search)";
        bad.emplace_back(ViewHeaderAction::Command, "a", "Alpha", 0).glyph = "$(search)";
        bad.emplace_back(ViewHeaderAction::Command, "b", "Beta", 0).glyph = "$(nope)";
        workbench.place_view_header(good, 0, 0, 300, 40, "hdr", false);
        const std::vector<ActionBarItem> bar_good{{"x", "X", "$(search)"}};
        const std::vector<ActionBarItem> bar_bad{{"x", "X", "$(search)"}, {"y", "Y", "$(nope)"}};
        workbench.place_action_bar("bar", {0, 0, 200, 32}, bar_good);
        // update() walks every mount's items against its buttons, so a mount left half-rebuilt would read out of bounds.
        const auto walk_mounts = [&] {
            Frame blocked{900, 600};
            blocked.blocked = true;
            workbench.update(blocked, {});
            workbench.update(Frame{900, 600}, {});
        };
        std::string message;
        try { workbench.place_view_header(bad, 0, 0, 300, 40, "hdr", false); }
        catch (const std::invalid_argument& error) { message = error.what(); }
        check(message == "Unknown icon: nope", "An unknown header icon did not throw");
        walk_mounts();
        message.clear();
        try { workbench.place_action_bar("bar", {0, 0, 200, 32}, bar_bad); }
        catch (const std::invalid_argument& error) { message = error.what(); }
        check(message == "Unknown icon: nope", "An unknown action bar icon did not throw");
        walk_mounts();
        workbench.place_view_header(good, 0, 0, 300, 40, "hdr", false);
        workbench.place_action_bar("bar", {0, 0, 200, 32}, bar_good);
    }
    auto options = sample_options(font);
    options.controls.push_back({"bad-icon", Section::Toolbar, 0, "$(nope)"});
    std::string message;
    try { Workbench(window, std::move(options)); }
    catch (const std::invalid_argument& error) { message = error.what(); }
    check(message == "Unknown icon: nope", "An unknown control icon did not throw");
    // A glyph shaped as one token throws unless it names a known icon, whatever characters the name holds.
    for (const std::string glyph : {"$(chevron-right)", "$(Search)", "$(chevron right)"}) {
        auto malformed = sample_options(font);
        malformed.controls.clear();
        malformed.controls.push_back({"bad-shape", Section::Toolbar, 0, glyph});
        message.clear();
        try { Workbench(window, std::move(malformed)); }
        catch (const std::invalid_argument& error) { message = error.what(); }
        check(message == "Unknown icon: " + glyph.substr(2, glyph.size() - 3), "A malformed icon glyph did not throw");
    }
    // An escaped token in a glyph shows its literal text without the backslash.
    {
        auto literal = sample_options(font);
        literal.controls.clear();
        literal.controls.push_back({"escaped-glyph", Section::Toolbar, 0, "\\$(search)"});
        Workbench workbench(window, std::move(literal));
        workbench.update(Frame{900, 600}, std::vector<ControlState>(1));
        auto* button = document()->GetElementById("escaped-glyph");
        auto* caption = button ? rmlui_dynamic_cast<Rml::ElementText*>(button->GetChild(0)) : nullptr;
        check(caption && icons_in(button).empty() && caption->GetText() == "$(search)",
            "An escaped glyph did not show the literal $(search)");
    }
    std::puts("Glyphs and labels rendered $(name) icons");
}

#ifdef _WIN32
// The custom title bar on the hidden window: the client area takes the caption and keeps the native resize borders,
// WM_NCHITTEST follows the bar, the window controls are buttons named through Translate and the command center is one
// pill. Minimizing, maximizing and restoring are not automated, because each would show the hidden window on the
// desktop. The frame uses scale 1 whatever the monitor's, so the pill's compact threshold does not depend on it.
void verify_custom_title_bar(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto* native = glfwGetWin32Window(window);
    struct WindowFrame { RECT outer{}, inner{}; POINT origin{}; };
    const auto window_frame = [&] {
        WindowFrame state;
        GetWindowRect(native, &state.outer);
        GetClientRect(native, &state.inner);
        ClientToScreen(native, &state.origin);
        return state;
    };
    const auto before = window_frame();
    const auto dark_frame = [&] {
        BOOL dark = FALSE;
        return SUCCEEDED(DwmGetWindowAttribute(native, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark)) && dark;
    };
    const auto inside = [](const Rect& inner, const Rect& outer) {
        return inner.width > 0 && inner.x >= outer.x - .5f && inner.y >= outer.y - .5f &&
            inner.x + inner.width <= outer.x + outer.width + .5f &&
            inner.y + inner.height <= outer.y + outer.height + .5f;
    };
    const auto about = [](float a, float b) { return std::abs(a - b) <= .5f; };
    check(before.origin.y > before.outer.top, "The hidden window had no native caption before the title bar check");
    {
        auto options = check_options(font);
        options.controls.push_back({"toggle-panel", Section::Toolbar, 0, "$(dock_to_bottom)"});
        options.title_bar = TitleBar::Custom;
        std::vector<ControlState> states(options.controls.size());
        states.back() = {"Toggle Panel"};
        Workbench workbench(window, std::move(options));
        // client_covers_caption: the client starts at the window's top edge and keeps the native side borders.
        const auto custom = window_frame();
        check(custom.origin.y == custom.outer.top, "The custom frame left the caption outside the client area");
        check(custom.inner.right == before.inner.right && custom.origin.x - custom.outer.left ==
            before.origin.x - before.outer.left, "The custom frame did not keep the native side borders");

        Frame frame;
        glfwGetWindowSize(window, &frame.width, &frame.height);
        workbench.update(frame, states);
        TitleBarContent content;
        content.app_icon = "$(code)";
        content.labels = {"Search files", "Search", "Show and Run Commands", "Commands"};
        content.layout_controls = {"toggle-panel"};
        const auto translate = [](std::string_view text) { return "[" + std::string(text) + "]"; };
        const float bar = workbench.place_title_bar(content, translate);
        check(about(bar, 35 * frame.scale), "The title bar is not 35 px tall");
        check(dark_frame(), "The dark theme left the window frame light");

        // hit_test_messages
        const auto hit = [&](float x, float y) {
            POINT point{static_cast<LONG>(x), static_cast<LONG>(y)};
            ClientToScreen(native, &point);
            return SendMessageW(native, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
        };
        const auto hit_center = [&](const Rect& box) { return hit(box.x + box.width / 2, box.y + box.height / 2); };
        const auto pill = workbench.view_header_bounds(command_center_mount);
        const auto minimize = workbench.bounds(window_minimize_id), maximize = workbench.bounds(window_maximize_id);
        const auto close = workbench.bounds(window_close_id);
        const auto layout = workbench.bounds(title_bar_control("toggle-panel"));
        check(pill.width > 0 && minimize.width > 0 && maximize.width > 0 && close.width > 0 && layout.width > 0,
            "The custom title bar did not place its pill, layout control and window controls");
        check(hit((35 * frame.scale + pill.x) / 2, bar / 2) == HTCAPTION, "The empty title bar is not a caption");
        check(hit_center(maximize) == HTMAXBUTTON, "The maximize button is not HTMAXBUTTON");
        check(hit_center(close) == HTCLIENT, "The close button is not client area");
        check(hit((35 * frame.scale + pill.x) / 2, 1) == HTTOP, "The bar's top edge does not resize");
        glfwSetWindowAttrib(window, GLFW_RESIZABLE, GLFW_FALSE);
        const auto fixed_hit = hit((35 * frame.scale + pill.x) / 2, 1);
        glfwSetWindowAttrib(window, GLFW_RESIZABLE, GLFW_TRUE);
        check(fixed_hit == HTCAPTION, "A fixed-size caption still reports a resize hit");
        const LONG left_edge = (custom.outer.left + custom.origin.x) / 2;
        const LONG middle = (custom.outer.top + custom.outer.bottom) / 2;
        check(SendMessageW(native, WM_NCHITTEST, 0, MAKELPARAM(left_edge, middle)) == HTLEFT,
            "The native left border does not resize");
        check(hit(2, frame.height / 2.f) == HTCLIENT, "The client's left edge is a resize band");
        check(hit_center(minimize) == HTCLIENT && hit_center(pill) == HTCLIENT && hit_center(layout) == HTCLIENT,
            "An interactive title bar part is not client area");
        check(hit(frame.width / 2.f, frame.height / 2.f) == HTCLIENT,
            "The area below the title bar is not client area");

        // maximized_client_area_insets
        const auto dpi = GetDpiForWindow(native);
        const float border = static_cast<float>(GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) +
            GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi));
        const Rect proposed{-border, -border, 1920 + 2 * border, 1040 + 2 * border};
        const Rect native_client{0, 23, 1920, 1017};
        const auto maximized = caption_free_client_area(proposed, native_client, true, border);
        check(maximized.x == 0 && maximized.y == 0 && maximized.width == 1920 && maximized.height == 1040,
            "A maximized window's client area is not inset by the frame size");
        const auto taskbar = caption_free_client_area(proposed, native_client, true, border, TaskbarEdge::Bottom);
        check(taskbar.height == 1038, "A maximized window covers an auto-hide taskbar's edge");
        const auto restored = caption_free_client_area(proposed, native_client, false, border);
        check(restored.x == 0 && restored.y == proposed.y && restored.width == 1920 && restored.height == 1040 + border,
            "A restored window's client area does not take only the caption");

        // window_controls_are_accessible
        auto* document = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
        const std::pair<const char*, const char*> controls[] = {
            {window_minimize_id, "[Minimize]"}, {window_maximize_id, "[Maximize]"}, {window_close_id, "[Close]"}};
        for (const auto& [id, name] : controls) {
            auto* button = document->GetElementById(id);
            check(button && button->GetTagName() == "button" &&
                button->GetAttribute<Rml::String>("aria-label", "") == name,
                "A window control is not a button named through Translate");
            const auto box = workbench.bounds(id);
            check(about(box.width, 46 * frame.scale) && box.y == 0, "A window control is not 46 px wide at the top");
            check(workbench.focus_control(id) && workbench.focused_control() == id,
                "A window control cannot take focus");
        }
        workbench.clear_focus();
        check(about(close.x + close.width, static_cast<float>(frame.width)), "The close button does not end the bar");

        // command_center_is_one_pill
        const auto search_id = command_center_control(CommandCenterAction::QuickOpen);
        const auto palette_id = command_center_control(CommandCenterAction::CommandPalette);
        auto* pill_element = document->GetElementById(std::string("rmlui-view-header-") + command_center_mount);
        const auto in_pill = [&](const std::string& id) {
            for (auto* element = document->GetElementById(id); element; element = element->GetParentNode())
                if (element == pill_element) return true;
            return false;
        };
        check(pill_element && in_pill(search_id) && in_pill(palette_id),
            "The command center's parts are not in one pill");
        const auto search = workbench.bounds(search_id), palette = workbench.bounds(palette_id);
        check(inside(search, pill) && inside(palette, pill) && search.x + search.width <= palette.x + .5f,
            "The search label and the palette button do not share the pill");
        const float target = design_metric(*document, "--size-pointer-target") * frame.scale;
        check(about(pill.height, design_metric(*document, "--size-command-center") * frame.scale) &&
            about(palette.width, workbench.control_size()) && search.height >= target && palette.height >= target,
            "The pill did not preserve both command targets inside its border");
        const float pill_inset = std::round((frame.width - .38f * frame.width) / 2);
        check(about(pill.width, std::min(frame.width - 2 * pill_inset, 600 * frame.scale)) &&
            about(pill.x + pill.width / 2, frame.width / 2.f), "The pill is not centered at min(38 %, 600 px) wide");
        Rml::ElementList icons;
        document->GetElementById(search_id)->GetElementsByClassName(icons, "icon");
        check(icons.size() == 1 && about(icons.front()->GetBox().GetSize(Rml::BoxArea::Border).y, 14 * frame.scale),
            "The command center's search icon is not 14 px");
        icons.clear();
        document->GetElementById(palette_id)->GetElementsByClassName(icons, "icon");
        check(icons.size() == 1, "The palette button is not drawn as an icon");
        check(pill.width >= 272 * frame.scale &&
            document->GetElementById(search_id)->GetInnerRML().find("Search files") != std::string::npos,
            "The wide pill does not show the full search label");
        // A narrow window shows the compact label, still after the 14 px search icon.
        auto narrow = frame;
        narrow.width = 600;
        workbench.update(narrow, states);
        workbench.place_title_bar(content, translate);
        check(workbench.view_header_bounds(command_center_mount).width < 272 * narrow.scale &&
            document->GetElementById(search_id)->GetInnerRML().find("Search files") == std::string::npos,
            "The narrow pill does not show the compact search label");
        icons.clear();
        document->GetElementById(search_id)->GetElementsByClassName(icons, "icon");
        check(icons.size() == 1 && about(icons.front()->GetBox().GetSize(Rml::BoxArea::Border).y, 14 * narrow.scale),
            "The compact pill's search icon is not 14 px");
        workbench.update(frame, states);
        workbench.place_title_bar(content, translate);
        std::function<bool(Rml::Element*)> angle_text = [&](Rml::Element* element) {
            if (const auto* text = rmlui_dynamic_cast<Rml::ElementText*>(element))
                if (text->GetText().find('>') != std::string::npos) return true;
            for (int i = 0; i < element->GetNumChildren(); ++i)
                if (angle_text(element->GetChild(i))) return true;
            return false;
        };
        check(!angle_text(document), "The workbench document still shows \">\" text");

        // The layout control reports its ID, and the close button asks the window to close.
        const auto click = [&](const Rect& box) {
            Input pointer{box.x + box.width / 2, box.y + box.height / 2};
            pointer.down = true;
            workbench.input(pointer);
            pointer.down = false;
            pointer.up = true;
            workbench.input(pointer);
        };
        workbench.take_commands();
        click(layout);
        const auto commands = workbench.take_commands();
        check(commands.size() == 1 && commands.front() == "toggle-panel", "The layout control did not report its ID");
        check(about(layout.width, workbench.control_size()), "The layout control did not use the control size");
        click(close);
        check(glfwWindowShouldClose(window), "The close button did not ask the window to close");
        glfwSetWindowShouldClose(window, GLFW_FALSE);
        workbench.input({-1, -1});

        // Repeated layout controls are rejected before anything changes.
        auto repeated = content;
        repeated.layout_controls = {"toggle-panel", "toggle-panel"};
        std::string rejected;
        try { workbench.place_title_bar(repeated, translate); }
        catch (const std::invalid_argument& error) { rejected = error.what(); }
        check(rejected == "Duplicate title bar control: toggle-panel", "Repeated title bar controls were accepted");
        Rml::ElementList layout_buttons;
        document->GetElementsByClassName(layout_buttons, "title-bar-layout-control");
        check(layout_buttons.size() == 1, "A rejected title bar changed the layout controls");

        // A part placed over the bar's empty area takes the pointer, also after a reload.
        const std::vector<ViewHeaderItem> probe{{ViewHeaderAction::View, "probe", "Probe", 0, true}};
        const Rect over{35 * frame.scale + 4, 4, std::max(8.f, pill.x - 35 * frame.scale - 8), 24};
        workbench.place_view_header(probe, over.x, over.y, over.width, 0, "over-bar");
        check(workbench.reload(), "The workbench did not reload");
        workbench.update(frame, states);
        workbench.place_title_bar(content, translate);
        workbench.place_view_header(probe, over.x, over.y, over.width, 0, "over-bar");
        workbench.take_view_commands("over-bar");
        click({over.x, over.y, 8, 8});
        check(!workbench.take_view_commands("over-bar").empty(), "The title bar took the pointer from a part over it");
        workbench.hide_view_header("over-bar");
        workbench.input({-1, -1});

        frame.light = true;
        workbench.update(frame, states);
        workbench.place_title_bar(content, translate);
        check(!dark_frame(), "The light theme left the window frame dark");
    }
    const auto after = window_frame();
    check(after.origin.y > after.outer.top && after.inner.right == before.inner.right,
        "Destroying the workbench did not restore the native frame");
    check(!IsWindowVisible(native), "The title bar check showed the hidden window");
    check_no_messages();
    std::puts("Custom title bar passed frame, hit testing, window controls and the command center pill");
}
#endif

// The example host's menu bar. It opens each request as a Menu Quick Pick that lists the actions on the request's
// surface, grouped by placement group. The collapsed title lists the top-level menus, and choosing one opens it in
// place.
struct MenuBarHost {
    Workbench& workbench;
    const ActionRegistry& actions;
    std::vector<MenuBarMenu> menus;
    std::optional<MenuBarRequest> request;
    std::vector<ActionPresentation> presented;
    std::vector<std::string> groups;
    std::vector<std::string> invoked;

    bool open(MenuBarRequest next) {
        presented.clear();
        groups.clear();
        if (next.surface != menu_bar_surface) {
            presented = actions.actions_at(next.surface);
            for (const auto& action : presented) groups.push_back(std::to_string(action.group));
        }
        request.reset();
        if (!workbench.open_menu_bar_menu(next, {"Menu", "No commands."})) return false;
        request = std::move(next);
        return true;
    }

    std::vector<CommandContribution> items() const {
        std::vector<CommandContribution> result;
        if (request && request->surface == menu_bar_surface) {
            for (const auto& menu : menus) result.push_back({menu.id, menu.title, {}, {}});
            return result;
        }
        for (std::size_t i = 0; i < presented.size(); ++i) {
            const auto& action = presented[i];
            result.push_back({action.definition.id, action.definition.title, groups[i], action.definition.shortcut,
                action.status.enabled, {}, action.status.disabled_reason, {}, 0, action.status.checked});
        }
        return result;
    }

    // Takes the frame's request, then the open menu's result, then opens the next menu and places it. Notes drains
    // in the same order: the result closes a menu before the menu that replaces it opens.
    void present(const Rect& limits) {
        auto next = workbench.take_menu_bar_request();
        if (auto result = request ? workbench.take_quick_pick_result() : std::nullopt) {
            const auto chosen = std::find_if(menus.begin(), menus.end(), [&](const auto& menu) {
                return request->surface == menu_bar_surface && menu.id == result->id;
            });
            if (chosen != menus.end()) {
                if (!next) next = MenuBarRequest{chosen->id, chosen->surface, request->anchor, request->keyboard};
            } else if (!result->dismissed() && actions.invoke(result->id)) {
                invoked.push_back(result->id);
            }
        }
        if (next) open(std::move(*next));
        if (!workbench.quick_pick_open()) request.reset();
        if (request) workbench.place_view_menu(items(), request->anchor, limits);
    }
};

#ifdef _WIN32
// The menu bar inside the custom title bar: titles are menu items registered as interactive for hit testing, a
// click, the keyboard and Alt alone open and move between menus, Escape closes a menu and then leaves the bar, and a
// narrow bar collapses its titles into one that keeps clear of the window controls and the command center.
void verify_menu_bar(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto* native = glfwGetWin32Window(window);
    const auto about = [](float a, float b) { return std::abs(a - b) <= .5f; };
    const auto overlaps = [](const Rect& a, const Rect& b) {
        return a.width > 0 && b.width > 0 && a.x < b.x + b.width && b.x < a.x + a.width &&
            a.y < b.y + b.height && b.y < a.y + a.height;
    };
    auto options = check_options(font);
    options.controls.push_back({"toggle-panel", Section::Toolbar, 0, "$(dock_to_bottom)"});
    options.title_bar = TitleBar::Custom;
    std::vector<ControlState> states(options.controls.size());
    states.back() = {"Toggle Panel"};
    Workbench workbench(window, std::move(options));
    ActionRegistry actions;
    const auto action = [&](const char* id, const char* title, const char* surface, int group, int order) {
        actions.add({id, title, "", "", "", {{surface, group, order}}}, [] {});
    };
    action("file.new", "New Text File", "menubar.file", 1, 1);
    action("file.open", "Open File...", "menubar.file", 1, 2);
    action("file.exit", "Exit", "menubar.file", 9, 1);
    action("edit.undo", "Undo", "menubar.edit", 1, 1);
    action("edit.redo", "Redo", "menubar.edit", 1, 2);
    action("view.palette", "Command Palette...", "menubar.view", 1, 1);

    Frame frame;
    glfwGetWindowSize(window, &frame.width, &frame.height);
    ColorCustomizations colors;
    colors["menubar.selectionBackground"] = ThemeColor{30, 160, 90, 1};
    workbench.set_color_customizations(colors);
    workbench.update(frame, states);
    TitleBarContent content;
    content.app_icon = "$(code)";
    content.labels = {"Search files", "Search", "Show and Run Commands", "Commands"};
    content.layout_controls = {"toggle-panel"};
    content.menus = {{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"},
        {"view", "View", "menubar.view"}};
    MenuBarHost host{workbench, actions, content.menus};
    const auto translate = [](std::string_view text) { return "[" + std::string(text) + "]"; };
    const float bar = workbench.place_title_bar(content, translate);
    // The rail and the toolbar go below the bar, where they cannot take its pointer.
    workbench.place_rail(0, bar, frame.height - bar);
    workbench.place_toolbar(workbench.rail_width(), bar, frame.width - workbench.rail_width());
    const Rect limits{8, 8, frame.width - 16.f, frame.height - 16.f};

    // Titles follow the app icon in a menu bar, and the frame treats them as client area.
    auto* document = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    const auto file = workbench.bounds(menu_bar_title("file")), edit = workbench.bounds(menu_bar_title("edit"));
    const auto view = workbench.bounds(menu_bar_title("view"));
    check(file.width > 0 && edit.width > 0 && view.width > 0, "The menu bar did not place its titles");
    check(about(file.x, 35 * frame.scale) && file.x + file.width <= edit.x + .5f && edit.x + edit.width <= view.x + .5f,
        "The menu titles do not follow the app icon in order");
    check(about(file.height, workbench.control_size()) && about(file.y + file.height / 2, bar / 2),
        "A menu title is not control-height and centered in the bar");
    auto* file_title = document->GetElementById(menu_bar_title("file"));
    check(file_title && file_title->GetAttribute<Rml::String>("role", "") == "menuitem" &&
        file_title->GetAttribute<Rml::String>("aria-haspopup", "") == "true" &&
        file_title->GetParentNode()->GetAttribute<Rml::String>("role", "") == "menubar",
        "The menu titles are not menu items in a menu bar");
    check(about(file_title->GetComputedValues().font_size(), 13 * frame.scale) &&
        about(file_title->GetBox().GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Left) +
            file_title->GetBox().GetEdge(Rml::BoxArea::Border, Rml::BoxEdge::Left), 8 * frame.scale),
        "A menu title is not 13 px text with 8 px sides");
    check(about(file_title->GetBox().GetSize(Rml::BoxArea::Content).x,
        static_cast<float>(Rml::ElementUtilities::GetStringWidth(file_title, "File"))),
        "A menu title is not as wide as its text");
    const auto hit = [&](const Rect& box) {
        POINT point{static_cast<LONG>(box.x + box.width / 2), static_cast<LONG>(box.y + box.height / 2)};
        ClientToScreen(native, &point);
        return SendMessageW(native, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
    };
    check(hit(file) == HTCLIENT && hit(view) == HTCLIENT, "A menu title is caption to the window frame");

    // Clicking File requests menubar.file anchored at its title; the host lists the surface's actions under it.
    const auto click = [&](const Rect& box) {
        Input pointer{box.x + box.width / 2, box.y + box.height / 2};
        pointer.down = true;
        workbench.input(pointer);
        pointer.down = false;
        pointer.up = true;
        workbench.input(pointer);
    };
    click(file);
    const auto request = workbench.take_menu_bar_request();
    check(request && request->menu == "file" && request->surface == "menubar.file" && !request->keyboard &&
        about(request->anchor.x, file.x) && about(request->anchor.y, file.y) &&
        about(request->anchor.width, file.width), "Clicking File did not request menubar.file under its title");
    check(!workbench.take_menu_bar_request(), "One click requested two menus");
    host.open(*request);
    host.present(limits);
    const auto first = workbench.quick_pick_bounds("file.new");
    check(first.width > 0 && workbench.quick_pick_bounds("file.open").width > 0 &&
        workbench.quick_pick_bounds("file.exit").width > 0 && workbench.quick_pick_bounds("edit.undo").width == 0,
        "The File menu does not list the actions on menubar.file");
    const auto popup = workbench.place_view_menu(host.items(), host.request->anchor, limits);
    check(about(popup.x, file.x) && about(popup.y, file.y + file.height),
        "The File menu does not open at its title's left edge, below it");
    check(file_title->IsClassSet("open"), "The open menu's title is not drawn open");
    render_frame(workbench, frame);
    const auto fill = read_pixel(frame, file.x + 2, file.y + file.height / 2);
    check(close_to(fill, {30, 160, 90}), "The open title does not draw menubar.selectionBackground");

    // Right in the open menu requests Edit by keyboard; the host's Edit menu starts with keyboard selection.
    QuickPickInput keys;
    keys.pointer = {file.x + file.width / 2, file.y + file.height / 2};
    keys.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(keys);
    const auto right = workbench.take_menu_bar_request();
    check(right && right->menu == "edit" && right->surface == "menubar.edit" && right->keyboard &&
        about(right->anchor.x, edit.x), "Right in the File menu did not request menubar.edit");
    host.open(*right);
    host.present(limits);
    check(workbench.quick_pick_bounds("edit.undo").width > 0 && workbench.quick_pick_bounds("file.new").width == 0,
        "The Edit menu does not list the actions on menubar.edit");
    check(!file_title->IsClassSet("open") && document->GetElementById(menu_bar_title("edit"))->IsClassSet("open"),
        "Moving to Edit left File drawn open");
    keys.keys.clear();
    workbench.input_quick_pick(keys);
    auto* picker = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById("quick-pick");
    check(picker && picker->IsClassSet("keyboard"), "A menu opened by keyboard does not start in keyboard mode");

    // Escape closes the menu and returns focus to its title; Escape on the title leaves the bar.
    keys.keys = {QuickPickKey::Dismiss};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(!workbench.quick_pick_open() && !host.request, "Escape did not close the Edit menu");
    check(workbench.menu_bar_focused() && workbench.focused_control() == menu_bar_title("edit") &&
        !document->GetElementById(menu_bar_title("edit"))->IsClassSet("open"),
        "Closing a menu with Escape did not return focus to its title");
    Input key{-1, -1};
    key.collection_navigation = CollectionNavigation::Right;
    workbench.input(key);
    check(workbench.focused_control() == menu_bar_title("view"), "Right did not move to the next title");
    key.collection_navigation = CollectionNavigation::Right;
    workbench.input(key);
    check(workbench.focused_control() == menu_bar_title("file"), "Right on the last title did not wrap to the first");
    key.collection_navigation = CollectionNavigation::Left;
    workbench.input(key);
    check(workbench.focused_control() == menu_bar_title("view"), "Left on the first title did not wrap to the last");
    key.collection_navigation = CollectionNavigation::Next;
    workbench.input(key);
    const auto down = workbench.take_menu_bar_request();
    check(down && down->menu == "view" && down->keyboard, "Down on a focused title did not request its menu");
    host.open(*down);
    host.present(limits);
    keys.keys = {QuickPickKey::Accept};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(host.invoked == std::vector<std::string>{"view.palette"} && !workbench.quick_pick_open(),
        "Enter in the View menu did not invoke its first action");
    check(!workbench.menu_bar_focused(), "Choosing an action kept the menu bar focused");
    check(workbench.focus_menu_bar() && workbench.focused_control() == menu_bar_title("file"),
        "Alt did not focus the first menu title");
    key = {-1, -1};
    key.enter = true;
    workbench.input(key);
    const auto enter = workbench.take_menu_bar_request();
    check(enter && enter->menu == "file" && enter->keyboard && !workbench.take_menu_bar_request(),
        "Enter on a focused title did not request its menu once");
    key = {-1, -1};
    key.escape = true;
    workbench.input(key);
    check(!workbench.menu_bar_focused() && workbench.focused_control().empty(),
        "Escape on a title did not leave the bar");

    // With a menu open, the pointer over another title opens that menu.
    click(file);
    host.present(limits);
    keys = {};
    keys.pointer = {file.x + file.width / 2, file.y + file.height / 2};
    workbench.input_quick_pick(keys);
    keys.pointer = {view.x + view.width / 2, view.y + view.height / 2};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(host.request && host.request->menu == "view" && workbench.quick_pick_bounds("view.palette").width > 0,
        "The pointer over View did not open the View menu");
    workbench.close_quick_pick();
    host.present(limits);
    workbench.input({-1, -1});

    // Only open_menu_bar_menu() gives a menu the menu bar's behavior. A view menu opened while a request is pending
    // gets none of it, a request opened a frame late keeps it, and a stale request opens nothing.
    click(file);
    const auto pending = workbench.take_menu_bar_request();
    check(pending && pending->menu == "file", "Clicking File did not request its menu");
    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    const Rect overflow{600, 100, 20, 20};
    const auto plain = workbench.place_view_menu({{"a", "Go", "", ""}}, overflow, limits);
    check(about(plain.x + plain.width, overflow.x + overflow.width) && !file_title->IsClassSet("open"),
        "A view menu opened beside a menu bar request took the menu bar's placement");
    keys = {};
    keys.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(keys);
    check(workbench.quick_pick_open() && !workbench.take_menu_bar_request(),
        "Right in a view menu requested a menu bar menu");
    workbench.close_quick_pick();
    workbench.update(frame, states);
    workbench.place_title_bar(content, translate);
    check(host.open(*pending) && file_title->IsClassSet("open"), "A request opened a frame late lost its menu");
    host.present(limits);
    workbench.input_quick_pick(keys);
    const auto late = workbench.take_menu_bar_request();
    check(late && late->menu == "edit", "Right in a menu opened a frame late did not request Edit");
    workbench.close_quick_pick();
    host.present(limits);
    auto stale = *pending;
    stale.menu = "gone";
    auto moved = *pending;
    moved.surface = "menubar.edit";
    check(!workbench.open_menu_bar_menu(stale, {}) && !workbench.open_menu_bar_menu(moved, {}) &&
        !workbench.quick_pick_open(), "A stale menu bar request opened a menu");
    workbench.input({-1, -1});

    // Alt alone through GlfwInput toggles the menu bar; Alt with another key, such as Alt+F4, does not. Leaving the
    // bar returns focus where Alt found it: a workbench control or a focused content field.
    {
        auto* content_context = Rml::CreateContext("menu-bar-content", {frame.width, frame.height});
        auto* content_document = content_context->LoadDocumentFromMemory("<rml><head><style>"
            "body { font-family: \"Workbench Sans\"; } input { display: block; width: 100px; height: 20px; }"
            "</style></head><body><input id=\"field\" type=\"text\" /></body></rml>");
        check(content_document != nullptr, "The content document did not load");
        content_document->Show();
        auto* field = content_document->GetElementById("field");
        {
            GlfwInput input(window, workbench, *content_context);
            auto* callback = glfwSetKeyCallback(window, nullptr);
            glfwSetKeyCallback(window, callback);
            const auto alt = [&](int action, int mods) { callback(window, GLFW_KEY_LEFT_ALT, 0, action, mods); };
            const auto tap = [&](int key) {
                callback(window, key, 0, GLFW_PRESS, key == GLFW_KEY_LEFT_ALT ? GLFW_MOD_ALT : 0);
                callback(window, key, 0, GLFW_RELEASE, 0);
            };
            alt(GLFW_PRESS, GLFW_MOD_ALT);
            alt(GLFW_RELEASE, 0);
            check(workbench.menu_bar_focused(), "Alt alone did not focus the menu bar");
            alt(GLFW_PRESS, GLFW_MOD_ALT);
            alt(GLFW_RELEASE, 0);
            check(!workbench.menu_bar_focused(), "Alt alone did not leave the focused menu bar");
            alt(GLFW_PRESS, GLFW_MOD_ALT);
            callback(window, GLFW_KEY_F4, 0, GLFW_PRESS, GLFW_MOD_ALT);
            callback(window, GLFW_KEY_F4, 0, GLFW_RELEASE, GLFW_MOD_ALT);
            alt(GLFW_RELEASE, 0);
            check(!workbench.menu_bar_focused(), "Alt+F4 focused the menu bar");

            check(workbench.focus_control("toggle-details"), "The toolbar control could not take focus");
            tap(GLFW_KEY_LEFT_ALT);
            check(workbench.focused_control() == menu_bar_title("file"), "Alt did not move focus to the menu bar");
            tap(GLFW_KEY_ESCAPE);
            check(workbench.focused_control() == "toggle-details",
                "Escape on the menu bar did not return focus to the toolbar control");
            tap(GLFW_KEY_LEFT_ALT);
            tap(GLFW_KEY_LEFT_ALT);
            check(workbench.focused_control() == "toggle-details",
                "Alt again did not return focus to the toolbar control");
            workbench.clear_focus();
            field->Focus();
            check(content_context->GetFocusElement() == field, "The content field could not take focus");
            tap(GLFW_KEY_LEFT_ALT);
            check(workbench.menu_bar_focused() && content_context->GetFocusElement() != field,
                "Alt did not take focus from the content field");
            tap(GLFW_KEY_ESCAPE);
            check(!workbench.menu_bar_focused() && content_context->GetFocusElement() == field,
                "Escape on the menu bar did not return focus to the content field");
            // A menu closed without a choice leaves the bar and returns focus too.
            tap(GLFW_KEY_LEFT_ALT);
            tap(GLFW_KEY_DOWN);
            host.present(limits);
            check(workbench.quick_pick_open(), "Down on the File title did not open its menu");
            workbench.input_quick_pick({{5, frame.height - 5.f, 0, true}});
            host.present(limits);
            tap(GLFW_KEY_LEFT_SHIFT);
            check(!workbench.quick_pick_open() && !workbench.menu_bar_focused() &&
                content_context->GetFocusElement() == field,
                "A menu closed without a choice did not return focus to the content field");
        }
        Rml::RemoveContext("menu-bar-content");
    }

    // The focus Alt found survives a whole menu bar session, whatever order the host drains in: switching menus
    // keeps it, and only leaving the bar returns it, once.
    const auto picker_keys = [&](std::vector<QuickPickKey> pressed) {
        QuickPickInput event;
        event.pointer = {-1, -1};
        event.keys = std::move(pressed);
        workbench.input_quick_pick(event);
        host.present(limits);
    };
    const auto bar_key = [&](CollectionNavigation navigation, bool enter, bool escape) {
        Input event{-1, -1};
        event.collection_navigation = navigation;
        event.enter = enter;
        event.escape = escape;
        workbench.input(event);
        host.present(limits);
    };
    const auto switch_session = [&](const char* returned) {
        check(workbench.focus_menu_bar() && !workbench.take_menu_bar_return(), "Alt did not enter the menu bar");
        bar_key(CollectionNavigation::Next, false, false);
        check(host.request && host.request->menu == "file" && !workbench.take_menu_bar_return(),
            "Down did not open the File menu");
        picker_keys({QuickPickKey::Right});
        check(host.request && host.request->menu == "edit" && workbench.quick_pick_open() &&
            !workbench.take_menu_bar_return() && workbench.focused_control() != returned,
            "Switching to the Edit menu left the menu bar");
        picker_keys({QuickPickKey::Dismiss});
        check(workbench.focused_control() == menu_bar_title("edit") && !workbench.take_menu_bar_return(),
            "Escape in the Edit menu did not return to its title");
        bar_key(CollectionNavigation::None, false, true);
    };
    check(workbench.focus_control("toggle-details"), "The toolbar control could not take focus");
    switch_session("toggle-details");
    check(workbench.focused_control() == "toggle-details" && !workbench.take_menu_bar_return(),
        "Leaving the bar after switching menus did not return focus to the toolbar control");
    workbench.clear_focus();
    switch_session("");
    check(workbench.focused_control().empty() && workbench.take_menu_bar_return() && !workbench.take_menu_bar_return(),
        "Leaving the bar after switching menus did not return focus to the host once");
    // A switch whose menu never opens ends the session after a frame.
    check(workbench.focus_control("toggle-details") && workbench.focus_menu_bar(), "Alt did not enter the menu bar");
    bar_key(CollectionNavigation::Next, false, false);
    QuickPickInput switch_right;
    switch_right.pointer = {-1, -1};
    switch_right.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(switch_right);
    check(workbench.take_quick_pick_result() && workbench.take_menu_bar_request(), "Right did not request Edit");
    host.present(limits);
    workbench.update(frame, states);
    check(workbench.menu_bar_focused(), "A switch left the bar before its menu could open");
    workbench.update(frame, states);
    check(workbench.focused_control() == "toggle-details", "A switch whose menu never opened kept the menu bar");
    workbench.place_title_bar(content, translate);
    workbench.input({-1, -1});

    // narrow_title_bar_keeps_controls_clear
    auto narrow = frame;
    narrow.width = 360;
    workbench.update(narrow, states);
    workbench.place_title_bar(content, translate);
    const auto more = workbench.bounds(application_menu_id);
    check(more.width > 0 && workbench.bounds(menu_bar_title("file")).width == 0 &&
        workbench.bounds(menu_bar_title("view")).width == 0, "The narrow bar did not collapse its titles into one");
    check(about(more.x, 35 * narrow.scale) && about(more.width, 38 * narrow.scale),
        "The collapsed title is not 38 px wide after the app icon");
    auto* more_title = document->GetElementById(application_menu_id);
    check(more_title->GetAttribute<Rml::String>("role", "") == "menuitem" &&
        more_title->GetAttribute<Rml::String>("aria-label", "") == "[Application Menu]",
        "The collapsed title is not a menu item named through Translate");
    const auto pill = workbench.view_header_bounds(command_center_mount);
    const auto layout = workbench.bounds(title_bar_control("toggle-panel"));
    for (const auto* id : {window_minimize_id, window_maximize_id, window_close_id}) {
        const auto control = workbench.bounds(id);
        check(control.width > 0 && !overlaps(more, control) && !overlaps(pill, control),
            "A menu title or the command center overlaps the window controls");
    }
    check(!overlaps(more, pill) && !overlaps(pill, layout) && !overlaps(more, layout),
        "The collapsed title, the command center and the layout control overlap");
    check(hit(more) == HTCLIENT, "The collapsed title is caption to the window frame");
    click(more);
    const auto collapsed = workbench.take_menu_bar_request();
    check(collapsed && collapsed->menu.empty() && collapsed->surface == menu_bar_surface,
        "The collapsed title did not request the menubar surface");
    host.open(*collapsed);
    host.present(limits);
    check(workbench.quick_pick_bounds("file").width > 0 && workbench.quick_pick_bounds("view").width > 0,
        "The collapsed menu does not list the top-level menus");
    keys = {};
    keys.keys = {QuickPickKey::Down, QuickPickKey::Accept};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(workbench.quick_pick_bounds("edit.undo").width > 0, "Choosing Edit in the collapsed menu did not open it");
    // The chosen menu keeps the menu bar's behavior at the collapsed title.
    const auto chosen = workbench.place_view_menu(host.items(), host.request->anchor, limits);
    check(about(chosen.x, more.x) && about(chosen.y, more.y + more.height) && more_title->IsClassSet("open"),
        "The menu chosen in the collapsed menu lost its place under the collapsed title");
    keys.keys = {QuickPickKey::Right};
    workbench.input_quick_pick(keys);
    const auto next = workbench.take_menu_bar_request();
    check(next && next->menu == "view" && next->surface == "menubar.view" && about(next->anchor.x, more.x),
        "Right in a menu chosen in the collapsed menu did not request View");
    host.open(*next);
    host.present(limits);
    check(workbench.quick_pick_bounds("view.palette").width > 0 && more_title->IsClassSet("open"),
        "The collapsed bar did not open the View menu under its title");
    keys.keys = {QuickPickKey::Dismiss};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(!workbench.quick_pick_open() && workbench.focused_control() == application_menu_id,
        "Escape in a menu chosen in the collapsed menu did not return to the collapsed title");
    // Enter on the collapsed title carries keyboard mode into the chosen menu.
    key = {-1, -1};
    key.enter = true;
    workbench.input(key);
    host.present(limits);
    keys.keys = {QuickPickKey::Down, QuickPickKey::Accept};
    workbench.input_quick_pick(keys);
    host.present(limits);
    check(workbench.quick_pick_bounds("edit.undo").width > 0 && picker->IsClassSet("keyboard"),
        "A menu chosen by keyboard in the collapsed menu does not start in keyboard mode");
    workbench.close_quick_pick();
    host.present(limits);
    // Choosing a menu in the collapsed menu keeps the focus Alt found until the bar is left.
    const auto collapsed_session = [&](const char* returned) {
        check(workbench.focus_menu_bar() && workbench.focused_control() == application_menu_id,
            "Alt did not focus the collapsed title");
        bar_key(CollectionNavigation::None, true, false);
        check(host.request && host.request->menu.empty() && !workbench.take_menu_bar_return(),
            "Enter did not open the collapsed menu");
        picker_keys({QuickPickKey::Down, QuickPickKey::Accept});
        check(host.request && host.request->menu == "edit" && workbench.quick_pick_open() &&
            !workbench.take_menu_bar_return() && workbench.focused_control() != returned,
            "Choosing Edit in the collapsed menu left the menu bar");
        picker_keys({QuickPickKey::Dismiss});
        check(workbench.focused_control() == application_menu_id && !workbench.take_menu_bar_return(),
            "Escape in the chosen menu did not return to the collapsed title");
        bar_key(CollectionNavigation::None, false, true);
    };
    check(workbench.focus_control("toggle-details"), "The toolbar control could not take focus");
    collapsed_session("toggle-details");
    check(workbench.focused_control() == "toggle-details" && !workbench.take_menu_bar_return(),
        "Leaving the collapsed bar did not return focus to the toolbar control");
    workbench.clear_focus();
    collapsed_session("");
    check(workbench.focused_control().empty() && workbench.take_menu_bar_return() && !workbench.take_menu_bar_return(),
        "Leaving the collapsed bar did not return focus to the host once");
    workbench.input({-1, -1});

    // Menu IDs are checked before anything changes, and a reload keeps the titles.
    workbench.update(frame, states);
    workbench.place_title_bar(content, translate);
    for (const auto& [menus, expected] : std::vector<std::pair<std::vector<MenuBarMenu>, std::string>>{
            {{{"file", "File", "menubar.file"}, {"file", "Again", "menubar.file"}}, "Duplicate menu bar menu: file"},
            {{{"bad id", "Bad", "menubar.bad"}}, "Invalid menu bar menu: bad id"}}) {
        auto rejected_content = content;
        rejected_content.menus = menus;
        std::string rejected;
        try { workbench.place_title_bar(rejected_content, translate); }
        catch (const std::invalid_argument& error) { rejected = error.what(); }
        check(rejected == expected, "An invalid menu bar was accepted");
    }
    check(workbench.bounds(menu_bar_title("edit")).width > 0, "A rejected menu bar changed the titles");
    check(workbench.reload(), "The workbench did not reload");
    workbench.update(frame, states);
    workbench.place_title_bar(content, translate);
    check(workbench.bounds(menu_bar_title("view")).width > 0, "A reload lost the menu titles");
    content.menus.clear();
    workbench.place_title_bar(content, translate);
    check(workbench.bounds(menu_bar_title("file")).width == 0 && workbench.bounds(application_menu_id).width == 0,
        "Removing the menus left titles in the bar");
    workbench.input({-1, -1});
    check(!IsWindowVisible(native), "The menu bar check showed the hidden window");
    check_no_messages();
    std::puts("Menu bar passed titles, hit testing, click, keyboard, Alt, Escape and the narrow bar");
}
#endif

void verify_custom_backend(GLFWwindow* window, const std::vector<unsigned char>& font) {
    for (bool custom : {false, true}) {
        std::string error;
        try {
            if (custom) Workbench(nullptr, check_options(font),
                std::make_unique<RecordingBackend>(std::make_shared<BackendCounts>()));
            else Workbench(nullptr, check_options(font));
        } catch (const std::invalid_argument& e) { error = e.what(); }
        check(error == "A GLFW window is required", "A null window was not rejected before native setup");
    }
    std::string rejected;
    try { Workbench(window, check_options(font), nullptr); }
    catch (const std::invalid_argument& error) { rejected = error.what(); }
    check(rejected == "A render backend is required", "A null render backend was accepted");
    auto counts = std::make_shared<BackendCounts>();
    {
        Workbench workbench(window, check_options(font), std::make_unique<RecordingBackend>(counts));
        workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
        workbench.place_rail(0, 0, 600);
        workbench.place_toolbar(240, 0, 660);
        workbench.render(900, 600);
        check(counts->frames == 1 && counts->ended == 1 && counts->width == 900 && counts->height == 600,
            "The workbench did not frame its render through the backend");
        check(counts->draws > 0, "The workbench drew nothing through its backend");
        auto* content = Rml::CreateContext("backend-content", {900, 600});
        workbench.render(900, 600, *content);
        counts->throw_clear = true;
        bool failed = false;
        try { workbench.render(900, 600, *content); }
        catch (const std::runtime_error& error) { failed = std::string_view(error.what()) == "Clear failed"; }
        check(failed && counts->frames == counts->ended, "A render exception left the backend frame open");
        workbench.render(900, 600, *content);
        check(counts->frames == counts->ended, "The render after a backend exception did not complete");
        Rml::RemoveContext("backend-content");
        check(counts->clears == 3, "Rendering host content did not clear through the backend");
    }
    check(counts->destroyed, "The workbench did not destroy its backend");
    for (const std::size_t bytes : {8u, 16u}) {
        auto icons = std::make_shared<BackendCounts>();
        auto options = check_options(font);
        options.controls = {{"texture", Section::Toolbar}};
        options.build_icon = [bytes](std::string_view, float, float, Color color) {
            return IconMesh{{{0, 0, 0, 0, color}, {16, 0, 1, 0, color}, {0, 16, 0, 1, color}},
                {0, 1, 2}, 2, 2, std::vector<unsigned char>(bytes, 255)};
        };
        Workbench workbench(window, std::move(options), std::make_unique<RecordingBackend>(icons));
        workbench.update(Frame{900, 600}, {{"Texture"}});
        workbench.place_toolbar(100, 100, 400);
        bool rejected = false;
        try { workbench.render(900, 600); }
        catch (const std::runtime_error&) { rejected = true; }
        check(icons->malformed_textures == 0 && rejected == (bytes == 8),
            "A short icon texture reached the renderer instead of being rejected");
        check(bytes == 8 || icons->icon_textures == 1, "A valid icon texture did not reach the renderer");
    }
    check_no_messages();
    std::puts("Workbench rendered through a host backend");
}

// Popups cast VS Code's widget shadows on a backend with layers: --vscode-shadow-xl around the Quick Pick and
// --vscode-shadow-lg around a menu, as drop-shadow filters. Each fades out within its blur and leaves the popup's own
// pixels, bounds and hit-testing as they were. Only an open popup pushes a layer.
void verify_host_owned_tabs(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
    ViewLayout layout(std::vector<ViewContribution>{});
    for (const std::string id : {"a", "b"}) {
        layout.add_container(id, ViewArea::Panel, id);
        layout.add_view({id + "-view", ViewArea::Panel, true, id}, id);
    }
    ViewHeader header(layout, ViewArea::Panel);
    auto panel = header.present();
    for (auto& item : panel) item.draggable = false;
    auto editors = editor_tab_header({{"one", "One", true}, {"two", "Two"}}, "More", "Close", false);
    for (auto& item : editors) item.draggable = false;
    workbench.place_view_header(panel, 100, 100, 500, 100, "panel", true, ViewArea::Panel);
    workbench.place_view_header(editors, 100, 300, 500, 100, "editors", true);
    const auto drag = [&](std::string_view mount, ViewHeaderAction kind, const char* first, const char* second) {
        const auto from = workbench.bounds(view_mount_control_id(mount, view_header_id(kind, first)));
        const auto to = workbench.bounds(view_mount_control_id(mount, view_header_id(kind, second)));
        check(from.width > 0 && to.width > 0, "The host-owned tabs are missing");
        workbench.input({from.x + from.width / 2, from.y + from.height / 2, 0, true}, &layout);
        workbench.input({to.x + to.width / 2, to.y + to.height / 2}, &layout);
        const bool active = workbench.view_drag_active();
        const auto marker = workbench.view_drop_indicator();
        workbench.input({to.x + to.width / 2, to.y + to.height / 2, 0, false, true}, &layout);
        check(!active && marker.width == 0 && !workbench.take_view_placement() &&
            !workbench.take_container_placement() && workbench.take_editor_tab_gestures().empty(),
            "A host-owned tab started a workbench drag");
    };
    drag("panel", ViewHeaderAction::Container, "a", "b");
    drag("editors", ViewHeaderAction::View, "one", "two");
    check_no_messages();
}

void verify_header_membership(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
    ViewLayout layout(std::vector<ViewContribution>{});
    for (const std::string id : {"a", "b"}) {
        layout.add_container(id, ViewArea::Panel, id);
        layout.add_view({id + "-view", ViewArea::Panel, true, id}, id);
    }
    layout.reveal("a-view");
    ViewHeader header(layout, ViewArea::Panel);
    const auto place = [&] {
        workbench.place_view_header(header.present(), 100, 100, 500, 100, "members", true, ViewArea::Panel);
    };
    place();
    layout.add_view({"b-second", ViewArea::Panel, true, "Second"}, "b");
    place();
    workbench.set_container_drop_zones({{ViewArea::SecondarySideBar, {700, 0, 100, 600}}});
    workbench.set_view_drop_zones({{"a", {700, 0, 100, 600}}});
    const auto from = workbench.bounds(view_mount_control_id("members", view_header_id(ViewHeaderAction::Container, "b")));
    check(from.width > 0, "The inactive container tab is missing");
    workbench.input({from.x + from.width / 2, from.y + from.height / 2, 0, true}, &layout);
    workbench.input({750, 300}, &layout);
    workbench.input({750, 300, 0, false, true}, &layout);
    const auto placement = workbench.take_container_placement();
    check(placement && placement->container == "b" && !workbench.take_view_placement(),
        "A container membership change left its tab dragging one view");
    check_no_messages();
}

void verify_menu_identity(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
    TitleBarContent content;
    content.menus = {{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"},
        {"view", "View", "menubar.view"}};
    workbench.place_title_bar(content);
    const auto open_file = [&] {
        const auto box = workbench.bounds(menu_bar_title("file"));
        check(workbench.open_menu_bar_menu({"file", "menubar.file", box, true}, {"Menu", "Empty"}),
            "The File menu did not open");
        workbench.place_view_menu({{"new", "New"}}, box, {0, 0, 900, 600});
    };
    open_file();
    std::rotate(content.menus.begin(), content.menus.end() - 1, content.menus.end());
    workbench.place_title_bar(content);
    auto* doc = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    check(doc->GetElementById(menu_bar_title("file"))->IsClassSet("open") &&
        !doc->GetElementById(menu_bar_title("view"))->IsClassSet("open"),
        "Reordering menus lost the open File title");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Right}});
    const auto next = workbench.take_menu_bar_request();
    check(next && next->menu == "edit", "Right after menu reordering did not request Edit");
    open_file();
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    workbench.take_quick_pick_result();
    check(workbench.focused_control() == menu_bar_title("file"), "Escape after menu reordering focused another title");
    open_file();
    content.menus.erase(content.menus.begin() + 1);
    workbench.place_title_bar(content);
    check(!workbench.quick_pick_open(), "Removing the open menu left its popup open");
    check_no_messages();
}

void verify_menu_collapse_focus(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    const std::vector<ControlState> states(6);
    Frame frame{900, 600};
    workbench.update(frame, states);
    workbench.place_toolbar(0, 100, 900);
    TitleBarContent content;
    content.menus = {{"file", "File", "menubar.file"}, {"edit", "Edit", "menubar.edit"}};
    workbench.place_title_bar(content);
    for (bool expand : {false, true}) {
        check(workbench.focus_control("reset") && workbench.focus_menu_bar(), "Could not enter the menu bar from Reset");
        frame.width = expand ? 900 : 120;
        workbench.update(frame, states);
        workbench.place_title_bar(content);
        check(workbench.menu_bar_focused() && workbench.focused_control() ==
            (expand ? menu_bar_title("file") : std::string(application_menu_id)),
            "Resizing the menu bar did not transfer keyboard focus to its visible title");
        Input escape;
        escape.escape = true;
        workbench.input(escape);
        check(workbench.focused_control() == "reset", "Escape after menu collapse lost its return control");
    }
    check_no_messages();
}

void verify_toolbar_roles(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls = {
        {"select", Section::Toolbar, 0, "S", 1, 1, {ToolbarRole::Choice, "drawing"}},
        {"rectangle", Section::Toolbar, 1, "R", 1, 0, {ToolbarRole::Choice, "drawing"}},
        {"metric", Section::Toolbar, 0, "M", 1, 0, {ToolbarRole::Choice, "units"}},
        {"roads", Section::Toolbar, 1, "$(visibility)", 1, 0, {ToolbarRole::Toggle, {}, "visibility_off"}},
        {"grid", Section::Toolbar, 1, "G", 1, 0, {ToolbarRole::Toggle}},
        {"fit", Section::Toolbar, 1, "F", 1, 0, {ToolbarRole::Command}},
        {"legacy", Section::Toolbar, 1, "L"},
    };
    Workbench wb(window, std::move(options));
    std::vector<ControlState> states{{"Select", true, true}, {"Rectangle", true, true}, {"Metric", true, true},
        {"Roads", true, true}, {"Grid", true, true}, {"Fit", true, true}, {"Legacy", true, true}};
    const Frame frame{900, 600};
    const ThemeColor selection{40, 120, 180, 1}, surface{20, 30, 40, 1};
    wb.set_color_customizations({{"button.background", selection}, {"sideBar.background", surface}});
    wb.update(frame, states);
    wb.place_toolbar(100, 100, 700, {}, "More");
    render_frame(wb, frame);
    const auto button = [](const char* id) {
        return Rml::GetContext("rmlui-visual-workbench")->GetDocument("workspace")->GetElementById(id);
    };
    // The selection is painted behind the glyph, not on the button's background.
    const auto draws = [&](const char* id, const ThemeColor& color) {
        const auto box = wb.bounds(id);
        const float border = design_metric(*button(id), "--border-width");
        return box.width > 0 && close_to(read_pixel(frame, box.x + border + .5f, box.y + box.height * .5f), rgb(color));
    };
    check(draws("select", selection) && draws("rectangle", surface) && draws("metric", selection) &&
        draws("legacy", selection), "Toolbar selection ignored its logical group or legacy buttons");
    for (const auto* id : {"roads", "grid", "fit"})
        check(draws(id, surface), "A toggle or command drew a mode selection");
    const auto pressed = [&](const char* id, std::optional<bool> value) {
        AccessibilityFrame access;
        wb.describe_accessibility(access);
        const auto found = std::find_if(access.controls.begin(), access.controls.end(),
            [&](const AccessibleControl& item) { return item.id == std::string("control/") + id; });
        check(found != access.controls.end() && found->role == AccessibleRole::Button && found->checked == value,
            "Toolbar checked state disagrees with its accessible button");
    };
    pressed("select", true);
    pressed("rectangle", false);
    pressed("roads", true);
    pressed("grid", true);
    pressed("fit", {});
    check(button("grid")->QuerySelector(".toolbar-toggle-check")->IsVisible(true) &&
        !button("roads")->QuerySelector(".toolbar-unchecked-icon")->IsVisible(true), "Pressed toggle indicators");
    states[0].visible = false;
    states[3].selected = false;
    wb.update(frame, states);
    check(wb.reload(), "Reload toolbar roles");
    pressed("rectangle", true);
    pressed("roads", false);
    pressed("grid", true);
    render_frame(wb, frame);
    check(button("roads")->QuerySelector(".toolbar-unchecked-icon")->IsVisible(true) &&
        draws("rectangle", selection) && draws("metric", selection),
        "Hiding a mode or changing a toggle lost independent state");
    check_no_messages();
}

void verify_clipped_activity(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls = {{"first", Section::Activity, 0, "A"}, {"second", Section::Activity, 0, "B"},
        {"third", Section::Activity, 0, "C"}, {"fourth", Section::Activity, 0, "D"}};
    Workbench workbench(window, std::move(options));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(4));
    workbench.place_rail(0, 0, 60);
    check(workbench.bounds("third").height == 0, "The third activity is not clipped out of the rail");
    check(!workbench.contains(20, 120), "A clipped activity captured host content");
    check(workbench.contains(20, 20), "The visible activity lost its hit target");
    check_no_messages();
}

void verify_empty_rail(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
    workbench.place_rail(0, 35, 565);
    const float side_width = workbench.rail_width();
    workbench.set_activity_position(ActivityBarPosition::Top, SideBarPosition::Left);
    workbench.place_rail({});
    const auto rail = [] { return Rml::GetContext("rmlui-visual-workbench")->GetDocument(0)->GetElementById("activity"); };
    check(!rail()->IsVisible(true) && workbench.rail_width() == 0, "An empty top activity allocation still draws a rail");
    check(workbench.reload() && !rail()->IsVisible(true), "Reload revealed an empty rail");
    workbench.set_activity_position(ActivityBarPosition::Side, SideBarPosition::Left);
    check(rail()->IsVisible(true) && workbench.rail_width() == side_width, "Returning to Side lost the natural rail width");
    workbench.place_rail(0, 35, 565);
    check(rail()->IsVisible(true) && workbench.rail_width() == side_width, "The side rail did not return after placement");
    const std::vector<ViewHeaderItem> items{{ViewHeaderAction::Title, "pane", "Panel", 0}};
    const auto place_panel = [&] {
        workbench.place_view_header(items, 100, 100, 400, 50, "reload-panel", false, ViewArea::Panel);
    };
    place_panel();
    const auto panel = [] {
        return Rml::GetContext("rmlui-visual-workbench")->GetDocument(0)->GetElementById("rmlui-view-header-reload-panel");
    };
    const auto background = panel()->GetComputedValues().background_color();
    check(workbench.reload(), "The panel header reload failed");
    place_panel();
    check(panel()->IsClassSet("panel") && panel()->GetComputedValues().background_color() == background,
        "Reload lost the panel header's surface styling");
    check_no_messages();
}

void verify_sash_pointer(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, check_options(font));
    workbench.update(Frame{900, 600}, std::vector<ControlState>(6));
    workbench.place_sashes("edge", {{"edge", Orientation::Vertical, {298, 0, 4, 200}, {300, 0, 1, 200}}});
    workbench.input({300, 50, 0, true});
    check(workbench.sash_active(), "The edge sash did not start capture");
    workbench.input({301, -1});
    check(workbench.take_sash_deltas().empty(), "An outside pointer resized the sash");
    workbench.input({302, 50});
    const auto deltas = workbench.take_sash_deltas();
    check(deltas.size() == 1 && deltas.front().delta == 2, "Re-entering did not use the last valid sash position");
    workbench.input({302, -1, 0, false, true});
    check(!workbench.sash_active() && workbench.take_sash_deltas().empty(),
        "An outside release kept capture or resized the sash");
    workbench.place_sashes("edge", {});
    OverlayWidgetSpec notice;
    notice.id = "above-sash";
    notice.title = "Notice";
    notice.message = "Close this notification";
    workbench.place_overlay(notice, {0, 0, 900, 600});
    const auto close = workbench.bounds(overlay_control_id(notice.id));
    check(close.width > 0 && close.height > 0, "The notification close button is missing");
    workbench.place_sashes("under-overlay", {{"under-overlay", Orientation::Vertical, close, close}});
    const float x = close.x + close.width / 2, y = close.y + close.height / 2;
    workbench.input({x, y, 0, true});
    const bool captured = workbench.sash_active();
    workbench.input({x, y, 0, false, true});
    const auto event = workbench.take_overlay_event();
    check(!captured && workbench.take_sash_deltas().empty() && event && event->dismissed && !workbench.take_overlay_event(),
        "A sash captured the notification close button above it");
    notice.anchor = OverlayAnchor::Explicit;
    notice.explicit_rect = {100, 100, 280, 160};
    workbench.place_overlay(notice, {0, 0, 900, 600});
    notice.anchor = OverlayAnchor::BottomRight;
    const auto anchored = workbench.place_overlay(notice, {0, 0, 900, 600});
    const auto repeated = workbench.place_overlay(notice, {0, 0, 900, 600});
    notice.id = "fresh-anchor";
    const auto fresh = workbench.place_overlay(notice, {0, 0, 900, 600});
    check(std::abs(anchored.y + anchored.height - 588) < .5f && anchored.y == repeated.y &&
        anchored.y == fresh.y && anchored.height == fresh.height,
        "An anchored overlay kept the size of its previous explicit allocation");
    check_no_messages();
}

void verify_popup_shadows(GLFWwindow* window, const std::vector<unsigned char>& font) {
    const Frame frame{900, 600};
    const std::vector<ControlState> states(6);
    {
        Workbench workbench(window, check_options(font));
        const auto color = [&](const char* id) {
            const auto found = workbench.theme_color(id);
            check(found.has_value(), "A registered color the check reads has no value");
            return *found;
        };
        const auto popup = [] {
            auto* element = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)->GetElementById("quick-pick");
            check(element, "The Quick Pick element is missing");
            return element;
        };
        const auto box = [&] {
            const auto offset = popup()->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = popup()->GetBox().GetSize(Rml::BoxArea::Border);
            return Rect{offset.x, offset.y, size.x, size.y};
        };
        // A uniform gray beneath the popup alone, so only its shadow can darken a pixel outside it.
        const auto draw = [&] {
            glViewport(0, 0, frame.width, frame.height);
            glClearColor(.5f, .5f, .5f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            workbench.render_quick_pick(frame.width, frame.height);
        };
        const auto check_shadow = [&](const char* surface, const char* message) {
            draw();
            const auto bounds = box();
            const float right = bounds.x + bounds.width, y = bounds.y + bounds.height * .5f;
            const auto background = read_pixel(frame, 4, static_cast<float>(frame.height - 4));
            const Rgb gray{background[0], background[1], background[2]};
            const auto near_edge = read_pixel(frame, right + 4, y);
            const bool darker = near_edge[0] + 3 <= gray[0] && near_edge[1] + 3 <= gray[1] &&
                near_edge[2] + 3 <= gray[2];
            check(darker && close_to(read_pixel(frame, right + 30, y), gray), message);
            check(close_to(read_pixel(frame, bounds.x + 2.5f, y), rgb(color(surface))),
                "The shadow filter changed the popup's own pixels");
        };
        // The popup's box and its rows are where they are without the filter.
        const auto check_bounds_unchanged = [&](std::string_view row) {
            const auto shadowed = box();
            const auto shadowed_row = workbench.quick_pick_bounds(row);
            popup()->SetProperty("filter", "none");
            draw();
            const auto plain = box();
            const auto plain_row = workbench.quick_pick_bounds(row);
            popup()->RemoveProperty("filter");
            draw();
            const auto same = [](const Rect& a, const Rect& b) {
                return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
            };
            check(same(shadowed, plain) && same(shadowed_row, plain_row) && shadowed_row.width > 0,
                "The shadow filter moved the popup or its rows");
        };
        workbench.update(frame, states);
        workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
        workbench.place_quick_pick({{"alpha", "Alpha", "", ""}}, {0, 0, 900, 600});
        check_shadow("quickInput.background", "The Quick Pick casts no shadow that fades within 30 pixels");
        check_bounds_unchanged("alpha");
        workbench.close_quick_pick();
        workbench.update(frame, states);
        workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
        workbench.place_view_menu({{"alpha", "Alpha", "", ""}, {"beta", "Beta", "", ""}}, {300, 100, 20, 20},
            {0, 0, 900, 600});
        check_shadow("menu.background", "A menu casts no shadow that fades within 30 pixels");
        check_bounds_unchanged("beta");
        const auto beta = workbench.quick_pick_bounds("beta");
        const float x = beta.x + beta.width * .5f, y = beta.y + beta.height * .5f;
        workbench.input_quick_pick({{x, y, 0, true}});
        workbench.input_quick_pick({{x, y, 0, false, true}});
        const auto picked = workbench.take_quick_pick_result();
        check(picked && picked->id == "beta", "A click on a shadowed menu item did not pick it");
        workbench.close_quick_pick();
        check_no_messages();
    }

    // Layers: a frame at rest pushes none. An open Quick Pick pushes its shadow's layer once per frame.
    auto counts = std::make_shared<BackendCounts>();
    Workbench workbench(window, check_options(font), std::make_unique<RecordingBackend>(counts));
    workbench.update(frame, states);
    workbench.place_rail(0, 0, 600);
    workbench.place_toolbar(240, 0, 660);
    workbench.render(900, 600);
    workbench.render(900, 600);
    check(counts->layers == 0, "A workbench without an open popup pushed a layer");
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"alpha", "Alpha", "", ""}}, {0, 0, 900, 600});
    workbench.render(900, 600);
    workbench.render_quick_pick(900, 600);
    const int open_frame = counts->layers;
    workbench.render(900, 600);
    workbench.render_quick_pick(900, 600);
    check(open_frame == 1 && counts->layers == 2, "An open Quick Pick did not push one layer per frame");
    workbench.close_quick_pick();
    workbench.update(frame, states);
    workbench.render(900, 600);
    check(counts->layers == 2, "A closed Quick Pick still pushed a layer");
    check_no_messages();
    std::puts("Popups cast VS Code's widget shadows");
}

#ifdef _WIN32
// Stops and counts every window that the calling thread tries to create while this lives. On Windows, RmlUi's
// default log shows an assert in a task-modal dialog, which would block the check until someone closed it.
class WindowBlocker {
    static inline int blocked_ = 0;
    HHOOK hook_;

    static LRESULT CALLBACK block(int code, WPARAM wparam, LPARAM lparam) {
        if (code != HCBT_CREATEWND) return CallNextHookEx(nullptr, code, wparam, lparam);
        ++blocked_;
        return 1;
    }

public:
    WindowBlocker() : hook_(SetWindowsHookExW(WH_CBT, block, nullptr, GetCurrentThreadId())) { blocked_ = 0; }
    ~WindowBlocker() { if (hook_) UnhookWindowsHookEx(hook_); }
    WindowBlocker(const WindowBlocker&) = delete;
    WindowBlocker& operator=(const WindowBlocker&) = delete;
    bool active() const { return hook_ != nullptr; }
    int blocked() const { return blocked_; }
};
#endif

// Without Options::log, RmlUi's messages go to its default log. An assert must reach it as text and let execution
// continue, as in a Debug build of RmlUi, where a failed RMLUI_ASSERT calls Rml::Assert().
void verify_default_log(GLFWwindow* window, const std::vector<unsigned char>& font) {
    Workbench workbench(window, sample_options(font),
        std::make_unique<RecordingBackend>(std::make_shared<BackendCounts>()));
#ifdef _WIN32
    WindowBlocker dialogs;
    check(dialogs.active(), "Cannot watch the check's thread for dialogs");
#endif
    const bool resumed = Rml::Assert("Probe assert from the example check", __FILE__, __LINE__);
#ifdef _WIN32
    check(dialogs.blocked() == 0, "An RmlUi assert without Options::log opened a dialog");
#endif
    check(resumed, "An RmlUi assert without Options::log stopped execution");
    std::puts("RmlUi asserts without a log callback do not block");
}

// A host stylesheet is appended after the token sheet, so redefining a token there must reach the layout.
void verify_token_override(GLFWwindow* window, const std::vector<unsigned char>& font) {
    const TempDirectory directory{"rmlui_visual_token_override_"};
    const auto markup = directory / "workspace.rml";
    const auto stylesheet = directory / "workspace.rcss";
    auto options = check_options(font);
    std::string body = "<rml><head><title>Workbench</title></head><body id=\"workspace\" schema=\"1\" "
        "style=\"font-family: " + options.fonts.front().family + "\">"
        "<div id=\"activity\" class=\"activity\"><div id=\"activity-views\" class=\"activity-views\">";
    for (const auto& control : options.controls)
        if (control.section == Section::Activity) body += "<button id=\"" + control.id + "\">" + control.glyph + "</button>";
    body += "</div><div class=\"activity-utilities\">";
    for (const auto& control : options.controls)
        if (control.section == Section::Utility) body += "<button id=\"" + control.id + "\">" + control.glyph + "</button>";
    body += "</div></div><div id=\"toolbar\" class=\"toolbar\"><div class=\"toolbar-group\">";
    for (const auto& control : options.controls)
        if (control.section == Section::Toolbar) body += "<button id=\"" + control.id + "\">" + control.glyph + "</button>";
    body += "</div></div><div id=\"tooltip\" /></body></rml>";
    std::ofstream(markup, std::ios::binary) << body;
    // The host sheet lays out only what this check measures: toolbar buttons sized by the token.
    std::ofstream(stylesheet, std::ios::binary) <<
        "body { --size-control: 40dp; --size-menu-min: 80dp; --vscode-sideBar-background: #0a0b0c;\n"
        "    position: absolute; width: 100%; height: 100%; margin: 0; }\n"
        ".activity { position: absolute; width: 48dp; }\n"
        ".toolbar { position: absolute; display: flex; }\n"
        ".toolbar-group { display: flex; }\n"
        "button { display: block; box-sizing: border-box; width: var(--size-control); height: var(--size-control); }\n"
        ".toolbar button { flex-shrink: 0; }\n"
        ".vs-dark .toolbar button { width: 22dp; } .vs .toolbar button { width: 50dp; }\n"
        ".toolbar button.overflowed { display: none; }\n";
    options.document = DocumentFiles{markup, stylesheet};
    const std::vector<ControlState> states(options.controls.size());
    Workbench workbench(window, std::move(options));
    workbench.update(Frame{900, 600}, states);
    workbench.place_toolbar(240, 0, 660);
    check(workbench.bounds("reset").height == 40, "A host stylesheet could not redefine a design token");
    // design_metric reads the token in C++: a host --size-menu-min (80dp, default 160dp) must narrow a short view menu.
    const std::vector<CommandContribution> items{{"a", "Go", "", ""}};
    const Rect anchor{800, 10, 20, 20}, limits{0, 0, 900, 600};
    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    const auto width = workbench.place_view_menu(items, anchor, limits).width;
    check(width == 80, "design_metric ignored a host token override");
    workbench.close_quick_pick();
    // The theme sheet stays first after a theme change, so the host sheet still wins for the variables it redefines.
    ColorTheme theme;
    theme.colors.emplace("sideBar.background", *parse_theme_color("#123456"));
    workbench.set_color_theme(std::make_shared<const ColorTheme>(std::move(theme)));
    workbench.update(Frame{900, 600}, states);
    workbench.place_toolbar(240, 0, 660);
    auto* workspace = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    const auto detached = workspace->CreateElement("div");
    for (auto* element : {detached.get(), static_cast<Rml::Element*>(workspace)}) {
        bool rejected = false;
        try { design_metric(*element, "--space-description"); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "The dp metric accessor accepted an em token without the stylesheet");
        check(design_metric(*element, "--size-tab-min") == 36, "The dp metric default differs from its stylesheet");
    }
    workspace->SetProperty("--size-tab-min", "36.5dp");
    {
        struct NumericLocale {
            std::string previous = std::setlocale(LC_NUMERIC, nullptr);
            ~NumericLocale() { std::setlocale(LC_NUMERIC, previous.c_str()); }
        } locale;
        // Windows names the locale de-DE, Linux and macOS name it de_DE.UTF-8.
        check(std::setlocale(LC_NUMERIC, "de-DE") || std::setlocale(LC_NUMERIC, "de_DE.UTF-8"),
            "The decimal-comma numeric locale is unavailable");
        check(std::localeconv()->decimal_point[0] == ',', "The numeric locale did not select a decimal comma");
        check(design_metric(*workspace, "--size-tab-min") == 36.5f,
            "A fractional dp token depends on the host numeric locale");
    }
    const auto* surface = workspace->GetProperty("--vscode-sideBar-background");
    check(workbench.bounds("reset").height == 40 && surface && surface->Get<Rml::String>() == "#0a0b0c" &&
        workbench.theme_color("sideBar.background") == parse_theme_color("#123456"),
        "A theme change let the theme sheet override the host stylesheet");
    workspace->SetProperty("--size-control", "40dp");
    Frame dense{900, 600};
    dense.scale = 2;
    workbench.update(dense, states);
    workbench.place_toolbar(240, 0, 660);
    check(design_metric(*workspace, "--size-control") == 40 && workbench.bounds("reset").height == 80 &&
        !workspace->GetProperty("--size-control")->source,
        "A density change erased the inline metric override");
    workbench.set_color_theme(nullptr);
    Frame fitted{900, 600};
    workbench.update(fitted, states);
    workbench.place_toolbar(100, 100, 100, "", "More");
    check(workbench.toolbar_overflow().empty(), "The dark controls did not fit the compact toolbar");
    fitted.light = true;
    workbench.update(fitted, states);
    workbench.place_toolbar(100, 100, 100, "", "More");
    const auto overflow = workbench.toolbar_overflow();
    workbench.place_toolbar(100, 100, 101, "", "More");
    workbench.place_toolbar(100, 100, 100, "", "More");
    check(!overflow.empty() && overflow == workbench.toolbar_overflow(),
        "A theme switch did not refit the compact toolbar like a new placement");
    check_no_messages();
    std::puts("Host stylesheet redefined a design token");
}

void replacement_picker_starts_empty(Workbench& workbench) {
    workbench.open_quick_pick({"First", "No results"});
    workbench.place_quick_pick({{"old", "Old", {}, {}}}, {0, 0, 900, 600});
    workbench.open_quick_pick({"Replacement", "No results"});
    check(workbench.quick_pick_bounds("old").width == 0, "Replacement picker retained old row bounds");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    check(!workbench.take_quick_pick_result(), "Replacement picker accepted a previous session's command");
    check(workbench.quick_pick_bounds("old").width == 0, "Replacement picker retained old row bounds");
    workbench.publish_accessibility();
    workbench.place_quick_pick({{"new", "New", {}, {}}}, {0, 0, 900, 600});
    workbench.update_quick_pick({"Updated", "No results"}, {}, "absent");
    check(workbench.quick_pick_bounds("new").width == 0, "Picker update retained reset row bounds");
    workbench.publish_accessibility();
    workbench.close_quick_pick();
}

void status_id_conflict_preserves_previous_bar(Workbench& workbench) {
    auto* document = Rml::GetContext("rmlui-visual-workbench")->GetDocument(0);
    auto conflict = document->CreateElement("div");
    conflict->SetId(status_control_id("save"));
    auto* reserved = document->AppendChild(std::move(conflict));
    const StatusBarSnapshot previous{"status", "Status", {{"previous", "Previous"}}};
    const StatusBarSnapshot next{"status", "Status", {{"save", "Save"}}};
    const Rect slot{0, 550, 900, 30};
    workbench.place_status_bar(slot, previous);
    for (int attempt = 0; attempt < 2; ++attempt) {
        bool rejected = false;
        try { workbench.place_status_bar(slot, next); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "A conflicting status item ID was accepted");
        check(document->GetElementById(status_control_id("previous")),
            "A conflicting status snapshot removed the previous bar");
    }
    const auto box = workbench.bounds(status_control_id("previous"));
    workbench.input({box.x + box.width / 2, box.y + box.height / 2, 0, true});
    workbench.input({box.x + box.width / 2, box.y + box.height / 2, 0, false, true});
    const auto invoked = workbench.take_status_actions();
    check(invoked.size() == 1 && invoked.front().id == "previous", "The preserved status action is unusable");
    document->RemoveChild(reserved);
    workbench.place_status_bar(slot, next);
    check(workbench.bounds(status_control_id("save")).width > 0, "A valid status replacement failed");
    workbench.place_status_bar({}, {});
}

void verify(Workbench& workbench, std::vector<ControlState> states) {
    replacement_picker_starts_empty(workbench);
    verify_models();
    verify_title_row_model();
    Frame frame{900,600};
    workbench.update(frame, states);
    status_id_conflict_preserves_previous_bar(workbench);
    workbench.place_rail(0, 0, 600);
    workbench.place_toolbar(240, 0, 660);
    verify_theme_pixels(workbench, states);
    check(workbench.focus_section(Section::Activity) && workbench.focused_control() == "explore",
        "Keyboard can enter an activity without a pointer click");
    Input next;
    next.tab = true;
    workbench.input(next);
    check(workbench.focused_control() == "find", "Tab enters the next retained control");
    check(workbench.reload() && workbench.focused_control() == "find", "Reload preserves the focused control by ID");
    Input activate;
    activate.enter = true;
    workbench.input(activate);
    check(workbench.take_commands() == std::vector<std::string>{"find"}, "Retained focus activates without a click");
    workbench.clear_focus();
    check(!workbench.keyboard_active() && workbench.focused_control().empty(), "Host can return focus to its content");
    auto click = [&](const char* id) {
        const auto b = workbench.bounds(id);
        check(b.width > 0 && b.height > 0, "Contributed control has no bounds");
        const auto x = b.x + b.width / 2, y = b.y + b.height / 2;
        workbench.input({x,y,0,true});
        workbench.input({x,y,0,false,true});
        return workbench.take_commands();
    };
    check(workbench.bounds("toggle-details").height == workbench.control_size(), "A toolbar button is not control-height");
    const auto divider = workbench.bounds("toolbar-divider-0");
    check(divider.width == 1 && divider.height == 16, "The toolbar divider is not 1 x 16");
    check(click("find") == std::vector<std::string>{"find"}, "Activity contribution did not dispatch");
    check(click("theme") == std::vector<std::string>{"theme"}, "Utility contribution did not dispatch");
    check(click("toggle-details") == std::vector<std::string>{"toggle-details"}, "Toolbar contribution did not dispatch");
    check(click("inspect") == std::vector<std::string>{"inspect"}, "Contributed secondary view action did not dispatch");
    check(workbench.bounds("toggle-details").x < workbench.bounds("inspect").x &&
        workbench.bounds("inspect").x < workbench.bounds("reset").x, "Separated contributions in the same toolbar group became split");

    const Rect status_slot{0, 575, 900, 25};
    StatusBarSnapshot status{"sample/status", "Status Bar", {
        {"right", "Right action", {}, {}, "right-target", true, true, false, StatusAlignment::Right},
        {"left", "Left action"}}};
    const auto left_id = status_control_id("left");
    const auto right_id = status_control_id("right");
    workbench.place_status_bar(status_slot, status);
    const auto left = workbench.bounds(left_id);
    const auto right = workbench.bounds(right_id);
    check(left.width > 0 && right.width > 0 && right.height > 0 && left.x + left.width < right.x &&
        right.x + right.width >= status_slot.width - 4 && right.height <= status_slot.height, "Status actions did not lay out at opposite ends");
    check(workbench.focus_status_bar() && workbench.focused_control() == left_id,
        "Status focus did not start from the visual left");
    Input rightward;
    rightward.collection_navigation = CollectionNavigation::Right;
    workbench.input(rightward);
    check(workbench.focused_control() == right_id, "Right did not focus the right-aligned status action");
    click(right_id.c_str());
    const auto status_actions = workbench.take_status_actions();
    check(status_actions.size() == 1 && status_actions[0].id == "right" && status_actions[0].target == "right-target",
        "Click did not dispatch the right-aligned status action");
    check(workbench.focus_control(right_id), "Could not focus the right-aligned status action");
    status.items.front().alignment = StatusAlignment::Left;
    workbench.place_status_bar(status_slot, status);
    check(workbench.focused_control() == right_id && workbench.bounds(right_id).x < workbench.bounds(left_id).x,
        "Realigning a status item did not rebuild layout and restore focus");
    workbench.place_status_bar({}, {});

    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    const std::string long_label(80, 'W');
    workbench.place_view_menu({{"a", "Go", "Edit", ""}, {"b", long_label, "View", "", false, "", "Unavailable right now."},
        {"c", "Stop", "View", ""}}, {800, 10, 20, 20}, {0, 0, 900, 600});
    const auto menu_a = workbench.quick_pick_bounds("a"), menu_b = workbench.quick_pick_bounds("b"),
        menu_c = workbench.quick_pick_bounds("c");
    const auto menu_reason = workbench.quick_pick_bounds("b", QuickPickPart::Reason);
    const auto menu_gap = workbench.quick_pick_bounds("b", QuickPickPart::Separator);
    // The long label wraps, and each of its lines adds 22 to the row.
    auto* long_text = Rml::GetContext("rmlui-visual-quick-pick")->GetDocument(0)
        ->QuerySelector("#quick-pick-row-1 .quick-pick-label");
    const auto* long_lines = long_text ? rmlui_dynamic_cast<Rml::ElementText*>(long_text->GetFirstChild()) : nullptr;
    const auto line_count = long_lines ? long_lines->GetLines().size() : 0;
    check(menu_a.height == 24 && menu_gap.height == 11 && menu_c.y >= menu_b.y + menu_b.height &&
        menu_reason.height > 0 && menu_reason.y >= menu_b.y && menu_reason.y + menu_reason.height <= menu_b.y + menu_b.height + .5f &&
        line_count > 1 && menu_b.height == 24 + 22 * line_count && menu_b.x + menu_b.width <= 900,
        "A menu row with a reason overflowed, or a menu group separator is not 11 high");
    workbench.close_quick_pick();
    workbench.open_quick_pick({"Menu", "No commands.", QuickPickPresentation::Menu});
    const auto short_menu = workbench.place_view_menu({{"a", "Go", "", ""}}, {800, 10, 20, 20}, {0, 0, 900, 600});
    check(short_menu.width == 160, "A short view menu is not 160 wide");
    workbench.close_quick_pick();
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick({{"resume", "Resume", "Docs", ""},
        {"other", "Other", "Notes", "", true, "", "", "A detail line"}}, {0, 0, 900, 600});
    check(workbench.quick_pick_bounds().height == 28, "The Quick Pick search field is not 28 high");
    check(workbench.quick_pick_bounds("other", QuickPickPart::Separator).height == 30 &&
        workbench.quick_pick_bounds("resume", QuickPickPart::Separator).height == 0 &&
        workbench.quick_pick_bounds("other").height == 47 && workbench.quick_pick_bounds("resume").height == 25,
        "A Quick Pick separator is not 30 high or a row pitch is not 25 and 47");
    // The search field fills the surface inside its 8 dp padding and 1 dp borders.
    check(workbench.quick_pick_bounds().width + 18 == 558, "Quick Pick is not min(600, 62%) of a 900 wide window");
    workbench.close_quick_pick();
    frame.contrast = ContrastColors{0x000000, 0xffffff, 0xffffff, 0x000000, 0xb3b3b3};
    workbench.update(frame, states);
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search, "Open selected"});
    workbench.place_quick_pick({{"resume", u8"Re\u0301sume\u0301", "Documents", "Ctrl+R"}}, {250, 80, 400, 280});
    workbench.input_quick_pick({{}, U"R\u00c9SUM\u00c9"});
    const auto row = workbench.quick_pick_bounds("resume");
    const auto shortcut = workbench.quick_pick_bounds("resume", QuickPickPart::Shortcut);
    check(row.width > 0 && shortcut.width > 0 && shortcut.x > row.x + row.width / 2 &&
        shortcut.x + shortcut.width <= row.x + row.width, "Quick Pick did not retain the trailing shortcut keycap");
    const auto x = row.x + row.width / 2, y = row.y + row.height / 2;
    workbench.input_quick_pick({{x, y, 0, true}});
    workbench.input_quick_pick({{x, y, 0, false, true}});
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    const auto picked = workbench.take_quick_pick_result();
    check(picked && picked->ids == std::vector<std::string>{"resume"},
        "High-contrast Quick Pick lost the checked contribution after a Unicode filter");
    frame.contrast.reset();

    // Update delay: a focused text field blinks its caret, and an idle workbench needs no update.
    const std::vector<CommandContribution> blink_items{{"resume", "Resume", "Docs", ""}};
    // RmlUi toggles the caret every 0.7 s (CURSOR_BLINK_TIME in WidgetTextInput.cpp).
    const auto blinks = [&] {
        const auto delay = workbench.next_update_delay();
        return 0 < delay && delay <= 0.7;
    };
    workbench.open_quick_pick({"Search", "No results", QuickPickPresentation::Search});
    workbench.place_quick_pick(blink_items, {0, 0, 900, 600});
    check(workbench.quick_pick_caret().has_value(), "The Quick Pick search field is not focused");
    check(blinks(), "A focused Quick Pick field asks for no caret blink update");
    // A click in the surface padding moves focus off the field, and the next unchanged placement focuses it again.
    const auto field = workbench.quick_pick_bounds();
    const float padding_x = field.x + field.width / 2, padding_y = field.y - 3;
    workbench.input_quick_pick({{padding_x, padding_y, 0, true}});
    workbench.input_quick_pick({{padding_x, padding_y, 0, false, true}});
    check(workbench.quick_pick_open() && std::isinf(workbench.next_update_delay()),
        "A click in the Quick Pick padding closed it or left its field blinking");
    workbench.place_quick_pick(blink_items, {0, 0, 900, 600});
    check(blinks(), "Placing the Quick Pick focused its field without asking for a caret blink update");
    workbench.close_quick_pick();
    for (int drawn = 0; drawn < 2; ++drawn) {
        workbench.update(frame, states);
        workbench.render(900, 600);
    }
    check(std::isinf(workbench.next_update_delay()), "An idle workbench still asks for an update");

    states[3].enabled = false;
    workbench.update(frame, states);
    check(!workbench.focus_control("toggle-details"), "Disabled control cannot acquire keyboard focus");
    check(click("toggle-details").empty(), "Disabled contribution dispatched");
    states[3].visible = false;
    workbench.update(frame, states);
    check(workbench.bounds("toggle-details").width == 0, "Hidden contribution has bounds");
    frame.blocked = true;
    workbench.update(frame, states);
    check(click("find").empty(), "Blocked workbench dispatched a command");
    workbench.set_toolbar_visible(false);
    check(workbench.reload() && workbench.bounds("reset").width == 0, "Reload revealed the hidden toolbar");
    workbench.set_activity_position(ActivityBarPosition::Top, SideBarPosition::Left);
    workbench.place_rail({0, 24, 900, 28});
    workbench.set_activity_position(ActivityBarPosition::Side, SideBarPosition::Left);
    check(workbench.rail_width() > 0.f && workbench.rail_width() < 120.f,
        "Switching Activity Bar from Top back to Side retained stale inline width");
    workbench.render(900,600);
    check_no_messages();
    std::puts("Standalone view and command contributions, selection, input and reload passed");
}

void verify_editor_context(GLFWwindow* window, const std::vector<unsigned char>& font) {
    {
        auto options = check_options(font);
        options.controls.clear();
        Workbench badge_wb(window, std::move(options));
        Frame f{900, 600};
        badge_wb.update(f, {});
        badge_wb.set_activity({
            {"act-1", "Explorer", "E", true, "3", false},
            {"act-2", "Search", "S", false, "!", true},
        });
        badge_wb.place_rail(0, 0, 600);
        check(badge_wb.bounds("act-1").width > 0.f && badge_wb.bounds("act-2").width > 0.f,
            "Badged activity buttons did not render");

        const auto tabs = editor_tab_header({
            {"doc-1", "Main.qpx", true, false, true, true},
            {"doc-2", "Notes.qpx", false, true, true, false},
        }, "More", "Close", false);
        badge_wb.place_view_header(tabs, 60, 0, 500, 40, "ed-group", true);
        const auto tab2_id = view_mount_control_id("ed-group", view_header_id(ViewHeaderAction::View, "doc-2"));
        const auto tab2_box = badge_wb.bounds(tab2_id);
        check(tab2_box.width > 0.f && tab2_box.height > 0.f, "Second editor tab missing bounds");
        Input mid_down{};
        mid_down.x = tab2_box.x + tab2_box.width * 0.5f;
        mid_down.y = tab2_box.y + tab2_box.height * 0.5f;
        mid_down.middle_down = true;
        badge_wb.input(mid_down);
        Input mid_up = mid_down;
        mid_up.middle_down = false;
        mid_up.middle_up = true;
        badge_wb.input(mid_up);
        const auto cmds = badge_wb.take_view_commands("ed-group");
        check(cmds == std::vector<std::string>{view_header_id(ViewHeaderAction::EditorClose, "doc-2")},
            "Middle-click on editor tab did not emit EditorClose");

        // Switching between two already-open clean tabs takes the HeaderMount::sync fast path.
        const auto clean_a = editor_tab_header({
            {"doc-1", "Main.qpx", true, false, true, false},
            {"doc-2", "Notes.qpx", false, false, true, false},
        }, "More", "Close", false);
        badge_wb.place_view_header(clean_a, 60, 0, 500, 40, "ed-clean", true);
        const auto clean_b = editor_tab_header({
            {"doc-1", "Main.qpx", false, false, true, false},
            {"doc-2", "Notes.qpx", true, false, true, false},
        }, "More", "Close", false);
        badge_wb.place_view_header(clean_b, 60, 0, 500, 40, "ed-clean", true);
        const auto close1 = badge_wb.bounds(view_mount_control_id("ed-clean", view_header_id(ViewHeaderAction::EditorClose, "doc-1")));
        const auto close2 = badge_wb.bounds(view_mount_control_id("ed-clean", view_header_id(ViewHeaderAction::EditorClose, "doc-2")));
        check(close1.width > 0.f && close2.width > 0.f, "Editor tab close bounds missing after selection switch");

        OverlayWidgetSpec ov_spec;
        ov_spec.id = "toast-check";
        ov_spec.title = "Notice";
        ov_spec.message = "Check";
        ov_spec.severity = OverlaySeverity::Warning;
        ov_spec.anchor = OverlayAnchor::BottomRight;
        ov_spec.dismissible = true;
        ov_spec.actions.push_back({"act", "Open", true, true});
        const auto ov = badge_wb.place_overlay(ov_spec, {0.f, 0.f, 900.f, 600.f});
        check(ov.width > 0.f && ov.height > 0.f, "Overlay failed to place");
        check(badge_wb.overlay_contains(ov.x + ov.width * 0.5f, ov.y + ov.height * 0.5f),
            "overlay_contains missed point inside visible overlay");
        check(!badge_wb.overlay_contains(10.f, 10.f), "overlay_contains matched point outside overlay");
        badge_wb.hide_overlay("toast-check");
        check(!badge_wb.overlay_contains(ov.x + ov.width * 0.5f, ov.y + ov.height * 0.5f),
            "overlay_contains matched hidden overlay");

        CollectionSnapshot snap{"badged-list", "List", CollectionState::Ready, {}, {
            {"r1", "First item", "detail", "", 0, std::nullopt, std::nullopt, std::nullopt, "42"},
        }};
        badge_wb.place_collection(snap, {60, 50, 300, 200}, "list-mount");
        check(badge_wb.collection_bounds("list-mount").width > 0.f, "Badged collection did not mount");
        badge_wb.render(900, 600);
    }
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    const Frame frame{900,600};
    workbench.update(frame, {});

    auto layout = sample_views();
    ActionRegistry actions;
    ContextKeyService context;
    WorkbenchController controller(layout, actions, context);
    controller.sync_context_keys(&workbench, {}, 3, true);
    controller.present(workbench, frame, {0, 48, 0});
    check(context.get(ctx_editor_group_count) == ContextValue{3.0} &&
        context.truthy(ctx_editor_has_document) && context.truthy(ctx_multiple_editor_groups),
        "Present overwrote the host's editor context");
    check_no_messages();
    std::puts("Workbench present preserved host editor context");
}

// The controller's tab menu holds the Quick Pick only while its own session is open, and focus follows a split into
// the group it creates.
void closing_editor_does_not_close_replacement(Workbench& workbench) {
    ViewLayout layout{{}};
    ActionRegistry actions;
    ContextKeyService context;
    WorkbenchController controller(layout, actions, context);
    int replacement_closed = 0;
    ViewPaneDescriptor original;
    original.id = "replacement";
    original.default_area = ViewArea::Editor;
    original.on_visibility_changed = [&](bool shown) {
        if (shown) return;
        controller.unregister_view("replacement");
        ViewPaneDescriptor replacement;
        replacement.id = "replacement";
        replacement.default_area = ViewArea::Editor;
        replacement.on_close = [&] { ++replacement_closed; controller.unregister_view("replacement"); };
        controller.register_view(std::move(replacement));
    };
    controller.register_view(std::move(original));
    controller.place_editors(workbench, {0, 0, 900, 600});
    check(controller.close_editor("replacement"), "Closing the original editor failed");
    check(replacement_closed == 0 && controller.editors().location("replacement"),
        "Closing an editor closed the newly registered replacement");
}

void verify_editor_views(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    closing_editor_does_not_close_replacement(workbench);
    const Frame frame{900, 600};
    auto layout = sample_views();
    ActionRegistry actions;
    ContextKeyService context;
    WorkbenchController controller(layout, actions, context);
    ViewPaneDescriptor viewport;
    viewport.id = "viewport";
    viewport.title = "Viewport";
    viewport.default_area = ViewArea::Editor;
    viewport.duplicate = [&controller]() -> std::optional<std::string> {
        ViewPaneDescriptor copy;
        copy.id = "viewport.2";
        copy.title = "Viewport";
        copy.default_area = ViewArea::Editor;
        copy.on_close = [&controller] { controller.unregister_view("viewport.2"); };
        controller.register_view(std::move(copy));
        return std::string("viewport.2");
    };
    controller.register_view(std::move(viewport));

    // The host places its own picker only when the controller's menu does not hold the Quick Pick, and takes results
    // after the controller's dispatch.
    std::vector<std::string> host_results;
    const std::vector<CommandContribution> host_items{{"host.item", "Host Item"}};
    const auto draw = [&](bool editors = true) {
        workbench.update(frame, {});
        const auto geometry = controller.present(workbench, frame, {0, 0, 0});
        if (editors) controller.place_editors(workbench, geometry.editor);
        controller.dispatch(workbench);
        if (const auto picked = workbench.take_quick_pick_result()) host_results.push_back(picked->id);
        if (workbench.quick_pick_open() && !controller.editor_menu_open())
            workbench.place_quick_pick(host_items, {12, 30, 876, 400});
        workbench.render(900, 600);
    };
    const auto tab = [&](std::string_view view) {
        const auto group = controller.editors().location(std::string(view));
        return group ? view_mount_control_id("workbench.editors." + std::to_string(*group),
            view_header_id(ViewHeaderAction::View, view)) : std::string{};
    };
    const auto open_menu = [&] {
        const auto box = workbench.bounds(tab("viewport"));
        check(box.width > 0 && box.height > 0, "Editor views: the controller placed no tab for the view");
        Input click;
        click.x = box.x + box.width / 2;
        click.y = box.y + box.height / 2;
        click.context_click = true;
        workbench.input(click);
        draw();
    };
    draw();
    draw();

    open_menu();
    check(controller.editor_menu_open() && workbench.quick_pick_open() &&
        workbench.quick_pick_bounds("close").height > 0 && workbench.quick_pick_bounds("split-right").height > 0,
        "Editor views: a tab's context request did not open its menu with a copy's splits");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
    draw();
    check(!controller.editor_menu_open() && !workbench.quick_pick_open() && host_results.empty(),
        "Editor views: dismissing the tab menu left it open or reached the host");

    open_menu();
    check(controller.editor_menu_open(), "Editor views: the tab menu did not reopen");
    workbench.open_quick_pick({"Host picker", "No host items."});
    check(!controller.editor_menu_open(), "Editor views: the tab menu kept a Quick Pick the host replaced");
    draw(false);
    check(workbench.quick_pick_open() && workbench.quick_pick_bounds("host.item").height > 0,
        "Editor views: a frame without place_editors closed or replaced the host's picker");
    draw();
    check(workbench.quick_pick_open() && workbench.quick_pick_bounds("host.item").height > 0 &&
        workbench.quick_pick_bounds("close").height == 0, "Editor views: the controller placed over the host's picker");
    workbench.input_quick_pick({{}, {}, {QuickPickKey::Accept}});
    draw();
    check(host_results == std::vector<std::string>{"host.item"} && controller.editors().group(0).tabs.size() == 1,
        "Editor views: the host's picker result did not reach the host");

    host_results.clear();
    open_menu();
    const auto split = workbench.quick_pick_bounds("split-right");
    workbench.input_quick_pick({{split.x + split.width / 2, split.y + split.height / 2, 0, true}});
    workbench.input_quick_pick({{split.x + split.width / 2, split.y + split.height / 2, 0, false, true}});
    draw();
    check(!controller.editor_menu_open() && host_results.empty() && controller.editors().active_groups().size() == 2,
        "Editor views: the tab menu's Split Right did not split or reached the host");
    draw();
    check(!tab("viewport.2").empty() && workbench.focused_control() == tab("viewport.2"),
        "Editor views: focus did not follow the split into the copy's tab");

    // A focus request for an editor view whose tab is closed neither focuses its hidden pane nor clears the focus.
    int notes_focused = 0;
    ViewPaneDescriptor notes;
    notes.id = "notes";
    notes.title = "Notes";
    notes.default_area = ViewArea::Editor;
    notes.open_by_default = false;
    notes.on_focus = [&notes_focused] {
        ++notes_focused;
        return true;
    };
    controller.register_view(std::move(notes));
    const std::string focused(workbench.focused_control());
    controller.request_focus("notes");
    draw();
    check(notes_focused == 0 && workbench.focused_control() == focused && controller.pending_focus().empty(),
        "Editor views: a focus request for a closed view focused its pane or cleared the workbench's focus");
    controller.unregister_view("notes");
    check_no_messages();
    std::puts("Editor views passed the tab menu's Quick Pick session, host pickers and split focus");
}

// The Canvas Diagnostics view's host side. navigate_canvas() zooms x at the pointer with Ctrl+wheel and pans with the
// wheel and with a drag from empty space; a click selects its item, the arrows move item focus and Enter selects the
// focused item. The scene's widget item gets a label in the badge colors.
struct CanvasDiagnosticsHost {
    Canvas& canvas;
    std::vector<std::string> selection;
    CanvasNavigation navigation;

    static void build_widget(const CanvasItem&, Rml::Element& container) {
        auto label = container.GetOwnerDocument()->CreateElement("div");
        label->SetProperty("display", "block");
        label->SetProperty("width", "100%");
        label->SetProperty("height", "100%");
        label->SetProperty("overflow", "hidden");
        label->SetProperty("font-size", "var(--font-micro)");
        label->SetProperty("line-height", "var(--line-badge)");
        label->SetProperty("color", "var(--vscode-badge-foreground)");
        label->SetProperty("background-color", "var(--vscode-badge-background)");
        label->SetInnerRML("Widget");
        container.AppendChild(std::move(label));
    }

    void tick() {
        for (const auto& event : canvas.take_events()) {
            if (navigate_canvas(canvas, navigation, event)) continue;
            switch (event.type) {
            case CanvasEventType::Click:
                selection.clear();
                if (!event.item.empty()) selection.push_back(event.item);
                break;
            case CanvasEventType::Key:
                if (canvas.focused_item().empty()) canvas.focus_item("clip.0");
                else if (const auto next = canvas.neighbor(canvas.focused_item(), event.key))
                    canvas.focus_item(*next);
                break;
            case CanvasEventType::Activate: selection = {event.item}; break;
            default: break;
            }
        }
        canvas.set_selection(selection);
    }
};

// The Canvas Diagnostics editor view with 1,000 clips, in a content context on OpenGL, driven through the workbench's
// editor groups and the content context's input: hits, culling, label pixels, a click, a drag, Ctrl+wheel, the widget
// on clip 0 and its clipping, the arrows and Enter, both built-in themes and a dp ratio change.
void verify_canvas(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::Dark2026)));
    Frame frame{900, 600};
    auto layout = sample_views();
    ActionRegistry actions;
    ContextKeyService context;
    WorkbenchController controller(layout, actions, context);

    auto* content = Rml::CreateContext("canvas-diagnostics-content", {frame.width, frame.height});
    check(content, "Canvas: the content context was not created");
    struct RemoveContent {
        ~RemoveContent() { Rml::RemoveContext("canvas-diagnostics-content"); }
    } remove_content;
    std::string theme_sheet = workbench.theme_stylesheet();
    auto* document = content->LoadDocumentFromMemory("<rml><head><style>" + theme_sheet +
        "</style></head><body style=\"font-family: Workbench Sans; margin: 0;\"></body></rml>");
    check(document, "Canvas: the content document did not load");
    document->Show();
    RmlPanes panes;
    auto* pane = panes.create("canvas_diagnostics", *document);
    check(pane, "Canvas: the pane was not created");
    pane->SetProperty("background-color", "var(--vscode-editor-background)");
    panes.set_visible("canvas_diagnostics", false);
    auto canvas = std::make_unique<Canvas>(*pane, "diagnostics");
    canvas->element()->SetProperty("width", "100%");
    canvas->element()->SetProperty("height", "100%");
    show_canvas_diagnostics(*canvas);
    canvas->set_view({{0, 0}, 4, 1});
    CanvasDiagnosticsHost host{*canvas};
    canvas->set_widget_builder(CanvasDiagnosticsHost::build_widget);

    Rect placed;
    ViewPaneDescriptor view;
    view.id = "canvas_diagnostics";
    view.title = "Canvas Diagnostics";
    view.default_area = ViewArea::Editor;
    view.on_layout = [&](const Rect& bounds) {
        placed = bounds;
        panes.place("canvas_diagnostics", bounds);
        panes.set_visible("canvas_diagnostics", true);
    };
    view.on_visibility_changed = [&](bool visible) {
        if (!visible) panes.set_visible("canvas_diagnostics", false);
    };
    controller.register_view(std::move(view));

    const auto draw = [&] {
        host.tick();
        workbench.update(frame, {});
        if (workbench.theme_stylesheet() != theme_sheet) {
            theme_sheet = workbench.theme_stylesheet();
            document->SetStyleSheetContainer(Rml::Factory::InstanceStyleSheetString(theme_sheet));
        }
        const auto geometry = controller.present(workbench, frame, {0, 0, 0});
        controller.place_editors(workbench, geometry.editor);
        controller.dispatch(workbench);
        content->Update();
        glViewport(0, 0, frame.width, frame.height);
        workbench.render(frame.width, frame.height, *content);
    };
    draw();
    std::size_t built = canvas->stats().items_built;
    draw();
    built += canvas->stats().items_built;
    check(placed.width > 400 && placed.height > 300 && canvas->view_size().x == placed.width,
        "Canvas: the editor view did not place the canvas over its pane");

    // The pixel whose left top edge is nearest a view point, as the canvas snaps edges: the editor pane may sit at a
    // fractional pixel.
    const auto pixel = [&](double x, double y) {
        return read_pixel(frame, static_cast<float>(std::round(placed.x + x * frame.scale)),
            static_cast<float>(std::round(placed.y + y * frame.scale)));
    };
    const auto centre = [&](std::string_view id) {
        const auto box = canvas->item_bounds(id);
        check(bool(box), "Canvas: an item of the scene has no bounds");
        return CanvasPoint{box->x + box->width / 2, box->y + box->height / 2};
    };
    const auto color = [&](const char* id) { return *workbench.theme_color(id); };
    const auto is = [&](double x, double y, const char* id) { return close_to(pixel(x, y), rgb(color(id))); };

    // Hits, culling and colors in Dark 2026. Clip 41 is row 1, slot 1: from x 100 to 188 dp and y 66 to 94 dp.
    check(canvas->hit({180, 70}) == std::optional<std::string>("clip.41") &&
        canvas->hit({144, 85}) == std::optional<std::string>("clip.41"), "Canvas: a clip's centre missed it");
    check(canvas->hit({120, 72}) == std::optional<std::string>("key.41.0"), "Canvas: a key diamond missed");
    check(!canvas->hit({20, 28}) && !canvas->hit({192, 80}), "Canvas: empty space hit an item");
    const auto row = canvas->hit_rect({0, 64, 480, 32});
    check(row.size() == 15 && row.front() == "clip.40" && std::count(row.begin(), row.end(), "key.44.1") == 1 &&
        std::none_of(row.begin(), row.end(), [](const std::string& id) { return id.rfind("label.", 0) == 0; }),
        "Canvas: hit_rect over a row did not return its five clips and ten keys");
    check(built > 0 && built < 4000,
        "Canvas: culling built every item of the layers");
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::Light2026}) {
        workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(theme)));
        draw();
        check(is(180, 70, "charts.blue") && is(120, 72, "charts.green") && is(96, 20, "editorRuler.foreground") &&
            close_to(pixel(240, 10), over(color("focusBorder"), color("editor.background"))),
            "Canvas: a clip, key, tick or the playhead does not draw its theme color");
    }

    // A label draws ink inside its clip, elided to it, and nothing in the pixel column after the clip, the gap's
    // middle at 1.5 dp per frame.
    canvas->set_view({{0, 0}, 1.5, 1});
    draw();
    const auto label = *canvas->item_bounds("label.41");
    const auto clip = *canvas->item_bounds("clip.41");
    int ink = 0, leaked = 0;
    for (double y = label.y; y < label.y + label.height; y += 1) {
        for (double x = label.x; x < clip.x + clip.width - 1; x += 1) ink += is(x, y, "charts.blue") ? 0 : 1;
        leaked += is(clip.x + clip.width + 1, y, "editor.background") ? 0 : 1;
    }
    check(ink > 10 && leaked == 0, "Canvas: a label drew no ink inside its clip or drew past its right edge");

    // A click selects, a drag from empty space pans and Ctrl+wheel zooms x at the pointer.
    canvas->set_view({{0, 0}, 4, 1});
    draw();
    const auto move = [&](double x, double y) {
        content->ProcessMouseMove(int(std::lround(placed.x + x * frame.scale)),
            int(std::lround(placed.y + y * frame.scale)), 0);
    };
    move(180, 70);
    content->ProcessMouseButtonDown(0, 0);
    content->ProcessMouseButtonUp(0, 0);
    draw();
    check(host.selection == std::vector<std::string>{"clip.41"} &&
        close_to(pixel(180, 70), over(color("list.activeSelectionBackground"), color("editor.background"))),
        "Canvas: a click did not select the clip under it");
    const auto before = *canvas->item_bounds("clip.41");
    move(300, 28);
    content->ProcessMouseButtonDown(0, 0);
    for (int step = 1; step <= 4; ++step) move(300 - 25.0 * step, 28);
    content->ProcessMouseButtonUp(0, 0);
    draw();
    check(std::abs(canvas->view().origin.x - 25) < 1e-9 && canvas->view().origin.y == 0 &&
        std::abs(canvas->item_bounds("clip.41")->x - (before.x - 100)) < 1e-3 && is(150, 70, "charts.blue"),
        "Canvas: a drag from empty space did not pan by its distance");
    const CanvasPoint anchor{300, 80};
    const auto under = canvas->view().to_content(anchor);
    move(anchor.x, anchor.y);
    content->ProcessMouseWheel(Rml::Vector2f(0, -2), Rml::Input::KM_CTRL);
    draw();
    const auto still = canvas->view().to_view(under);
    check(canvas->view().scale_x > 4 && std::abs(still.x - anchor.x) < 1 && canvas->view().scale_y == 1,
        "Canvas: Ctrl+wheel did not zoom x at the pointer");

    // The widget item's container sits on clip 0 after a pan and a zoom, and the canvas clips it.
    canvas->set_view({{0, 0}, 4, 1});
    draw();
    const auto beside = pixel(-10, 38);
    move(300, 28);
    content->ProcessMouseButtonDown(0, 0);
    for (int step = 1; step <= 4; ++step) move(300 + 10.0 * step, 28);
    content->ProcessMouseButtonUp(0, 0);
    draw();
    const bool panned = canvas->view().origin.x == -10;
    move(300, 80);
    content->ProcessMouseWheel(Rml::Vector2f(0, -1), Rml::Input::KM_CTRL);
    draw();
    const auto on_item = [&](std::string_view id) {
        const auto box = *canvas->item_bounds(id);
        const auto offset = canvas->element()->GetAbsoluteOffset(Rml::BoxArea::Content);
        const double ratio = content->GetDensityIndependentPixelRatio();
        return Rect{static_cast<float>(offset.x + box.x * ratio), static_cast<float>(offset.y + box.y * ratio),
            static_cast<float>(box.width * ratio), static_cast<float>(box.height * ratio)};
    };
    const auto container_box = [&] {
        auto* container = canvas->element()->GetChild(0);
        const auto offset = container->GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = container->GetBox().GetSize(Rml::BoxArea::Border);
        return Rect{offset.x, offset.y, size.x, size.y};
    };
    const auto widget_box = on_item("widget"), clip_zero = on_item("clip.0");
    check(panned && canvas->view().scale_x > 4 && canvas->stats().widgets == 1 &&
        canvas->element()->GetNumChildren() == 1, "Canvas: the pan and zoom left no widget container on clip 0");
    const auto container = container_box();
    check(std::abs(container.x - widget_box.x) <= 1 && std::abs(container.y - widget_box.y) <= 1 &&
        std::abs(container.width - widget_box.width) <= 1 && std::abs(container.height - widget_box.height) <= 1 &&
        container.x >= clip_zero.x && container.x + container.width <= clip_zero.x + clip_zero.width &&
        container.y >= clip_zero.y && container.y + container.height <= clip_zero.y + clip_zero.height,
        "Canvas: the widget container does not sit on clip 0 after a pan and a zoom");
    // At 8 dp per frame from frame 12 the widget spans view x -24 to 24: the part inside the canvas draws its label's
    // background over the clip, and nothing draws left of the canvas.
    canvas->set_view({{12, 0}, 8, 1});
    draw();
    const auto clipped = container_box();
    check(canvas->stats().widgets == 1 && clipped.x < placed.x - 20 &&
        close_to(pixel(22, 38), over(color("badge.background"), color("charts.blue"))) &&
        pixel(-10, 38) == beside, "Canvas: the canvas did not clip the widget container at its edge");

    // The arrows move item focus and Enter selects the focused item; the host moves focus as it takes each key.
    canvas->set_view({{0, 0}, 4, 1});
    for (const auto key : {Rml::Input::KI_RIGHT, Rml::Input::KI_RIGHT, Rml::Input::KI_RETURN}) {
        content->ProcessKeyDown(key, 0);
        draw();
    }
    check(canvas->focused_item() == "clip.1" && host.selection == std::vector<std::string>{"clip.1"},
        "Canvas: the arrows did not move item focus or Enter did not select");
    AccessibilityFrame published;
    canvas->describe_accessibility(published, "", frame.framebuffer_scale);
    check(published.focused == "host/canvas/diagnostics/item/clip.1" && published.controls.size() > 10 &&
        published.controls.front().id == "host/canvas/diagnostics",
        "Canvas: the list and its clips were not published");
    workbench.publish_accessibility(published);

    // A dp ratio change keeps the view in dp and draws at the new pixel size.
    canvas->set_view({{0, 0}, 4, 1});
    frame.scale = 2;
    content->SetDensityIndependentPixelRatio(2);
    refresh_design_metrics(*document);
    draw();
    draw();
    check(canvas->stats().text_sizes == 1 && is(180, 70, "charts.blue") && is(120, 72, "charts.green") &&
        canvas->hit({180, 70}) == std::optional<std::string>("clip.41"),
        "Canvas: a dp ratio change did not redraw the scene at the new ratio");
    check_no_messages();
    std::puts("Canvas Diagnostics passed hits, culling, labels, input, both themes and a dp ratio change");
}

// The timeline scrubber draws its track, range and handle in theme colors read from its element when it renders, so
// a theme, a customization, Frame::light or Frame::contrast shows in the frame that replaces the content's sheet.
void verify_scrubber(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::Dark2026)));
    Frame frame{900, 600};

    auto* content = Rml::CreateContext("scrubber-content", {frame.width, frame.height});
    check(content, "Scrubber: the content context was not created");
    struct RemoveContent {
        ~RemoveContent() { Rml::RemoveContext("scrubber-content"); }
    } remove_content;
    std::string theme_sheet = workbench.theme_stylesheet();
    auto* document = content->LoadDocumentFromMemory("<rml><head><style>" + theme_sheet +
        "</style></head><body style=\"font-family: Workbench Sans; margin: 0;\"></body></rml>");
    check(document, "Scrubber: the content document did not load");
    document->Show();
    RmlPanes panes;
    auto* pane = panes.create("scrubber", *document);
    check(pane, "Scrubber: the pane was not created");
    pane->SetProperty("background-color", "var(--vscode-editor-background)");
    panes.place("scrubber", {500, 400, 216, 40});
    TimelineScrubberOptions scrubber_options;
    scrubber_options.count = 100;
    scrubber_options.first = 20;
    scrubber_options.last = 79;
    scrubber_options.position = 50;
    auto* scrubber = append_timeline_scrubber(*pane, scrubber_options);
    check(scrubber, "Scrubber: the scrubber was not appended");

    const auto draw = [&] {
        workbench.update(frame, {});
        if (workbench.theme_stylesheet() != theme_sheet) {
            theme_sheet = workbench.theme_stylesheet();
            document->SetStyleSheetContainer(Rml::Factory::InstanceStyleSheetString(theme_sheet));
        }
        content->Update();
        glViewport(0, 0, frame.width, frame.height);
        workbench.render(frame.width, frame.height, *content);
    };
    draw();

    // The track runs 8 dp inside the content box, 2 dp per frame over 200 dp: the range covers frames 20 to 79, and
    // the handle frame 50. Samples sit on the vertical centre, clear of the edges.
    const auto offset = scrubber->GetAbsoluteOffset(Rml::BoxArea::Content).Round();
    const auto size = scrubber->GetBox().GetSize(Rml::BoxArea::Content);
    check(size.x == 216 && size.y >= 16, "Scrubber: the scrubber does not fill the pane's width");
    const float centre_y = offset.y + std::floor(size.y / 2) + .5f;
    const auto at_frame = [&](int frame_number) { return offset.x + 8 + 2.f * frame_number + .5f; };
    const float track_x = at_frame(10), range_x = at_frame(35), handle_x = at_frame(50);
    const float below_y = offset.y + size.y + 4;
    const auto pixel_at = [&](float x, float y) { return read_pixel(frame, x, y); };
    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        return found ? *found : ThemeColor{0, 0, 0, 0};
    };
    // The pixel of colors drawn in order over the pane's background, which every theme the check uses fills.
    const auto stacked = [&](std::initializer_list<const char*> ids) {
        const auto background = color("editor.background");
        check(background.a == 1, "Scrubber: the pane's background is translucent");
        ThemeColor beneath = background;
        for (const char* id : ids) {
            const auto top = color(id);
            const auto mixed = over(top, beneath);
            beneath = {double(mixed[0]), double(mixed[1]), double(mixed[2]), 1};
        }
        return rgb(beneath);
    };
    const auto within = [](const Pixel& pixel, const Rgb& expected, int tolerance) {
        return std::abs(pixel[0] - expected[0]) <= tolerance && std::abs(pixel[1] - expected[1]) <= tolerance &&
            std::abs(pixel[2] - expected[2]) <= tolerance;
    };
    // The enabled scrubber without focus: the track, the range over it and the handle over the range.
    const auto check_enabled = [&](const char* theme) {
        const std::string where = std::string(" (") + theme + ")";
        check(within(pixel_at(handle_x, below_y), stacked({}), 2),
            ("Scrubber: something covers the pane below the scrubber" + where).c_str());
        check(within(pixel_at(range_x, centre_y), stacked({"input.background", "scrollbarSlider.activeBackground"}), 2),
            ("Scrubber: the range does not read scrollbarSlider.activeBackground" + where).c_str());
        check(within(pixel_at(handle_x, centre_y),
            stacked({"input.background", "scrollbarSlider.activeBackground", "foreground"}), 2),
            ("Scrubber: the handle does not read foreground" + where).c_str());
        check(within(pixel_at(track_x, centre_y), stacked({"input.background"}), 2),
            ("Scrubber: the track does not read input.background" + where).c_str());
    };

    check_enabled("Dark 2026");
    scrubber->Focus();
    draw();
    check(scrubber->IsPseudoClassSet("focus") && within(pixel_at(handle_x, centre_y),
        stacked({"input.background", "scrollbarSlider.activeBackground", "focusBorder"}), 2),
        "Scrubber: a focused handle does not read focusBorder");
    scrubber->Blur();
    scrubber_options.enabled = false;
    check(update_timeline_scrubber(*scrubber, scrubber_options), "Scrubber: the update was refused");
    draw();
    check(within(pixel_at(range_x, centre_y), stacked({"input.background", "scrollbarSlider.background"}), 2),
        "Scrubber: a disabled range does not read scrollbarSlider.background");
    check(within(pixel_at(handle_x, centre_y),
        stacked({"input.background", "scrollbarSlider.background", "disabledForeground"}), 2),
        "Scrubber: a disabled handle does not read disabledForeground");
    scrubber_options.enabled = true;
    update_timeline_scrubber(*scrubber, scrubber_options);
    draw();
    check_enabled("Dark 2026, enabled again");

    // A host variable that RmlUi cannot resolve logs an error on each read, so the scrubber reads it once per sheet
    // and draws nothing for that part until the sheet changes.
    const auto count_substitution_errors = [] {
        const auto found = std::count_if(logged_messages.begin(), logged_messages.end(),
            [](const std::string& message) { return message.find("Invalid substitution") != std::string::npos; });
        logged_messages.clear();
        return found;
    };
    document->SetStyleSheetContainer(Rml::Factory::InstanceStyleSheetString(theme_sheet +
        "body { --vscode-scrollbarSlider-activeBackground: var(--undefined); }"));
    for (int index = 0; index < 10; ++index) draw();
    check(count_substitution_errors() <= 1, "Scrubber: an unresolved color was read again in every frame");
    check(within(pixel_at(range_x, centre_y), stacked({"input.background"}), 2),
        "Scrubber: an unresolved range color drew something");
    document->SetStyleSheetContainer(Rml::Factory::InstanceStyleSheetString(theme_sheet));
    draw();
    check(count_substitution_errors() == 0, "Scrubber: a fixed sheet still logged a substitution error");
    check_enabled("Dark 2026, sheet fixed");

    // Under high contrast the track has a 1 dp outline in contrastBorder, which no other theme colors. The track spans
    // rows 10 to 13 of the 25 dp content box and columns 8 to 207, so the outline holds row 9, row 14 and columns 7
    // and 208.
    const auto check_outline = [&](bool contrast, const char* theme) {
        const std::string where = std::string(" (") + theme + ")";
        const auto expected = contrast ? stacked({"contrastBorder"}) : stacked({});
        const float left = offset.x + 7.5f, right = offset.x + 208.5f;
        for (const auto& [x, y] : {std::pair{track_x, centre_y - 3}, std::pair{track_x, centre_y + 2},
                std::pair{left, centre_y}, std::pair{right, centre_y}})
            check(within(pixel_at(x, y), expected, contrast ? 2 : 0),
                ("Scrubber: the track's outline does not read contrastBorder" + where).c_str());
        check(within(pixel_at(track_x, centre_y - 4), stacked({}), 0) &&
            within(pixel_at(offset.x + 6.5f, centre_y), stacked({}), 0),
            ("Scrubber: the track's outline is wider than 1 dp" + where).c_str());
    };
    check_outline(false, "Dark 2026");

    // The same element follows each theme in the frame that replaces the sheet, with no option update between.
    const std::pair<BuiltinTheme, const char*> themes[] = {{BuiltinTheme::Light2026, "Light 2026"},
        {BuiltinTheme::HighContrastDark, "Dark High Contrast"}, {BuiltinTheme::HighContrastLight,
        "Light High Contrast"}, {BuiltinTheme::Dark2026, "Dark 2026 again"}};
    for (const auto& [theme, name] : themes) {
        workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(theme)));
        draw();
        check_enabled(name);
        check_outline(theme == BuiltinTheme::HighContrastDark || theme == BuiltinTheme::HighContrastLight, name);
    }
    workbench.set_color_customizations({{"scrollbarSlider.activeBackground", parse_theme_color("#d0402080")},
        {"foreground", parse_theme_color("#20c040")}});
    draw();
    check(color("foreground").g == 0xc0, "Scrubber: the customization did not apply");
    check_enabled("customized");
    workbench.set_color_customizations({});
    workbench.set_color_theme(nullptr);
    frame.light = true;
    draw();
    check_enabled("Frame::light");
    frame.light = false;
    frame.contrast = ContrastColors{0x000000, 0xffffff, 0x00ffff, 0x000000, 0x808080};
    draw();
    check_enabled("Frame::contrast");
    frame.contrast.reset();
    draw();
    check_enabled("Frame without contrast");
    check_no_messages();
    std::puts("Scrubber passed its theme colors in the built-in themes, a customization, Frame::light and contrast");
}

// A host's sheet for the property panel, as a Properties pane would style it: the key button is a row-high square
// whose glyph takes the color of its key state. The glyph's font and centering come from the theme sheet.
constexpr char property_host_stylesheet[] = R"rcss(
.property { display: block; padding: var(--space-2) var(--space-4); }
.property label { display: block; font-size: var(--font-small); line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground); }
.property input { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    padding: 0 var(--space-2); line-height: var(--line-row); border: var(--border-width) var(--vscode-input-border);
    background-color: var(--vscode-input-background); color: var(--vscode-input-foreground); tab-index: auto; }
.property-controls { display: flex; flex-direction: row; align-items: center; }
.property-controls input { flex: 1; min-width: 0; }
.property-key { flex: none; width: var(--size-row); height: var(--size-row); color: var(--vscode-icon-foreground);
    tab-index: auto; }
.property-key.property-animated { color: var(--vscode-charts-green); }
.property-key.property-keyed { color: var(--vscode-charts-yellow); }
)rcss";

// The property panel's time field and key buttons in a host's content document: the time field shows frames and
// commits flicks, each key state draws its color, a field without a key state has no button, the buttons take
// their size from the metric tokens, take focus from the keyboard and report clicks by ID.
void verify_property_fields(GLFWwindow* window, const std::vector<unsigned char>& font) {
    auto options = check_options(font);
    options.controls.clear();
    Workbench workbench(window, std::move(options));
    workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(BuiltinTheme::Dark2026)));
    Frame frame{900, 600};

    auto* content = Rml::CreateContext("property-content", {frame.width, frame.height});
    check(content, "Property fields: the content context was not created");
    struct RemoveContent {
        ~RemoveContent() { Rml::RemoveContext("property-content"); }
    } remove_content;
    std::string theme_sheet = workbench.theme_stylesheet();
    auto* document = content->LoadDocumentFromMemory("<rml><head><style>" + theme_sheet + property_host_stylesheet +
        "</style></head><body style=\"font-family: Workbench Sans; margin: 0;\"></body></rml>");
    check(document, "Property fields: the content document did not load");
    document->Show();
    RmlPanes panes;
    auto* pane = panes.create("properties", *document);
    check(pane, "Property fields: the pane was not created");
    pane->SetProperty("background-color", "var(--vscode-editor-background)");
    // The vector's three inputs share what its two key buttons leave. Whole-pixel inputs keep the edges below exact.
    const auto row = design_metric(*pane, "--size-row");
    panes.place("properties", {400, 100, 2 * design_metric(*pane, "--space-4") + 2 * row + 3 * 75, 240});

    // A frame at 24000/1001 is 29,429,400 flicks.
    const PropertyFrameRate rate{24000, 1001};
    PropertyField time{"example-time", "Time", time_draft(12 * 29'429'400, rate), PropertyKind::Time};
    time.frame_rate = rate;
    time.key = PropertyKeyState::Keyed;
    PropertyField location{"example-location", "Location", "", PropertyKind::Vector};
    location.components = {{"x", "X", "1", ""}, {"y", "Y", "2", ""}, {"z", "Z", "3", ""}};
    location.components[0].key = PropertyKeyState::Animated;
    location.components[1].key = PropertyKeyState::Unkeyed;
    PropertyField name{"example-name", "Name", "Cube"};
    pane->SetInnerRML(property_panel_markup({time, location, name}));

    // Clicks wait in a queue that the host drains after the frame, as change events do in a Properties pane. A click
    // on the glyph targets the button.
    struct ClickQueue final : Rml::EventListener {
        std::vector<std::string> clicked;
        void ProcessEvent(Rml::Event& event) override {
            if (auto* target = event.GetTargetElement()) clicked.push_back(target->GetId());
        }
    } clicks;
    pane->AddEventListener(Rml::EventId::Click, &clicks);
    struct RemoveListener {
        Rml::Element* pane;
        ClickQueue* clicks;
        ~RemoveListener() { pane->RemoveEventListener(Rml::EventId::Click, clicks); }
    } remove_listener{pane, &clicks};

    const auto draw = [&] {
        workbench.update(frame, {});
        if (workbench.theme_stylesheet() != theme_sheet) {
            theme_sheet = workbench.theme_stylesheet();
            document->SetStyleSheetContainer(
                Rml::Factory::InstanceStyleSheetString(theme_sheet + property_host_stylesheet));
        }
        content->Update();
        glViewport(0, 0, frame.width, frame.height);
        workbench.render(frame.width, frame.height, *content);
    };
    draw();

    auto* time_input = dynamic_cast<Rml::ElementFormControl*>(document->GetElementById("example-time"));
    check(time_input && time_input->GetValue() == "12", "Property fields: the time field does not show its frame");
    const auto committed = validate_property(time, "12.5");
    check(committed && std::get<std::int64_t>(*committed.value) == 25 * 14'714'700,
        "Property fields: a typed frame did not commit its flicks");
    check(!document->GetElementById("example-location-z-key") && !document->GetElementById("example-name-key") &&
        !document->GetElementById("example-location-key"), "Property fields: a field without a key state has a button");

    const auto color = [&](const char* id) {
        const auto found = workbench.theme_color(id);
        return found ? *found : ThemeColor{0, 0, 0, 0};
    };
    check(row >= design_metric(*pane, "--size-pointer-target"), "Property fields: row is smaller than a pointer target");
    struct Button {
        const char* id;
        const char* input;
        const char* name;
        const char* color;
    };
    const Button buttons[] = {{"example-time-key", "example-time", "Key Time", "charts.yellow"},
        {"example-location-x-key", "example-location-x", "Key Location X", "charts.green"},
        {"example-location-y-key", "example-location-y", "Key Location Y", "icon.foreground"}};
    const auto check_buttons = [&](const char* theme) {
        const std::string where = std::string(" (") + theme + ")";
        const auto background = color("editor.background");
        for (const auto& button : buttons) {
            auto* element = document->GetElementById(button.id);
            auto* input = document->GetElementById(button.input);
            check(element && element->GetTagName() == "button" && input,
                ("Property fields: a key button is missing" + where).c_str());
            check(element->GetAttribute<Rml::String>("aria-label", "") == button.name,
                ("Property fields: a key button's accessible name" + where).c_str());
            const auto box = element->GetBox().GetSize(Rml::BoxArea::Border);
            const auto at = element->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto input_at = input->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto input_box = input->GetBox().GetSize(Rml::BoxArea::Border);
            check(box.x == row && box.y == row && input_box.y == row,
                ("Property fields: a key button is not a row-high square" + where).c_str());
            check(at.y == input_at.y && at.x == input_at.x + input_box.x,
                ("Property fields: a key button does not follow its input on its row" + where).c_str());
            const auto expected = over(color(button.color), background);
            const auto& computed = element->GetComputedValues().color();
            check(std::abs(computed.red - expected[0]) <= 1 && std::abs(computed.green - expected[1]) <= 1 &&
                std::abs(computed.blue - expected[2]) <= 1,
                ("Property fields: a key button's color is not its state's color ID" + where).c_str());
            // The glyph's stroke covers whole pixels, which show the state's color.
            bool drawn = false;
            for (int y = 0; y < int(row) && !drawn; ++y)
                for (int x = 0; x < int(row) && !drawn; ++x)
                    drawn = close_to(read_pixel(frame, at.x + x + .5f, at.y + y + .5f), expected);
            check(drawn, ("Property fields: a key button's glyph does not draw its state's color" + where).c_str());
        }
    };
    check_buttons("Dark 2026");

    // Tab moves from the time field to its key button, and a click reaches the host by the button's ID.
    time_input->Focus();
    content->ProcessKeyDown(Rml::Input::KI_TAB, 0);
    auto* focused = content->GetFocusElement();
    check(focused && focused->GetId() == "example-time-key", "Property fields: Tab does not reach the key button");
    auto* animated = document->GetElementById("example-location-x-key");
    const auto centre = animated->GetAbsoluteOffset(Rml::BoxArea::Border) + Rml::Vector2f(row / 2, row / 2);
    content->ProcessMouseMove(int(centre.x), int(centre.y), 0);
    content->ProcessMouseButtonDown(0, 0);
    content->ProcessMouseButtonUp(0, 0);
    draw();
    check(std::exchange(clicks.clicked, {}) == std::vector<std::string>{"example-location-x-key"},
        "Property fields: a key button's click did not reach the host by its ID");

    for (const auto& [theme, theme_name] : {std::pair{BuiltinTheme::Light2026, "Light 2026"},
            std::pair{BuiltinTheme::HighContrastDark, "Dark High Contrast"},
            std::pair{BuiltinTheme::HighContrastLight, "Light High Contrast"}}) {
        workbench.set_color_theme(std::make_shared<const ColorTheme>(builtin_color_theme(theme)));
        // The new sheet still ends with the icon rule, so the content document that takes it keeps its glyphs.
        const auto& sheet = workbench.theme_stylesheet();
        check(sheet.rfind("font-family: \"Material Symbols\"") != std::string::npos &&
            sheet.rfind("font-family: \"Material Symbols\"") > sheet.rfind("--vscode-"),
            "Property fields: the theme sheet does not end with the icon rule");
        draw();
        check_buttons(theme_name);
    }
    check_no_messages();
    std::puts("Property fields passed the time field and key buttons in dark, light and high-contrast themes");
}

struct Events {
    Input input;
    std::vector<QuickPickKey> keys;
    bool alt_alone = false, menu_bar = false;
};

#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
struct WebBridgeConfig {
    std::optional<std::uint16_t> port;
    std::filesystem::path static_dir;
};

void register_document_operators(OperatorRegistry& operators) {
    operators.add({"doc.createObject", "Create Object", "Document"},
        [](const Document& document, const OperatorParams& params, const ActionContext&) {
            const auto read_string = [&](const char* key, std::string fallback = {}) {
                const auto found = params.find(key);
                return found == params.end() ? std::move(fallback) : std::get<std::string>(found->second);
            };
            auto id = read_string("id");
            for (unsigned suffix = 1; id.empty(); ++suffix) {
                auto candidate = "object-" + std::to_string(suffix);
                if (!document.contains(candidate)) id = std::move(candidate);
            }
            const auto type = read_string("type", "object");
            const auto parent = read_string("parent");
            Change change;
            if (parent.empty()) change.create(std::move(id), type);
            else change.create_child(parent, std::move(id), type);
            return change;
        });
    operators.add({"doc.setProperty", "Set Property", "Document"},
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            return Change().set(std::get<std::string>(params.at("id")), std::get<std::string>(params.at("property")),
                params.at("value"));
        });
    operators.add({"doc.removeObject", "Remove Object", "Document"},
        [](const Document& document, const OperatorParams& params, const ActionContext&) {
            return remove_with_referrers(document, {std::get<std::string>(params.at("id"))});
        });
}
#endif

void run(GLFWwindow* window, const std::vector<unsigned char>& font, bool verify_only,
        std::shared_ptr<const ColorTheme> theme
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        , const WebBridgeConfig& web_config
#endif
) {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    const auto custom_theme = !verify_only && web_config.port ? theme : nullptr;
#endif
    auto options = verify_only ? check_options(font) : sample_options(font);
    // The interactive example draws VS Code's title bar in place of the native caption.
    if (!verify_only) options.title_bar = TitleBar::Custom;
    Workbench workbench(window, std::move(options));
    if (!verify_only) workbench.set_color_theme(std::move(theme));
    std::vector<ControlState> states = {
        {"Explorer", true, true}, {"Find"}, {"Switch appearance"}, {"Toggle details"}, {"Reset layout"}, {"Inspector"}
    };
    if (verify_only) {
        verify(workbench, states);
        return;
    }

    Events events;
    glfwSetWindowUserPointer(window, &events);
    glfwSetScrollCallback(window, [](GLFWwindow* w, double, double y) {
        static_cast<Events*>(glfwGetWindowUserPointer(w))->input.wheel += static_cast<float>(y);
    });
    glfwSetMouseButtonCallback(window, [](GLFWwindow* w, int button, int action, int) {
        if (button != GLFW_MOUSE_BUTTON_LEFT) return;
        auto& input = static_cast<Events*>(glfwGetWindowUserPointer(w))->input;
        if (action == GLFW_PRESS) input.down = true;
        if (action == GLFW_RELEASE) input.up = true;
    });
    glfwSetKeyCallback(window, [](GLFWwindow* w, int key, int, int action, int mods) {
        auto& events = *static_cast<Events*>(glfwGetWindowUserPointer(w));
        // Alt pressed and released with no other key focuses the menu bar.
        const bool alt = key == GLFW_KEY_LEFT_ALT || key == GLFW_KEY_RIGHT_ALT;
        if (action == GLFW_PRESS) events.alt_alone = alt && !(mods & (GLFW_MOD_SHIFT | GLFW_MOD_CONTROL));
        if (alt && action == GLFW_RELEASE && std::exchange(events.alt_alone, false)) events.menu_bar = true;
        if (action == GLFW_RELEASE) return;
        auto& input = events.input;
        input.shift = (mods & GLFW_MOD_SHIFT) != 0;
        input.ctrl = (mods & GLFW_MOD_CONTROL) != 0;
        if (key == GLFW_KEY_TAB) input.tab = true;
        if (key == GLFW_KEY_ENTER) input.enter = true;
        if (key == GLFW_KEY_SPACE) input.space = true;
        if (key == GLFW_KEY_ESCAPE) input.escape = true;
        const std::pair<int, std::pair<CollectionNavigation, QuickPickKey>> keys[] = {
            {GLFW_KEY_UP, {CollectionNavigation::Previous, QuickPickKey::Up}},
            {GLFW_KEY_DOWN, {CollectionNavigation::Next, QuickPickKey::Down}},
            {GLFW_KEY_LEFT, {CollectionNavigation::Left, QuickPickKey::Left}},
            {GLFW_KEY_RIGHT, {CollectionNavigation::Right, QuickPickKey::Right}},
            {GLFW_KEY_HOME, {CollectionNavigation::First, QuickPickKey::Home}},
            {GLFW_KEY_END, {CollectionNavigation::Last, QuickPickKey::End}},
            {GLFW_KEY_ENTER, {CollectionNavigation::None, QuickPickKey::Accept}},
            {GLFW_KEY_ESCAPE, {CollectionNavigation::None, QuickPickKey::Dismiss}}};
        for (const auto& [code, meaning] : keys) {
            if (key != code) continue;
            if (meaning.first != CollectionNavigation::None) input.collection_navigation = meaning.first;
            events.keys.push_back(meaning.second);
        }
    });

    auto views = sample_views();
    bool light = false;
    auto toggle_view = [&](std::string_view id) {
        const auto area = views.area(id);
        if (views.selected(area) == id) views.set_collapsed(area, true);
        else views.reveal(id);
    };
    // The menu bar lists actions placed on its menus' surfaces.
    ActionRegistry actions;
    actions.add({"example.exit", "Exit", "", "", "", {{"menubar.file", 9, 1}}},
        [&] { glfwSetWindowShouldClose(window, GLFW_TRUE); });
    actions.add({"example.explorer", "Explorer", "", "", "", {{"menubar.view", 1, 1}}},
        [&] { toggle_view("explore"); });
    actions.add({"example.find", "Find", "", "", "", {{"menubar.view", 1, 2}}}, [&] { toggle_view("find"); });
    actions.add({"example.details", "Details", "", "", "", {{"menubar.view", 2, 1}}},
        [&] { toggle_view("details"); }, [&] { return ActionStatus{true, true, views.visible("details")}; });
    actions.add({"example.inspector", "Inspector", "", "", "", {{"menubar.view", 2, 2}}},
        [&] { toggle_view("inspect"); }, [&] { return ActionStatus{true, true, views.visible("inspect")}; });
    actions.add({"example.appearance", "Switch Appearance", "", "", "", {{"menubar.view", 3, 1}}},
        [&] { light = !light; });
    actions.add({"example.reset", "Reset Layout", "", "", "", {{"menubar.view", 3, 2}}}, [&] { views.reset(); });
    MenuBarHost menu_bar{workbench, actions, {{"file", "File", "menubar.file"}, {"view", "View", "menubar.view"}}};
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    std::optional<Document> document;
    std::optional<UndoStack> undo;
    std::optional<OperatorRegistry> operators;
    std::optional<WebBridge> bridge;
    bool last_light = light;
    const auto builtin_theme = [&] {
        return &builtin_color_theme(light ? BuiltinTheme::Light2026 : BuiltinTheme::Dark2026);
    };
    if (web_config.port) {
        document.emplace();
        document->apply(Change().create("world", "scene")
            .create_child("world", "camera", "camera")
            .create_child("world", "mesh-0", "mesh"));
        undo.emplace(*document);
        operators.emplace(*document, *undo, actions);
        register_document_operators(*operators);

        WebBridgeOptions options;
        options.port = *web_config.port;
        options.static_dir = web_config.static_dir;
        WebBridgeHost host;
        host.document = &*document;
        host.undo = &*undo;
        host.operators = &*operators;
        host.actions = &actions;
        host.layout = &views;
        host.theme = custom_theme ? custom_theme.get() : builtin_theme();
        bridge.emplace(std::move(options), std::move(host));
        std::string error;
        if (!bridge->start(&error)) throw std::runtime_error(error);
        std::printf("WebBridge listening on http://127.0.0.1:%u\n", static_cast<unsigned>(bridge->port()));
        std::fflush(stdout);
    }
#endif
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        std::string last_layout;
        if (bridge) {
            bridge->poll();
            // Incoming layout changes already broadcast from poll().
            last_layout = views.serialize();
            if (!custom_theme && light != last_light) {
                bridge->publish_theme(builtin_theme());
                last_light = light;
            }
        }
#endif
        auto input = events.input;
        const auto keys = std::move(events.keys);
        const bool focus_menu_bar = std::exchange(events.menu_bar, false);
        events.input = {};
        events.keys.clear();
        Frame frame;
        int fb_width, fb_height;
        glfwGetWindowSize(window, &frame.width, &frame.height);
        glfwGetFramebufferSize(window, &fb_width, &fb_height);
        if (!fb_width || !fb_height || !frame.width || !frame.height) {
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
            if (bridge) {
                glfwWaitEventsTimeout(0.05);
                continue;
            }
#endif
            glfwWaitEvents();
            continue;
        }
        frame.framebuffer_scale = float(fb_width) / frame.width;
        frame.light = light;
        const auto view = views.selected(ViewArea::PrimarySideBar);
        states[0].selected = view == "explore";
        states[1].selected = view == "find";
        states[3].selected = views.visible("details");
        states[5].selected = views.visible("inspect");
        workbench.update(frame, states);
        workbench.take_accessibility_requests();
        TitleBarContent title;
        title.labels = {"Search files", "Search", "Show and Run Commands", "Commands"};
        title.quick_open_enabled = title.palette_enabled = false;
        title.menus = menu_bar.menus;
        const float bar = workbench.place_title_bar(title);
        workbench.place_rail(0, bar, frame.height - bar);
        const float rail = workbench.rail_width();
        const float side_width = view.empty() ? 0 : std::min(220.f, frame.width * .25f);
        const float right_width = views.visible("inspect") ? std::min(200.f, frame.width * .25f) : 0;
        const float editor_left = rail + side_width;
        const float editor_width = std::max(1.f, frame.width - editor_left - right_width);
        workbench.place_toolbar(editor_left, bar, editor_width);

        double x, y;
        glfwGetCursorPos(window, &x, &y);
        input.x = static_cast<float>(x);
        input.y = static_cast<float>(y);
        // An open menu owns the input.
        if (workbench.quick_pick_open()) {
            QuickPickInput picker;
            picker.pointer = input;
            picker.keys = keys;
            workbench.input_quick_pick(picker);
        } else if (focus_menu_bar) {
            // Alt again leaves the bar as Escape does, which restores the focus Alt found.
            if (!workbench.menu_bar_focused()) workbench.focus_menu_bar();
            else {
                input.escape = true;
                workbench.input(input);
            }
        } else {
            workbench.input(input);
        }
        menu_bar.present({0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)});
        for (const auto& id : workbench.take_commands()) {
            if (id == "theme") light = !light;
            else if (id == "toggle-details") toggle_view("details");
            else if (id == "reset") views.reset();
            else toggle_view(id);
        }
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        if (bridge && views.serialize() != last_layout) bridge->publish_layout();
#endif
        glfwSetWindowTitle(window, view == "find" ? "Workbench example / Find" : "Workbench example / Explorer");

        glViewport(0, 0, fb_width, fb_height);
        glClearColor(light ? .98f : .09f, light ? .98f : .11f, light ? .98f : .12f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(static_cast<int>(rail * frame.framebuffer_scale), 0,
            static_cast<int>(side_width * frame.framebuffer_scale), fb_height);
        glClearColor(light ? .91f : .15f, light ? .93f : .17f, light ? .93f : .18f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (right_width > 0) {
            const int width = static_cast<int>(right_width * frame.framebuffer_scale);
            glScissor(fb_width - width, 0, width, fb_height);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        if (views.visible("details")) {
            glScissor(static_cast<int>(editor_left * frame.framebuffer_scale), 0,
                static_cast<int>(editor_width * frame.framebuffer_scale), fb_height / 4);
            glClearColor(light ? .94f : .14f, light ? .95f : .16f, light ? .95f : .19f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glDisable(GL_SCISSOR_TEST);
        workbench.publish_accessibility();
        workbench.render(fb_width, fb_height);
        workbench.render_quick_pick(fb_width, fb_height);
        glfwSwapBuffers(window);
    }
    glfwSetWindowUserPointer(window, nullptr);
}

}

int main(int argc, char** argv) {
    bool verify = false, usage = argc < 2;
    std::filesystem::path theme_folder;
    std::string theme_id;
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
    WebBridgeConfig web_config;
#endif
    for (int i = 2; i < argc && !usage; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--check") verify = true;
        else if (argument == "--theme" && i + 1 < argc) theme_folder = std::filesystem::u8path(argv[++i]);
        else if (argument == "--theme-id" && i + 1 < argc) theme_id = argv[++i];
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        else if (argument == "--web-bridge" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            std::uint16_t port = 0;
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, port);
            if (parsed.ec != std::errc() || parsed.ptr != end) usage = true;
            else web_config.port = port;
        } else if (argument == "--web-static" && i + 1 < argc) {
            web_config.static_dir = std::filesystem::u8path(argv[++i]);
        }
#endif
        else usage = true;
    }
#ifdef RMLUI_VISUAL_THEME_FIXTURE
    // The check reads the test fixture extension unless --theme names another folder.
    if (verify && theme_folder.empty()) theme_folder = std::filesystem::u8path(RMLUI_VISUAL_THEME_FIXTURE);
#endif
    if (usage || (!theme_id.empty() && theme_folder.empty())) {
        std::fprintf(stderr, "Usage: rmlui_visual_example font-file [--check] [--theme folder [--theme-id id]]"
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
            " [--web-bridge port] [--web-static dir]"
#endif
            "\n");
        return 2;
    }
    try {
        std::shared_ptr<const ColorTheme> theme;
        if (!verify && !theme_folder.empty()) {
            auto loaded = load_theme_folder(theme_folder, theme_id);
            check(loaded.has_value(), "The --theme folder did not load a theme");
            theme = std::make_shared<const ColorTheme>(std::move(*loaded));
        }
        std::ifstream input(std::filesystem::u8path(argv[1]), std::ios::binary);
        const std::vector<unsigned char> font{std::istreambuf_iterator<char>(input), {}};
        check(!font.empty(), "Supply a readable TTF or OTF font file");
        check(glfwInit(), "Cannot initialize GLFW");
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
#ifdef __APPLE__
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#endif
        if (verify) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        const std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
            glfwCreateWindow(900, 600, "Workbench example", nullptr, nullptr), glfwDestroyWindow);
        check(bool(window), "Cannot create an OpenGL window");
        glfwMakeContextCurrent(window.get());
        glfwSwapInterval(1);
        run(window.get(), font, verify, std::move(theme)
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
            , web_config
#endif
        );
        if (verify) {
            verify_editor_context(window.get(), font);
            verify_editor_views(window.get(), font);
            verify_canvas(window.get(), font);
            verify_scrubber(window.get(), font);
            verify_property_fields(window.get(), font);
            verify_token_override(window.get(), font);
            verify_color_themes(window.get(), font);
            check(!theme_folder.empty(), "The check needs a theme extension folder: pass --theme");
            verify_theme_folder(window.get(), font, theme_folder, theme_id);
            verify_activity_badges(window.get(), font);
            verify_states(window.get(), font);
            verify_part_colors(window.get(), font);
            verify_title_rows(window.get(), font);
            verify_narrow_title_rows(window.get(), font);
            verify_contrast_outlines(window.get(), font);
            verify_custom_backend(window.get(), font);
            verify_sash_pointer(window.get(), font);
            verify_host_owned_tabs(window.get(), font);
            verify_header_membership(window.get(), font);
            verify_menu_identity(window.get(), font);
            verify_menu_collapse_focus(window.get(), font);
            verify_toolbar_roles(window.get(), font);
            verify_clipped_activity(window.get(), font);
            verify_empty_rail(window.get(), font);
            verify_popup_shadows(window.get(), font);
            verify_lists_and_breadcrumbs(window.get(), font);
            verify_icons(window.get(), font);
#ifdef _WIN32
            verify_custom_title_bar(window.get(), font);
            verify_menu_bar(window.get(), font);
#endif
            verify_default_log(window.get(), font);
        }
    } catch (const std::exception& e) {
        glfwTerminate();
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    glfwTerminate();
    return 0;
}
