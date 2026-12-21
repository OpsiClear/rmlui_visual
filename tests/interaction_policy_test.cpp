#include <rmlui_visual/workbench_layout.hpp>
#include <rmlui_visual/workbench_policy.hpp>
#include <nlohmann/json.hpp>

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <tuple>

namespace {
using namespace rmlui_visual;
using Json = nlohmann::json;

template<class Result, class... Args>
Json replay(const Json& cases, Result (*policy)(Args...)) {
    Json outputs = Json::array();
    for (const auto& item : cases) {
        const auto result = std::apply(policy, item.at("args").get<std::tuple<Args...>>());
        if (result != item.at("expected")) throw std::runtime_error("Policy mismatch: " + item.dump());
        outputs.push_back(result);
    }
    return outputs;
}

Json docks(const Json& cases) {
    Json outputs;
    for (const auto& item : cases) {
        const auto name = item.at("name").get<std::string>();
        const double width = item.at("viewport"), rail = item.at("rail"), scale = item.at("scale");
        const bool swapped = item.at("swapped");
        const bool primary = !item.at("primary").is_null(), secondary = !item.at("secondary").is_null();
        const auto p = primary ? item.at("primary").get<double>() : 0;
        const auto s = secondary ? item.at("secondary").get<double>() : 0;
        const double work = width - rail, fraction = item.value("panel", 0.0);
        const double panel = fraction ? design::side_panel_width(work, work * fraction, scale, false) : 0;
        const auto policy = design::dock_layout(width, work - panel, scale, 0, primary, secondary, p * work, s * work, swapped);

        ViewLayout views({{"primary", ViewArea::PrimarySideBar}, {"secondary", ViewArea::SecondarySideBar},
            {"logs", ViewArea::Panel}});
        views.set_panel_position(PanelPosition::Right);
        views.extent(ViewArea::Panel).fraction = static_cast<float>(fraction);
        views.set_sidebar_position(swapped ? SideBarPosition::Right : SideBarPosition::Left);
        views.extent(ViewArea::PrimarySideBar).fraction = static_cast<float>(p);
        views.extent(ViewArea::SecondarySideBar).fraction = static_cast<float>(s);
        const auto layout = WorkbenchLayout::compose({0, 0, static_cast<float>(width), 800},
            {0, static_cast<float>(rail), 0}, views, static_cast<float>(scale), primary, secondary, fraction > 0);
        const float primary_width = layout.primary_sidebar.width, secondary_width = layout.secondary_sidebar.width;
        const Json visible = {primary_width > 0, secondary_width > 0};
        if (visible != item.at("visible")) throw std::runtime_error(name + ": visible sidebars " + visible.dump());
        outputs[name] = {{"policy", {policy.mobile, policy.can_dock, policy.minimum_canvas, policy.budget,
                policy.primary_width, policy.secondary_width, panel}},
            {"visible", visible}, {"widths", {primary_width, secondary_width, layout.panel.width, layout.activity_bar.width}}};
    }
    return outputs;
}
} // namespace

int main() {
    try {
        std::ifstream input(RMLUI_VISUAL_INTERACTION_CASES);
        const auto cases = Json::parse(input);
        const Json result = {{"docks", docks(cases.at("docks"))},
            {"activate", replay(cases.at("activate"), design::activate_row)},
            {"route", replay(cases.at("route"), design::route_update)},
            {"retry", replay(cases.at("retry"), design::dialog_can_retry)},
            {"submit", replay(cases.at("submit"), design::dialog_can_submit)}};
        std::cout << result << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "interaction_policy_test: " << error.what() << '\n';
        return 1;
    }
}
