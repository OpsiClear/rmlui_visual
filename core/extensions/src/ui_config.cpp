#include <rmlui_visual/ui_config.hpp>

#include "setting_rows.hpp"
#include <rmlui_visual/color_theme_loader.hpp>
#include <rmlui_visual/detail/ui_config_json.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/ui_config_contract.hpp>

#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;

inline constexpr const auto& modes = contract::deployment_modes;
inline constexpr const auto& builtins = contract::builtin_themes;
inline constexpr const auto& theme_types = contract::theme_types;
inline constexpr const auto& activity_positions = contract::activity_bar_positions;
inline constexpr const auto& side_positions = contract::side_bar_positions;
inline constexpr const auto& panel_positions = contract::panel_positions;
inline constexpr const auto& panel_alignments = contract::panel_alignments;
inline constexpr const auto& view_areas = contract::view_areas;
inline constexpr const auto& view_kinds = contract::view_kinds;
inline constexpr const auto& collection_states = contract::collection_states;
inline constexpr std::array<std::string_view, 3> collection_row_layouts = {"Inline", "Stacked", "Wrapped"};
inline constexpr const auto& property_kinds = contract::property_kinds;
inline constexpr const auto& key_states = contract::property_key_states;

template<class Enum, std::size_t N>
Enum read_enum(const Json& value, const char* key, const std::array<std::string_view, N>& names) {
    const auto name = value.get<std::string>();
    for (std::size_t i = 0; i < N; ++i)
        if (names[i] == name) return static_cast<Enum>(i);
    throw std::invalid_argument(std::string(key) + " has an unknown value: " + name);
}

template<class Enum, std::size_t N>
Enum optional_enum(const Json& object, const char* key, const std::array<std::string_view, N>& names, Enum fallback) {
    const auto value = object.find(key);
    return value == object.end() ? fallback : read_enum<Enum>(*value, key, names);
}

template<class Enum, std::size_t N>
std::string_view enum_name(Enum value, const std::array<std::string_view, N>& names) {
    const auto index = static_cast<std::size_t>(value);
    if (index >= N) throw std::invalid_argument("Invalid UI config enum value.");
    return names[index];
}

const Json& require_object(const Json& value, const char* name) {
    if (!value.is_object()) throw std::invalid_argument(std::string(name) + " must be an object.");
    return value;
}

const Json& optional_object(const Json& object, const char* key) {
    static const auto empty = Json::object();
    const auto found = object.find(key);
    return found == object.end() ? empty : require_object(*found, key);
}

std::string string_or_empty(const Json& object, const char* key) {
    return object.value(key, std::string{});
}

void warn_unknown_keys(const Json& object, std::string_view path,
    std::initializer_list<std::string_view> allowed, std::vector<std::string>& diagnostics) {
    if (!object.is_object()) return;
    for (const auto& item : object.items()) {
        const std::string_view key = item.key();
        bool known = false;
        for (const auto entry : allowed) {
            if (entry == key) { known = true; break; }
        }
        if (!known) {
            diagnostics.push_back(std::string(path) + "." + std::string(key) + " is an unknown field.");
        }
    }
}

void check_activity_icon(std::string_view container_id, std::string_view icon,
    std::vector<std::string>& diagnostics) {
    if (icon.empty()) return;
    const std::string path = "contributions.containers[" + std::string(container_id) + "].activityIcon";
    if (icon.size() >= 3 && icon.substr(0, 2) == "$(" && icon.back() == ')') {
        const std::string_view inner = icon.substr(2, icon.size() - 3);
        diagnostics.push_back(path + " must use a bare Material Symbol name (e.g. \"" +
            std::string(inner) + "\"), not \"" + std::string(icon) + "\".");
        return;
    }
    if (!icon_codepoint(icon)) {
        diagnostics.push_back("Unknown Material Symbol icon in " + path + ": " + std::string(icon) + ".");
    }
}

void check_icon_tokens(std::string_view path, std::string_view text,
    std::vector<std::string>& diagnostics) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 2 < text.size() && text[i + 1] == '$' && text[i + 2] == '(') {
            i += 2;
            continue;
        }
        if (text[i] == '$' && i + 1 < text.size() && text[i + 1] == '(') {
            const auto close = text.find(')', i + 2);
            if (close == std::string_view::npos) break;
            const auto name = text.substr(i + 2, close - (i + 2));
            if (!name.empty() && !icon_codepoint(name)) {
                diagnostics.push_back("Unknown Material Symbol icon in " + std::string(path) + ": $(" +
                    std::string(name) + ").");
            }
            i = close;
        }
    }
}

template<class Int>
Int integer_or_zero(const Json& object, const char* key) {
    const auto value = object.find(key);
    if (value == object.end()) return 0;
    if (value->is_number_unsigned()) {
        const auto number = value->get<std::uint64_t>();
        if (number <= static_cast<std::uint64_t>(std::numeric_limits<Int>::max()))
            return static_cast<Int>(number);
    } else if (value->is_number_integer()) {
        const auto number = value->get<std::int64_t>();
        // Nonnegative integers from JSON use the unsigned representation.
        if constexpr (std::numeric_limits<Int>::is_signed) {
            if (number >= std::numeric_limits<Int>::min() && number <= std::numeric_limits<Int>::max())
                return static_cast<Int>(number);
        } else if (number >= 0 && static_cast<std::uint64_t>(number) <= std::numeric_limits<Int>::max()) {
            return static_cast<Int>(number);
        }
    }
    throw std::invalid_argument(std::string(key) + " must be an integer in range.");
}

template<class Read>
auto read_array(const Json& object, const char* key, Read read) {
    std::vector<decltype(read(std::declval<const Json&>()))> result;
    const auto array = object.find(key);
    if (array == object.end()) return result;
    if (!array->is_array()) throw std::invalid_argument(std::string(key) + " must be an array.");
    result.reserve(array->size());
    for (const auto& item : *array) result.push_back(read(item));
    return result;
}

std::vector<std::string> read_strings(const Json& object, const char* key) {
    return read_array(object, key, [](const Json& value) { return value.get<std::string>(); });
}

template<class Range, class Write>
Json write_array(const Range& range, Write write) {
    auto result = Json::array();
    for (const auto& item : range) result.push_back(write(item));
    return result;
}

std::optional<ThemeColor> read_color(const Json& value, const std::string& name,
    std::vector<std::string>& diagnostics) {
    const auto text = value.get<std::string>();
    const auto color = parse_theme_color(text);
    if (!color) diagnostics.push_back("Invalid color for " + name + ": " + text + ".");
    return color;
}

UiThemeConfig read_theme(const Json& json, const std::filesystem::path& base_dir,
    std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "theme",
        {"builtin", "path", "type", "themeJson", "inlineColors", "colorCustomizations"}, diagnostics);
    UiThemeConfig theme;
    if (const auto builtin = json.find("builtin"); builtin != json.end())
        theme.builtin = read_enum<BuiltinTheme>(*builtin, "theme.builtin", builtins);
    theme.path = string_or_empty(json, "path");
    if (!theme.path.empty() && !base_dir.empty()) {
        const auto path = std::filesystem::u8path(theme.path);
        if (path.is_relative())
            theme.path = std::filesystem::absolute(base_dir / path).lexically_normal().generic_u8string();
    }
    theme.type = optional_enum(json, "type", theme_types, theme.type);
    const auto& inline_theme = optional_object(json, "themeJson");
    for (const auto& [id, value] : optional_object(inline_theme, "colors").items()) {
        if (const auto color = read_color(value, "theme.themeJson.colors." + id, diagnostics))
            theme.inline_colors.emplace(id, *color);
    }
    for (const auto& [id, value] : optional_object(json, "inlineColors").items()) {
        if (const auto color = read_color(value, "theme.inlineColors." + id, diagnostics))
            theme.inline_colors[id] = *color;
    }
    for (const auto& [id, value] : optional_object(json, "colorCustomizations").items()) {
        if (value.is_null() || (value.is_string() && value.get<std::string_view>() == "default"))
            theme.customizations.emplace(id, std::nullopt);
        else if (const auto color = read_color(value, "theme.colorCustomizations." + id, diagnostics))
            theme.customizations.emplace(id, *color);
    }
    return theme;
}

Json write_theme(const UiThemeConfig& theme) {
    Json customizations = Json::object();
    for (const auto& [id, color] : theme.customizations)
        customizations[id] = color ? Json(css_color(*color)) : Json(nullptr);
    Json json = {{"type", enum_name(theme.type, theme_types)}, {"colorCustomizations", std::move(customizations)}};
    if (theme.builtin) json["builtin"] = enum_name(*theme.builtin, builtins);
    if (!theme.path.empty()) json["path"] = theme.path;
    if (!theme.inline_colors.empty()) {
        auto colors = Json::object();
        for (const auto& [id, color] : theme.inline_colors) colors[id] = css_color(color);
        json["themeJson"] = {{"colors", std::move(colors)}};
    }
    return json;
}

void validate_bar_heights(const UiWorkbenchConfig& workbench) {
    const auto check = [](double height, int minimum, std::string_view name) {
        if (height == 0 || (height >= minimum && height <= contract::workbench_bar_max_height_dp)) return;
        throw std::invalid_argument(std::string(name) + " must be 0 or between " + std::to_string(minimum) +
            " and " + std::to_string(contract::workbench_bar_max_height_dp) + " dp");
    };
    check(workbench.title_bar_height_dp, contract::title_bar_min_height_dp, "titleBarHeightDp");
    check(workbench.status_bar_height_dp, contract::status_bar_min_height_dp, "statusBarHeightDp");
}

UiWorkbenchConfig read_workbench(const Json& json, std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "workbench",
        {"titleBar", "titleBarHeightDp", "statusBarHeightDp", "activityBarPosition", "sideBarPosition",
            "panelPosition", "panelAlignment", "layoutSnapshot", "menuControls", "insetSidebars",
            "quickOpenCollection", "editorToolbar", "settings"}, diagnostics);
    UiWorkbenchConfig workbench;
    auto& bar = workbench.title_bar;
    const auto& title_bar = optional_object(json, "titleBar");
    warn_unknown_keys(title_bar, "workbench.titleBar",
        {"visible", "appIcon", "title", "commandCenter", "layoutControls", "menus"}, diagnostics);
    bar.visible = title_bar.value("visible", true);
    bar.app_icon = string_or_empty(title_bar, "appIcon");
    check_icon_tokens("workbench.titleBar.appIcon", bar.app_icon, diagnostics);
    bar.title = string_or_empty(title_bar, "title");
    bar.command_center = title_bar.value("commandCenter", true);
    bar.layout_controls = title_bar.value("layoutControls", true);
    bar.menus = read_array(title_bar, "menus", [](const Json& menu) {
        return UiMenuBarMenuConfig{menu.at("id").get<std::string>(), menu.at("title").get<std::string>(),
            menu.at("surface").get<std::string>()};
    });
    workbench.activity_bar_position = optional_enum(json, "activityBarPosition", activity_positions,
        workbench.activity_bar_position);
    workbench.side_bar_position = optional_enum(json, "sideBarPosition", side_positions, workbench.side_bar_position);
    workbench.panel_position = optional_enum(json, "panelPosition", panel_positions, workbench.panel_position);
    workbench.panel_alignment = optional_enum(json, "panelAlignment", panel_alignments, workbench.panel_alignment);
    workbench.layout_snapshot = string_or_empty(json, "layoutSnapshot");
    workbench.title_bar_height_dp = json.value("titleBarHeightDp", 0.0);
    workbench.status_bar_height_dp = json.value("statusBarHeightDp", 0.0);
    workbench.menu_controls = json.value("menuControls", false);
    workbench.inset_sidebars = json.value("insetSidebars", false);
    workbench.quick_open_collection = string_or_empty(json, "quickOpenCollection");
    workbench.editor_toolbar = json.value("editorToolbar", false);
    if (json.contains("settings")) workbench.settings = detail::read_optional_settings(json.at("settings"));
    validate_bar_heights(workbench);
    return workbench;
}

Json write_workbench(const UiWorkbenchConfig& workbench) {
    validate_bar_heights(workbench);
    const auto& bar = workbench.title_bar;
    Json json = {
        {"titleBar", {{"visible", bar.visible}, {"appIcon", bar.app_icon}, {"title", bar.title},
            {"commandCenter", bar.command_center}, {"layoutControls", bar.layout_controls},
            {"menus", write_array(bar.menus, [](const UiMenuBarMenuConfig& menu) {
                return Json{{"id", menu.id}, {"title", menu.title}, {"surface", menu.surface}};
            })}}},
        {"activityBarPosition", enum_name(workbench.activity_bar_position, activity_positions)},
        {"sideBarPosition", enum_name(workbench.side_bar_position, side_positions)},
        {"panelPosition", enum_name(workbench.panel_position, panel_positions)},
        {"panelAlignment", enum_name(workbench.panel_alignment, panel_alignments)},
        {"layoutSnapshot", workbench.layout_snapshot},
    };
    if (workbench.title_bar_height_dp != 0) json["titleBarHeightDp"] = workbench.title_bar_height_dp;
    if (workbench.status_bar_height_dp != 0) json["statusBarHeightDp"] = workbench.status_bar_height_dp;
    if (workbench.menu_controls) json["menuControls"] = true;
    if (workbench.inset_sidebars) json["insetSidebars"] = true;
    if (!workbench.quick_open_collection.empty()) json["quickOpenCollection"] = workbench.quick_open_collection;
    if (workbench.editor_toolbar) json["editorToolbar"] = true;
    if (workbench.settings) json["settings"] = *workbench.settings;
    return json;
}

UiContainerConfig read_container(const Json& json, std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "contributions.containers[]",
        {"id", "defaultArea", "views", "title", "activityIcon", "activityGroup", "stacked", "policy"}, diagnostics);
    const auto& policy = optional_object(json, "policy");
    warn_unknown_keys(policy, "contributions.containers[].policy",
        {"fixedArea", "privateViews", "explicitMembers", "sidebarsOnly", "hostManaged"}, diagnostics);
    const auto id = json.at("id").get<std::string>();
    const auto activity_icon = string_or_empty(json, "activityIcon");
    check_activity_icon(id, activity_icon, diagnostics);
    return {{id, read_enum<ViewArea>(json.at("defaultArea"), "defaultArea", view_areas),
                read_strings(json, "views"), string_or_empty(json, "title"),
                {policy.value("fixedArea", false), policy.value("privateViews", false),
                    policy.value("explicitMembers", false), policy.value("sidebarsOnly", false),
                    policy.value("hostManaged", false)}},
        activity_icon, json.value("stacked", false), string_or_empty(json, "activityGroup")};
}

Json write_container(const UiContainerConfig& config) {
    const auto& container = config.contribution;
    Json json = {{"id", container.id}, {"defaultArea", enum_name(container.default_area, view_areas)},
        {"views", container.views}, {"title", container.title}, {"activityIcon", config.activity_icon},
        {"stacked", config.stacked}, {"policy", {{"fixedArea", container.policy.fixed_area},
            {"privateViews", container.policy.private_views}, {"explicitMembers", container.policy.explicit_members}}}};
    if (!config.activity_group.empty()) json["activityGroup"] = config.activity_group;
    if (container.policy.sidebars_only) json["policy"]["sidebarsOnly"] = true;
    if (container.policy.host_managed) json["policy"]["hostManaged"] = true;
    return json;
}

UiViewConfig read_view(const Json& json, std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "contributions.views[]",
        {"id", "defaultArea", "openByDefault", "title", "container", "moveTargets", "fixedContainer"}, diagnostics);
    return {{json.at("id").get<std::string>(), read_enum<ViewArea>(json.at("defaultArea"), "defaultArea", view_areas),
                json.value("openByDefault", true), string_or_empty(json, "title"), read_strings(json, "moveTargets"),
                json.value("fixedContainer", false)},
        string_or_empty(json, "container")};
}

Json write_view(const UiViewConfig& config) {
    const auto& view = config.contribution;
    return {{"id", view.id}, {"defaultArea", enum_name(view.default_area, view_areas)},
        {"openByDefault", view.open_by_default}, {"title", view.title}, {"container", config.container},
        {"moveTargets", view.move_targets}, {"fixedContainer", view.fixed_container}};
}

ToolbarPresentation read_toolbar(const Json& json, std::vector<std::string>& diagnostics) {
    const auto found = json.find("toolbar");
    if (found == json.end()) return {};
    const auto& toolbar = require_object(*found, "toolbar");
    warn_unknown_keys(toolbar, "contributions.actions[].toolbar", {"role", "group", "uncheckedIcon"}, diagnostics);
    ToolbarPresentation result{read_enum<ToolbarRole>(toolbar.at("role"), "toolbar.role", contract::toolbar_roles),
        string_or_empty(toolbar, "group"), string_or_empty(toolbar, "uncheckedIcon")};
    if ((toolbar.contains("group") && result.group.empty()) ||
            (toolbar.contains("uncheckedIcon") && result.unchecked_icon.empty()))
        throw std::invalid_argument("Toolbar group and uncheckedIcon must be nonempty when supplied");
    result.validate();
    return result;
}

ActionDefinition read_action(const Json& json, std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "contributions.actions[]",
        {"id", "title", "category", "shortcut", "keywords", "placements", "when", "enablement", "toolbar"}, diagnostics);
    return {json.at("id").get<std::string>(), json.at("title").get<std::string>(), string_or_empty(json, "category"),
        string_or_empty(json, "shortcut"), string_or_empty(json, "keywords"),
        read_array(json, "placements", [&](const Json& placement) {
            warn_unknown_keys(placement, "contributions.actions[].placements[]",
                {"surface", "group", "order"}, diagnostics);
            return ActionPlacement{placement.at("surface").get<std::string>(),
                integer_or_zero<int>(placement, "group"), integer_or_zero<int>(placement, "order")};
        }), string_or_empty(json, "when"), string_or_empty(json, "enablement"), read_toolbar(json, diagnostics)};
}

Json write_action(const ActionDefinition& action) {
    Json json = {{"id", action.id}, {"title", action.title}, {"category", action.category},
        {"shortcut", action.shortcut}, {"keywords", action.keywords}, {"when", action.when},
        {"enablement", action.enablement}, {"placements", write_array(action.placements, [](const ActionPlacement& p) {
            return Json{{"surface", p.surface}, {"group", p.group}, {"order", p.order}};
        })}};
    const auto& toolbar = action.toolbar;
    toolbar.validate();
    if (toolbar.role != ToolbarRole::Legacy) {
        auto& item = json["toolbar"];
        item["role"] = enum_name(toolbar.role, contract::toolbar_roles);
        if (!toolbar.group.empty()) item["group"] = toolbar.group;
        if (!toolbar.unchecked_icon.empty()) item["uncheckedIcon"] = toolbar.unchecked_icon;
    }
    return json;
}

UiStatusBarItemConfig read_status_item(const Json& json, std::vector<std::string>& diagnostics) {
    warn_unknown_keys(json, "contributions.statusBar[]",
        {"id", "text", "tooltip", "command", "priority", "alignment", "warning"}, diagnostics);
    const auto alignment = json.value("alignment", std::string(contract::status_bar_alignments[0]));
    bool known_alignment = false;
    for (const auto allowed : contract::status_bar_alignments) {
        if (allowed == alignment) { known_alignment = true; break; }
    }
    if (!known_alignment)
        throw std::invalid_argument("Status bar alignment must be left or right.");
    const auto id = json.at("id").get<std::string>();
    const auto text = json.at("text").get<std::string>();
    check_icon_tokens("contributions.statusBar[" + id + "].text", text, diagnostics);
    return {id, text, string_or_empty(json, "tooltip"),
        string_or_empty(json, "command"), integer_or_zero<int>(json, "priority"),
        alignment == contract::status_bar_alignments[1], json.value("warning", false)};
}

Json write_status_item(const UiStatusBarItemConfig& item) {
    return {{"id", item.id}, {"text", item.text}, {"tooltip", item.tooltip}, {"command", item.command},
        {"priority", item.priority}, {"alignment", item.right_aligned ? "right" : "left"}, {"warning", item.warning}};
}

CollectionRow read_row(const Json& json, std::vector<std::string>& diagnostics) {
    CollectionRow row;
    row.id = json.at("id").get<std::string>();
    row.title = json.at("title").get<std::string>();
    row.detail = string_or_empty(json, "detail");
    row.parent = string_or_empty(json, "parent");
    row.depth = integer_or_zero<std::size_t>(json, "depth");
    if (const auto expanded = json.find("expanded"); expanded != json.end()) row.expanded = expanded->get<bool>();
    if (const auto value = json.find("color"); value != json.end()) {
        if (const auto color = read_color(*value, "collection row " + row.id, diagnostics))
            row.color = (static_cast<std::uint32_t>(color->r) << 16) |
                (static_cast<std::uint32_t>(color->g) << 8) | static_cast<std::uint32_t>(color->b);
    }
    if (json.contains("progress")) {
        const auto& progress = require_object(json.at("progress"), "progress");
        row.progress = CollectionProgress{integer_or_zero<std::uint64_t>(progress, "completed"),
            integer_or_zero<std::uint64_t>(progress, "total")};
    }
    row.badge = string_or_empty(json, "badge");
    row.disabled_reason = string_or_empty(json, "disabledReason");
    row.layout = optional_enum(json, "layout", collection_row_layouts, row.layout);
    row.icon = string_or_empty(json, "icon");
    row.icon_label = string_or_empty(json, "iconLabel");
    row.separated = json.value("separated", false);
    return row;
}

Json write_row(const CollectionRow& row) {
    Json json = {{"id", row.id}, {"title", row.title}, {"detail", row.detail}, {"parent", row.parent},
        {"depth", row.depth}, {"badge", row.badge}};
    if (row.expanded) json["expanded"] = *row.expanded;
    if (row.color) {
        const auto rgb = *row.color;
        const ThemeColor color{double((rgb >> 16) & 255), double((rgb >> 8) & 255), double(rgb & 255), 1};
        json["color"] = css_color(color).substr(0, 7);
    }
    if (row.progress) json["progress"] = {{"completed", row.progress->completed}, {"total", row.progress->total}};
    if (!row.disabled_reason.empty()) json["disabledReason"] = row.disabled_reason;
    if (row.layout != CollectionRowLayout::Inline) json["layout"] = enum_name(row.layout, collection_row_layouts);
    if (!row.icon.empty()) json["icon"] = row.icon;
    if (!row.icon_label.empty()) json["iconLabel"] = row.icon_label;
    if (row.separated) json["separated"] = true;
    return json;
}

std::size_t thumbnail_bytes(const CollectionThumbnail& thumbnail) {
    constexpr int extent = contract::collection_thumbnail_max_extent;
    if (thumbnail.row.empty()) throw std::invalid_argument("Gallery thumbnail needs a row ID");
    if (thumbnail.width < 1 || thumbnail.width > extent || thumbnail.height < 1 || thumbnail.height > extent)
        throw std::invalid_argument("Gallery thumbnail dimensions out of range");
    return static_cast<std::size_t>(thumbnail.width) * thumbnail.height * 4;
}

void check_gallery(const CollectionGallery& gallery, std::size_t thumbnail_count) {
    if (thumbnail_count > contract::collection_thumbnail_limit)
        throw std::invalid_argument("Too many gallery thumbnails");
    for (const auto& item : gallery.search)
        if (item.first.empty()) throw std::invalid_argument("Gallery search needs a row ID");
}

std::vector<std::uint8_t> read_pixels(const Json& bytes, std::size_t expected) {
    if (!bytes.is_array() || bytes.size() != expected)
        throw std::invalid_argument("Invalid image byte count");
    std::vector<std::uint8_t> result;
    result.reserve(expected);
    for (const auto& byte : bytes) {
        if (!byte.is_number_integer() || byte < 0 || byte > 255)
            throw std::invalid_argument("Invalid image byte");
        result.push_back(byte.get<std::uint8_t>());
    }
    return result;
}

CollectionGallery read_gallery(const Json& json) {
    require_object(json, "gallery");
    CollectionGallery gallery;
    gallery.title = string_or_empty(json, "title");
    gallery.filter_hint = string_or_empty(json, "filterHint");
    gallery.section = string_or_empty(json, "section");
    gallery.details_title = string_or_empty(json, "detailsTitle");
    const auto read_pair = [](const Json& pair) {
        if (!pair.is_array() || pair.size() != 2) throw std::invalid_argument("Expected gallery string pair");
        return pair.get<std::pair<std::string, std::string>>();
    };
    gallery.details = read_array(json, "details", read_pair);
    gallery.search = read_array(json, "search", read_pair);
    const auto thumbnails = json.find("thumbnails");
    check_gallery(gallery, thumbnails == json.end() ? 0 : thumbnails->size());
    gallery.thumbnails = read_array(json, "thumbnails", [](const Json& image) {
        CollectionThumbnail thumbnail;
        thumbnail.row = image.at("row").get<std::string>();
        thumbnail.width = integer_or_zero<int>(image, "width");
        thumbnail.height = integer_or_zero<int>(image, "height");
        thumbnail.rgba = read_pixels(image.at("rgba"), thumbnail_bytes(thumbnail));
        return thumbnail;
    });
    return gallery;
}

Json write_gallery(const CollectionGallery& gallery, ui_config_detail::PixelEncoding pixels) {
    check_gallery(gallery, gallery.thumbnails.size());
    auto thumbnails = write_array(gallery.thumbnails, [pixels](const CollectionThumbnail& image) {
        if (thumbnail_bytes(image) != image.rgba.size())
            throw std::invalid_argument("Invalid gallery thumbnail RGBA length");
        return Json{{"row", image.row}, {"width", image.width}, {"height", image.height},
            {"rgba", pixels == ui_config_detail::PixelEncoding::Binary ? Json::binary(image.rgba) : Json(image.rgba)}};
    });
    return {{"title", gallery.title}, {"filterHint", gallery.filter_hint}, {"section", gallery.section},
        {"detailsTitle", gallery.details_title}, {"details", gallery.details}, {"thumbnails", std::move(thumbnails)},
        {"search", gallery.search}};
}

CollectionSnapshot read_collection(const Json& json, std::vector<std::string>& diagnostics) {
    CollectionSnapshot collection;
    collection.id = json.at("id").get<std::string>();
    collection.label = json.at("label").get<std::string>();
    collection.state = optional_enum(json, "state", collection_states, collection.state);
    collection.message = string_or_empty(json, "message");
    collection.rows = read_array(json, "rows", [&](const Json& row) { return read_row(row, diagnostics); });
    collection.tree = json.value("tree", false);
    collection.filtering = json.value("filtering", false);
    collection.multiple = json.value("multiple", false);
    collection.scope = string_or_empty(json, "scope");
    collection.row_actions = json.value("rowActions", false);
    collection.row_activation = json.value("rowActivation", false);
    if (const auto action = json.find("emptyAction"); action != json.end()) {
        collection.empty_action = CollectionEmptyAction{action->at("id").get<std::string>(),
            action->at("label").get<std::string>(), action->value("enabled", true)};
    }
    collection.selected_ids = read_strings(json, "selectedIds");
    collection.primary_id = string_or_empty(json, "primaryId");
    if (const auto gallery = json.find("gallery"); gallery != json.end()) collection.gallery = read_gallery(*gallery);
    collection.activity_badge = string_or_empty(json, "activityBadge");
    collection.activity_badge_alert = json.value("activityBadgeAlert", false);
    return collection;
}

std::optional<double> read_bound(const Json& json, const char* key) {
    const auto value = json.find(key);
    if (value == json.end()) return std::nullopt;
    return value->get<double>();
}

std::size_t preview_bytes(const UiPropertyFieldConfig& field, std::size_t& count) {
    if (!field.image && field.kind != UiPropertyKind::ImagePreview) return 0;
    if (!field.image || field.kind != UiPropertyKind::ImagePreview || field.enabled ||
        field.key != UiPropertyKeyState::None)
        throw std::invalid_argument("Image previews require a read-only image field");
    if (++count > contract::property_image_limit)
        throw std::invalid_argument("Too many image previews in property panel");
    const auto& image = *field.image;
    if (image.alt.find_first_not_of(" \t\r\n\f\v") == std::string::npos)
        throw std::invalid_argument("Image preview needs alternative text");
    if (image.width < 1 || image.width > contract::property_image_max_width ||
        image.height < 1 || image.height > contract::property_image_max_height)
        throw std::invalid_argument("Image preview dimensions out of range");
    return static_cast<std::size_t>(image.width) * image.height * 3;
}

UiPropertyFieldConfig read_field(const Json& json, std::size_t& previews) {
    UiPropertyFieldConfig field;
    field.id = json.at("id").get<std::string>();
    field.label = json.at("label").get<std::string>();
    field.kind = read_enum<UiPropertyKind>(json.at("kind"), "property field kind", property_kinds);
    field.draft = json.at("draft").get<std::string>();
    field.placeholder = string_or_empty(json, "placeholder");
    if (const auto value = json.find("value"); value != json.end()) field.value_json = value->dump();
    field.min_value = read_bound(json, "min");
    field.max_value = read_bound(json, "max");
    field.choices = read_array(json, "choices", [](const Json& choice) {
        return UiPropertyChoiceConfig{choice.at("value").get<std::string>(), choice.at("label").get<std::string>()};
    });
    field.components = read_array(json, "components", [](const Json& component) {
        return UiPropertyComponentConfig{component.at("suffix").get<std::string>(),
            component.at("label").get<std::string>(), component.at("draft").get<std::string>(),
            string_or_empty(component, "placeholder"), optional_enum(component, "key", key_states, UiPropertyKeyState::None)};
    });
    field.key = optional_enum(json, "key", key_states, field.key);
    field.enabled = json.value("enabled", field.kind != UiPropertyKind::ImagePreview);
    const auto source = json.find("image");
    if (source != json.end()) {
        auto& image = field.image.emplace();
        image.width = integer_or_zero<int>(*source, "width");
        image.height = integer_or_zero<int>(*source, "height");
        image.alt = source->at("alt").get<std::string>();
    }
    if (const auto size = preview_bytes(field, previews))
        field.image->rgb = read_pixels(source->at("rgb"), size);
    return field;
}

Json write_field(const UiPropertyFieldConfig& field, ui_config_detail::PixelEncoding pixels, std::size_t& previews) {
    Json json = {{"id", field.id}, {"label", field.label}, {"kind", enum_name(field.kind, property_kinds)},
        {"draft", field.draft}, {"placeholder", field.placeholder}, {"key", enum_name(field.key, key_states)},
        {"enabled", field.enabled}};
    if (const auto size = preview_bytes(field, previews)) {
        const auto& image = *field.image;
        if (image.rgb.size() != size) throw std::invalid_argument("Invalid image preview RGB length");
        auto& data = json["image"];
        data = {{"width", image.width}, {"height", image.height}, {"alt", image.alt}};
        data["rgb"] = pixels == ui_config_detail::PixelEncoding::Binary ? Json::binary(image.rgb) : Json(image.rgb);
    }
    if (!field.value_json.empty()) json["value"] = Json::parse(field.value_json);
    if (field.min_value) json["min"] = *field.min_value;
    if (field.max_value) json["max"] = *field.max_value;
    if (!field.choices.empty()) json["choices"] = write_array(field.choices, [](const UiPropertyChoiceConfig& choice) {
        return Json{{"value", choice.value}, {"label", choice.label}};
    });
    if (!field.components.empty())
        json["components"] = write_array(field.components, [](const UiPropertyComponentConfig& component) {
            return Json{{"suffix", component.suffix}, {"label", component.label}, {"draft", component.draft},
                {"placeholder", component.placeholder}, {"key", enum_name(component.key, key_states)}};
        });
    return json;
}

void validate_toolbar_tools(const std::vector<std::string>& tools) {
    std::set<std::string_view> ids;
    for (const auto& id : tools) {
        if (id.empty() || !ids.emplace(id).second)
            throw std::invalid_argument("toolbarTools must contain unique nonempty tool IDs");
    }
}

UiViewBinding read_binding(const Json& json, std::vector<std::string>& diagnostics, std::string_view id) {
    warn_unknown_keys(json, "views." + std::string(id),
        {"kind", "title", "collection", "fields", "lines", "tableBinding", "jobsBinding",
            "viewport2dBinding", "toolbarTools"}, diagnostics);
    UiViewBinding binding;
    binding.kind = read_enum<UiViewKind>(json.at("kind"), "view binding kind", view_kinds);
    binding.title = string_or_empty(json, "title");
    if (const auto collection = json.find("collection"); collection != json.end())
        binding.collection = read_collection(*collection, diagnostics);
    std::size_t previews = 0;
    binding.fields = read_array(json, "fields", [&](const Json& field) { return read_field(field, previews); });
    binding.lines = read_strings(json, "lines");
    if (json.contains("tableBinding")) binding.table_binding = json.at("tableBinding").get<std::string>();
    if (json.contains("jobsBinding")) binding.jobs_binding = json.at("jobsBinding").get<std::string>();
    if (json.contains("viewport2dBinding"))
        binding.viewport2d_binding = json.at("viewport2dBinding").get<std::string>();
    if (json.contains("toolbarTools")) {
        binding.toolbar_tools = read_strings(json, "toolbarTools");
        validate_toolbar_tools(*binding.toolbar_tools);
    }
    return binding;
}

Json write_binding(const UiViewBinding& binding, ui_config_detail::PixelEncoding pixels) {
    Json json = {{"kind", enum_name(binding.kind, view_kinds)}, {"title", binding.title}};
    if (binding.collection) json["collection"] = ui_config_detail::write_collection(*binding.collection, pixels);
    if (!binding.fields.empty()) json["fields"] = ui_config_detail::write_fields(binding.fields, pixels);
    if (!binding.lines.empty()) json["lines"] = binding.lines;
    if (binding.table_binding) json["tableBinding"] = *binding.table_binding;
    if (binding.jobs_binding) json["jobsBinding"] = *binding.jobs_binding;
    if (binding.viewport2d_binding) json["viewport2dBinding"] = *binding.viewport2d_binding;
    if (binding.toolbar_tools) {
        validate_toolbar_tools(*binding.toolbar_tools);
        json["toolbarTools"] = *binding.toolbar_tools;
    }
    return json;
}

ViewLayout make_layout(const UiConfig& config, std::vector<std::string>* diagnostics) {
    // Register listed members in container order, then views that name a container directly.
    std::map<std::string_view, const UiViewConfig*> views;
    for (const auto& view : config.views) {
        if (view.contribution.id.empty() || !views.emplace(view.contribution.id, &view).second)
            throw std::invalid_argument("Empty or duplicate view ID: " + view.contribution.id);
    }
    std::set<std::string_view> membership;
    for (const auto& container : config.containers) {
        for (const auto& id : container.contribution.views) {
            const auto view = views.find(id);
            if (view == views.end()) throw std::invalid_argument("Unknown container member: " + id);
            const auto& declared = view->second->container;
            if ((!declared.empty() && declared != container.contribution.id) ||
                !membership.emplace(id).second)
                throw std::invalid_argument("Conflicting container membership for view: " + id);
        }
    }
    std::vector<ViewContribution> loose;
    for (const auto& view : config.views)
        if (view.container.empty() && !membership.count(view.contribution.id)) loose.push_back(view.contribution);
    ViewLayout layout(std::move(loose));
    std::set<std::string_view> container_ids;
    for (const auto& container : config.containers) {
        const auto& contribution = container.contribution;
        layout.add_container(contribution.id, contribution.default_area, contribution.title, contribution.policy,
            container.stacked);
        container_ids.insert(contribution.id);
        for (const auto& id : contribution.views) layout.add_view(views.at(id)->contribution, contribution.id);
    }
    for (const auto& view : config.views) {
        if (view.container.empty() || membership.count(view.contribution.id)) continue;
        if (!container_ids.count(view.container))
            throw std::invalid_argument("Unknown container for view " + view.contribution.id + ": " + view.container);
        layout.add_view(view.contribution, view.container);
    }
    const auto& workbench = config.workbench;
    layout.set_activity_bar_position(workbench.activity_bar_position);
    layout.set_sidebar_position(workbench.side_bar_position);
    layout.set_panel_position(workbench.panel_position);
    layout.set_panel_alignment(workbench.panel_alignment);
    if (!workbench.layout_snapshot.empty() && !layout.restore(workbench.layout_snapshot) && diagnostics)
        diagnostics->push_back("Invalid workbench.layoutSnapshot; using the configured layout.");
    return layout;
}

BuiltinTheme default_builtin(ColorThemeType type) {
    switch (type) {
    case ColorThemeType::Light: return BuiltinTheme::Paper;
    case ColorThemeType::HighContrastDark: return BuiltinTheme::HighContrastDark;
    case ColorThemeType::HighContrastLight: return BuiltinTheme::HighContrastLight;
    case ColorThemeType::Dark: return BuiltinTheme::Obsidian;
    }
    return BuiltinTheme::Obsidian;
}

}

UiConfigLoadResult load_ui_config_json(std::string_view json_text, const std::filesystem::path& base_dir) {
    UiConfigLoadResult result;
    try {
        static constexpr int max_config_json_depth = 64;
        const Json::parser_callback_t depth_guard = [](int depth, Json::parse_event_t, Json&) {
            if (depth > max_config_json_depth) throw std::invalid_argument("UI config nesting exceeds depth limit.");
            return true;
        };
        const auto json = Json::parse(json_text.begin(), json_text.end(), depth_guard);
        require_object(json, "UI config root");
        warn_unknown_keys(json, "UI config",
            {"$schema", "schemaVersion", "title", "mode", "theme", "workbench", "contributions", "views"},
            result.diagnostics);
        const auto version = json.find("schemaVersion");
        if (version == json.end() || !version->is_number_integer() || *version != contract::ui_config_schema_version)
            throw std::invalid_argument("schemaVersion must be the integer 1.");
        UiConfig config;
        config.title = string_or_empty(json, "title");
        config.mode = optional_enum(json, "mode", modes, config.mode);
        config.theme = read_theme(optional_object(json, "theme"), base_dir, result.diagnostics);
        config.workbench = read_workbench(optional_object(json, "workbench"), result.diagnostics);
        const auto& contributions = optional_object(json, "contributions");
        warn_unknown_keys(contributions, "contributions",
            {"containers", "views", "actions", "statusBar", "settings"}, result.diagnostics);
        config.containers = read_array(contributions, "containers",
            [&](const Json& item) { return read_container(item, result.diagnostics); });
        config.views = read_array(contributions, "views",
            [&](const Json& item) { return read_view(item, result.diagnostics); });
        config.actions = read_array(contributions, "actions",
            [&](const Json& item) { return read_action(item, result.diagnostics); });
        config.status_bar = read_array(contributions, "statusBar",
            [&](const Json& item) { return read_status_item(item, result.diagnostics); });
        if (contributions.contains("settings")) {
            const auto title = strip_icons(config.title);
            config.settings = detail::read_application_settings(contributions.at("settings"),
                title.empty() ? message("Application") : title);
        }
        for (const auto& [id, binding] : optional_object(json, "views").items())
            config.view_bindings.emplace(id, read_binding(binding, result.diagnostics, id));
        std::set<std::string_view> assigned_views;
        for (const auto& container : config.containers) {
            for (const auto& member : container.contribution.views) assigned_views.insert(member);
        }
        for (const auto& view : config.views) {
            if (view.contribution.default_area == ViewArea::Editor &&
                (!view.container.empty() || assigned_views.count(view.contribution.id))) {
                result.diagnostics.push_back("Editor view \"" + view.contribution.id +
                    "\" must not belong to a container.");
            }
        }
        make_layout(config, &result.diagnostics);
        result.config = std::move(config);
    } catch (const std::exception& error) {
        result.error = std::string("Invalid UI config: ") + error.what();
    }
    return result;
}

UiConfigLoadResult load_ui_config_file(const std::filesystem::path& path) {
    try {
        std::ifstream file(path, std::ios::binary);
        if (!file) return {{}, "Cannot open UI config file: " + path.generic_u8string(), {}};
        file.exceptions(std::ios::badbit);
        std::ostringstream contents;
        contents << file.rdbuf();
        auto result = load_ui_config_json(contents.str(), std::filesystem::absolute(path).parent_path());
        if (!result) result.error = path.generic_u8string() + ": " + result.error;
        return result;
    } catch (const std::exception& error) {
        return {{}, std::string("Cannot read UI config file: ") + error.what(), {}};
    }
}

Json ui_config_detail::write_collection(const CollectionSnapshot& collection, PixelEncoding pixels) {
    Json json = {{"id", collection.id}, {"label", collection.label}, {"state", enum_name(collection.state, collection_states)},
        {"message", collection.message}, {"rows", write_array(collection.rows, write_row)}, {"tree", collection.tree},
        {"filtering", collection.filtering}, {"multiple", collection.multiple}, {"scope", collection.scope},
        {"rowActions", collection.row_actions}};
    if (collection.row_activation) json["rowActivation"] = true;
    if (const auto& action = collection.empty_action)
        json["emptyAction"] = {{"id", action->id}, {"label", action->label}, {"enabled", action->enabled}};
    if (!collection.selected_ids.empty()) json["selectedIds"] = collection.selected_ids;
    if (!collection.primary_id.empty()) json["primaryId"] = collection.primary_id;
    if (collection.gallery) json["gallery"] = write_gallery(*collection.gallery, pixels);
    if (!collection.activity_badge.empty()) json["activityBadge"] = collection.activity_badge;
    if (collection.activity_badge_alert) json["activityBadgeAlert"] = true;
    return json;
}

Json ui_config_detail::write_fields(const std::vector<UiPropertyFieldConfig>& fields, PixelEncoding pixels) {
    std::size_t previews = 0;
    return write_array(fields, [&](const UiPropertyFieldConfig& field) { return write_field(field, pixels, previews); });
}

Json ui_config_detail::write_status_bar(const std::vector<UiStatusBarItemConfig>& items) {
    return write_array(items, write_status_item);
}

Json ui_config_detail::write_config(const UiConfig& config, PixelEncoding pixels) {
    auto views = Json::object();
    for (const auto& [id, binding] : config.view_bindings) views[id] = write_binding(binding, pixels);
    Json contributions = {{"containers", write_array(config.containers, write_container)},
        {"views", write_array(config.views, write_view)}, {"actions", write_array(config.actions, write_action)},
        {"statusBar", write_status_bar(config.status_bar)}};
    if (!config.settings.empty()) contributions["settings"] = write_array(config.settings, detail::write_setting);
    return {
        {"schemaVersion", config.schema_version}, {"title", config.title}, {"mode", enum_name(config.mode, modes)},
        {"theme", write_theme(config.theme)}, {"workbench", write_workbench(config.workbench)},
        {"contributions", std::move(contributions)}, {"views", std::move(views)},
    };
}

std::string serialize_ui_config_json(const UiConfig& config) {
    return ui_config_detail::write_config(config, ui_config_detail::PixelEncoding::Array).dump(2);
}

ViewLayout build_view_layout(const UiConfig& config) {
    return make_layout(config, nullptr);
}

ColorTheme resolve_ui_config_theme(const UiConfig& config, std::vector<std::string>* diagnostics) {
    const auto& settings = config.theme;
    ColorThemeLoad loaded;
    if (!settings.path.empty()) {
        const auto path = std::filesystem::u8path(settings.path);
        loaded = load_color_theme(path, settings.type, path.stem().u8string());
        if (diagnostics) {
            diagnostics->insert(diagnostics->end(), loaded.diagnostics.begin(), loaded.diagnostics.end());
            if (!loaded.error.empty()) diagnostics->push_back(loaded.error);
        }
    }
    if (!loaded.theme) {
        const auto& builtin = builtin_color_theme(settings.builtin ? *settings.builtin : default_builtin(settings.type));
        if (settings.inline_colors.empty())
            return {builtin.label, builtin.type, resolve_colors(vscode_color_registry(), builtin, settings.customizations)};
        loaded.theme = builtin;
    }
    auto& theme = *loaded.theme;
    for (const auto& [id, color] : settings.inline_colors) theme.colors[id] = color;
    theme.colors = resolve_colors(vscode_color_registry(), theme, settings.customizations);
    return std::move(theme);
}

}
