#pragma once

#include <rmlui_visual/property_field.hpp>
#include <string>
#include <vector>

namespace rmlui_visual {

// Render native RmlUi controls with stable IDs. A host can style .property
// and .field-label and handle value changes and inclusion by control ID.
// A Vector field's row adds .property-vector and a Color field's row
// .property-color, and their inputs sit in a .property-controls row. A Color
// field starts that row with a .property-swatch filled with the draft's
// color, which has no size until the host's sheet gives it one.
// A key state other than None adds a <button> with the classes .property-key, .property-animated or .property-keyed,
// and .has-icon after its input, named "Key <label>" (with the component's label for a component), and puts any
// other field's input and button in a .property-controls row; a field without key states writes the markup it wrote
// before key states. The button holds only the key glyph, which Workbench::theme_stylesheet() styles and centers; the
// button has no size, color or tab index until the host's sheet gives it them. A click reaches the host's listeners
// like any other control's event, and one on the glyph targets the button. The button of a disabled field carries
// disabled="disabled", and the host ignores its clicks. The "-key" suffix is reserved: a field ID must not end in
// "-key", so that "<field id>-<suffix>-key" never names another field's button.
std::string property_panel_markup(const std::vector<PropertyField>& fields);
std::string property_field_markup(const PropertyField& field);

// Standard is the one-argument panel's layout. Explicit names the controls directly and
// groups each vector's inputs under the field label. Each .property-component holds a
// visible .property-axis label, its input and the optional key button, in that order.
enum class PropertyPanelLabels { Standard, Explicit };
std::string property_panel_markup(const std::vector<PropertyField>& fields, PropertyPanelLabels labels);

} // namespace rmlui_visual
