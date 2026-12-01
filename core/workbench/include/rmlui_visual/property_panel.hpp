#pragma once

#include <rmlui_visual/settings.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

enum class PropertyKind { Text, Integer, Real, Boolean, Choice, Vector, Color, Time };

// Whether a field or component shows a key button and how. None shows no button. Unkeyed shows one for a value that
// can be keyed but is not animated, Animated one for a value that keys drive, and Keyed one for a value with a key at
// the time the form shows.
enum class PropertyKeyState { None, Unkeyed, Animated, Keyed };

// The frames per second of a Time field, numerator / denominator.
struct PropertyFrameRate {
    std::int64_t numerator = 24, denominator = 1;
};

// Flicks per second, as rmlui_visual::flicks_per_second in operators, which the workbench does not include.
inline constexpr std::int64_t property_flicks_per_second = 705'600'000;

using PropertyValue = std::variant<std::string, std::int64_t, double, bool>;
struct IntegerPropertyRange { std::int64_t minimum, maximum; };
using PropertyRange = std::variant<std::monostate, IntegerPropertyRange, SettingRange>;

struct PropertyChoice {
    std::string value, label;
};

// One numeric input of a Vector field. Its control ID is "<field id>-<suffix>".
struct PropertyComponent {
    std::string suffix, label, draft, placeholder;
    // A key button after this component's input, "<field id>-<suffix>-key".
    PropertyKeyState key = PropertyKeyState::None;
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
    // Time only: the rate whose frames the draft counts.
    PropertyFrameRate frame_rate;
    // A key button after the field's input, "<field id>-key". A Vector field takes its components' states instead.
    PropertyKeyState key = PropertyKeyState::None;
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

// The draft of a Time field: the frame of the flicks at the rate with up to three decimals, trailing zeros and a
// trailing point removed, "-0" written as "0". An empty string for a rate whose parts are not both positive.
// The frame is the exact fraction flicks * numerator / (denominator * property_flicks_per_second) rounded once to the
// nearest thousandth, a half away from zero, so a time on a frame shows that frame's number. A typed draft converts
// back to the first flick at or after the exact time it names (see validate_property()).
std::string time_draft(std::int64_t flicks, PropertyFrameRate rate);

// Validate on commit so the form can retain partially entered numeric drafts.
// Callers still control persistence and whether an optional field is included.
// A Vector field validates one component's draft as a Real against the field's range. A Color field accepts
// #RRGGBB or #RRGGBBAA in either case, and its value is the upper-case #RRGGBBAA string.
// A Time field accepts a decimal number of frames at its frame rate, with an optional sign and exponent, and its value
// is std::int64_t flicks: the first flick at or after the exact time of that many frames (the ceiling of the exact
// product, before zero too). A frame holds the times from its start up to the next frame's start, so a typed whole
// frame lands in that frame at every rate whose frame lasts at least a flick, and on exactly its start at a rate with
// whole flicks per frame. A number that is not finite, or whose flicks leave int64, is refused, and so is a draft
// longer than 100 characters, unread.
PropertyValidation validate_property(const PropertyField& field, std::string_view draft);

}
