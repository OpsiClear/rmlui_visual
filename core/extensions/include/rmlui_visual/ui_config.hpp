#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/views.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class UiDeploymentMode { Native, Web, Headless, Hybrid };

struct UiThemeConfig {
    std::optional<BuiltinTheme> builtin;
    std::string path;
    ColorThemeType type = ColorThemeType::Dark;
    std::map<std::string, ThemeColor, std::less<>> inline_colors;
    ColorCustomizations customizations;
};

struct UiMenuBarMenuConfig {
    std::string id, title, surface;
};

struct UiTitleBarConfig {
    bool visible = true;
    std::string app_icon, title;
    bool command_center = true, layout_controls = true;
    std::vector<UiMenuBarMenuConfig> menus;
};

struct UiWorkbenchConfig {
    UiTitleBarConfig title_bar;
    ActivityBarPosition activity_bar_position = ActivityBarPosition::Side;
    SideBarPosition side_bar_position = SideBarPosition::Left;
    PanelPosition panel_position = PanelPosition::Bottom;
    PanelAlignment panel_alignment = PanelAlignment::FullWidth;
    std::string layout_snapshot;
};

struct UiContainerConfig {
    ContainerContribution contribution;
    std::string activity_icon;
    bool stacked = false;
};

struct UiViewConfig {
    ViewContribution contribution{};
    std::string container;
};

struct UiStatusBarItemConfig {
    std::string id, text, tooltip, command;
    int priority = 0;
    bool right_aligned = false;
    bool warning = false;
};

enum class UiPropertyKind { Text, Integer, Real, Boolean, Choice, Vector, Color, Time };
enum class UiPropertyKeyState { None, Unkeyed, Animated, Keyed };

struct UiPropertyChoiceConfig {
    std::string value, label;
};

struct UiPropertyComponentConfig {
    std::string suffix, label, draft, placeholder;
    UiPropertyKeyState key = UiPropertyKeyState::None;
};

struct UiPropertyFieldConfig {
    std::string id, label;
    UiPropertyKind kind = UiPropertyKind::Text;
    std::string draft, placeholder;
    // Encoded JSON. The empty string means the value was omitted.
    std::string value_json;
    std::optional<double> min_value, max_value;
    std::vector<UiPropertyChoiceConfig> choices;
    std::vector<UiPropertyComponentConfig> components;
    UiPropertyKeyState key = UiPropertyKeyState::None;
    bool enabled = true;
};

enum class UiViewKind { Collection, PropertyPanel, Log, Viewport3D, Custom, Table, Jobs, Viewport2D };

struct UiViewBinding {
    UiViewKind kind = UiViewKind::Custom;
    std::string title;
    std::optional<CollectionSnapshot> collection;
    std::vector<UiPropertyFieldConfig> fields;
    std::vector<std::string> lines;
    std::optional<std::string> table_binding, jobs_binding, viewport2d_binding;
};

struct UiConfig {
    int schema_version = 1;
    std::string title;
    UiDeploymentMode mode = UiDeploymentMode::Hybrid;
    UiThemeConfig theme;
    UiWorkbenchConfig workbench;
    std::vector<UiContainerConfig> containers;
    std::vector<UiViewConfig> views;
    std::vector<ActionDefinition> actions;
    std::vector<UiStatusBarItemConfig> status_bar;
    std::map<std::string, UiViewBinding, std::less<>> view_bindings;
};

struct UiConfigLoadResult {
    std::optional<UiConfig> config;
    std::string error;
    std::vector<std::string> diagnostics;
    explicit operator bool() const { return config.has_value(); }
};

UiConfigLoadResult load_ui_config_json(std::string_view json_text, const std::filesystem::path& base_dir = {});
UiConfigLoadResult load_ui_config_file(const std::filesystem::path& path);
std::string serialize_ui_config_json(const UiConfig& config);
ViewLayout build_view_layout(const UiConfig& config);
ColorTheme resolve_ui_config_theme(const UiConfig& config, std::vector<std::string>* diagnostics = nullptr);

}
