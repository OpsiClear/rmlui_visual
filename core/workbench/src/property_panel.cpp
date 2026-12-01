#include <rmlui_visual/property_panel.hpp>
#include "rml_document.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>

namespace rmlui_visual {
namespace {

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
        for (const auto& component : field.components)
            markup += text_input_markup(field.id + "-" + component.suffix, component.draft, component.placeholder,
                    title, field.label + " " + component.label, field.enabled);
        return markup + "</div></div>";
    }
    if (field.kind == PropertyKind::Color) {
        // The swatch's fill is the field's data, so it is the form's only inline color.
        const auto color = normalized_color(field.draft);
        return markup + "<div class=\"property-controls\"><span class=\"property-swatch\" aria-hidden=\"true\" "
            "style=\"background-color: " + color.value_or("transparent") + "\"></span>" +
            text_input_markup(field.id, field.draft, field.placeholder, {}, {}, field.enabled) + "</div></div>";
    }
    if (field.kind == PropertyKind::Choice || field.kind == PropertyKind::Boolean) {
        const bool mixed = !field.placeholder.empty() && field.draft.empty();
        markup += "<select id=\"" + id + "\"" + disabled + ">";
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
        return markup + "</select></div>";
    }

    auto title = range_label(field.range);
    if (title.empty() && field.draft.size() > 40) title = field.draft;
    return markup + text_input_markup(field.id, field.draft, field.placeholder, title, {}, field.enabled) + "</div>";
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
    }
    return {{}, "Unsupported property field"};
}

}
