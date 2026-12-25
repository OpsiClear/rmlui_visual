#pragma once

#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/framework_settings.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/settings.hpp>
#include <rmlui_visual/settings_pane.hpp>
#include <rmlui_visual/workbench_manifest.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

namespace workbench_manifest_internal {

inline constexpr auto view_menu_surface = "menubar.view";
inline constexpr auto help_menu_surface = "menubar.help";
inline constexpr auto palette_command = "workbench.action.showCommands";
inline constexpr auto palette_shortcut = "Ctrl+Shift+P";
inline constexpr auto settings_shortcut = "Ctrl+,";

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
inline constexpr AreaToggle toggles[]{
    {ViewArea::PrimarySideBar, "workbench.action.toggleSidebarVisibility",
     message("Toggle Primary Side Bar"), "Ctrl+B", 0},
    {ViewArea::Panel, "workbench.action.togglePanel", message("Toggle Panel"),
     "Ctrl+J", 2},
    {ViewArea::SecondarySideBar, "workbench.action.toggleAuxiliaryBar",
     message("Toggle Secondary Side Bar"), "Ctrl+Alt+B", 1},
};

const WorkbenchPolicyCommand *policy_command(const WorkbenchManifest &manifest,
                                             std::string_view id);
std::string_view toggle_id(const WorkbenchManifest &manifest,
                           const AreaToggle &fallback);
bool use_default_toggle(const WorkbenchManifest &manifest,
                        const AreaToggle &toggle);
const AreaToggle &layout_button(const WorkbenchManifest &manifest,
                                std::string_view id);

float frame_length(const Frame &frame, std::string_view token);
Rect picker_limits(const Frame &frame, float title_height);

} // namespace workbench_manifest_internal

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

  SettingsHost(SettingsStore &store, const WorkbenchManifest &manifest);
  void publish();
  // A command changes what the user sees, so it follows a workspace value.
  SettingScope scope_of(std::string_view id) const;
  void change(std::string_view id, const std::string &value);
  std::optional<BuiltinTheme> chosen_theme() const;
  bool light() const;
  // Returns to the last theme of the other mode, or else to that mode's
  // default. The manifest's own theme leaves the setting unmodified.
  void toggle_light();
  void attach(Workbench &host);
  void open();
  void perform(std::string_view interaction, ActionTrigger trigger,
               const std::function<void()> &change);
  void pick_theme();
  bool picking_theme() const;
  bool present_theme_picker(const Frame &frame, float title_height);
};

} // namespace rmlui_visual
