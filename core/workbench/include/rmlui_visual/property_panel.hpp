#pragma once

#include <rmlui_visual/settings.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

enum class PropertyKind { Text, Integer, Real, Boolean, Choice, Vector, Color };

using PropertyValue = std::variant<std::string, std::int64_t, double, bool>;
struct IntegerPropertyRange { std::int64_t minimum, maximum; };
using PropertyRange = std::variant<std::monostate, IntegerPropertyRange, SettingRange>;

struct PropertyChoice {
    std::string value, label;
};

// One numeric input of a Vector field. Its control ID is "<field id>-<suffix>".
struct PropertyComponent {
    std::string suffix, label, draft, placeholder;
};

struct PropertyInclusion {
    std::string id, label, checkmark;
    bool selected = false;
};

struct PropertyField {
    std::string id, label, draft;
    PropertyKind kind = PropertyKind::Text;
    PropertyRange range;
    std::vector<PropertyChoice> choices;
    std::optional<PropertyInclusion> inclusion;
    std::string placeholder;
    bool enabled = true;
    // Vector only: one numeric input per component, in order.
    std::vector<PropertyComponent> components;
};

struct PropertyValidation {
    std::optional<PropertyValue> value;
    std::string error;
    explicit operator bool() const { return value.has_value(); }
};

// Render native RmlUi controls with stable IDs. A host can style .property
// and .field-label and handle value changes and inclusion by control ID.
// A Vector field's row adds .property-vector and a Color field's row
// .property-color, and their inputs sit in a .property-controls row. A Color
// field starts that row with a .property-swatch filled with the draft's
// color, which has no size until the host's sheet gives it one.
std::string property_panel_markup(const std::vector<PropertyField>& fields);
std::string property_field_markup(const PropertyField& field);

// Validate on commit so the form can retain partially entered numeric drafts.
// Callers still control persistence and whether an optional field is included.
// A Vector field validates one component's draft as a Real against the field's range. A Color field accepts
// #RRGGBB or #RRGGBBAA in either case, and its value is the upper-case #RRGGBBAA string.
PropertyValidation validate_property(const PropertyField& field, std::string_view draft);

}
