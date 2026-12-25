#include "workbench_manifest_internal.hpp"

#include <rmlui_visual/design_scale.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

bool is_light(ColorThemeType type) {
  return type == ColorThemeType::Light ||
         type == ColorThemeType::HighContrastLight;
}

} // namespace

namespace workbench_manifest_internal {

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

} // namespace workbench_manifest_internal

WorkbenchRegistration::SettingsHost::SettingsHost(
    SettingsStore &store, const WorkbenchManifest &manifest)
    : store(store), theme(std::make_shared<const ColorTheme>(
                        resolve_ui_config_theme(manifest.ui))),
      workspace_values(manifest.layout.workspace_settings) {}

void WorkbenchRegistration::SettingsHost::publish() {
  if (!controller)
    return;
  auto &keys = controller->context_keys();
  if (std::exchange(published, store.revision()) != store.revision())
    publish_settings(keys, store.settings());
  keys.set(ctx_settings_open, opening || (pane && pane->is_open()));
}

SettingScope
WorkbenchRegistration::SettingsHost::scope_of(std::string_view id) const {
  return store.settings().override_value(SettingScope::Workspace, id)
             ? SettingScope::Workspace
             : SettingScope::User;
}

void WorkbenchRegistration::SettingsHost::change(std::string_view id,
                                                 const std::string &value) {
  store.set(id, value, scope_of(id));
  publish();
}

std::optional<BuiltinTheme>
WorkbenchRegistration::SettingsHost::chosen_theme() const {
  return find_builtin_color_theme(
      std::get<std::string>(store.settings().value(theme_setting)));
}

bool WorkbenchRegistration::SettingsHost::light() const {
  const auto chosen = chosen_theme();
  return is_light(chosen ? builtin_color_theme(*chosen).type : theme->type);
}

void WorkbenchRegistration::SettingsHost::toggle_light() {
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

void WorkbenchRegistration::SettingsHost::attach(Workbench &host) {
  if (std::exchange(workbench, &host) != &host)
    pane.reset();
}

void WorkbenchRegistration::SettingsHost::open() {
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

void WorkbenchRegistration::SettingsHost::perform(
    std::string_view interaction, ActionTrigger trigger,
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

void WorkbenchRegistration::SettingsHost::pick_theme() {
  picking = !workbench;
  if (!workbench)
    return;
  workbench->open_quick_pick({localize("Select Color Theme"),
                              localize("No matching color themes"),
                              QuickPickPresentation::Search});
  theme_session = workbench->quick_pick_session();
}

bool WorkbenchRegistration::SettingsHost::picking_theme() const {
  return theme_session && workbench->quick_pick_open() &&
         workbench->quick_pick_session() == *theme_session;
}

bool WorkbenchRegistration::SettingsHost::present_theme_picker(
    const Frame &frame, float title_height) {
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
    item.priority =
        themes.size() - items.size() + 1 + (item.checked ? themes.size() : 0);
  }
  workbench->place_quick_pick(
      items, workbench_manifest_internal::picker_limits(frame, title_height));
  if (const auto result = workbench->take_quick_pick_result()) {
    theme_session.reset();
    if (!result->dismissed())
      perform("theme.choose", ActionTrigger::Palette,
              [&] { change(theme_setting, result->id); });
  }
  return true;
}

void WorkbenchRegistration::use_settings(
    SettingsStore &store,
    std::function<void(std::string_view id, const SettingValue &value)>
        on_change) {
  use_settings(store, WorkbenchSettingsOptions{}, std::move(on_change));
}

void WorkbenchRegistration::use_settings(
    SettingsStore &store, WorkbenchSettingsOptions options,
    std::function<void(std::string_view id, const SettingValue &value)>
        on_change) {
  if (workbench_registered_)
    throw std::logic_error("Call use_settings() before register_workbench()");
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
  if (!options.include_language) {
    definitions.erase(
        std::remove_if(definitions.begin(), definitions.end(),
                       [](const auto &item) {
                         return item.id == language_setting;
                       }),
        definitions.end());
  }
  if (!options.exclude.empty()) {
    definitions.erase(
        std::remove_if(definitions.begin(), definitions.end(),
                       [&](const auto &item) {
                         return std::find(options.exclude.begin(),
                                          options.exclude.end(),
                                          item.id) != options.exclude.end();
                       }),
        definitions.end());
  }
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

} // namespace rmlui_visual
