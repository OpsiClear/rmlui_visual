#pragma once

#include <rmlui_visual/ui_config.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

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

// The manifest must outlive the registration and remain unchanged. A controller
// and its action registry form one instance; the handlers capture that
// controller, not the registration.
class WorkbenchRegistration {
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
  std::string theme_label_, theme_hint_, theme_disabled_reason_;
  void open_menu(Workbench &workbench, const ActionRegistry &actions,
                 MenuBarRequest request, const ActionContext &context);

public:
  explicit WorkbenchRegistration(const WorkbenchManifest &manifest);
  WorkbenchRegistration(WorkbenchManifest &&) = delete;
  const WorkbenchManifest &manifest() const { return manifest_; }

  TitleBarContent title_bar;
  // Call before constructing Workbench. With extra host controls, combine
  // sync() with the host's states in Options::controls order and call
  // Workbench::update directly.
  void configure(Options &options) const;
  const std::vector<ControlState> &sync(const WorkbenchController &controller,
                                        const ActionRegistry &actions);
  void update(Workbench &workbench, const Frame &frame,
              const WorkbenchController &controller,
              const ActionRegistry &actions);
  float place_title(Workbench &workbench) const;
  WorkbenchInsets insets(Workbench &workbench, const Frame &frame,
                         float fallback_status_height_dp = 0) const;

  // Start with an empty ViewLayout. Callbacks attach badges and mounted content
  // or return false to omit a contribution. A filtered container also omits its
  // children. Bind application commands with actions.add(manifest.action(id),
  // ...) or add_contextual on the same registry.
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
                const ActionContext &context = {}) const;
  bool dispatch_policy(const WorkbenchController &controller,
                       const ActionRegistry &actions,
                       std::string_view label) const;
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
  // Call after host picker requests. False leaves the picker's session and
  // result to its owner.
  bool present_popups(Workbench &workbench, const ActionRegistry &actions,
                      const Frame &frame, float title_height);
};

} // namespace rmlui_visual
