#include <rmlui_visual/portable_preferences.hpp>
#include <rmlui_visual/search_text.hpp>

#include "extension_store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;
constexpr auto user_scope = SettingScope::User;
constexpr auto format = "rmlui_visual.user-data";

enum class Kind { Density, Zoom, TextSize, Switch, Position, Sizing, Ids };
struct Field { const char* id; const char* key; Kind kind; };
constexpr Field fields[] = {
    {density_setting, "density", Kind::Density}, {scale_setting, "zoom", Kind::Zoom},
    {text_size_setting, "textSize", Kind::TextSize}, {"editor.dimInactive", "dimInactive", Kind::Switch},
    {reduced_motion_setting, "reducedMotion", Kind::Switch}, {signals_setting, "signals", Kind::Switch},
    {quick_input_setting, "quickInputPosition", Kind::Position}, {preview_setting, "enablePreview", Kind::Switch},
    {pinned_sizing_setting, "pinnedSizing", Kind::Sizing}, {pinned_row_setting, "pinnedRow", Kind::Switch},
    {"workbench.compactRail", "compactRail", Kind::Switch}, {"workbench.centeredLayout", "centeredLayout", Kind::Switch},
    {"workbench.statusBarVisible", "statusBarVisible", Kind::Switch},
    {"notifications.doNotDisturb", "doNotDisturb", Kind::Switch},
    {nullptr, "hiddenTools", Kind::Ids}, {nullptr, "hiddenStatus", Kind::Ids}
};
struct Theme { const char* preset; const char* native; };
constexpr Theme themes[] = {{"dark-2026", contract::theme_dark}, {"light-2026", contract::theme_light},
    {"high-contrast-dark", contract::theme_hc_dark}, {"high-contrast-light", contract::theme_hc_light}};

bool one_of(std::string_view value, std::initializer_list<const char*> options) {
    return std::find(options.begin(), options.end(), value) != options.end();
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

bool valid_level(Kind kind, double value) {
    const auto choices = kind == Kind::Zoom ? contract::scale_choices : text_size_choices;
    return std::any_of(choices.begin(), choices.end(), [&](std::string_view choice) {
        int percent = 0;
        std::from_chars(choice.data(), choice.data() + choice.size(), percent);
        return value == percent / 100.;
    });
}

void validate(std::string_view key, const PortableValue& value) {
    for (const auto& field : fields) {
        if (key != field.key) continue;
        const auto* text = std::get_if<std::string>(&value);
        switch (field.kind) {
        case Kind::Density: if (text && one_of(*text, contract::density_choices)) return; break;
        case Kind::Position: if (text && one_of(*text, {"top", "center"})) return; break;
        case Kind::Sizing: if (text && one_of(*text, {"normal", "shrink", "compact"})) return; break;
        case Kind::Switch: if (std::holds_alternative<bool>(value)) return; break;
        case Kind::Zoom:
        case Kind::TextSize:
            if (const auto* number = std::get_if<double>(&value); number && valid_level(field.kind, *number)) return;
            break;
        case Kind::Ids:
            if (const auto* ids = std::get_if<PreferenceIds>(&value)) {
                std::set<std::string_view> seen;
                if (std::all_of(ids->begin(), ids->end(), [&](const auto& id) {
                    return valid_id(id) && seen.insert(id).second;
                })) return;
            }
            break;
        }
        throw std::invalid_argument("Invalid value for portable setting " + std::string(key));
    }
    throw std::invalid_argument("Unknown portable setting");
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
    if (!valid_id(name, 128)) throw std::invalid_argument("Invalid profile name");
    if (profile.theme && !one_of(*profile.theme, contract::theme_presets)) throw std::invalid_argument("Unknown theme preset");
    for (const auto& [key, value] : profile.user) validate(key, value);
    for (const auto& [id, chord] : profile.bindings)
        if (!valid_id(id) || (chord && !valid_chord(*chord))) throw std::invalid_argument("Invalid portable shortcut");
}

void check_active(const PortablePreferences& preferences) {
    if (!preferences.profiles.count("Default") || !preferences.profiles.count(preferences.active))
        throw std::invalid_argument("Missing default or active profile");
}

Json parse_json(std::string_view bytes) {
    std::vector<std::set<std::string>> keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 6) throw std::invalid_argument("Preferences are nested too deeply");
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::object_end) keys.pop_back();
        if (event == Json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::invalid_argument("Duplicate preferences field");
        return true;
    });
}

} // namespace

std::vector<SettingDefinition> editor_settings() {
    return {
        {preview_setting, "Enable Preview Tabs", "Editors", "on", {"off", "on"}, {},
            "reuse single click preview @id:workbench.editor.enablePreview"},
        {pinned_sizing_setting, "Pinned Tab Sizing", "Editors", "normal", {"normal", "shrink", "compact"}, {},
            "size width @id:workbench.editor.pinnedTabSizing"},
        {pinned_row_setting, "Separate Pinned Tab Row", "Editors", "off", {"off", "on"}, {},
            "@id:workbench.editor.pinnedTabsOnSeparateRow"},
        {quick_input_setting, "Quick Input Position", "Workbench", "top", {"top", "center"}, {},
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
        if (current) for (const auto& item : themes)
            if (std::get<std::string>(*current) == item.native) theme = item.preset;
        return;
    }
    for (const auto& field : fields) {
        if (!field.id || id != field.id) continue;
        if (!current) { user.erase(field.key); return; }
        const auto* text = std::get_if<std::string>(current);
        if (field.kind == Kind::Zoom || field.kind == Kind::TextSize) {
            int percent = 0;
            if (text) std::from_chars(text->data(), text->data() + text->size(), percent);
            const auto level = text ? percent / 100. : std::get<double>(*current);
            if (valid_level(field.kind, level)) user.insert_or_assign(field.key, level);
            else user.erase(field.key);
        } else if (!text || (field.kind == Kind::Switch && !one_of(*text, {"on", "off"}))) {
            throw std::invalid_argument("Unsupported setting representation for " + std::string(id));
        } else if (field.kind == Kind::Switch) user.insert_or_assign(field.key, *text == "on");
        else user.insert_or_assign(field.key, *text);
        return;
    }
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
        if (!settings.set(user_scope, id, std::move(value))) throw std::invalid_argument("Invalid profile setting");
    };
    const auto* existing = settings.override_value(user_scope, theme_setting);
    const bool follows_system = existing && std::get<std::string>(*existing) == contract::theme_system;
    if (!follows_system) settings.reset(user_scope, theme_setting);
    if (theme && follows_system) ++inactive;
    else if (theme) {
        const auto found = std::find_if(std::begin(themes), std::end(themes), [&](const auto& item) { return *theme == item.preset; });
        if (found == std::end(themes) || !settings.set(user_scope, theme_setting, found->native)) ++inactive;
    }
    for (const auto& field : fields) {
        if (!field.id) continue;
        const auto at = user.find(field.key);
        const auto* definition = settings.find(field.id);
        if (!definition) { inactive += at != user.end(); continue; }
        const auto* old = settings.override_value(user_scope, field.id);
        if (field.kind == Kind::Zoom && old && std::holds_alternative<double>(*old) &&
                !valid_level(field.kind, std::get<double>(*old))) {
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
    for (const auto& item : shortcuts.definitions()) {
        const auto* old = shortcuts.override_value(user_scope, item.id);
        if (!old) continue;
        const auto& chord = std::get<std::string>(*old);
        if (!chord.empty() && !valid_chord(convert_chord(chord, true))) {
            if (bindings.count(item.id)) throw std::invalid_argument("Reset the local-only shortcut for " + item.title + " first");
            continue;
        }
        shortcuts.reset(user_scope, item.id);
    }
    for (const auto& [id, chord] : bindings) {
        if (!shortcuts.find(id)) { ++inactive; continue; }
        if (!shortcuts.set(user_scope, id, chord ? convert_chord(*chord, false) : std::string{}))
            throw std::invalid_argument("Invalid shortcut for " + id);
    }
    return inactive;
}

std::string PortablePreferences::validate_name(std::string_view name) const {
    if (!valid_id(name, 128)) return "Enter a name up to 128 bytes without leading or trailing spaces.";
    if (profiles.count(name)) return "That profile already exists.";
    return {};
}

PortablePreferences parse_portable_preferences(std::string_view bytes) {
    if (bytes.size() > PortablePreferences::max_bytes) throw std::length_error("Preferences exceed 1 MiB");
    try {
        const auto root = parse_json(bytes);
        if (root.size() != 4 || root.at("format") != format || !root.at("version").is_number_integer() ||
            root.at("version") != 1 || !root.at("profiles").is_array())
            throw std::invalid_argument("Unsupported preferences file");
        PortablePreferences result;
        result.active = root.at("active").get<std::string>();
        result.profiles.clear();
        for (const auto& object : root.at("profiles")) {
            const auto name = object.at("name").get<std::string>();
            const auto& user = object.at("user");
            const auto& bindings = object.at("bindings");
            if (object.size() != (object.contains("theme") ? 4 : 3) || !user.is_object() || !bindings.is_object())
                throw std::invalid_argument("Invalid preferences profile");
            const auto [at, inserted] = result.profiles.try_emplace(name);
            if (!inserted) throw std::invalid_argument("Duplicate profile name");
            auto& profile = at->second;
            if (object.contains("theme")) profile.theme = object.at("theme").get<std::string>();
            for (const auto& [key, value] : user.items()) {
                if (value.is_string()) profile.user.emplace(key, value.get<std::string>());
                else if (value.is_boolean()) profile.user.emplace(key, value.get<bool>());
                else if (value.is_number()) profile.user.emplace(key, value.get<double>());
                else if (value.is_array()) profile.user.emplace(key, value.get<PreferenceIds>());
                else throw std::invalid_argument("Invalid portable setting type");
            }
            for (const auto& [id, chord] : bindings.items()) {
                if (chord.is_null()) profile.bindings.emplace(id, std::nullopt);
                else profile.bindings.emplace(id, chord.get<std::string>());
            }
            validate_profile(name, profile);
        }
        check_active(result);
        return result;
    } catch (const Json::exception&) {
        throw std::invalid_argument("Invalid preferences JSON");
    }
}

std::string write_portable_preferences(const PortablePreferences& preferences) {
    check_active(preferences);
    Json profiles = Json::array();
    for (const auto& [name, profile] : preferences.profiles) {
        validate_profile(name, profile);
        Json object{{"name", name}, {"user", Json::object()}, {"bindings", Json::object()}};
        if (profile.theme) object["theme"] = *profile.theme;
        for (const auto& [id, chord] : profile.bindings) object["bindings"][id] = chord ? Json(*chord) : Json(nullptr);
        for (const auto& [key, value] : profile.user)
            std::visit([&](const auto& item) { object["user"][key] = item; }, value);
        profiles.push_back(std::move(object));
    }
    auto bytes = Json{{"format", format}, {"version", 1}, {"active", preferences.active}, {"profiles", std::move(profiles)}}.dump();
    if (bytes.size() > PortablePreferences::max_bytes) throw std::length_error("Preferences exceed 1 MiB");
    return bytes;
}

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
        } else if (!local.profiles.count(input)) throw std::invalid_argument("Profile not found");
        if (input == local.active) return;
        auto next = local;
        next.active = std::string(input);
        if (command == Action::Create) next.profiles.try_emplace(next.active);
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
        if (!previous_) throw std::invalid_argument("No previous preferences to restore");
        auto before = local;
        replace(*previous_);
        previous_ = std::move(before);
        disconnect();
        return;
    }
    fs::path file;
    if (command == Action::Sync) {
        if (!connected()) throw std::invalid_argument("Choose a sync file first");
        file = path_;
    } else {
        if (input.empty() || input.find_first_of("\r\n\0", 0, 3) != std::string_view::npos)
            throw std::invalid_argument("Enter a preferences file path");
        if (input.size() >= 2 && input.front() == '"' && input.back() == '"') {
            input.remove_prefix(1);
            input.remove_suffix(1);
        }
        file = fs::u8path(input.begin(), input.end());
        if (!file.is_absolute() || fold_search_text(file.extension().u8string()) != ".json")
            throw std::invalid_argument("Enter a full path to a .json file");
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
            problem_ = "Both copies changed. Export your local copy to a new file before importing the other version.";
            throw std::runtime_error(problem_);
        }
        observed_ = std::move(source);
        push(current);
        return;
    }
    if (current != canonical) {
        auto before = local;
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
