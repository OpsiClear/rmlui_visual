#include <rmlui_visual/portable_preferences.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/search_text.hpp>

#include "extension_store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Type = contract::SettingType;
using Field = contract::FrameworkSetting;
namespace fs = std::filesystem;
constexpr auto user_scope = SettingScope::User;
constexpr auto format = "rmlui_visual.user-data";

// The theme travels beside the user's fields, because each host names its own choices.
template <class Match>
const Field* find_field(Match match) {
    const auto& catalog = contract::framework_catalog;
    const auto found = std::find_if(catalog.begin(), catalog.end(),
        [&](const auto& field) { return std::string_view(field.id) != theme_setting && match(field); });
    return found == catalog.end() ? nullptr : found;
}

bool one_of(std::string_view value, std::initializer_list<const char*> options) {
    return std::find(options.begin(), options.end(), value) != options.end();
}

bool offers(const Field& field, std::string_view value) {
    return std::any_of(field.choices.begin(), field.choices.end(),
        [value](const auto& choice) { return value == choice.value; });
}

bool valid_id(std::string_view id, std::size_t limit = 512) {
    if (id.empty() || id.size() > limit || std::any_of(id.begin(), id.end(), [](unsigned char c) {
        return c < 32 || c == 127;
    })) return false;
    if (static_cast<unsigned char>(id.front()) < 128 && static_cast<unsigned char>(id.back()) < 128)
        return id.front() != ' ' && id.back() != ' ';
    constexpr std::string_view bom = "\xef\xbb\xbf";
    if (id.substr(0, bom.size()) == bom || (id.size() >= bom.size() && id.substr(id.size() - bom.size()) == bom)) return false;
    const auto folded = fold_search_text(id);
    return !folded.empty() && folded.front() != ' ' && folded.back() != ' ';
}

bool valid_level(const Field& field, double value) {
    return std::any_of(field.choices.begin(), field.choices.end(), [&](const auto& choice) {
        const std::string_view text = choice.value;
        int percent = 0;
        std::from_chars(text.data(), text.data() + text.size(), percent);
        return value == percent / 100.;
    });
}

void validate(std::string_view key, const PortableValue& value) {
    const auto* field = find_field([key](const auto& item) { return key == item.portable; });
    if (!field) throw std::invalid_argument(message("Unknown portable setting"));
    switch (field->type) {
    case Type::Choice:
        if (const auto* text = std::get_if<std::string>(&value); text && offers(*field, *text)) return;
        break;
    case Type::Toggle: if (std::holds_alternative<bool>(value)) return; break;
    case Type::Percent:
        if (const auto* number = std::get_if<double>(&value); number && valid_level(*field, *number)) return;
        break;
    case Type::Text:
        if (const auto* text = std::get_if<std::string>(&value);
            text && text->size() <= 1024 && text->find('\0') == std::string::npos) return;
        break;
    case Type::Ids:
        if (const auto* ids = std::get_if<PreferenceIds>(&value)) {
            std::set<std::string_view> seen;
            if (std::all_of(ids->begin(), ids->end(), [&](const auto& id) {
                return valid_id(id) && seen.insert(id).second;
            })) return;
        }
        break;
    }
    throw std::invalid_argument(localize("Invalid value for portable setting {setting}", {{"setting", key}}));
}

bool take(std::string_view& text, std::string_view prefix) {
    if (text.substr(0, prefix.size()) != prefix) return false;
    text.remove_prefix(prefix.size());
    return true;
}

bool valid_chord(std::string_view chord) {
    const bool ctrl = take(chord, "Ctrl+"), meta = take(chord, "Meta+"), alt = take(chord, "Alt+");
    take(chord, "Shift+");
    if (!ctrl && !meta && !alt && one_of(chord, {"Tab", "Escape", "Enter", "F6"})) return false;
    if (chord.size() == 1) return chord.front() > ' ' && chord.front() < 127 && chord.front() != '+';
    if (one_of(chord, {"Space", "PageUp", "PageDown", "Home", "End", "Delete", "Backspace", "Insert", "Enter",
        "Tab", "Escape", "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown"})) return true;
    if (chord.size() < 2 || chord.size() > 3 || chord.front() != 'F' || chord[1] == '0') return false;
    int key = 0;
    const auto end = chord.data() + chord.size();
    const auto parsed = std::from_chars(chord.data() + 1, end, key);
    return parsed.ec == std::errc{} && parsed.ptr == end && key > 0 && key <= 24;
}

std::string convert_chord(std::string_view text, bool portable) {
    const bool ctrl = take(text, "Ctrl+");
    bool meta = !portable && take(text, "Meta+");
    const bool alt = take(text, "Alt+"), shift = take(text, "Shift+");
    if (portable) meta = take(text, "Super+");
    std::string result;
    if (ctrl) result += "Ctrl+";
    if (portable && meta) result += "Meta+";
    if (alt) result += "Alt+";
    if (shift) result += "Shift+";
    if (!portable && meta) result += "Super+";
    if (portable) {
        if (text.size() > 5 && text.substr(text.size() - 5) == "Arrow") text.remove_suffix(5);
        if (one_of(text, {"Left", "Right", "Up", "Down"})) result += "Arrow";
        constexpr std::pair<std::string_view, char> punctuation[] = {
            {"Apostrophe", '\''}, {"Comma", ','}, {"Minus", '-'}, {"Period", '.'}, {"Slash", '/'},
            {"Semicolon", ';'}, {"Equal", '='}, {"LeftBracket", '['}, {"Backslash", '\\'},
            {"RightBracket", ']'}, {"GraveAccent", '`'}
        };
        for (const auto& [name, key] : punctuation) if (text == name) return result + key;
    } else take(text, "Arrow");
    result += text;
    return result;
}

void validate_profile(std::string_view name, const PortableProfile& profile) {
    if (!valid_id(name, 128)) throw std::invalid_argument(message("Invalid profile name"));
    if (profile.theme && !one_of(*profile.theme, contract::theme_presets))
        throw std::invalid_argument(message("Unknown theme preset"));
    for (const auto& [key, value] : profile.user) validate(key, value);
    for (const auto& [id, chord] : profile.bindings)
        if (!valid_id(id) || (chord && !valid_chord(*chord)))
            throw std::invalid_argument(message("Invalid portable shortcut"));
}

void check_active(const PortablePreferences& preferences) {
    if (!preferences.profiles.count("Default") || !preferences.profiles.count(preferences.active))
        throw std::invalid_argument(message("Missing default or active profile"));
}

Json parse_json(std::string_view bytes) {
    std::vector<std::set<std::string>> keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 6) throw std::invalid_argument(message("Preferences are nested too deeply"));
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::object_end) keys.pop_back();
        if (event == Json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::invalid_argument(message("Duplicate preferences field"));
        return true;
    });
}

PortablePreferences parse_preferences(std::string_view bytes, bool local) {
    if (bytes.size() > PortablePreferences::max_bytes) throw std::length_error(message("Preferences exceed 1 MiB"));
    try {
        const auto root = parse_json(bytes);
        if (root.size() != 4 || root.at("format") != format || !root.at("version").is_number_integer() ||
            root.at("version") != 1 || !root.at("profiles").is_array())
            throw std::invalid_argument(message("Unsupported preferences file"));
        PortablePreferences result;
        result.active = root.at("active").get<std::string>();
        result.profiles.clear();
        for (const auto& object : root.at("profiles")) {
            const auto name = object.at("name").get<std::string>();
            const auto& user = object.at("user");
            const auto& bindings = object.at("bindings");
            const auto own = local ? object.find("localUser") : object.end();
            if (object.size() != 3u + object.contains("theme") + (own != object.end()) || !user.is_object() ||
                !bindings.is_object() || (own != object.end() && !own->is_object()))
                throw std::invalid_argument(message("Invalid preferences profile"));
            const auto [at, inserted] = result.profiles.try_emplace(name);
            if (!inserted) throw std::invalid_argument(message("Duplicate profile name"));
            auto& profile = at->second;
            if (object.contains("theme")) profile.theme = object.at("theme").get<std::string>();
            for (const auto& [key, value] : user.items()) {
                if (value.is_string()) profile.user.emplace(key, value.get<std::string>());
                else if (value.is_boolean()) profile.user.emplace(key, value.get<bool>());
                else if (value.is_number()) profile.user.emplace(key, value.get<double>());
                else if (value.is_array()) profile.user.emplace(key, value.get<PreferenceIds>());
                else throw std::invalid_argument(message("Invalid portable setting type"));
            }
            for (const auto& [id, chord] : bindings.items()) {
                if (chord.is_null()) profile.bindings.emplace(id, std::nullopt);
                else profile.bindings.emplace(id, chord.get<std::string>());
            }
            if (local) profile.local_user.emplace();
            if (own != object.end()) {
                for (const auto& [id, value] : own->items()) {
                    if (value.is_number()) profile.local_user->emplace(id, value.get<double>());
                    else profile.local_user->emplace(id, value.get<std::string>());
                }
            }
            validate_profile(name, profile);
        }
        check_active(result);
        return result;
    } catch (const Json::exception&) {
        throw std::invalid_argument(message("Invalid preferences JSON"));
    }
}

std::string write_preferences(const PortablePreferences& preferences, bool local) {
    check_active(preferences);
    Json profiles = Json::array();
    for (const auto& [name, profile] : preferences.profiles) {
        validate_profile(name, profile);
        Json object{{"name", name}, {"user", Json::object()}, {"bindings", Json::object()}};
        if (profile.theme) object["theme"] = *profile.theme;
        for (const auto& [id, chord] : profile.bindings) object["bindings"][id] = chord ? Json(*chord) : Json(nullptr);
        for (const auto& [key, value] : profile.user)
            std::visit([&, &key = key](const auto& item) { object["user"][key] = item; }, value);
        if (local && profile.local_user)
            for (const auto& [id, value] : *profile.local_user)
                std::visit([&, &id = id](const auto& item) { object["localUser"][id] = item; }, value);
        profiles.push_back(std::move(object));
    }
    auto bytes = Json{{"format", format}, {"version", 1}, {"active", preferences.active}, {"profiles", std::move(profiles)}}.dump();
    if (bytes.size() > PortablePreferences::max_bytes) throw std::length_error(message("Preferences exceed 1 MiB"));
    return bytes;
}

} // namespace

std::vector<SettingDefinition> editor_settings() {
    return {
        {preview_setting, message("Enable Preview Tabs"), message("Editors"), "on", {"off", "on"}, {},
            "reuse single click preview @id:workbench.editor.enablePreview"},
        {pinned_sizing_setting, message("Pinned Tab Sizing"), message("Editors"), "normal", {"normal", "shrink", "compact"}, {},
            "size width @id:workbench.editor.pinnedTabSizing"},
        {pinned_row_setting, message("Separate Pinned Tab Row"), message("Editors"), "off", {"off", "on"}, {},
            "@id:workbench.editor.pinnedTabsOnSeparateRow"},
        {quick_input_setting, message("Quick Input Position"), message("Workbench"), "top", {"top", "center"}, {},
            "palette quick open picker layout @id:workbench.quickInputPosition"}
    };
}

const PreferenceIds& PortableProfile::hidden(bool status) const {
    static const PreferenceIds empty;
    const auto at = user.find(status ? "hiddenStatus" : "hiddenTools");
    return at == user.end() ? empty : std::get<PreferenceIds>(at->second);
}

void PortableProfile::set_hidden(bool status, PreferenceIds ids) {
    const auto key = status ? "hiddenStatus" : "hiddenTools";
    if (ids.empty()) user.erase(key);
    else {
        PortableValue value(std::move(ids));
        validate(key, value);
        user.insert_or_assign(key, std::move(value));
    }
}

void PortableProfile::capture_setting(const Settings& settings, std::string_view id) {
    const auto* current = settings.override_value(user_scope, id);
    if (id == theme_setting) {
        theme.reset();
        if (current) {
            const auto builtin = find_builtin_color_theme(std::get<std::string>(*current));
            if (builtin) theme = builtin_color_themes()[static_cast<std::size_t>(*builtin)].id;
        }
        return;
    }
    const auto* field = find_field([id](const auto& item) { return id == item.id; });
    if (!field || field->type == Type::Ids) {
        if (!local_user) return;
        if (current) local_user->insert_or_assign(std::string(id), *current);
        else local_user->erase(std::string(id));
        return;
    }
    if (!current) { user.erase(field->portable); return; }
    const auto* text = std::get_if<std::string>(current);
    if (field->type == Type::Percent) {
        int percent = 0;
        if (text) std::from_chars(text->data(), text->data() + text->size(), percent);
        const auto level = text ? percent / 100. : std::get<double>(*current);
        if (valid_level(*field, level)) user.insert_or_assign(field->portable, level);
        else user.erase(field->portable);
    } else if (!text || (field->type != Type::Text && !offers(*field, *text))) {
        throw std::invalid_argument("Unsupported setting representation for " + std::string(id));
    } else if (field->type == Type::Toggle) user.insert_or_assign(field->portable, *text == "on");
    else user.insert_or_assign(field->portable, *text);
}

bool PortableProfile::capture_binding(const Settings& shortcuts, std::string_view id) {
    const auto* current = shortcuts.override_value(user_scope, id);
    if (!current) { bindings.erase(std::string(id)); return true; }
    auto chord = convert_chord(std::get<std::string>(*current), true);
    if (!chord.empty() && !valid_chord(chord)) {
        bindings.erase(std::string(id));
        return false;
    }
    if (chord.empty()) bindings.insert_or_assign(std::string(id), std::nullopt);
    else bindings.insert_or_assign(std::string(id), std::move(chord));
    return true;
}

void PortableProfile::capture(const Settings& settings, const Settings& shortcuts) {
    for (const auto& item : settings.definitions()) if (settings.override_value(user_scope, item.id))
        capture_setting(settings, item.id);
    for (const auto& item : shortcuts.definitions()) if (shortcuts.override_value(user_scope, item.id))
        capture_binding(shortcuts, item.id);
}

std::size_t PortableProfile::apply(Settings& settings, Settings& shortcuts) const {
    std::size_t inactive = 0;
    const auto set = [&](const char* id, SettingValue value) {
        if (!settings.set(user_scope, id, std::move(value)))
            throw std::invalid_argument(message("Invalid profile setting"));
    };
    const auto* existing = settings.override_value(user_scope, theme_setting);
    const bool follows_system = existing && std::get<std::string>(*existing) == contract::theme_system;
    if (!follows_system) settings.reset(user_scope, theme_setting);
    if (theme && follows_system) ++inactive;
    else if (theme) {
        const auto builtin = find_builtin_color_theme(*theme);
        const auto native_choice = [](BuiltinTheme t) -> std::string {
            switch (t) {
            case BuiltinTheme::Obsidian: return "dark";
            case BuiltinTheme::Paper: return "light";
            case BuiltinTheme::HighContrastDark: return "hc-dark";
            case BuiltinTheme::HighContrastLight: return "hc-light";
            default: return std::string(builtin_color_themes()[static_cast<std::size_t>(t)].id);
            }
        };
        if (!builtin || !settings.set(user_scope, theme_setting, native_choice(*builtin))) ++inactive;
    }
    for (const auto& field : contract::framework_catalog) {
        if (field.type == Type::Ids || std::string_view(field.id) == theme_setting) continue;
        const auto at = user.find(field.portable);
        const auto* definition = settings.find(field.id);
        if (!definition) { inactive += at != user.end(); continue; }
        const auto* old = settings.override_value(user_scope, field.id);
        if (old && std::holds_alternative<double>(*old) && !valid_level(field, std::get<double>(*old))) {
            inactive += at != user.end();
            continue;
        }
        if (at == user.end()) {
            settings.reset(user_scope, field.id);
        } else if (auto number = std::get_if<double>(&at->second)) {
            if (std::holds_alternative<double>(definition->initial)) set(field.id, *number);
            else set(field.id, std::to_string(std::lround(*number * 100)) + "%");
        } else if (auto flag = std::get_if<bool>(&at->second)) set(field.id, *flag ? "on" : "off");
        else set(field.id, std::get<std::string>(at->second));
    }
    if (local_user) {
        for (const auto& item : settings.definitions()) {
            if (item.id == theme_setting || find_field([&](const auto& field) { return item.id == field.id; })) continue;
            const auto at = local_user->find(item.id);
            // A value that a newer or older version of the application saved stays in the profile, but does not apply.
            if (at == local_user->end() || !settings.set(user_scope, item.id, at->second)) settings.reset(user_scope, item.id);
        }
    }
    for (const auto& item : shortcuts.definitions()) {
        const auto* old = shortcuts.override_value(user_scope, item.id);
        if (!old) continue;
        const auto& chord = std::get<std::string>(*old);
        if (!chord.empty() && !valid_chord(convert_chord(chord, true))) {
            if (bindings.count(item.id))
                throw std::invalid_argument(localize("Reset the local-only shortcut for {command} first",
                    {{"command", localize(item.title)}}));
            continue;
        }
        shortcuts.reset(user_scope, item.id);
    }
    for (const auto& [id, chord] : bindings) {
        if (!shortcuts.find(id)) { ++inactive; continue; }
        if (!shortcuts.set(user_scope, id, chord ? convert_chord(*chord, false) : std::string{}))
            throw std::invalid_argument(localize("Invalid shortcut for {command}", {{"command", id}}));
    }
    return inactive;
}

std::string PortablePreferences::validate_name(std::string_view name) const {
    if (!valid_id(name, 128)) return message("Enter a name up to 128 bytes without leading or trailing spaces.");
    if (profiles.count(name)) return message("That profile already exists.");
    return {};
}

PortablePreferences parse_portable_preferences(std::string_view bytes) { return parse_preferences(bytes, false); }
std::string write_portable_preferences(const PortablePreferences& preferences) { return write_preferences(preferences, false); }
PortablePreferences parse_local_preferences(std::string_view bytes) { return parse_preferences(bytes, true); }
std::string write_local_preferences(const PortablePreferences& preferences) { return write_preferences(preferences, true); }

void PreferenceFiles::push(const std::string& serialized) {
    if (!connected() || serialized == baseline_) return;
    try {
        detail::replace_preferences(path_, observed_, serialized, PortablePreferences::max_bytes);
        observed_ = baseline_ = serialized;
        problem_.clear();
    } catch (const std::exception& error) {
        problem_ = error.what();
        throw;
    }
}

void PreferenceFiles::perform(PreferenceCommand command, std::string_view input, const PortablePreferences& local,
        const Replace& replace) {
    using Action = PreferenceCommand;
    const auto disconnect = [&] {
        path_.clear(); observed_.clear(); baseline_.clear(); problem_.clear();
    };
    if (command == Action::Disconnect) { disconnect(); return; }
    if (command == Action::Create || command == Action::Switch) {
        if (command == Action::Create) {
            const auto error = local.validate_name(input);
            if (!error.empty()) throw std::invalid_argument(error);
        } else if (!local.profiles.count(input)) throw std::invalid_argument(message("Profile not found"));
        if (input == local.active) return;
        auto next = local;
        next.active = std::string(input);
        if (command == Action::Create) {
            auto& created = next.profiles.try_emplace(next.active).first->second;
            if (local.current().local_user) created.local_user.emplace();
        }
        const auto serialized = connected() ? write_portable_preferences(next) : std::string{};
        replace(std::move(next));
        // The host has already committed the new active profile. A failed
        // push must not prevent its local UI from updating.
        if (connected()) {
            try { push(serialized); }
            catch (const std::exception& error) { problem_ = error.what(); }
        }
        return;
    }
    if (command == Action::Restore) {
        if (!previous_) throw std::invalid_argument(message("No previous preferences to restore"));
        auto before = local;
        replace(*previous_);
        previous_ = std::move(before);
        disconnect();
        return;
    }
    fs::path file;
    if (command == Action::Sync) {
        if (!connected()) throw std::invalid_argument(message("Choose a sync file first"));
        file = path_;
    } else {
        if (input.empty() || input.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
            throw std::invalid_argument(message("Enter a preferences file path"));
        if (input.size() >= 2 && input.front() == '"' && input.back() == '"') {
            input.remove_prefix(1);
            input.remove_suffix(1);
        }
        file = fs::u8path(input.begin(), input.end());
        if (!file.is_absolute() || fold_search_text(file.extension().u8string()) != ".json")
            throw std::invalid_argument(message("Enter a full path to a .json file"));
    }
    const auto current = write_portable_preferences(local);
    if (command == Action::Export || (command == Action::Connect && !fs::exists(fs::symlink_status(file)))) {
        detail::replace_preferences(file, {}, current, PortablePreferences::max_bytes);
        if (command == Action::Export) return;
        path_ = std::move(file);
        observed_ = baseline_ = current;
        problem_.clear();
        return;
    }
    auto source = detail::read_preferences(file, PortablePreferences::max_bytes);
    auto incoming = parse_portable_preferences(source);
    auto canonical = write_portable_preferences(incoming);
    if (command == Action::Sync && current != baseline_ && canonical != current) {
        if (canonical != baseline_) {
            problem_ = message("Both copies changed. Export your local copy to a new file before importing the other version.");
            throw std::runtime_error(problem_);
        }
        observed_ = std::move(source);
        push(current);
        return;
    }
    if (current != canonical) {
        auto before = local;
        if (local.current().local_user) {
            for (auto& [name, profile] : incoming.profiles) {
                const auto kept = local.profiles.find(name);
                if (kept != local.profiles.end()) profile.local_user = kept->second.local_user;
                else profile.local_user.emplace();
            }
        }
        replace(std::move(incoming));
        previous_ = std::move(before);
    }
    if (command == Action::Import) disconnect();
    else {
        path_ = std::move(file);
        observed_ = std::move(source);
        baseline_ = std::move(canonical);
        problem_.clear();
    }
}

} // namespace rmlui_visual
