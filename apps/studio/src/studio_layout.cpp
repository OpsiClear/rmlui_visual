#include "studio_layout.hpp"
#include "studio_host.hpp"

#include <rmlui_visual/canvas.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr auto customize_surface = "studio.layout";
constexpr auto panel = ViewArea::Panel;
constexpr float centered_width = 900;  // dp

ActionStatus checked(bool value) {
    ActionStatus status;
    status.checked = value;
    return status;
}

void customize_layout(StudioHost& studio) {
    auto choices = studio.actions.actions_at(customize_surface);
    std::vector<StudioPickItem> items;
    items.reserve(choices.size());
    for (auto& choice : choices) {
        auto& action = choice.definition;
        auto& status = choice.status;
        const auto shortcut = studio.preferences.shortcut(action.id, action.shortcut);
        items.push_back({std::move(action.id), std::move(action.title), std::move(status.disabled_reason),
            std::string(shortcut), status.enabled, status.checked});
    }
    studio.open_picker("Customize Layout", std::move(items), [&studio](std::string_view id) {
        studio.run_ui_action(id);
        // An axis change can add or remove alignment choices. Rebuild from the same live actions as View.
        customize_layout(studio);
    });
}

void enter_zen(StudioHost& studio, StudioLayout& ui) {
    auto& workbench = studio.workbench;
    const auto& editors = studio.controller.editors();
    auto& saved = ui.zen_return.emplace(StudioZenReturn{studio.controller.editor_sizes(), editors.maximized(),
        editors.active(), std::string(workbench.focused_control()), {}, {}});
    auto* focused = studio.content_return ? studio.content_return.get() : studio.content->GetFocusElement();
    if (saved.control.empty() && focused && focused != studio.content->GetDocument(0)) {
        saved.content = focused->GetObserverPtr();
        saved.content_id = focused->GetId();
        // Hiding the timeline destroys its canvases. Restore their roles, not the retired elements.
        if (auto* rows = studio.timeline.canvas(); rows && focused == rows->element())
            saved.canvas = StudioZenReturn::Canvas::Timeline;
        else if (auto* ruler = studio.timeline.ruler(); ruler && focused == ruler->element())
            saved.canvas = StudioZenReturn::Canvas::Ruler;
    }
    ui.zen = true;
    studio.controller.set_editor_only(true);
    ui.restore_ready = false;
    workbench.clear_focus();
    studio.controller.request_focus(saved.editor);
    ++studio.ui_revision;
}

void leave_zen(StudioHost& studio, StudioLayout& ui, bool restore_focus) {
    if (!std::exchange(ui.zen, false)) return;
    studio.controller.set_editor_only(false);
    const auto& saved = *ui.zen_return;
    auto& controller = studio.controller;
    // Only the original tree's proportions are restored. Closing or moving a tab in Zen must never be undone.
    controller.restore_editor_sizes(saved.sizes);
    const auto& editors = controller.editors();
    if (editors.active() != saved.editor && editors.location(saved.editor)) controller.open_editor(saved.editor);
    controller.set_editor_maximized(saved.maximized);
    if (!restore_focus) ui.zen_return.reset();
    ++studio.ui_revision;
}

void reset_layout(StudioHost& studio, StudioLayout& ui) {
    exit_studio_zen(studio, ui);
    studio.layout.restore(ui.defaults);
    studio.controller.layout_state().set_sidebar_preference(SideBarPreference::Automatic);
    studio.layout.set_container_available(agent_view, false);
    studio.controller.set_editor_maximized(false);
    studio.controller.reset_editor_sizes();
    ui.toolbar_visible = true;
    auto& preferences = studio.preferences;
    if (preferences.values().centered_layout) preferences.set(&StudioPreferenceValues::centered_layout, false);
    if (!preferences.values().status_bar_visible) preferences.set(&StudioPreferenceValues::status_bar_visible, true);
    if (preferences.values().compact_rail) preferences.set(&StudioPreferenceValues::compact_rail, false);
    if (preferences.values().quick_input != "top") preferences.set(&StudioPreferenceValues::quick_input, "top");
    ++studio.ui_revision;
}

ActionStatus area_status(const StudioHost& studio, ViewArea area) {
    return studio.controller.area_status(area);
}

void show_area(StudioHost& studio, StudioLayout& ui, ViewArea area) {
    exit_studio_zen(studio, ui);
    studio.controller.show_area(area);
}

void toggle_area(StudioHost& studio, StudioLayout& ui, ViewArea area) {
    if (ui.zen || studio.layout.selected(area).empty()) {
        show_area(studio, ui, area);
        return;
    }
    if (studio.controller.toggle_area(area) && studio.layout.collapsed(area)) {
        auto& workbench = studio.workbench;
        if (area == panel && workbench.view_header_focused() && !workbench.quick_pick_open() &&
                !workbench.focus_control(title_bar_control(panel_toggle_action), workbench.focus_origin()))
            studio.controller.request_focus(studio.controller.editors().active());
    }
}

void register_layout_choices(StudioHost& studio, StudioLayout& ui) {
    const auto add = [&](const char* id, const char* title, int order, std::function<void()> run,
                         std::function<ActionStatus()> status = {}, const char* shortcut = "", ActionPlacement extra = {}) {
        ActionDefinition action{id, title, "View", shortcut, {}, {{"menubar.view", 6, order}, {"palette", 6, order},
            {customize_surface, 6, order}}};
        if (!extra.surface.empty()) action.placements.push_back(std::move(extra));
        studio.actions.add(std::move(action), std::move(run), std::move(status));
    };
    add(panel_toggle_action, "Toggle Panel", 0, [&studio, &ui] { toggle_area(studio, ui, panel); },
        [&studio] { return area_status(studio, panel); }, "Ctrl+J", {panel_title_surface, 1, 1});
    const auto maximize = [&](const char* id, const char* title, bool value) {
        add(id, title, 1, [&studio, &ui, value] {
            show_area(studio, ui, panel);
            studio.layout.extent(panel).maximized = value;
        }, [&studio, value] {
            auto status = area_status(studio, panel);
            status.visible = studio.layout.extent(panel).maximized != value;
            status.checked = false;
            return status;
        }, "", {panel_title_surface, 1, 0});
    };
    maximize(panel_maximize_action, "Maximize Panel", true);
    maximize(panel_restore_action, "Restore Panel", false);
    studio.controller.header(panel).use_command_icons({
        {panel_maximize_action, "$(expand_less)", {}},
        {panel_restore_action, "$(expand_more)", {}},
        {panel_toggle_action, "$(close)", "Close Panel"}
    });

    add("studio.ui.toolbar.toggle", "Toggle Editor Toolbar", 2, [&studio, &ui] {
        const bool show = ui.zen || !ui.toolbar_visible;
        exit_studio_zen(studio, ui);
        ui.toolbar_visible = show;
        ++studio.ui_revision;
    }, [&ui] { return checked(!ui.zen && ui.toolbar_visible); });
    add("studio.ui.status.toggle", "Toggle Status Bar", 3, [&studio, &ui] {
        const bool show = ui.zen || !studio.preferences.values().status_bar_visible;
        exit_studio_zen(studio, ui);
        studio.preferences.set(&StudioPreferenceValues::status_bar_visible, show);
    }, [&studio, &ui] { return checked(!ui.zen && studio.preferences.values().status_bar_visible); });
    const auto compact = [&studio] {
        return studio.layout.activity_bar_position() == ActivityBarPosition::Side && studio.preferences.values().compact_rail;
    };
    add("studio.ui.activityBar.compact", "Toggle Compact Side Rail", 4, [&studio, &ui, compact] {
        const bool next = !compact();
        exit_studio_zen(studio, ui);
        studio.layout.set_activity_bar_position(ActivityBarPosition::Side);
        studio.preferences.set(&StudioPreferenceValues::compact_rail, next);
    }, [compact] { return checked(compact()); });
    const auto position = [&](const char* id, const char* title, int order, const char* value) {
        add(id, title, order, [&studio, value] { studio.preferences.set(&StudioPreferenceValues::quick_input, value); },
            [&studio, value] { return checked(studio.preferences.values().quick_input == value); });
    };
    position("studio.ui.quickInput.top", "Position Quick Input at Top", 5, "top");
    position("studio.ui.quickInput.center", "Position Quick Input at Center", 6, "center");
    add("studio.ui.quickInput.reset", "Reset Quick Input Position", 7,
        [&studio] { studio.preferences.set(&StudioPreferenceValues::quick_input, "top"); });
    add(zen_action, "Toggle Zen Mode", 8, [&studio, &ui] {
        if (ui.zen) leave_zen(studio, ui, true);
        else enter_zen(studio, ui);
    }, [&ui] { return checked(ui.zen); }, "Ctrl+Alt+Z");
    add("studio.ui.centered", "Toggle Centered Layout", 9, [&studio] {
        studio.preferences.set(&StudioPreferenceValues::centered_layout, !studio.preferences.values().centered_layout);
    }, [&studio] { return checked(studio.preferences.values().centered_layout); });
    add("studio.ui.reset-layout", "Reset Layout", 10, [&studio, &ui] { reset_layout(studio, ui); });
}

}

void register_side_bar_toggle(StudioHost& studio, StudioLayout& ui, ViewArea area) {
    const bool primary = area == ViewArea::PrimarySideBar;
    const int order = primary ? 0 : 1;
    studio.actions.add({primary ? primary_side_bar_action : secondary_side_bar_action,
        primary ? "Toggle Primary Side Bar" : "Toggle Secondary Side Bar", "View", primary ? "Ctrl+B" : "Ctrl+Alt+B", "",
        {{"menubar.view", 1, order}, {customize_surface, 1, order}, {"palette", 1, order}}},
        [&studio, &ui, area] { toggle_area(studio, ui, area); },
        [&studio, area] { return area_status(studio, area); });
}

void register_studio_layout(StudioHost& studio, StudioLayout& ui) {
    ui.defaults = studio.layout.serialize();
    auto& controller = studio.controller;
    controller.register_container({outliner_view, "Outliner", "$(account_tree)",
        ViewArea::PrimarySideBar, {}, false, true, [&studio] {
            const auto count = studio.document.size();
            return count > 99 ? std::string("99+") : std::to_string(count);
        }});
    controller.register_container({properties_view, "Properties", "$(settings)",
        ViewArea::SecondarySideBar, {}, false, true});
    controller.register_container({controls_view, "Controls", "$(tune)",
        ViewArea::SecondarySideBar, {}, false, true});
    controller.register_container({timeline_view, "Timeline", "$(play_arrow)",
        ViewArea::Panel, {}, false, true});
    // The default, hidden Activity Bar keeps Studio's textual Outliner header.
    controller.header(ViewArea::PrimarySideBar).use_container_glyphs({});
    controller.register_layout_actions("menubar.view", "palette", {}, "studio.ui.", customize_surface);
    studio.add_ui_action("studio.ui.customize-layout", "Customize Layout...", [&studio] { customize_layout(studio); },
        {}, {}, 3);
    register_layout_choices(studio, ui);
}

WorkbenchLayout present_studio_layout(StudioHost& studio, StudioLayout& ui, float status_height) {
    const auto& preferences = studio.preferences.values();
    studio.workbench.set_activity_compact(preferences.compact_rail);
    studio.controller.set_editor_only(ui.zen);
    // Maximize and Restore replace one another in the same keyboard stop.
    static const auto maximize = view_header_id(ViewHeaderAction::Command, panel_maximize_action);
    static const auto restore = view_header_id(ViewHeaderAction::Command, panel_restore_action);
    const bool maximized = studio.layout.extent(panel).maximized;
    const bool swap_focus = studio.workbench.view_header_focused() &&
        studio.workbench.focused_control() == (maximized ? maximize : restore);
    auto geometry = studio.controller.present(studio.workbench, studio.frame,
        {studio.title_height, 0, !ui.zen && preferences.status_bar_visible ? status_height : 0.f}, {}, true, true);
    if (swap_focus) studio.workbench.focus_control(maximized ? restore : maximize, studio.workbench.focus_origin());
    if (preferences.centered_layout) {
        auto& editor = geometry.editor;
        const float width = std::min(editor.width, centered_width * studio.frame.scale);
        editor.x += (editor.width - width) * .5f;
        editor.width = width;
    }
    ui.restore_ready = !ui.zen && ui.zen_return.has_value();
    return geometry;
}

Rect studio_picker_limits(StudioHost& studio) {
    const auto& frame = studio.frame;
    const auto margin = std::min(12.f * frame.scale, (frame.width - 1.f) * .5f);
    // The native caption and snap-layout button intercept hits before the popup sees them.
    const auto caption = std::min(studio.title_height, frame.height - 1.f);
    const auto available = frame.height - caption;
    const auto gap = std::min(6.f * frame.scale, (available - 1.f) * .5f);
    const auto height = std::min(available - 2 * gap, std::max(frame.height * .65f, 100.f * frame.scale));
    const bool center = studio.preferences.values().quick_input == "center";
    studio.workbench.set_quick_pick_centered(center);
    const auto top = caption + gap;
    const auto y = center ? std::max(top, (frame.height - height) * .5f) : top;
    return {margin, y, frame.width - 2 * margin, height};
}

void exit_studio_zen(StudioHost& studio, StudioLayout& ui) { leave_zen(studio, ui, false); }

void restore_layout_focus(StudioHost& studio, StudioLayout& ui) {
    if (!ui.restore_ready || studio.workbench.quick_pick_open()) return;
    ui.restore_ready = false;
    const auto saved = std::exchange(ui.zen_return, std::nullopt);
    if (!saved->control.empty() && studio.workbench.focus_control(saved->control, studio.workbench.focus_origin())) {
        // The frame has already routed the keyboard; park content focus in the next frame.
        studio.frame_requested = true;
        return;
    }
    auto* target = saved->content.get();
    if (saved->canvas != StudioZenReturn::Canvas::None) {
        auto* canvas = saved->canvas == StudioZenReturn::Canvas::Timeline ? studio.timeline.canvas() : studio.timeline.ruler();
        target = canvas ? canvas->element() : nullptr;
    } else if (!target && !saved->content_id.empty()) {
        target = studio.content->GetDocument(0)->GetElementById(saved->content_id);
    }
    studio.workbench.clear_focus();
    if (target && target->IsVisible(true) && target->Focus(studio.workbench.focus_origin() == FocusOrigin::Keyboard)) return;
    studio.controller.request_focus(studio.controller.editors().active());
}

bool layout_shortcut(StudioHost& studio, const StudioLayout& ui, int key, int action, int mods) {
    if (!ui.zen || key != GLFW_KEY_ESCAPE || mods || action != GLFW_PRESS ||
            studio.workbench.quick_pick_open() || studio.workbench.menu_bar_focused() || studio.workbench.sash_active())
        return false;
    // The focused editor owns Escape while a gesture is armed or in progress. Dispatch the key only once.
    if (!studio.workbench.keyboard_active() && !studio.content->ProcessKeyDown(Rml::Input::KI_ESCAPE, 0)) return true;
    studio.run_ui_action(zen_action);
    return true;
}

} // namespace rmlui_visual
