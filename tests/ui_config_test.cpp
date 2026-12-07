#include <rmlui_visual/ui_config.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <filesystem>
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

}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    fixture = argv[1];
    return run_cases("ui_config_test", {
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
            scene.rows[1].progress = CollectionProgress{1, 2};
            original.theme.inline_colors["studio.tint"] = *parse_theme_color("#FEDC");
            original.theme.customizations["editor.background"] = std::nullopt;
            const auto json = serialize_ui_config_json(original);
            check(json.find("\"color\": \"#4fc1ff\"") != std::string::npos, "row color uses canonical CSS RGB");
            const auto parsed = load_ui_config_json(json);
            check(parsed.config.has_value(), parsed.error.c_str());
            const auto& config = *parsed.config;
            check(serialize_ui_config_json(config) == json, "serialization is stable after parsing");
            const auto& parsed_scene = *config.view_bindings.at("scene.tree").collection;
            check(parsed_scene.rows == scene.rows && parsed_scene.empty_action == scene.empty_action, "collection round trip");
            const auto& parsed_field = config.view_bindings.at("inspector.properties").fields.at(2);
            check(parsed_field.components.at(1).key == UiPropertyKeyState::Keyed && !parsed_field.enabled &&
                parsed_field.value_json == "null", "property state round trip");
            check(config.theme.inline_colors == original.theme.inline_colors &&
                config.theme.customizations == original.theme.customizations, "theme round trip");
        }},
        {"resolve_builtin_themes", [] {
            const BuiltinTheme themes[] = {BuiltinTheme::Dark2026, BuiltinTheme::Light2026,
                BuiltinTheme::HighContrastDark, BuiltinTheme::HighContrastLight};
            UiConfig config;
            for (const auto builtin : themes) {
                config.theme.builtin = builtin;
                const auto& base = builtin_color_theme(builtin);
                const auto resolved = resolve_ui_config_theme(config);
                check(resolved.label == base.label && resolved.type == base.type &&
                    resolved.colors == resolve_colors(vscode_color_registry(), base), "built-in resolves using its own type");
            }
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
        }},
    });
}
