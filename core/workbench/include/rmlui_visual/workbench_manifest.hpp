#pragma once

// Shared desktop/browser UI framework manifest and registration entry point.
// Declare containers, views, commands, layout defaults and app settings here
// rather than hardcoding parallel shell chrome. Start with
// docs/NATIVE_UI_INTEGRATION.md and examples/native_starter/; see also
// docs/USING_THE_UI_FRAMEWORK.md.

#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class SettingsStore;

struct WorkbenchLayoutDefaults {
  float primary_fraction = .3f, secondary_fraction = .3f, panel_fraction = .3f;
  bool panel_collapsed = false;
  HorizontalActivityBarMode horizontal_activity_bar =
      HorizontalActivityBarMode::ExternalStrip;
  std::string primary_container;
  std::map<std::string, double, std::less<>> stack_fractions;
  std::vector<std::string> layout_controls;
  std::string theme_action, quick_open_action;
  // Optional host dimensions in logical units. Zero leaves the host's size
  // unchanged.
  int window_width = 0, window_height = 0;
  float breadcrumb_height = 0;
  double fit_padding = 0;
  bool hide_single_editor_tab = false;
  bool compound_editor_header = false;
  // Optional host command for the Color Theme picker, separate from the
  // light/dark utility toggle.
  std::string color_theme_action;
  bool activity_bar_labels = false;
  std::map<std::string, std::string, std::less<>> tool_help{};
  std::string compact_rail_action{};
  // Container IDs and the actions that a click on their activity icons is
  // reported as.
  std::map<std::string, std::string, std::less<>> activity_actions{};
  // The command that opens the Settings panel. The registration binds it.
  std::string settings_action{};
  // Offers a workspace value beside the user's for each setting.
  bool workspace_settings = false;
};

enum class WorkbenchPolicyOperation {
  Activity,
  Dock,
  Close,
  Toggle,
  EnterZen,
  ExitZen
};

struct WorkbenchPolicyCommand {
  std::string id, label;
  WorkbenchPolicyOperation operation;
  ViewArea area{};
  std::string container;
  ActivityBarPosition position{};
};

struct WorkbenchManifest {
  UiConfig ui;
  WorkbenchLayoutDefaults layout;
  std::vector<WorkbenchPolicyCommand> policy;

  const ActionDefinition &action(std::string_view id) const;
  ViewPaneDescriptor view(std::string_view id) const;

  // UiConfig alone does not distinguish an omitted icon from a requested
  // fallback glyph.
  std::vector<std::string> activity_destinations;
};

struct WorkbenchManifestLoadResult {
  std::optional<WorkbenchManifest> manifest;
  std::string error;
  std::vector<std::string> diagnostics;
  explicit operator bool() const { return manifest.has_value(); }
};

// The shared document contains a required UiConfig under "ui", optional
// "layout" defaults and "policy" commands. Other top-level properties belong to
// the application.
WorkbenchManifestLoadResult
load_workbench_manifest_json(std::string_view text,
                             const std::filesystem::path &base_dir = {});
WorkbenchManifestLoadResult
load_workbench_manifest_file(const std::filesystem::path &path);

struct WorkbenchSettingsOptions {
  bool include_language = true;
  std::vector<std::string> exclude;
};

// The manifest must outlive the registration and remain unchanged. A controller
// and its action registry form one instance; the handlers capture that
// controller, not the registration.
class WorkbenchRegistration {
  struct SettingsHost;
  struct Shortcut {
    int key, modifiers;
    std::string_view id;
  };
  struct Popup {
    std::uint64_t session;
    std::optional<MenuBarRequest> menu;
    std::vector<ActionTarget> targets;
    ActionContext submenu_context;
  };
  const WorkbenchManifest &manifest_;
  std::optional<Popup> popup_;
  std::vector<Shortcut> shortcuts_;
  std::vector<ViewArea> control_areas_;
  std::vector<ControlState> controls_;
  std::vector<std::string_view> control_titles_;
  std::uint64_t language_ = 0;
  std::string utility_label_, utility_hint_, utility_disabled_reason_;
  // The Settings command's chord when the manifest gives it none.
  std::string_view default_settings_shortcut_;
  // Shared with the handlers of the commands that change settings.
  std::shared_ptr<SettingsHost> settings_;
  // Where the Command Palette command ran, until present_popups() opens it.
  std::shared_ptr<std::optional<ActionContext>> palette_request_ =
      std::make_shared<std::optional<ActionContext>>();
  mutable bool workbench_registered_ = false;
  // The command at the bottom of the rail: Settings, or else light/dark.
  const std::string &utility_action() const;
  void name_controls();
  void bind_settings(WorkbenchController &controller,
                     ActionRegistry &actions) const;
  void open_menu(Workbench &workbench, const ActionRegistry &actions,
                 MenuBarRequest request, const ActionContext &context);

public:
  explicit WorkbenchRegistration(const WorkbenchManifest &manifest);
  WorkbenchRegistration(WorkbenchManifest &&) = delete;
  const WorkbenchManifest &manifest() const { return manifest_; }

  // Gives the workbench its Settings panel. Defines the framework's settings
  // and the manifest's own in the store, which must outlive the registration
  // and the action registry. on_change gets every setting once now, and later
  // each one whose value changes. It must stay valid as long as the store.
  // Call this once, before register_workbench(), which then binds
  // settingsAction, themeAction, colorThemeAction and compactRailAction.
  void use_settings(
      SettingsStore &store,
      std::function<void(std::string_view id, const SettingValue &value)>
          on_change = {});
  void use_settings(
      SettingsStore &store, WorkbenchSettingsOptions options,
      std::function<void(std::string_view id, const SettingValue &value)>
          on_change = {});
  // Puts the settings into effect and publishes their context keys. Call it
  // each frame before update(), with a new Frame that holds the window's own
  // scale and the system's reduced motion, since the settings are combined with
  // both in place. Does nothing without a store.
  void apply_settings(Workbench &workbench, Frame &frame,
                      WorkbenchController &controller);
  // For a host that routes input itself instead of using GlfwInput. True while
  // the Settings panel is open, which then owns every event.
  bool input(const QuickPickInput &input);
  // Whether the open Quick Pick is the one of colorThemeAction.
  bool picking_color_theme() const;

  // English here; place_title() shows it in the selected language.
  TitleBarContent title_bar;
  // Call before constructing Workbench. With extra host controls, pass them
  // to update(..., extra_controls) in Options::controls order so the
  // registration-managed Settings panel stays active.
  void configure(Options &options) const;
  const std::vector<ControlState> &sync(const WorkbenchController &controller,
                                        const ActionRegistry &actions);
  void update(Workbench &workbench, const Frame &frame,
              WorkbenchController &controller, const ActionRegistry &actions);
  void update(Workbench &workbench, const Frame &frame,
              WorkbenchController &controller, const ActionRegistry &actions,
              const std::vector<ControlState> &extra_controls);
  float place_title(Workbench &workbench) const;
  WorkbenchInsets insets(Workbench &workbench, const Frame &frame,
                         float fallback_status_height_dp = 0) const;

  // Start with an empty ViewLayout. Callbacks attach badges and mounted content
  // or return false to omit a contribution. A filtered container also omits its
  // children. Bind application commands with actions.add(manifest.action(id),
  // ...) or add_contextual on the same registry. A menu with the surface
  // "menubar.help" also gets the Command Palette, below the application's
  // items, unless the manifest declares workbench.action.showCommands.
  void register_workbench(
      WorkbenchController &controller, ActionRegistry &actions,
      const std::function<bool(ContainerDescriptor &)> &include = {}) const;
  // Registers listed members in manifest order, then unlisted contributions. A
  // named stack can be presented in reverse order. Saved layout takes
  // precedence over manifest defaults.
  void
  register_views(WorkbenchController &controller,
                 const std::function<bool(ViewPaneDescriptor &)> &include = {},
                 std::string_view reverse_stack = {}) const;

  // Dispatch an action ID, or a host's optional transition label. A checked
  // activity choice still runs but reports false when it leaves the configured
  // position unchanged.
  bool dispatch(const WorkbenchController &controller,
                const ActionRegistry &actions, std::string_view id,
                const ActionContext &context = {},
                ActionTrigger trigger = ActionTrigger::Program) const;
  bool dispatch_policy(const WorkbenchController &controller,
                       const ActionRegistry &actions, std::string_view label,
                       ActionTrigger trigger = ActionTrigger::Program) const;
  // Call on key press using the GLFW key and modifier values. Returns true when
  // consumed.
  bool dispatch_shortcut(const ActionRegistry &actions, int key, int mods,
                         const std::function<void()> &open_palette = {},
                         const ActionContext &context = {}) const;
  bool dispatch_command_center(const ActionRegistry &actions,
                               CommandCenterAction command,
                               const std::function<void()> &open_palette = {},
                               const ActionContext &context = {}) const;

  // Dispatch title-bar requests after placement. Menu and palette targets
  // retain the context and binding captured at opening, even if a different
  // action later reuses the same ID.
  void open_palette(Workbench &workbench, const ActionRegistry &actions,
                    const ActionContext &context = {});
  void dispatch_title(Workbench &workbench, const ActionRegistry &actions,
                      const ActionContext &context = {});
  // Call after host picker requests. Also shows the color theme picker, and
  // opens the palette for its command. False leaves the picker's session and
  // result to its owner.
  bool present_popups(Workbench &workbench, const ActionRegistry &actions,
                      const Frame &frame, float title_height);
};

} // namespace rmlui_visual
