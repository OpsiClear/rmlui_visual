#include "workbench_manifest_internal.hpp"

#include <rmlui_visual/ui_config_contract.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Operation = WorkbenchPolicyOperation;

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

void reject_unknown_keys(const Json &object, std::string_view path,
                         std::initializer_list<std::string_view> allowed) {
  for (const auto &item : object.items()) {
    const std::string_view key = item.key();
    bool known = false;
    for (const auto entry : allowed) {
      if (entry == key) {
        known = true;
        break;
      }
    }
    if (!known) {
      throw std::invalid_argument("Unknown " + std::string(path) + " key: " +
                                  std::string(key));
    }
  }
}

void read_policy(WorkbenchManifest &manifest, const Json &array) {
  if (!array.is_array())
    throw std::invalid_argument("policy must be an array");
  static constexpr std::array<std::string_view, 6> operations{
      "activity", "dock", "close", "toggle", "enterZen", "exitZen"};
  std::set<std::string_view> ids, labels;
  manifest.policy.reserve(array.size());
  for (const auto &item : array) {
    if (!item.is_object())
      throw std::invalid_argument("policy entry must be an object");
    reject_unknown_keys(
        item, "policy",
        {"id", "label", "operation", "area", "position", "container"});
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
  reject_unknown_keys(
      json, "layout",
      {"primaryFraction", "secondaryFraction", "panelFraction",
       "panelCollapsed", "horizontalActivityBar", "primaryContainer",
       "stackFractions", "layoutControls", "themeAction", "quickOpenAction",
       "windowWidth", "windowHeight", "breadcrumbHeight", "fitPadding",
       "hideSingleEditorTab", "compoundEditorHeader", "colorThemeAction",
       "activityBarLabels", "toolHelp", "activityActions", "compactRailAction",
       "settingsAction", "workspaceSettings", "splitEditorActions"});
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
      workbench_manifest_internal::layout_button(manifest, id);
      if (!ids.insert(id).second)
        throw std::invalid_argument("Repeated layout control: " + id);
    }
  } else {
    for (const auto &toggle : workbench_manifest_internal::toggles)
      layout.layout_controls.emplace_back(
          workbench_manifest_internal::toggle_id(manifest, toggle));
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

} // namespace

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

} // namespace rmlui_visual
