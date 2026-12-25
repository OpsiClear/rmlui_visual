#pragma once

#include <rmlui_visual/views.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

// Portable JSON persistence for workbench dock positions, panel alignment,
// area collapse states, and sidebar/panel size fractions.
struct SavedWorkbenchLayout {
    SideBarPosition sidebar_position = SideBarPosition::Left;
    PanelPosition panel_position = PanelPosition::Bottom;
    PanelAlignment panel_alignment = PanelAlignment::FullWidth;
    ActivityBarPosition activity_bar_position = ActivityBarPosition::Side;
    bool primary_collapsed = false;
    bool secondary_collapsed = false;
    bool panel_collapsed = false;
    std::optional<double> primary_width_dp;
    std::optional<double> secondary_width_dp;
    std::optional<double> panel_height_dp;
    std::optional<double> panel_fraction;
};

// Captures the persistable layout fields from a ViewLayout.
SavedWorkbenchLayout capture_workbench_layout(const ViewLayout& layout,
    std::optional<double> primary_width_dp = std::nullopt,
    std::optional<double> secondary_width_dp = std::nullopt,
    std::optional<double> panel_height_dp = std::nullopt);

// Applies persisted layout fields to a ViewLayout, ignoring unknown or invalid fields.
void apply_workbench_layout(ViewLayout& layout, const SavedWorkbenchLayout& saved);

// Serializes to a schema-versioned JSON object string.
std::string serialize_workbench_layout(const SavedWorkbenchLayout& saved);

// Parses a JSON string written by serialize_workbench_layout(). Returns nullopt on invalid input.
std::optional<SavedWorkbenchLayout> parse_workbench_layout(std::string_view json);

// Atomic file helpers returning true on success (never throw on I/O errors).
bool save_workbench_layout_file(const std::filesystem::path& path, const SavedWorkbenchLayout& saved);
std::optional<SavedWorkbenchLayout> load_workbench_layout_file(const std::filesystem::path& path);

} // namespace rmlui_visual
