#include <rmlui_visual/workbench_layout_io.hpp>

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iterator>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;

constexpr int layout_schema_version = 1;

const char* to_string(SideBarPosition pos) {
    return pos == SideBarPosition::Right ? "right" : "left";
}

SideBarPosition parse_sidebar_position(std::string_view s) {
    return s == "right" ? SideBarPosition::Right : SideBarPosition::Left;
}

const char* to_string(PanelPosition pos) {
    switch (pos) {
    case PanelPosition::Left: return "left";
    case PanelPosition::Right: return "right";
    case PanelPosition::Top: return "top";
    case PanelPosition::Bottom:
    default: return "bottom";
    }
}

PanelPosition parse_panel_position(std::string_view s) {
    if (s == "left") return PanelPosition::Left;
    if (s == "right") return PanelPosition::Right;
    if (s == "top") return PanelPosition::Top;
    return PanelPosition::Bottom;
}

const char* to_string(PanelAlignment align) {
    switch (align) {
    case PanelAlignment::Left: return "left";
    case PanelAlignment::Right: return "right";
    case PanelAlignment::EditorWidth: return "editorWidth";
    case PanelAlignment::FullWidth:
    default: return "fullWidth";
    }
}

PanelAlignment parse_panel_alignment(std::string_view s) {
    if (s == "left") return PanelAlignment::Left;
    if (s == "right") return PanelAlignment::Right;
    if (s == "editorWidth" || s == "justify" || s == "center") return PanelAlignment::EditorWidth;
    return PanelAlignment::FullWidth;
}

const char* to_string(ActivityBarPosition pos) {
    switch (pos) {
    case ActivityBarPosition::Top: return "top";
    case ActivityBarPosition::Bottom: return "bottom";
    case ActivityBarPosition::Hidden: return "hidden";
    case ActivityBarPosition::Side:
    default: return "side";
    }
}

ActivityBarPosition parse_activity_position(std::string_view s) {
    if (s == "top") return ActivityBarPosition::Top;
    if (s == "bottom") return ActivityBarPosition::Bottom;
    if (s == "hidden") return ActivityBarPosition::Hidden;
    return ActivityBarPosition::Side;
}

std::optional<double> read_positive_number(const Json& obj, const char* key) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number()) return std::nullopt;
    const double v = it->get<double>();
    if (!std::isfinite(v) || v <= 0.0) return std::nullopt;
    return v;
}

} // namespace

SavedWorkbenchLayout capture_workbench_layout(const ViewLayout& layout,
    std::optional<double> primary_width_dp,
    std::optional<double> secondary_width_dp,
    std::optional<double> panel_height_dp) {
    SavedWorkbenchLayout saved;
    saved.sidebar_position = layout.sidebar_position();
    saved.panel_position = layout.panel_position();
    saved.panel_alignment = layout.panel_alignment();
    saved.activity_bar_position = layout.activity_bar_position();
    saved.primary_collapsed = layout.collapsed(ViewArea::PrimarySideBar);
    saved.secondary_collapsed = layout.collapsed(ViewArea::SecondarySideBar);
    saved.panel_collapsed = layout.collapsed(ViewArea::Panel);
    saved.primary_width_dp = primary_width_dp;
    saved.secondary_width_dp = secondary_width_dp;
    saved.panel_height_dp = panel_height_dp;
    return saved;
}

void apply_workbench_layout(ViewLayout& layout, const SavedWorkbenchLayout& saved) {
    layout.set_sidebar_position(saved.sidebar_position);
    layout.set_panel_position(saved.panel_position);
    layout.set_panel_alignment(saved.panel_alignment);
    layout.set_activity_bar_position(saved.activity_bar_position);
    layout.set_collapsed(ViewArea::PrimarySideBar, saved.primary_collapsed);
    layout.set_collapsed(ViewArea::SecondarySideBar, saved.secondary_collapsed);
    layout.set_collapsed(ViewArea::Panel, saved.panel_collapsed);
}

std::string serialize_workbench_layout(const SavedWorkbenchLayout& saved) {
    Json root;
    root["schemaVersion"] = layout_schema_version;
    root["sidebarPosition"] = to_string(saved.sidebar_position);
    root["panelPosition"] = to_string(saved.panel_position);
    root["panelAlignment"] = to_string(saved.panel_alignment);
    root["activityBarPosition"] = to_string(saved.activity_bar_position);
    root["primaryCollapsed"] = saved.primary_collapsed;
    root["secondaryCollapsed"] = saved.secondary_collapsed;
    root["panelCollapsed"] = saved.panel_collapsed;
    if (saved.primary_width_dp && std::isfinite(*saved.primary_width_dp) && *saved.primary_width_dp > 0.0)
        root["primaryWidthDp"] = *saved.primary_width_dp;
    if (saved.secondary_width_dp && std::isfinite(*saved.secondary_width_dp) && *saved.secondary_width_dp > 0.0)
        root["secondaryWidthDp"] = *saved.secondary_width_dp;
    if (saved.panel_height_dp && std::isfinite(*saved.panel_height_dp) && *saved.panel_height_dp > 0.0)
        root["panelHeightDp"] = *saved.panel_height_dp;
    if (saved.panel_fraction && std::isfinite(*saved.panel_fraction) && *saved.panel_fraction > 0.0 && *saved.panel_fraction <= 1.0)
        root["panelFraction"] = *saved.panel_fraction;
    return root.dump(2);
}

std::optional<SavedWorkbenchLayout> parse_workbench_layout(std::string_view json) {
    const auto parsed = Json::parse(json.begin(), json.end(), nullptr, false);
    if (!parsed.is_object()) return std::nullopt;
    if (auto v = parsed.find("schemaVersion"); v != parsed.end() && (!v->is_number_integer() || v->get<int>() != layout_schema_version))
        return std::nullopt;
    SavedWorkbenchLayout saved;
    if (auto it = parsed.find("sidebarPosition"); it != parsed.end() && it->is_string())
        saved.sidebar_position = parse_sidebar_position(it->get<std::string>());
    if (auto it = parsed.find("panelPosition"); it != parsed.end() && it->is_string())
        saved.panel_position = parse_panel_position(it->get<std::string>());
    if (auto it = parsed.find("panelAlignment"); it != parsed.end() && it->is_string())
        saved.panel_alignment = parse_panel_alignment(it->get<std::string>());
    if (auto it = parsed.find("activityBarPosition"); it != parsed.end() && it->is_string())
        saved.activity_bar_position = parse_activity_position(it->get<std::string>());
    if (auto it = parsed.find("primaryCollapsed"); it != parsed.end() && it->is_boolean())
        saved.primary_collapsed = it->get<bool>();
    if (auto it = parsed.find("secondaryCollapsed"); it != parsed.end() && it->is_boolean())
        saved.secondary_collapsed = it->get<bool>();
    if (auto it = parsed.find("panelCollapsed"); it != parsed.end() && it->is_boolean())
        saved.panel_collapsed = it->get<bool>();
    saved.primary_width_dp = read_positive_number(parsed, "primaryWidthDp");
    saved.secondary_width_dp = read_positive_number(parsed, "secondaryWidthDp");
    saved.panel_height_dp = read_positive_number(parsed, "panelHeightDp");
    if (auto frac = read_positive_number(parsed, "panelFraction"); frac && *frac <= 1.0)
        saved.panel_fraction = frac;
    return saved;
}

bool save_workbench_layout_file(const std::filesystem::path& path, const SavedWorkbenchLayout& saved) {
    try {
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
        const auto tmp = path.string() + ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) return false;
            const auto text = serialize_workbench_layout(saved);
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.flush();
            if (!out) return false;
        }
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

std::optional<SavedWorkbenchLayout> load_workbench_layout_file(const std::filesystem::path& path) {
    try {
        std::ifstream in(path, std::ios::binary);
        if (!in) return std::nullopt;
        const std::string content{std::istreambuf_iterator<char>(in), {}};
        return parse_workbench_layout(content);
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace rmlui_visual
