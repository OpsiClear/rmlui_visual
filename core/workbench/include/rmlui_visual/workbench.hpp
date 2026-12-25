#pragma once

// Public desktop UI framework entry point. Applications using rmlui_visual must
// build their UI on the framework's shell, controls, collections, settings,
// localization, design tokens and viewports rather than custom chrome or forked
// widgets. Start with docs/NATIVE_UI_INTEGRATION.md and examples/native_starter/;
// see also docs/USING_THE_UI_FRAMEWORK.md, specs/feature_ownership.json and
// tools/contracts/check_ui_ownership.py --host.

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/activity_bar.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/contrast.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/editor_tabs.hpp>
#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/render_backend.hpp>
#include <rmlui_visual/status_bar.hpp>
#include <rmlui_visual/view_header.hpp>
#include <rmlui_visual/views.hpp>
#include <rmlui_visual/widgets.hpp>
#include <string>
#include <string_view>
#include <vector>

struct GLFWwindow;
namespace Rml {
class Context;
}

namespace rmlui_visual {

struct WorkbenchLayout;

enum class Section { Activity, Utility, Toolbar };
enum class FocusOrigin { Pointer, Keyboard };
inline constexpr auto toolbar_overflow_id = "workbench-toolbar-more";
inline constexpr auto toolbar_title_id = "workbench-toolbar-title";
inline constexpr auto command_center_mount = "command-center";
inline constexpr float command_center_min_width = 104;

enum class CommandCenterAction { QuickOpen, CommandPalette };

struct CommandCenterLabels {
  std::string_view quick_open, compact_search, command_palette, commands;
};

std::string command_center_control(CommandCenterAction action);

// Custom draws the title bar in place of the native caption on Windows. Other
// platforms keep the native caption.
enum class TitleBar { Native, Custom };
inline constexpr auto title_bar_id = "workbench-title-bar";
inline constexpr auto window_minimize_id = "workbench-window-minimize";
inline constexpr auto window_maximize_id = "workbench-window-maximize";
inline constexpr auto window_close_id = "workbench-window-close";

// The surface of the collapsed menu bar's request. Its menu lists the top-level
// menus.
inline constexpr auto menu_bar_surface = "menubar";
inline constexpr auto application_menu_id = "workbench-application-menu";

// A top-level menu of the menu bar. The surface names the ActionRegistry
// surface the host lists in it, such as "menubar.file".
struct MenuBarMenu {
  std::string id, title, surface;
};

struct TitleBarContent {
  std::string app_icon; // a glyph or "$(name)"; empty draws nothing
  CommandCenterLabels labels;
  bool quick_open_enabled = true, palette_enabled = true;
  // IDs of registered controls, drawn as icon buttons with their glyphs, labels
  // and enabled and selected states, and reported by take_commands(). Their
  // visibility in their own section does not apply here.
  std::vector<std::string> layout_controls;
  // The menu bar's titles, after the app icon. When they leave the command
  // center less than its minimum width, they collapse into one $(menu) title.
  std::vector<MenuBarMenu> menus;
  bool command_center_visible = true;
  double height_dp =
      0; // Positive overrides the theme height, before text scaling and zoom.
};

// The menu the user opened, in logical coordinates. The anchor is its title.
// The host opens it with open_menu_bar_menu(), then calls
// place_view_menu(items, anchor, limits) each frame. The collapsed title's
// request has an empty menu and the surface menu_bar_surface.
struct MenuBarRequest {
  std::string menu, surface;
  Rect anchor;
  bool keyboard = false; // opened by Down, Enter or Space, or by Left or Right
                         // from an open menu
};

// The element ID of a layout control's button in the title bar.
std::string title_bar_control(std::string_view control);
// The element ID of a menu's title in the menu bar.
std::string menu_bar_title(std::string_view menu);

struct Control {
  std::string id;
  Section section = Section::Toolbar;
  unsigned group = 0;
  std::string glyph;
  unsigned required_since = 1;
  unsigned overflow_priority = 0;
  // Utilities also accept a plain Toggle. Toolbar choices select the first
  // visible selection in each group.
  ToolbarPresentation toolbar;
};

// Material names the wide pane, opposite the narrow dock. A top dock rotates
// the bottom glyph.
constexpr const char *dock_glyph(PanelPosition edge) {
  return edge == PanelPosition::Left    ? "$(dock_to_right)"
         : edge == PanelPosition::Right ? "$(dock_to_left)"
                                        : "$(dock_to_bottom)";
}

struct ControlState {
  std::string_view label;
  bool enabled = true;
  bool selected = false;
  bool visible = true;
  // Section::Activity: set for destinations outside the primary side bar, as in
  // ActivityItem.
  std::optional<bool> expanded{};
  // Compact toolbar: an optional short caption for the selected mode, without
  // its accelerator.
  std::string_view active_label{};
  std::string_view help{};
  // In the title bar only, show the dock's current edge instead of the
  // registered glyph.
  std::optional<PanelPosition> title_dock{};
};

struct ViewDropZone {
  std::string container;
  Rect bounds;
  std::optional<ViewArea> home_area;
};

struct Input {
  float x = 0, y = 0, wheel = 0;
  bool down = false, up = false, tab = false, enter = false, space = false;
  bool shift = false, ctrl = false;
  CollectionNavigation collection_navigation = CollectionNavigation::None;
  bool context_click = false, context_key = false;
  bool cancel_view_drag = false;
  bool middle_down = false, middle_up = false;
  bool escape = false;
  // Real window coordinates on release, not the outside sentinel used for
  // hover/blur.
  bool outside_editor_drop = false;
};

struct QuickPickInput {
  Input pointer;
  std::u32string_view text;
  std::vector<QuickPickKey> keys;
  bool alt = false;
};

struct Frame {
  int width = 1, height = 1;
  float scale = 1, framebuffer_scale = 1;
  bool light = false, blocked = false;
  std::uint64_t icon_revision = 0;
  std::optional<ContrastColors> contrast;
  WorkbenchAppearance appearance;
  // A configured title or status bar height in logical window coordinates.
  float bar_height(double height_dp) const;
};

struct FontFace {
  const unsigned char *data;
  std::size_t size;
  std::string family;
  bool fallback = false, bold = false;
};

using Color = std::array<std::uint8_t, 4>;

struct IconVertex {
  float x, y, u, v;
  Color premultiplied;
};

struct IconMesh {
  std::vector<IconVertex> vertices;
  std::vector<int> triangles;
  int texture_width = 0, texture_height = 0;
  std::vector<unsigned char> premultiplied_rgba;
};

using IconBuilder =
    std::function<IconMesh(std::string_view, float width, float height, Color)>;

struct DocumentFiles {
  std::filesystem::path markup, stylesheet;
  unsigned latest_schema = 1;
  std::function<std::string(std::string)> resolve_stylesheet;
};

struct ToolHelp {
  std::string description, shortcut;
};

struct Options {
  std::vector<Control> controls;
  std::vector<FontFace> fonts;
  IconBuilder build_icon;
  std::string icon_element = "workbench-icon";
  std::optional<DocumentFiles> document;
  float activity_tooltip_gap = 8, toolbar_tooltip_gap = 6;
  int activity_tooltip_delay_ms = 0;
  int tooltip_delay_ms = 0;
  bool render_drop_indicator = true;
  // Receives the errors and warnings that RmlUi logs outside the workbench's
  // own document loading, including the load diagnostics of the host's content
  // documents and a Debug RmlUi's asserts. It can run inside ~Workbench, so
  // whatever it captures must outlive the workbench. Without it the messages go
  // to RmlUi's default log, which is the debugger output on Windows and stderr
  // elsewhere, and an assert is logged as text instead of opening a dialog.
  std::function<void(std::string_view message)> log;
  // The workbench subclasses the GLFW window for TitleBar::Custom on Windows
  // until it is destroyed.
  TitleBar title_bar = TitleBar::Native;
  // Optional take_commands() routes for a secondary click or the keyboard
  // context key. The toolbar route also covers the title bar's layout controls
  // and command center.
  std::string toolbar_context_command, status_context_command;
  // Compose breadcrumbs and non-floating action bars in adjoining slots of an
  // editor header.
  bool compound_editor_header = false;
  // Show destination titles below their icons on the non-compact side rail.
  bool activity_bar_labels = false;
  // Defaults keyed by the command or activity destination, not by the mount.
  // The displayed name stays the control's live, localized label.
  std::map<std::string, ToolHelp, std::less<>> tool_help{};
};

// The OpenGL constructor needs the window's OpenGL context current during
// creation, rendering and destruction. Another backend states its own
// requirements. One workbench may own the RmlUi runtime at a time. The host
// keeps each FontFace's bytes alive through destruction.
class Workbench {
  struct Impl;
  std::unique_ptr<Impl> impl_;
  friend class ViewStack;
  friend class WorkbenchController;
  friend class GlfwInput;
  friend class MountedPane;
  Rect snap_bounds(Rect bounds) const;
  std::vector<SashDescriptor> snap_docks(WorkbenchLayout &geometry,
                                         const ViewLayout &views);
  void set_editor_presentation(std::string_view mount, const Rect &body,
                               bool active, bool dim_inactive);
  bool focus_editor_header();
  void start(std::unique_ptr<RenderBackend> backend);
  void set_view_sash_state(std::string_view mount,
                           std::optional<std::size_t> hovered,
                           std::optional<std::size_t> active);

public:
  Workbench(GLFWwindow *window, Options options);
  Workbench(GLFWwindow *window, Options options,
            std::unique_ptr<RenderBackend> backend);
  ~Workbench();
  Workbench(const Workbench &) = delete;
  Workbench &operator=(const Workbench &) = delete;

  // States follow the registered control order. Labels are copied on update.
  void update(const Frame &frame, const std::vector<ControlState> &states);
  void input(const Input &input, const ViewLayout *views = nullptr);
  std::vector<std::string> take_commands();

  // Null returns to the built-in themes, where Frame::light picks Light 2026 or
  // Dark 2026.
  void set_color_theme(std::shared_ptr<const ColorTheme> theme);
  // The equivalent of VS Code's workbench.colorCustomizations; replaces the
  // previous set.
  void set_color_customizations(ColorCustomizations colors);
  // The active theme's resolved color for a registered ID; nullopt for an
  // unknown ID or no color.
  std::optional<ThemeColor> theme_color(std::string_view id) const;
  // Metric tokens and the active theme's --vscode-* variables, followed by the
  // rule that draws "$(name)" icon glyphs
  // (.icon) and centers a button.has-icon's glyph, for hosts' own documents.
  // Put it first in a content document and replace it when it changes, so the
  // document's glyphs and colors follow the theme.
  const std::string &theme_stylesheet() const;
  // The active theme's type, which the workbench document's body names with VS
  // Code's class: vs, vs-dark, hc-black or hc-light. A host puts the same class
  // on its own documents' bodies, so their sheets can scope rules by it.
  ColorThemeType theme_type() const;
  // The active theme's display name, including system contrast overrides. Valid
  // until the theme changes.
  std::string_view theme_label() const;

  // Thickness along each axis after set_activity_position(), zero on the other
  // axis.
  float rail_width() const;
  float rail_height() const;
  void set_activity_compact(bool compact);
  bool activity_focused() const;
  // As with registered activity controls, only the first visible selected
  // primary item is active.
  void set_activity(const std::vector<ActivityItem> &items);
  void set_activity_position(ActivityBarPosition position,
                             SideBarPosition sidebar = SideBarPosition::Left);
  void place_rail(float x, float y, float height);
  void place_rail(const Rect &bounds);
  // A nonempty overflow label enables a single row. Overflow activation is
  // reported by take_commands() with toolbar_overflow_id.
  float place_toolbar(float x, float y, float width,
                      std::string_view title = {},
                      std::string_view overflow_label = {},
                      bool overflow_actions = false);
  const std::vector<std::string> &toolbar_overflow() const;
  void set_toolbar_visible(bool visible);
  // A square icon button's side in logical pixels at the current density, text
  // size and UI zoom. Includes the current appearance and Frame::scale, not
  // framebuffer scale.
  float control_size() const;
  // Height of one view title or tab row in logical pixels, before any host
  // height limit.
  float view_header_height() const;
  // The slot is the available part of the host's top bar. The bar's bottom
  // edge also marks the top of the tooltip area.
  Rect place_command_center(const Rect &slot, const CommandCenterLabels &labels,
                            bool quick_open_enabled = true,
                            bool palette_enabled = true);
  std::vector<CommandCenterAction> take_command_center_actions();
  // Lays out the title bar across the top of the window and returns its height
  // in logical pixels. With TitleBar::Native it draws the same bar inside the
  // client area without window controls. The command center takes the bar's
  // center, and translate names the window controls.
  float place_title_bar(
      const TitleBarContent &content,
      const std::function<std::string(std::string_view)> &translate = {});
  // A click on a menu title, Down, Enter or Space on a focused title, and Left
  // or Right in an open menu request a menu.
  std::optional<MenuBarRequest> take_menu_bar_request();
  // Opens a request's menu as a Menu Quick Pick that belongs to the menu bar:
  // it opens at the left edge of the shown title, which draws open, starts with
  // keyboard selection for a keyboard request, gives way to the adjacent menu
  // on Left and Right and to another title's menu under the pointer, and
  // returns focus to the title on Escape. The request may name any menu of the
  // bar, so the collapsed title can open the menu chosen in it. Returns false
  // and opens nothing when the bar no longer has the request's menu and
  // surface.
  bool open_menu_bar_menu(const MenuBarRequest &request,
                          QuickPickPrompt prompt);
  // Alt alone: focuses the first menu title and remembers the focus to return
  // to when the bar is left by Escape, Alt again or a closed menu. GlfwInput
  // calls it on the release of an Alt pressed alone.
  bool focus_menu_bar();
  bool menu_bar_focused() const;
  // True once after the bar was left with no workbench control to return to.
  // Restore the host's own focus from before focus_menu_bar(). GlfwInput
  // restores its content context's focus.
  bool take_menu_bar_return();
  // Status items carry captured targets. Hosts validate them before dispatch.
  void place_status_bar(const Rect &slot, const StatusBarSnapshot &);
  std::vector<StatusInvocation> take_status_actions();
  bool focus_status_bar();
  bool focus_status_bar(FocusOrigin origin);
  bool status_bar_focused() const;
  // Positions the shared container header in the host's logical coordinates.
  // The returned height leaves room to mount the selected application view.
  // Items marked menu_entry show in a menu popup under the selected Menu item.
  // The area picks the part's colors.
  float place_view_header(const std::vector<ViewHeaderItem> &items, float x,
                          float y, float width, float maximum_height = 0,
                          std::string_view mount = {}, bool compact = false,
                          std::optional<ViewArea> area = std::nullopt);
  void hide_view_header(std::string_view mount = {});
  Rect view_header_bounds(std::string_view mount = {}) const;
  std::vector<std::string> take_view_commands(std::string_view mount = {});
  // Opens a header's overflow as a menu under its More button: the tabs that do
  // not fit, the selected one checked, then the actions that do not fit. A
  // choice arrives from take_view_commands() as the item's own ID. Returns
  // false when the Quick Pick is in use or nothing is omitted.
  bool open_view_header_overflow(std::string_view mount = {});
  std::vector<EditorTabGesture> take_editor_tab_gestures();
  bool editor_header_focused() const;
  // With a focused tab, select its neighbor, or move it within/across groups
  // when move is true.
  bool editor_tab_key(CollectionNavigation direction, bool move);
  void place_view_sashes(std::string_view mount,
                         const std::vector<Rect> &sashes);
  bool focus_view_header(std::string_view mount = {});
  bool focus_view_header(std::string_view mount, FocusOrigin origin);
  bool view_header_focused(std::string_view mount = {}) const;
  void set_view_drop_zones(std::vector<ViewDropZone> zones);
  void set_container_drop_zones(std::vector<ContainerDropZone> zones);
  void set_editor_drop_zones(std::vector<EditorDropZone> zones);
  bool view_drag_active() const;
  bool editor_drag_active() const;
  Rect view_drop_indicator() const;
  std::optional<ViewPlacement> take_view_placement();
  std::optional<ContainerPlacement> take_container_placement();
  bool focus_view_tab(std::string_view view);
  bool focus_view_tab(std::string_view view, FocusOrigin origin);
  // The view represented by the focused tab or stack section, even when
  // inactive. Empty for editor tabs and actions.
  std::string_view focused_view_tab() const;

  // Interactive sashes (for region splitters and N-way editor grids).
  void place_sashes(std::string_view mount,
                    const std::vector<SashDescriptor> &sashes);
  std::vector<SashDelta> take_sash_deltas();
  bool sash_active() const;
  SashCursor sash_cursor() const;

  // Breadcrumbs, overlays, and action bars.
  float place_breadcrumbs(std::string_view mount, const Rect &slot,
                          const std::vector<BreadcrumbItem> &items);
  void hide_breadcrumbs(std::string_view mount);
  std::optional<std::string> take_breadcrumb_activation(std::string_view mount);
  Rect place_overlay(const OverlayWidgetSpec &spec, const Rect &viewport);
  void hide_overlay(std::string_view id);
  bool overlay_contains(float x, float y) const;
  std::optional<OverlayEvent> take_overlay_event();
  float place_action_bar(std::string_view mount, const Rect &slot,
                         const std::vector<ActionBarItem> &items,
                         bool floating = false, bool align_right = false);
  void hide_action_bar(std::string_view mount);
  std::vector<std::string> take_action_bar_commands(std::string_view mount);
  // Use a stable mount ID for each independently visible collection.
  // The owning overload reuses an immutable snapshot until the provider
  // replaces it. The area picks the background the list paints, as VS Code's
  // parts do beneath their lists: the side bar's when it is empty.
  void place_collection(const CollectionSnapshot &, const Rect &,
                        std::string_view mount = {},
                        std::optional<ViewArea> area = {});
  void place_collection(std::shared_ptr<const CollectionSnapshot>, const Rect &,
                        std::string_view mount = {},
                        std::optional<ViewArea> area = {});
  void hide_collection(std::string_view mount = {});
  // Hides mounts omitted since the last update(). Their state survives hiding.
  void finish_collections();
  Rect collection_bounds(std::string_view mount = {}) const;
  CollectionViewport collection_viewport(std::string_view mount = {}) const;
  std::string_view collection_selection(std::string_view mount = {}) const;
  // Hosts with native selection authority can apply an ID or clear the
  // selection.
  bool select_collection_row(std::string_view row, std::string_view mount = {},
                             bool reveal = false);
  // Scrolls to a row and leaves the selection and the focus where they are.
  bool reveal_collection_row(std::string_view row, std::string_view mount = {});
  // Returns an explicit pointer or keyboard activation for the current
  // snapshot.
  std::optional<std::string>
  take_collection_activation(std::string_view mount = {});
  // Tree disclosure and modifier-aware selection are reported to the provider.
  std::optional<CollectionInteraction>
  take_collection_interaction(std::string_view mount);
  // Queries the current native selection only for rendered rows, during this
  // call.
  void select_collection_rows(std::string_view primary,
                              const std::function<bool(std::string_view)> &,
                              std::string_view mount);
  bool focus_collection(std::string_view mount = {});
  bool focus_collection(std::string_view mount, FocusOrigin origin);
  bool collection_focused() const;
  bool collection_focused(std::string_view mount) const;
  // Quick Pick owns input while open. Render it in the host's popup layer.
  // Vertically center the measured picker inside its limits. Anchored menus
  // keep their own placement.
  void set_quick_pick_centered(bool centered);
  void open_quick_pick(QuickPickPrompt prompt);
  void update_quick_pick(QuickPickPrompt, const QuickPickHeader &,
                         std::optional<std::string_view> query = {});
  bool quick_pick_open() const;
  // A Quick Pick, or a pane that covers the window such as Settings, owns all
  // input. A host that routes input itself sends none to its content.
  bool modal_open() const;
  // Each picker or menu that opens in the Quick Pick starts a new session. An
  // owner keeps the session it opened and compares it to tell whether the open
  // Quick Pick is still its own.
  std::uint64_t quick_pick_session() const;
  std::string_view quick_pick_query() const;
  void close_quick_pick();
  // Limits are in logical coordinates. Returns the actual popup height.
  float place_quick_pick(const std::vector<CommandContribution> &items,
                         const Rect &limits);
  // A menu uses the same input session as Quick Pick. The limits enclose
  // the entire menu, and the returned rectangle is its popup hit area.
  Rect place_view_menu(const std::vector<CommandContribution> &items,
                       const Rect &anchor, const Rect &limits);
  void input_quick_pick(const QuickPickInput &input);
  std::optional<QuickPickResult>
  take_quick_pick_result(bool keep_open = false, bool keep_on_dismiss = false);
  // An empty ID returns the search field. Other IDs refer to visible rows.
  Rect quick_pick_bounds(std::string_view id = {},
                         QuickPickPart part = QuickPickPart::Row) const;
  std::optional<Rect> quick_pick_caret() const;
  void render_quick_pick(int framebuffer_width, int framebuffer_height);
  Rect bounds(std::string_view id) const;
  bool contains(float x, float y) const;
  // Explicit focus requests are keyboard/assistive navigation. Pass
  // focus_origin() for transfers and returns. Hosts consuming a press or
  // shortcut themselves can report it here.
  FocusOrigin focus_origin() const;
  void set_focus_origin(FocusOrigin origin);
  bool focus_section(Section section);
  bool focus_section(Section section, FocusOrigin origin);
  bool toolbar_focused() const;
  bool focus_control(std::string_view id);
  bool focus_control(std::string_view id, FocusOrigin origin);
  std::string_view focused_control() const;
  void clear_focus();
  bool keyboard_active() const;
  // keyboard_active(), or the same of a mounted pane, such as a table.
  bool holds_keyboard() const;

  // Host controls use IDs starting with "host/". Host requests run on the
  // UI thread and must recheck the current view and command availability.
  // A host modal takes precedence. Otherwise an open Quick Pick replaces the
  // underlying controls.
  bool accessibility_observed() const;
  // Adds the workbench to a host snapshot, even without a connected assistive
  // technology client.
  void describe_accessibility(AccessibilityFrame &host) const;
  void publish_accessibility(AccessibilityFrame host = {});
  std::vector<AccessibilityRequest> take_accessibility_requests();
  // Has a screen reader say the text when it is next idle, for a change that
  // focus does not show. The next published frame carries it, also under a
  // modal. The same text is said again each time, and an empty one is ignored.
  void announce(std::string text);

  bool reload();
  const std::string &error() const;
  unsigned generation() const;
  // Seconds until the workbench's RmlUi context needs another update, for
  // animations and caret blink. Infinity when it needs none. The delay is
  // measured from the last update, made by update(), place_*(), an input call
  // or render(), not from this call, so read it after the frame's updates. An
  // open Quick Pick counts too, and the host keeps placing it each frame while
  // it is open. Workbench-mounted panes count, not host content contexts.
  double next_update_delay() const;
  // Updates the workbench context first, so a change made after the frame's
  // placements, such as the row classes that select_collection_rows() sets, is
  // drawn in this frame. render_quick_pick() does the same for the Quick Pick.
  // Draws mounted panes and chrome over the existing framebuffer without
  // clearing host content.
  void render(int framebuffer_width, int framebuffer_height);
  // Clear and render a host context and the workbench with the same renderer.
  // Reserve transparent host regions for the workbench chrome. When the
  // frame is blocked, host content renders last so its modal can cover it.
  void render(int framebuffer_width, int framebuffer_height,
              Rml::Context &content);
};

} // namespace rmlui_visual
