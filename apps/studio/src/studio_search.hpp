#pragma once

#include "studio_host.hpp"
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/scene_model.hpp>
#include <algorithm>
#include <string>

namespace rmlui_visual::studio_search {

inline constexpr auto objects_id = "studio.search.objects";
inline constexpr auto center_action = "studio.search.center-object";
inline constexpr auto quick_open = "studio.ui.quick-open";
inline constexpr auto find_object = "studio.ui.go-to-object";
inline constexpr auto workspace = "studio.ui.search-workspace";
inline constexpr auto location = "studio.ui.go-to-location";
inline constexpr auto help = "studio.ui.search-providers";

inline std::string scope(const StudioHost& studio) {
    return std::to_string(studio.generation) + ":" + std::to_string(studio.document.revision()) + ":" +
        std::to_string(studio.types.revision());
}

inline void objects(StudioHost& studio, const QuickInputProvider::Add& add) {
    for (const auto& id : shown_objects(studio.document, &studio.types)) {
        const auto* name = std::get_if<std::string>(studio.document.get(id, object_name_property));
        const auto type = studio.document.type(id);
        add({"object/" + id, name && !name->empty() ? *name : id, type, {}, true, {}, {}, id, 0,
            studio.selection.primary() == id});
    }
}

inline ViewportView* active_view(StudioHost& studio) {
    const auto active = studio.controller.editors().active();
    if (auto* view = studio.viewport.find_view(active)) return view;
    studio.run_ui_action("studio.viewport");
    return studio.viewport.view();
}

inline void center_object(StudioHost& studio, std::string_view row) {
    if (row.substr(0, 7) != "object/") return;
    const auto id = row.substr(7);
    if (!studio.document.contains(id)) return;
    // Match the Outliner, including a hidden ancestor, even for remote requests.
    for (auto ancestor = id; !ancestor.empty(); ancestor = studio.document.parent(ancestor))
        if (!studio.types.shown(studio.document.type(ancestor))) return;
    studio.selection.select(std::string(id));
    if (!studio.types.spatial(studio.document.type(id))) return;
    if (auto* view = active_view(studio)) {
        const auto world = object_world_matrix(studio.evaluated, id);
        view->camera().target = {world[12], world[13], world[14]};
    }
}

inline void editors(StudioHost& studio, const QuickInputProvider::Add& add) {
    const auto& controller = studio.controller;
    const auto& tabs = controller.editors();
    const auto groups = tabs.active_groups();
    auto priority = controller.recent_editors().size();
    for (const auto& id : controller.recent_editors()) {
        const auto index = tabs.location(id);
        if (!index) continue;
        const auto group = std::find(groups.begin(), groups.end(), *index);
        auto detail = localize("Group {number}", {{"number", std::to_string(1 + (group - groups.begin()))}});
        detail.append(" · ").append(id);
        if (tabs.pinned(id)) detail.append(" · ").append(localize("Pinned"));
        if (tabs.preview(id)) detail.append(" · ").append(localize("Preview"));
        add(localized_command({id, controller.editor_title(id), {}, {}, true, {}, {}, detail, priority--,
            tabs.active() == id}));
    }
}

inline std::shared_ptr<QuickInput> create(StudioHost& studio, std::string_view prefix) {
    auto input = std::make_shared<QuickInput>();
    input->initial_prefix = prefix;
    input->hint = localize("Type ? to see search providers");
    input->no_matches = localize("No matching results");
    const auto shortcut = [&](const char* id, const char* fallback) {
        return std::string(studio.preferences.shortcut(id, fallback));
    };
    const auto label = [](std::string_view source) { return std::string(localize(source)); };
    input->providers = {
        {"", label(message("Quick Open")), shortcut(quick_open, "Ctrl+P"), label(message("No matching editors")),
            [&studio](auto, const auto& add) { editors(studio, add); }},
        {">", label(message("Show All Commands")), "Ctrl+Shift+P", label(message("No matching commands.")),
                [&studio](auto text, const auto& add) {
            const auto& history = studio.command_history;
            for (const auto& target : studio.offered) {
                auto action = studio.actions.present_action(target);
                if (!action || (text.empty() && !action->status.enabled)) continue;
                auto& def = action->definition;
                const auto& status = action->status;
                const auto recent = text.empty() ? std::find(history.begin(), history.end(), def.id) : history.end();
                const auto priority = static_cast<std::size_t>(history.end() - recent);
                if (!status.disabled_reason.empty()) {
                    def.keywords += ' ';
                    def.keywords += status.disabled_reason;
                }
                add(localized_command({def.id, def.title, def.category,
                    studio.preferences.shortcut(def.id, def.shortcut), status.enabled, def.keywords,
                    status.disabled_reason, {}, priority, status.checked}));
            }
        }, {}, 0, {label(message("Recently Used")), label(message("Other Commands"))}},
        {"@", label(message("Go to Object")), shortcut(find_object, "Ctrl+Shift+O"), label(message("No matching objects")),
            [&studio](auto, const auto& add) { objects(studio, add); }, {}, 500},
        {"#", label(message("Search Workspace")), shortcut(workspace, "Ctrl+T"),
            label(message("No matching workspace items")),
            [&studio](auto, const QuickInputProvider::Add& add) {
                editors(studio, add);
                for (const auto id : studio.layout.available_views()) {
                    if (studio.layout.area(id) == ViewArea::Editor) continue;
                    const auto row = "view/" + std::string(id);
                    add(localized_command({row, studio.layout.view_title(id), message("Views"), {}, true, id}));
                }
                objects(studio, add);
            }, {}, 500},
        {":", label(message("Go to Location")), shortcut(location, "Ctrl+Alt+G"),
            label(message("Enter coordinates as x, y or x y")),
            [](auto text, const QuickInputProvider::Add& add) {
                if (quick_input_coordinates(text))
                    add({"location", localize("Go to Location"), {}, {}, true, {}, {}, text});
            }, studio.viewport.view() ? std::string{} : label(message("The viewport is not available."))},
    };
    return input;
}

inline void navigate(StudioHost& studio, const QuickInput& input, std::string_view id) {
    const auto query = input.query();
    if (query.prefix == ":") {
        const auto point = quick_input_coordinates(query.text);
        if (!point) return;
        if (auto* view = active_view(studio)) {
            auto& target = view->camera().target;
            target.x = point->first;
            target.y = point->second;
        }
    } else if ((query.prefix == "@" || query.prefix == "#") && id.substr(0, 7) == "object/") {
        center_object(studio, id);
    } else if (query.prefix == "#" && id.substr(0, 5) == "view/") {
        const auto view = id.substr(5);
        if (!studio.layout.view_available(view)) return;
        studio.exit_zen();
        studio.layout.reveal(view);
        studio.controller.request_focus(view);
    } else {
        const auto& open = studio.controller.recent_editors();
        if (std::find(open.begin(), open.end(), id) != open.end() && studio.controller.open_editor(id))
            studio.controller.request_focus(id);
    }
}

} // namespace rmlui_visual::studio_search
