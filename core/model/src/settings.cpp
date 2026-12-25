#include <rmlui_visual/settings.hpp>

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/search_text.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace rmlui_visual {
namespace {

std::string encode(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(text.size() * 2);
    for (unsigned char c : text) {
        result += hex[c >> 4];
        result += hex[c & 15];
    }
    return result;
}

std::optional<std::string> decode(std::string_view hex) {
    if (hex.size() % 2) return {};
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    std::string result;
    result.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int high = digit(hex[i]), low = digit(hex[i + 1]);
        if (high < 0 || low < 0) return {};
        result += static_cast<char>(high * 16 + low);
    }
    return result;
}

std::vector<SettingDefinition> appearance_definitions(std::initializer_list<contract::AppearanceSetting> catalog) {
    std::vector<SettingDefinition> definitions;
    definitions.reserve(catalog.size());
    for (const auto& spec : catalog) {
        SettingDefinition item{spec.id, spec.title, spec.category};
        if (const auto* scale = std::get_if<contract::ScaleRange>(&spec.initial)) {
            item.initial = scale->initial;
            item.range = SettingRange{scale->minimum, scale->maximum};
        } else {
            item.initial = std::get<const char*>(spec.initial);
            item.choices.assign(spec.choices.begin(), spec.choices.end());
        }
        item.keywords = spec.keywords;
        definitions.push_back(std::move(item));
    }
    return definitions;
}

const contract::FrameworkSetting* find_framework_setting(std::string_view id) {
    const auto& catalog = contract::framework_catalog;
    const auto found = std::find_if(catalog.begin(), catalog.end(), [id](const auto& spec) { return id == spec.id; });
    return found == catalog.end() ? nullptr : found;
}

bool matches_framework(const SettingDefinition& item) {
    // A host can select any supported representation, but cannot redefine an ID even in a partial catalog.
    const auto* known = find_framework_setting(item.id);
    if (!known) return true;
    const auto* text = std::get_if<std::string>(&item.initial);
    if (known->type != contract::SettingType::Ids && text && *text == known->initial &&
        std::equal(item.choices.begin(), item.choices.end(), known->choices.begin(), known->choices.end(),
            [](const auto& value, const auto& choice) { return value == choice.value; })) return true;
    for (const auto catalog : {contract::basic_appearance, contract::workbench_appearance}) {
        for (const auto& spec : catalog) {
            if (item.id != spec.id || item.title != spec.title || item.category != spec.category ||
                item.keywords != spec.keywords) continue;
            if (const auto* scale = std::get_if<contract::ScaleRange>(&spec.initial)) {
                const auto* value = std::get_if<double>(&item.initial);
                if (value && *value == scale->initial && item.range && item.range->minimum == scale->minimum &&
                    item.range->maximum == scale->maximum) return true;
            } else {
                const auto* value = std::get_if<std::string>(&item.initial);
                if (value && *value == std::get<const char*>(spec.initial) &&
                    std::equal(item.choices.begin(), item.choices.end(), spec.choices.begin(), spec.choices.end()))
                    return true;
            }
        }
    }
    return false;
}

bool valid_text(std::string_view text, std::size_t limit) {
    return text.size() <= limit && text.find('\0') == std::string_view::npos;
}

bool is_percentage(const SettingDefinition& item) {
    const auto* spec = find_framework_setting(item.id);
    return spec && spec->type == contract::SettingType::Percent && std::holds_alternative<std::string>(item.initial);
}

int percentage(const std::string& text) {
    int percent = 0;
    std::from_chars(text.data(), text.data() + text.size(), percent);
    return percent;
}

}

std::vector<SettingDefinition> appearance_settings() {
    return appearance_definitions(contract::basic_appearance);
}

std::vector<SettingDefinition> workbench_appearance_settings() {
    return appearance_definitions(contract::workbench_appearance);
}

std::vector<SettingDefinition> framework_settings(const std::vector<std::string>& optional) {
    for (const auto& id : optional) {
        const auto* spec = find_framework_setting(id);
        if (!spec || spec->core) throw std::invalid_argument("Unknown optional framework setting: " + id);
    }
    std::vector<SettingDefinition> definitions;
    for (const auto& spec : contract::framework_catalog) {
        if (spec.type == contract::SettingType::Ids ||
            (!spec.core && std::find(optional.begin(), optional.end(), spec.id) == optional.end())) continue;
        auto& item = definitions.emplace_back(SettingDefinition{spec.id, spec.title, spec.category, spec.initial});
        for (const auto& choice : spec.choices) {
            item.choices.emplace_back(choice.value);
            item.choice_labels.emplace_back(choice.label);
        }
        item.keywords = spec.keywords;
        item.description = spec.description;
        item.toggle = spec.type == contract::SettingType::Toggle;
        item.hidden = spec.hidden;
    }
    return definitions;
}

float ui_text_scale(const Settings& settings) {
    return percentage(std::get<std::string>(settings.value(text_size_setting))) / 100.f;
}

std::optional<bool> setting_bool(const SettingValue& value) {
    const auto* text = std::get_if<std::string>(&value);
    if (!text) return std::nullopt;
    if (*text == "on") return true;
    if (*text == "off") return false;
    return std::nullopt;
}

std::optional<double> setting_number(const SettingValue& value) {
    const auto* number = std::get_if<double>(&value);
    return number ? std::optional<double>(*number) : std::nullopt;
}

std::optional<std::string_view> setting_text(const SettingValue& value) {
    const auto* text = std::get_if<std::string>(&value);
    return text ? std::optional<std::string_view>(*text) : std::nullopt;
}

SettingValue make_bool_setting(bool enabled) {
    return std::string(enabled ? "on" : "off");
}

ContextValue shared_value(const SettingDefinition& item, const SettingValue& value) {
    if (const auto* number = std::get_if<double>(&value)) return *number;
    const auto& text = std::get<std::string>(value);
    if (item.toggle) return text == "on";
    if (is_percentage(item)) return percentage(text) / 100.;
    if (item.id == theme_setting)
        if (const auto theme = find_builtin_color_theme(text))
            return std::string(builtin_color_themes()[static_cast<std::size_t>(*theme)].id);
    return text;
}

std::optional<SettingValue> setting_value(const SettingDefinition& item, const ContextValue& value) {
    if (const auto* flag = std::get_if<bool>(&value)) {
        if (!item.toggle) return {};
        return std::string(*flag ? "on" : "off");
    }
    if (const auto* number = std::get_if<double>(&value)) {
        if (std::holds_alternative<double>(item.initial)) return *number;
        if (!is_percentage(item) || !(*number > 0 && *number <= 10)) return {};
        const auto percent = std::lround(*number * 100);
        if (static_cast<double>(percent) / 100. != *number) return {};
        return std::to_string(percent) + "%";
    }
    if (std::holds_alternative<double>(item.initial)) return {};
    const auto& text = std::get<std::string>(value);
    if (item.id == theme_setting) {
        if (const auto theme = find_builtin_color_theme(text)) {
            std::string known;
            switch (*theme) {
            case BuiltinTheme::Obsidian: known = "dark"; break;
            case BuiltinTheme::Paper: known = "light"; break;
            case BuiltinTheme::HighContrastDark: known = "hc-dark"; break;
            case BuiltinTheme::HighContrastLight: known = "hc-light"; break;
            default: known = builtin_color_themes()[static_cast<std::size_t>(*theme)].id; break;
            }
            if (std::find(item.choices.begin(), item.choices.end(), known) != item.choices.end()) return known;
        }
    }
    return text;
}

void publish_settings(ContextKeyService& keys, const Settings& settings) {
    std::string key(ctx_config_prefix);
    for (const auto& item : settings.definitions()) {
        key.replace(ctx_config_prefix.size(), std::string::npos, item.id);
        keys.set(key, shared_value(item, settings.value(item.id)));
    }
}

Settings::Settings(std::vector<SettingDefinition> definitions) : definitions_(std::move(definitions)) {
    for (std::size_t i = 0; i < definitions_.size(); ++i) {
        const auto& item = definitions_[i];
        if (item.id.empty() || item.id.size() > 256 || item.title.empty() ||
            !valid(item, item.initial) || std::any_of(item.choices.begin(), item.choices.end(), [](const auto& choice) {
                return !valid_text(choice, 1024);
            }) || (!item.choice_labels.empty() && item.choice_labels.size() != item.choices.size()) ||
            (item.toggle && item.choices != std::vector<std::string>{"off", "on"}) || !(item.step >= 0) ||
            !matches_framework(item) || !index_.emplace(item.id, i).second)
            throw std::invalid_argument("Invalid setting definition: " + item.id);
    }
}

bool Settings::valid(const SettingDefinition& item, const SettingValue& value) {
    if (value.index() != item.initial.index()) return false;
    if (const auto* text = std::get_if<std::string>(&value)) {
        return valid_text(*text, 1024) && !item.range &&
            (item.choices.empty() || std::find(item.choices.begin(), item.choices.end(), *text) != item.choices.end());
    }
    const auto number = std::get<double>(value);
    return std::isfinite(number) && item.choices.empty() &&
        (!item.range || (number >= item.range->minimum && number <= item.range->maximum));
}

const SettingDefinition* Settings::find(std::string_view id) const {
    const auto found = index_.find(id);
    return found == index_.end() ? nullptr : &definitions_[found->second];
}

const SettingValue* Settings::override_value(SettingScope scope, std::string_view id) const {
    const auto& layer = layers_[index(scope)];
    const auto found = layer.find(id);
    return found == layer.end() ? nullptr : &found->second;
}

const SettingValue& Settings::value(std::string_view id) const {
    if (const auto* current = override_value(SettingScope::Session, id)) return *current;
    return inherited(SettingScope::Session, id);
}

bool Settings::bool_value(std::string_view id) const {
    if (const auto flag = setting_bool(value(id))) return *flag;
    throw std::invalid_argument("Setting is not a boolean toggle: " + std::string(id));
}

double Settings::number_value(std::string_view id) const {
    if (const auto number = setting_number(value(id))) return *number;
    throw std::invalid_argument("Setting is not a number: " + std::string(id));
}

std::string_view Settings::text_value(std::string_view id) const {
    if (const auto text = setting_text(value(id))) return *text;
    throw std::invalid_argument("Setting is not text: " + std::string(id));
}

const SettingValue& Settings::inherited(SettingScope scope, std::string_view id) const {
    if (scope == SettingScope::Session)
        if (const auto* current = override_value(SettingScope::Workspace, id)) return *current;
    if (scope != SettingScope::User)
        if (const auto* current = override_value(SettingScope::User, id)) return *current;
    const auto* item = find(id);
    if (!item) throw std::out_of_range("Unknown setting ID");
    return item->initial;
}

bool Settings::modified(std::string_view id) const {
    const auto* item = find(id);
    return item && !item->hidden &&
        (override_value(SettingScope::User, id) || override_value(SettingScope::Workspace, id));
}

bool Settings::set(SettingScope scope, std::string_view id, SettingValue value) {
    const auto* item = find(id);
    if (!item || !valid(*item, value)) return false;
    layers_[index(scope)].insert_or_assign(item->id, std::move(value));
    return true;
}

bool Settings::reset(SettingScope scope, std::string_view id) {
    auto& layer = layers_[index(scope)];
    const auto found = layer.find(id);
    if (found == layer.end()) return false;
    layer.erase(found);
    return true;
}

std::vector<const SettingDefinition*> Settings::search(std::string_view query, std::string_view category,
        const Translate& translate) const {
    std::vector<const SettingDefinition*> result;
    const auto folded = fold_search_text(query);
    const auto words = search_words(folded);
    for (const auto& item : definitions_) {
        if (item.hidden || (!category.empty() && item.category != category)) continue;
        if (!words.empty()) {
            auto label = item.id;
            const auto add = [&](const std::string& text) {
                if (text.empty()) return;
                label.append(" ").append(text);
                if (translate) label.append(" ").append(translate(text));
                else if (const auto shown = localize(text); shown.data() != text.data()) label.append(" ").append(shown);
            };
            for (const auto* text : {&item.title, &item.category, &item.owner, &item.keywords, &item.description}) add(*text);
            for (const auto& text : item.choice_labels.empty() ? item.choices : item.choice_labels) add(text);
            if (folded.find('@') != std::string::npos) {
                label += " @id:" + item.id + " @category:" + item.category;
                if (modified(item.id)) label += " @modified";
                if (item.id.compare(0, 10, "extension.") == 0) label += " @extension";
            }
            if (const auto* current = std::get_if<std::string>(&value(item.id))) label += " " + *current;
            const auto searchable = fold_search_text(label);
            if (!std::all_of(words.begin(), words.end(), [&](const auto term) {
                return searchable.find(term) != std::string::npos;
            })) continue;
        }
        result.push_back(&item);
    }
    return result;
}

std::string Settings::serialize(SettingScope scope) const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "settings-v1" << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (const auto& [id, choice] : layers_[index(scope)]) {
        out << ' ' << encode(id) << ' ';
        if (const auto* text = std::get_if<std::string>(&choice)) out << 's' << encode(*text);
        else out << 'n' << std::get<double>(choice);
    }
    const auto result = out.str();
    if (result.size() > max_bytes) throw std::length_error("Settings exceed the size limit");
    return result;
}

// Without `rejected`, an invalid value rejects the payload.
bool Settings::read(std::string_view payload, Values& values, std::vector<std::string>* rejected) const {
    if (payload.size() > max_bytes) return false;
    std::istringstream in{std::string(payload)};
    std::string id, token;
    if (!(in >> token) || token != "settings-v1") return false;
    while (in >> id) {
        if (!(in >> token)) return false;
        const auto name = decode(id);
        if (!name || name->empty()) return false;
        SettingValue parsed;
        if (token.front() == 's') {
            auto text = decode(std::string_view(token).substr(1));
            if (!text) return false;
            parsed = std::move(*text);
        } else if (token.front() == 'n') {
            std::istringstream number(token.substr(1));
            number.imbue(std::locale::classic());
            double value;
            if (!(number >> value) || !number.eof() || !std::isfinite(value)) return false;
            parsed = value;
        } else return false;
        const auto* item = find(*name);
        const auto* text = std::get_if<std::string>(&parsed);
        if (item ? valid(*item, parsed) : valid_text(*name, 256) && (!text || valid_text(*text, 1024))) {
            if (!values.emplace(*name, std::move(parsed)).second) return false;
        } else if (rejected) {
            rejected->push_back(*name);
        } else {
            return false;
        }
    }
    return true;
}

bool Settings::restore(SettingScope scope, std::string_view payload) {
    Values proposed;
    if (!read(payload, proposed, nullptr)) return false;
    layers_[index(scope)] = std::move(proposed);
    return true;
}

std::optional<std::vector<std::string>> Settings::restore_valid(SettingScope scope, std::string_view payload) {
    Values proposed;
    std::vector<std::string> rejected;
    if (!read(payload, proposed, &rejected)) return {};
    layers_[index(scope)] = std::move(proposed);
    return rejected;
}

}
