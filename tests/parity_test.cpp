#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/protocol_contract.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/table.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/viewport2d_model.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

using namespace rmlui_visual;
using Json = nlohmann::json;

namespace {

std::filesystem::path repo_root;

Json load_json(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(static_cast<bool>(file), ("Cannot open fixture: " + path.string()).c_str());
    std::ostringstream ss;
    ss << file.rdbuf();
    return Json::parse(ss.str());
}

ViewArea parse_area(std::string_view name) {
    if (name == "PrimarySideBar") return ViewArea::PrimarySideBar;
    if (name == "SecondarySideBar") return ViewArea::SecondarySideBar;
    if (name == "Panel") return ViewArea::Panel;
    if (name == "Editor") return ViewArea::Editor;
    if (name == "Floating") return ViewArea::Floating;
    throw std::runtime_error("Unknown ViewArea");
}

ActivityBarPosition parse_activity_pos(std::string_view name) {
    if (name == "Top") return ActivityBarPosition::Top;
    if (name == "Hidden") return ActivityBarPosition::Hidden;
    return ActivityBarPosition::Side;
}

SideBarPosition parse_sidebar_pos(std::string_view name) {
    return name == "Right" ? SideBarPosition::Right : SideBarPosition::Left;
}

PanelPosition parse_panel_pos(std::string_view name) {
    if (name == "Left") return PanelPosition::Left;
    if (name == "Right") return PanelPosition::Right;
    return PanelPosition::Bottom;
}

PanelAlignment parse_panel_align(std::string_view name) {
    if (name == "EditorWidth") return PanelAlignment::EditorWidth;
    if (name == "Left") return PanelAlignment::Left;
    if (name == "Right") return PanelAlignment::Right;
    return PanelAlignment::FullWidth;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    repo_root = argv[1];
    return run_cases("parity_test", {
        {"when_clause_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/when_clause_cases.json");
            const auto& cases = doc.at("cases");
            check(cases.size() >= 25, "expected at least 25 when_clause cases");
            for (const auto& entry : cases) {
                const auto name = entry.at("name").get<std::string>();
                const auto expr = entry.at("expression").get<std::string>();
                const bool valid = entry.at("valid").get<bool>();
                const auto parsed = WhenClause::parse(expr);
                check(parsed.has_value() == valid, ("Parse mismatch in " + name).c_str());
                if (!valid) continue;
                ContextKeyService ctx;
                for (const auto& [k, v] : entry.at("context").items()) {
                    if (v.is_boolean()) ctx.set(k, v.get<bool>());
                    else if (v.is_number()) ctx.set(k, v.get<double>());
                    else if (v.is_string()) ctx.set(k, v.get<std::string>());
                }
                const bool expected = entry.at("expected").get<bool>();
                check(parsed->evaluate(ctx) == expected, ("Eval mismatch in " + name).c_str());
            }
        }},
        {"view_layout_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/view_layout_cases.json");
            std::vector<ViewContribution> views;
            for (const auto& v : doc.at("views")) {
                views.push_back({v.at("id").get<std::string>(), parse_area(v.at("defaultArea").get<std::string>()),
                    v.value("openByDefault", true), "", {}, false});
            }
            std::vector<ContainerContribution> containers;
            for (const auto& c : doc.at("containers")) {
                containers.push_back({c.at("id").get<std::string>(), parse_area(c.at("defaultArea").get<std::string>()),
                    c.at("views").get<std::vector<std::string>>(), "", {}});
            }
            ViewLayout layout(views, containers);
            for (const auto& c : doc.at("containers")) {
                layout.set_stacked(c.at("id").get<std::string>(), c.value("stacked", false));
            }
            for (const auto& step : doc.at("operations")) {
                const auto op = step.at("op").get<std::string>();
                if (op == "setActivityBarPosition") layout.set_activity_bar_position(parse_activity_pos(step.at("value").get<std::string>()));
                else if (op == "setSideBarPosition") layout.set_sidebar_position(parse_sidebar_pos(step.at("value").get<std::string>()));
                else if (op == "setPanelPosition") layout.set_panel_position(parse_panel_pos(step.at("value").get<std::string>()));
                else if (op == "setPanelAlignment") layout.set_panel_alignment(parse_panel_align(step.at("value").get<std::string>()));
                else if (op == "resizePanel") layout.extent(ViewArea::Panel).resize(step.at("height").get<float>(), step.at("available").get<float>());
                else if (op == "setPanelMaximized") layout.extent(ViewArea::Panel).maximized = step.at("value").get<bool>();
                else if (op == "revealView") layout.reveal(step.at("id").get<std::string>());
                else if (op == "setViewCollapsed") layout.set_view_collapsed(step.at("id").get<std::string>(), step.at("value").get<bool>());
                else if (op == "setAreaCollapsed") layout.set_collapsed(parse_area(step.at("area").get<std::string>()), step.at("value").get<bool>());
            }
            const std::string serialized = layout.serialize();
            check(serialized.find("rmlui-visual-layout/4 ") == 0, "expected v4 prefix");
            check(serialized == doc.at("expectedSnapshot").get<std::string>(), "expectedSnapshot mismatch");
            ViewLayout restored(views, containers);
            check(restored.restore(serialized), "restore serialized snapshot");
            check(restored.serialize() == serialized, "restore serialize roundtrip");

            const auto& exp = doc.at("expectedChecks");
            check(restored.activity_bar_position() == parse_activity_pos(exp.at("activityBarPosition").get<std::string>()), "activityBar");
            check(restored.sidebar_position() == parse_sidebar_pos(exp.at("sideBarPosition").get<std::string>()), "sideBar");
            check(restored.panel_position() == parse_panel_pos(exp.at("panelPosition").get<std::string>()), "panelPos");
            check(restored.panel_alignment() == parse_panel_align(exp.at("panelAlignment").get<std::string>()), "panelAlign");
            check(restored.extent(ViewArea::Panel).maximized == exp.at("panelMaximized").get<bool>(), "panelMax");
            check(std::abs(restored.extent(ViewArea::Panel).fraction - exp.at("panelFractionApprox").get<float>()) < 1e-5f, "panelFrac");
            check(restored.collapsed(ViewArea::PrimarySideBar) == exp.at("primarySideBarCollapsed").get<bool>(), "primaryCollapsed");
            check(restored.preferred_view("output") == exp.at("preferredOutputView").get<std::string>(), "preferredOutput");
            check(restored.view_collapsed("console") == exp.at("consoleCollapsed").get<bool>(), "consoleCollapsed");
            check(restored.visible("inspector") == exp.at("inspectorVisible").get<bool>(), "inspectorVisible");

            for (const auto& bad : doc.at("invalidSnapshots")) {
                check(!restored.restore(bad.get<std::string>()), "invalid snapshot should be rejected");
                check(restored.serialize() == serialized, "rejected restore keeps state");
            }
        }},
        {"ui_config_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/ui_config_cases.json");
            for (const auto& entry : doc.at("valid")) {
                const auto res = load_ui_config_json(entry.at("input").dump());
                check(res.config.has_value(), ("Valid ui_config failed: " + entry.at("name").get<std::string>()).c_str());
                check(res.config->title == entry.at("expectTitle").get<std::string>(), "ui_config title mismatch");
                if (entry.contains("expectRowColor")) {
                    const auto& view = res.config->view_bindings.at("scene.tree");
                    check(view.collection.has_value() && !view.collection->rows.empty(), "expected row");
                    const auto rgb = *view.collection->rows[0].color;
                    const ThemeColor tc{double((rgb >> 16) & 255), double((rgb >> 8) & 255), double(rgb & 255), 1.0};
                    check(css_color(tc).substr(0, 7) == entry.at("expectRowColor").get<std::string>(), "row color mismatch");
                }
                if (entry.contains("expectViewKinds")) {
                    const auto written = Json::parse(serialize_ui_config_json(*res.config));
                    for (const auto& [id, kind] : entry.at("expectViewKinds").items()) {
                        const auto& actual = written.at("views").at(id);
                        check(actual.at("kind") == kind, "view kind round-trip");
                        const auto key = kind.get<std::string>() + "Binding";
                        check(actual.at(key) == entry.at("input").at("views").at(id).at(key), "binding round-trip");
                        check(static_cast<std::size_t>(res.config->view_bindings.at(id).kind) >= 5,
                            "original view kind indices preserved");
                    }
                }
            }
            for (const auto& entry : doc.at("diagnosticCases")) {
                const auto res = load_ui_config_json(entry.at("input").dump());
                check(res.config.has_value() && !res.diagnostics.empty(), "expected non-fatal diagnostic");
            }
            for (const auto& entry : doc.at("invalidCases")) {
                const auto res = load_ui_config_json(entry.at("input").dump());
                check(!res.config.has_value(), ("Expected invalid ui_config failure: " + entry.at("name").get<std::string>()).c_str());
            }
        }},
        {"table_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/table_cases.json");
            TableModel model("metrics");
            model.set_columns({{"score", "Score", true}});
            std::vector<TableRow> rows;
            for (const auto& row : doc.at("sourceRows")) {
                TableCell cell{row.at("text").get<std::string>(), std::nullopt};
                if (row.contains("score")) cell.numeric_value = row.at("score").get<double>();
                rows.push_back({row.at("id").get<std::string>(), {cell}});
            }
            model.set_rows(std::move(rows));
            for (const auto& step : doc.at("steps")) {
                const auto& expected = step.at("snapshot");
                const auto& query = expected.at("query");
                model.set_query({query.at("sortColumn").get<std::string>(), query.at("filterText").get<std::string>(),
                    query.at("ascending").get<bool>(), query.at("offset").get<std::size_t>(),
                    query.at("limit").get<std::size_t>()});
                model.select(step.at("select").get<std::string>(), false, step.value("shift", false));
                const auto current = model.snapshot();
                check(current.view_id == expected.at("viewId") && current.revision == expected.at("revision"),
                    "table snapshot identity");
                check(current.total_rows == expected.at("totalRows") && current.total_unfiltered == expected.at("totalUnfiltered"),
                    "table totals");
                check(current.primary_id == expected.at("primaryId") && current.anchor_id == expected.at("anchorId") &&
                    current.selected_ids == expected.at("selectedIds").get<std::vector<std::string>>(), "table selection");
                const auto& expected_rows = expected.at("rows");
                check(current.rows.size() == expected_rows.size(), "table page size");
                for (std::size_t i = 0; i < current.rows.size(); ++i) {
                    const auto& row = current.rows[i];
                    const auto& exp = expected_rows.at(i);
                    check(row.id == exp.at("id") && row.selected == exp.at("selected"), "row identity and selection");
                    const auto& cell = exp.at("cells").at(0);
                    check(row.cells.at(0).text == cell.at("text") &&
                        row.cells.at(0).numeric_value.has_value() == cell.contains("numericValue"), "cell values");
                    if (cell.contains("numericValue"))
                        check(*row.cells.at(0).numeric_value == cell.at("numericValue"), "number round-trip");
                }
            }
        }},
        {"viewport2d_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/viewport2d_cases.json");
            const auto& state = doc.at("state"), &camera = state.at("camera"), &layer_spec = state.at("layers").at(0);
            Viewport2DCamera cam{camera.at("centerX"), camera.at("centerY"), camera.at("zoom"),
                camera.at("rotationDeg"), camera.at("planeZ"), camera.at("planeT")};
            Viewport2DLayerSpec layer;
            layer.width = layer_spec.at("width");
            layer.height = layer_spec.at("height");
            layer.tile_size = layer_spec.at("tileSize");
            layer.pixel_size = layer_spec.at("pixelSize");
            layer.level_scales = layer_spec.at("levelScales").get<std::vector<double>>();
            const auto& dimensions = doc.at("viewDimensions");
            const auto planned = plan_pyramid_tiles(cam, layer, dimensions[0], dimensions[1]);
            auto actual = Json::array();
            for (const auto& tile : planned) actual.push_back({tile.level, tile.tx, tile.ty});
            check(actual == doc.at("expectedTiles"), "viewport plan and tile priority");
            const auto& geometry = state.at("vectors").at(0).at("geometry");
            const auto read_points = [](const Json& points) {
                std::vector<Point2D> ring;
                for (const auto& p : points) ring.push_back({p.at("x"), p.at("y")});
                return ring;
            };
            Polygon2D polygon;
            polygon.outer = read_points(geometry.at("points"));
            for (const auto& hole : geometry.at("holes")) polygon.holes.push_back(read_points(hole));
            double area = 0;
            for (const auto& triangle : triangulate_polygon2d(polygon))
                area += signed_area_2d({triangle[0], triangle[1], triangle[2]});
            check(std::abs(area - doc.at("geometryArea").get<double>()) < 1e-8, "geometry triangulation area");
        }},
        {"protocol_and_schema_parity", [] {
            const auto proto_cases = load_json(repo_root / "tests/parity/protocol_cases.json");
            std::set<std::string> inbound_seen;
            for (const auto& msg : proto_cases.at("inbound")) inbound_seen.insert(msg.at("type").get<std::string>());
            for (const auto expected : protocol::inbound_message_types) {
                check(inbound_seen.count(std::string(expected)) == 1,
                    ("Missing inbound fixture for " + std::string(expected)).c_str());
            }
            std::set<std::string> outbound_seen;
            for (const auto& msg : proto_cases.at("outbound")) outbound_seen.insert(msg.at("type").get<std::string>());
            for (const auto expected : protocol::outbound_message_types) {
                check(outbound_seen.count(std::string(expected)) == 1,
                    ("Missing outbound fixture for " + std::string(expected)).c_str());
            }

            const auto schema = load_json(repo_root / "tools/data_types/schema.json");
            const auto& cpp_schemas = canonical_scene_types();
            check(cpp_schemas.size() == schema.at("types").size(), "canonical schema count mismatch");
            check(cpp_schemas.size() == 42, "expected 42 schema types");
            const std::set<std::string> supported_native_non_gui = {
                "cube", "box", "icosphere", "cylinder", "mesh", "glb", "point_cloud", "gaussian_splats",
                "line_segments", "spline_catmull_rom", "spline_cubic_bezier", "group", "frame", "grid",
                "image", "label", "camera_frustum", "light_directional", "light_ambient", "light_hemisphere",
                "light_point", "light_spot", "scene_environment", "scene_fog", "viewport_post_fx", "scene_camera",
            };
            for (std::size_t i = 0; i < cpp_schemas.size(); ++i) {
                check(cpp_schemas[i].id == schema.at("types").at(i).at("id").get<std::string>(), "schema id mismatch");
                if (cpp_schemas[i].category == SceneTypeCategory::Gui) {
                    check(is_supported_gui_control_type(cpp_schemas[i].id),
                        ("Native GUI model missing type: " + cpp_schemas[i].id).c_str());
                } else {
                    check(supported_native_non_gui.count(cpp_schemas[i].id) == 1,
                        ("Unaccounted non-GUI schema type: " + cpp_schemas[i].id).c_str());
                }
            }

            const auto ui_spec = load_json(repo_root / "specs/ui_config.json");
            check(contract::ui_config_schema_version == ui_spec.at("schemaVersion").get<int>(), "schemaVersion");
            check(contract::context_keys.size() == ui_spec.at("contextKeys").size(), "contextKeys size");
            check(contract::builtin_workbench_actions.size() == ui_spec.at("builtinWorkbenchActions").size(), "actions size");
        }},
    });
}
