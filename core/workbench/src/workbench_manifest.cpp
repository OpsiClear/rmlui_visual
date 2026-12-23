#include <rmlui_visual/workbench_manifest.hpp>

#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/ui_config_contract.hpp>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Operation = WorkbenchPolicyOperation;
constexpr auto view_menu_surface = "menubar.view";
constexpr auto help_menu_surface = "menubar.help";
constexpr auto palette_command = "workbench.action.showCommands";
constexpr auto palette_shortcut = "Ctrl+Shift+P";
constexpr auto settings_shortcut = "Ctrl+,";

struct AreaToggle {
  ViewArea area;
  const char *id;
  const char *title;
  const char *shortcut;
  int menu_order;
};

// The shell's default title-bar order is independent of the View menu order. A
// policy toggle replaces the corresponding built-in command, including its
// placement and shortcut.
constexpr AreaToggle toggles[]{
    {ViewArea::PrimarySideBar, "workbench.action.toggleSidebarVisibility",
     message("Toggle Primary Side Bar"), "Ctrl+B", 0},
    {ViewArea::Panel, "workbench.action.togglePanel", message("Toggle Panel"), "Ctrl+J",
     2},
    {ViewArea::SecondarySideBar, "workbench.action.toggleAuxiliaryBar",
     message("Toggle Secondary Side Bar"), "Ctrl+Alt+B", 1},
};

const WorkbenchPolicyCommand *policy_command(const WorkbenchManifest &manifest,
                                             std::string_view id) {
  const auto it =
      std::find_if(manifest.policy.begin(), manifest.policy.end(),
                   [id](const auto &command) { return command.id == id; });
  return it == manifest.policy.end() ? nullptr : &*it;
}

std::string_view toggle_id(const WorkbenchManifest &manifest,
                           const AreaToggle &fallback) {
  for (auto it = manifest.policy.rbegin(); it != manifest.policy.rend(); ++it)
    if (it->operation == Operation::Toggle && it->area == fallback.area)
      return it->id;
  return fallback.id;
}

bool use_default_toggle(const WorkbenchManifest &manifest,
                        const AreaToggle &toggle) {
  return toggle_id(manifest, toggle) == toggle.id &&
         !policy_command(manifest, toggle.id);
}

const AreaToggle &layout_button(const WorkbenchManifest &manifest,
                                std::string_view id) {
  for (const auto &toggle : toggles)
    if (toggle_id(manifest, toggle) == id)
      return toggle;
  throw std::invalid_argument("Unknown layout control: " + std::string(id));
}

const UiViewConfig &view_config(const UiConfig &ui, std::string_view id) {
  const auto it =
      std::find_if(ui.views.begin(), ui.views.end(), [id](const auto &view) {
        return view.contribution.id == id;
      });
  if (it == ui.views.end())
    throw std::invalid_argument("Unknown workbench view: " + std::string(id));
  return *it;
}

// A view may name its container, be listed by its container, or both. The
// UiConfig loader has already checked conflicts. Resolve the two spellings once
// so filtering cannot recreate an omitted provider as a loose view, and
// unlisted members follow explicitly ordered members.
void resolve_views(UiConfig &ui) {
  for (auto &view : ui.views) {
    auto &contribution = view.contribution;
    if (contribution.title.empty()) {
      const auto binding = ui.view_bindings.find(contribution.id);
      if (binding != ui.view_bindings.end())
        contribution.title = binding->second.title;
    }
    for (auto &entry : ui.containers) {
      auto &container = entry.contribution;
      if (!view.container.empty() && view.container != container.id)
        continue;
      auto &members = container.views;
      if (std::find(members.begin(), members.end(), contribution.id) !=
          members.end()) {
        view.container = container.id;
      } else if (view.container.empty()) {
        continue;
      } else {
        members.push_back(contribution.id);
      }
      break;
    }
  }
}

bool known_container(const UiConfig &ui, std::string_view id) {
  for (const auto &entry : ui.containers)
    if (entry.contribution.id == id)
      return true;
  for (const auto &view : ui.views)
    if (view.container.empty() && view.contribution.id == id &&
        view.contribution.default_area != ViewArea::Editor)
      return true;
  return false;
}

template <class Enum, std::size_t N>
Enum read_enum(const Json &object, const char *key,
               const std::array<std::string_view, N> &names) {
  const auto &name = object.at(key).get_ref<const std::string &>();
  const auto found = std::find(names.begin(), names.end(), name);
  if (found == names.end())
    throw std::invalid_argument(std::string("Unknown ") + key + ": " + name);
  return static_cast<Enum>(found - names.begin());
}

void read_policy(WorkbenchManifest &manifest, const Json &array) {
  if (!array.is_array())
    throw std::invalid_argument("policy must be an array");
  static constexpr std::array<std::string_view, 6> operations{
      "activity", "dock", "close", "toggle", "enterZen", "exitZen"};
  std::set<std::string_view> ids, labels;
  manifest.policy.reserve(array.size());
  for (const auto &item : array) {
    auto &command = manifest.policy.emplace_back();
    item.at("id").get_to(command.id);
    manifest.action(command.id);
    if (!ids.insert(command.id).second)
      throw std::invalid_argument("Repeated layout action: " + command.id);
    command.label = item.value("label", std::string{});
    if (!command.label.empty() && !labels.insert(command.label).second)
      throw std::invalid_argument("Repeated policy label: " + command.label);
    command.operation = read_enum<Operation>(item, "operation", operations);
    if (command.operation == Operation::Activity)
      command.position = read_enum<ActivityBarPosition>(
          item, "position", contract::activity_bar_positions);
    if (command.operation == Operation::Dock ||
        command.operation == Operation::Toggle) {
      command.area = read_enum<ViewArea>(item, "area", contract::view_areas);
      if (dock_area_index(command.area) >= dock_area_count)
        throw std::invalid_argument("Invalid dock area for action: " +
                                    command.id);
    }
    if (command.operation == Operation::Dock ||
        command.operation == Operation::Close) {
      item.at("container").get_to(command.container);
      if (!known_container(manifest.ui, command.container))
        throw std::invalid_argument("Unknown container for action " +
                                    command.id + ": " + command.container);
    }
  }
}

double number(const Json &value, const std::string &key, double maximum) {
  if (value.is_number()) {
    const auto result = value.get<double>();
    if (std::isfinite(result) && result >= 0 && result <= maximum)
      return result;
  }
  throw std::invalid_argument("Invalid workbench layout value: " + key);
}

void read_layout(WorkbenchManifest &manifest, const Json &json) {
  if (!json.is_object())
    throw std::invalid_argument("layout must be an object");
  auto &layout = manifest.layout;
  const auto fraction = [&](const char *key, float &target) {
    if (const auto value = json.find(key); value != json.end())
      target = static_cast<float>(number(*value, key, 1));
  };
  fraction("primaryFraction", layout.primary_fraction);
  fraction("secondaryFraction", layout.secondary_fraction);
  fraction("panelFraction", layout.panel_fraction);
  layout.panel_collapsed = json.value("panelCollapsed", false);
  layout.hide_single_editor_tab = json.value("hideSingleEditorTab", false);
  layout.compound_editor_header = json.value("compoundEditorHeader", false);
  layout.activity_bar_labels = json.value("activityBarLabels", false);
  if (const auto help = json.find("toolHelp"); help != json.end()) {
    if (!help->is_object())
      throw std::invalid_argument("toolHelp must be an object");
    for (const auto &[id, text] : help->items()) {
      if (id.empty() || !text.is_string() ||
          text.get_ref<const std::string &>().empty())
        throw std::invalid_argument("Invalid toolHelp entry: " + id);
      layout.tool_help.emplace(id, text.get_ref<const std::string &>());
    }
  }
  if (const auto mapped = json.find("activityActions"); mapped != json.end()) {
    if (!mapped->is_object())
      throw std::invalid_argument("activityActions must be an object");
    for (const auto &[container, value] : mapped->items()) {
      if (!value.is_string() || value.get_ref<const std::string &>().empty())
        throw std::invalid_argument("Invalid activityActions entry: " +
                                    container);
      const auto &id = value.get_ref<const std::string &>();
      if (!known_container(manifest.ui, container))
        throw std::invalid_argument("Unknown activityActions container: " +
                                    container);
      const auto &known = manifest.ui.actions;
      if (std::none_of(known.begin(), known.end(),
                       [&](const auto &action) { return action.id == id; }))
        throw std::invalid_argument("Unknown activityActions action: " + id);
      layout.activity_actions.emplace(container, id);
    }
  }
  if (json.contains("horizontalActivityBar")) {
    static constexpr std::array<std::string_view, 2> modes{"ExternalStrip",
                                                           "InlineHeader"};
    layout.horizontal_activity_bar = read_enum<HorizontalActivityBarMode>(
        json, "horizontalActivityBar", modes);
  }
  if (const auto primary = json.find("primaryContainer");
      primary != json.end()) {
    primary->get_to(layout.primary_container);
    const auto &id = layout.primary_container;
    const auto &ui = manifest.ui;
    const auto provider = std::find_if(
        ui.containers.begin(), ui.containers.end(),
        [&](const auto &entry) { return entry.contribution.id == id; });
    const bool selectable =
        std::any_of(ui.views.begin(), ui.views.end(), [&](const auto &view) {
          if (!view.contribution.open_by_default)
            return false;
          if (provider != ui.containers.end())
            return view.container == id &&
                   provider->contribution.default_area ==
                       ViewArea::PrimarySideBar;
          return view.container.empty() && view.contribution.id == id &&
                 view.contribution.default_area == ViewArea::PrimarySideBar;
        });
    if (!selectable)
      throw std::invalid_argument("Cannot select primary container: " + id);
  }
  if (const auto stack = json.find("stackFractions"); stack != json.end()) {
    if (!stack->is_object())
      throw std::invalid_argument("stackFractions must be an object");
    for (const auto &[id, value] : stack->items()) {
      const double share = number(value, id, 1);
      if (share == 0)
        throw std::invalid_argument("Invalid stack fraction for " + id);
      layout.stack_fractions.emplace(id, share);
    }
  }
  if (const auto controls = json.find("layoutControls");
      controls != json.end()) {
    controls->get_to(layout.layout_controls);
    std::set<std::string_view> ids;
    for (const auto &id : layout.layout_controls) {
      layout_button(manifest, id);
      if (!ids.insert(id).second)
        throw std::invalid_argument("Repeated layout control: " + id);
    }
  } else {
    for (const auto &toggle : toggles)
      layout.layout_controls.emplace_back(toggle_id(manifest, toggle));
  }
  const auto command = [&](const char *key) {
    auto id = json.value(key, std::string{});
    if (!id.empty())
      manifest.action(id);
    return id;
  };
  layout.theme_action = command("themeAction");
  layout.color_theme_action = command("colorThemeAction");
  layout.compact_rail_action = command("compactRailAction");
  layout.quick_open_action = command("quickOpenAction");
  layout.settings_action = command("settingsAction");
  layout.workspace_settings = json.value("workspaceSettings", false);
  const auto dimension = [&](const char *key) {
    const auto it = json.find(key);
    if (it == json.end())
      return 0;
    if (!it->is_number_integer())
      throw std::invalid_argument(std::string(key) + " must be an integer");
    return static_cast<int>(number(*it, key, std::numeric_limits<int>::max()));
  };
  layout.window_width = dimension("windowWidth");
  layout.window_height = dimension("windowHeight");
  if (const auto height = json.find("breadcrumbHeight"); height != json.end())
    layout.breadcrumb_height = static_cast<float>(
        number(*height, "breadcrumbHeight", std::numeric_limits<float>::max()));
  if (const auto padding = json.find("fitPadding"); padding != json.end())
    layout.fit_padding =
        number(*padding, "fitPadding", std::numeric_limits<double>::max());
}

PanelPosition dock_edge(ViewArea area, SideBarPosition sidebar,
                        PanelPosition panel) {
  if (area == ViewArea::Panel)
    return panel;
  return (area == ViewArea::PrimarySideBar) ==
                 (sidebar == SideBarPosition::Left)
             ? PanelPosition::Left
             : PanelPosition::Right;
}

void bind_toggle(WorkbenchController &controller, ActionRegistry &actions,
                 ActionDefinition definition, ViewArea area) {
  actions.add(
      std::move(definition),
      [&controller, area] { controller.toggle_area(area); },
      [&controller, area] {
        return controller.area_status(
            area, controller.context_keys().truthy(ctx_modal_open));
      });
}

void bind_policy(WorkbenchController &controller, ActionRegistry &actions,
                 const ActionDefinition &definition,
                 const WorkbenchPolicyCommand &command) {
  const auto area = command.area;
  const auto blocked = [&controller] {
    return controller.context_keys().truthy(ctx_modal_open);
  };
  switch (command.operation) {
  case Operation::Activity: {
    const auto position = command.position;
    actions.add(
        definition,
        [&controller, position] {
          controller.layout_state().set_activity_bar_position(
              controller.layout(), position);
          controller.context_keys().set_string(
              ctx_activity_bar_position, activity_bar_position_name(position));
        },
        [&controller, position, blocked] {
          const bool checked =
              controller.layout().activity_bar_position() == position;
          if (controller.zen_mode())
            return ActionStatus{true, false, checked,
                                message("Exit Zen Mode first.")};
          if (blocked())
            return ActionStatus{true, false, checked,
                                message("Finish the current dialog first.")};
          return ActionStatus{true, true, checked};
        });
    break;
  }
  case Operation::Toggle:
    bind_toggle(controller, actions, definition, area);
    break;
  case Operation::Dock:
    actions.add(
        definition,
        [&controller, area, id = command.container] {
          controller.dock_container(id, area);
        },
        [&controller, area, id = command.container, blocked] {
          return ActionStatus{
              true, !blocked() && controller.can_dock_container(id, area)};
        });
    break;
  case Operation::Close:
    actions.add(
        definition,
        [&controller, id = command.container] {
          controller.close_container(id);
        },
        [&controller, id = command.container, blocked] {
          return ActionStatus{true,
                              !blocked() && controller.can_close_container(id)};
        });
    break;
  case Operation::EnterZen:
  case Operation::ExitZen: {
    const bool enter = command.operation == Operation::EnterZen;
    actions.add(
        definition,
        [&controller, enter] {
          if (enter)
            controller.enter_zen_mode();
          else
            controller.exit_zen_mode();
        },
        [&controller, enter, blocked] {
          const bool visible = controller.zen_mode() != enter;
          return ActionStatus{visible, visible && !blocked()};
        });
    break;
  }
  }
}

// Resolve shortcut spellings once, not on every key press. Lock-key flags are
// not modifiers.
int shortcut_key(std::string_view name, int &mods) {
  if (name.size() == 1) {
    constexpr std::string_view shifted = "~!@#$%^&*()_+{}|:\"<>?";
    constexpr std::string_view plain = "`1234567890-=[]\\;',./";
    if (name == "+")
      mods |= GLFW_MOD_SHIFT;
    const auto index = shifted.find(name.front());
    if ((mods & GLFW_MOD_SHIFT) && index != std::string_view::npos)
      return plain[index];
    return name.front();
  }
  if (name.size() >= 2 && name.front() == 'F') {
    int function = 0;
    const auto end = name.data() + name.size();
    const auto parsed = std::from_chars(name.data() + 1, end, function);
    if (parsed.ec == std::errc{} && parsed.ptr == end && function >= 1 &&
        function <= 24)
      return GLFW_KEY_F1 + function - 1;
  }
  if (name.substr(0, 5) == "ARROW")
    name.remove_prefix(5);
  static constexpr std::pair<std::string_view, int> keys[]{
      {"SPACE", GLFW_KEY_SPACE},
      {"PAGEUP", GLFW_KEY_PAGE_UP},
      {"PAGEDOWN", GLFW_KEY_PAGE_DOWN},
      {"HOME", GLFW_KEY_HOME},
      {"END", GLFW_KEY_END},
      {"DELETE", GLFW_KEY_DELETE},
      {"DEL", GLFW_KEY_DELETE},
      {"BACKSPACE", GLFW_KEY_BACKSPACE},
      {"INSERT", GLFW_KEY_INSERT},
      {"ENTER", GLFW_KEY_ENTER},
      {"TAB", GLFW_KEY_TAB},
      {"ESCAPE", GLFW_KEY_ESCAPE},
      {"ESC", GLFW_KEY_ESCAPE},
      {"LEFT", GLFW_KEY_LEFT},
      {"RIGHT", GLFW_KEY_RIGHT},
      {"UP", GLFW_KEY_UP},
      {"DOWN", GLFW_KEY_DOWN},
  };
  for (const auto &key : keys)
    if (key.first == name)
      return key.second;
  return GLFW_KEY_UNKNOWN;
}

std::pair<int, int> shortcut(std::string text) {
  text.erase(std::remove_if(text.begin(), text.end(),
                            [](char c) { return c == ' ' || c == '\t'; }),
             text.end());
  for (auto &c : text)
    if (c >= 'a' && c <= 'z')
      c = static_cast<char>(c - 'a' + 'A');
  std::string_view rest = text;
  int mods = 0;
  while (rest.size() > 1) {
    const auto plus = rest.find('+');
    if (plus == std::string_view::npos)
      break;
    const auto part = rest.substr(0, plus);
    if (part == "CTRL" || part == "CONTROL")
      mods |= GLFW_MOD_CONTROL;
    else if (part == "ALT")
      mods |= GLFW_MOD_ALT;
    else if (part == "SHIFT")
      mods |= GLFW_MOD_SHIFT;
    else if (part == "CMD" || part == "META" || part == "SUPER")
      mods |= GLFW_MOD_SUPER;
    else
      return {GLFW_KEY_UNKNOWN, 0};
    rest.remove_prefix(plus + 1);
  }
  const int key = shortcut_key(rest, mods);
  if (key == GLFW_KEY_F6 && (mods == 0 || mods == GLFW_MOD_SHIFT))
    return {GLFW_KEY_UNKNOWN, 0};
  return {key, mods};
}

bool is_light(ColorThemeType type) {
  return type == ColorThemeType::Light ||
         type == ColorThemeType::HighContrastLight;
}

float frame_length(const Frame &frame, std::string_view token) {
  return static_cast<float>(design::resolve_length(
             token, design::base_length(token), frame.appearance.compact,
             frame.appearance.text_size)) *
         frame.scale;
}

// As in the web backdrop, give the picker priority over the title in a short
// window. QuickPickView measures and centers its own surface within these
// limits.
Rect picker_limits(const Frame &frame, float title_height) {
  const float width = static_cast<float>(frame.width),
              height = static_cast<float>(frame.height);
  const float inset = frame_length(frame, "--space-4"),
              gap = frame_length(frame, "--space-icon");
  const float room = std::max(0.f, height - 2 * gap);
  const float picker_height =
      std::min(room, std::max(.65f * height,
                              4 * frame_length(frame, "--size-row") + inset));
  const float top = gap + std::min(title_height, room - picker_height);
  return {inset, top, std::max(0.f, width - 2 * inset), picker_height};
}

} // namespace

// Everything that the commands and the panel need to change settings. The
// handlers keep it alive, so they do not depend on the registration.
struct WorkbenchRegistration::SettingsHost {
  SettingsStore &store;
  std::shared_ptr<const ColorTheme> theme; // The manifest's own.
  bool workspace_values;
  Workbench *workbench = nullptr;
  WorkbenchController *controller = nullptr;
  const ActionRegistry *actions = nullptr;
  std::unique_ptr<SettingsPane> pane;
  std::optional<std::uint64_t> theme_session;
  // Commands that ran before the first frame.
  bool opening = false, picking = false;
  std::uint64_t published = 0;

  SettingsHost(SettingsStore &store, const WorkbenchManifest &manifest)
      : store(store), theme(std::make_shared<const ColorTheme>(
                          resolve_ui_config_theme(manifest.ui))),
        workspace_values(manifest.layout.workspace_settings) {}

  void publish() {
    if (!controller)
      return;
    auto &keys = controller->context_keys();
    if (std::exchange(published, store.revision()) != store.revision())
      publish_settings(keys, store.settings());
    keys.set(ctx_settings_open, opening || (pane && pane->is_open()));
  }

  // A command changes what the user sees, so it follows a workspace value.
  SettingScope scope_of(std::string_view id) const {
    return store.settings().override_value(SettingScope::Workspace, id)
               ? SettingScope::Workspace
               : SettingScope::User;
  }

  void change(std::string_view id, const std::string &value) {
    store.set(id, value, scope_of(id));
    publish();
  }

  std::optional<BuiltinTheme> chosen_theme() const {
    return find_builtin_color_theme(
        std::get<std::string>(store.settings().value(theme_setting)));
  }

  bool light() const {
    const auto chosen = chosen_theme();
    return is_light(chosen ? builtin_color_theme(*chosen).type : theme->type);
  }

  // Returns to the last theme of the other mode, or else to that mode's
  // default. The manifest's own theme leaves the setting unmodified.
  void toggle_light() {
    const auto &settings = store.settings();
    const auto scope = scope_of(theme_setting);
    const bool next = !light();
    SettingValue target = next == is_light(theme->type) ? ""
                          : next                        ? "light"
                                                        : "dark";
    if (const auto *previous =
            settings.override_value(scope, previous_theme_setting)) {
      const auto known =
          find_builtin_color_theme(std::get<std::string>(*previous));
      if (known && is_light(builtin_color_theme(*known).type) == next)
        target = *previous;
    }
    // Both hosts keep the preset's ID, not the name of this host's choice.
    const auto used = shared_value(*settings.find(theme_setting),
                                   settings.value(theme_setting));
    store.apply({{theme_setting, std::move(target)},
                 {previous_theme_setting, std::get<std::string>(used)}},
                scope);
    publish();
  }

  void attach(Workbench &host) {
    if (std::exchange(workbench, &host) != &host)
      pane.reset();
  }

  void open() {
    opening = !workbench;
    if (workbench) {
      if (!pane)
        pane = std::make_unique<SettingsPane>(
            *workbench, store,
            SettingsPane::Options{
                theme->label, workspace_values,
                [this](std::string_view interaction,
                       const std::function<void()> &change) {
                  perform(interaction, ActionTrigger::Click, change);
                }});
      pane->open();
    }
    publish();
  }

  void perform(std::string_view interaction, ActionTrigger trigger,
               const std::function<void()> &change) {
    const auto commit = [&] {
      change();
      publish();
    };
    // Only a host whose stories name the interaction expects to hear of it.
    auto *recorder =
        actions ? dynamic_cast<ActionRecorder *>(actions->observer()) : nullptr;
    if (recorder) {
      const auto &known = recorder->catalog().interactions;
      if (std::none_of(known.begin(), known.end(), [&](const auto &item) {
            return item.id == interaction;
          }))
        recorder = nullptr;
    }
    if (recorder)
      recorder->perform(interaction, trigger, commit);
    else
      commit();
  }

  void pick_theme() {
    picking = !workbench;
    if (!workbench)
      return;
    workbench->open_quick_pick({localize("Select Color Theme"),
                                localize("No matching color themes"),
                                QuickPickPresentation::Search});
    theme_session = workbench->quick_pick_session();
  }

  bool picking_theme() const {
    return theme_session && workbench->quick_pick_open() &&
           workbench->quick_pick_session() == *theme_session;
  }

  bool present_theme_picker(const Frame &frame, float title_height) {
    if (!picking_theme()) {
      theme_session.reset();
      return false;
    }
    const auto chosen = chosen_theme();
    const auto &themes = builtin_color_themes();
    std::vector<CommandContribution> items;
    items.reserve(themes.size());
    for (const auto &entry : themes) {
      auto &item = items.emplace_back();
      item.id = entry.id;
      item.title = entry.label;
      item.checked =
          chosen ? *chosen == entry.theme : entry.label == theme->label;
      // Keeps the catalog's order, after the theme in use.
      item.priority = themes.size() - items.size() + 1 +
                      (item.checked ? themes.size() : 0);
    }
    workbench->place_quick_pick(items, picker_limits(frame, title_height));
    if (const auto result = workbench->take_quick_pick_result()) {
      theme_session.reset();
      if (!result->dismissed())
        perform("theme.choose", ActionTrigger::Palette,
                [&] { change(theme_setting, result->id); });
    }
    return true;
  }
};

const ActionDefinition &WorkbenchManifest::action(std::string_view id) const {
  for (const auto &action : ui.actions)
    if (action.id == id)
      return action;
  throw std::invalid_argument("Unknown workbench action: " + std::string(id));
}

ViewPaneDescriptor WorkbenchManifest::view(std::string_view id) const {
  const auto &entry = view_config(ui, id);
  const auto &source = entry.contribution;
  ViewPaneDescriptor pane;
  pane.id = source.id;
  pane.container = entry.container;
  pane.title = source.title;
  pane.default_area = source.default_area;
  pane.move_targets = source.move_targets;
  pane.open_by_default = source.open_by_default;
  pane.fixed_container = source.fixed_container;
  return pane;
}

WorkbenchManifestLoadResult
load_workbench_manifest_json(std::string_view text,
                             const std::filesystem::path &base_dir) {
  WorkbenchManifestLoadResult result;
  try {
    const auto document = Json::parse(
        text.begin(), text.end(), [](int depth, Json::parse_event_t, Json &) {
          if (depth > 65)
            throw std::invalid_argument(
                "Workbench manifest nesting exceeds depth limit");
          return true;
        });
    const auto &ui = document.at("ui");
    auto loaded = load_ui_config_json(ui.dump(), base_dir);
    result.diagnostics = std::move(loaded.diagnostics);
    if (!loaded)
      throw std::invalid_argument(loaded.error);
    if (!result.diagnostics.empty())
      throw std::invalid_argument(result.diagnostics.front());
    WorkbenchManifest manifest;
    manifest.ui = std::move(*loaded.config);
    resolve_views(manifest.ui);
    if (!manifest.ui.containers.empty()) {
      const auto &containers = ui.at("contributions").at("containers");
      for (std::size_t i = 0; i < containers.size(); ++i)
        if (containers[i].contains("activityIcon"))
          manifest.activity_destinations.push_back(
              manifest.ui.containers[i].contribution.id);
    }
    std::set<std::string_view> ids;
    for (const auto &action : manifest.ui.actions) {
      if (action.id.empty() || action.title.empty() ||
          !ids.insert(action.id).second)
        throw std::invalid_argument("Invalid or duplicate workbench action: " +
                                    action.id);
    }
    if (const auto policy = document.find("policy"); policy != document.end())
      read_policy(manifest, *policy);
    const auto layout = document.find("layout");
    if (layout != document.end())
      read_layout(manifest, *layout);
    else
      read_layout(manifest, Json::object());
    result.manifest = std::move(manifest);
  } catch (const std::exception &error) {
    result.error = std::string("Invalid workbench manifest: ") + error.what();
  }
  return result;
}

WorkbenchManifestLoadResult
load_workbench_manifest_file(const std::filesystem::path &path) {
  try {
    std::ifstream file(path, std::ios::binary);
    if (!file)
      return {
          {}, "Cannot open workbench manifest: " + path.generic_u8string(), {}};
    file.exceptions(std::ios::badbit);
    std::ostringstream contents;
    contents << file.rdbuf();
    auto result = load_workbench_manifest_json(
        contents.str(), std::filesystem::absolute(path).parent_path());
    if (!result)
      result.error = path.generic_u8string() + ": " + result.error;
    return result;
  } catch (const std::exception &error) {
    return {
        {}, std::string("Cannot read workbench manifest: ") + error.what(), {}};
  }
}

WorkbenchRegistration::WorkbenchRegistration(const WorkbenchManifest &manifest)
    : manifest_(manifest) {
  const auto &chrome = manifest.ui.workbench;
  const auto &bar = chrome.title_bar;
  title_bar.app_icon = bar.app_icon;
  title_bar.labels = {bar.title.empty() ? manifest.ui.title : bar.title,
                      message("Search"), message("Command Palette"),
                      message("Commands")};
  title_bar.command_center_visible = bar.command_center;
  title_bar.height_dp = chrome.title_bar_height_dp;
  for (const auto &menu : bar.menus)
    title_bar.menus.push_back({menu.id, menu.title, menu.surface});
  if (bar.layout_controls) {
    title_bar.layout_controls = manifest.layout.layout_controls;
    for (const auto &id : title_bar.layout_controls) {
      const auto &button = layout_button(manifest, id);
      control_areas_.push_back(button.area);
      const std::string_view title =
          policy_command(manifest, id)
              ? std::string_view(manifest.action(id).title)
              : std::string_view(button.title);
      control_titles_.push_back(title);
      controls_.emplace_back();
    }
  }
  if (!utility_action().empty())
    controls_.emplace_back();
  for (const auto &action : manifest.ui.actions) {
    if (action.shortcut.empty())
      continue;
    const auto [key, mods] = shortcut(action.shortcut);
    if (key != GLFW_KEY_UNKNOWN)
      shortcuts_.push_back({key, mods, action.id});
  }
  const auto bind_default = [&](const char *text, std::string_view id) {
    const auto chord = shortcut(text);
    if (std::any_of(shortcuts_.begin(), shortcuts_.end(),
                    [&](const Shortcut &binding) {
                      return binding.key == chord.first &&
                             binding.modifiers == chord.second;
                    }))
      return false;
    shortcuts_.push_back({chord.first, chord.second, id});
    return true;
  };
  for (const auto &toggle : toggles)
    if (use_default_toggle(manifest, toggle))
      bind_default(toggle.shortcut, toggle.id);
  if (const auto &id = manifest.layout.settings_action;
      !id.empty() && manifest.action(id).shortcut.empty() &&
      bind_default(settings_shortcut, id))
    default_settings_shortcut_ = settings_shortcut;
  name_controls();
}

const std::string &WorkbenchRegistration::utility_action() const {
  const auto &layout = manifest_.layout;
  return layout.settings_action.empty() ? layout.theme_action
                                        : layout.settings_action;
}

void WorkbenchRegistration::use_settings(
    SettingsStore &store,
    std::function<void(std::string_view id, const SettingValue &value)>
        on_change) {
  if (settings_)
    throw std::logic_error("The registration already has a settings store");
  auto optional = manifest_.ui.workbench.settings.value_or(
      std::vector<std::string>{});
  // The command needs its setting, also when the manifest lists none.
  if (!manifest_.layout.compact_rail_action.empty() &&
      std::find(optional.begin(), optional.end(), compact_rail_setting) ==
          optional.end())
    optional.emplace_back(compact_rail_setting);
  auto definitions = framework_settings(optional);
  definitions.insert(definitions.end(), manifest_.ui.settings.begin(),
                     manifest_.ui.settings.end());
  store.define(std::move(definitions));
  settings_ = std::make_shared<SettingsHost>(store, manifest_);
  if (on_change)
    store.watch(std::move(on_change));
}

void WorkbenchRegistration::apply_settings(Workbench &workbench, Frame &frame,
                                           WorkbenchController &controller) {
  if (!settings_)
    return;
  auto &host = *settings_;
  host.attach(workbench);
  host.controller = &controller;
  const FrameworkDefaults defaults{host.theme, frame.scale,
                                   frame.appearance.reduced_motion};
  apply_framework_settings(host.store.settings(), defaults, workbench, frame,
                           &controller);
  host.publish();
}

bool WorkbenchRegistration::input(const QuickPickInput &input) {
  return settings_ && settings_->pane && settings_->pane->input(input);
}

bool WorkbenchRegistration::picking_color_theme() const {
  return settings_ && settings_->picking_theme();
}

void WorkbenchRegistration::name_controls() {
  language_ = language_revision();
  for (std::size_t i = 0; i < control_titles_.size(); ++i)
    controls_[i].label = localize(control_titles_[i]);
  if (utility_action().empty())
    return;
  const auto &action = manifest_.action(utility_action());
  const std::string_view chord = action.shortcut.empty()
                                     ? default_settings_shortcut_
                                     : std::string_view(action.shortcut);
  utility_label_ = accessible_icon_name(localize(action.title), action.id);
  if (!chord.empty() && !manifest_.layout.tool_help.count(action.id))
    utility_hint_.assign(utility_label_).append(" (").append(chord).append(")");
}

void WorkbenchRegistration::configure(Options &options) const {
  const auto &chrome = manifest_.ui.workbench;
  options.title_bar =
      chrome.title_bar.visible ? TitleBar::Custom : TitleBar::Native;
  options.compound_editor_header = manifest_.layout.compound_editor_header;
  options.activity_bar_labels = manifest_.layout.activity_bar_labels;
  for (const auto &[id, description] : manifest_.layout.tool_help)
    options.tool_help[id].description = description;
  for (const auto &action : manifest_.ui.actions)
    if (!action.shortcut.empty())
      options.tool_help[action.id].shortcut = action.shortcut;
  for (const auto &toggle : toggles) {
    if (use_default_toggle(manifest_, toggle) &&
        std::any_of(
            shortcuts_.begin(), shortcuts_.end(),
            [&](const Shortcut &binding) { return binding.id == toggle.id; }))
      options.tool_help[toggle.id].shortcut = toggle.shortcut;
  }
  if (!default_settings_shortcut_.empty())
    options.tool_help[manifest_.layout.settings_action].shortcut =
        default_settings_shortcut_;
  for (std::size_t i = 0; i < control_areas_.size(); ++i) {
    const auto &id = title_bar.layout_controls[i];
    const auto edge = dock_edge(control_areas_[i], chrome.side_bar_position,
                                chrome.panel_position);
    Control control{id, Section::Toolbar, 0, dock_glyph(edge)};
    if (policy_command(manifest_, id))
      control.toolbar = manifest_.action(id).toolbar;
    else
      control.toolbar.role = ToolbarRole::Toggle;
    options.controls.push_back(std::move(control));
  }
  if (const auto &id = utility_action(); !id.empty()) {
    const bool gear = id == manifest_.layout.settings_action;
    Control control{id, Section::Utility, 1,
                    gear ? "$(settings)" : "$(palette)"};
    if (!gear)
      control.toolbar.role = ToolbarRole::Toggle;
    options.controls.push_back(std::move(control));
  }
}

const std::vector<ControlState> &
WorkbenchRegistration::sync(const WorkbenchController &controller,
                            const ActionRegistry &actions) {
  const auto &layout = controller.layout();
  if (language_ != language_revision())
    name_controls();
  for (std::size_t i = 0; i < controls_.size(); ++i) {
    const bool dock = i < control_areas_.size();
    auto status = actions.status(dock ? title_bar.layout_controls[i]
                                      : utility_action());
    auto &state = controls_[i];
    state.enabled = status.visible && status.enabled;
    state.visible = status.visible;
    state.selected = status.checked;
    if (dock) {
      state.title_dock = dock_edge(control_areas_[i], layout.sidebar_position(),
                                   layout.panel_position());
    } else {
      state.label = utility_label_;
      utility_disabled_reason_ = localize(status.disabled_reason);
      state.help = utility_disabled_reason_.empty() ? utility_hint_
                                                    : utility_disabled_reason_;
    }
  }
  if (!manifest_.layout.quick_open_action.empty()) {
    const auto status = actions.status(manifest_.layout.quick_open_action);
    title_bar.quick_open_enabled = status.visible && status.enabled;
  }
  return controls_;
}

void WorkbenchRegistration::update(Workbench &workbench, const Frame &frame,
                                   WorkbenchController &controller,
                                   const ActionRegistry &actions) {
  // The last frame's input can have closed a dialog. The gear that has the
  // focus again shows its tooltip now, and an idle host draws no other frame.
  controller.sync_modal_key(&workbench, frame.blocked);
  workbench.update(frame, sync(controller, actions));
  workbench.set_toolbar_visible(manifest_.ui.workbench.editor_toolbar);
  if (!settings_)
    return;
  auto &host = *settings_;
  host.attach(workbench);
  host.actions = &actions;
  if (host.opening)
    host.open();
  if (host.picking)
    host.pick_theme();
  if (host.pane)
    host.pane->present(frame);
  host.publish();
}

float WorkbenchRegistration::place_title(Workbench &workbench) const {
  if (!manifest_.ui.workbench.title_bar.visible)
    return 0.f;
  if (current_language() == "en")
    return workbench.place_title_bar(title_bar);
  auto shown = title_bar;
  for (auto *label : {&shown.labels.quick_open, &shown.labels.compact_search,
                      &shown.labels.command_palette, &shown.labels.commands})
    *label = localize(*label);
  for (auto &menu : shown.menus)
    menu.title = localize(menu.title);
  return workbench.place_title_bar(shown);
}

WorkbenchInsets
WorkbenchRegistration::insets(Workbench &workbench, const Frame &frame,
                              float fallback_status_height_dp) const {
  const auto height = manifest_.ui.workbench.status_bar_height_dp;
  const auto hidden = [&] {
    if (!settings_)
      return false;
    const auto &settings = settings_->store.settings();
    return settings.find(status_bar_visible_setting) &&
           settings.value(status_bar_visible_setting) ==
               SettingValue{std::string("off")};
  };
  const float status =
      hidden()     ? 0.f
      : height > 0 ? frame.bar_height(height)
      : fallback_status_height_dp > 0
          ? std::round(fallback_status_height_dp * frame.scale)
      : manifest_.ui.status_bar.empty()
          ? 0.f
          : frame.bar_height(design::base_length("--size-divided-row"));
  return {place_title(workbench), 0.f, status};
}

void WorkbenchRegistration::register_workbench(
    WorkbenchController &controller, ActionRegistry &actions,
    const std::function<bool(ContainerDescriptor &)> &include) const {
  const auto &chrome = manifest_.ui.workbench;
  const auto &defaults = manifest_.layout;
  auto &layout = controller.layout();
  layout.set_activity_bar_position(chrome.activity_bar_position);
  layout.set_sidebar_position(chrome.side_bar_position);
  layout.set_panel_position(chrome.panel_position);
  layout.set_panel_alignment(chrome.panel_alignment);
  layout.extent(ViewArea::PrimarySideBar).fraction = defaults.primary_fraction;
  layout.extent(ViewArea::SecondarySideBar).fraction =
      defaults.secondary_fraction;
  layout.extent(ViewArea::Panel).fraction = defaults.panel_fraction;
  layout.set_collapsed(ViewArea::Panel, defaults.panel_collapsed);
  controller.set_horizontal_activity_bar_mode(defaults.horizontal_activity_bar);
  controller.set_hide_single_editor_tab(defaults.hide_single_editor_tab);
  controller.set_activity_actions(defaults.activity_actions);
  const auto &destinations = manifest_.activity_destinations;
  for (const auto &entry : manifest_.ui.containers) {
    const auto &source = entry.contribution;
    ContainerDescriptor descriptor{
        source.id,           source.title,  {},
        source.default_area, source.policy, entry.stacked};
    descriptor.show_in_activity_bar =
        std::find(destinations.begin(), destinations.end(), source.id) !=
        destinations.end();
    if (!entry.activity_icon.empty())
      descriptor.activity_glyph = "$(" + entry.activity_icon + ")";
    descriptor.activity_group = entry.activity_group;
    if (include && !include(descriptor))
      continue;
    if (descriptor.show_in_activity_bar && descriptor.activity_glyph.empty()) {
      // An explicitly empty icon follows the rail's live fallback, not a fixed
      // glyph.
      descriptor.show_in_activity_bar = false;
      controller.activity_bar().set_destination(
          {descriptor.id,
           {},
           std::move(descriptor.badge),
           std::move(descriptor.activity_group)});
    }
    controller.register_container(std::move(descriptor));
  }

  actions.use_context_keys(&controller.context_keys());
  for (const auto &definition : manifest_.ui.actions) {
    if (const auto *command = policy_command(manifest_, definition.id))
      bind_policy(controller, actions, definition, *command);
  }
  for (const auto &toggle : toggles) {
    if (!use_default_toggle(manifest_, toggle))
      continue;
    ActionDefinition action{toggle.id,
                            toggle.title,
                            message("View"),
                            toggle.shortcut,
                            {},
                            {{view_menu_surface, 1, toggle.menu_order}},
                            {},
                            {},
                            {ToolbarRole::Toggle}};
    bind_toggle(controller, actions, std::move(action), toggle.area);
  }
  if (settings_) {
    settings_->controller = &controller;
    settings_->actions = &actions;
    settings_->publish();
    bind_settings(controller, actions);
  }
  controller.register_layout_actions(
      view_menu_surface, "palette", [&controller] {
        return controller.context_keys().truthy(ctx_modal_open);
      });
  const auto &menus = chrome.title_bar.menus;
  const auto &declared = manifest_.ui.actions;
  if (std::any_of(
          menus.begin(), menus.end(),
          [](const auto &menu) { return menu.surface == help_menu_surface; }) &&
      std::none_of(declared.begin(), declared.end(), [](const auto &action) {
        return action.id == palette_command;
      }))
    actions.add_contextual(
        {palette_command,
         message("Command Palette"),
         message("View"),
         palette_shortcut,
         {},
         {{help_menu_surface, std::numeric_limits<int>::max()}}},
        [request = palette_request_](const ActionContext &context) {
          *request = context;
        },
        [&controller](const ActionContext &) {
          return ActionStatus{
              true, !controller.context_keys().truthy(ctx_modal_open)};
        });
}

void WorkbenchRegistration::bind_settings(WorkbenchController &controller,
                                          ActionRegistry &actions) const {
  const auto &layout = manifest_.layout;
  const auto blocked = [&controller] {
    return controller.context_keys().truthy(ctx_modal_open);
  };
  if (!layout.settings_action.empty()) {
    auto action = manifest_.action(layout.settings_action);
    if (action.shortcut.empty())
      action.shortcut = default_settings_shortcut_;
    actions.add(
        std::move(action), [host = settings_] { host->open(); },
        [blocked] {
          return blocked() ? ActionStatus{true, false, false,
                                          message(
                                              "Finish the current dialog first.")}
                           : ActionStatus{};
        });
  }
  if (!layout.theme_action.empty())
    actions.add(
        manifest_.action(layout.theme_action),
        [host = settings_] { host->toggle_light(); },
        [host = settings_] { return ActionStatus{true, true, host->light()}; });
  if (!layout.color_theme_action.empty())
    actions.add(manifest_.action(layout.color_theme_action),
                [host = settings_] { host->pick_theme(); });
  if (!layout.compact_rail_action.empty()) {
    // A narrow rail exists only at the side, so turning it on brings it there.
    const auto compact = [host = settings_, &controller] {
      return controller.layout().activity_bar_position() ==
                 ActivityBarPosition::Side &&
             host->store.settings().value(compact_rail_setting) ==
                 SettingValue{std::string("on")};
    };
    actions.add(
        manifest_.action(layout.compact_rail_action),
        [host = settings_, &controller, compact] {
          const bool next = !compact();
          constexpr auto side = ActivityBarPosition::Side;
          if (controller.layout().activity_bar_position() != side) {
            controller.layout_state().set_activity_bar_position(
                controller.layout(), side);
            controller.context_keys().set_string(
                ctx_activity_bar_position, activity_bar_position_name(side));
          }
          host->change(compact_rail_setting, next ? "on" : "off");
        },
        [&controller, compact, blocked] {
          if (controller.zen_mode())
            return ActionStatus{true, false, compact(),
                                message("Exit Zen Mode first.")};
          if (blocked())
            return ActionStatus{true, false, compact(),
                                message("Finish the current dialog first.")};
          return ActionStatus{true, true, compact()};
        });
  }
}

void WorkbenchRegistration::register_views(
    WorkbenchController &controller,
    const std::function<bool(ViewPaneDescriptor &)> &include,
    std::string_view reverse_stack) const {
  auto &layout = controller.layout();
  const auto mount = [&](std::string_view id) {
    auto pane = manifest_.view(id);
    if (!include || include(pane))
      controller.register_view(std::move(pane));
  };
  for (const auto &entry : manifest_.ui.containers) {
    const auto &container = entry.contribution;
    if (!layout.container_area(container.id))
      continue;
    const auto &ids = container.views;
    if (container.id == reverse_stack) {
      for (auto it = ids.rbegin(); it != ids.rend(); ++it)
        mount(*it);
    } else {
      for (const auto &id : ids)
        mount(id);
    }
  }
  for (const auto &view : manifest_.ui.views)
    if (view.container.empty())
      mount(view.contribution.id);

  const auto &defaults = manifest_.layout;
  // A host can omit the selected provider or its views. In that profile the
  // first available primary provider wins, as with an omitted primaryContainer.
  if (!defaults.primary_container.empty())
    layout.select_container(ViewArea::PrimarySideBar,
                            defaults.primary_container);
  if (!defaults.stack_fractions.empty())
    layout.set_stack_fractions(defaults.stack_fractions);
  const auto &snapshot = manifest_.ui.workbench.layout_snapshot;
  if (!snapshot.empty() && !layout.restore(snapshot))
    throw std::invalid_argument("Cannot restore workbench.layoutSnapshot");
  controller.layout_state().sync_from(layout);
  controller.sync_context_keys();
}

bool WorkbenchRegistration::dispatch(const WorkbenchController &controller,
                                     const ActionRegistry &actions,
                                     std::string_view id,
                                     const ActionContext &context,
                                     ActionTrigger trigger) const {
  const auto *command = policy_command(manifest_, id);
  if (!command || command->operation != Operation::Activity)
    return actions.invoke(id, context, trigger);
  const auto before = controller.layout().activity_bar_position();
  return actions.invoke(id, context, trigger) &&
         controller.layout().activity_bar_position() != before;
}

bool WorkbenchRegistration::dispatch_policy(
    const WorkbenchController &controller, const ActionRegistry &actions,
    std::string_view label, ActionTrigger trigger) const {
  if (label.empty())
    return false;
  for (const auto &command : manifest_.policy)
    if (command.label == label)
      return dispatch(controller, actions, command.id, {}, trigger);
  return false;
}

bool WorkbenchRegistration::dispatch_shortcut(
    const ActionRegistry &actions, int key, int mods,
    const std::function<void()> &open_palette,
    const ActionContext &context) const {
  mods &= GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SHIFT | GLFW_MOD_SUPER;
  const int primary = (mods & GLFW_MOD_SUPER) && !(mods & GLFW_MOD_CONTROL)
                          ? (mods ^ GLFW_MOD_SUPER) | GLFW_MOD_CONTROL
                          : mods;
  bool matched = false;
  for (const auto &binding : shortcuts_) {
    if (binding.key != key ||
        (binding.modifiers != mods && binding.modifiers != primary))
      continue;
    matched = true;
    if (actions.invoke(binding.id, context, ActionTrigger::Shortcut))
      return true;
  }
  if (matched)
    return false;
  if ((key == GLFW_KEY_P && primary == (GLFW_MOD_CONTROL | GLFW_MOD_SHIFT)) ||
      (key == GLFW_KEY_F1 && mods == 0))
    return dispatch_command_center(actions, CommandCenterAction::CommandPalette,
                                   open_palette, context);
  return false;
}

bool WorkbenchRegistration::dispatch_command_center(
    const ActionRegistry &actions, CommandCenterAction command,
    const std::function<void()> &open_palette,
    const ActionContext &context) const {
  if (command == CommandCenterAction::QuickOpen)
    return !manifest_.layout.quick_open_action.empty() &&
           actions.invoke(manifest_.layout.quick_open_action, context,
                          ActionTrigger::Click);
  if (!open_palette)
    return false;
  open_palette();
  return true;
}

void WorkbenchRegistration::open_menu(Workbench &workbench,
                                      const ActionRegistry &actions,
                                      MenuBarRequest request,
                                      const ActionContext &context) {
  if (!workbench.open_menu_bar_menu(
          request, {localize("Menu"), localize("No commands")}))
    return;
  Popup popup{workbench.quick_pick_session(), std::move(request)};
  if (popup.menu->surface == menu_bar_surface)
    popup.submenu_context = context;
  else
    popup.targets = actions.capture_actions(popup.menu->surface, context);
  popup_ = std::move(popup);
}

void WorkbenchRegistration::open_palette(Workbench &workbench,
                                         const ActionRegistry &actions,
                                         const ActionContext &context) {
  workbench.open_quick_pick(
      {localize("Run a command…"), localize("No matching commands")});
  popup_ = Popup{workbench.quick_pick_session(),
                 {},
                 actions.capture_actions("palette", context)};
}

void WorkbenchRegistration::dispatch_title(Workbench &workbench,
                                           const ActionRegistry &actions,
                                           const ActionContext &context) {
  if (auto request = workbench.take_menu_bar_request())
    open_menu(workbench, actions, std::move(*request), context);
  for (const auto command : workbench.take_command_center_actions())
    dispatch_command_center(
        actions, command, [&] { open_palette(workbench, actions, context); },
        context);
}

bool WorkbenchRegistration::present_popups(Workbench &workbench,
                                           const ActionRegistry &actions,
                                           const Frame &frame,
                                           float title_height) {
  if (settings_ && settings_->present_theme_picker(frame, title_height))
    return true;
  if (const auto context = std::exchange(*palette_request_, std::nullopt))
    open_palette(workbench, actions, *context);
  if (!popup_)
    return false;
  if (!workbench.quick_pick_open() ||
      workbench.quick_pick_session() != popup_->session) {
    popup_.reset();
    return false;
  }
  const auto &menu = popup_->menu;
  const bool collapsed_menu = menu && menu->surface == menu_bar_surface;
  const auto entries = actions.present(popup_->targets);
  std::vector<CommandContribution> items;
  std::vector<std::string> groups;
  if (collapsed_menu) {
    items.reserve(title_bar.menus.size());
    for (const auto &entry : title_bar.menus)
      items.push_back({entry.id, localize(entry.title)});
  } else {
    items.reserve(entries.size());
    if (menu)
      groups.reserve(entries.size());
    for (const auto &entry : entries) {
      const auto &action = entry.definition;
      const auto &status = entry.status;
      // Menus use category changes for separators, while the palette searches
      // real categories.
      if (menu)
        groups.push_back(std::to_string(entry.group));
      items.push_back(
          localized_command({action.id,
                             action.title,
                             menu ? groups.back() : action.category,
                             action.shortcut,
                             status.enabled,
                             action.keywords,
                             status.disabled_reason,
                             {},
                             0,
                             status.checked}));
    }
  }
  if (menu) {
    const float edge = frame_length(frame, "--space-3");
    workbench.place_view_menu(
        items, menu->anchor,
        {edge, edge,
         std::max(0.f, static_cast<float>(frame.width) - 2 * edge),
         std::max(0.f, static_cast<float>(frame.height) - 2 * edge)});
  } else {
    workbench.place_quick_pick(items, picker_limits(frame, title_height));
  }
  const auto result = workbench.take_quick_pick_result();
  if (!result)
    return true;
  // Release ownership first: accepting an action may immediately open another
  // picker.
  auto picked = std::move(*popup_);
  popup_.reset();
  if (result->dismissed())
    return true;
  if (collapsed_menu) {
    for (const auto &entry : title_bar.menus) {
      if (entry.id != result->id)
        continue;
      open_menu(workbench, actions,
                {entry.id, entry.surface, picked.menu->anchor},
                picked.submenu_context);
      break;
    }
  } else {
    const auto target =
        std::find_if(picked.targets.begin(), picked.targets.end(),
                     [&](const auto &item) { return item.id() == result->id; });
    if (target != picked.targets.end())
      actions.invoke(*target, picked.menu ? ActionTrigger::Menu
                                          : ActionTrigger::Palette);
  }
  // The palette takes over from its menu item within the frame, so that no
  // input reaches the views in between.
  return !*palette_request_ ||
         present_popups(workbench, actions, frame, title_height);
}

} // namespace rmlui_visual
