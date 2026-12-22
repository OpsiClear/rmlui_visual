#include <rmlui_visual/settings_store.hpp>

#include <rmlui_visual/locale.hpp>
#include "extension_store.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdlib>
#include <stdexcept>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
namespace fs = std::filesystem;
constexpr std::size_t file_limit = 1024 * 1024;

Json read_document(const std::string& bytes) {
    if (bytes.find_first_not_of(" \t\r\n") == std::string::npos) return Json::object();
    auto document = Json::parse(bytes);
    if (!document.is_object() || document.value("version", 1) != 1)
        throw std::runtime_error(message("It is not a settings file of this version."));
    return document;
}

std::optional<ContextValue> read_value(const Json& value) {
    if (value.is_boolean()) return ContextValue{value.get<bool>()};
    if (value.is_number()) return ContextValue{value.get<double>()};
    if (value.is_string()) return ContextValue{value.get<std::string>()};
    return {};
}

Json write_value(const ContextValue& value) {
    if (const auto* number = std::get_if<double>(&value)) {
        const auto whole = std::trunc(*number);
        if (whole == *number && std::abs(whole) < 1e15) return static_cast<std::int64_t>(whole);
    }
    return std::visit([](const auto& item) { return Json(item); }, value);
}

// Lists and objects belong to nothing here, and only have to stay in the file.
template <class Values>
Values read_values(const Json& object) {
    Values result;
    if (object.is_object())
        for (const auto& [id, value] : object.items())
            if (auto known = read_value(value)) result.emplace(id, std::move(*known));
    return result;
}

Json& object_at(Json& object, const std::string& key) {
    auto& member = object[key];
    if (!member.is_object()) member = Json::object();
    return member;
}

}

fs::path user_settings_file(std::string_view application) {
    fs::path folder;
#ifdef _WIN32
    if (const auto size = GetEnvironmentVariableW(L"APPDATA", nullptr, 0)) {
        std::wstring value(size, L'\0');
        const auto length = GetEnvironmentVariableW(L"APPDATA", value.data(), size);
        if (length && length < size) {
            value.resize(length);
            folder = std::move(value);
        }
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) folder = xdg;
    else if (const char* home = std::getenv("HOME"); home && *home) folder = fs::path(home) / ".config";
#endif
    if (folder.empty()) return {};
    return folder / fs::u8path(application.begin(), application.end()) / "settings.json";
}

SettingsStore::SettingsStore(fs::path file) : file_(std::move(file)) {
    if (file_.empty()) return;
    try {
        // A link stays a link: replace the file that it names.
        if (fs::is_symlink(fs::symlink_status(file_))) file_ = fs::canonical(file_);
        if (!fs::exists(file_)) return;
        const auto document = read_document(detail::read_preferences(file_, file_limit));
        if (const auto found = document.find("settings"); found != document.end()) user_ = read_values<Values>(*found);
        if (const auto found = document.find("workspaces"); found != document.end() && found->is_object())
            for (const auto& [name, values] : found->items()) workspaces_.emplace(name, read_values<Values>(values));
    } catch (const std::exception& error) {
        problem_ = message("The settings file could not be read. {detail}");
        detail_ = error.what();
    }
}

SettingsStore::SettingsStore(Save save) : save_(std::move(save)) {}

void SettingsStore::define(std::vector<SettingDefinition> definitions) {
    Settings next(std::move(definitions));
    std::string invalid;
    for (const auto scope : {SettingScope::User, SettingScope::Workspace}) {
        for (const auto& [id, value] : saved(scope)) {
            const auto* item = next.find(id);
            if (!item) continue;
            auto own = setting_value(*item, value);
            if (!own || !next.set(scope, id, std::move(*own))) invalid.append(invalid.empty() ? "" : ", ").append(id);
        }
    }
    for (const auto& item : next.definitions())
        if (const auto* value = settings_.override_value(SettingScope::Session, item.id))
            next.set(SettingScope::Session, item.id, *value);
    if (!invalid.empty()) {
        problem_ = message("These saved settings are invalid and use their defaults: {detail}");
        detail_ = std::move(invalid);
    }
    adopt(std::move(next));
}

void SettingsStore::adopt(Settings next) {
    const auto previous = std::exchange(settings_, std::move(next));
    ++revision_;
    std::vector<std::string> changed;
    for (const auto& item : settings_.definitions())
        if (!previous.find(item.id) || previous.value(item.id) != settings_.value(item.id)) changed.push_back(item.id);
    for (const auto& id : changed) notify(id);
}

void SettingsStore::notify(std::string_view id) {
    for (std::size_t i = 0; i < watches_.size(); ++i) {
        // An earlier callback may have changed the value again or removed the setting.
        if (!settings_.find(id)) return;
        const auto value = settings_.value(id);
        watches_[i](id, value);
    }
}

void SettingsStore::watch(Watch watch) {
    auto& added = watches_.emplace_back(std::move(watch));
    std::vector<std::string> ids;
    ids.reserve(settings_.definitions().size());
    for (const auto& item : settings_.definitions()) ids.push_back(item.id);
    for (const auto& id : ids) {
        if (!settings_.find(id)) continue;
        const auto value = settings_.value(id);
        added(id, value);
    }
}

bool SettingsStore::set(std::string_view id, const SettingValue& value, SettingScope scope) {
    const auto* item = settings_.find(id);
    if (!item) return false;
    auto own = std::visit([&](const auto& given) { return setting_value(*item, ContextValue{given}); }, value);
    if (!own) return false;
    if (scope == SettingScope::User && *own == item->initial) own.reset();
    return change(id, scope, std::move(own));
}

bool SettingsStore::reset(std::string_view id, SettingScope scope) { return change(id, scope, {}); }

bool SettingsStore::change(std::string_view id, SettingScope scope, std::optional<SettingValue> value) {
    const auto* item = settings_.find(id);
    if (!item) return false;
    // The argument may point into a definition that a callback replaces.
    const auto name = item->id;
    const auto before = settings_.value(name);
    bool changed = false;
    if (value) {
        const auto* current = settings_.override_value(scope, name);
        changed = !current || *current != *value;
        if (changed && !settings_.set(scope, name, std::move(*value))) return false;
    } else {
        changed = settings_.reset(scope, name);
    }
    if (scope == SettingScope::Session) {
        if (!changed) return true;
    } else {
        const bool overridden = settings_.reset(SettingScope::Session, name);
        // A saved value that was invalid is not in the model, but has to leave the file.
        if (!changed && !value && saved(scope).count(name)) changed = true;
        if (!changed && !overridden) return true;
        if (changed) remember(scope, name);
    }
    ++revision_;
    if (settings_.value(name) != before) notify(name);
    if (scope != SettingScope::Session && changed) write(scope, name);
    return true;
}

void SettingsStore::remember(SettingScope scope, std::string_view id) {
    auto& values = saved(scope);
    if (const auto* value = settings_.override_value(scope, id)) {
        values.insert_or_assign(std::string(id), shared_value(*settings_.find(id), *value));
    } else if (const auto found = values.find(id); found != values.end()) {
        values.erase(found);
    }
}

void SettingsStore::set_workspace(std::string name) {
    if (name == workspace_) return;
    workspace_ = std::move(name);
    define(settings_.definitions());
}

void SettingsStore::replace(Settings settings) {
    adopt(std::move(settings));
    for (const auto scope : {SettingScope::User, SettingScope::Workspace})
        for (const auto& item : settings_.definitions()) remember(scope, item.id);
}

std::string SettingsStore::problem() const {
    if (!problem_) return {};
    return localize(problem_, {{"detail", localize(detail_)}});
}

void SettingsStore::write(SettingScope scope, std::string_view id) {
    try {
        if (save_) {
            save_(scope, id);
        } else if (!file_.empty()) {
            unsaved_.emplace(scope == SettingScope::Workspace ? std::optional(workspace_) : std::nullopt, id);
            detail::update_preferences(file_, file_limit, [this](const auto& current) { return merged(current); });
            unsaved_.clear();
        }
        problem_ = nullptr;
    } catch (const std::exception& error) {
        problem_ = message("Settings could not be saved. {detail}");
        detail_ = error.what();
    }
}

std::string SettingsStore::merged(const std::optional<std::string>& current) const {
    auto document = read_document(current.value_or(std::string{}));
    for (const auto& [workspace, id] : unsaved_) {
        const auto& values = workspace ? workspaces_.at(*workspace) : user_;
        auto& target = workspace ? object_at(object_at(document, "workspaces"), *workspace) : object_at(document, "settings");
        const auto found = values.find(id);
        if (found == values.end()) target.erase(id);
        else target[id] = write_value(found->second);
    }
    document["version"] = 1;
    return document.dump(2) + "\n";
}

}
