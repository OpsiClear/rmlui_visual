#pragma once

#include <string>
#include <string_view>

namespace Rml { class Element; }

namespace rmlui_visual {

// The workbench's visual vocabulary as RCSS custom properties: spacing,
// control sizes, type, shape and color roles for the dark theme, with
// body.light switching the color roles. Every embedded stylesheet reads these
// instead of writing literals, and the workbench prepends this sheet to every
// document, so a host stylesheet can restyle the workbench by redefining them.
// Put it first in a host content document too, so that module panes there use
// the same tokens.
const std::string& design_tokens_stylesheet();

// RmlUi recomputes dp lengths after a density change only for properties
// written in dp. A value substituted from var() keeps the previous ratio.
// Call this on the document body after changing the ratio: it dirties each
// metric token so every dependant resolves again. The inline value is removed
// at once, so stylesheet definitions keep priority.
void refresh_design_metrics(Rml::Element& body);

// The dp number of a metric token as it resolves on the element, so a host override applies. It falls back to the
// table default. An unknown name throws std::invalid_argument. Use it where C++ geometry mirrors a stylesheet size.
float design_metric(Rml::Element& element, std::string_view name);

}
