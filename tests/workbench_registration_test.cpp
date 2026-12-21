#include <nlohmann/json.hpp>
#include <rmlui_visual/workbench_manifest.hpp>

#include "check.hpp"

#include <fstream>
#include <string>
#include <string_view>

using namespace rmlui_visual;
using Json = nlohmann::json;

namespace {

void expect(const Json &actual, const Json &expected, std::string_view step) {
  if (actual != expected) {
    throw std::runtime_error(std::string(step) + ": expected " +
                             expected.dump() + ", got " + actual.dump());
  }
}

void replay(const Json &fixture) {
  const auto loaded =
      load_workbench_manifest_json(fixture.at("manifest").dump());
  check(loaded.manifest.has_value(), loaded.error.c_str());
  const auto &host = fixture.at("host");
  const auto stack = host.at("stack").get<std::string>();
  const auto reveal = host.at("reveal").get<std::string>();
  int calls = 0;
  WorkbenchRegistration registration{*loaded.manifest};
  Options options;
  registration.configure(options);
  ViewLayout layout{{}};
  ContextKeyService context;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, context);
  registration.register_workbench(controller, actions);
  registration.register_views(controller);
  actions.add(loaded.manifest->action(host.at("action").get<std::string>()),
              [&] {
                ++calls;
                layout.reveal(reveal);
              });

  Json menu = Json::array(), weights = Json::array();
  for (const auto &item :
       actions.actions_at(registration.title_bar.menus.at(0).surface))
    menu.push_back(item.definition.id);
  for (const auto id : layout.views(stack))
    weights.push_back(layout.stack_weight(id));
  constexpr auto primary = ViewArea::PrimarySideBar;
  constexpr auto secondary = ViewArea::SecondarySideBar;
  constexpr auto panel = ViewArea::Panel;
  expect(
      {
          {"titleHeight", registration.title_bar.height_dp},
          {"menu", menu},
          {"editor", controller.editors().active()},
          {"extents",
           {layout.extent(primary).fraction, layout.extent(secondary).fraction,
            layout.extent(panel).fraction}},
          {"stacked", layout.stacked(stack)},
          {"weights", weights},
      },
      fixture.at("registration"), "registration");

  const auto observe = [&] {
    const auto plan = controller.tracker().compute_activity_bar_plan(
        layout, controller.activity_bar(), controller.layout_state(),
        controller.horizontal_activity_bar_mode(), true);
    Json buttons = Json::array();
    for (const auto &item : controller.activity_bar().present())
      buttons.push_back(item.id);
    const auto &control = registration.sync(controller, actions).at(0);
    return Json{
        {"primary", layout.selected_container(primary)},
        {"secondary", layout.selected_container(secondary)},
        {"panel", layout.selected_container(panel)},
        {"buttons", buttons},
        {"panelContainers", layout.containers(panel)},
        {"available", layout.container_available(stack)},
        {"members", layout.views(stack)},
        {"preferred", layout.preferred_view(stack)},
        {"position", activity_bar_position_name(plan.effective_position)},
        {"rail", plan.show_external_rail},
        {"inline", plan.show_inline_bar},
        {"strip", plan.show_horizontal_strip},
        {"panelCollapsed", layout.collapsed(panel)},
        {"panelVisible", controller.tracker().panel_actions_allowed(
                             layout, controller.chrome_suppressed())},
        {"panelEnabled", control.enabled},
        {"panelChecked", control.selected},
        {"zen", controller.zen_mode()},
        {"calls", calls},
    };
  };

  // Each step specifies a delta. Everything else must stay unchanged, including
  // after rejection.
  auto expected = fixture.at("initial");
  expect(observe(), expected, "initial");
  for (const auto &step : fixture.at("steps")) {
    const auto id = step.at("id").get<std::string>();
    expect(registration.dispatch(controller, actions, id),
           step.value("accepted", true), id);
    if (step.contains("changes"))
      expected.update(step.at("changes"));
    expect(observe(), expected, id);
  }
}

void grouped_destinations_keep_live_badges(const Json &fixture) {
  auto manifest = fixture.at("manifest");
  auto &containers = manifest.at("ui").at("contributions").at("containers");
  containers.at(0)["activityGroup"] = "project";
  containers.at(1)["activityGroup"] = "tools";
  containers.at(1)["activityIcon"] = "";
  const auto loaded = load_workbench_manifest_json(manifest.dump());
  check(loaded.manifest.has_value(), loaded.error.c_str());
  const auto saved = Json::parse(serialize_ui_config_json(loaded.manifest->ui));
  const auto &written = saved.at("contributions").at("containers");
  check(written.at(0).at("activityGroup") == "project" &&
            written.at(1).at("activityGroup") == "tools" &&
            !written.at(2).contains("activityGroup"),
        "UI config did not preserve optional activity groups");

  std::string badge = "3";
  WorkbenchRegistration registration{*loaded.manifest};
  ViewLayout layout{{}};
  ContextKeyService context;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, context);
  registration.register_workbench(controller, actions,
                                  [&](ContainerDescriptor &descriptor) {
                                    if (descriptor.id == "a.rack")
                                      descriptor.badge = [&] { return badge; };
                                    return true;
                                  });
  registration.register_views(controller);
  auto &bar = controller.activity_bar();
  bar.set_fallback_glyph("R");
  const auto check_rail = [&] {
    const auto items = bar.present();
    check(
        items.size() == 2 && items[0].id == "z.pins" &&
            !items[0].separator_before && items[1].id == "a.rack" &&
            items[1].selected && items[1].separator_before &&
            items[1].glyph == "R" && items[1].badge == badge,
        "a live badge or fallback icon displaced a registered group boundary");
  };
  check_rail();
  badge = "4";
  check_rail();
}

void theme_utility_follows_the_registered_action() {
  const auto loaded = load_workbench_manifest_json(R"json({
        "ui": {"schemaVersion":1, "contributions":{"actions":[
            {"id":"appearance","title":"$(palette) Change colors","category":"View","shortcut":"Ctrl+Alt+T"},
            {"id":"pick","title":"Color Theme...","category":"View"}
        ]}},
        "layout":{"layoutControls":[], "themeAction":"appearance", "colorThemeAction":"pick"}
    })json");
  check(loaded.manifest.has_value(), loaded.error.c_str());
  const auto &manifest = *loaded.manifest;
  WorkbenchRegistration registration{manifest};
  Options options;
  registration.configure(options);
  ViewLayout layout{{}};
  ContextKeyService context;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, context);
  ActionStatus status;
  actions.add(
      manifest.action("appearance"), [&] { status.checked = !status.checked; },
      [&] { return status; });
  bool picked = false;
  actions.add(manifest.action(manifest.layout.color_theme_action),
              [&] { picked = true; });
  check(
      registration.dispatch(controller, actions, "pick") && picked &&
          !status.checked,
      "the host's Color Theme command is distinct from the light/dark toggle");

  const auto &utility = options.controls.at(0);
  const auto &state = registration.sync(controller, actions).at(0);
  check(utility.section == Section::Utility &&
            utility.toolbar.role == ToolbarRole::Toggle &&
            utility.glyph == "$(palette)" && state.label == "Change colors" &&
            state.help == "Change colors (Ctrl+Alt+T)" && !state.selected,
        "the palette announces a named toggle and exposes its shortcut "
        "separately");
  check(
      registration.dispatch(controller, actions, utility.id) &&
          registration.sync(controller, actions).at(0).selected,
      "the rail invokes the manifest command and reflects the resulting theme");
  status.enabled = false;
  status.disabled_reason = "Theme locked";
  registration.sync(controller, actions);
  check(!state.enabled && state.selected && state.help == "Theme locked" &&
            !registration.dispatch(controller, actions, utility.id) &&
            status.checked,
        "a locked theme keeps its check and rejects activation");
  status.visible = false;
  check(!registration.sync(controller, actions).at(0).visible,
        "a hidden theme command leaves the utility slot");
}

void reject_invalid_activity_labels(const Json &fixture) {
  auto manifest = fixture.at("manifest");
  manifest.at("layout")["activityBarLabels"] = "false";
  check(!load_workbench_manifest_json(manifest.dump()),
        "A string cannot switch the rail presentation by truthiness");
}

void reject_invalid_tool_help(const Json &fixture) {
  auto manifest = fixture.at("manifest");
  manifest.at("layout")["toolHelp"] = {{"toggle-panel", 42}};
  check(!load_workbench_manifest_json(manifest.dump()),
        "Tool descriptions must be text");
}

void reject_unknown_target(const Json &fixture) {
  auto manifest = fixture.at("manifest");
  const auto &invalid = fixture.at("invalidTarget");
  const auto target = invalid.at("container").get<std::string>();
  for (auto &command : manifest.at("policy")) {
    if (command.at("id") == invalid.at("id"))
      command.at("container") = target;
  }
  const auto result = load_workbench_manifest_json(manifest.dump());
  check(!result.manifest && result.error.find(target) != std::string::npos,
        "Unknown command target must prevent registration and identify the "
        "missing container");
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  std::ifstream input(argv[1]);
  const auto fixture = Json::parse(input);
  return run_cases(
      "workbench_registration_test",
      {
          {"shared registration and command effects", [&] { replay(fixture); }},
          {"grouped activity badges",
           [&] { grouped_destinations_keep_live_badges(fixture); }},
          {"manifest theme utility",
           theme_utility_follows_the_registered_action},
          {"activity label option type",
           [&] { reject_invalid_activity_labels(fixture); }},
          {"invalid tool help", [&] { reject_invalid_tool_help(fixture); }},
          {"unknown command target", [&] { reject_unknown_target(fixture); }},
      });
}
