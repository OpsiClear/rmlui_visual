#include <rmlui_visual/workbench_check.hpp>

#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/action_stories_loader.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/quick_pick.hpp>

#include <RmlUi/Core/Element.h>

#include <array>
#include <fstream>
#include <iterator>
#include <memory>
#include <set>
#include <string>

namespace rmlui_visual {
namespace {

bool render_checked(const std::function<bool()>& draw_frame, const WorkbenchSmokeOptions& options,
        WorkbenchSmokeReport& report, std::string_view phase) {
    if (!draw_frame || !draw_frame()) {
        report.errors.push_back(std::string(phase) + ": frame did not render");
        return false;
    }
    ++report.frames_rendered;
    if (options.take_log_error) {
        if (auto message = options.take_log_error(); !message.empty()) {
            report.errors.push_back(std::string(phase) + ": unexpected RmlUi log: " + message);
            return false;
        }
    }
    return true;
}

void check_stories(const WorkbenchManifest& manifest, const std::filesystem::path& path,
        WorkbenchSmokeReport& report) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        report.errors.push_back("stories: cannot open " + path.generic_u8string());
        return;
    }
    std::string contents{std::istreambuf_iterator<char>(file), {}};
    try {
        const auto catalog = parse_action_stories(contents);
        std::vector<std::string> action_ids;
        action_ids.reserve(manifest.ui.actions.size());
        for (const auto& action : manifest.ui.actions) action_ids.push_back(action.id);
        const auto problems = action_story_problems(catalog, action_ids, "desktop");
        for (const auto& problem : problems) report.errors.push_back("stories: " + problem);
    } catch (const std::exception& error) {
        report.errors.push_back(std::string("stories: ") + error.what());
    }
}

}

WorkbenchSmokeReport run_workbench_smoke_check(
        Workbench& workbench,
        WorkbenchController& controller,
        ActionRegistry& actions,
        WorkbenchRegistration& registration,
        const RmlPanes* panes,
        const std::function<bool()>& draw_frame,
        const WorkbenchSmokeOptions& options) {
    WorkbenchSmokeReport report;

    render_checked(draw_frame, options, report, "initial frame");

    if (panes) {
        for (const auto& id : options.required_panes) {
            auto* element = panes->element(id);
            if (!element) {
                report.errors.push_back("pane missing: " + id);
            } else if (element->GetOffsetWidth() <= 0.f || element->GetOffsetHeight() <= 0.f) {
                report.errors.push_back("pane did not receive non-zero layout: " + id);
            }
        }
    }

    if (options.sweep_themes) {
        constexpr std::array themes{
            BuiltinTheme::Dark2026,
            BuiltinTheme::Light2026,
            BuiltinTheme::HighContrastDark,
            BuiltinTheme::HighContrastLight,
        };
        for (const auto theme : themes) {
            const auto& data = builtin_color_theme(theme);
            workbench.set_color_theme(std::make_shared<ColorTheme>(data));
            render_checked(draw_frame, options, report, std::string("theme ") + data.label);
        }
        workbench.set_color_theme(nullptr);
        render_checked(draw_frame, options, report, "theme restore");
    }

    if (!options.settings_action.empty()) {
        if (!registration.dispatch(controller, actions, options.settings_action)) {
            report.errors.push_back("settings: dispatch failed for " + options.settings_action);
        } else {
            render_checked(draw_frame, options, report, "settings open");
            if (!workbench.modal_open()) {
                report.errors.push_back("settings: modal did not open");
            }
            if (!registration.input({{-1.f, -1.f}, {}, {QuickPickKey::Dismiss}})) {
                report.errors.push_back("settings: Escape was not consumed");
            }
            render_checked(draw_frame, options, report, "settings close");
            if (workbench.modal_open()) {
                report.errors.push_back("settings: modal did not close");
            }
        }
    }

    if (options.check_palette) {
        registration.open_palette(workbench, actions);
        render_checked(draw_frame, options, report, "palette open");
        if (!workbench.quick_pick_open()) {
            report.errors.push_back("palette: Quick Pick did not open");
        }
        workbench.input_quick_pick({{-1.f, -1.f}, {}, {QuickPickKey::Dismiss}});
        render_checked(draw_frame, options, report, "palette close");
        if (workbench.quick_pick_open()) {
            report.errors.push_back("palette: Quick Pick did not close");
        }
    }

    if (!options.stories_path.empty()) {
        check_stories(registration.manifest(), options.stories_path, report);
    }

    report.passed = report.errors.empty();
    return report;
}

}
