#include "studio_editors.hpp"
#include "studio_host.hpp"
#include "studio_search.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

constexpr auto close_editor = "studio.ui.close-editor";
constexpr auto reopen_editor = "studio.ui.reopen-closed-editor";
constexpr int ctrl = GLFW_MOD_CONTROL, alt = GLFW_MOD_ALT, shift = GLFW_MOD_SHIFT;

struct Navigation {
    const char* id;
    const char* title;
    const char* shortcut;
    int key, modifiers, step;
};
constexpr Navigation navigation[]{
    {"studio.ui.recent-editor", message("Switch to Recently Used Editor"), "Ctrl+Tab", GLFW_KEY_TAB, ctrl, 1},
    {"studio.ui.reverse-recent-editor", message("Switch to Recently Used Editor in Reverse"), "Ctrl+Shift+Tab",
        GLFW_KEY_TAB, ctrl | shift, -1},
    {"studio.ui.editor-back", message("Go Back in Editor History"), "Alt+Left", GLFW_KEY_LEFT, alt, -1},
    {"studio.ui.editor-forward", message("Go Forward in Editor History"), "Alt+Right", GLFW_KEY_RIGHT, alt, 1},
};

struct Direction {
    int key;
    SplitDirection split;
    CollectionNavigation tab_key;
    const char* key_name;
    const char* focus_title;
    const char* focus_id;
    const char* move_id;
    const char* move_title;
    int step;
};
constexpr Direction directions[]{
    {GLFW_KEY_LEFT, SplitDirection::Left, CollectionNavigation::Left, "Left", message("Focus Editor Group Left"),
        "studio.ui.focus-group-left", "studio.ui.move-editor-left", message("Move Editor Left"), -1},
    {GLFW_KEY_RIGHT, SplitDirection::Right, CollectionNavigation::Right, "Right", message("Focus Editor Group Right"),
        "studio.ui.focus-group-right", "studio.ui.move-editor-right", message("Move Editor Right"), 1},
    {GLFW_KEY_UP, SplitDirection::Up, CollectionNavigation::Previous, "Up", message("Focus Editor Group Up"),
        "studio.ui.focus-group-up", "studio.ui.move-editor-previous", message("Move Editor to Previous Group"), -1},
    {GLFW_KEY_DOWN, SplitDirection::Down, CollectionNavigation::Next, "Down", message("Focus Editor Group Down"),
        "studio.ui.focus-group-down", "studio.ui.move-editor-next", message("Move Editor to Next Group"), 1},
};

constexpr const char* group_titles[]{message("Focus Editor Group 1"), message("Focus Editor Group 2"),
    message("Focus Editor Group 3"), message("Focus Editor Group 4"), message("Focus Editor Group 5"),
    message("Focus Editor Group 6"), message("Focus Editor Group 7"), message("Focus Editor Group 8"),
    message("Focus Editor Group 9")};

std::string group_action(int number) {
    return "studio.ui.focus-group-" + std::to_string(number);
}

ActionStatus status(bool enabled, bool checked = false) {
    return {true, enabled, checked, {}};
}

RetainedEditor retained_editor(StudioHost& studio, std::string_view id) {
    if (studio.viewport.find_view(id)) return {viewport_view, studio.undo.modified()};
    if (studio.find_object_table(id)) return {objects_view, studio.undo.modified()};
    return {};
}

struct SearchCommand {
    const char* id;
    const char* title;
    const char* prefix;
    const char* shortcut;
    int key, modifiers;
};

constexpr SearchCommand search_commands[]{
    {studio_search::quick_open, message("Quick Open..."), "", "Ctrl+P", GLFW_KEY_P, ctrl},
    {studio_search::find_object, message("Go to Object..."), "@", "Ctrl+Shift+O", GLFW_KEY_O, ctrl | shift},
    {studio_search::workspace, message("Search Workspace..."), "#", "Ctrl+T", GLFW_KEY_T, ctrl},
    {studio_search::location, message("Go to Location..."), ":", "Ctrl+Alt+G", GLFW_KEY_G, ctrl | alt},
    {studio_search::help, message("Quick Open Help"), "?", "Ctrl+Shift+/", GLFW_KEY_SLASH, ctrl | shift},
};

void register_navigation(StudioHost& studio) {
    auto& controller = studio.controller;
    const auto& editors = controller.editors();
    for (const auto& item : search_commands)
        studio.add_ui_action(item.id, item.title, [&studio, prefix = item.prefix] { studio.open_palette(prefix); },
            {}, item.shortcut, 0);
    studio.actions.add_contextual({studio_search::center_action, message("Center on Object"), message("View"), "", "",
            {{"quickOpen.objects.studio.search.objects"}, {"quickOpen.workspace.studio.search.objects"}}},
        [&studio](const ActionContext& context) {
            if (context.view == studio_search::objects_id && context.scope == studio_search::scope(studio))
                studio_search::center_object(studio, context.item);
        });
    for (const auto& item : navigation) {
        const bool cycle = item.key == GLFW_KEY_TAB;
        studio.add_ui_action(item.id, item.title, [&controller, cycle, step = item.step] {
            if (cycle) controller.cycle_editor(step);
            else controller.navigate_editor(step);
        }, [&controller, cycle, step = item.step] {
            return status(cycle ? controller.recent_editors().size() > 1 : controller.can_navigate_editor(step));
        }, item.shortcut);
    }
    // Numbers follow the visual order of the grid, not reusable internal group slots.
    for (int number = 1; number <= 9; ++number) {
        const auto position = static_cast<std::size_t>(number - 1);
        studio.add_ui_action(group_action(number), group_titles[position], [&controller, position] {
            const auto groups = controller.editors().active_groups();
            if (position < groups.size()) controller.focus_editor_group(groups[position]);
        }, [&editors, position] { return status(position < editors.grid().leaf_count()); },
            "Ctrl+" + std::to_string(number));
    }
    for (const auto& dir : directions) {
        studio.add_ui_action(dir.focus_id, dir.focus_title, [&controller, split = dir.split] {
            if (const auto group = controller.adjacent_editor_group(split)) controller.focus_editor_group(*group);
        }, [&controller, split = dir.split] { return status(controller.adjacent_editor_group(split).has_value()); },
            std::string("Ctrl+Alt+") + dir.key_name);
        const bool between = dir.split == SplitDirection::Up || dir.split == SplitDirection::Down;
        studio.add_ui_action(dir.move_id, dir.move_title, [&controller, between, step = dir.step] {
            controller.move_editor(controller.editors().active(), step, between);
        }, [&editors, between, step = dir.step] {
            return status(!editors.active().empty() && (between ? editors.grid().leaf_count() > 1 :
                !editors.target_neighbor(editors.active(), step).empty()));
        }, std::string("Alt+Shift+") + dir.key_name);
    }
}

void register_appearance(StudioHost& studio) {
    auto& preferences = studio.preferences;
    constexpr std::pair<const char*, const char*> sizes[]{
        {"normal", message("Pinned Tab Sizing: Normal")}, {"shrink", message("Pinned Tab Sizing: Shrink")},
        {"compact", message("Pinned Tab Sizing: Compact")}};
    for (const auto& choice : sizes) {
        const auto* size = choice.first;
        studio.add_ui_action(std::string("studio.ui.pinned-tabs-") + size, choice.second,
            [&preferences, size] { preferences.set(pinned_sizing_setting, size); },
            [&preferences, size] { return status(true, preferences.value(pinned_sizing_setting) == size); });
    }
    studio.add_ui_action("studio.ui.pinned-row", message("Show Pinned Tabs on a Separate Row"), [&preferences] {
        preferences.toggle(pinned_row_setting);
    }, [&preferences] { return status(true, preferences.on(pinned_row_setting)); });
    studio.add_ui_action("studio.ui.preview-tabs", message("Enable Preview Tabs"), [&preferences] {
        preferences.toggle(preview_setting);
    }, [&preferences] { return status(true, preferences.on(preview_setting)); });
    studio.add_ui_action("studio.ui.dim-inactive", message("Dim Unfocused Editor Groups"), [&preferences] {
        preferences.toggle(dim_inactive_setting);
    }, [&preferences] { return status(true, preferences.on(dim_inactive_setting)); });
}

} // namespace

void register_editor_actions(StudioHost& studio) {
    register_navigation(studio);
    register_appearance(studio);
    auto& controller = studio.controller;
    const auto& editors = controller.editors();
    controller.set_retained_editor_provider([&studio](std::string_view id) { return retained_editor(studio, id); });
    studio.add_ui_action("studio.ui.duplicate-editor", message("Open a Copy of the Active Editor"), [&controller] {
        controller.duplicate_editor(controller.editors().active());
    }, [&controller] { return status(controller.can_duplicate_editor(controller.editors().active())); }, {}, 3);
    studio.add_ui_action("studio.ui.preview-editor", message("Preview a Copy of the Active Editor"), [&controller, &editors] {
        if (const auto copy = controller.duplicate_editor_here(editors.active(), true)) controller.request_focus(*copy);
    }, [&studio, &controller, &editors] {
        return status(studio.preferences.on(preview_setting) && controller.can_duplicate_editor(editors.active()));
    });
    studio.add_ui_action("studio.ui.keep-editor", message("Keep Open"), [&controller, &editors] {
        controller.keep_editor(editors.active());
    }, [&editors] { return status(editors.preview(editors.active())); }, "Ctrl+Enter");
    studio.add_ui_action("studio.ui.select-all-tabs", message("Select All Tabs"), [&controller] {
        controller.select_all_editors();
    }, [&editors] { return status(editors.group(editors.focused()).tabs.size() > 1); });
    studio.add_ui_action("studio.ui.split-in-group", message("Split in Group"), [&controller, &editors] {
        controller.split_editor_in_group(editors.active());
    }, [&controller, &editors] {
        return status(!editors.companion(editors.active()) && controller.can_duplicate_editor(editors.active()));
    });
    studio.add_ui_action("studio.ui.join-in-group", message("Join in Group"), [&controller, &editors] {
        controller.join_editor_in_group(editors.active());
    }, [&editors] { return status(editors.companion(editors.active()) != nullptr); });
    studio.add_ui_action(close_editor, message("Close Active Editor"), [&controller] {
        if (controller.close_selected_editors(controller.editors().active())) controller.request_focus(controller.editors().active());
    }, [&controller, &editors] { return status(controller.can_close_editors(editors.active(), EditorClose::Selected)); },
        "Ctrl+W");
    for (const auto& item : editor_close_actions) {
        studio.add_ui_action(std::string("studio.ui.") + item.id, item.title, [&controller, &editors, action = item.action] {
            controller.close_editors(editors.active(), action);
        }, [&controller, &editors, action = item.action] {
            return status(controller.can_close_editors(editors.active(), action));
        });
    }
    studio.add_ui_action(reopen_editor, message("Reopen Closed Editor"), [&controller] {
        controller.reopen_closed_editor();
    }, [&controller] { return status(controller.can_reopen_closed_editor()); }, "Ctrl+Shift+T", 3);
    studio.add_ui_action("studio.ui.pin-editor", message("Toggle Pin Editor"), [&controller, &editors] {
        controller.pin_editor(editors.active(), !editors.pinned(editors.active()));
    }, [&editors] { return status(!editors.active().empty(), editors.pinned(editors.active())); }, "Ctrl+Alt+P");
    for (const bool down : {false, true}) {
        studio.add_ui_action(down ? "studio.ui.split-editor-down" : "studio.ui.split-editor-right",
            down ? message("Split Editor Down") : message("Split Editor Right"), [&controller, down] {
                controller.split_editor(controller.editors().active(), down ? SplitDirection::Down : SplitDirection::Right);
            }, [&controller, &editors] {
                const auto count = editors.group(editors.focused()).tabs.size();
                return status(count > editors.target_count(editors.active()) ||
                    (count == 1 && controller.can_duplicate_editor(editors.active())));
            });
    }
    studio.add_ui_action("studio.ui.lock-editor-group", message("Toggle Editor Group Lock"), [&controller, &editors] {
        controller.set_editor_locked(editors.focused(), !editors.locked(editors.focused()));
    }, [&editors] { return status(!editors.active().empty(), editors.locked(editors.focused())); }, {}, 3);
    studio.add_ui_action("studio.ui.maximize-editor-group", message("Toggle Maximize Editor Group"), [&controller, &editors] {
        controller.set_editor_maximized(!editors.maximized());
    }, [&editors] { return status(editors.grid().leaf_count() > 1, editors.maximized()); }, {}, 3);
}

void apply_editor_preferences(StudioHost& studio) {
    const auto& editors = studio.controller.editors();
    const bool modified = studio.undo.modified(), preview = studio.preferences.on(preview_setting);
    for (std::size_t group = 0; group < editors.group_count(); ++group) {
        for (const auto& tab : editors.group(group).tabs) {
            if (!preview) studio.controller.keep_editor(tab);
            if (editors.dirty(tab) != modified && !retained_editor(studio, tab).primary.empty())
                studio.controller.set_editor_dirty(tab, modified);
        }
    }
}

bool editor_shortcut(StudioHost& studio, int key, int mods) {
    if (studio.workbench.view_drag_active()) return false;
    const auto invoke = [&studio](std::string_view id) {
        studio.run_ui_action(id);
        return true;
    };
    if (mods == (ctrl | alt) && key == GLFW_KEY_P) return invoke("studio.ui.pin-editor");
    if (mods == (ctrl | shift) && key == GLFW_KEY_T && studio.preferences.uses_default_shortcut(reopen_editor))
        return invoke(reopen_editor);
    for (const auto& item : search_commands)
        if (key == item.key && mods == item.modifiers && studio.preferences.uses_default_shortcut(item.id))
            return invoke(item.id);
    if (mods == ctrl) {
        if (key == GLFW_KEY_A && studio.workbench.editor_header_focused()) return invoke("studio.ui.select-all-tabs");
        if ((key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) &&
                studio.controller.editors().preview(studio.controller.editors().active())) return invoke("studio.ui.keep-editor");
        if (key == GLFW_KEY_W) return invoke(close_editor);
        if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) return invoke(group_action(key - GLFW_KEY_0));
    }
    for (const auto& item : navigation)
        if (key == item.key && mods == item.modifiers) return invoke(item.id);
    for (const auto& dir : directions) {
        if (key != dir.key) continue;
        if (mods == (ctrl | alt)) return invoke(dir.focus_id);
        if (mods == (alt | shift)) {
            // When keyboard focus is on another tab, that tab is the target, just as for its context menu.
            if (studio.workbench.editor_tab_key(dir.tab_key, true)) return true;
            return invoke(dir.move_id);
        }
    }
    return false;
}

void editor_cycle_end(StudioHost& studio) {
    studio.controller.end_editor_cycle();
}

} // namespace rmlui_visual
