#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/icon_names.hpp>
#include "exact_number.hpp"
#include "icon_markup.hpp"
#include "rml_document.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace rmlui_visual {
namespace {

using namespace exact;

// The glyph of every key button.
constexpr std::string_view property_key_icon = "$(diamond)";
// The longest Time draft read. An exact decimal costs time quadratic in its digits, so a longer one, such as a large
// paste, is refused unread.
constexpr std::size_t time_draft_max_length = 100;

bool valid_rate(PropertyFrameRate rate) { return rate.numerator > 0 && rate.denominator > 0; }

std::uint64_t magnitude(std::int64_t value) {
    return value < 0 ? std::uint64_t(0) - std::uint64_t(value) : std::uint64_t(value);
}

// A decimal number as sign * digits * 10^exponent, with no leading or trailing zero digit; zero has no digits.
struct Decimal {
    bool negative = false;
    std::string digits;
    std::int64_t exponent = 0;
};

std::optional<Decimal> parse_decimal(std::string_view text) {
    // Larger exponents only matter as "too large" or "too small", and stay far from int64's ends.
    constexpr std::int64_t exponent_cap = 1'000'000'000;
    Decimal number;
    std::size_t at = 0;
    const auto digit = [&] { return at < text.size() && text[at] >= '0' && text[at] <= '9'; };
    if (at < text.size() && (text[at] == '+' || text[at] == '-')) number.negative = text[at++] == '-';
    bool any = false;
    for (; digit(); ++at, any = true) number.digits += text[at];
    if (at < text.size() && text[at] == '.') {
        for (++at; digit(); ++at, any = true) {
            number.digits += text[at];
            --number.exponent;
        }
    }
    if (!any) return {};
    if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
        ++at;
        bool negative = false;
        if (at < text.size() && (text[at] == '+' || text[at] == '-')) negative = text[at++] == '-';
        if (!digit()) return {};
        std::int64_t exponent = 0;
        for (; digit(); ++at) exponent = std::min(exponent_cap, exponent * 10 + (text[at] - '0'));
        number.exponent += negative ? -exponent : exponent;
    }
    if (at != text.size()) return {};
    const auto first = number.digits.find_first_not_of('0');
    number.digits.erase(0, std::min(first, number.digits.size()));
    while (!number.digits.empty() && number.digits.back() == '0') {
        number.digits.pop_back();
        ++number.exponent;
    }
    return number;
}

std::string range_label(const PropertyRange& range) {
    if (const auto* integers = std::get_if<IntegerPropertyRange>(&range))
        return "Range " + std::to_string(integers->minimum) + " to " + std::to_string(integers->maximum);
    if (const auto* reals = std::get_if<SettingRange>(&range)) {
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << "Range " << reals->minimum << " to " << reals->maximum;
        return text.str();
    }
    return {};
}

std::string_view trim_number(std::string_view text) {
    constexpr std::string_view whitespace = " \t\r\n\v\f";
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::string option_markup(std::string_view value, std::string_view label, bool selected) {
    return "<option value=\"" + escaped(value) + "\"" +
        (selected ? " selected=\"selected\"" : "") + ">" + escaped(label) + "</option>";
}

std::string text_input_markup(std::string_view id, std::string_view draft, std::string_view placeholder,
        std::string_view title, std::string_view accessible_label, bool enabled) {
    std::string markup = "<input id=\"" + escaped(id) + "\" type=\"text\" value=\"" + escaped(draft) +
        "\" placeholder=\"" + escaped(placeholder) + "\" title=\"" + escaped(title) + "\"";
    if (!accessible_label.empty()) markup += " aria-label=\"" + escaped(accessible_label) + "\"";
    return markup + (enabled ? "" : " disabled=\"disabled\"") + "/>";
}

bool hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

PropertyValidation validate_real(const PropertyRange& range, std::string_view draft) {
    std::istringstream input{std::string(trim_number(draft))};
    input.imbue(std::locale::classic());
    double value = 0;
    if (!(input >> value) || !input.eof() || !std::isfinite(value))
        return {{}, "Enter a finite number"};
    const auto* reals = std::get_if<SettingRange>(&range);
    if (reals && !(reals->minimum <= value && value <= reals->maximum))
        return {{}, range_label(range)};
    return {PropertyValue{value}, {}};
}

std::optional<std::string> normalized_color(std::string_view draft) {
    const auto text = trim_number(draft);
    if ((text.size() != 7 && text.size() != 9) || text.front() != '#') return {};
    std::string color = "#";
    for (const char c : text.substr(1)) {
        if (!hex_digit(c)) return {};
        color += c >= 'a' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    if (color.size() == 7) color += "FF";
    return color;
}

PropertyValidation validate_time(PropertyFrameRate rate, std::string_view draft) {
    if (!valid_rate(rate)) return {{}, "The field has no valid frame rate"};
    if (draft.size() > time_draft_max_length) return {{}, "Enter a finite number"};
    const auto number = parse_decimal(trim_number(draft));
    if (!number) return {{}, "Enter a finite number"};
    if (number->digits.empty()) return {PropertyValue{std::int64_t{0}}, {}};
    // A frame lasts between 705,600,000 / (2^63 - 1) and (2^63 - 1) * 705,600,000 flicks, so 10^30 frames or more
    // leave int64, and less than 10^-29 frames lie within a flick after zero or before it.
    const auto order = std::int64_t(number->digits.size()) + number->exponent;
    if (order > 30) return {{}, "Enter a finite number"};
    if (order <= -29) return {PropertyValue{std::int64_t{number->negative ? 0 : 1}}, {}};
    Natural digits;
    for (const char c : number->digits) multiply_add(digits, 10, static_cast<std::uint32_t>(c - '0'));
    const auto frame = product(natural(std::uint64_t(rate.denominator)), natural(property_flicks_per_second));
    auto dividend = product(digits, frame);
    auto divisor = natural(std::uint64_t(rate.numerator));
    if (number->exponent >= 0)
        dividend = product(dividend, power_of_ten(std::size_t(number->exponent)));
    else
        divisor = product(divisor, power_of_ten(std::size_t(-number->exponent)));
    // The first flick at or after the exact time: the ceiling of a positive product, the floor of a negative one's
    // magnitude.
    bool inexact = false;
    auto flicks = floor_quotient(std::move(dividend), divisor, inexact);
    if (inexact && !number->negative) add(flicks, natural(1));
    // -2^63 is the one magnitude that fits only when negative.
    const auto limit = natural(std::uint64_t(std::numeric_limits<std::int64_t>::max()) + (number->negative ? 1 : 0));
    if (compare(flicks, limit) > 0) return {{}, "Enter a finite number"};
    std::uint64_t value = 0;
    for (auto i = flicks.size(); i-- > 0;) value = (value << 32) | flicks[i];
    return {PropertyValue{number->negative ? std::int64_t(std::uint64_t(0) - value) : std::int64_t(value)}, {}};
}

std::string key_button_markup(const std::string& id, const std::string& label, PropertyKeyState key, bool enabled) {
    if (key == PropertyKeyState::None) return {};
    const char* state = key == PropertyKeyState::Animated ? " property-animated" :
        key == PropertyKeyState::Keyed ? " property-keyed" : "";
    const auto name = escaped(accessible_icon_name(property_key_icon, "Key " + label));
    return "<button id=\"" + escaped(id + "-key") + "\" class=\"property-key" + state + " has-icon\" title=\"" +
        name + "\" aria-label=\"" + name + "\"" + (enabled ? "" : " disabled=\"disabled\" aria-disabled=\"true\"") +
        ">" + glyph_markup(property_key_icon) + "</button>";
}

}

std::string property_field_markup(const PropertyField& field) {
    const auto id = escaped(field.id);
    const auto disabled = field.enabled ? "" : " disabled=\"disabled\"";
    const bool vector = field.kind == PropertyKind::Vector;
    const auto target = vector && !field.components.empty() ?
        escaped(field.id + "-" + field.components.front().suffix) : id;
    std::string label = "<label for=\"" + target + "\">" + escaped(field.label) + "</label>";
    if (field.inclusion) {
        const auto& inclusion = *field.inclusion;
        label = "<div class=\"field-label" + std::string(inclusion.selected ? " included" : "") + "\">"
            "<input id=\"" + escaped(inclusion.id) + "\" type=\"checkbox\" title=\"" +
            escaped(inclusion.label) + "\"" +
            (inclusion.selected ? " checked=\"checked\"" : "") + disabled + ">"
            "<span class=\"checkmark\">" + escaped(inclusion.checkmark) + "</span></input>" +
            label + "</div>";
    }
    const char* row = vector ? "property property-vector" :
        field.kind == PropertyKind::Color ? "property property-color" : "property";
    std::string markup = "<div class=\"" + std::string(row) + "\">" + label;
    if (vector) {
        const auto title = range_label(field.range);
        markup += "<div class=\"property-controls\">";
        for (const auto& component : field.components) {
            const auto component_id = field.id + "-" + component.suffix;
            const auto component_label = field.label + " " + component.label;
            markup += text_input_markup(component_id, component.draft, component.placeholder, title, component_label,
                    field.enabled) + key_button_markup(component_id, component_label, component.key, field.enabled);
        }
        return markup + "</div></div>";
    }
    const auto key = key_button_markup(field.id, field.label, field.key, field.enabled);
    if (field.kind == PropertyKind::Color) {
        // The swatch's fill is the field's data, so it is the form's only inline color.
        const auto color = normalized_color(field.draft);
        return markup + "<div class=\"property-controls\"><span class=\"property-swatch\" aria-hidden=\"true\" "
            "style=\"background-color: " + color.value_or("transparent") + "\"></span>" +
            text_input_markup(field.id, field.draft, field.placeholder, {}, {}, field.enabled) + key + "</div></div>";
    }
    // A key button shares a row with the control it keys.
    const std::string controls = key.empty() ? "" : "<div class=\"property-controls\">";
    const std::string end = key + (key.empty() ? "" : "</div>") + "</div>";
    if (field.kind == PropertyKind::Choice || field.kind == PropertyKind::Boolean) {
        const bool mixed = !field.placeholder.empty() && field.draft.empty();
        markup += controls + "<select id=\"" + id + "\"" + disabled + ">";
        if (mixed)
            markup += "<option value=\"\" selected=\"selected\" disabled=\"disabled\">" +
                escaped(field.placeholder) + "</option>";
        if (field.kind == PropertyKind::Boolean) {
            markup += option_markup("0", "0", !mixed && (field.draft == "0" || field.draft == "false"));
            markup += option_markup("1", "1", !mixed && (field.draft == "1" || field.draft == "true"));
        } else {
            for (const auto& choice : field.choices)
                markup += option_markup(choice.value, choice.label, !mixed && choice.value == field.draft);
        }
        return markup + "</select>" + end;
    }

    auto title = range_label(field.range);
    if (title.empty() && field.draft.size() > 40) title = field.draft;
    return markup + controls + text_input_markup(field.id, field.draft, field.placeholder, title, {}, field.enabled) +
        end;
}

std::string time_draft(std::int64_t flicks, PropertyFrameRate rate) {
    if (!valid_rate(rate)) return {};
    const auto frame = product(natural(std::uint64_t(rate.denominator)), natural(property_flicks_per_second));
    auto thousandths = product(natural(magnitude(flicks)), natural(std::uint64_t(rate.numerator)));
    multiply_add(thousandths, 1000, 0);
    auto text = decimal(rounded_quotient(thousandths, frame));
    if (text.size() < 4) text.insert(0, 4 - text.size(), '0');
    text.insert(text.size() - 3, 1, '.');
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return flicks < 0 && text != "0" ? "-" + text : text;
}

std::string property_panel_markup(const std::vector<PropertyField>& fields) {
    std::string markup;
    for (const auto& field : fields) markup += property_field_markup(field);
    return markup;
}

PropertyValidation validate_property(const PropertyField& field, std::string_view draft) {
    if (!field.enabled) return {{}, "This field is read-only"};
    switch (field.kind) {
    case PropertyKind::Text:
        return {PropertyValue{std::string(draft)}, {}};
    case PropertyKind::Choice:
        if (std::any_of(field.choices.begin(), field.choices.end(),
                [draft](const auto& choice) { return choice.value == draft; }))
            return {PropertyValue{std::string(draft)}, {}};
        return {{}, "Choose an available value"};
    case PropertyKind::Boolean:
        if (draft == "1" || draft == "true") return {PropertyValue{true}, {}};
        if (draft == "0" || draft == "false") return {PropertyValue{false}, {}};
        return {{}, "Choose a boolean value"};
    case PropertyKind::Integer: {
        auto text = trim_number(draft);
        if (!text.empty() && text.front() == '+') {
            text.remove_prefix(1);
            if (!text.empty() && text.front() == '-') return {{}, "Enter a whole number"};
        }
        if (text.empty()) return {{}, "Enter a whole number"};
        std::int64_t value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
            return {{}, "Enter a whole number"};
        const auto* range = std::get_if<IntegerPropertyRange>(&field.range);
        if (range && (value < range->minimum || value > range->maximum))
            return {{}, range_label(field.range)};
        return {PropertyValue{value}, {}};
    }
    case PropertyKind::Real:
    case PropertyKind::Vector:
        return validate_real(field.range, draft);
    case PropertyKind::Color:
        if (auto color = normalized_color(draft)) return {PropertyValue{std::move(*color)}, {}};
        return {{}, "Enter a color as #RRGGBB or #RRGGBBAA"};
    case PropertyKind::Time:
        return validate_time(field.frame_rate, draft);
    }
    return {{}, "Unsupported property field"};
}

}
