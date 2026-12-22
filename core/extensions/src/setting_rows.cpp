#include "setting_rows.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>

namespace rmlui_visual::detail {
namespace {

using Json = nlohmann::json;
constexpr double unbounded = std::numeric_limits<double>::infinity();

class Row {
    const Json& row_;
    std::string id_;

public:
    explicit Row(const Json& row) : row_(row) {
        if (!row.is_object()) throw std::invalid_argument("A setting must be an object");
        const auto id = row.find("id");
        if (id == row.end() || !id->is_string() || id->get_ref<const std::string&>().empty())
            throw std::invalid_argument("A setting needs an ID");
        id_ = id->get<std::string>();
        static constexpr std::string_view fields[] = {"id", "title", "description", "section", "default", "choices",
            "minimum", "maximum", "step", "unit", "keywords"};
        for (const auto& field : row.items())
            if (std::find(std::begin(fields), std::end(fields), field.key()) == std::end(fields))
                fail("has an unknown field " + field.key());
    }

    const std::string& id() const { return id_; }
    [[noreturn]] void fail(const std::string& problem) const {
        throw std::invalid_argument("Setting \"" + id_ + "\" " + problem);
    }

    const Json* find(const char* field) const {
        const auto found = row_.find(field);
        return found == row_.end() ? nullptr : &*found;
    }

    std::string text(const Json* value, const char* field, bool required) const {
        if (!value && !required) return {};
        if (!value || !value->is_string()) fail(std::string("needs text in ") + field);
        auto result = value->get<std::string>();
        if (required && result.find_first_not_of(" \t\r\n") == std::string::npos)
            fail(std::string("needs text in ") + field);
        return result;
    }

    double number(const char* field, double omitted) const {
        const auto* value = find(field);
        if (!value) return omitted;
        if (!value->is_number() || !std::isfinite(value->get<double>())) fail(std::string("needs a number in ") + field);
        return value->get<double>();
    }
};

bool fits(std::string_view value) { return value.size() <= 1024 && value.find('\0') == std::string_view::npos; }

void read_choices(const Row& row, const Json& choices, SettingDefinition& setting) {
    if (!choices.is_array() || choices.empty()) row.fail("needs at least one choice");
    for (const auto& choice : choices) {
        if (!choice.is_object() || choice.size() != 2 || !choice.contains("value") || !choice.contains("label"))
            row.fail("needs a value and a label for each choice");
        auto value = row.text(&choice.at("value"), "choices", false);
        if (!fits(value)) row.fail("has a choice above 1024 bytes");
        if (std::find(setting.choices.begin(), setting.choices.end(), value) != setting.choices.end())
            row.fail("repeats the choice " + value);
        setting.choices.push_back(std::move(value));
        setting.choice_labels.push_back(row.text(&choice.at("label"), "choices", true));
    }
}

}

SettingDefinition read_setting(const Json& source) {
    const Row row(source);
    SettingDefinition setting{row.id(), row.text(row.find("title"), "title", true),
        row.text(row.find("section"), "section", true)};
    setting.description = row.text(row.find("description"), "description", false);
    setting.keywords = row.text(row.find("keywords"), "keywords", false);
    const auto* initial = row.find("default");
    if (!initial || !(initial->is_boolean() || initial->is_number() || initial->is_string()))
        row.fail("needs a boolean, a number or text as its default");
    const auto* choices = row.find("choices");
    if (choices && !initial->is_string()) row.fail("can only have choices with a text default");
    if (!initial->is_number())
        for (const auto* field : {"minimum", "maximum", "step", "unit"})
            if (row.find(field)) row.fail(std::string("can only have a ") + field + " with a number default");

    if (initial->is_boolean()) {
        setting.toggle = true;
        setting.initial = initial->get<bool>() ? "on" : "off";
        setting.choices = {"off", "on"};
        setting.choice_labels = {"Off", "On"};
    } else if (initial->is_number()) {
        const auto value = row.number("default", 0);
        const auto minimum = row.number("minimum", -unbounded), maximum = row.number("maximum", unbounded);
        if (minimum > maximum) row.fail("has a minimum above its maximum");
        if (value < minimum || value > maximum) row.fail("has a default outside its range");
        setting.initial = value;
        if (row.find("minimum") || row.find("maximum")) setting.range = SettingRange{minimum, maximum};
        setting.step = row.number("step", 0);
        if (row.find("step") && setting.step <= 0) row.fail("needs a step above 0");
        setting.unit = row.text(row.find("unit"), "unit", false);
    } else {
        auto value = initial->get<std::string>();
        if (choices) read_choices(row, *choices, setting);
        if (!fits(value)) row.fail("has a default above 1024 bytes");
        if (choices && std::find(setting.choices.begin(), setting.choices.end(), value) == setting.choices.end())
            row.fail("has a default that is not one of its choices");
        setting.initial = std::move(value);
    }
    return setting;
}

Json write_setting(const SettingDefinition& setting) {
    Json row = {{"id", setting.id}, {"title", setting.title}, {"section", setting.category}};
    if (!setting.description.empty()) row["description"] = setting.description;
    if (!setting.keywords.empty()) row["keywords"] = setting.keywords;
    if (const auto* number = std::get_if<double>(&setting.initial)) {
        row["default"] = *number;
        if (setting.range && setting.range->minimum != -unbounded) row["minimum"] = setting.range->minimum;
        if (setting.range && setting.range->maximum != unbounded) row["maximum"] = setting.range->maximum;
        if (setting.step > 0) row["step"] = setting.step;
        if (!setting.unit.empty()) row["unit"] = setting.unit;
        return row;
    }
    const auto& text = std::get<std::string>(setting.initial);
    if (setting.toggle) {
        row["default"] = text == "on";
        return row;
    }
    row["default"] = text;
    for (std::size_t i = 0; i < setting.choices.size(); ++i)
        row["choices"].push_back({{"value", setting.choices[i]},
            {"label", setting.choice_labels.empty() ? setting.choices[i] : setting.choice_labels[i]}});
    return row;
}

std::vector<SettingDefinition> read_application_settings(const Json& rows, const std::string& owner) {
    if (!rows.is_array()) throw std::invalid_argument("settings must be an array");
    static constexpr std::string_view reserved[] = {"appearance.", "accessibility.", "workbench.", "editor.",
        "notifications.", "extension.", "local."};
    std::vector<SettingDefinition> settings;
    std::set<std::string> ids;
    settings.reserve(rows.size());
    for (const auto& row : rows) {
        auto& setting = settings.emplace_back(read_setting(row));
        const auto fail = [&](const char* problem) {
            throw std::invalid_argument("Setting \"" + setting.id + "\" " + problem);
        };
        if (std::any_of(std::begin(reserved), std::end(reserved),
                [&](auto prefix) { return setting.id.compare(0, prefix.size(), prefix) == 0; }))
            fail("uses a prefix reserved for the framework");
        if (!ids.insert(setting.id).second) fail("is declared twice");
        setting.owner = owner;
    }
    return settings;
}

std::vector<std::string> read_optional_settings(const Json& ids) {
    auto result = ids.get<std::vector<std::string>>();
    std::set<std::string_view> seen;
    for (const auto& id : result) {
        const auto& catalog = contract::framework_catalog;
        if (std::none_of(catalog.begin(), catalog.end(), [&](const auto& spec) { return !spec.core && id == spec.id; }))
            throw std::invalid_argument("Not an optional framework setting: " + id);
        if (!seen.insert(id).second) throw std::invalid_argument("Repeated framework setting: " + id);
    }
    return result;
}

}
