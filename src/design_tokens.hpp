#pragma once

#include <string>

namespace Rml { class Element; }

namespace rmlui_visual {

// The workbench's visual vocabulary as RCSS custom properties: spacing,
// control sizes, type, shape and color roles for the dark theme, with
// body.light switching the color roles. Every embedded stylesheet reads these
// instead of writing literals, and the workbench prepends this sheet to every
// document, so a host stylesheet can restyle the workbench by redefining them.
const std::string& design_tokens_stylesheet();

// RmlUi recomputes dp lengths after a density change only for properties
// written in dp. A value substituted from var() keeps the previous ratio.
// Call this on the document body after changing the ratio: it dirties each
// metric token so every dependant resolves again. The inline value is removed
// at once, so stylesheet definitions keep priority.
void refresh_design_metrics(Rml::Element& body);

}
