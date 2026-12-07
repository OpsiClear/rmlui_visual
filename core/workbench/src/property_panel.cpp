#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/icon_names.hpp>
#include "icon_markup.hpp"
#include "rml_document.hpp"
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual {
namespace {

// The glyph of every key button.
constexpr std::string_view property_key_icon = "$(diamond)";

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

std::string key_button_markup(const std::string& id, const std::string& label, PropertyKeyState key, bool enabled) {
    if (key == PropertyKeyState::None) return {};
    const char* state = key == PropertyKeyState::Animated ? " property-animated" :
        key == PropertyKeyState::Keyed ? " property-keyed" : "";
    const auto name = escaped(accessible_icon_name(property_key_icon, "Key " + label));
    return "<button id=\"" + escaped(id + "-key") + "\" class=\"property-key" + state + " has-icon\" title=\"" +
        name + "\" aria-label=\"" + name + "\"" + (enabled ? "" : " disabled=\"disabled\" aria-disabled=\"true\"") +
        ">" + glyph_markup(property_key_icon) + "</button>";
}

} // namespace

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
        const auto title = property_range_label(field.range);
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
        const auto color = normalized_property_color(field.draft);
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

    auto title = property_range_label(field.range);
    if (title.empty() && field.draft.size() > 40) title = field.draft;
    return markup + controls + text_input_markup(field.id, field.draft, field.placeholder, title, {}, field.enabled) +
        end;
}

std::string property_panel_markup(const std::vector<PropertyField>& fields) {
    std::string markup;
    for (const auto& field : fields) markup += property_field_markup(field);
    return markup;
}

} // namespace rmlui_visual
