#include "studio_preferences.hpp"

#include <rmlui_visual/project.hpp>
#include <rmlui_visual/shortcuts.hpp>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Values = StudioPreferenceValues;
using Scope = SettingScope;
constexpr auto user = Scope::User, workspace = Scope::Workspace;
constexpr std::size_t file_limit = 1024 * 1024;

struct Preference {
    StudioPreferences::Field field;
    const char* id;
    const char* title = nullptr;
    const char* category = nullptr;
    std::initializer_list<const char*> choices;
};

const Preference preferences[] = {
    {&Values::theme, theme_setting},
    {&Values::density, density_setting},
    {&Values::zoom, scale_setting},
    {&Values::text_size, text_size_setting},
    {&Values::reduced_motion, reduced_motion_setting},
    {&Values::signals, signals_setting},
    {&Values::dim_inactive, "editor.dimInactive", "Dim Inactive Groups", "Editors", {}},
    {&Values::pinned_sizing, pinned_sizing_setting},
    {&Values::pinned_row, pinned_row_setting},
    {&Values::enable_preview, preview_setting},
    {&Values::quick_input, quick_input_setting},
    {&Values::centered_layout, "workbench.centeredLayout", "Centered Layout", "Workbench", {}},
    {&Values::status_bar_visible, "workbench.statusBarVisible", "Show Status Bar", "Workbench", {}},
    {&Values::compact_rail, "workbench.compactRail", "Compact Activity Bar", "Workbench", {}},
    {&Values::do_not_disturb, "notifications.doNotDisturb", "Do Not Disturb", "Notifications", {}}
};

std::vector<SettingDefinition> definitions() {
    const Values defaults;
    auto result = workbench_appearance_settings();
    result.reserve(std::size(preferences));
    for (auto& item : editor_settings()) result.push_back(std::move(item));
    for (const auto& item : preferences) {
        if (!item.title) continue;
        SettingDefinition definition{item.id, item.title, item.category};
        if (const auto* field = std::get_if<bool Values::*>(&item.field)) {
            definition.initial = defaults.*(*field) ? "on" : "off";
            definition.choices = {"off", "on"};
        } else {
            definition.initial = defaults.*std::get<std::string Values::*>(item.field);
            definition.choices.assign(item.choices.begin(), item.choices.end());
        }
        result.push_back(std::move(definition));
    }
    return result;
}

std::vector<SettingDefinition> shortcut_definitions(const ActionRegistry& actions) {
    std::vector<SettingDefinition> result;
    for (auto& entry : actions.all_actions()) {
        auto& action = entry.definition;
        const bool command = std::any_of(action.placements.begin(), action.placements.end(), [](const auto& at) {
            return at.surface == "palette" || at.surface.compare(0, 8, "menubar.") == 0;
        });
        if (command) result.push_back({std::move(action.id), std::move(action.title), std::move(action.category),
            std::move(action.shortcut), {}, {}, std::move(action.keywords)});
    }
    return result;
}

bool assignable(std::string_view chord) {
    if (chord == "F6" || chord == "Shift+F6") return false;
    if (chord.empty() || valid_contributed_shortcut(chord) || chord == "Ctrl+=" || chord == "Ctrl+-" ||
        chord == "Ctrl+," || chord == "Ctrl+Tab" || chord == "Ctrl+Shift+Tab") return true;
    if (chord.back() == '/') {
        // Plain / and ? belong to text input. Accept only the recorder's canonical modifier order.
        bool modified = false;
        for (const std::string_view prefix : {"Ctrl+", "Alt+", "Shift+", "Super+"}) {
            if (chord.substr(0, prefix.size()) != prefix) continue;
            chord.remove_prefix(prefix.size());
            modified |= prefix != "Shift+";
        }
        return modified && chord == "/";
    }
    const auto split = chord.rfind('+');
    if (split == std::string_view::npos) return false;
    const auto direction = chord.substr(split + 1), modifiers = chord.substr(0, split);
    return (direction == "Left" || direction == "Right" || direction == "Up" || direction == "Down") &&
        (modifiers == "Alt" || modifiers == "Ctrl+Alt" || modifiers == "Alt+Shift");
}

std::optional<std::string> read_local(const std::filesystem::path& file) {
    if (!std::filesystem::exists(file)) return {};
    const auto size = std::filesystem::file_size(file);
    if (size > file_limit) throw std::length_error("Studio preferences exceed 1 MiB");
    std::ifstream stream(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(size)) || stream.peek() != std::char_traits<char>::eof() ||
        stream.bad()) throw std::runtime_error("Cannot read Studio preferences");
    return bytes;
}

void validate_shortcuts(const Settings& keys) {
    std::map<std::string_view, const SettingDefinition*> owners;
    for (const auto& entry : keys.definitions()) {
        const auto& chord = std::get<std::string>(keys.inherited(workspace, entry.id));
        if (chord.empty()) continue;
        const bool custom = keys.override_value(user, entry.id) != nullptr;
        if (custom && !assignable(chord)) throw std::invalid_argument("Reserved or invalid shortcut for " + entry.title);
        const auto [at, added] = owners.emplace(chord, &entry);
        if (!added && (custom || keys.override_value(user, at->second->id)))
            throw std::invalid_argument(chord + " conflicts: " + at->second->title + " and " + entry.title);
    }
}

bool restore_layer(Settings& model, Scope scope, const std::string& bytes) {
    static const auto empty = Settings({}).serialize(user);
    return model.restore(scope, bytes.empty() ? empty : bytes);
}

bool read_ids(std::istream& input, StudioPreferences::Ids& ids) {
    std::size_t count;
    if (!(input >> count) || count > 4096) return false;
    for (std::size_t i = 0; i < count; ++i) {
        std::string id;
        if (!(input >> std::quoted(id)) || id.empty()) return false;
        ids.push_back(std::move(id));
    }
    return true;
}

} // namespace

StudioPreferences::StudioPreferences(std::filesystem::path file)
    : StudioPreferences(std::move(file), ActionRegistry{}) {}

StudioPreferences::StudioPreferences(std::filesystem::path file, const ActionRegistry& actions)
    : file_(std::move(file)), settings_(definitions()), keys_(shortcut_definitions(actions)) {
    profiles_.profiles.try_emplace("Presentation");
    try {
        if (!file_.empty() && !read()) throw std::runtime_error("Invalid Studio preferences");
        activate(profiles_, false);
    } catch (const std::exception& error) {
        notice_ = std::string(error.what()) + ". Changes are temporary: " + file_.u8string();
        file_.clear();
        profiles_ = {};
        profiles_.profiles.try_emplace("Presentation");
        workspaces_.clear();
        activate(profiles_, false);
    }
    const auto current = workspaces_.find(workspace_);
    if (current != workspaces_.end()) restore_workspace(current->second);
}

bool StudioPreferences::read() {
    disk_ = read_local(file_);
    if (!disk_) return true;
    std::istringstream input(*disk_);
    std::string format;
    if (!(input >> format)) return false;
    const bool legacy = format == "studio-preferences-v1";
    PortablePreferences profiles;
    if (legacy) {
        if (!(input >> std::quoted(profiles.active))) return false;
        profiles.profiles.clear();
    } else {
        std::string line;
        if (format != "studio-preferences-v2" || !std::getline(input >> std::ws, line)) return false;
        profiles = parse_portable_preferences(line);
    }
    Layers workspaces;
    auto settings = settings_, keys = keys_;
    std::string kind;
    while (input >> kind) {
        const bool profile = legacy && kind == "user";
        if (!profile && kind != "workspace") return false;
        std::string name;
        Layer layer;
        if (!(input >> std::quoted(name) >> std::quoted(layer.settings) >> std::quoted(layer.shortcuts)) ||
            !restore_layer(settings, user, layer.settings) || !restore_layer(keys, user, layer.shortcuts)) return false;
        for (const auto& entry : keys.definitions())
            if (const auto* value = keys.override_value(user, entry.id))
                if (!assignable(std::get<std::string>(*value))) return false;
        if (profile) {
            Ids tools, status;
            if (!profiles.validate_name(name).empty() || !read_ids(input, tools) || !read_ids(input, status)) return false;
            auto& item = profiles.profiles[std::move(name)];
            item.capture(settings, keys);
            item.set_hidden(false, std::move(tools));
            item.set_hidden(true, std::move(status));
        } else if (!workspaces.emplace(std::move(name), std::move(layer)).second) return false;
    }
    if (input.bad() || !input.eof() || !profiles.profiles.count(profiles.active) || !profiles.profiles.count("Default")) return false;
    profiles_ = std::move(profiles);
    workspaces_ = std::move(workspaces);
    return true;
}

void StudioPreferences::persist(const std::string& profiles) {
    if (file_.empty()) return;
    std::ostringstream output;
    output << "studio-preferences-v2\n" << profiles << '\n';
    for (const auto& [name, layer] : workspaces_)
        output << "workspace " << std::quoted(name) << ' ' << std::quoted(layer.settings) << ' '
            << std::quoted(layer.shortcuts) << '\n';
    auto bytes = output.str();
    if (bytes.size() > file_limit) throw std::length_error("Studio preferences exceed 1 MiB");
    if (file_.has_parent_path()) std::filesystem::create_directories(file_.parent_path());
    if (read_local(file_) != disk_)
        throw std::runtime_error("Studio preferences changed elsewhere. Export a copy before reopening.");
    if (save_file_atomically(file_, bytes)) throw std::runtime_error("Cannot save Studio preferences: " + file_.u8string());
    disk_ = std::move(bytes);
}

void StudioPreferences::save(bool user_change) {
    ++revision_;
    if (file_.empty() && !files_.connected()) return;
    try {
        const auto bytes = write_portable_preferences(profiles_);
        persist(bytes);
        if (user_change) files_.push(bytes);
    } catch (const std::exception& error) {
        notice_ = error.what();
    }
}

void StudioPreferences::activate(const PortablePreferences& profiles, bool write) {
    auto settings = settings_, keys = keys_;
    std::size_t inactive = 0;
    for (const auto& [name, profile] : profiles.profiles) {
        if (name == profiles.active) continue;
        inactive += profile.apply(settings, keys);
        validate_shortcuts(keys);
    }
    inactive += profiles.current().apply(settings, keys);
    validate_shortcuts(keys);
    if (write) persist(write_portable_preferences(profiles));
    if (inactive) notice_ = "Some settings or commands are not available here. They remain in the imported profiles.";
    settings_ = std::move(settings);
    keys_ = std::move(keys);
    values_.hidden_tools = profiles.current().hidden(false);
    values_.hidden_status = profiles.current().hidden(true);
    resolve_values();
    resolve_shortcuts();
}

void StudioPreferences::restore_workspace(const Layer& layer) {
    restore_layer(settings_, workspace, layer.settings);
    restore_layer(keys_, workspace, layer.shortcuts);
    resolve_values();
    resolve_shortcuts();
}

void StudioPreferences::resolve_values() {
    for (const auto& item : preferences) {
        const auto& value = std::get<std::string>(settings_.value(item.id));
        if (const auto* field = std::get_if<std::string Values::*>(&item.field)) values_.*(*field) = value;
        else if (const auto* flag = std::get_if<bool Values::*>(&item.field)) values_.*(*flag) = value == "on";
        else {
            int percent = 0;
            std::from_chars(value.data(), value.data() + value.size(), percent);
            values_.*std::get<float Values::*>(item.field) = percent / 100.f;
        }
    }
    values_.theme_override = settings_.override_value(workspace, theme_setting) || settings_.override_value(user, theme_setting)
        ? find_builtin_color_theme(values_.theme) : std::nullopt;
}

void StudioPreferences::resolve_shortcuts() {
    overrides_.clear();
    for (const auto& entry : keys_.definitions()) {
        const auto& original = std::get<std::string>(entry.initial);
        if (!original.empty() && keys_.value(entry.id) != entry.initial) overrides_.emplace(original, "");
    }
    // A workspace binding can collide with a different profile's user key. It wins without rewriting either.
    for (const auto layer : {user, workspace}) {
        for (const auto& entry : keys_.definitions()) {
            if (layer == user && keys_.override_value(workspace, entry.id)) continue;
            const auto* value = keys_.override_value(layer, entry.id);
            if (!value) continue;
            const auto& chord = std::get<std::string>(*value);
            if (!chord.empty()) overrides_.insert_or_assign(chord, entry.id);
        }
    }
}

std::string StudioPreferences::validate_name(std::string_view name) const {
    return profiles_.validate_name(name);
}

void StudioPreferences::manage(PreferenceCommand command, std::string_view input) {
    files_.perform(command, input, profiles_, [&](PortablePreferences next) {
        activate(next, true);
        profiles_ = std::move(next);
        ++revision_;
    });
}

bool StudioPreferences::create_profile(std::string name) {
    if (!validate_name(name).empty()) return false;
    try { manage(PreferenceCommand::Create, name); }
    catch (const std::exception& error) { notice_ = error.what(); }
    return profile() == name;
}

bool StudioPreferences::switch_profile(std::string_view name) {
    if (!profiles_.profiles.count(name)) return false;
    const std::string target(name);
    try { manage(PreferenceCommand::Switch, target); }
    catch (const std::exception& error) { notice_ = error.what(); }
    return profile() == target;
}

void StudioPreferences::set_workspace(const std::filesystem::path& folder) {
    auto name = folder.lexically_normal().generic_u8string();
    if (name == workspace_) return;
    workspace_ = std::move(name);
    const auto found = workspaces_.find(workspace_);
    if (found == workspaces_.end()) restore_workspace({});
    else restore_workspace(found->second);
    ++revision_;
}

bool StudioPreferences::change(Field field, std::string value) {
    for (const auto& item : preferences) {
        if (item.field != field) continue;
        const auto scope = settings_.override_value(workspace, item.id) ? workspace : user;
        return edit(scope, false, item.id, std::move(value)).empty();
    }
    return false;
}

bool StudioPreferences::set(std::string Values::* field, std::string value) { return change(field, std::move(value)); }
bool StudioPreferences::set(bool Values::* field, bool value) { return change(field, value ? "on" : "off"); }

bool StudioPreferences::set(float Values::* field, float value) {
    const auto select = [&](const auto& levels, auto choices) {
        const auto at = std::find(levels.begin(), levels.end(), value);
        return at != levels.end() && change(field, choices.begin()[at - levels.begin()]);
    };
    return field == &Values::zoom ? select(contract::scale_levels, contract::scale_choices)
        : select(contract::text_size_levels, text_size_choices);
}

bool StudioPreferences::set(Ids Values::* field, Ids ids) {
    if (values_.*field == ids) return true;
    try { profiles_.current().set_hidden(field == &Values::hidden_status, ids); }
    catch (const std::invalid_argument& error) { notice_ = error.what(); return false; }
    values_.*field = std::move(ids);
    save(true);
    return true;
}

std::string StudioPreferences::edit(Scope scope, bool shortcuts, std::string_view id, std::optional<SettingValue> value) {
    auto& model = shortcuts ? keys_ : settings_;
    if (!model.find(id)) return "This command or setting is not available.";
    const auto* previous = model.override_value(scope, id);
    if (previous ? value && *value == *previous : !value) return {};
    if (shortcuts) {
        const auto* chord = std::get_if<std::string>(value ? &*value : &model.inherited(scope, id));
        if (!chord || (value && !assignable(*chord))) return "This shortcut is reserved or unavailable.";
        if (!chord->empty()) {
            for (const auto& other : model.definitions()) {
                if (id == other.id) continue;
                const bool user_conflict = scope == user &&
                    *chord == std::get<std::string>(model.inherited(workspace, other.id));
                const bool workspace_conflict = (scope == workspace || !model.override_value(workspace, id)) &&
                    *chord == std::get<std::string>(model.value(other.id));
                if (user_conflict || workspace_conflict) return *chord + " is already assigned to " + other.title + ".";
            }
        }
    }
    if (value) {
        if (!model.set(scope, id, std::move(*value))) return "Invalid setting value.";
    } else model.reset(scope, id);
    if (scope == user) {
        if (shortcuts) profiles_.current().capture_binding(model, id);
        else profiles_.current().capture_setting(model, id);
    } else {
        auto& layer = workspaces_[workspace_];
        (shortcuts ? layer.shortcuts : layer.settings) = model.serialize(scope);
    }
    if (shortcuts) resolve_shortcuts();
    else resolve_values();
    save(scope == user);
    return {};
}

bool StudioPreferences::uses_default_shortcut(std::string_view id) const {
    const auto* definition = keys_.find(id);
    return !definition || shortcut(id) == std::get<std::string>(definition->initial);
}

std::string_view StudioPreferences::shortcut(std::string_view id, std::string_view fallback) const {
    if (!keys_.find(id)) return fallback;
    const auto& key = std::get<std::string>(keys_.value(id));
    const auto owner = overrides_.find(key);
    if (owner != overrides_.end() && owner->second != id) return {};
    return key;
}

} // namespace rmlui_visual
