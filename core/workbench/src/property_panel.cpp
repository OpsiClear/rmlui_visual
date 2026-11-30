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

}

std::string property_field_markup(const PropertyField& field) {
    const auto id = escaped(field.id);
    const auto disabled = field.enabled ? "" : " disabled=\"disabled\"";
    std::string label = "<label for=\"" + id + "\">" + escaped(field.label) + "</label>";
    if (field.inclusion) {
        const auto& inclusion = *field.inclusion;
        label = "<div class=\"field-label" + std::string(inclusion.selected ? " included" : "") + "\">"
            "<input id=\"" + escaped(inclusion.id) + "\" type=\"checkbox\" title=\"" +
            escaped(inclusion.label) + "\"" +
            (inclusion.selected ? " checked=\"checked\"" : "") + disabled + ">"
            "<span class=\"checkmark\">" + escaped(inclusion.checkmark) + "</span></input>" +
            label + "</div>";
    }
    std::string markup = "<div class=\"property\">" + label;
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
    return markup + "<input id=\"" + id + "\" type=\"text\" value=\"" + escaped(field.draft) +
        "\" placeholder=\"" + escaped(field.placeholder) + "\" title=\"" + escaped(title) + "\"" +
        disabled + "/></div>";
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
    case PropertyKind::Real: {
        std::istringstream input{std::string(trim_number(draft))};
        input.imbue(std::locale::classic());
        double value = 0;
        if (!(input >> value) || !input.eof() || !std::isfinite(value))
            return {{}, "Enter a finite number"};
        const auto* range = std::get_if<SettingRange>(&field.range);
        if (range && !(range->minimum <= value && value <= range->maximum))
            return {{}, range_label(field.range)};
        return {PropertyValue{value}, {}};
    }
    }
    return {{}, "Unsupported property field"};
}

}
