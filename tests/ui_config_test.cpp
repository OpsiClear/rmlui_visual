#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/view_header.hpp>
#include <rmlui_visual/workbench_layout.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"
#include "workbench_hosts.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <utility>

using namespace rmlui_visual;

namespace {

std::filesystem::path fixture;

UiConfig studio_config() {
    auto load = load_ui_config_file(fixture);
    check(load.config.has_value(), load.error.c_str());
    check(load.diagnostics.empty(), "studio fixture has no diagnostics");
    return std::move(*load.config);
}

void native_host_profiles_are_isolated() {
    using test_hosts::Profile;
    test_hosts::Host writer{Profile::Writer}, reader{Profile::Reader};
    const auto drafts = writer.actions.capture_actions(test_hosts::tools);
    const auto books = reader.actions.capture_actions(test_hosts::tools);
    const auto check_reader = [&] {
        const auto items = reader.actions.present(books);
        check(items.size() == 3 && items[0].definition.id == "copy" && items[0].group == 1 && !items[0].status.enabled &&
            items[1].definition.id == "open" && items[1].group == 1 && items[1].status.enabled &&
            items[2].definition.id == "share" && items[2].group == 2, "reader tool groups, order and availability");
        const auto palette = reader.actions.actions_at("palette");
        check(palette.size() == 1 && palette[0].definition.id == "save", "reader palette placement");
        const auto& bar = reader.config.workbench;
        check(!bar.menu_controls && bar.inset_sidebars && bar.quick_open_collection == "details" &&
            reader.config.view_bindings.at("page").toolbar_tools == std::vector<std::string>{"copy", "open"} &&
            reader.layout.sidebar_position() == SideBarPosition::Right &&
            reader.layout.selected(ViewArea::PrimarySideBar) == "library", "reader layout and view tools");
        check(resolve_ui_config_theme(reader.config).type == ColorThemeType::Light &&
            ui_text_scale(reader.settings) == 1.2f, "reader theme and type scale");
    };
    check_reader();
    const auto items = writer.actions.present(drafts);
    check(items.size() == 3 && items[0].definition.id == "save" && items[0].group == 1 &&
        items[1].definition.id == "open" && items[1].group == 2 &&
        items[2].definition.id == "copy" && items[2].group == 2 && items[2].status.enabled,
        "writer tool groups, order and availability");
    const auto palette = writer.actions.actions_at("palette");
    check(palette.size() == 1 && palette[0].definition.id == "share", "writer palette placement");
    check(writer.config.workbench.menu_controls && !writer.config.workbench.inset_sidebars &&
        writer.config.workbench.quick_open_collection == "library" &&
        writer.config.view_bindings.at("page").toolbar_tools == std::vector<std::string>{"open", "copy"},
        "writer layout and view tools");
    check(!reader.actions.invoke(drafts[1]) && !writer.actions.invoke(books[1]) &&
        reader.actions.present(drafts).empty(), "matching IDs do not authorize a foreign action target");

    writer.keys.set("canCopy", false);
    writer.keys.set("showExtra", false);
    const auto updated = writer.actions.present(drafts);
    check(updated.size() == 2 && updated[0].definition.id == "open" && updated[1].definition.id == "copy" &&
        !updated[1].status.enabled && !writer.actions.invoke(drafts[2]), "captured writer tools recheck availability");
    writer.layout.set_collapsed(ViewArea::PrimarySideBar, true);
    writer.config.workbench.layout_snapshot = writer.layout.serialize();
    writer.config.view_bindings.at("page").toolbar_tools->clear();
    writer.config.theme.builtin = BuiltinTheme::HighContrastDark;
    check(writer.settings.set(SettingScope::Workspace, text_size_setting, std::string("130%")), "writer text override");
    const auto saved = load_ui_config_json(serialize_ui_config_json(writer.config));
    check(saved.config && build_view_layout(*saved.config).collapsed(ViewArea::PrimarySideBar) &&
        saved.config->view_bindings.at("page").toolbar_tools == std::vector<std::string>{} &&
        resolve_ui_config_theme(*saved.config).type == ColorThemeType::HighContrastDark &&
        ui_text_scale(writer.settings) == 1.3f, "writer restores collapsed layout, overflow and appearance");
    check_reader();
    check(reader.actions.invoke(books[1]) && reader.invoked == std::vector<std::string>{"open"} &&
        writer.invoked.empty(), "reader target survives writer reconfiguration");
}

}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fixture = argv[1];
    return run_cases("ui_config_test", {
        {"native_host_profiles_are_isolated", native_host_profiles_are_isolated},
        {"property_image_roundtrip", [] {
            UiConfig config;
            auto& panel = config.view_bindings["sample"];
            panel.kind = UiViewKind::PropertyPanel;
            auto& field = panel.fields.emplace_back();
            field.id = "swatches";
            field.kind = UiPropertyKind::ImagePreview;
            field.enabled = false;
            field.image = UiPropertyImagePreview{1, 2, {255, 0, 0, 0, 0, 255}, "Red above blue"};
            const auto loaded = load_ui_config_json(serialize_ui_config_json(config));
            check(loaded.config.has_value(), loaded.error.c_str());
            const auto& copy = loaded.config->view_bindings.at("sample").fields.at(0);
            check(copy.kind == UiPropertyKind::ImagePreview && !copy.enabled && copy.image &&
                copy.image->width == 1 && copy.image->height == 2 && copy.image->rgb == field.image->rgb &&
                copy.image->alt == "Red above blue", "RGB scanlines and alternative text survive JSON");
        }},
        {"application_settings", [] {
            const auto loaded = load_ui_config_json(R"({"schemaVersion": 1, "title": "$(layers) Garden",
                "contributions": {"settings": [
                    {"id": "garden.grid", "title": "Map grid", "section": "Maps", "default": "dots",
                        "choices": [{"value": "dots", "label": "Dotted"}, {"value": "lines", "label": "Ruled"}]},
                    {"id": "garden.labels", "title": "Plant labels", "section": "Maps", "default": true},
                    {"id": "garden.depth", "title": "Bed depth", "section": "Beds", "default": 3, "minimum": 1, "step": 2,
                        "unit": "m"}]}})");
            check(loaded.config.has_value(), loaded.error.c_str());
            check(!loaded.config->workbench.settings, "an omitted list leaves the optional settings to the host");
            auto definitions = framework_settings();
            const auto& own = loaded.config->settings;
            definitions.insert(definitions.end(), own.begin(), own.end());
            Settings settings(std::move(definitions));
            check(own[0].owner == "Garden" && own[2].category == "Beds" &&
                own[0].choice_labels == std::vector<std::string>{"Dotted", "Ruled"}, "sections belong to the application");
            check(own[1].toggle && settings.value("garden.labels") == SettingValue{"on"} &&
                settings.set(SettingScope::User, "garden.labels", "off"), "a Boolean default is a checkbox");
            check(own[2].step == 2 && own[2].unit == "m" && settings.set(SettingScope::User, "garden.depth", 4.) &&
                settings.set(SettingScope::User, "garden.depth", 1e6) && !settings.set(SettingScope::User, "garden.depth", 0.5),
                "a number keeps its open range, and its step only suggests values");
        }},
        {"load_studio", [] {
            const auto config = studio_config();
            check(config.schema_version == 1 && config.mode == UiDeploymentMode::Hybrid, "version and mode");
            check(config.title == "Studio Workbench", "workspace title");
            check(config.theme.builtin == BuiltinTheme::Dark2026 && config.theme.customizations.empty(), "theme");
            const auto& workbench = config.workbench;
            const auto& title = workbench.title_bar;
            check(title.visible && title.command_center && title.layout_controls, "title bar controls");
            check(title.title == config.title && title.app_icon == "$(view_in_ar)", "title bar caption and icon");
            check(title.menus.size() == 2 && title.menus[0].surface == "menubar.file" &&
                title.menus[1].id == "view" && title.menus[1].title == "View", "menu bindings");
            check(workbench.activity_bar_position == ActivityBarPosition::Side &&
                workbench.side_bar_position == SideBarPosition::Left && workbench.panel_position == PanelPosition::Bottom &&
                workbench.panel_alignment == PanelAlignment::FullWidth, "workbench positions");
            check(config.containers.size() == 3 && config.containers[0].contribution.id == "explorer" &&
                config.containers[0].activity_icon == "folder" && config.containers[1].contribution.id == "inspector" &&
                config.containers[2].contribution.id == "output", "container contributions");
            check(config.views.size() == 4 && config.views[0].contribution.id == "scene.tree" &&
                config.views[0].container == "explorer" && config.views[1].contribution.id == "inspector.properties" &&
                config.views[2].contribution.id == "output.log" && config.views[3].contribution.id == "viewport.main" &&
                config.views[3].contribution.default_area == ViewArea::Editor, "view contributions");
            check(config.actions.size() == 3 && config.actions[0].id == "studio.newScene" &&
                config.actions[0].placements.size() == 2 && config.actions[0].placements[0].surface == "menubar.file" &&
                config.actions[0].placements[1].surface == "palette" && config.actions[1].id == "studio.resetCamera" &&
                config.actions[1].shortcut == "R" && config.actions[2].placements.at(0).surface == "menubar.view",
                "action contributions");
            check(config.status_bar.size() == 2 && config.status_bar[0].id == "studio.mode" &&
                config.status_bar[0].text == "$(layers) Studio" && !config.status_bar[0].right_aligned &&
                config.status_bar[1].id == "studio.selection" && config.status_bar[1].text == "$(check) Ready" &&
                config.status_bar[1].right_aligned, "status bar contributions");
            const auto& scene = config.view_bindings.at("scene.tree");
            check(scene.kind == UiViewKind::Collection && scene.collection.has_value(), "collection binding");
            const auto& tree = *scene.collection;
            check(tree.tree && tree.state == CollectionState::Ready && tree.rows.size() == 3, "ready tree");
            check(tree.rows[0].id == "world" && tree.rows[0].expanded == true && tree.rows[1].id == "camera",
                "tree root and camera");
            const auto& mesh = tree.rows[2];
            check(mesh.id == "mesh-0" && mesh.parent == "world" && mesh.depth == 1 &&
                mesh.color == 0x004fc1ffu && mesh.detail == "Mesh" && mesh.badge == "12 tris", "mesh row and packed RGB");
            const auto& inspector = config.view_bindings.at("inspector.properties");
            const auto& fields = inspector.fields;
            check(inspector.kind == UiViewKind::PropertyPanel && fields.size() == 6, "properties binding");
            check(fields[0].kind == UiPropertyKind::Text && fields[1].kind == UiPropertyKind::Boolean &&
                fields[2].kind == UiPropertyKind::Vector && fields[3].kind == UiPropertyKind::Color &&
                fields[4].kind == UiPropertyKind::Choice && fields[5].kind == UiPropertyKind::Real, "field kinds");
            check(fields[1].value_json == "true" && fields[2].value_json == "[0,0,0]" &&
                fields[2].components.size() == 3 && fields[2].components[0].suffix == "x" &&
                fields[2].components[1].suffix == "y" && fields[2].components[2].suffix == "z" &&
                fields[4].choices.at(1).value == "wireframe" && fields[5].min_value == 0 && fields[5].max_value == 1,
                "property values, components, choices and bounds");
            const auto& log = config.view_bindings.at("output.log");
            check(log.kind == UiViewKind::Log && log.lines.size() == 2, "log binding");
            check(config.view_bindings.at("viewport.main").kind == UiViewKind::Viewport3D, "viewport binding");
        }},
        {"build_and_restore_layout", [] {
            auto config = studio_config();
            auto layout = build_view_layout(config);
            check(layout.container_area("explorer") == ViewArea::PrimarySideBar &&
                layout.container_area("inspector") == ViewArea::SecondarySideBar &&
                layout.container_area("output") == ViewArea::Panel && layout.area("viewport.main") == ViewArea::Editor,
                "container areas");
            check(layout.stacked("explorer") && layout.stacked("inspector") && !layout.stacked("output"), "stack flags");
            check(layout.selected(ViewArea::PrimarySideBar) == "scene.tree" &&
                layout.selected(ViewArea::SecondarySideBar) == "inspector.properties" &&
                layout.selected(ViewArea::Panel) == "output.log" && layout.selected(ViewArea::Editor) == "viewport.main",
                "selected views");
            layout.set_activity_bar_position(ActivityBarPosition::Top);
            layout.set_sidebar_position(SideBarPosition::Right);
            layout.set_panel_position(PanelPosition::Right);
            layout.set_panel_alignment(PanelAlignment::EditorWidth);
            layout.set_stacked("output", true);
            layout.close("output.log");
            config.workbench.layout_snapshot = layout.serialize();
            check(config.workbench.layout_snapshot.find("rmlui-visual-layout/") == 0, "layout wire format");
            const auto restored = build_view_layout(config);
            check(restored.serialize() == config.workbench.layout_snapshot, "saved layout restored");

            config.workbench.layout_snapshot = "invalid";
            config.workbench.activity_bar_position = ActivityBarPosition::Hidden;
            config.workbench.side_bar_position = SideBarPosition::Right;
            config.workbench.panel_position = PanelPosition::Left;
            config.workbench.panel_alignment = PanelAlignment::Right;
            const auto loaded = load_ui_config_json(serialize_ui_config_json(config));
            check(loaded.config.has_value() && loaded.diagnostics.size() == 1 &&
                loaded.diagnostics[0].find("layoutSnapshot") != std::string::npos, "bad snapshot yields a diagnostic");
            const auto fallback = build_view_layout(*loaded.config);
            check(fallback.activity_bar_position() == ActivityBarPosition::Hidden &&
                fallback.sidebar_position() == SideBarPosition::Right && fallback.panel_position() == PanelPosition::Left &&
                fallback.panel_alignment() == PanelAlignment::Right && fallback.open("output.log"), "configured fallback");
        }},
        {"loose_sidebar_native_floating", [] {
            ViewLayout layout({{"tree", ViewArea::PrimarySideBar}, {"info", ViewArea::SecondarySideBar}});
            ContainerPolicy policy;
            policy.sidebars_only = true;
            policy.fixed_area = true;
            check(layout.set_container_policy("tree", policy, true), "bind native sidebar policy");
            policy.fixed_area = false;
            check(layout.set_container_policy("info", policy, true), "bind movable sidebar policy");
            const auto revision = layout.contribution_revision();
            ViewHeader header(layout, ViewArea::PrimarySideBar);
            const auto& title = header.present().front();
            check(title.is_title() && title.drag_container == "tree" && title.single_view() == "tree" && title.enabled,
                "primary title represents the group and its only visible member");
            check(!header.present({}, true).front().enabled, "blocked title cannot begin a drag");
            check(!layout.can_place_container({"tree", ViewArea::SecondarySideBar}) &&
                !layout.can_place_container({"info", ViewArea::Panel}) &&
                !layout.can_place_container({"info", ViewArea::Floating}), "only legal dock targets");
            check(layout.place_container({"info", ViewArea::PrimarySideBar, "tree", true}), "move between sidebars");
            layout.place("tree", ViewArea::Floating);
            const auto snapshot = layout.serialize();
            layout.reset();
            check(layout.restore(snapshot) && layout.area("tree") == ViewArea::Floating &&
                layout.area("info") == ViewArea::PrimarySideBar && !layout.move_container("tree", ViewArea::Editor),
                "explicit native floating survives restore without accepting editor placement");
            check(layout.contribution_revision() == revision, "placement is not a provider replacement");
            layout.remove_container("info");
            layout.add_container("info", ViewArea::SecondarySideBar);
            check(layout.contribution_revision() != revision, "reused IDs invalidate old drag sources");
        }},
        {"activity_follows_primary_placement", [] {
            auto layout = build_view_layout(studio_config());
            ActivityBar bar(layout, {{"explorer", "E"}, {"output", "O"}});
            const std::vector<ActivityDestination> contributed{{"inspector", "I", [] { return "4"; }}};
            const auto expect = [&](std::initializer_list<std::string_view> ids, std::string_view active) {
                const auto items = bar.present(contributed);
                check(items.size() == ids.size(), "activity bar included a missing or non-primary destination");
                std::size_t i = 0;
                for (const auto id : ids) {
                    const auto& item = items[i++];
                    check(item.id == id && item.selected == (id == active) && !item.expanded,
                        "activity order or selection diverged from the primary side bar");
                    check(!item.separator_before, "ungrouped activities acquired a divider");
                    if (id == "inspector")
                        check(item.glyph == "I" && item.badge == "4", "moved activity lost its contribution");
                }
            };
            expect({"explorer"}, "explorer");
            layout.close("inspector.properties");
            layout.set_collapsed(ViewArea::Panel, true);
            check(bar.activate("explorer").empty() && layout.collapsed(ViewArea::PrimarySideBar),
                "repeating a primary activity did not collapse the side bar");
            const auto collapsed = layout.serialize();
            expect({"explorer"}, {});
            check(bar.activate("output").empty() && bar.activate("inspector", contributed).empty() &&
                layout.serialize() == collapsed, "activity reopened a panel or secondary view");

            check(layout.place_container({"inspector", ViewArea::PrimarySideBar, "explorer", true}),
                "could not move the closed inspector to the primary side bar");
            expect({"explorer", "inspector"}, {});
            check(bar.activate("inspector", contributed) == "inspector.properties",
                "moved activity did not reopen its closed view");
            expect({"explorer", "inspector"}, "inspector");
            const auto moved = layout.serialize();
            check(layout.restore(collapsed) && bar.activate("inspector", contributed).empty() &&
                !layout.open("inspector.properties"), "a stale activity reopened the restored secondary inspector");
            expect({"explorer"}, {});
            check(bar.activate("explorer") == "scene.tree" && layout.reveal_container("output") == "output.log" &&
                layout.reveal_container("inspector") == "inspector.properties", "independent region reveals failed");
            expect({"explorer"}, "explorer");
            check(layout.restore(moved), "could not restore the moved inspector");
            expect({"explorer", "inspector"}, "inspector");
            check(bar.activate("inspector", contributed).empty() && layout.collapsed(ViewArea::PrimarySideBar),
                "a moved primary activity did not collapse the side bar");
            check(layout.move_container("output", ViewArea::PrimarySideBar, 0) && bar.activate("output") == "output.log",
                "a built-in destination did not follow its move to the primary side bar");
            expect({"output", "explorer", "inspector"}, "output");
            layout.set_container_available("output", false);
            expect({"explorer", "inspector"}, "explorer");
            check(bar.activate("output").empty(), "an unavailable activity was still actionable");
        }},
        {"activity_groups_follow_visible_neighbors", [] {
            constexpr auto primary = ViewArea::PrimarySideBar;
            ViewLayout layout({{"files", primary}, {"other", primary}, {"search", primary}, {"results", primary}});
            ActivityBar bar(layout, {{"results", "R", {}, "tools"}, {"files", "F", {}, "project"}});
            const std::vector<ActivityDestination> contributed{{"search", "S", {}, "tools"}};
            const auto expect = [&](std::initializer_list<std::string_view> ids, std::string_view separated = {}) {
                const auto items = bar.present(contributed);
                check(items.size() == ids.size(), "activity grouping changed the number of buttons");
                std::size_t i = 0;
                for (const auto id : ids) {
                    const auto& item = items[i++];
                    check(item.id == id && item.separator_before == (id == separated),
                        "divider did not follow adjacent visible activity groups");
                }
            };
            expect({"files", "search", "results"}, "search");
            bar.set_fallback_glyph("?");
            expect({"files", "other", "search", "results"});
            layout.set_container_available("other", false);
            layout.set_container_available("search", false);
            expect({"files", "results"}, "results");
            check(layout.move_container("results", ViewArea::SecondarySideBar), "move activity off the rail");
            expect({"files"});
            check(layout.move_container("results", primary, 0), "return activity at the top of the rail");
            expect({"results", "files"}, "files");
            for (const auto position : {ActivityBarPosition::Top, ActivityBarPosition::Bottom, ActivityBarPosition::Hidden}) {
                layout.set_activity_bar_position(position);
                expect({"results", "files"});
            }
        }},
        {"horizontal_activity_and_top_panel", [] {
            auto layout = build_view_layout(studio_config());
            layout.set_activity_bar_position(ActivityBarPosition::Bottom);
            layout.set_panel_position(PanelPosition::Top);
            layout.set_sidebar_position(SideBarPosition::Right);
            layout.set_panel_alignment(PanelAlignment::Left);
            const auto snapshot = layout.serialize();
            auto restored = build_view_layout(studio_config());
            check(restored.restore(snapshot) && restored.panel_position() == PanelPosition::Top &&
                restored.activity_bar_position() == ActivityBarPosition::Bottom, "top and bottom lost on restore");
            const auto compose = [&] {
                return WorkbenchLayout::compose({17, 31, 1400, 1000}, {40, 0, 30, 54}, restored, 1.5f);
            };
            const auto initial = compose();
            check(initial.activity_bar.y + initial.activity_bar.height == initial.status_bar.y &&
                initial.work_area.y + initial.work_area.height == initial.activity_bar.y &&
                initial.activity_bar.width == 1400 && initial.activity_bar.height == 54,
                "bottom activities overlap status or work area");
            check(initial.panel.y == initial.command_bar.y + initial.command_bar.height &&
                initial.panel.x == initial.work_area.x && initial.panel.x + initial.panel.width == initial.primary_sidebar.x &&
                initial.primary_sidebar.y == initial.panel.y && initial.secondary_sidebar.y == initial.editor.y &&
                initial.editor.y == initial.panel.y + initial.panel.height, "top-left alignment ignored swapped sidebars");
            const auto sashes = initial.sashes(restored, 1.5f);
            const auto sash = std::find_if(sashes.begin(), sashes.end(), [](const auto& s) { return s.id == "sash.panel"; });
            check(sash != sashes.end() && sash->orientation == Orientation::Horizontal &&
                std::abs(sash->hit_rect.y + sash->hit_rect.height / 2 - initial.editor.y) < 0.01f &&
                initial.apply_sash_delta(restored, "sash.panel", 40, 1.5f) &&
                std::abs(compose().panel.height - initial.panel.height - 40) < 0.01f,
                "top panel did not grow with a downward sash drag");
            restored.set_collapsed(ViewArea::Panel, true);
            const auto hidden = compose();
            const auto drop = hidden.view_drop_area(ViewArea::Panel, PanelAlignment::Left, 1.5f);
            const auto left = hidden.view_drop_area(ViewArea::SecondarySideBar, PanelAlignment::Left, 1.5f);
            check(drop.y == hidden.work_area.y && drop.height > 0 && left.y == drop.y + drop.height,
                "hidden top panel and sidebar drop zones overlap");
            restored.set_activity_bar_position(ActivityBarPosition::Top);
            const auto above = compose();
            check(above.activity_bar.y == above.command_bar.y + above.command_bar.height &&
                above.editor.y == above.activity_bar.y + above.activity_bar.height, "top activities overlap editor");
        }},
        {"responsive_panel_height", [] {
            auto layout = build_view_layout(studio_config());
            const auto place = [&](float height, float zoom) {
                return WorkbenchLayout::compose({0, 0, 900, height}, {28 * zoom, 48 * zoom, 28 * zoom, 36 * zoom},
                    layout, zoom);
            };
            const auto desktop = place(900, 1);
            check(desktop.panel.height > 0 && desktop.editor.y + desktop.editor.height == desktop.panel.y &&
                desktop.panel.y + desktop.panel.height == desktop.status_bar.y, "desktop dock has a fractional seam");
            const auto compact = place(480, 1.5f);
            check(compact.panel.height > 0 && compact.editor.height > compact.panel.height &&
                place(550, 1.5f).panel.height >= compact.panel.height, "zoomed panel crowds out the editor");
            const auto medium = place(900, 1.5f);
            check(std::abs(medium.panel.height - place(600, 1).panel.height * 1.5f) <= 2 &&
                medium.editor.height > medium.panel.height, "the same logical space should fit the same panel rows");
            const auto with_text = [&](bool dense, float text_size) {
                return WorkbenchLayout::compose({0, 0, 900, 650}, {}, layout, 1, true, true, true,
                    design::editor_minimum, dense, text_size);
            };
            const auto normal = with_text(false, 1);
            const auto large = with_text(false, 1.3f);
            check(with_text(true, 1).panel.height < normal.panel.height && large.panel.height > normal.panel.height,
                "panel content did not respond to density and text size");
            const auto prior = layout.serialize();
            check(large.apply_sash_delta(layout, "sash.panel", 10, 1) && layout.serialize() == prior,
                "sash lost the displayed panel's text reserve");
            const auto original = layout.serialize();
            const auto enlarged = place(1120, 2);
            check(place(1120, 1.75f).panel.height > 0 && enlarged.panel.height > 0 &&
                enlarged.editor.height > 0 && place(1080, 2).panel.height <= enlarged.panel.height &&
                place(720, 2).panel.height < enlarged.panel.height,
                "enlarged panel lost its rows or crowded a shorter workspace");
            check(enlarged.apply_sash_delta(layout, "sash.panel", 10, 2) && layout.serialize() == original &&
                place(1120, 1).panel.height > 0, "shrinking at the zoom limit overwrote the saved share");
            const auto before_grow = enlarged.panel.height;
            check(enlarged.apply_sash_delta(layout, "sash.panel", -10, 2) &&
                place(1120, 2).panel.height == before_grow + 10,
                "zoomed sash did not grow from the visible edge");
            layout.extent(ViewArea::Panel).resize(57, 100);
            const auto saved = layout.serialize();
            const auto reserved = WorkbenchLayout::compose({0, 0, 900, 1008}, {}, layout, 2, true, true, true, 300);
            check(reserved.editor.height == 600 && reserved.apply_sash_delta(layout, "sash.panel", -10, 2) &&
                layout.serialize() == saved, "a sash drag ignored the host's editor reserve");
            layout.extent(ViewArea::Panel).resize(1, 10);
            check(layout.restore(saved), "could not restore a resized panel");
            const auto limited = place(480, 1.5f);
            check(limited.panel.height == 132 && place(900, 1.5f).panel.height == 465 && layout.serialize() == saved,
                "a compact window discarded the restored panel size");
            layout.extent(ViewArea::Panel).maximized = true;
            check(place(480, 1.5f).editor.height == 78, "maximized panel lost the editor strip");
            layout.extent(ViewArea::Panel).maximized = false;
            const auto restored_height = limited.panel.height;
            check(layout.serialize() == saved && limited.apply_sash_delta(layout, "sash.panel", 8, 1.5f) &&
                place(480, 1.5f).panel.height <= restored_height, "sash did not start at the visible restored height");
            layout.set_panel_position(PanelPosition::Top);
            layout.set_activity_bar_position(ActivityBarPosition::Bottom);
            layout.extent(ViewArea::Panel).resize(3, 10);
            const auto top = place(550, 1.5f);
            check(top.panel.height > 0 && top.panel.y == top.command_bar.height &&
                top.editor.y + top.editor.height == top.activity_bar.y, "panel counted the activity strip twice");
        }},
        {"container_membership", [] {
            const auto loaded = load_ui_config_json(R"({
                "schemaVersion": 1,
                "contributions": {
                    "containers": [{"id": "tools", "defaultArea": "Panel", "views": ["b", "a"]}],
                    "views": [
                        {"id": "a", "defaultArea": "Editor"},
                        {"id": "b", "defaultArea": "Editor"},
                        {"id": "c", "defaultArea": "Editor", "container": "tools", "openByDefault": false}
                    ]
                }
            })");
            check(loaded.config.has_value(), loaded.error.c_str());
            const auto layout = build_view_layout(*loaded.config);
            check(layout.views("tools") == std::vector<std::string_view>{"b", "a", "c"} &&
                layout.area("a") == ViewArea::Panel && !layout.open("c"), "membership and configured order");

            auto conflicting = *loaded.config;
            conflicting.views[0].container = "elsewhere";
            const auto rejected = load_ui_config_json(serialize_ui_config_json(conflicting));
            check(!rejected && rejected.error.find("membership") != std::string::npos, "conflicting membership rejected");
        }},
        {"workbench_bar_heights", [] {
            auto loaded = load_ui_config_json(R"({"schemaVersion":1,
                "workbench":{"titleBarHeightDp":28.5,"statusBarHeightDp":26}})");
            check(loaded.config.has_value(), loaded.error.c_str());
            auto& config = *loaded.config;
            const auto written = nlohmann::json::parse(serialize_ui_config_json(config)).at("workbench");
            check(written.at("titleBarHeightDp") == 28.5 && written.at("statusBarHeightDp") == 26,
                "independent workbench bar heights round trip");
            config.workbench.status_bar_height_dp = 0;
            const auto standard = nlohmann::json::parse(serialize_ui_config_json(config)).at("workbench");
            check(standard.at("titleBarHeightDp") == 28.5 && !standard.contains("statusBarHeightDp"),
                "standard height omitted on the wire");
            check(!load_ui_config_json(R"({"schemaVersion":1,"workbench":{"titleBarHeightDp":1}})") &&
                !load_ui_config_json(R"({"schemaVersion":1,"workbench":{"statusBarHeightDp":10000}})"),
                "out-of-range bar heights rejected");
        }},
        {"workbench_controls", [] {
            auto loaded = load_ui_config_json(R"({"schemaVersion":1,
                "workbench":{"menuControls":true,"insetSidebars":false,"quickOpenCollection":"files"}})");
            check(loaded.config.has_value(), loaded.error.c_str());
            auto& workbench = loaded.config->workbench;
            check(workbench.menu_controls && !workbench.inset_sidebars && workbench.quick_open_collection == "files" &&
                !workbench.editor_toolbar, "workbench controls are independent");
            workbench.inset_sidebars = true;
            const auto restored = load_ui_config_json(serialize_ui_config_json(*loaded.config));
            check(restored.config.has_value(), restored.error.c_str());
            const auto& actual = restored.config->workbench;
            check(actual.menu_controls && actual.inset_sidebars && actual.quick_open_collection == "files",
                "workbench controls round trip");
            workbench = {};
            const auto defaults = nlohmann::json::parse(serialize_ui_config_json(*loaded.config)).at("workbench");
            check(!defaults.contains("menuControls") && !defaults.contains("insetSidebars") &&
                !defaults.contains("quickOpenCollection") && !defaults.contains("editorToolbar"),
                "default workbench controls omitted");
            check(!load_ui_config_json(R"({"schemaVersion":1,"workbench":{"menuControls":1}})") &&
                !load_ui_config_json(R"({"schemaVersion":1,"workbench":{"insetSidebars":"false"}})") &&
                !load_ui_config_json(R"({"schemaVersion":1,"workbench":{"quickOpenCollection":null}})"),
                "invalid workbench control types rejected");
        }},
        {"view_toolbar_tools", [] {
            const auto loaded = load_ui_config_json(R"({"schemaVersion":1,"views":{
                "a":{"kind":"viewport2d","toolbarTools":["zoom","pan"]},
                "b":{"kind":"viewport2d","toolbarTools":[]},
                "c":{"kind":"viewport2d"}
            }})");
            check(loaded.config.has_value(), loaded.error.c_str());
            const auto json = serialize_ui_config_json(*loaded.config);
            const auto views = nlohmann::json::parse(json).at("views");
            check(views.at("b").at("toolbarTools") == nlohmann::json::array() &&
                !views.at("c").contains("toolbarTools"), "explicit overflow differs from renderer defaults");
            const auto restored = load_ui_config_json(json);
            check(restored.config.has_value(), restored.error.c_str());
            const auto& bindings = restored.config->view_bindings;
            check(bindings.at("a").toolbar_tools == std::vector<std::string>{"zoom", "pan"} &&
                bindings.at("b").toolbar_tools && bindings.at("b").toolbar_tools->empty() &&
                !bindings.at("c").toolbar_tools, "ordered, empty and omitted toolbar tools round trip");
        }},
        {"invalid_toolbar_tools", [] {
            for (const auto* tools : {"null", R"("pan")", R"([1])", R"([""])", R"(["pan","zoom","pan"])"}) {
                const auto json = std::string(R"({"schemaVersion":1,"views":{"a":{"kind":"custom","toolbarTools":)") +
                    tools + "}}}";
                check(!load_ui_config_json(json), "invalid toolbar tools rejected");
            }
            UiConfig config;
            config.view_bindings["a"].toolbar_tools = std::vector<std::string>{"pan", "pan"};
            try {
                serialize_ui_config_json(config);
                check(false, "duplicate tool IDs serialized");
            } catch (const std::invalid_argument& error) {
                check(std::string_view(error.what()).find("toolbarTools") != std::string_view::npos,
                    "invalid toolbar identified on serialization");
            }
        }},
        {"serialize_status_bar", [] {
            using Json = nlohmann::json;
            const auto empty = Json::parse(serialize_ui_config_json(UiConfig{}));
            check(empty.at("contributions").at("statusBar") == Json::array(), "empty status bar array");

            UiConfig config;
            auto& item = config.status_bar.emplace_back();
            item.id = "studio.status";
            item.text = "$(warning) Busy";
            item.tooltip = "Studio status";
            item.command = "studio.showStatus";
            item.priority = -7;
            item.right_aligned = true;
            item.warning = true;

            const auto serialized = Json::parse(serialize_ui_config_json(config));
            const auto expected = Json::array({{
                {"id", "studio.status"}, {"text", "$(warning) Busy"}, {"tooltip", "Studio status"},
                {"command", "studio.showStatus"}, {"priority", -7}, {"alignment", "right"}, {"warning", true},
            }});
            check(serialized.at("contributions").at("statusBar") == expected, "serialized status bar fields");
        }},
        {"canonical_round_trip", [] {
            auto original = studio_config();
            auto& field = original.view_bindings.at("inspector.properties").fields.at(2);
            field.components.at(1).key = UiPropertyKeyState::Keyed;
            field.enabled = false;
            field.value_json = "null";
            auto& scene = *original.view_bindings.at("scene.tree").collection;
            scene.empty_action = CollectionEmptyAction{"reload", "Reload", false};
            scene.row_activation = true;
            scene.rows[1].progress = CollectionProgress{1, 2};
            scene.rows[1].layout = CollectionRowLayout::Wrapped;
            scene.rows[1].icon = "$(check_circle)";
            scene.rows[1].icon_label = "Done";
            scene.rows[1].separated = true;
            scene.gallery = CollectionGallery{"Assets", "Filter assets", "Images", "Information",
                {{"", "Camera"}, {"Type", "Lens"}}, {{"camera", 1, 1, {0, 127, 255, 64}}}, {{"camera", "lens zoom"}}};
            scene.activity_badge = "3";
            scene.activity_badge_alert = true;
            original.theme.inline_colors["studio.tint"] = *parse_theme_color("#FEDC");
            original.theme.customizations["editor.background"] = std::nullopt;
            const auto json = serialize_ui_config_json(original);
            check(json.find("\"color\": \"#4fc1ff\"") != std::string::npos, "row color uses canonical CSS RGB");
            const auto parsed = load_ui_config_json(json);
            check(parsed.config.has_value(), parsed.error.c_str());
            const auto& config = *parsed.config;
            check(serialize_ui_config_json(config) == json, "serialization is stable after parsing");
            const auto& parsed_scene = *config.view_bindings.at("scene.tree").collection;
            check(parsed_scene.rows == scene.rows && parsed_scene.empty_action == scene.empty_action &&
                parsed_scene.row_activation, "collection rows, actions and activation round trip");
            check(parsed_scene.gallery == scene.gallery && parsed_scene.activity_badge == "3" &&
                parsed_scene.activity_badge_alert, "collection gallery and activity round trip");
            const auto& parsed_field = config.view_bindings.at("inspector.properties").fields.at(2);
            check(parsed_field.components.at(1).key == UiPropertyKeyState::Keyed && !parsed_field.enabled &&
                parsed_field.value_json == "null", "property state round trip");
            check(config.theme.inline_colors == original.theme.inline_colors &&
                config.theme.customizations == original.theme.customizations, "theme round trip");
        }},
        {"resolve_builtin_themes", [] {
            UiConfig config;
            for (const auto& builtin : builtin_color_themes()) {
                config.theme.builtin = builtin.theme;
                const auto parsed = load_ui_config_json(serialize_ui_config_json(config));
                check(parsed.config && parsed.config->theme.builtin == builtin.theme, "built-in survives configuration round trip");
                const auto& base = builtin_color_theme(builtin.theme);
                const auto resolved = resolve_ui_config_theme(*parsed.config);
                check(resolved.label == base.label && resolved.type == base.type &&
                    resolved.colors == resolve_colors(vscode_color_registry(), base), "built-in resolves using its own type");
            }
            config.theme.builtin = BuiltinTheme::MonokaiDimmed;
            const auto inline_color = *parse_theme_color("#10203080");
            const auto customized = *parse_theme_color("#405060");
            config.theme.inline_colors["editor.background"] = inline_color;
            check(resolve_ui_config_theme(config).colors.at("editor.background") == inline_color, "inline override");
            config.theme.customizations["editor.background"] = customized;
            check(resolve_ui_config_theme(config).colors.at("editor.background") == customized, "customization wins");
            config.theme.customizations["editor.background"] = std::nullopt;
            ColorTheme defaults;
            defaults.type = builtin_color_theme(*config.theme.builtin).type;
            check(resolve_ui_config_theme(config).colors.at("editor.background") ==
                resolve_colors(vscode_color_registry(), defaults).at("editor.background"), "null uses registry default");
        }},
        {"relative_external_theme", [] {
            const auto base = fixture.parent_path() / "../../tests/theme_fixtures";
            const auto parsed = load_ui_config_json(R"({
                "schemaVersion": 1,
                "theme": {"path": "child.json", "type": "light", "themeJson": {"colors": {"studio.tint": "#123"}}}
            })", base);
            check(parsed.config.has_value(), parsed.error.c_str());
            auto config = *parsed.config;
            check(std::filesystem::u8path(config.theme.path) == std::filesystem::absolute(base / "child.json").lexically_normal(),
                "relative theme path resolves against the config base");
            std::vector<std::string> diagnostics;
            const auto theme = resolve_ui_config_theme(config, &diagnostics);
            check(theme.type == ColorThemeType::Light && theme.colors.at("editor.background") == *parse_theme_color("#112233") &&
                theme.colors.at("studio.tint") == *parse_theme_color("#123") && diagnostics.size() == 1, "external theme and inline colors");
            config.theme.path += ".missing";
            diagnostics.clear();
            check(resolve_ui_config_theme(config, &diagnostics).type == ColorThemeType::Light &&
                !diagnostics.empty(), "missing external theme falls back");
            const auto with_builtin = load_ui_config_json(R"({
                "schemaVersion": 1, "theme": {"builtin": "QuietLight", "path": "missing.json"}
            })", base);
            check(with_builtin.config && with_builtin.config->theme.builtin == BuiltinTheme::QuietLight,
                "configuration selects the named built-in");
            diagnostics.clear();
            const auto fallback = resolve_ui_config_theme(*with_builtin.config, &diagnostics);
            check(!diagnostics.empty() && fallback.type == ColorThemeType::Light &&
                fallback.label == builtin_color_theme(BuiltinTheme::QuietLight).label,
                "missing external theme falls back to the configured palette, not the default mode");
        }},
        {"defaults_and_errors", [] {
            const auto minimal = load_ui_config_json(R"({"schemaVersion":1})");
            check(minimal.config.has_value() && minimal.config->mode == UiDeploymentMode::Hybrid, "defaults");
            const auto missing = load_ui_config_file(fixture.parent_path() / "missing-ui-config.json");
            check(!missing && missing.error.find("missing-ui-config.json") != std::string::npos, "missing file");
            const auto broken = load_ui_config_json("{");
            check(!broken && broken.error.find("parse") != std::string::npos, "malformed JSON");
            const auto array = load_ui_config_json("[]");
            check(!array && array.error.find("object") != std::string::npos, "non-object root");
            for (const auto* json : {"{}", R"({"schemaVersion":2})", R"({"schemaVersion":1.0})",
                    R"({"schemaVersion":"1"})", R"({"schemaVersion":18446744073709551615})"}) {
                const auto version = load_ui_config_json(json);
                check(!version && version.error.find("schemaVersion") != std::string::npos, "unsupported version");
            }
            const auto extra = load_ui_config_json(R"({"schemaVersion":1,"unknownKey":true})");
            check(extra.config.has_value() && !extra.diagnostics.empty() &&
                extra.diagnostics[0].find("unknownKey") != std::string::npos,
                "unknown key emits diagnostic without breaking forward-compatible UiConfig load");
            const auto bad_icon = load_ui_config_json(R"json({
                "schemaVersion":1,
                "workbench":{"titleBar":{"appIcon":"$(not_a_real_icon)"}},
                "contributions":{
                    "containers":[{"id":"c","defaultArea":"PrimarySideBar","activityIcon":"$(folder)","views":["e"]}],
                    "views":[{"id":"e","defaultArea":"Editor","container":"c"}],
                    "statusBar":[{"id":"s","text":"$(missing_symbol)"}]
                }
            })json");
            check(bad_icon.config.has_value() && bad_icon.diagnostics.size() >= 4,
                "invalid icons and editor-in-container emit diagnostics");
        }},
    });
}
