#pragma once

#include "check.hpp"

#include <rmlui_visual/settings.hpp>
#include <rmlui_visual/ui_config.hpp>

#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual::test_hosts {

enum class Profile { Writer, Reader };
inline constexpr auto tools = "panel.tools";

inline UiConfig load_profile(Profile profile) {
    UiConfig config;
    config.views = {
        {{"library", ViewArea::PrimarySideBar, true, "Library"}},
        {{"details", ViewArea::SecondarySideBar, true, "Details"}},
        {{"page", ViewArea::Panel, true, "Page"}},
    };
    config.view_bindings["library"].kind = UiViewKind::Collection;
    config.view_bindings["details"].kind = UiViewKind::Collection;
    auto& bar = config.workbench;
    if (profile == Profile::Writer) {
        config.theme.builtin = BuiltinTheme::Dark2026;
        bar.side_bar_position = SideBarPosition::Left;
        bar.panel_position = PanelPosition::Bottom;
        bar.menu_controls = true;
        bar.quick_open_collection = "library";
        config.view_bindings["page"].toolbar_tools = std::vector<std::string>{"open", "copy"};
        config.actions = {
            {"copy", "Copy", {}, {}, {}, {{tools, 2, 20}}, {}, "canCopy"},
            {"open", "Open draft", {}, {}, {}, {{tools, 2, 10}}},
            {"save", "Save", {}, {}, {}, {{tools, 1, 30}}, "showExtra"},
            {"share", "Share", {}, {}, {}, {{"palette"}}},
        };
    } else {
        config.theme.builtin = BuiltinTheme::Light2026;
        bar.side_bar_position = SideBarPosition::Right;
        bar.panel_position = PanelPosition::Top;
        bar.inset_sidebars = true;
        bar.quick_open_collection = "details";
        config.view_bindings["page"].toolbar_tools = std::vector<std::string>{"copy", "open"};
        config.actions = {
            {"copy", "Copy", {}, {}, {}, {{tools, 1, 10}}, {}, "canCopy"},
            {"open", "Open book", {}, {}, {}, {{tools, 1, 20}}},
            {"save", "Save", {}, {}, {}, {{"palette"}}},
            {"share", "Share", {}, {}, {}, {{tools, 2, 5}}, "showExtra"},
        };
    }
    auto loaded = load_ui_config_json(serialize_ui_config_json(config));
    check(loaded.config.has_value(), loaded.error.c_str());
    return std::move(*loaded.config);
}

struct Host {
    UiConfig config;
    ViewLayout layout = build_view_layout(config);
    Settings settings{appearance_settings()};
    ContextKeyService keys;
    std::vector<std::string> invoked;
    ActionRegistry actions;

    explicit Host(Profile profile) : config(load_profile(profile)) {
        const bool writer = profile == Profile::Writer;
        check(settings.set(SettingScope::User, scale_setting, writer ? 1.0 : 1.25) &&
            settings.set(SettingScope::User, text_size_setting, std::string(writer ? "100%" : "120%")),
            "host appearance settings accepted");
        keys.set("canCopy", writer);
        keys.set("showExtra", true);
        actions.use_context_keys(&keys);
        for (const auto& action : config.actions)
            actions.add(action, [this, id = action.id] { invoked.push_back(id); });
    }
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
};

}
