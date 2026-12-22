#include <rmlui_visual/framework_settings.hpp>

#include "text_font_engine.hpp"

#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/widget_manager.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

// "auto" passes over a language that no font can draw.
const std::vector<std::string>& readable_system_languages() {
    static const auto languages = [] {
        auto all = system_languages();
        all.erase(std::remove_if(all.begin(), all.end(), [](const auto& tag) { return !font_covers_language(tag); }),
            all.end());
        return all;
    }();
    return languages;
}

}

void apply_framework_settings(const Settings& settings, const FrameworkDefaults& defaults, Workbench& workbench,
        Frame& frame, WorkbenchController* controller) {
    // Null for a setting that the host does not have.
    const auto text = [&](std::string_view id) {
        return settings.find(id) ? std::get_if<std::string>(&settings.value(id)) : nullptr;
    };
    const auto on = [&](std::string_view id) {
        const auto* value = text(id);
        return value && *value == "on";
    };
    if (const auto* language = text(language_setting)) {
        // The font of a saved language can be gone by now.
        const bool readable = *language == "auto" || font_covers_language(*language);
        select_language(readable ? std::string_view(*language) : "en", readable_system_languages());
    }
    if (const auto* theme = text(theme_setting)) {
        const bool chosen = settings.modified(theme_setting) ||
            settings.override_value(SettingScope::Session, theme_setting);
        const auto builtin = chosen ? find_builtin_color_theme(*theme) : std::nullopt;
        // A built-in theme lives as long as the program.
        workbench.set_color_theme(builtin ?
            std::shared_ptr<const ColorTheme>(std::shared_ptr<void>(), &builtin_color_theme(*builtin)) : defaults.theme);
    }
    if (const auto* scale = settings.find(scale_setting)) {
        const auto zoom = std::get<double>(shared_value(*scale, settings.value(scale_setting)));
        frame.scale = defaults.scale * static_cast<float>(zoom);
    }
    if (text(text_size_setting)) frame.appearance.text_size = ui_text_scale(settings);
    if (const auto* density = text(density_setting)) frame.appearance.compact = *density == "compact";
    if (text(reduced_motion_setting))
        frame.appearance.reduced_motion = defaults.reduced_motion || on(reduced_motion_setting);
    if (text(compact_rail_setting)) workbench.set_activity_compact(on(compact_rail_setting));
    if (const auto* position = text(quick_input_setting)) workbench.set_quick_pick_centered(*position == "center");
    const auto* pinned = text(pinned_sizing_setting);
    if (controller && (pinned || text(pinned_row_setting) || text(dim_inactive_setting))) {
        const auto sizing = pinned && *pinned == "compact" ? PinnedTabSizing::Compact :
            pinned && *pinned == "shrink" ? PinnedTabSizing::Shrink : PinnedTabSizing::Normal;
        controller->set_editor_appearance(sizing, on(pinned_row_setting), on(dim_inactive_setting));
    }
}

}
