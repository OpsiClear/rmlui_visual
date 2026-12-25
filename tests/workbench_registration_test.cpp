#include <nlohmann/json.hpp>
#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/settings_store.hpp>
#include <rmlui_visual/workbench_check.hpp>
#include <rmlui_visual/workbench_manifest.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "check.hpp"
#include "temp_dir.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

void reject_invalid_activity_actions(const Json &fixture) {
  const auto error = [&](const Json &mapping) {
    auto manifest = fixture.at("manifest");
    manifest.at("layout")["activityActions"] = mapping;
    return load_workbench_manifest_json(manifest.dump()).error;
  };
  const auto reports = [&](const Json &mapping, std::string_view text) {
    return error(mapping).find(text) != std::string::npos;
  };
  check(error({{"z.pins", "rack.inspect"}}).empty(),
        "A container can report a declared action");
  check(reports(Json::array(), "activityActions must be an object") &&
            reports({{"z.pins", 4}}, "Invalid activityActions entry: z.pins") &&
            reports({{"retired", "rack.inspect"}},
                    "Unknown activityActions container: retired") &&
            reports({{"z.pins", "retired"}},
                    "Unknown activityActions action: retired"),
        "Both sides of an activity mapping must exist");
}

void activity_clicks_report_their_action(const Json &fixture) {
  auto manifest = fixture.at("manifest");
  manifest.at("layout")["activityActions"] = {{"z.pins", "rack.inspect"}};
  const auto loaded = load_workbench_manifest_json(manifest.dump());
  check(loaded.manifest.has_value(), loaded.error.c_str());
  WorkbenchRegistration registration{*loaded.manifest};
  ViewLayout layout{{}};
  ContextKeyService context;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, context);
  registration.register_workbench(controller, actions);
  registration.register_views(controller);
  ActionRecorder recorder{{}, "desktop", context};
  actions.observe(&recorder);

  controller.activate_activity("a.rack");
  check(recorder.records().empty(), "An unmapped icon reports no action");
  controller.activate_activity("z.pins");
  check(recorder.records().size() == 1 &&
            recorder.records().back().action == "rack.inspect" &&
            recorder.records().back().trigger == ActionTrigger::Click,
        "A mapped icon reports its action as a click");
  check(layout.selected_container(ViewArea::PrimarySideBar) == "z.pins",
        "Reporting an action must not replace what the icon does");

  check(registration.dispatch(controller, actions, "paper.only", {},
                              ActionTrigger::Menu) &&
            recorder.records().back().trigger == ActionTrigger::Menu,
        "A host dispatch carries its trigger");
}

void layout_results_reach_context_keys(const Json &fixture) {
  const auto loaded =
      load_workbench_manifest_json(fixture.at("manifest").dump());
  check(loaded.manifest.has_value(), loaded.error.c_str());
  WorkbenchRegistration registration{*loaded.manifest};
  ViewLayout layout{{}};
  ContextKeyService context;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, context);
  registration.register_workbench(controller, actions);
  registration.register_views(controller);
  const auto holds = [&](std::string_view clause) {
    controller.sync_context_keys();
    return WhenClause::parse(clause)->evaluate(context);
  };
  check(holds("viewContainer.a.rack.location == 'PrimarySideBar' && "
              "viewContainer.m.meter.location == 'SecondarySideBar' && "
              "!inZenMode"),
        "Containers start in their declared areas");
  check(actions.invoke("rack.below") &&
            holds("viewContainer.a.rack.location == 'Panel'"),
        "Docking a container changes its location");
  check(actions.invoke("rack.withdraw") &&
            holds("viewContainer.a.rack.location == ''"),
        "A closed container has no location");
  check(actions.invoke("paper.only") && holds("inZenMode && !sideBarVisible") &&
            actions.invoke("paper.all") && holds("!inZenMode"),
        "Zen Mode is visible to stories");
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

Json settings_manifest() {
  return Json::parse(R"json({
    "ui": {
      "schemaVersion": 1, "title": "Garden",
      "workbench": {
        "titleBar": {"visible": false}, "statusBarHeightDp": 30,
        "settings": ["workbench.statusBarVisible"]
      },
      "contributions": {
        "actions": [
          {"id": "prefs", "title": "Settings"},
          {"id": "mode", "title": "Toggle Light / Dark Theme"},
          {"id": "colors", "title": "Color Theme"},
          {"id": "narrow", "title": "Toggle Compact Activity Bar"}
        ],
        "settings": [
          {"id": "garden.grid", "title": "Grid", "section": "Beds", "default": "dots",
           "choices": [{"value": "dots", "label": "Dots"}, {"value": "lines", "label": "Lines"}]}
        ]
      }
    },
    "layout": {
      "layoutControls": [], "settingsAction": "prefs", "themeAction": "mode",
      "colorThemeAction": "colors", "compactRailAction": "narrow"
    }
  })json");
}

WorkbenchManifest load(const Json &json) {
  auto loaded = load_workbench_manifest_json(json.dump());
  check(loaded.manifest.has_value(), loaded.error.c_str());
  return std::move(*loaded.manifest);
}

// A registration with a store, in memory unless there is a file, and what
// on_change reported.
struct SettingsFixture {
  const WorkbenchManifest manifest;
  SettingsStore store;
  std::vector<std::pair<std::string, SettingValue>> changes;
  WorkbenchRegistration registration{manifest};
  ViewLayout layout{{}};
  ContextKeyService keys;
  ActionRegistry actions;
  WorkbenchController controller{layout, actions, keys};

  explicit SettingsFixture(const Json &json = settings_manifest(),
                           std::filesystem::path file = {})
      : manifest(load(json)), store(std::move(file)) {
    registration.use_settings(
        store, [this](std::string_view id, const SettingValue &value) {
          changes.emplace_back(id, value);
        });
    registration.register_workbench(controller, actions);
    registration.register_views(controller);
  }
  ~SettingsFixture() { select_language("en"); }

  std::string value(std::string_view id) const {
    return std::get<std::string>(store.settings().value(id));
  }
  bool dispatch(std::string_view id) {
    return registration.dispatch(controller, actions, id);
  }
  // Whether this is the only change since the last call, besides settings that
  // no panel shows.
  bool reported(std::string_view id, const std::string &value) {
    auto seen = std::exchange(changes, {});
    seen.erase(std::remove_if(seen.begin(), seen.end(),
                              [this](const auto &change) {
                                return store.settings()
                                    .find(change.first)
                                    ->hidden;
                              }),
               seen.end());
    return seen.size() == 1 && seen[0].first == id &&
           seen[0].second == SettingValue{value};
  }
};

void settings_start_from_the_manifest() {
  SettingsFixture f;
  const auto &definitions = f.store.settings().definitions();
  check(f.changes.size() == definitions.size(),
        "on_change reports every setting once at the start");
  for (std::size_t i = 0; i < definitions.size(); ++i)
    check(f.changes[i].first == definitions[i].id &&
              f.changes[i].second == definitions[i].initial,
          "on_change starts with the defaults in the panel's order");
  check(definitions.front().id == language_setting &&
            definitions.back().id == "garden.grid" &&
            f.store.settings().find(status_bar_visible_setting) &&
            f.store.settings().find(compact_rail_setting) &&
            !f.store.settings().find(centered_layout_setting),
        "the store holds the core settings, the listed ones, the one behind "
        "compactRailAction and the application's own, in that order");
  check(f.keys.get("config.garden.grid") ==
                ContextValue{std::string("dots")} &&
            f.keys.get("config.workbench.compactRail") == ContextValue{false} &&
            f.keys.get(ctx_settings_open) == ContextValue{false},
        "the settings are context keys before the first frame");
  bool refused = false;
  try {
    f.registration.use_settings(f.store);
  } catch (const std::logic_error &) {
    refused = true;
  }
  check(refused, "a registration takes one store");
}

void the_rail_shows_one_utility() {
  SettingsFixture f;
  Options options;
  f.registration.configure(options);
  check(options.controls.size() == 1 && options.controls[0].id == "prefs" &&
            options.controls[0].section == Section::Utility &&
            options.controls[0].glyph == "$(settings)" &&
            options.controls[0].toolbar.role != ToolbarRole::Toggle,
        "with settingsAction the rail ends in the gear alone, which is no "
        "toggle");
  const auto &states = f.registration.sync(f.controller, f.actions);
  check(states.size() == 1 && states[0].visible && states[0].enabled &&
            !states[0].selected && states[0].label == "Settings" &&
            states[0].help == "Settings (Ctrl+,)",
        "the gear's state is in the order of the controls and names the "
        "default shortcut");
  check(options.tool_help.at("prefs").shortcut == "Ctrl+," &&
            f.actions.describe("prefs")->definition.shortcut == "Ctrl+,",
        "menus and help show the default shortcut");

  auto json = settings_manifest();
  json.at("layout").erase("settingsAction");
  SettingsFixture theme(json);
  Options plain;
  theme.registration.configure(plain);
  check(plain.controls.size() == 1 && plain.controls[0].id == "mode" &&
            plain.controls[0].glyph == "$(palette)" &&
            !theme.actions.describe("prefs") &&
            !theme.registration.dispatch_shortcut(
                theme.actions, GLFW_KEY_COMMA, GLFW_MOD_CONTROL),
        "without settingsAction the light/dark button and no shortcut remain");

  json = settings_manifest();
  auto &declared = json.at("ui").at("contributions").at("actions");
  declared.at(1)["shortcut"] = "Ctrl+,";
  SettingsFixture taken(json);
  check(taken.actions.describe("prefs")->definition.shortcut.empty() &&
            taken.registration.dispatch_shortcut(taken.actions, GLFW_KEY_COMMA,
                                                 GLFW_MOD_CONTROL) &&
            taken.value(theme_setting) == "light" &&
            !taken.keys.truthy(ctx_settings_open),
        "the default never takes a chord that the manifest uses");
}

void settings_commands_write_the_store() {
  SettingsFixture f;
  f.changes.clear();
  check(f.registration.dispatch_shortcut(f.actions, GLFW_KEY_COMMA,
                                         GLFW_MOD_CONTROL) &&
            f.keys.truthy(ctx_settings_open) && f.changes.empty(),
        "Ctrl+, opens Settings and changes none");

  check(!f.actions.status("mode").checked && f.dispatch("mode") &&
            f.actions.status("mode").checked &&
            f.reported(theme_setting, "light") &&
            f.keys.get("config.appearance.theme") ==
                ContextValue{std::string("paper")},
        "the light/dark command saves the theme and updates its context key");
  check(f.dispatch("mode") && !f.actions.status("mode").checked &&
            f.reported(theme_setting, "") &&
            !f.store.settings().modified(theme_setting),
        "going back to the manifest's own theme leaves it unmodified");
  f.store.set(theme_setting, std::string("quiet-light"));
  check(f.actions.status("mode").checked && f.dispatch("mode") &&
            f.value(theme_setting).empty(),
        "any light theme counts as light");
  f.store.set(theme_setting, std::string("dark"), SettingScope::Workspace);
  check(f.dispatch("mode") && f.value(theme_setting) == "light" &&
            !f.store.settings().override_value(SettingScope::User,
                                               theme_setting),
        "a command changes the workspace's value where one is in effect");

  f.changes.clear();
  f.layout.set_activity_bar_position(ActivityBarPosition::Top);
  check(!f.actions.status("narrow").checked && f.dispatch("narrow") &&
            f.layout.activity_bar_position() == ActivityBarPosition::Side &&
            f.actions.status("narrow").checked &&
            f.reported(compact_rail_setting, "on") &&
            f.keys.truthy("config.workbench.compactRail"),
        "a compact rail is at the side");
  check(f.dispatch("narrow") && f.reported(compact_rail_setting, "off") &&
            !f.actions.status("narrow").checked,
        "the command turns it off again");
  f.keys.set(ctx_modal_open, true);
  check(!f.dispatch("narrow") && !f.dispatch("prefs") &&
            f.actions.status("prefs").disabled_reason ==
                "Finish the current dialog first.",
        "a host's dialog blocks the panel and the layout");
}

// A folder, because the store keeps a lock file beside its settings.
struct TemporaryFolder {
  TempDir temp{"rmlui_visual_settings_"};
  const std::filesystem::path& path = temp.path();
};

void the_toggle_returns_to_the_chosen_theme() {
  const TemporaryFolder folder;
  const auto file = folder.path / "settings.json";
  {
    SettingsFixture f{settings_manifest(), file};
    f.store.set(theme_setting, std::string("abyss"));
    const auto before = f.store.revision();
    check(f.dispatch("mode") && f.value(theme_setting) == "light" &&
              f.store.revision() == before + 1,
          "without a light theme to return to, the toggle takes the default, "
          "as one change");
  }
  SettingsFixture f{settings_manifest(), file};
  check(f.value(theme_setting) == "light" && f.dispatch("mode") &&
            f.value(theme_setting) == "abyss",
        "after a restart it returns to the chosen dark theme");
  f.store.set(theme_setting, std::string("quiet-light"));
  check(f.dispatch("mode") && f.value(theme_setting).empty() &&
            f.dispatch("mode") && f.value(theme_setting) == "quiet-light",
        "the theme before a choice in the same mode is no place to return to");
  f.store.set(previous_theme_setting, std::string("nord"));
  check(f.dispatch("mode") && f.value(theme_setting).empty(),
        "nor is a dark theme that only the browser has");
  f.store.set(theme_setting, std::string("monokai"), SettingScope::Workspace);
  check(f.dispatch("mode") && f.dispatch("mode") &&
            f.value(theme_setting) == "monokai" &&
            !f.store.settings().override_value(SettingScope::User,
                                               theme_setting),
        "a workspace remembers its own");
}

void a_host_without_a_store_keeps_its_commands() {
  const auto manifest = load(settings_manifest());
  WorkbenchRegistration registration{manifest};
  ViewLayout layout{{}};
  ContextKeyService keys;
  ActionRegistry actions;
  WorkbenchController controller(layout, actions, keys);
  registration.register_workbench(controller, actions);
  registration.register_views(controller);
  int calls = 0;
  for (const auto *id : {"prefs", "mode", "colors", "narrow"})
    actions.add(manifest.action(id), [&] { ++calls; });
  for (const auto *id : {"prefs", "mode", "colors", "narrow"})
    check(registration.dispatch(controller, actions, id),
          "the host's own handler runs");
  check(calls == 4 && !keys.get(ctx_settings_open) &&
            !keys.get("config.appearance.theme") && !registration.input({}) &&
            !registration.picking_color_theme(),
        "without a store the registration binds and publishes no settings");
}

// The fixture in a hidden window, drawn as a host draws it.
struct SettingsWindow : SettingsFixture {
  static constexpr int width = 900, height = 700;
  std::vector<unsigned char> font;
  std::shared_ptr<GLFWwindow> window;
  std::optional<Workbench> workbench;
  Frame frame;
  WorkbenchInsets insets;

  explicit SettingsWindow(const Json &json = settings_manifest())
      : SettingsFixture(json) {
    std::ifstream input(RMLUI_VISUAL_TEST_FONT, std::ios::binary);
    font.assign(std::istreambuf_iterator<char>(input), {});
    check(!font.empty(), "the test font did not load");
    check(glfwInit() == GLFW_TRUE, "GLFW did not start");
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    window = {glfwCreateWindow(width, height, "Settings", nullptr, nullptr),
              [](GLFWwindow *handle) {
                if (handle)
                  glfwDestroyWindow(handle);
                glfwTerminate();
              }};
    check(window != nullptr, "the hidden window did not open");
    glfwMakeContextCurrent(window.get());
    Options options;
    registration.configure(options);
    options.title_bar = TitleBar::Native;
    options.activity_tooltip_delay_ms = options.tooltip_delay_ms = 400;
    options.fonts = {{font.data(), font.size(), "Settings Test Sans"}};
    workbench.emplace(window.get(), std::move(options));
    store.set(language_setting, std::string("en"));
    draw();
  }

  void draw() {
    // Each frame starts from the window's own scale.
    frame = {};
    frame.width = width;
    frame.height = height;
    registration.apply_settings(*workbench, frame, controller);
    registration.update(*workbench, frame, controller, actions);
    insets = registration.insets(*workbench, frame);
    controller.present(*workbench, frame, insets);
    registration.present_popups(*workbench, actions, frame,
                                insets.command_height);
    workbench->render(width, height);
  }
  void type(std::u32string_view text) {
    QuickPickInput event;
    event.pointer = {-1, -1};
    event.text = text;
    check(registration.input(event), "the open panel takes the text");
    draw();
  }
  void press(QuickPickKey key) {
    QuickPickInput event;
    event.pointer = {-1, -1};
    event.keys = {key};
    check(registration.input(event), "the open panel takes the key");
    draw();
  }
  // Clicks the panel's first control of the role whose name holds the text.
  void click(AccessibleRole role, std::string_view name) {
    AccessibilityFrame tree;
    workbench->describe_accessibility(tree);
    for (const auto &control : tree.controls) {
      if (control.role != role || control.name.find(name) == std::string::npos)
        continue;
      QuickPickInput event;
      event.pointer = {control.bounds.x + control.bounds.width / 2,
                       control.bounds.y + control.bounds.height / 2, 0, true};
      registration.input(event);
      event.pointer.down = false;
      event.pointer.up = true;
      registration.input(event);
      draw();
      return;
    }
    throw std::runtime_error("the panel has no control named " +
                             std::string(name));
  }
};

void settings_take_effect_in_the_window() {
  SettingsWindow w;
  check(w.workbench->theme_type() == ColorThemeType::Dark &&
            w.insets.status_height == 30 && w.frame.scale == 1,
        "the manifest's defaults are in effect");
  w.store.set(scale_setting, std::string("150%"));
  w.draw();
  w.draw();
  check(w.frame.scale == 1.5f, "the interface scale does not compound");
  w.store.set(scale_setting, std::string("100%"));
  w.store.set(status_bar_visible_setting, std::string("off"));
  w.dispatch("mode");
  w.draw();
  check(w.insets.status_height == 0 &&
            w.workbench->theme_type() == ColorThemeType::Light,
        "a hidden Status Bar takes no room, and the theme is live");

  ActionStoryCatalog catalog;
  catalog.interactions = {{"theme.choose", "Choose a color theme", {}}};
  ActionRecorder recorder{std::move(catalog), "desktop", w.keys};
  w.actions.observe(&recorder);
  const auto choices = [&] {
    const auto &records = recorder.records();
    return std::count_if(
        records.begin(), records.end(),
        [](const auto &record) {
          return record.action == "theme.choose" &&
                 record.trigger == ActionTrigger::Palette;
        });
  };
  check(w.dispatch("colors") && w.registration.picking_color_theme(),
        "the color theme command opens its picker");
  w.draw();
  QuickPickInput event;
  event.pointer = {-1, -1};
  event.text = U"Abyss";
  w.workbench->input_quick_pick(event);
  w.draw();
  event.text = {};
  event.keys = {QuickPickKey::Accept};
  w.workbench->input_quick_pick(event);
  w.draw();
  check(!w.registration.picking_color_theme() &&
            !w.workbench->quick_pick_open() &&
            w.value(theme_setting) == "abyss" && choices() == 1,
        "the picked theme is saved and reported to a story that declares it");
  w.dispatch("colors");
  w.draw();
  event.keys = {QuickPickKey::Dismiss};
  w.workbench->input_quick_pick(event);
  w.draw();
  check(!w.registration.picking_color_theme() &&
            w.value(theme_setting) == "abyss" && choices() == 1,
        "leaving the picker changes and reports nothing");
  w.actions.observe(nullptr);
}

void the_gear_forgets_a_closed_panel() {
  // The rail shows only with a container to choose.
  auto json = settings_manifest();
  auto &contributions = json.at("ui").at("contributions");
  contributions["containers"] = Json::parse(R"([{
      "id": "beds", "title": "Beds", "activityIcon": "folder",
      "defaultArea": "PrimarySideBar", "views": ["plan"]}])");
  contributions["views"] = Json::parse(R"([{
      "id": "plan", "title": "Plan", "container": "beds",
      "defaultArea": "PrimarySideBar"}])");
  SettingsWindow w{json};
  const auto tooltip = [&] {
    AccessibilityFrame tree;
    w.workbench->describe_accessibility(tree);
    for (const auto &control : tree.controls)
      if (control.id == "tooltip")
        return control.name;
    return std::string();
  };
  check(w.workbench->focus_control("prefs"), "the gear takes the focus");
  w.draw();
  check(tooltip() == "Settings (Ctrl+,)", "the focus shows its tooltip");
  check(w.dispatch("prefs"), "the gear opens Settings");
  w.draw();
  w.press(QuickPickKey::Dismiss);
  // An idle host draws no second frame.
  check(!w.workbench->modal_open() &&
            w.workbench->focused_control() == "prefs" &&
            tooltip() == "Settings (Ctrl+,)",
        "the frame that closes Settings no longer calls the gear unavailable");
}

constexpr auto palette_command = "workbench.action.showCommands";

Json help_manifest(bool declares_palette = false) {
  auto json = settings_manifest();
  auto &ui = json.at("ui");
  ui.at("workbench")["titleBar"] = Json::parse(
      R"({"menus": [{"id": "help", "title": "Help", "surface": "menubar.help"}]})");
  auto &actions = ui.at("contributions").at("actions");
  actions.push_back(Json::parse(R"({"id": "guide", "title": "Getting Started",
      "placements": [{"surface": "menubar.help", "group": 3}]})"));
  if (declares_palette)
    actions.push_back({{"id", palette_command}, {"title", "Find a Command"}});
  return json;
}

void the_help_menu_ends_with_the_palette() {
  SettingsWindow w{help_manifest()};
  w.actions.add(w.manifest.action("guide"), [] {});
  std::vector<std::string> items;
  for (const auto &item : w.actions.actions_at("menubar.help"))
    items.push_back(item.definition.id);
  check(items == std::vector<std::string>{"guide", palette_command} &&
            w.actions.describe(palette_command)->definition.shortcut ==
                "Ctrl+Shift+P",
        "the palette and its shortcut follow the application's Help items");

  const auto command = w.actions.actions_at("palette").front().definition.id;
  const auto listed = [&] {
    return w.workbench->quick_pick_open() &&
           w.workbench->quick_pick_bounds(command).height > 0;
  };
  check(w.workbench->focus_menu_bar(), "the menu bar takes focus");
  Input enter{-1, -1};
  enter.enter = true;
  w.workbench->input(enter);
  w.registration.dispatch_title(*w.workbench, w.actions);
  w.draw();
  check(w.workbench->quick_pick_bounds(palette_command).height > 0 && !listed(),
        "the Help menu opens");
  w.workbench->input_quick_pick(
      {{}, {}, {QuickPickKey::End, QuickPickKey::Accept}});
  w.draw();
  check(listed(), "the menu gives way to the palette within one frame");
  w.workbench->input_quick_pick({{}, {}, {QuickPickKey::Dismiss}});
  w.draw();
  check(!w.workbench->quick_pick_open(), "Escape closes the palette");
  check(w.actions.invoke(palette_command), "code can run the command as well");
  w.draw();
  check(listed(), "the next frame opens the palette");

  w.keys.set(ctx_modal_open, true);
  check(!w.actions.invoke(palette_command), "a host's dialog blocks it");

  SettingsFixture plain;
  check(!plain.actions.describe(palette_command),
        "without a Help menu there is no command");
  SettingsFixture own{help_manifest(true)};
  int calls = 0;
  own.actions.add(own.manifest.action(palette_command), [&] { ++calls; });
  check(own.dispatch(palette_command) && calls == 1,
        "an application that declares the command binds it itself");
}

void the_panel_reports_declared_interactions() {
  for (const bool declared : {true, false}) {
    SettingsWindow w;
    ActionStoryCatalog catalog;
    if (declared)
      catalog.interactions = {{"settings.change", "Change a setting", {}},
                              {"settings.reset", "Reset a setting", {}}};
    ActionRecorder recorder{std::move(catalog), "desktop", w.keys};
    w.actions.observe(&recorder);
    const auto last = [&](std::string_view id) {
      const auto &record = recorder.records().back();
      return record.action == id && record.trigger == ActionTrigger::Click;
    };

    check(w.dispatch("prefs") && w.workbench->modal_open() &&
              w.keys.truthy(ctx_settings_open),
          "the command opens the panel over the workbench");
    w.draw();
    const auto before = recorder.records().size();
    w.type(U"Reduce motion");
    w.click(AccessibleRole::CheckBox, "Reduce motion");
    check(w.value(reduced_motion_setting) == "on" &&
              w.keys.truthy("config.accessibility.reducedMotion"),
          "a change in the panel is saved and published");
    check(declared ? recorder.records().size() == before + 1 &&
                         last("settings.change")
                   : recorder.records().size() == before,
          "a change is reported only to stories that declare it");
    w.click(AccessibleRole::Button, "Reset");
    check(!w.store.settings().modified(reduced_motion_setting),
          "Reset restores the default");
    check(declared ? recorder.records().size() == before + 2 &&
                         last("settings.reset")
                   : recorder.records().size() == before,
          "a reset is reported only to stories that declare it");

    w.press(QuickPickKey::Dismiss);
    if (w.keys.truthy(ctx_settings_open))
      w.press(QuickPickKey::Dismiss);
    check(!w.workbench->modal_open() && !w.keys.truthy(ctx_settings_open),
          "Escape clears the search and then closes the panel");
    w.actions.observe(nullptr);
  }
}

void lifecycle_order_and_strict_manifest() {
  const auto throws_logic = [](auto fn) {
    try {
      fn();
      return false;
    } catch (const std::logic_error &) {
      return true;
    }
  };

  auto json = settings_manifest();
  json.at("ui").at("contributions")["containers"] = Json::parse(R"([{
      "id": "beds", "title": "Beds", "activityIcon": "folder",
      "defaultArea": "PrimarySideBar", "views": ["plan"]}])");
  json.at("ui").at("contributions")["views"] = Json::parse(R"([{
      "id": "plan", "title": "Plan", "container": "beds",
      "defaultArea": "PrimarySideBar"}])");
  const auto manifest = load(json);
  {
    WorkbenchRegistration reg{manifest};
    ViewLayout layout{{}};
    ContextKeyService keys;
    ActionRegistry actions;
    WorkbenchController controller(layout, actions, keys);
    check(throws_logic([&] { reg.register_views(controller); }),
          "register_views before register_workbench must fail fast");
  }
  {
    WorkbenchRegistration reg{manifest};
    SettingsStore store{std::filesystem::path{}};
    ViewLayout layout{{}};
    ContextKeyService keys;
    ActionRegistry actions;
    WorkbenchController controller(layout, actions, keys);
    reg.register_workbench(controller, actions);
    check(throws_logic([&] { reg.use_settings(store); }),
          "use_settings after register_workbench must fail fast");
  }
  {
    WorkbenchRegistration reg{manifest};
    SettingsStore store{std::filesystem::path{}};
    WorkbenchSettingsOptions opts;
    opts.include_language = false;
    opts.exclude = {"garden.grid"};
    reg.use_settings(store, opts);
    check(!store.settings().find(language_setting),
          "include_language=false omits appearance.language");
  }

  auto bad_layout = settings_manifest();
  bad_layout["layout"]["primarySideBarFraction"] = 0.2;
  check(!load_workbench_manifest_json(bad_layout.dump()),
        "unknown layout key rejected");

  auto bad_policy = settings_manifest();
  bad_policy["policy"] = Json::parse(
      R"([{"id": "prefs", "operation": "enterZen", "bogus": true}])");
  check(!load_workbench_manifest_json(bad_policy.dump()),
        "unknown policy key rejected");

  auto bad_icon = settings_manifest();
  bad_icon.at("ui").at("contributions")["containers"] = Json::parse(R"json([{
      "id": "beds", "title": "Beds", "activityIcon": "$(folder)",
      "defaultArea": "PrimarySideBar", "views": []}])json");
  check(!load_workbench_manifest_json(bad_icon.dump()),
        "wrapped activityIcon rejected");
}

void smoke_check_and_extra_controls() {
  SettingsWindow w;
  WorkbenchSmokeOptions options;
  options.settings_action = "prefs";
  options.check_palette = true;
  options.sweep_themes = true;
  const auto report = run_workbench_smoke_check(
      *w.workbench, w.controller, w.actions, w.registration, nullptr,
      [&] {
        w.draw();
        return true;
      },
      options);
  check(report.passed && report.errors.empty() && report.frames_rendered >= 10,
        "workbench smoke check passed across themes, settings, and palette");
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
          {"invalid activity actions",
           [&] { reject_invalid_activity_actions(fixture); }},
          {"activity clicks",
           [&] { activity_clicks_report_their_action(fixture); }},
          {"layout context keys",
           [&] { layout_results_reach_context_keys(fixture); }},
          {"unknown command target", [&] { reject_unknown_target(fixture); }},
          {"settings definitions", settings_start_from_the_manifest},
          {"settings rail button", the_rail_shows_one_utility},
          {"settings commands", settings_commands_write_the_store},
          {"settings theme toggle", the_toggle_returns_to_the_chosen_theme},
          {"settings without a store",
           a_host_without_a_store_keeps_its_commands},
          {"settings in effect", settings_take_effect_in_the_window},
          {"settings gear tooltip", the_gear_forgets_a_closed_panel},
          {"settings stories", the_panel_reports_declared_interactions},
          {"Help menu palette", the_help_menu_ends_with_the_palette},
          {"lifecycle order and strict manifest",
           lifecycle_order_and_strict_manifest},
          {"smoke check and extra controls", smoke_check_and_extra_controls},
      });
}
