#include <rmlui_visual/settings.hpp>

#include <rmlui_visual/search_text.hpp>
#include <algorithm>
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

}

std::vector<SettingDefinition> appearance_settings() {
    return {
        {theme_setting, "Color Theme", "Appearance", std::string("dark"),
            {"dark", "light", "system"}, {}, "color colour dark light system"},
        {scale_setting, "Interface Scale", "Appearance", 1.0, {}, SettingRange{0.5, 3.0}, "size zoom dpi"}
    };
}

Settings::Settings(std::vector<SettingDefinition> definitions) : definitions_(std::move(definitions)) {
    for (std::size_t i = 0; i < definitions_.size(); ++i) {
        const auto& item = definitions_[i];
        if (item.id.empty() || item.id.size() > 256 || item.title.empty() ||
            !valid(item, item.initial) || std::any_of(item.choices.begin(), item.choices.end(), [](const auto& choice) {
                return choice.size() > 1024 || choice.find('\0') != std::string::npos;
            }) || !index_.emplace(item.id, i).second)
            throw std::invalid_argument("Invalid setting definition: " + item.id);
    }
}

bool Settings::valid(const SettingDefinition& item, const SettingValue& value) {
    if (value.index() != item.initial.index()) return false;
    if (const auto* text = std::get_if<std::string>(&value)) {
        return text->size() <= 1024 && text->find('\0') == std::string::npos && !item.range &&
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
    if (const auto* current = override_value(SettingScope::Workspace, id)) return *current;
    return inherited(SettingScope::Workspace, id);
}

const SettingValue& Settings::inherited(SettingScope scope, std::string_view id) const {
    if (scope == SettingScope::Workspace)
        if (const auto* current = override_value(SettingScope::User, id)) return *current;
    const auto* item = find(id);
    if (!item) throw std::out_of_range("Unknown setting ID");
    return item->initial;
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
        if (!category.empty() && item.category != category) continue;
        if (!words.empty()) {
            auto label = item.id + " " + item.title + " " + item.category + " " + item.keywords;
            if (const auto* current = std::get_if<std::string>(&value(item.id))) label += " " + *current;
            if (translate) label += " " + translate(item.title) + " " + translate(item.category);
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

bool Settings::restore(SettingScope scope, std::string_view payload) {
    if (payload.size() > max_bytes) return false;
    std::istringstream in{std::string(payload)};
    std::string id, token;
    if (!(in >> token) || token != "settings-v1") return false;
    Values proposed;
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
        if (const auto* item = find(*name)) {
            if (!valid(*item, parsed) || !proposed.emplace(*name, std::move(parsed)).second) return false;
        } else if (name->compare(0, 10, "extension.") == 0) {
            const auto* choice = std::get_if<std::string>(&parsed);
            if (name->size() > 256 || !choice || choice->size() > 96 || name->find('\0') != std::string::npos ||
                choice->find('\0') != std::string::npos || !proposed.emplace(*name, std::move(parsed)).second) return false;
        }
    }
    layers_[index(scope)] = std::move(proposed);
    return true;
}

}
