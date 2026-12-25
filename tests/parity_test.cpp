#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/interaction_timings.hpp>
#include <rmlui_visual/job_eta.hpp>
#include <rmlui_visual/protocol_contract.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/table.hpp>
#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/ui_config_contract.hpp>
#include <rmlui_visual/user_message.hpp>
#include <rmlui_visual/ux_contracts_generated.hpp>
#include <rmlui_visual/view_state.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/viewport2d_model.hpp>
#include <rmlui_visual/wait_tier.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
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
    if (name == "Bottom") return ActivityBarPosition::Bottom;
    if (name == "Hidden") return ActivityBarPosition::Hidden;
    return ActivityBarPosition::Side;
}

SideBarPosition parse_sidebar_pos(std::string_view name) {
    return name == "Right" ? SideBarPosition::Right : SideBarPosition::Left;
}

PanelPosition parse_panel_pos(std::string_view name) {
    if (name == "Top") return PanelPosition::Top;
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

WaitTier parse_wait_tier(std::string_view name) {
    if (name == "brief") return WaitTier::Brief;
    if (name == "short") return WaitTier::Short;
    if (name == "long") return WaitTier::Long;
    return WaitTier::Instant;
}

std::string_view wait_tier_name(WaitTier tier) {
    switch (tier) {
    case WaitTier::Instant: return "instant";
    case WaitTier::Brief: return "brief";
    case WaitTier::Short: return "short";
    case WaitTier::Long: return "long";
    }
    return "instant";
}

std::string replace_counts(std::string text, std::size_t shown, std::size_t total) {
    const auto replace = [&text](std::string_view key, std::size_t value) {
        const auto pos = text.find(key);
        if (pos != std::string::npos) text.replace(pos, key.size(), std::to_string(value));
    };
    replace("{shown}", shown);
    replace("{total}", total);
    return text;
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
        {"view_docking", [] {
            const auto fixture = load_json(repo_root / "tests/parity/view_layout_cases.json");
            const auto& doc = fixture.at("docking");
            const auto loaded = load_ui_config_json(doc.at("config").dump());
            check(loaded.config && loaded.diagnostics.empty(), "docking config and legacy snapshot");
            const auto written = Json::parse(serialize_ui_config_json(*loaded.config));
            const auto& groups = written.at("contributions").at("containers");
            check(groups.at(0).at("policy").at("sidebarsOnly") == true &&
                !groups.at(2).at("policy").contains("sidebarsOnly") && !groups.at(2).at("policy").contains("hostManaged") &&
                groups.at(3).at("policy").at("hostManaged") == true, "only opted-in hosts emit new policies");
            auto layout = build_view_layout(*loaded.config);
            check(layout.area("tree") == ViewArea::PrimarySideBar && layout.panel_position() == PanelPosition::Right,
                "legacy panel placement is ignored without losing valid geometry");
            check(layout.can_place_container({"explorer", ViewArea::PrimarySideBar}) &&
                !layout.can_drop_container({"explorer", ViewArea::PrimarySideBar}), "capability is not a drop");
            check(layout.containers(ViewArea::Panel) == std::vector<std::string_view>{"output"} &&
                layout.reveal_container("setup").empty(), "closed forms have no user activation surface");
            layout.reveal("account");
            layout.reveal("billing");
            check(layout.selected(ViewArea::Panel) == "billing" && layout.host_managed("account") &&
                !layout.can_place_view({"account", "setup", "billing", true}) &&
                !layout.can_place_view({"log", "setup"}) && !layout.can_place_container({"setup", ViewArea::Panel}),
                "provider pages can be selected but not rearranged");
            const auto live = layout.serialize();
            layout.reveal("account");
            check(layout.restore_user_layout(live) && layout.selected(ViewArea::Panel) == "billing",
                "user may select another open page");
            layout.close("account");
            layout.close("billing");
            check(layout.restore_user_layout(live) && !layout.open("billing"), "user restore cannot reopen forms");
            check(layout.restore(live) && layout.selected(ViewArea::Panel) == "billing", "live provider replay");
            layout.close("account");
            layout.close("billing");
            check(layout.containers(ViewArea::Panel) == std::vector<std::string_view>{"output"}, "closed forms disappear");
            check(layout.view_destinations("stats") == std::vector<std::string_view>{"tools"}, "eligible mounts");
            layout.close("notes");
            check(!layout.can_place_view({"layers", "tools"}) && !layout.can_place_view({"stats", "tools", "notes"}),
                "closed siblings are neither anchors nor a reason to reorder");
            layout.reveal("notes");
            layout.set_container_available("tools", false);
            check(layout.view_destinations("stats").empty() && !layout.can_place_view({"stats", "tools"}) &&
                !layout.can_place_container({"explorer", ViewArea::SecondarySideBar, "tools"}), "unavailable mount");
            layout.set_container_available("tools", true);
            layout.set_view_collapsed("notes", true);
            layout.set_view_collapsed("stats", true);
            for (const auto& drop : doc.at("drops")) {
                const auto before = layout.serialize();
                const auto target = drop.at("container").get<std::string>();
                const auto anchor = drop.value("anchor", std::string{});
                const auto after = drop.value("after", false), accept = drop.at("accept").get<bool>();
                const auto message = drop.dump();
                if (drop.contains("view")) {
                    const ViewPlacement placement{drop.at("view").get<std::string>(), target, anchor, after};
                    check(layout.can_place_view(placement) == accept && before == layout.serialize(), message.c_str());
                    check(layout.place_view(placement) == accept, message.c_str());
                } else {
                    const ContainerPlacement placement{target, parse_area(drop.at("area").get<std::string>()), anchor, after};
                    check(layout.can_drop_container(placement) == accept && before == layout.serialize(), message.c_str());
                    if (!anchor.empty()) check(layout.can_place_container(placement) == accept, message.c_str());
                    check(layout.place_container(placement) == accept, message.c_str());
                }
                if (!accept) check(before == layout.serialize(), message.c_str());
            }
            check(layout.home_in("stats", ViewArea::Panel) == "output" &&
                layout.view_destinations("stats") == std::vector<std::string_view>{"output"}, "implicit return mount");
            check(layout.resize_stack_pair("layers", "stats", .25f), "resize expanded pair");
            const auto snapshot = layout.serialize();
            check(snapshot == doc.at("expectedSnapshot"), "portable docking snapshot");
            check(layout.can_reset_view_location("stats"), "moved member can reset");
            layout.reset_view_location("stats");
            check(layout.views("output") == std::vector<std::string_view>{"log", "stats"} &&
                !layout.can_reset_view_location("stats"), "reset just one member");
            layout.reset();
            check(layout.area("tree") == ViewArea::PrimarySideBar && layout.stack_weight("stats") == 1.f,
                "reset container location and stack size");
            check(layout.restore(snapshot) && layout.serialize() == snapshot, "restore moved stack");
            check(Json(layout.containers(ViewArea::SecondarySideBar)) == doc.at("expectedSideBar") &&
                Json(layout.views("tools")) == doc.at("expectedStack") &&
                Json(layout.views("output")) == doc.at("expectedOutput"), "container and view order");
            check(layout.selected(ViewArea::SecondarySideBar) == "notes" && layout.view_collapsed("notes") &&
                !layout.view_collapsed("stats") && layout.stack_weight("stats") == 1.5f, "reorder versus reveal");
        }},
        {"stack fractions include hidden members", [] {
            constexpr auto area = ViewArea::PrimarySideBar;
            ViewLayout layout({{"tree", area}, {"notes", area, false}, {"outline", area}},
                {{"tools", area, {"tree", "notes", "outline"}}});
            layout.set_stacked("tools", true);
            layout.set_view_collapsed("outline", true);
            layout.set_collapsed(area, true);
            layout.set_stack_fractions({{"notes", .5}});
            check(layout.stack_weight("notes") == 1.5f && layout.stack_weight("tree") == .75f &&
                layout.stack_weight("outline") == .75f, "closed member gets its share and siblings split the rest");
            check(!layout.open("notes") && layout.view_collapsed("outline") && layout.collapsed(area),
                "initial sizing does not reveal hidden members");
            layout.set_stack_fractions({{"tree", 1}, {"notes", .75}, {"outline", .25}});
            check(layout.stack_weight("tree") == 1.5f && layout.stack_weight("notes") == 1.125f &&
                layout.stack_weight("outline") == .375f, "complete stack normalizes relative shares");
        }},
        {"invalid stack fractions leave all stacks unchanged", [] {
            constexpr auto area = ViewArea::Panel;
            ViewLayout layout({{"log", area}, {"tasks", area}, {"status", area}, {"errors", area}},
                {{"output", area, {"log", "tasks"}}, {"checks", area, {"status", "errors"}}});
            layout.set_stacked("output", true);
            layout.set_stacked("checks", true);
            const auto before = layout.serialize();
            for (const double value : {-1., 0., 1., 1.25, std::numeric_limits<double>::infinity(),
                    std::numeric_limits<double>::quiet_NaN()}) {
                try {
                    layout.set_stack_fractions({{"log", .25}, {"status", value}});
                    check(false, "reject invalid shares or no room for unspecified members");
                } catch (const std::invalid_argument&) {
                    check(layout.serialize() == before, "invalid second stack must not resize first stack");
                }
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
                if (entry.contains("expectSettings")) {
                    std::vector<std::string> ids;
                    for (const auto& setting : res.config->settings) ids.push_back(setting.id);
                    check(Json(ids) == entry.at("expectSettings"), "settings keep their order");
                    const auto written = Json::parse(serialize_ui_config_json(*res.config));
                    const auto rows = [](const Json& config) {
                        const auto contributions = config.value("contributions", Json::object());
                        return contributions.value("settings", Json::array());
                    };
                    check(rows(written) == rows(entry.at("input")), "settings round-trip");
                    check(written.at("workbench").at("settings") == entry.at("input").at("workbench").at("settings"),
                        "optional framework settings round-trip");
                }
                if (entry.contains("expectPolicy")) {
                    const auto& expected = entry.at("expectPolicy");
                    const auto written = Json::parse(serialize_ui_config_json(*res.config));
                    const auto& chrome = written.at("workbench");
                    check(chrome.value("menuControls", false) == expected.at("menuControls"), "menu controls round-trip");
                    check(chrome.at("insetSidebars") == expected.at("insetSidebars"), "inset sidebars round-trip");
                    check(chrome.at("editorToolbar") == expected.at("editorToolbar"), "editor toolbar round-trip");
                    const auto target = chrome.at("quickOpenCollection").get<std::string>();
                    const auto& views = written.at("views");
                    check(target == expected.at("quickOpenCollection") && views.at(target).at("collection").contains("gallery"),
                        "Quick Open gallery round-trip");
                    for (const auto& [id, tools] : expected.at("toolbarTools").items())
                        check(views.at(id).at("toolbarTools") == tools, "per-view toolbar order round-trip");
                    const auto& roles = expected.at("toolbar");
                    const auto& actions = written.at("contributions").at("actions");
                    check(actions.size() == roles.size(), "toolbar actions preserved");
                    for (const auto& action : actions) {
                        const auto& role = roles.at(action.at("id").get<std::string>());
                        check(role.is_null() ? !action.contains("toolbar") : action.at("toolbar") == role,
                            "toolbar role, group and unchecked icon round-trip");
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
                if (entry.contains("expectSetting"))
                    check(res.error.find("\"" + entry.at("expectSetting").get<std::string>() + "\"") != std::string::npos,
                        ("The error does not name the setting: " + res.error).c_str());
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
        {"response_tiers_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/response_tiers.json");
            const auto& thresholds = doc.at("thresholdsMs");
            check(wait_brief_ms == thresholds.at("brief").get<double>(), "wait_brief_ms");
            check(wait_short_ms == thresholds.at("short").get<double>(), "wait_short_ms");
            check(wait_long_ms == thresholds.at("long").get<double>(), "wait_long_ms");
            check(ux_contract::wait_brief_ms == wait_brief_ms, "ux_contract wait_brief_ms");
            check(ux_contract::wait_short_ms == wait_short_ms, "ux_contract wait_short_ms");
            check(ux_contract::wait_long_ms == wait_long_ms, "ux_contract wait_long_ms");

            const auto& indicator = doc.at("indicator");
            check(indicator_delay_ms == indicator.at("delayMs").get<double>(), "indicator_delay_ms");
            check(indicator_min_visible_ms == indicator.at("minVisibleMs").get<double>(), "indicator_min_visible_ms");
            check(ux_contract::indicator_delay_ms == indicator_delay_ms, "ux_contract indicator_delay_ms");
            check(ux_contract::indicator_min_visible_ms == indicator_min_visible_ms, "ux_contract indicator_min_visible_ms");

            check(command_budget_ms == doc.at("commandBudgetMs").get<double>(), "command_budget_ms");
            check(command_ack_timeout_ms == doc.at("commandAckTimeoutMs").get<double>(), "command_ack_timeout_ms");
            check(display_refresh_hz == doc.at("displayRefreshHz").get<double>(), "display_refresh_hz");
            check(ux_contract::command_budget_ms == command_budget_ms, "ux_contract command_budget_ms");
            check(ux_contract::command_ack_timeout_ms == command_ack_timeout_ms, "ux_contract command_ack_timeout_ms");
            check(ux_contract::display_refresh_hz == display_refresh_hz, "ux_contract display_refresh_hz");
            check(ux_contract::frame_budget_ms == frame_budget_ms, "ux_contract frame_budget_ms");
            check(ux_contract::interaction_timing_capacity == interaction_timing_capacity, "ux_contract timing capacity");
            check(ux_contract::eta_min_samples == eta_min_samples, "ux_contract eta_min_samples");
            check(ux_contract::eta_min_window_ms == eta_min_window_ms, "ux_contract eta_min_window_ms");
            check(ux_contract::eta_max_seconds == eta_max_seconds, "ux_contract eta_max_seconds");

            for (const auto& entry : doc.at("tierCases")) {
                const double elapsed = entry.at(0).get<double>();
                const auto expected = entry.at(1).get<std::string>();
                check(wait_tier_name(wait_tier(elapsed)) == expected, ("tierCase mismatch for " + expected).c_str());
            }

            for (const auto& entry : doc.at("indicatorCases")) {
                const auto name = entry.at("name").get<std::string>();
                const double since = entry.at("since").get<double>();
                const std::optional<double> settled = entry.at("settled").is_null()
                    ? std::nullopt : std::optional<double>(entry.at("settled").get<double>());
                const double now = entry.at("now").get<double>();
                const auto actual_tier = indicator_tier(since, settled, now);
                if (entry.at("tier").is_null()) {
                    check(!actual_tier.has_value(), ("Expected null tier: " + name).c_str());
                } else {
                    check(actual_tier.has_value() && wait_tier_name(*actual_tier) == entry.at("tier").get<std::string>(),
                        ("Tier mismatch: " + name).c_str());
                }
                const double actual_next = next_indicator_change_ms(since, settled, now);
                if (entry.at("nextMs").is_null()) {
                    check(std::isinf(actual_next) && actual_next > 0, ("Expected inf nextMs: " + name).c_str());
                } else {
                    check(std::abs(actual_next - entry.at("nextMs").get<double>()) < 1e-9,
                        ("nextMs mismatch: " + name).c_str());
                }
            }

            for (const auto& entry : doc.at("etaCases")) {
                const auto name = entry.at("name").get<std::string>();
                JobEtaEstimator estimator;
                for (const auto& pair : entry.at("samples")) {
                    estimator.observe(pair.at(1).get<double>(), pair.at(0).get<double>());
                }
                const auto actual = estimator.seconds_remaining(entry.at("now").get<double>());
                if (entry.at("seconds").is_null()) {
                    check(!actual.has_value(), ("Expected null ETA: " + name).c_str());
                } else {
                    check(actual.has_value() && std::abs(*actual - entry.at("seconds").get<double>()) < 1e-9,
                        ("ETA mismatch: " + name).c_str());
                }
            }

            for (const auto& entry : doc.at("etaLabels")) {
                const double seconds = entry.at(0).get<double>();
                const auto expected = entry.at(1).get<std::string>();
                check(eta_label(seconds) == expected, ("etaLabel mismatch: " + expected).c_str());
            }

            const auto& long_msg = doc.at("longMessage");
            check(long_wait_message(long_msg.at("noun").get<std::string>(), long_msg.at("remedy").get<std::string>())
                == long_msg.at("text").get<std::string>(), "longMessage mismatch");

            double clock_ms = 0.0;
            InteractionTimings timings([&clock_ms] { return clock_ms; }, 3);
            const auto token = timings.command_started();
            clock_ms = 30.0;
            timings.command_finished(token);
            auto events = timings.events();
            check(events.size() == 1 && events[0].ms == 30.0 && events[0].budget_ms == command_budget_ms,
                "InteractionTimings command recorded");
            clock_ms = 48.0;
            timings.frame_presented();
            check(timings.events()[0].ms == 48.0, "InteractionTimings frame rewrite");
            timings.sample(std::numeric_limits<double>::quiet_NaN(), 100.0);
            timings.sample(5.0, std::numeric_limits<double>::infinity());
            check(timings.events().size() == 1, "InteractionTimings drops non-finite samples");
            timings.sample(1.0, 100.0);
            timings.sample(2.0, 100.0);
            timings.sample(3.0, 100.0);
            check(timings.events().size() == 3 && timings.events()[0].ms == 1.0, "InteractionTimings bounded ring");
            check(timings.json() == "[{\"ms\":1,\"budget_ms\":100},{\"ms\":2,\"budget_ms\":100},{\"ms\":3,\"budget_ms\":100}]",
                "InteractionTimings json");
            timings.clear();
            check(timings.events().empty() && timings.json() == "[]", "InteractionTimings clear");
        }},
        {"view_states_cases", [] {
            const auto doc = load_json(repo_root / "tests/parity/view_states.json");
            const auto& defaults = doc.at("defaults");
            check(ux_contract::default_loading_text == defaults.at("loading").get<std::string>(), "default loading");
            check(ux_contract::default_empty_text == defaults.at("empty").get<std::string>(), "default empty");
            check(ux_contract::default_partial_text == defaults.at("partial").get<std::string>(), "default partial");
            check(ux_contract::default_stale_text == defaults.at("stale").get<std::string>(), "default stale");
            const auto& def_fail = defaults.at("failure");
            check(ux_contract::default_failure_row.what == def_fail.at("what").get<std::string>() &&
                ux_contract::default_failure_row.why == def_fail.at("why").get<std::string>() &&
                ux_contract::default_failure_row.next == def_fail.at("next").get<std::string>(), "default failure");

            check(describe_view_state("__unknown__", ViewLoading{}).text == defaults.at("loading").get<std::string>(),
                "fallback loading");
            check(describe_view_state("__unknown__", ViewEmpty{}).text == defaults.at("empty").get<std::string>(),
                "fallback empty");
            check(describe_view_state("__unknown__", ViewPartial{2, 5}).text
                == replace_counts(defaults.at("partial").get<std::string>(), 2, 5), "fallback partial");
            check(describe_view_state("__unknown__", ViewStale{}).text == defaults.at("stale").get<std::string>(),
                "fallback stale");
            const auto unknown_fail = view_failure("__unknown__", "diag");
            check(unknown_fail.what == def_fail.at("what").get<std::string>() &&
                unknown_fail.why == def_fail.at("why").get<std::string>() &&
                unknown_fail.next == def_fail.at("next").get<std::string>() &&
                unknown_fail.details == "diag", "fallback failure");

            for (const auto& entry : doc.at("messages")) {
                const auto& m = entry.at("message");
                UserMessage msg{m.at("what").get<std::string>(), m.at("why").get<std::string>(),
                    m.at("next").get<std::string>(), {}, m.at("details").get<std::string>()};
                check(format_user_message(msg, UserMessageDetails::Omit) == entry.at("text").get<std::string>(),
                    "message omit");
                check(format_user_message(msg, UserMessageDetails::Append) == entry.at("withDetails").get<std::string>(),
                    "message append");
            }

            const auto& states = doc.at("states");
            check(ux_contract::view_state_rows.size() == states.size(), "ux_contract state row count");
            for (std::size_t i = 0; i < states.size(); ++i) {
                const auto& row = states.at(i);
                const auto view = row.at("view").get<std::string>();
                const auto state = row.at("state").get<std::string>();
                const auto text = row.at("text").get<std::string>();
                check(ux_contract::view_state_rows[i].view == view &&
                    ux_contract::view_state_rows[i].state == state &&
                    ux_contract::view_state_rows[i].text == text, "ux_contract state row mismatch");
                check(view_state_text(view, state) == text, "view_state_text mismatch");
                ViewState vs;
                std::string expected_text = text;
                if (state == "loading") vs = ViewLoading{};
                else if (state == "empty") vs = ViewEmpty{};
                else if (state == "partial") { vs = ViewPartial{2, 5}; expected_text = replace_counts(text, 2, 5); }
                else vs = ViewStale{};
                const auto described = describe_view_state(view, vs);
                check(described.state == state && described.text == expected_text && !described.alert,
                    "describe_view_state mismatch");
                check(described.busy == (state == "loading"), "describe_view_state busy flag");
                if (row.contains("action")) {
                    const auto& act = row.at("action");
                    check(described.action.has_value() &&
                        described.action->id == act.at("id").get<std::string>() &&
                        described.action->label == act.at("label").get<std::string>(), "state action mismatch");
                }
            }

            const auto& failures = doc.at("failures");
            check(ux_contract::view_failure_rows.size() == failures.size(), "ux_contract failure row count");
            for (std::size_t i = 0; i < failures.size(); ++i) {
                const auto& row = failures.at(i);
                const auto view = row.at("view").get<std::string>();
                const auto msg = view_failure(view);
                check(msg.what == row.at("what").get<std::string>() &&
                    msg.why == row.at("why").get<std::string>() &&
                    msg.next == row.at("next").get<std::string>(), "view_failure mismatch");
                check(ux_contract::view_failure_rows[i].view == view &&
                    ux_contract::view_failure_rows[i].what == msg.what &&
                    ux_contract::view_failure_rows[i].why == msg.why &&
                    ux_contract::view_failure_rows[i].next == msg.next, "ux_contract failure row mismatch");
                const auto described = describe_view_state(view, ViewFailed{msg});
                check(described.state == "failed" && described.alert && !described.busy &&
                    described.text == format_user_message(msg), "describe failure mismatch");
                const auto act = view_state_action(view, "failed");
                if (row.contains("action")) {
                    const auto& exp_act = row.at("action");
                    check(act.has_value() && act->id == exp_act.at("id").get<std::string>() &&
                        act->label == exp_act.at("label").get<std::string>() && act->enabled,
                        "failure action mismatch");
                } else {
                    check(!act.has_value(), "unexpected failure action");
                }
            }

            check(view_state_keys().size() == states.size() + failures.size(), "view_state_keys size");

            for (const auto& entry : doc.at("waits")) {
                const auto view = entry.at("view").get<std::string>();
                const auto wait = parse_wait_tier(entry.at("wait").get<std::string>());
                const bool query = entry.value("query", false);
                const auto described = describe_view_state(view, ViewLoading{{}, wait, query});
                check(described.text == entry.at("text").get<std::string>(), "wait copy mismatch");
            }

            for (const auto& entry : doc.at("hostFailures")) {
                const auto view = entry.at("view").get<std::string>();
                const auto& m = entry.at("message");
                UserMessage msg{m.at("what").get<std::string>(), m.at("why").get<std::string>(),
                    m.at("next").get<std::string>(), {}, {}};
                const auto described = describe_view_state(view, ViewFailed{msg});
                check(described.text == entry.at("text").get<std::string>(), "hostFailure copy mismatch");
            }
        }},
    });
}
