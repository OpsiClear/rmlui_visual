#pragma once

#include "workbench_runtime.hpp"

#include "rml_document.hpp"

#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    Rect box;
    float maximum_height = 0;
    float measured_scale = 0;
    float placed_scale = 0, cached_height = 0;
    bool visible = false, compact = false;
    bool command_center = false;
    bool menu_refused = false;
    bool panel = false;

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        std::optional<unsigned> row;
        bool spacer = false, actions = false;
        const bool editor_strip = std::any_of(items.begin(), items.end(), [](const auto& item) {
            return !item.editor_tab().empty();
        });
        for (std::size_t idx = 0; idx < items.size(); ++idx) {
            const auto& item = items[idx];
            if (row != item.row) {
                if (std::exchange(actions, false)) markup += "</div>";
                if (row) markup += "</div>";
                markup += "<div class=\"view-header-row\" role=\"group\">";
                row = item.row;
                spacer = false;
            }
            if (!spacer && !command_center && (item.is_menu() || item.is_command() || item.is_order_action())) {
                markup += "<span class=\"view-header-spacer\" aria-hidden=\"true\" />";
                spacer = true;
            }
            // An editor strip's actions share one box at its end, which carries the strip's line under them.
            if (editor_strip && item.is_command() && !actions) {
                markup += "<div class=\"editor-actions\">";
                actions = true;
            }
            const auto id = escaped(view_mount_control_id(mount, item.id));
            if (item.is_title()) {
                markup += "<span id=\"" + id + "\" class=\"view-title\">" + escaped(item.title) + "</span>";
                continue;
            }
            const bool icon = glyph_is_icon(item.glyph);
            std::string classes;
            if (item.is_menu()) classes += "view-menu ";
            if (!item.view_tab().empty() || !item.editor_tab().empty() || !item.container_tab().empty()) classes += "view-tab ";
            if (!item.editor_tab().empty()) classes += "editor-tab ";
            else if (part_tab(item)) classes += icon ? "icon-tab " : "panel-tab ";
            if (item.is_command()) classes += "view-command ";
            if (item.is_order_action()) classes += "view-order ";
            if (item.stack_section()) classes += "stack-section ";
            if (!item.editor_close().empty()) {
                classes += "view-close ";
                if (idx > 0 && items[idx - 1].editor_tab() == item.editor_close() && items[idx - 1].selected)
                    classes += "active-tab ";
            }
            if (icon && !item.stack_section()) classes += "has-icon ";
            if (item.pinned) classes += "pinned ";
            if (item.dirty) classes += "dirty ";
            if (!classes.empty()) classes.pop_back();
            std::string label;
            // A section's icon glyph is its twisty, which precedes the title. A close slot holds both its pin and its
            // close icon, so pinning a tab only changes its class.
            if (item.stack_section() && icon)
                label = glyph_markup(item.glyph) + "<span class=\"section-title\">" + escaped(item.title) + "</span>";
            else if (!item.editor_close().empty() && icon)
                label = "<span class=\"pin-slot\">" + glyph_markup("$(push_pin)") +
                    "</span><span class=\"close-slot\">" + glyph_markup(item.glyph) + "</span>";
            else label = item.glyph.empty() ? escaped(item.title) : glyph_markup(item.glyph);
            if (part_tab(item) && item.editor_tab().empty()) label += "<span class=\"tab-indicator\" />";
            markup += "<button id=\"" + id + "\"" + (classes.empty() ? std::string{} : " class=\"" + classes + "\"") +
                ">" + label + "</button>";
        }
        if (actions) markup += "</div>";
        if (row) markup += "</div>";
        root->SetClass("editor-tabs", editor_strip);
        root->SetClass("stack-header", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.stack_section();
        }));
        // A row that carries a view menu is a part's title row: one 35 px line, as VS Code's part titles are.
        root->SetClass("part-title", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.is_menu() && !item.is_overflow();
        }));
        root->SetInnerRML(markup);
        Rml::ElementList boxes;
        root->GetElementsByClassName(boxes, "editor-actions");
        actions_box = boxes.empty() ? nullptr : boxes.front();
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items) buttons.push_back(root->GetElementById(view_mount_control_id(mount, item.id)));
        sync(blocked);
    }

    void sync(bool blocked) {
        root->SetClass("first-section", std::any_of(items.begin(), items.end(), [](const auto& item) {
            return item.stack_section() && item.first_section;
        }));
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            auto* button = buttons[i];
            if (item.is_title()) {
                button->SetAttribute("aria-label", item.title);
                continue;
            }
            apply_state(button, {}, {item.title, item.enabled && !blocked, item.selected, true}, true);
            button->SetClass("pinned", item.pinned);
            button->SetClass("dirty", item.dirty);
            if (!item.editor_close().empty()) {
                const bool active_pair = i > 0 && items[i - 1].editor_tab() == item.editor_close() && items[i - 1].selected;
                button->SetClass("active-tab", active_pair);
            }
            if (item.stack_section()) button->SetAttribute("aria-expanded", item.expanded);
            if (!item.enabled && !item.disabled_reason.empty())
                button->SetAttribute("data-help", item.title + " · " + item.disabled_reason);
            else if (!item.glyph.empty() && item.glyph != item.title)
                button->SetAttribute("data-help", item.title);
            else button->RemoveAttribute("data-help");
        }
    }

    void position(float ratio) {
        place(root, box, ratio);
        if (maximum_height > 0) set_px(root, "max-height", maximum_height * ratio);
        else root->RemoveProperty("max-height");
    }

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        const auto id = mount.empty() ? std::string("rmlui-view-header") : "rmlui-view-header-" + std::string(mount);
        if (document.GetElementById(id)) throw std::runtime_error("Reserved workbench mount ID: " + id);
        element->SetId(id);
        element->SetClass("workbench-view-header", true);
        if (!mount.empty()) element->SetClass("mounted", true);
        command_center = mount == command_center_mount;
        element->SetClass("command-center", command_center);
        element->SetClass("compact", compact);
        element->SetClass("panel", panel);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        position(frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        commands.clear();
        // RmlUi orders a new element among its positioned siblings in the next context update's hover pass, before
        // its styles apply, and a later change of position never reorders it. Styling the header now keeps it above
        // the parts placed before it, such as the title bar.
        document.UpdateDocument();
    }

    bool fit_labels(float scale) {
        if (!visible) return false;
        const float tab_min = design_metric(*root, "--size-tab-min") * scale;
        const float editor_tab_label = (design_metric(*root, "--size-editor-tab") - design_metric(*root, "--size-tab-close")) * scale;
        const float close_slot = design_metric(*root, "--size-tab-close") * scale;
        const float control = design_metric(*root, "--size-control") * scale;
        // A row's own padding, such as a title row's, narrows the room its items share.
        auto* first_row = root->GetFirstChild();
        float available = (first_row ? first_row : root)->GetBox().GetSize(Rml::BoxArea::Content).x;
        // So does the padding of the box that holds an editor strip's actions.
        if (actions_box) {
            const auto& actions = actions_box->GetBox();
            available -= actions.GetSize(Rml::BoxArea::Border).x - actions.GetSize(Rml::BoxArea::Content).x;
        }
        const auto width = [&](std::size_t i) {
            auto* button = buttons[i];
            const auto& box = button->GetBox();
            const float decorations = box.GetSize(Rml::BoxArea::Border).x - box.GetSize(Rml::BoxArea::Content).x;
            const float margin = box.GetSize(Rml::BoxArea::Margin).x - box.GetSize(Rml::BoxArea::Border).x;
            const auto& item = items[i];
            const auto& label = item.glyph.empty() ? item.title : item.glyph;
            // Only a glyph that is exactly one token is an icon. A title and other glyphs show literally. A section
            // shows its twisty icon before its title.
            const auto parts = parse_icon_label(item.glyph);
            const bool icon = parts.size() == 1 && !parts.front().icon.empty();
            const bool upper = item.is_title() || item.stack_section() || (part_tab(item) && item.editor_tab().empty());
            std::string text = icon ? (item.stack_section() ? item.title : std::string{}) : label;
            if (upper) text = uppercase(std::move(text));
            const float icon_width = icon ? design_metric(*root, "--size-icon-s") * scale : 0.f;
            const float ink = static_cast<float>(Rml::ElementUtilities::GetStringWidth(button, text)) + icon_width;
            const float label_width = ink + decorations + 1;
            // An action's icon button is a control-size square.
            const bool action = item.is_menu() || item.is_command() || item.is_order_action();
            const float least = !items[i].editor_tab().empty() ? editor_tab_label :
                !items[i].editor_close().empty() ? close_slot : icon && action ? control : 0.f;
            return std::pair{std::max(label_width, least), margin};
        };
        bool changed = false;
        if (command_center && items.size() == 2) {
            const auto [ideal, margin] = width(1);
            const float right = std::clamp(ideal, control, std::max(control, available * .52f));
            changed |= set_px(buttons[0], "width", std::max(1.f, available - right - width(0).second - margin));
            changed |= set_px(buttons[1], "width", right);
            return changed;
        }
        // A part's title row always fits on one line, omitting the tabs its view menu then lists.
        if (!compact && !root->IsClassSet("part-title")) {
            for (std::size_t i = 0; i < buttons.size(); ++i) {
                const auto [ideal, margin] = width(i);
                changed |= set_px(buttons[i], "width", std::max(1.f, std::min(available - margin, ideal)));
            }
            return changed;
        }
        for (std::size_t first = 0; first < items.size();) {
            std::size_t end = first + 1;
            while (end < items.size() && items[end].row == items[first].row) ++end;
            struct Choice { std::size_t index; float width, margin; };
            std::vector<Choice> row;
            for (auto i = first; i < end; ++i) {
                if (!items[i].editor_close().empty()) {
                    buttons[i]->SetClass("overflowed", true);
                    continue;
                }
                const auto [ideal, margin] = width(i);
                row.push_back({i, ideal, margin});
            }
            std::stable_sort(row.begin(), row.end(), [&](const auto& a, const auto& b) {
                // The menu keeps its place first, then the selected view's tab, then the container's tab or title. An
                // editor strip's actions stay with its overflow, so tabs move into the overflow first.
                const auto rank = [&](auto i) {
                    const auto& item = items[i];
                    if (item.is_menu() || (item.is_order_action() && !item.glyph.empty())) return 0;
                    if (item.is_command() && actions_box) return 0;
                    if (item.selected && item.container_tab().empty()) return 1;
                    return item.selected || item.is_title() ? 2 : 3;
                };
                return rank(a.index) < rank(b.index);
            });
            const auto fit_row = [&](bool show_overflow) {
                float remaining = available;
                bool omitted = false, first_visible = true;
                for (const auto& item : row) {
                    const auto& control = items[item.index];
                    auto* button = buttons[item.index];
                    if (control.is_overflow() && !show_overflow) {
                        button->SetClass("overflowed", true);
                        continue;
                    }
                    const auto next = item.index + 1;
                    const bool pair = next < end && !control.editor_tab().empty() &&
                        items[next].editor_close() == control.editor_tab();
                    const auto [close_width, close_margin] = pair ? width(next) : std::pair{0.f, 0.f};
                    const bool room_for_close = pair && remaining - item.margin - close_width - close_margin >=
                        std::min(item.width, tab_close_room_dp * scale);
                    const auto close_space = room_for_close ? close_width + close_margin : 0.f;
                    const float fitted = std::min(item.width, remaining - item.margin - close_space);
                    const bool fits = fitted >= std::min(item.width, tab_min) || first_visible;
                    button->SetClass("overflowed", !fits);
                    if (pair) buttons[next]->SetClass("overflowed", !(fits && room_for_close));
                    if (fits) {
                        const float display_width = std::max(1.f, fitted);
                        set_px(button, "width", display_width);
                        if (room_for_close) set_px(buttons[next], "width", close_width);
                        remaining -= display_width + item.margin + close_space;
                        first_visible = false;
                    } else if (!control.is_overflow()) omitted = true;
                }
                return omitted;
            };
            const bool omitted = fit_row(false);
            if (omitted && std::any_of(row.begin(), row.end(), [&](const auto& item) { return items[item.index].is_overflow(); }))
                fit_row(true);
            changed = true;
            first = end;
        }
        return changed;
    }
};

// The choices a header's overflow omits: its tabs that do not fit, the selected one checked, then its actions that do
// not fit, each under its own ID so a choice dispatches like the button. A menu shows the change of group as a
// separator.
std::vector<CommandContribution> overflow_entries(const HeaderMount& header);

struct BreadcrumbsMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    Rml::Element* root = nullptr;
    std::vector<BreadcrumbItem> items;
    std::vector<Rml::Element*> buttons;
    std::optional<std::string> activated;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        const auto id = "rmlui-breadcrumbs-" + std::string(mount);
        element->SetId(id);
        element->SetClass("workbench-breadcrumbs", true);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        place(root, box, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        activated.reset();
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i > 0)
                markup += "<span class=\"breadcrumb-sep\" aria-hidden=\"true\">" + glyph_markup("$(chevron_right)") +
                    "</span>";
            const auto& item = items[i];
            const auto id = breadcrumb_control_id(mount, item.id);
            markup += "<button id=\"" + escaped(id) + "\" class=\"breadcrumb-item\">" + escaped(item.label) + "</button>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items)
            buttons.push_back(root->GetElementById(breadcrumb_control_id(mount, item.id)));
        sync(blocked);
    }

    void sync(bool blocked) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            apply_state(buttons[i], {}, {item.detail.empty() ? item.label : item.label + " · " + item.detail,
                item.enabled && !blocked, false, true}, true);
        }
    }
};

struct OverlayMount {
    float placed_scale = 0;
    bool last_blocked = false;
    Rect cached_bounds;
    Rml::Element* root = nullptr;
    OverlayWidgetSpec spec;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> button_actions;
    Rect viewport;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view id, const Frame& frame) {
        auto element = document.CreateElement("div");
        element->SetId("rmlui-overlay-" + std::string(id));
        element->SetClass("workbench-overlay", true);
        root = document.AppendChild(std::move(element));
        rebuild(frame.blocked);
        position(frame.scale, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(bool blocked) {
        placed_scale = 0;
        root->SetClass("warning", spec.severity == OverlaySeverity::Warning);
        root->SetClass("error", spec.severity == OverlaySeverity::Error);
        const char* severity = spec.severity == OverlaySeverity::Error ? "$(error)" :
            spec.severity == OverlaySeverity::Warning ? "$(warning)" : "$(info)";
        std::string markup = "<div class=\"overlay-head\">" + glyph_markup(severity) +
            "<span class=\"overlay-title\">" + escaped(spec.title) + "</span>";
        if (spec.dismissible) {
            markup += "<button id=\"" + escaped(overlay_control_id(spec.id)) +
                "\" class=\"overlay-close has-icon\">" + glyph_markup("$(close)") + "</button>";
        }
        markup += "</div>";
        if (!spec.message.empty()) markup += "<div class=\"overlay-message\">" + escaped(spec.message) + "</div>";
        if (!spec.actions.empty()) {
            markup += "<div class=\"overlay-actions\">";
            for (const auto& action : spec.actions) {
                markup += "<button id=\"" + escaped(overlay_control_id(spec.id, action.id)) + "\"" +
                    (action.primary ? " class=\"primary\"" : "") + ">" + escaped(action.label) + "</button>";
            }
            markup += "</div>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        button_actions.clear();
        if (spec.dismissible) {
            buttons.push_back(root->GetElementById(overlay_control_id(spec.id)));
            button_actions.emplace_back();
        }
        for (const auto& action : spec.actions) {
            buttons.push_back(root->GetElementById(overlay_control_id(spec.id, action.id)));
            button_actions.push_back(action.id);
        }
        sync(blocked);
    }

    void sync(bool blocked) {
        std::size_t idx = 0;
        if (spec.dismissible) apply_state(buttons[idx++], {}, {"Close", !blocked, false, true}, true);
        for (const auto& action : spec.actions)
            apply_state(buttons[idx++], {}, {action.label, action.enabled && !blocked, action.primary, true}, true);
    }

    void position(float scale, float ratio) {
        if (!root || !visible) return;
        const float pad = 12.f * scale;
        if (spec.anchor == OverlayAnchor::Explicit) {
            place(root, spec.explicit_rect, ratio);
            return;
        }
        root->RemoveProperty("left");
        root->RemoveProperty("top");
        root->RemoveProperty("width");
        root->RemoveProperty("height");
        root->GetOwnerDocument()->UpdateDocument();
        const auto box = root->GetBox().GetSize(Rml::BoxArea::Border);
        const float w = box.x > 0 ? box.x / ratio : 280.f * scale;
        const float h = box.y > 0 ? box.y / ratio : 80.f * scale;
        float x = viewport.x + pad;
        float y = viewport.y + pad;
        switch (spec.anchor) {
        case OverlayAnchor::TopRight:
            x = std::max(viewport.x + pad, viewport.x + viewport.width - w - pad);
            break;
        case OverlayAnchor::BottomRight:
            x = std::max(viewport.x + pad, viewport.x + viewport.width - w - pad);
            y = std::max(viewport.y + pad, viewport.y + viewport.height - h - pad);
            break;
        case OverlayAnchor::BottomLeft:
            y = std::max(viewport.y + pad, viewport.y + viewport.height - h - pad);
            break;
        case OverlayAnchor::Center:
            x = viewport.x + std::max(0.f, (viewport.width - w) * 0.5f);
            y = viewport.y + std::max(0.f, (viewport.height - h) * 0.5f);
            break;
        case OverlayAnchor::TopLeft:
        case OverlayAnchor::Explicit:
            break;
        }
        set_px(root, "left", x * ratio);
        set_px(root, "top", y * ratio);
    }
};

struct ActionBarMount {
    float placed_scale = 0, cached_height = 0;
    bool last_blocked = false;
    Rml::Element* root = nullptr;
    std::vector<ActionBarItem> items;
    std::vector<Rml::Element*> buttons;
    std::vector<std::string> commands;
    Rect box;
    bool visible = false;

    void attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
        auto element = document.CreateElement("div");
        element->SetId("rmlui-action-bar-" + std::string(mount));
        element->SetClass("workbench-action-bar", true);
        root = document.AppendChild(std::move(element));
        rebuild(mount, frame.blocked);
        place(root, box, frame.framebuffer_scale);
        if (!visible) root->SetProperty("display", "none");
        commands.clear();
        // Styled before the next hover pass orders it, as HeaderMount::attach explains.
        document.UpdateDocument();
    }

    void rebuild(std::string_view mount, bool blocked) {
        placed_scale = 0;
        std::string markup;
        for (const auto& item : items) {
            const auto id = "action-bar:" + std::string(mount) + ":" + item.id;
            markup += "<button id=\"" + escaped(id) + "\"" + (glyph_is_icon(item.glyph) ? " class=\"has-icon\"" : "") + ">" +
                (item.glyph.empty() ? escaped(item.label) : glyph_markup(item.glyph)) + "</button>";
        }
        root->SetInnerRML(markup);
        buttons.clear();
        buttons.reserve(items.size());
        for (const auto& item : items)
            buttons.push_back(root->GetElementById("action-bar:" + std::string(mount) + ":" + item.id));
        sync(blocked);
    }

    void sync(bool blocked) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& item = items[i];
            apply_state(buttons[i], {}, {item.label, item.enabled && !blocked, item.selected, true}, true);
            if (!item.enabled && !item.disabled_reason.empty())
                buttons[i]->SetAttribute("data-help", item.label + " · " + item.disabled_reason);
            else if (!item.glyph.empty() && item.glyph != item.label)
                buttons[i]->SetAttribute("data-help", item.label);
            else buttons[i]->RemoveAttribute("data-help");
        }
    }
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

    static std::string window_button(const char* id, const char* part, const char* icon) {
        return std::string("<button id=\"") + id + "\" class=\"title-bar-button window-control " + part +
            " has-icon\">" + glyph_markup(icon) + "</button>";
    }

    static const Control& control(const Options& options, std::string_view id) {
        return *std::find_if(options.controls.begin(), options.controls.end(),
            [&](const auto& candidate) { return candidate.id == id; });
    }

    void attach(Rml::ElementDocument& document, const Options& options, const std::vector<State>& states,
            float ratio) {
        for (const char* id : {title_bar_id, window_minimize_id, window_maximize_id, window_close_id})
            if (document.GetElementById(id))
                throw std::runtime_error(std::string("Reserved workbench element ID: ") + id);
        auto element = document.CreateElement("div");
        element->SetId(title_bar_id);
        element->SetClass("workbench-title-bar", true);
        // RmlUi stacks positioned siblings in document order, so the bar goes first and every other part, the command
        // center and the header mounts a reload attaches before it among them, stays above it.
        auto* first = document.GetFirstChild();
        root = first ? document.InsertBefore(std::move(element), first) : document.AppendChild(std::move(element));
        root->SetInnerRML("<span class=\"title-bar-app-icon\" aria-hidden=\"true\" />"
            "<div class=\"title-bar-menubar\" role=\"menubar\" />"
            "<span class=\"title-bar-spacer\" /><div class=\"title-bar-layout\" role=\"group\" />"
            "<div class=\"title-bar-window\">" + window_button(window_minimize_id, "window-minimize", "$(minimize)") +
            window_button(window_maximize_id, "window-maximize", "$(crop_square)") +
            window_button(window_close_id, "window-close", "$(close)") + "</div>");
        app_icon = child_with_class(root, "title-bar-app-icon");
        menubar = child_with_class(root, "title-bar-menubar");
        layout = child_with_class(root, "title-bar-layout");
        window_group = child_with_class(root, "title-bar-window");
        minimize = document.GetElementById(window_minimize_id);
        maximize = document.GetElementById(window_maximize_id);
        close = document.GetElementById(window_close_id);
        show_app_icon();
        rebuild_menus();
        rebuild_layout(options, states);
        window_group->SetClass("hidden", !window_controls);
        const bool restore = std::exchange(maximized, false);
        set_maximized(restore);
        set_labels(std::exchange(labels, {}));
        if (width > 0) set_px(root, "width", width * ratio);
        if (!visible) root->SetProperty("display", "none");
    }

    void show_app_icon() {
        app_icon->SetInnerRML(glyph_markup(app_glyph));
        if (app_glyph.empty()) app_icon->SetProperty("display", "none");
        else app_icon->RemoveProperty("display");
    }

    void rebuild_menus() {
        std::string markup;
        const auto title = [&](const std::string& id, const char* kind) {
            return "<button id=\"" + escaped(id) + "\" class=\"title-bar-button menubar-title" + kind +
                "\" role=\"menuitem\" aria-haspopup=\"true\"";
        };
        for (const auto& menu : menus)
            markup += title(menu_bar_title(menu.id), "") + " aria-label=\"" + escaped(menu.title) + "\">" +
                escaped(menu.title) + "</button>";
        if (!menus.empty())
            markup += title(application_menu_id, " menubar-more has-icon") + " aria-label=\"" +
                escaped(application_label) + "\">" + glyph_markup("$(menu)") + "</button>";
        menubar->SetInnerRML(markup);
        menu_titles.clear();
        for (const auto& menu : menus) menu_titles.push_back(menubar->GetElementById(menu_bar_title(menu.id)));
        application_menu = menus.empty() ? nullptr : menubar->GetElementById(application_menu_id);
        expanded_width = expanded_scale = 0;
        show_collapsed(collapsed, true);
    }

    void show_collapsed(bool value, bool force = false) {
        if (collapsed == value && !force) return;
        collapsed = value;
        for (auto* title : menu_titles) {
            if (value) title->SetProperty("display", "none");
            else title->RemoveProperty("display");
        }
        if (!application_menu) return;
        if (value) application_menu->RemoveProperty("display");
        else application_menu->SetProperty("display", "none");
        set_open(open_menu);
    }

    Rml::Element* menu_title(std::size_t index) const {
        return index < menu_titles.size() ? menu_titles[index] : application_menu;
    }

    // The title that stands for a menu: its own, or the application menu while collapsed.
    Rml::Element* shown_title(std::size_t index) const { return collapsed ? application_menu : menu_title(index); }

    // The index of a shown title the element belongs to: a menu, or menus.size() for the application menu.
    std::optional<std::size_t> menu_at(const Rml::Element* element) const {
        if (!menubar || !belongs_to(element, menubar)) return {};
        if (application_menu && collapsed && belongs_to(element, application_menu)) return menus.size();
        for (std::size_t i = 0; i < menu_titles.size() && !collapsed; ++i)
            if (belongs_to(element, menu_titles[i])) return i;
        return {};
    }

    void set_open(std::optional<std::size_t> index) {
        open_menu = index;
        auto* open = index ? shown_title(*index) : nullptr;
        for (std::size_t i = 0; i <= menu_titles.size(); ++i)
            if (auto* title = menu_title(i)) title->SetClass("open", title == open);
    }

    void rebuild_layout(const Options& options, const std::vector<State>& states) {
        std::string markup;
        for (const auto& id : layout_ids) {
            const auto& glyph = control(options, id).glyph;
            markup += "<button id=\"" + escaped(title_bar_control(id)) +
                "\" class=\"title-bar-button title-bar-layout-control" + (glyph_is_icon(glyph) ? " has-icon" : "") +
                "\">" + glyph_markup(glyph) + "</button>";
        }
        layout->SetInnerRML(markup);
        layout_buttons.clear();
        for (const auto& id : layout_ids) layout_buttons.push_back(layout->GetElementById(title_bar_control(id)));
        layout_states.assign(layout_ids.size(), {});
        sync_layout(options, states, true);
    }

    // Each layout control shows its registered control's label and enabled and selected states.
    void sync_layout(const Options& options, const std::vector<State>& states, bool force = false) {
        for (std::size_t i = 0; i < layout_ids.size(); ++i) {
            const auto index = static_cast<std::size_t>(&control(options, layout_ids[i]) - options.controls.data());
            const auto& state = states[index];
            apply_state(layout_buttons[i], layout_states[i], {state.label, state.enabled, state.selected, true}, force);
            layout_states[i] = {state.label, state.enabled, state.selected, true};
        }
    }

    void set_maximized(bool value) {
        if (maximized == value) return;
        maximized = value;
        maximize->SetInnerRML(glyph_markup(value ? "$(filter_none)" : "$(crop_square)"));
    }

    void set_labels(std::array<std::string, 3> next) {
        Rml::Element* const buttons[] = {minimize, maximize, close};
        for (std::size_t i = 0; i < next.size(); ++i) {
            if (labels[i] == next[i]) continue;
            buttons[i]->SetAttribute("aria-label", next[i]);
            buttons[i]->SetAttribute("title", next[i]);
        }
        labels = std::move(next);
    }

    bool owns(const Rml::Element* element) const { return root && belongs_to(element, root); }
};

} // namespace rmlui_visual
