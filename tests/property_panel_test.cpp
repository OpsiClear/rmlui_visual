#include "check.hpp"

#include <rmlui_visual/property_panel.hpp>

#include <string>
#include <variant>

using namespace rmlui_visual;

int main() {
    return run_cases("property_panel_test", {
        {"vector_markup_has_one_input_per_component", [] {
            PropertyField field;
            field.id = "inspector-location";
            field.label = "Location";
            field.kind = PropertyKind::Vector;
            field.components = {{"x", "X", "1", ""}, {"y", "Y", "", "Mixed"}, {"z", "Z", "3", ""}};
            const auto markup = property_panel_markup({field});
            for (const auto* id : {"inspector-location-x", "inspector-location-y", "inspector-location-z"})
                check(markup.find(std::string("id=\"") + id + "\"") != std::string::npos, "component input missing");
            check(markup.find("placeholder=\"Mixed\"") != std::string::npos, "component placeholder missing");
            check(markup.find("aria-label=\"Location Y\"") != std::string::npos, "component label missing");
            check(markup.find("id=\"inspector-location\"") == std::string::npos, "a vector has no whole-field input");
            check(markup.find("property-vector") != std::string::npos, "vector row class missing");
            const auto x = markup.find("id=\"inspector-location-x\"");
            const auto y = markup.find("id=\"inspector-location-y\"");
            const auto z = markup.find("id=\"inspector-location-z\"");
            check(x < y && y < z, "components are out of order");
        }},
        {"vector_components_validate_as_reals_in_range", [] {
            PropertyField field;
            field.id = "inspector-scale";
            field.kind = PropertyKind::Vector;
            field.range = SettingRange{0.001, 1000};
            field.components = {{"x", "X", "1", ""}, {"y", "Y", "1", ""}, {"z", "Z", "1", ""}};
            const auto two = validate_property(field, "2");
            check(two && std::get<double>(*two.value) == 2.0, "a component in range was refused");
            check(!validate_property(field, "0"), "a component out of range was accepted");
            check(!validate_property(field, "abc"), "a component that is not a number was accepted");
        }},
        {"color_validates_and_normalizes", [] {
            PropertyField field;
            field.kind = PropertyKind::Color;
            check(std::get<std::string>(*validate_property(field, "#ff8000").value) == "#FF8000FF", "normalize");
            check(std::get<std::string>(*validate_property(field, "#Ff800080").value) == "#FF800080",
                    "normalize with alpha");
            check(!validate_property(field, "orange") && !validate_property(field, "#ff80"), "bad colors accepted");
            check(!validate_property(field, "#ff80zz") && !validate_property(field, "ff8000") &&
                    !validate_property(field, "#ff8000ff00") && !validate_property(field, ""), "bad colors accepted");
        }},
        {"color_markup_escapes_the_draft", [] {
            PropertyField field;
            field.id = "inspector-color";
            field.label = "Color";
            field.kind = PropertyKind::Color;
            field.draft = "#c8c8c8";
            auto markup = property_panel_markup({field});
            check(markup.find("id=\"inspector-color\"") != std::string::npos, "color input missing");
            check(markup.find("value=\"#c8c8c8\"") != std::string::npos, "color draft missing");
            check(markup.find("<span class=\"property-swatch\" aria-hidden=\"true\" "
                    "style=\"background-color: #C8C8C8FF\">") != std::string::npos, "swatch missing");

            field.draft = "\"><x>";
            markup = property_panel_markup({field});
            check(markup.find("<x>") == std::string::npos, "the draft was not escaped");
            check(markup.find("value=\"&quot;&gt;&lt;x&gt;\"") != std::string::npos, "the escaped draft is missing");
            check(markup.find("style=\"background-color: transparent\"") != std::string::npos,
                    "an invalid draft did not give a transparent swatch");
        }},
    });
}
