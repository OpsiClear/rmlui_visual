#include "workbench_mounts.hpp"

#include <rmlui_visual/locale.hpp>

#include "rml_document.hpp"

#include <RmlUi/Core/ElementDocument.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

void HeaderMount::set_dimmed(Rml::ElementDocument& document, Rect body, const Frame& frame, bool dimmed) {
    if (!dimmed && !editor_shade) return;
    root->SetClass("dimmed", dimmed);
    if (!dimmed) {
        document.RemoveChild(editor_shade);
        editor_shade = nullptr;
        return;
    }
    if (!editor_shade) {
        auto shade = document.CreateElement("div");
        shade->SetClass("workbench-editor-shade", true);
        shade->SetAttribute("aria-hidden", "true");
        editor_shade = document.AppendChild(std::move(shade));
    }
    shade_bounds = body;
    // Leave the host's perimeter (including high-contrast focus outlines) unobscured.
    const float inset = design_metric(document, "--border-indicator") * frame.scale;
    if (body.width <= 2 * inset || body.height <= 2 * inset) {
        editor_shade->SetProperty("display", "none");
        return;
    }
    editor_shade->RemoveProperty("display");
    place(editor_shade, {body.x + inset, body.y + inset, body.width - 2 * inset, body.height - 2 * inset},
        frame.framebuffer_scale);
}

void HeaderMount::rebuild(std::string_view mount, bool blocked) {
    placed_scale = 0;
    std::string markup;
    std::optional<unsigned> row;
    bool spacer = false, actions = false, containers = false;
    // Count the whole strip, including tabs that will move into overflow or a separate pinned row.
    std::size_t tab_count = 0;
    editor_strip = false;
    for (const auto& item : items) {
        const bool editor = !item.editor_tab().empty();
        editor_strip |= editor;
        if (editor || part_tab(item)) ++tab_count;
    }
    for (const auto& item : items) {
        if (row != item.row) {
            if (std::exchange(actions, false)) markup += "</div>";
            if (editor_strip && row && !spacer) markup += "<span class=\"view-header-spacer\" aria-hidden=\"true\" />";
            if (row) markup += "</div>";
            markup += "<div class=\"view-header-row\" role=\"group\">";
            row = item.row;
            spacer = false;
            containers = false;
        }
        const bool command = item.is_command();
        const bool toggle = command && item.command_role == ToolbarRole::Toggle;
        if (!spacer && !command_center && (item.is_menu() || command || item.is_order_action())) {
            markup += "<span class=\"view-header-spacer\" aria-hidden=\"true\" />";
            spacer = true;
        }
        if (editor_strip && command && !actions) {
            markup += "<div class=\"editor-actions\">";
            actions = true;
        }
        const auto id = escaped(view_mount_control_id(mount, item.id));
        if (item.is_title()) {
            markup += "<span id=\"" + id + "\" class=\"view-title\" role=\"heading\" aria-level=\"2\">" +
                escaped(uppercase(item.title)) + "</span>";
            continue;
        }
        const bool icon = glyph_is_icon(item.glyph);
        const bool editor = !item.editor_tab().empty();
        const bool tab = editor || part_tab(item);
        if (!item.container_tab().empty()) containers = true;
        if (containers && !editor_strip && !item.view_tab().empty() && !item.stack_section()) {
            // A zero-width slot stays at the first visible view's edge even when earlier views overflow.
            markup += "<span class=\"tab-group-anchor\" aria-hidden=\"true\"><span class=\"tab-group-divider\" /></span>";
            containers = false;
        }
        std::string classes;
        if (item.is_menu()) classes += "view-menu ";
        if (tab) {
            classes += "view-tab ";
            classes += editor ? "editor-tab " : icon ? "icon-tab " : "panel-tab ";
        }
        if (command) classes += "view-command ";
        if (toggle) classes += "view-toggle ";
        if (item.is_order_action()) classes += "view-order ";
        if (item.stack_section()) classes += "stack-section ";
        if (!item.editor_close().empty()) classes += "view-close ";
        if (icon && !item.stack_section()) classes += "has-icon ";
        if (!classes.empty()) classes.pop_back();
        markup += "<button id=\"" + id + "\"" + (classes.empty() ? std::string{} : " class=\"" + classes + "\"") + ">";
        // Only the title shrinks. Keep its decorations mounted so pinning or saving doesn't replace a focused tab.
        if (editor && !icon) {
            static const auto pin = glyph_markup("$(push_pin)");
            markup += "<span class=\"tab-pin\" aria-hidden=\"true\">" + pin + "</span>";
        }
        if (tab && !icon) markup += "<span class=\"tab-title\">";
        const auto caption = item.stack_section() ? uppercase(item.title) : item.title;
        markup += item.glyph.empty() ? escaped(caption) : glyph_markup(item.glyph);
        if (tab && !icon) markup += "</span>";
        if (item.stack_section() && icon)
            markup += "<span class=\"section-title\">" + escaped(caption) + "</span>";
        if (editor) markup += "<span class=\"tab-modified\" aria-hidden=\"true\">*</span>";
        if (tab && tab_count > 1) markup += "<span class=\"tab-indicator\" aria-hidden=\"true\" />";
        if (toggle && icon) markup += "<span class=\"title-bar-indicator\" aria-hidden=\"true\" />";
        markup += "</button>";
    }
    if (actions) markup += "</div>";
    if (row) markup += "</div>";
    root->SetClass("tab-strip", tab_count != 0);
    root->SetClass("editor-tabs", editor_strip);
    root->SetClass("stack-header", std::any_of(items.begin(), items.end(), [](const auto& item) {
        return item.stack_section();
    }));
    // An overflow button alone doesn't make an editor strip a part title.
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

void HeaderMount::sync(bool blocked) {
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
        apply_state(button, {}, {item.title, item.enabled && !blocked, item.selected, true}, true,
            item.is_command() ? item.command_role : ToolbarRole::Legacy);
        const auto tool = item.is_command() ? item.command_id() : item.container_tab();
        if (!tool.empty()) button->SetAttribute("data-tool", std::string(tool));
        if (!item.container_tab().empty()) {
            // The active view alone carries the selection accent when both levels share a row.
            const bool hint = item.selected && std::any_of(items.begin(), items.end(), [&](const auto& tab) {
                return tab.row == item.row && tab.selected && !tab.view_tab().empty() && !tab.stack_section();
            });
            button->SetClass("container-hint", hint);
        }
        button->SetClass("pinned", item.pinned);
        button->SetClass("dirty", item.dirty);
        if (item.editor) {
            button->SetClass("preview", item.preview);
            button->SetClass("marked", item.marked);
            button->SetAttribute("aria-selected", item.selected || item.marked);
        }
        if (item.stack_section()) button->SetAttribute("aria-expanded", item.expanded);
        if (!item.enabled && !item.disabled_reason.empty())
            button->SetAttribute("data-help", item.title + " · " + item.disabled_reason);
        else if (!item.help.empty()) button->SetAttribute("data-help", item.help);
        else if ((!item.glyph.empty() && item.glyph != item.title) || item.pinned_sizing == PinnedTabSizing::Shrink)
            button->SetAttribute("data-help", item.title);
        else button->RemoveAttribute("data-help");
    }
}

void HeaderMount::position(const Frame& frame) {
    const float ratio = frame.framebuffer_scale;
    const float scale = frame.scale * ratio;
    place(root, box, ratio);
    if (sidebar && root->IsClassSet("part-title")) {
        const float room = box.width * ratio - design_metric(*root, "--size-control") * scale;
        const float inset = std::clamp(room * .5f, 0.f, design_metric(*root, "--space-3") * scale);
        auto* row = root->GetFirstChild();
        set_px(row, "padding-left", inset);
        set_px(row, "padding-right", inset);
    }
    if (editor_strip) {
        const float inset = design_metric(*root, "--space-3") * scale;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i && items[i - 1].row == items[i].row) continue;
            if (items[i].editor_tab().empty()) continue;
            if (dock_start_px > 0 && !items[i].pinned)
                set_px(buttons[i], "padding-left", std::max(0.f, inset - dock_start_px));
            else buttons[i]->RemoveProperty("padding-left");
        }
    }
    if (maximum_height > 0) set_px(root, "max-height", maximum_height * ratio);
    else root->RemoveProperty("max-height");
}

void HeaderMount::attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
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
    if (editor_shade) {
        editor_shade = nullptr;
        set_dimmed(document, shade_bounds, frame, true);
    }
    rebuild(mount, frame.blocked);
    position(frame);
    if (!visible) root->SetProperty("display", "none");
    commands.clear();
    // RmlUi orders a new element among its positioned siblings in the next context update's hover pass, before
    // its styles apply, and a later change of position never reorders it. Styling the header now keeps it above
    // the parts placed before it, such as the title bar.
    document.UpdateDocument();
}

bool HeaderMount::fit_labels(float scale) {
    if (!visible) return false;
    const float tab_min = design_metric(*root, "--size-tab-min") * scale;
    const float editor_tab_label = (design_metric(*root, "--size-editor-tab") - design_metric(*root, "--size-tab-close")) * scale;
    const float close_slot = design_metric(*root, "--size-tab-close") * scale;
    const float control = design_metric(*root, "--size-control") * scale;
    // A row's own padding, such as a title row's, narrows the room its items share.
    auto* first_row = root->GetFirstChild();
    const float row_width = (first_row ? first_row : root)->GetBox().GetSize(Rml::BoxArea::Content).x;
    // Reserve the header gaps, not a second button: Close lives in the layout menu when space is tight.
    const float clearance = sidebar ? std::min(2 * design_metric(*root, "--space-2") * scale, row_width * .04f) : 0.f;
    // Standalone headings occupy the host's label slot even when the active caption changes.
    if (items.size() == 1 && items.front().is_title())
        return set_px(buttons.front(), "width", std::max(1.f, row_width));
    float available = row_width;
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
        if (item.pinned_sizing == PinnedTabSizing::Compact) return std::pair{tab_min, margin};
        const auto& label = item.glyph.empty() ? item.title : item.glyph;
        // Only a glyph that is exactly one token is an icon. A title and other glyphs show literally. A section
        // shows its twisty icon before its title.
        const bool icon = glyph_is_icon(item.glyph);
        float ink = icon ? design_metric(*root, "--size-icon-s") * scale : 0.f;
        if (icon && item.stack_section())
            ink += 2.f * design_metric(*root, "--space-1") * scale + 3.f * scale;
        if (item.is_title() || item.stack_section())
            ink += Rml::ElementUtilities::GetStringWidth(button, uppercase(icon ? item.title : label));
        else if (!icon) ink += Rml::ElementUtilities::GetStringWidth(button, label);
        if (!item.editor_tab().empty()) {
            if (item.pinned && !icon)
                ink += (design_metric(*root, "--size-icon-s") + design_metric(*root, "--space-2")) * scale;
            if (item.dirty)
                ink += Rml::ElementUtilities::GetStringWidth(button, "*") + design_metric(*root, "--space-1") * scale;
        }
        const float label_width = ink + decorations + 1;
        if (item.pinned_sizing == PinnedTabSizing::Shrink)
            return std::pair{std::clamp(label_width, tab_min, std::max(tab_min, (editor_tab_label + tab_min) / 2)), margin};
        // An action's icon button is a control-size square.
        const bool action = item.is_menu() || item.is_command() || item.is_order_action();
        // Deduct the same stroke from the first tab's minimum as from its leading padding.
        // The close slot and every subsequent tab then keep their original positions.
        const bool leading = !item.pinned && (!i || items[i - 1].row != item.row);
        const float least = !item.editor_tab().empty() ? editor_tab_label - (leading ? dock_start_px : 0.f) :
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
    bool previous_row_omitted = false;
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
            // The Panel menu recovers omitted tabs but not its commands. Reserve action
            // slots before fitting tab labels, just as on an editor strip.
            const auto rank = [&](auto i) {
                const auto& item = items[i];
                if (item.is_menu() || (item.is_order_action() && !item.glyph.empty())) return 0;
                if (item.is_command() && (actions_box || panel)) return 1;
                if (item.selected && item.container_tab().empty()) return 2;
                return item.selected || item.is_title() ? 3 : 4;
            };
            return rank(a.index) < rank(b.index);
        });
        const bool has_menu = std::any_of(row.begin(), row.end(), [&](const auto& item) {
            return items[item.index].is_menu();
        });
        const auto fit_row = [&](bool show_overflow) {
            float remaining = end == items.size() ? available : row_width;
            bool omitted = false, first_visible = true;
            bool visible_container = false, visible_view = false;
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
                // The label and its close action enter the overflow together.
                const auto close_space = close_width + close_margin;
                const bool whole = has_menu && !control.selected && part_tab(control);
                const float fitted = std::min(item.width, remaining - item.margin - close_space - (whole ? clearance : 0.f));
                const bool fits = fitted >= (whole ? item.width : std::min(item.width, tab_min)) ||
                    (first_visible && !pair && !whole);
                button->SetClass("overflowed", !fits);
                if (pair) buttons[next]->SetClass("overflowed", !fits);
                if (fits) {
                    const float display_width = std::max(1.f, fitted);
                    set_px(button, "width", display_width);
                    if (pair) set_px(buttons[next], "width", close_width);
                    remaining -= display_width + item.margin + close_space;
                    first_visible = false;
                    if (!editor_strip) {
                        visible_container |= !control.container_tab().empty();
                        visible_view |= !control.view_tab().empty() && !control.stack_section();
                    }
                } else if (!control.is_overflow()) omitted = true;
            }
            if (!editor_strip)
                buttons[first]->GetParentNode()->SetClass("mixed-tabs", visible_container && visible_view);
            return omitted;
        };
        const bool omitted = fit_row(false);
        // One More Editors button on the last row serves both rows.
        if ((omitted || previous_row_omitted) && std::any_of(row.begin(), row.end(),
                [&](const auto& item) { return items[item.index].is_overflow(); })) fit_row(true);
        if (end < items.size() && !items[first].editor_tab().empty()) previous_row_omitted |= omitted;
        changed = true;
        first = end;
    }
    return changed;
}

void BreadcrumbsMount::attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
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

void BreadcrumbsMount::rebuild(std::string_view mount, bool blocked) {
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

void BreadcrumbsMount::sync(bool blocked) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        apply_state(buttons[i], {}, {item.detail.empty() ? item.label : item.label + " · " + item.detail,
            item.enabled && !blocked, false, true}, true);
    }
}

void OverlayMount::attach(Rml::ElementDocument& document, std::string_view id, const Frame& frame) {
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

void OverlayMount::rebuild(bool blocked) {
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

void OverlayMount::sync(bool blocked) {
    std::size_t idx = 0;
    if (spec.dismissible) apply_state(buttons[idx++], {}, {localize("Close"), !blocked, false, true}, true);
    for (const auto& action : spec.actions)
        apply_state(buttons[idx++], {}, {action.label, action.enabled && !blocked, action.primary, true}, true);
}

void OverlayMount::position(float scale, float ratio) {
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
    const float max_w = std::max(1.f, std::min(design_metric(*root, "--size-popup-max") * scale, viewport.width - 2.f * pad));
    const float max_h = std::max(1.f, viewport.height - 2.f * pad);
    set_px(root, "max-width", max_w * ratio);
    set_px(root, "max-height", max_h * ratio);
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

void ActionBarMount::attach(Rml::ElementDocument& document, std::string_view mount, const Frame& frame) {
    auto element = document.CreateElement("div");
    element->SetId("rmlui-action-bar-" + std::string(mount));
    element->SetClass("workbench-action-bar", true);
    element->SetClass("floating", floating);
    root = document.AppendChild(std::move(element));
    rebuild(mount, frame.blocked);
    place(root, box, frame.framebuffer_scale);
    if (floating) {
        root->RemoveProperty("width");
        root->RemoveProperty("height");
        if (box.width > 0.f) set_px(root, "max-width", box.width * frame.framebuffer_scale);
    }
    if (!visible) root->SetProperty("display", "none");
    commands.clear();
    // Styled before the next hover pass orders it, as HeaderMount::attach explains.
    document.UpdateDocument();
}

void ActionBarMount::rebuild(std::string_view mount, bool blocked) {
    placed_scale = 0;
    std::string markup;
    for (const auto& item : items) {
        const auto id = "action-bar:" + std::string(mount) + ":" + item.id;
        const bool icon_only = !item.show_label && glyph_is_icon(item.glyph);
        const bool icon_and_label = item.show_label && !item.glyph.empty() && !item.label.empty();
        std::string cls;
        if (icon_and_label) cls = " class=\"has-icon-label\"";
        else if (icon_only) cls = " class=\"has-icon\"";
        std::string content;
        if (icon_and_label) {
            content = glyph_markup(item.glyph) + "<span class=\"action-label\">" + escaped(item.label) + "</span>";
        } else {
            content = item.glyph.empty() ? escaped(item.label) : glyph_markup(item.glyph);
        }
        markup += "<button id=\"" + escaped(id) + "\"" + cls + ">" + content + "</button>";
    }
    root->SetInnerRML(markup);
    buttons.clear();
    buttons.reserve(items.size());
    for (const auto& item : items)
        buttons.push_back(root->GetElementById("action-bar:" + std::string(mount) + ":" + item.id));
    sync(blocked);
}

void ActionBarMount::sync(bool blocked) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        apply_state(buttons[i], {}, {item.label, item.enabled && !blocked, item.selected, true}, true, item.role);
        buttons[i]->SetAttribute("data-tool", item.id);
        if (!item.enabled && !item.disabled_reason.empty())
            buttons[i]->SetAttribute("data-help", item.label + " · " + item.disabled_reason);
        else if (!item.glyph.empty() && item.glyph != item.label)
            buttons[i]->SetAttribute("data-help", item.label);
        else buttons[i]->RemoveAttribute("data-help");
    }
}

namespace {

std::string window_button(const char* id, const char* part, const char* icon) {
    return std::string("<button id=\"") + id + "\" class=\"title-bar-button window-control " + part +
        " has-icon\">" + glyph_markup(icon) + "</button>";
}

const Control& layout_control(const Options& options, std::string_view id) {
    return *std::find_if(options.controls.begin(), options.controls.end(),
        [&](const auto& candidate) { return candidate.id == id; });
}

} // namespace

void TitleBarMount::attach(Rml::ElementDocument& document, const Options& options, const std::vector<State>& states,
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

void TitleBarMount::show_app_icon() {
    app_icon->SetInnerRML(glyph_markup(app_glyph));
    if (app_glyph.empty()) app_icon->SetProperty("display", "none");
    else app_icon->RemoveProperty("display");
}

void TitleBarMount::rebuild_menus() {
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

void TitleBarMount::show_collapsed(bool value, bool force) {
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

std::optional<std::size_t> TitleBarMount::menu_at(const Rml::Element* element) const {
    if (!menubar || !belongs_to(element, menubar)) return {};
    if (application_menu && collapsed && belongs_to(element, application_menu)) return menus.size();
    for (std::size_t i = 0; i < menu_titles.size() && !collapsed; ++i)
        if (belongs_to(element, menu_titles[i])) return i;
    return {};
}

void TitleBarMount::set_open(std::optional<std::size_t> index) {
    open_menu = index;
    auto* open = index ? shown_title(*index) : nullptr;
    for (std::size_t i = 0; i <= menu_titles.size(); ++i)
        if (auto* title = menu_title(i)) title->SetClass("open", title == open);
}

void TitleBarMount::rebuild_layout(const Options& options, const std::vector<State>& states) {
    std::string markup;
    for (const auto& id : layout_ids)
        markup += "<button id=\"" + escaped(title_bar_control(id)) +
            "\" class=\"title-bar-button title-bar-layout-control\" />";
    layout->SetInnerRML(markup);
    layout_buttons.clear();
    for (const auto& id : layout_ids) layout_buttons.push_back(layout->GetElementById(title_bar_control(id)));
    layout_states.assign(layout_ids.size(), {});
    sync_layout(options, states, true);
}

void TitleBarMount::sync_layout(const Options& options, const std::vector<State>& states, bool force) {
    for (std::size_t i = 0; i < layout_ids.size(); ++i) {
        const auto& control = layout_control(options, layout_ids[i]);
        const auto index = static_cast<std::size_t>(&control - options.controls.data());
        const auto& state = states[index];
        auto& last = layout_states[i];
        auto* button = layout_buttons[i];
        if (force) button->SetAttribute("data-tool", control.id);
        if (force || last.title_dock != state.title_dock) {
            const auto glyph = state.title_dock ? dock_glyph(*state.title_dock) : std::string_view(control.glyph);
            const bool toggle = control.toolbar.role == ToolbarRole::Toggle;
            button->SetClass("has-icon", state.title_dock || glyph_is_icon(glyph));
            if (force) button->SetClass("title-bar-toggle", toggle);
            auto markup = glyph_markup(glyph);
            if (toggle) markup += "<span class=\"title-bar-indicator\" aria-hidden=\"true\" />";
            button->SetInnerRML(markup);
            if (state.title_dock == PanelPosition::Top)
                button->GetChild(0)->SetProperty("transform", "rotate(180deg)");
            last.title_dock = state.title_dock;
        }
        apply_state(button, last, {state.label, state.enabled, state.selected, true, {}, {}, state.help},
            force, control.toolbar.role);
        last.label = state.label;
        last.help = state.help;
        last.enabled = state.enabled;
        last.selected = state.selected;
    }
}

void TitleBarMount::set_maximized(bool value) {
    if (maximized == value) return;
    maximized = value;
    maximize->SetInnerRML(glyph_markup(value ? "$(filter_none)" : "$(crop_square)"));
}

void TitleBarMount::set_labels(std::array<std::string, 3> next) {
    Rml::Element* const buttons[] = {minimize, maximize, close};
    for (std::size_t i = 0; i < next.size(); ++i) {
        if (labels[i] == next[i]) continue;
        buttons[i]->SetAttribute("aria-label", next[i]);
        buttons[i]->SetAttribute("title", next[i]);
    }
    labels = std::move(next);
}

bool TitleBarMount::owns(const Rml::Element* element) const { return root && belongs_to(element, root); }

} // namespace rmlui_visual
