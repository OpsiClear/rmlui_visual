#include "check.hpp"

#include <rmlui_visual/property_panel.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

// One field of every kind that existed before key states, none of them keyed.
std::vector<PropertyField> unkeyed_fields() {
    PropertyField name{"inspector-name", "Name", "Cube <1>"};
    name.placeholder = "Mixed";
    PropertyField count{"count", "Count", "3", PropertyKind::Integer, IntegerPropertyRange{0, 10}};
    PropertyField opacity{"opacity", "Opacity", "0.5", PropertyKind::Real, SettingRange{0, 1}};
    PropertyField visible{"visible", "Visible", "1", PropertyKind::Boolean};
    PropertyField mode{"mode", "Mode", "b", PropertyKind::Choice, {}, {{"a", "A"}, {"b", "B"}}};
    mode.inclusion = PropertyInclusion{"mode-include", "Include", "x", true};
    mode.enabled = false;
    PropertyField location{"inspector-location", "Location", "", PropertyKind::Vector};
    location.components = {{"x", "X", "1", ""}, {"y", "Y", "", "Mixed"}};
    PropertyField color{"inspector-color", "Color", "#c8c8c8", PropertyKind::Color};
    return {name, count, opacity, visible, mode, location, color};
}

// What property_panel_markup() wrote for unkeyed_fields() before fields had key states.
constexpr const char* unkeyed_markup =
        "<div class=\"property\"><label for=\"inspector-name\">Name</label>"
        "<input id=\"inspector-name\" type=\"text\" value=\"Cube &lt;1&gt;\" placeholder=\"Mixed\" title=\"\"/>"
        "</div><div class=\"property\"><label for=\"count\">Count</label>"
        "<input id=\"count\" type=\"text\" value=\"3\" placeholder=\"\" title=\"Range 0 to 10\"/></div>"
        "<div class=\"property\"><label for=\"opacity\">Opacity</label>"
        "<input id=\"opacity\" type=\"text\" value=\"0.5\" placeholder=\"\" title=\"Range 0 to 1\"/></div>"
        "<div class=\"property\"><label for=\"visible\">Visible</label><select id=\"visible\">"
        "<option value=\"0\">0</option><option value=\"1\" selected=\"selected\">1</option></select></div>"
        "<div class=\"property\"><div class=\"field-label included\">"
        "<input id=\"mode-include\" type=\"checkbox\" title=\"Include\" checked=\"checked\" disabled=\"disabled\">"
        "<span class=\"checkmark\">x</span></input><label for=\"mode\">Mode</label></div>"
        "<select id=\"mode\" disabled=\"disabled\"><option value=\"a\">A</option>"
        "<option value=\"b\" selected=\"selected\">B</option></select></div>"
        "<div class=\"property property-vector\"><label for=\"inspector-location-x\">Location</label>"
        "<div class=\"property-controls\">"
        "<input id=\"inspector-location-x\" type=\"text\" value=\"1\" placeholder=\"\" title=\"\" "
        "aria-label=\"Location X\"/>"
        "<input id=\"inspector-location-y\" type=\"text\" value=\"\" placeholder=\"Mixed\" title=\"\" "
        "aria-label=\"Location Y\"/>"
        "</div></div><div class=\"property property-color\"><label for=\"inspector-color\">Color</label>"
        "<div class=\"property-controls\">"
        "<span class=\"property-swatch\" aria-hidden=\"true\" style=\"background-color: #C8C8C8FF\"></span>"
        "<input id=\"inspector-color\" type=\"text\" value=\"#c8c8c8\" placeholder=\"\" title=\"\"/></div>"
        "</div>";

PropertyField time_field(PropertyFrameRate rate) {
    PropertyField field{"t", "Time", "", PropertyKind::Time};
    field.frame_rate = rate;
    return field;
}

std::int64_t flicks_of(const PropertyField& field, std::string_view draft) {
    const auto validation = validate_property(field, draft);
    check(bool(validation), ("a time draft was refused: " + std::string(draft)).c_str());
    return std::get<std::int64_t>(*validation.value);
}

}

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
        {"explicit_labels_target_the_component_even_with_mixed_key_states", [] {
            PropertyField field{"pos", "A & B", "", PropertyKind::Vector};
            field.components = {{"x", "X", "1", ""}, {"y", "<Y>", "2", "", PropertyKeyState::Keyed}};
            const auto markup = property_panel_markup({field}, PropertyPanelLabels::Explicit);
            check(markup.find("role=\"group\" aria-label=\"A &amp; B\"") != std::string::npos, "unnamed vector");
            check(markup.find("for=\"pos-x\">X</label><input id=\"pos-x\"") != std::string::npos &&
                markup.find("for=\"pos-y\">&lt;Y&gt;</label><input id=\"pos-y\"") != std::string::npos,
                "a component label is missing or targets a different input");
            check(markup.find("aria-label=\"A &amp; B &lt;Y&gt;\"") != std::string::npos &&
                markup.find("aria-label=\"Key A &amp; B &lt;Y&gt;\" aria-pressed=\"true\"") != std::string::npos &&
                markup.find("pos-x-key") == std::string::npos, "incorrect component or key name and state");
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
        {"existing_initializers_still_compile", [] {
            // Every member a host could initialize by position before key states, in order.
            const PropertyComponent component{"x", "X", "1", "Mixed"};
            const PropertyField field{"id", "Label", "1", PropertyKind::Real, SettingRange{0, 2}, {{"a", "A"}},
                PropertyInclusion{"inc", "Include", "x", true}, "placeholder", false, {component}};
            check(component.key == PropertyKeyState::None && field.key == PropertyKeyState::None &&
                field.components.front().key == PropertyKeyState::None, "a key state does not default to None");
            check(field.frame_rate.numerator == 24 && field.frame_rate.denominator == 1, "the frame rate's default");
            check(field.placeholder == "placeholder" && !field.enabled && field.inclusion->selected,
                "a positional member moved");
        }},
        {"fields_without_key_states_keep_their_markup", [] {
            check(property_panel_markup(unkeyed_fields()) == unkeyed_markup, "the markup of unkeyed fields changed");
        }},
        {"time_fields_draft_frames_and_validate_flicks", [] {
            check(time_draft(705'600'000, {24, 1}) == "24" && time_draft(705'600'000 / 48, {24, 1}) == "0.5" &&
                time_draft(-1, {24, 1}) == "0" && time_draft(1, {0, 1}).empty(), "drafts");
            PropertyField field{"t", "Time", "", PropertyKind::Time};
            field.frame_rate = {30000, 1001};
            check(std::get<std::int64_t>(*validate_property(field, "1").value) == 23'543'520, "one frame at 29.97");
            check(!validate_property(field, "nan") && !validate_property(field, "1e30"), "invalid frames");
        }},
        {"time_drafts_round_to_thousandths_of_a_frame", [] {
            // At 24 fps a frame is 29,400,000 flicks and a thousandth of one 29,400. A half thousandth rounds away
            // from zero, and every draft is the exact fraction rounded once.
            const PropertyFrameRate fps24{24, 1};
            check(time_draft(14'700, fps24) == "0.001" && time_draft(14'699, fps24) == "0" &&
                time_draft(-14'700, fps24) == "-0.001" && time_draft(-14'699, fps24) == "0", "half a thousandth");
            check(time_draft(29'400'000 * 3 + 14'700'000, fps24) == "3.5" && time_draft(-29'400'000, fps24) == "-1" &&
                time_draft(-29'400'000 - 14'700'000, fps24) == "-1.5" && time_draft(0, fps24) == "0",
                "whole and half frames");
            check(time_draft(29'400'000 * 10 + 29'400 * 120, fps24) == "10.12", "trailing zeros are removed");
            check(time_draft(12'345'678'901'234, {30000, 1001}) == "524376.937", "a long time at 29.97");
            constexpr auto most = std::numeric_limits<std::int64_t>::max();
            constexpr auto least = std::numeric_limits<std::int64_t>::min();
            check(time_draft(most, fps24) == "313720137307.986" && time_draft(least, fps24) == "-313720137307.986",
                "the int64 ends");
            check(time_draft(most, {most, 1}) == "120564897576863117697557975884.683" &&
                time_draft(least, {1, most}) == "0", "extreme rates");
            check(time_draft(1, {-24, 1}).empty() && time_draft(1, {24, 0}).empty(), "a rate without positive parts");
        }},
        {"typed_frames_convert_to_the_first_flick_at_or_after", [] {
            const auto fps24 = time_field({24, 1});
            check(flicks_of(fps24, "1.5") == 44'100'000 && flicks_of(fps24, "-1") == -29'400'000 &&
                flicks_of(fps24, " +2 ") == 58'800'000 && flicks_of(fps24, ".5") == 14'700'000 &&
                flicks_of(fps24, "3.") == 88'200'000 && flicks_of(fps24, "1e2") == 2'940'000'000 &&
                flicks_of(fps24, "250E-2") == 73'500'000 && flicks_of(fps24, "-0") == 0, "frames at 24 fps");
            // One flick per frame: a position between two flicks takes the later one, before zero too.
            const auto flick_frames = time_field({705'600'000, 1});
            check(flicks_of(flick_frames, "0.5") == 1 && flicks_of(flick_frames, "-0.5") == 0 &&
                flicks_of(flick_frames, "0.4999999999999999999999") == 1 &&
                flicks_of(flick_frames, "2.0000000000000000000001") == 3 &&
                flicks_of(flick_frames, "-2.9999999999999999999999") == -2 && flicks_of(flick_frames, "7") == 7,
                "positions between flicks");
            check(flicks_of(flick_frames, "-9223372036854775808") == std::numeric_limits<std::int64_t>::min() &&
                flicks_of(flick_frames, "-9223372036854775808.5") == std::numeric_limits<std::int64_t>::min() &&
                flicks_of(flick_frames, "9223372036854775807") == std::numeric_limits<std::int64_t>::max() &&
                flicks_of(flick_frames, "9223372036854775806.5") == std::numeric_limits<std::int64_t>::max() &&
                !validate_property(flick_frames, "9223372036854775807.5") &&
                !validate_property(flick_frames, "-9223372036854775809"), "the int64 ends of the first flick");
            check(flicks_of(fps24, "1e-40") == 1 && flicks_of(fps24, "0.000000000000000000000000000000001") == 1 &&
                flicks_of(fps24, "-1e-40") == 0 && flicks_of(fps24, "-0.000000000000000000000000000000001") == 0,
                "tiny frames");
            // 313,720,137,307 frames of 29,400,000 flicks fit int64; one more frame does not.
            check(flicks_of(fps24, "313720137307") == 9'223'372'036'825'800'000 &&
                !validate_property(fps24, "313720137308") && !validate_property(fps24, "-313720137308"),
                "the int64 ends");
            for (const char* draft : {"", " ", "abc", "1.2.3", "0x10", "1e", "e3", "+-1", "inf", "-inf", "nan", "1 2",
                    "1e30", "1e999999999999999999999"})
                check(validate_property(fps24, draft).error == "Enter a finite number",
                    ("a draft that is not a time was accepted: " + std::string(draft)).c_str());
            check(!validate_property(time_field({0, 1}), "1"), "a field without a valid rate accepted a time");
        }},
        {"typed_frames_land_in_their_frames_at_inexact_rates", [] {
            // The frame that holds a time is floor(time * numerator / (denominator * flicks per second)), and a typed
            // frame converts to the first flick of that frame, so the flick before it lies in the previous frame.
            const auto frame_of = [](std::int64_t flicks, PropertyFrameRate rate) {
                const auto numerator = flicks * rate.numerator;
                const auto denominator = rate.denominator * property_flicks_per_second;
                return numerator >= 0 ? numerator / denominator : -((-numerator + denominator - 1) / denominator);
            };
            for (const PropertyFrameRate rate : {PropertyFrameRate{2997, 125}, PropertyFrameRate{2997, 100},
                    PropertyFrameRate{11, 1}, PropertyFrameRate{13, 1}}) {
                const auto field = time_field(rate);
                for (std::int64_t frame = -1000; frame <= 1000; ++frame) {
                    const auto flicks = flicks_of(field, std::to_string(frame));
                    check(frame_of(flicks, rate) == frame, "a typed frame landed outside its frame");
                    check(frame_of(flicks - 1, rate) == frame - 1, "a typed frame did not land on its first flick");
                }
            }
        }},
        {"long_time_drafts_are_refused_by_length", [] {
            // An exact decimal costs time quadratic in its digits, so a draft longer than 100 characters is refused
            // before it is read.
            const auto field = time_field({24, 1});
            const auto digits = [](std::size_t length) { return "1." + std::string(length - 2, '1'); };
            check(bool(validate_property(field, digits(100))), "a draft of 100 characters was refused");
            check(validate_property(field, digits(101)).error == "Enter a finite number",
                "a draft of 101 characters was accepted");
            check(validate_property(field, digits(100'000)).error == "Enter a finite number",
                "a pasted draft of 100,000 characters was accepted");
        }},
        {"frames_round_trip_without_drift", [] {
            // At 24000/1001 a frame is 29,429,400 flicks: a frame's draft is its number, and the number converts
            // back to the frame's time exactly, up to the frames near time_limit (2^52 flicks).
            const PropertyFrameRate rate{24000, 1001};
            const auto field = time_field(rate);
            const auto round_trip = [&](std::int64_t frame) {
                const auto flicks = frame * 29'429'400;
                const auto draft = time_draft(flicks, rate);
                check(draft == std::to_string(frame), "a frame's draft is not its number");
                check(flicks_of(field, draft) == flicks, "a frame drifted");
            };
            for (std::int64_t frame = -50'000; frame <= 50'000; ++frame) round_trip(frame);
            for (const std::int64_t frame : {std::int64_t{153'030'630}, std::int64_t{-153'030'630},
                    std::int64_t{99'999'999}})
                round_trip(frame);
            // A draft with three decimals comes back as itself.
            for (const char* draft : {"0.001", "-0.001", "12.345", "-7.5", "1000.999"})
                check(time_draft(flicks_of(field, draft), rate) == draft, "a draft did not come back");
        }},
        {"key_buttons_follow_the_key_state", [] {
            PropertyField color{"inspector-color", "Color", "#FF0000FF", PropertyKind::Color};
            color.key = PropertyKeyState::Keyed;
            const auto markup = property_field_markup(color);
            check(markup.find("id=\"inspector-color-key\"") != std::string::npos &&
                markup.find("property-keyed") != std::string::npos, "keyed button");
            PropertyField location{"inspector-location", "Location", "", PropertyKind::Vector};
            location.components = {{"x", "X", "0", ""}, {"y", "Y", "0", ""}};
            location.components[0].key = PropertyKeyState::Animated;
            location.components[1].key = PropertyKeyState::Unkeyed;
            const auto vector = property_field_markup(location);
            check(vector.find("id=\"inspector-location-x-key\"") != std::string::npos &&
                vector.find("id=\"inspector-location-y-key\"") != std::string::npos &&
                vector.find("property-animated") != std::string::npos && vector.find("id=\"inspector-location-key\"") ==
                std::string::npos, "component buttons");
            check(property_field_markup(PropertyField{"n", "Name", "A"}).find("-key\"") == std::string::npos, "None");
        }},
        {"key_buttons_are_named_buttons_after_their_inputs", [] {
            PropertyField color{"inspector-color", "Color", "#FF0000FF", PropertyKind::Color};
            color.key = PropertyKeyState::Keyed;
            const auto markup = property_field_markup(color);
            const auto button = markup.find("<button id=\"inspector-color-key\" "
                "class=\"property-key property-keyed has-icon\" title=\"Key Color\" aria-label=\"Key Color\" "
                "aria-pressed=\"true\">");
            check(button != std::string::npos, "the keyed button's markup");
            check(markup.find("id=\"inspector-color\"") < button, "the button comes before its input");
            check(markup.find("name=\"diamond\"", button) < markup.find("</button>", button),
                "the button does not show the key glyph");

            PropertyField location{"inspector-location", "Location", "", PropertyKind::Vector};
            location.components = {{"x", "X", "0", ""}, {"y", "Y", "0", ""}, {"z", "Z", "0", ""}};
            location.components[0].key = PropertyKeyState::Animated;
            location.components[2].key = PropertyKeyState::Unkeyed;
            const auto vector = property_field_markup(location);
            const auto x = vector.find("id=\"inspector-location-x\""), y = vector.find("id=\"inspector-location-y\"");
            const auto z = vector.find("id=\"inspector-location-z\"");
            const auto x_key = vector.find("<button id=\"inspector-location-x-key\" class=\"property-key "
                "property-animated has-icon\" title=\"Key Location X\" aria-label=\"Key Location X\" "
                "aria-pressed=\"false\">");
            const auto z_key = vector.find("<button id=\"inspector-location-z-key\" class=\"property-key has-icon\" "
                "title=\"Key Location Z\" aria-label=\"Key Location Z\" aria-pressed=\"false\">");
            check(x < x_key && x_key < y && z < z_key, "component buttons follow their inputs");
            check(vector.find("inspector-location-y-key") == std::string::npos, "a component without a key state");

            PropertyField time{"key-time", "Time <s>", "12.5", PropertyKind::Time};
            time.key = PropertyKeyState::Unkeyed;
            time.enabled = false;
            const auto timed = property_field_markup(time);
            check(timed.find("<div class=\"property\"><label for=\"key-time\">Time &lt;s&gt;</label>"
                "<div class=\"property-controls\"><input id=\"key-time\" type=\"text\" value=\"12.5\"") !=
                std::string::npos, "a keyed time field's input");
            check(timed.find("<button id=\"key-time-key\" class=\"property-key has-icon\" title=\"Key Time &lt;s&gt;\" "
                "aria-label=\"Key Time &lt;s&gt;\" aria-pressed=\"false\" disabled=\"disabled\" aria-disabled=\"true\">") !=
                std::string::npos, "a disabled field's button");

            PropertyField mode{"mode", "Mode", "a", PropertyKind::Choice, {}, {{"a", "A"}}};
            mode.key = PropertyKeyState::Animated;
            const auto choice = property_field_markup(mode);
            check(choice.find("</select><button id=\"mode-key\"") != std::string::npos, "a choice's button");

            PropertyField plain{"time", "Time", "3", PropertyKind::Time};
            check(property_field_markup(plain) == "<div class=\"property\"><label for=\"time\">Time</label>"
                "<input id=\"time\" type=\"text\" value=\"3\" placeholder=\"\" title=\"\"/></div>",
                "an unkeyed time field is a plain input");
        }},
    });
}
