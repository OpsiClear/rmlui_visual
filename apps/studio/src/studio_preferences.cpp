#include "studio_preferences.hpp"

#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/shortcuts.hpp>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

using Scope = SettingScope;
constexpr auto user = Scope::User, workspace = Scope::Workspace;
constexpr std::size_t file_limit = 1024 * 1024;

// Hidden toolbar and status items have no row, because their own menus change them.
std::vector<SettingDefinition> definitions() {
    return framework_settings({signals_setting, compact_rail_setting, quick_input_setting, status_bar_visible_setting,
        centered_layout_setting, preview_setting, pinned_sizing_setting, pinned_row_setting, dim_inactive_setting,
        do_not_disturb_setting});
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
    if (size > file_limit) throw std::length_error(message("Studio preferences exceed 1 MiB"));
    std::ifstream stream(file, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!stream.read(bytes.data(), static_cast<std::streamsize>(size)) || stream.peek() != std::char_traits<char>::eof() ||
        stream.bad()) throw std::runtime_error(message("Cannot read Studio preferences"));
    return bytes;
}

void validate_shortcuts(const Settings& keys) {
    std::map<std::string_view, const SettingDefinition*> owners;
    for (const auto& entry : keys.definitions()) {
        const auto& chord = std::get<std::string>(keys.inherited(workspace, entry.id));
        if (chord.empty()) continue;
        const bool custom = keys.override_value(user, entry.id) != nullptr;
        if (custom && !assignable(chord))
            throw std::invalid_argument(localize("Reserved or invalid shortcut for {command}",
                {{"command", localize(entry.title)}}));
        const auto [at, added] = owners.emplace(chord, &entry);
        if (!added && (custom || keys.override_value(user, at->second->id)))
            throw std::invalid_argument(localize("{shortcut} conflicts: {first} and {second}", {{"shortcut", chord},
                {"first", localize(at->second->title)}, {"second", localize(entry.title)}}));
    }
}

void restore_layer(Settings& model, Scope scope, const std::string& bytes) {
    static const auto empty = Settings({}).serialize(user);
    model.restore(scope, bytes.empty() ? empty : bytes);
}

// Leaves out the saved values that this version rejects, and lists them. False means that nothing in it can be read.
bool clean_layer(Settings& model, std::string& bytes, bool shortcuts, std::string& rejected) {
    if (bytes.empty()) {
        restore_layer(model, user, bytes);
        return true;
    }
    auto lost = model.restore_valid(user, bytes);
    if (!lost) return false;
    if (shortcuts) {
        for (const auto& entry : model.definitions()) {
            const auto* value = model.override_value(user, entry.id);
            if (!value || assignable(std::get<std::string>(*value))) continue;
            lost->push_back(entry.id);
            model.reset(user, entry.id);
        }
    }
    if (lost->empty()) return true;
    bytes = model.serialize(user);
    for (const auto& id : *lost) rejected.append(rejected.empty() ? "" : ", ").append(id);
    return true;
}

// Profiles also keep the user's values that never travel, such as a setting without a portable field.
PortablePreferences initial_profiles() {
    PortablePreferences result;
    result.profiles.try_emplace("Presentation");
    for (auto& entry : result.profiles) entry.second.local_user.emplace();
    return result;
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
    : store_([this](Scope scope, const std::vector<std::string>& ids) { save_settings(scope, ids); }) {
    load(std::move(file), actions);
}

void StudioPreferences::load(std::filesystem::path file, const ActionRegistry& actions) {
    file_ = std::move(file);
    document_.clear();
    startup_folder_.clear();
    use_system_motion_ = false;
    workspaces_.clear();
    workspace_.clear();
    notice_.clear();
    disk_.reset();
    files_ = {};
    profiles_ = initial_profiles();
    editor_ = {};
    editor_session_ = 0;
    ++revision_;
    Settings blank(definitions());
    for (const auto& item : blank.definitions())
        if (const auto* value = settings().override_value(Scope::Session, item.id))
            blank.set(Scope::Session, item.id, *value);
    store_.replace(std::move(blank));
    keys_ = Settings(shortcut_definitions(actions));
    try {
        if (!file_.empty() && !read()) throw std::runtime_error(message("Invalid Studio preferences"));
        activate(profiles_, false);
    } catch (const std::exception& error) {
        notice_ = localize("{reason}. Changes are temporary: {file}",
            {{"reason", localize(error.what())}, {"file", file_.u8string()}});
        file_.clear();
        profiles_ = initial_profiles();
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
        profiles = parse_local_preferences(line);
    }
    Layers workspaces;
    auto settings = store_.settings(), keys = keys_;
    std::string kind, rejected;
    while (input >> kind) {
        const bool profile = legacy && kind == "user";
        if (!profile && kind != "workspace") return false;
        std::string name;
        Layer layer;
        if (!(input >> std::quoted(name) >> std::quoted(layer.settings) >> std::quoted(layer.shortcuts)) ||
            !clean_layer(settings, layer.settings, false, rejected) ||
            !clean_layer(keys, layer.shortcuts, true, rejected)) return false;
        if (profile) {
            Ids tools, status;
            if (!profiles.validate_name(name).empty() || !read_ids(input, tools) || !read_ids(input, status)) return false;
            auto& item = profiles.profiles[std::move(name)];
            item.local_user.emplace();
            item.capture(settings, keys);
            item.set_hidden(false, std::move(tools));
            item.set_hidden(true, std::move(status));
        } else if (!workspaces.emplace(std::move(name), std::move(layer)).second) return false;
    }
    if (input.bad() || !input.eof() || !profiles.profiles.count(profiles.active) || !profiles.profiles.count("Default")) return false;
    profiles_ = std::move(profiles);
    workspaces_ = std::move(workspaces);
    if (!rejected.empty())
        notice_ = localize("These saved settings are invalid and use their defaults: {detail}", {{"detail", rejected}});
    return true;
}

void StudioPreferences::persist(const PortablePreferences& profiles) {
    if (file_.empty()) return;
    std::ostringstream output;
    output << "studio-preferences-v2\n" << write_local_preferences(profiles) << '\n';
    for (const auto& [name, layer] : workspaces_)
        output << "workspace " << std::quoted(name) << ' ' << std::quoted(layer.settings) << ' '
            << std::quoted(layer.shortcuts) << '\n';
    auto bytes = output.str();
    if (bytes.size() > file_limit) throw std::length_error(message("Studio preferences exceed 1 MiB"));
    if (file_.has_parent_path()) std::filesystem::create_directories(file_.parent_path());
    if (read_local(file_) != disk_)
        throw std::runtime_error(message("Studio preferences changed elsewhere. Export a copy before reopening."));
    if (save_file_atomically(file_, bytes))
        throw std::runtime_error(localize("Cannot save Studio preferences: {file}", {{"file", file_.u8string()}}));
    disk_ = std::move(bytes);
}

void StudioPreferences::save(bool user_change) {
    ++revision_;
    persist(profiles_);
    if (user_change && files_.connected()) files_.push(write_portable_preferences(profiles_));
}

// Runs after the store changed a value. A failure becomes the store's problem, which the panel shows.
void StudioPreferences::save_settings(Scope scope, const std::vector<std::string>& ids) {
    if (scope == user)
        for (const auto& id : ids) profiles_.current().capture_setting(settings(), id);
    else workspaces_[workspace_].settings = settings().serialize(scope);
    save(scope == user);
}

void StudioPreferences::save_or_notice(bool user_change) {
    try { save(user_change); }
    catch (const std::exception& error) { notice_ = error.what(); }
}

void StudioPreferences::activate(const PortablePreferences& profiles, bool write) {
    auto settings = store_.settings();
    auto keys = keys_;
    std::size_t inactive = 0;
    for (const auto& [name, profile] : profiles.profiles) {
        if (name == profiles.active) continue;
        inactive += profile.apply(settings, keys);
        validate_shortcuts(keys);
    }
    inactive += profiles.current().apply(settings, keys);
    validate_shortcuts(keys);
    if (write) persist(profiles);
    if (inactive)
        notice_ = message("Some settings or commands are not available here. They remain in the imported profiles.");
    store_.replace(std::move(settings));
    keys_ = std::move(keys);
    resolve_shortcuts();
}

void StudioPreferences::restore_workspace(const Layer& layer) {
    auto settings = store_.settings();
    restore_layer(settings, workspace, layer.settings);
    store_.replace(std::move(settings));
    restore_layer(keys_, workspace, layer.shortcuts);
    resolve_shortcuts();
}

float StudioPreferences::zoom() const {
    return static_cast<float>(std::get<double>(
        shared_value(*settings().find(scale_setting), settings().value(scale_setting))));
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

bool StudioPreferences::set(std::string_view id, std::string_view value) {
    const auto scope = settings().override_value(workspace, id) ? workspace : user;
    const bool accepted = store_.set(id, std::string(value), scope);
    if (auto problem = store_.problem(); !problem.empty()) notice_ = std::move(problem);
    return accepted;
}

bool StudioPreferences::set_hidden(bool status, Ids ids) {
    if (hidden(status) == ids) return true;
    try { profiles_.current().set_hidden(status, std::move(ids)); }
    catch (const std::invalid_argument& error) { notice_ = error.what(); return false; }
    save_or_notice(true);
    return true;
}

std::string StudioPreferences::edit_shortcut(Scope scope, std::string_view id, std::optional<SettingValue> value) {
    if (!keys_.find(id)) return std::string(localize("This command is not available."));
    const auto* previous = keys_.override_value(scope, id);
    if (previous ? value && *value == *previous : !value) return {};
    const auto* chord = std::get_if<std::string>(value ? &*value : &keys_.inherited(scope, id));
    if (!chord || (value && !assignable(*chord)))
        return std::string(localize("This shortcut is reserved or unavailable."));
    if (!chord->empty()) {
        for (const auto& other : keys_.definitions()) {
            if (id == other.id) continue;
            const bool user_conflict = scope == user &&
                *chord == std::get<std::string>(keys_.inherited(workspace, other.id));
            const bool workspace_conflict = (scope == workspace || !keys_.override_value(workspace, id)) &&
                *chord == std::get<std::string>(keys_.value(other.id));
            if (user_conflict || workspace_conflict)
                return localize("{shortcut} is already assigned to {command}.",
                    {{"shortcut", *chord}, {"command", localize(other.title)}});
        }
    }
    if (value) keys_.set(scope, id, std::move(*value));
    else keys_.reset(scope, id);
    if (scope == user) profiles_.current().capture_binding(keys_, id);
    else workspaces_[workspace_].shortcuts = keys_.serialize(scope);
    resolve_shortcuts();
    save_or_notice(scope == user);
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
