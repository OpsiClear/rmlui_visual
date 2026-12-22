#pragma once

#include "workbench_runtime.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class ElementDocument; }

namespace rmlui_visual {

struct HeaderMount {
    Rml::Element* root = nullptr;
    std::vector<ViewHeaderItem> items;
    // The view menu's entries, which show in the Quick Pick's menu presentation instead of the row.
    std::vector<ViewHeaderItem> menu;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> commands;
    // The box that holds an editor strip's actions at its end, or null.
    Rml::Element* actions_box = nullptr;
    Rml::Element* editor_shade = nullptr;
    Rect shade_bounds;
    Rect box;
    std::optional<ViewArea> area;
    float maximum_height = 0;
    float measured_scale = 0;
    float placed_scale = 0, cached_height = 0;
    bool visible = false, compact = false;
    bool command_center = false;
    bool menu_refused = false;
    bool panel = false, sidebar = false;
    bool editor_strip = false, active_editor = false;
    float dock_start_px = 0;

    void set_dimmed(Rml::ElementDocument& document, Rect body, const Frame& frame, bool dimmed);
    void rebuild(std::string_view mount, bool blocked);
    void sync(bool blocked);
    void position(const Frame& frame);
    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame);
    bool fit_labels(float scale);
};

struct BreadcrumbsMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    Rml::Element* root = nullptr;
    std::vector<BreadcrumbItem> items;
    std::vector<Rml::Element*> buttons;
    std::optional<std::string> activated;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame);
    void rebuild(std::string_view mount, bool blocked);
    void sync(bool blocked);
};

struct OverlayMount {
    std::uint64_t language = 0;
    float placed_scale = 0;
    bool last_blocked = false;
    Rect cached_bounds;
    Rml::Element* root = nullptr;
    OverlayWidgetSpec spec;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> button_actions;
    Rect viewport;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view id, const Frame& frame);
    void rebuild(bool blocked);
    void sync(bool blocked);
    void position(float scale, float ratio);
};

inline bool same_action_item(const ActionBarItem& a, const ActionBarItem& b) {
    return a.id == b.id && a.label == b.label && a.glyph == b.glyph &&
        a.disabled_reason == b.disabled_reason && a.enabled == b.enabled && a.selected == b.selected &&
        a.show_label == b.show_label && a.role == b.role;
}

struct ActionBarMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    bool floating = false;
    bool align_right = false;
    Rml::Element* root = nullptr;
    std::vector<ActionBarItem> items;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> commands;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame);
    void rebuild(std::string_view mount, bool blocked);
    void sync(bool blocked);
};

struct TitleBarMount {
    Rml::Element *root = nullptr, *app_icon = nullptr, *layout = nullptr, *window_group = nullptr;
    Rml::Element *minimize = nullptr, *maximize = nullptr, *close = nullptr;
    std::vector<Rml::Element*> layout_buttons;
    std::vector<State> layout_states;
    std::vector<std::string> layout_ids;
    std::string app_glyph;
    std::array<std::string, 3> labels;  // minimize, maximize or restore, close
    float width = 0;
    bool visible = false, window_controls = false, maximized = false;
    // The menu bar: one title per menu and the application menu, which stands in for all of them when collapsed.
    Rml::Element *menubar = nullptr, *application_menu = nullptr;
    std::vector<Rml::Element*> menu_titles;
    std::vector<MenuBarMenu> menus;
    std::string application_label;
    std::optional<std::size_t> open_menu;  // a menu index, or menus.size() for the application menu
    float expanded_width = 0, expanded_scale = 0;  // the titles' width when last shown, at that dp ratio
    bool collapsed = false;

    void attach(Rml::ElementDocument& document, const Options& options, const std::vector<State>& states,
        float ratio);
    void show_app_icon();
    void rebuild_menus();
    void show_collapsed(bool value, bool force = false);
    Rml::Element* menu_title(std::size_t index) const {
        return index < menu_titles.size() ? menu_titles[index] : application_menu;
    }
    // The title that stands for a menu: its own, or the application menu while collapsed.
    Rml::Element* shown_title(std::size_t index) const { return collapsed ? application_menu : menu_title(index); }
    // The index of a shown title the element belongs to: a menu, or menus.size() for the application menu.
    std::optional<std::size_t> menu_at(const Rml::Element* element) const;
    void set_open(std::optional<std::size_t> index);
    void rebuild_layout(const Options& options, const std::vector<State>& states);
    // Each layout control shows its registered control's label and enabled and selected states.
    void sync_layout(const Options& options, const std::vector<State>& states, bool force = false);
    void set_maximized(bool value);
    void set_labels(std::array<std::string, 3> next);
    bool owns(const Rml::Element* element) const;
};

} // namespace rmlui_visual
