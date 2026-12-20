#pragma once

#include <rmlui_visual/appearance_contract.hpp>
#include <rmlui_visual/color_theme.hpp>

#include <string>
#include <string_view>

namespace Rml { class Context; class Element; }

namespace rmlui_visual {

// Per workbench, in logical units. DPI and whole-window zoom belong to Frame::scale, not to these metrics.
struct WorkbenchAppearance {
    bool compact = std::string_view(contract::density_default) == "compact";
    float text_size = static_cast<float>(contract::text_size_default);
    bool reduced_motion = contract::reduced_motion_default;
};

// The workbench's visual vocabulary as RCSS custom properties on body: spacing, control sizes, type and shape, then one
// --vscode-<id> variable for each registered color ID, with "." replaced by "-". An ID with no color is #00000000, or
// the variable of the color VS Code shows in its place. A high-contrast type also defines the --workbench-contrast-*
// colors from the theme, which a system contrast palette overrides on the body. Without layer support the shadow
// tokens, which are filter values, are none, because RmlUi draws a filtered element into a layer. Every embedded
// stylesheet reads these instead of writing literals, and the workbench puts its theme's sheet first in every document,
// so a host stylesheet can restyle the workbench by redefining them. Workbench::theme_stylesheet() returns the sheet of
// the active theme followed by the icon rule; put it first in a host content document too, so that module panes there
// use the same tokens and icons.
std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers = true);
std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers,
    const WorkbenchAppearance& appearance);

// Apply the same scrolling policy to a host's content contexts as to the workbench and Quick Pick.
void set_reduced_motion(Rml::Context& context, bool reduced);

// RmlUi recomputes dp lengths after a density change only for properties
// written in dp. A value substituted from var() keeps the previous ratio.
// Call this on the document body after changing the ratio: it dirties each
// metric token so every dependant resolves again. Existing inline declarations
// are restored; temporary overrides are removed so stylesheet definitions keep priority.
void refresh_design_metrics(Rml::Element& body);

// The dp number of a metric token as it resolves on the element, so a host override applies. It falls back to the
// table default. An unknown name or non-dp value throws std::invalid_argument, including a non-dp table default.
// Use it where C++ geometry mirrors a stylesheet size.
float design_metric(Rml::Element& element, std::string_view name);

}
