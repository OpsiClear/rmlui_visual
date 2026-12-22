#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>
#include "extension_store.hpp"
#include "native_provider.hpp"
#include "setting_rows.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>

namespace rmlui_visual {
namespace {
using Json = nlohmann::json;
constexpr auto panel = ViewArea::Panel;
constexpr std::string_view suffix = ".rvis.json";
constexpr std::size_t max_packages = 32;

bool valid_id(std::string_view id, bool qualified) {
    if (id.empty() || id.size() > 96) return false;
    bool first = true, saw_dot = false;
    for (const unsigned char c : id) {
        if (c >= 'a' && c <= 'z') { first = false; continue; }
        if (first) return false;
        if (c == '.' && qualified) { saw_dot = true; first = true; continue; }
        if ((c >= '0' && c <= '9') || c == '-' || c == '_') continue;
        return false;
    }
    return !first && (!qualified || saw_dot);
}

ViewArea contribution_area(std::string_view name) {
    if (name == "primarySidebar") return ViewArea::PrimarySideBar;
    if (name == "secondarySidebar") return ViewArea::SecondarySideBar;
    if (name == "panel") return panel;
    throw std::runtime_error("Unknown extension view area " + std::string(name));
}

void check_fields(const Json& object, std::initializer_list<std::string_view> fields) {
    if (!object.is_object()) throw std::runtime_error("Expected an extension object");
    for (auto at = object.begin(); at != object.end(); ++at)
        if (std::find(fields.begin(), fields.end(), at.key()) == fields.end())
            throw std::runtime_error("Unknown extension field " + at.key());
}

std::string text_field(const Json& object, const char* key, std::size_t limit) {
    auto value = object.at(key).get<std::string>();
    if (value.size() > limit || value.find_first_not_of(' ') == std::string::npos ||
        std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
        throw std::runtime_error(std::string("Invalid extension field ") + key);
    return value;
}

std::string id_field(const Json& object, const char* key, bool qualified = false) {
    auto id = text_field(object, key, 96);
    if (!valid_id(id, qualified)) throw std::runtime_error(std::string("Invalid extension ID in ") + key);
    return id;
}

const Json& array_field(const Json& object, const char* field, std::size_t minimum, std::size_t maximum) {
    const auto& items = object.at(field);
    if (!items.is_array() || items.size() < minimum || items.size() > maximum)
        throw std::runtime_error(std::string("Invalid extension list ") + field);
    return items;
}

Json parse_json(std::string_view bytes) {
    std::vector<std::set<std::string>> keys;
    return Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 12) throw std::runtime_error("Extension manifest is nested too deeply");
        switch (event) {
        case Json::parse_event_t::object_start: keys.emplace_back(); break;
        case Json::parse_event_t::object_end: keys.pop_back(); break;
        case Json::parse_event_t::key:
            if (!keys.back().insert(value.get<std::string>()).second)
                throw std::runtime_error("Duplicate extension field " + value.get<std::string>());
            break;
        default: break;
        }
        return true;
    });
}

struct Record {
    std::optional<std::string> current, previous, disk;
};

std::string serialize_record(const Record& record) {
    const auto body = [](const auto& payload) { return payload ? Json(*payload) : Json(nullptr); };
    auto bytes = Json{{"format", 1}, {"current", body(record.current)}, {"previous", body(record.previous)}}.dump();
    if (bytes.size() > detail::record_limit) throw std::runtime_error("Extension record exceeds its size limit");
    return bytes;
}

void parse_record(Record& record) {
    const auto data = parse_json(*record.disk);
    check_fields(data, {"format", "current", "previous"});
    if (data.at("format") != 1) throw std::runtime_error("Unsupported local extension record");
    const auto payload = [&](const char* key) -> std::optional<std::string> {
        const auto& value = data.at(key);
        if (value.is_null()) return {};
        auto bytes = value.get<std::string>();
        if (bytes.size() > detail::manifest_limit) throw std::runtime_error("Stored extension manifest exceeds 64 KiB");
        return bytes;
    };
    auto current = payload("current"), previous = payload("previous");
    if (!current && !previous) throw std::runtime_error("Empty local extension record");
    record.current = std::move(current);
    record.previous = std::move(previous);
}

bool manifest_path(const std::filesystem::path& path) {
    const auto name = path.filename().u8string();
    return name.size() > suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::array<unsigned, 3> package_version(std::string_view version) {
    std::array<unsigned, 3> numbers{};
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const auto dot = version.find('.');
        const auto part = version.substr(0, dot);
        if (part.empty() || (part.size() > 1 && part.front() == '0') ||
                ((i + 1 < numbers.size()) != (dot != std::string_view::npos)))
            throw std::runtime_error("Extension version must be major.minor.patch");
        const auto limit = part.data() + part.size();
        const auto [end, error] = std::from_chars(part.data(), limit, numbers[i]);
        if (end != limit || error != std::errc{}) throw std::runtime_error("Extension version must be major.minor.patch");
        if (dot != std::string_view::npos) version.remove_prefix(dot + 1);
    }
    return numbers;
}

struct RevealCommand {
    std::string id, title, view;
};

using Conditions = std::vector<std::pair<std::string, std::variant<bool, std::string>>>;

struct ContextCommand {
    std::string id, title, handler, view;
    bool native = false;
    bool editor = false;
    bool palette = true;
    Conditions when, enablement;
    std::string disabled_reason;
};

struct NativeProvider {
    std::string source;
    detail::ProviderKeys keys;
};

struct PackageView {
    CollectionSnapshot initial;
    std::string provider;
    std::vector<ViewArea> sidebars;
    std::optional<NativeProvider> native;
};

struct Package {
    ExtensionInfo info;
    Record record;
    std::vector<PackageView> views;
    std::vector<RevealCommand> commands;
    std::vector<ContextCommand> contextual;
    bool stacked = false;
    std::vector<SettingDefinition> settings;
    std::map<std::string, std::string, std::less<>> shortcuts;
};

std::string setting_id(const Package& package, std::string_view id) {
    return "extension." + package.info.id + "." + std::string(id);
}

SettingDefinition parse_typed_setting(const Package& package, Json row) {
    text_field(row, "title", 160);
    if (!row.contains("section")) row["section"] = package.info.title;
    text_field(row, "section", 160);
    for (const auto* field : {"description", "keywords"})
        if (row.contains(field)) text_field(row, field, 512);
    if (row.contains("choices")) array_field(row, "choices", 1, 64);
    return detail::read_setting(row);
}

void parse_settings(Package& package, const Json& data, bool typed) {
    if (!data.contains("settings")) return;
    std::set<std::string> ids;
    for (const auto& row : array_field(data, "settings", 1, typed ? 64 : 16)) {
        if (!typed) check_fields(row, {"id", "title", "default", "choices", "keywords"});
        const auto id = id_field(row, "id");
        if (!ids.insert(id).second) throw std::runtime_error("Duplicate extension setting " + id);
        if (typed) {
            auto& setting = package.settings.emplace_back(parse_typed_setting(package, row));
            setting.id = setting_id(package, id);
            setting.owner = package.info.title;
            continue;
        }
        const auto initial = text_field(row, "default", 96);
        std::vector<std::string> choices;
        for (const auto& item : array_field(row, "choices", 1, 16)) {
            const auto choice = item.get<std::string>();
            if (!valid_id(choice, false) || std::find(choices.begin(), choices.end(), choice) != choices.end())
                throw std::runtime_error("Invalid or duplicate choice for extension setting " + id);
            choices.push_back(choice);
        }
        if (std::find(choices.begin(), choices.end(), initial) == choices.end())
            throw std::runtime_error("Unknown default for extension setting " + id);
        package.settings.push_back({setting_id(package, id), text_field(row, "title", 160), package.info.title,
            initial, std::move(choices), {}, row.contains("keywords") ? text_field(row, "keywords", 256) : std::string{}});
        package.settings.back().owner = package.info.title;
    }
}

NativeProvider parse_native_provider(const Json& object) {
    check_fields(object, {"source", "context"});
    NativeProvider result{id_field(object, "source", true)};
    if (!object.contains("context")) return result;
    const auto& keys = object.at("context");
    if (!keys.is_object() || keys.size() > 8) throw std::runtime_error("Invalid native provider context keys");
    for (const auto& [name, declaration] : keys.items()) {
        if (!valid_id(name, false)) throw std::runtime_error("Invalid native provider context key " + name);
        auto& choices = result.keys[name];
        if (declaration == "boolean") continue;
        if (!declaration.is_array() || declaration.empty() || declaration.size() > 16)
            throw std::runtime_error("Invalid native provider context type for " + name);
        for (const auto& item : declaration) {
            const auto choice = item.get<std::string>();
            if (!valid_id(choice, false) || std::find(choices.begin(), choices.end(), choice) != choices.end())
                throw std::runtime_error("Invalid or duplicate native provider context choice for " + name);
            choices.push_back(choice);
        }
    }
    return result;
}

constexpr std::string_view provider_prefix = "provider.";

Conditions parse_conditions(const Package& package, const Json& command, const char* field,
        const NativeProvider* provider) {
    if (!command.contains(field)) return {};
    const auto& object = command.at(field);
    if (!object.is_object() || object.empty() || object.size() > 8)
        throw std::runtime_error(std::string("Invalid extension conditions in ") + field);
    constexpr std::string_view config = "config.";
    Conditions matches;
    for (const auto& [key, value] : object.items()) {
        if (key == "editor.hasDocument" || key == "target.hasItem" || key == "target.isEditor") {
            matches.emplace_back(key, value.get<bool>());
        } else if (key.compare(0, config.size(), config) == 0) {
            const auto id = setting_id(package, std::string_view(key).substr(config.size()));
            const auto setting = std::find_if(package.settings.begin(), package.settings.end(),
                [&](const auto& row) { return row.id == id; });
            const bool toggle = setting != package.settings.end() && setting->toggle;
            const auto choice = toggle ? std::string(value.get<bool>() ? "on" : "off") : value.get<std::string>();
            if (setting == package.settings.end() ||
                std::find(setting->choices.begin(), setting->choices.end(), choice) == setting->choices.end())
                throw std::runtime_error("Unknown extension setting or choice in condition " + key);
            matches.emplace_back(id, choice);
        } else if (key.compare(0, provider_prefix.size(), provider_prefix) == 0 && provider) {
            const auto name = std::string_view(key).substr(provider_prefix.size());
            const auto declared = provider->keys.find(name);
            if (declared == provider->keys.end()) throw std::runtime_error("Unknown extension context key " + key);
            if (declared->second.empty()) {
                if (!value.is_boolean()) throw std::runtime_error("Expected a Boolean native provider condition for " + key);
                matches.emplace_back(key, value.get<bool>());
            } else {
                const auto choice = value.get<std::string>();
                if (std::find(declared->second.begin(), declared->second.end(), choice) == declared->second.end())
                    throw std::runtime_error("Unknown native provider context choice in " + key);
                matches.emplace_back(key, choice);
            }
        } else {
            throw std::runtime_error("Unknown extension context key " + key);
        }
    }
    return matches;
}

void parse_package(Package& package, std::string_view manifest) {
    const auto data = parse_json(manifest);
    if (!data.is_object()) throw std::runtime_error("Expected an extension object");
    const auto& version = data.at("apiVersion");
    package.info.id = id_field(data, "id", true);
    package.info.title = text_field(data, "title", 160);
    if (data.contains("version")) {
        package.info.version = text_field(data, "version", 32);
        package_version(package.info.version);
    }
    if (!version.is_number_integer() || version < 1 || version > 8)
        throw std::runtime_error("Unsupported UI extension API version");
    const bool declarative = version >= 5;
    const bool supports_native = version >= 6;
    const bool supports_icons = version >= 7;
    const bool typed_settings = version >= 8;
    if (declarative) {
        check_fields(data, {"apiVersion", "id", "title", "version", "container", "views", "commands", "settings"});
        if (data.contains("container")) {
            const auto& group = data.at("container");
            if (supports_icons) check_fields(group, {"area", "presentation", "activityGlyph", "activityIcon", "activityGroup"});
            else check_fields(group, {"area", "presentation", "activityGlyph"});
            package.info.area = contribution_area(text_field(group, "area", 24));
            const auto presentation = text_field(group, "presentation", 12);
            if (presentation != "tabs" && presentation != "stacked")
                throw std::runtime_error("Unknown extension container presentation " + presentation);
            package.stacked = presentation == "stacked";
            if (group.contains("activityGlyph")) {
                auto glyph = text_field(group, "activityGlyph", 1);
                if (package.info.area != ViewArea::PrimarySideBar || glyph.front() < 'A' || glyph.front() > 'Z')
                    throw std::runtime_error("An extension activity glyph needs a primary sidebar and one capital letter");
                package.info.activity_glyph = std::move(glyph);
            }
            if (group.contains("activityIcon")) {
                auto icon = text_field(group, "activityIcon", 64);
                const auto token = parse_icon_label("$(" + icon + ")");
                if (token.size() != 1 || token.front().icon != icon)
                    throw std::runtime_error("Unknown extension activity icon: " + icon);
                if (package.info.area != ViewArea::PrimarySideBar)
                    throw std::runtime_error("An extension activity icon needs a primary sidebar");
                package.info.activity_icon = std::move(icon);
            }
            if (group.contains("activityGroup") && group.at("activityGroup") != "")
                package.info.activity_group = text_field(group, "activityGroup", 96);
        }
        parse_settings(package, data, typed_settings);
    } else {
        check_fields(data, {"apiVersion", "id", "title", "version", "views", "commands"});
    }
    const auto prefix = package.info.id + ".";
    std::set<std::string> view_ids, command_ids, shortcuts;
    for (const auto& view : array_field(data, "views", 1, 16)) {
        if (version == 1) check_fields(view, {"id", "title", "emptyMessage", "rows"});
        else if (version == 2) check_fields(view, {"id", "title", "emptyMessage", "rows", "provider"});
        else if (!supports_native) check_fields(view, {"id", "title", "emptyMessage", "rows", "provider", "moveTargets"});
        else check_fields(view, {"id", "title", "emptyMessage", "rows", "provider", "moveTargets", "nativeProvider"});
        const auto id = id_field(view, "id");
        if (!view_ids.insert(id).second) throw std::runtime_error("Duplicate extension view " + id);
        CollectionSnapshot snapshot{prefix + id, text_field(view, "title", 160)};
        std::vector<ViewArea> sidebars;
        if (view.contains("moveTargets")) {
            for (const auto& target : array_field(view, "moveTargets", 1, 2)) {
                const auto name = target.get<std::string>();
                const auto area = contribution_area(name);
                if (area == panel) throw std::runtime_error("An extension move target needs a sidebar");
                if (std::find(sidebars.begin(), sidebars.end(), area) != sidebars.end())
                    throw std::runtime_error("Duplicate extension view destination " + name);
                sidebars.push_back(area);
            }
        }
        if (view.contains("nativeProvider")) {
            if (view.contains("provider") || view.contains("rows"))
                throw std::runtime_error("A native provider view needs a single source of rows");
            if (std::any_of(package.views.begin(), package.views.end(), [](const auto& entry) { return bool(entry.native); }))
                throw std::runtime_error("A UI extension can declare one native provider view");
            snapshot.message = view.contains("emptyMessage") ? text_field(view, "emptyMessage", 256) : rmlui_visual::message("No entries.");
            package.views.push_back({std::move(snapshot), {}, std::move(sidebars),
                parse_native_provider(view.at("nativeProvider"))});
            continue;
        }
        if (view.contains("provider")) {
            if (view.contains("rows")) throw std::runtime_error("A live extension view cannot declare static rows");
            snapshot.message = view.contains("emptyMessage") ? text_field(view, "emptyMessage", 256) : rmlui_visual::message("No entries.");
            package.views.push_back({std::move(snapshot), id_field(view, "provider", true), std::move(sidebars)});
            continue;
        }
        std::set<std::string> row_ids;
        for (const auto& row : array_field(view, "rows", 0, 128)) {
            check_fields(row, {"id", "title", "detail"});
            const auto row_id = id_field(row, "id");
            if (!row_ids.insert(row_id).second) throw std::runtime_error("Duplicate extension row " + row_id);
            snapshot.rows.push_back({row_id, text_field(row, "title", 256),
                row.contains("detail") ? text_field(row, "detail", 512) : std::string{}});
        }
        if (!snapshot.rows.empty()) snapshot.state = CollectionState::Ready;
        else snapshot.message = view.contains("emptyMessage")
            ? text_field(view, "emptyMessage", 256) : rmlui_visual::message("No entries.");
        if (view.contains("emptyMessage") && !snapshot.rows.empty())
            throw std::runtime_error("An empty message requires an empty extension view");
        package.views.push_back({std::move(snapshot), {}, std::move(sidebars)});
    }
    for (const auto& command : array_field(data, "commands", 1, 32)) {
        const bool native = supports_native && command.contains("providerAction");
        const bool contextual = native || (version >= 4 && command.contains("handler"));
        if (native)
            check_fields(command, {"id", "title", "providerAction", "editor", "view", "palette", "shortcut",
                "when", "enablement", "disabledReason"});
        else if (declarative && contextual)
            check_fields(command, {"id", "title", "handler", "editor", "view", "palette", "shortcut",
                "when", "enablement", "disabledReason"});
        else if (declarative) check_fields(command, {"id", "title", "revealView", "shortcut"});
        else if (contextual) check_fields(command, {"id", "title", "handler", "editor", "view"});
        else check_fields(command, {"id", "title", "revealView"});
        const auto id = id_field(command, "id");
        if (!command_ids.insert(id).second) throw std::runtime_error("Duplicate extension command " + id);
        auto title = text_field(command, "title", 160);
        if (command.contains("shortcut")) {
            auto key = text_field(command, "shortcut", 32);
            if (!valid_contributed_shortcut(key) || !shortcuts.insert(key).second)
                throw std::runtime_error("Invalid or duplicate extension shortcut " + key);
            package.shortcuts.emplace(prefix + id, std::move(key));
        }
        if (contextual) {
            const auto view = command.contains("view") ? id_field(command, "view") : std::string{};
            const bool editor = command.value("editor", false);
            if ((!view.empty() && !view_ids.count(view)) || (view.empty() && !editor))
                throw std::runtime_error("A contextual command needs the editor or a view in its own package");
            const auto full_view = view.empty() ? std::string{} : prefix + view;
            const auto owner = std::find_if(package.views.begin(), package.views.end(),
                [&](const auto& entry) { return entry.initial.id == full_view && entry.native; });
            const auto* provider = owner == package.views.end() ? nullptr : &*owner->native;
            if (native && !provider) throw std::runtime_error("A native provider action needs its provider view");
            package.contextual.push_back({prefix + id, std::move(title),
                id_field(command, native ? "providerAction" : "handler", !native), full_view, native, editor,
                command.value("palette", true), parse_conditions(package, command, "when", provider),
                parse_conditions(package, command, "enablement", provider),
                command.contains("disabledReason") ? text_field(command, "disabledReason", 256) : rmlui_visual::message("The current context does not enable this action.")});
        } else {
            const auto view = id_field(command, "revealView");
            if (!view_ids.count(view)) throw std::runtime_error("Extension command must reveal a view in its own package");
            package.commands.push_back({prefix + id, std::move(title), prefix + view});
        }
    }
}

Package read_package(const std::filesystem::path& manifest) {
    Package package;
    package.info.manifest = manifest;
    try {
        package.record.current = detail::read_extension_file(manifest, detail::manifest_limit);
        parse_package(package, *package.record.current);
    } catch (const std::exception& error) { package.info.error = error.what(); }
    return package;
}

std::vector<Package> scan_directory(const std::filesystem::path& directory) {
    if (directory.empty()) return {};
    if (!directory.is_absolute()) throw std::runtime_error("UI extension directory must be an absolute path");
    if (!std::filesystem::exists(directory)) return {};
    std::vector<Package> packages;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!manifest_path(entry.path())) continue;
        if (packages.size() >= max_packages) throw std::runtime_error("UI extension directory exceeds 32 manifests");
        packages.push_back(read_package(entry.path()));
    }
    std::sort(packages.begin(), packages.end(), [](const auto& a, const auto& b) {
        return a.info.manifest < b.info.manifest;
    });
    return packages;
}

void describe_previous(Package& package) {
    auto& info = package.info;
    info.can_rollback = false;
    info.rollback_version.reset();
    info.rollback_error.clear();
    if (!package.record.previous) return;
    Package previous;
    try {
        parse_package(previous, *package.record.previous);
        if (previous.info.id != info.id) throw std::runtime_error("The previous manifest has a different extension ID");
        info.can_rollback = true;
        info.rollback_version = previous.info.version;
        if (!info.present) {
            info.title = previous.info.title;
            info.version = previous.info.version;
        }
    } catch (const std::exception& error) {
        info.rollback_error = error.what();
        if (!previous.info.version.empty()) info.rollback_version = previous.info.version;
    }
}

std::vector<Package> scan_managed(const std::filesystem::path& root) {
    std::vector<Package> packages;
    const auto directory = detail::extension_record_directory(root);
    if (!std::filesystem::is_directory(directory)) return packages;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto id = entry.path().stem().u8string();
        if (entry.path().extension() != ".json" || !valid_id(id, true)) continue;
        Package package;
        package.info.id = id;
        package.info.manifest = entry.path();
        try {
            package.record.disk = detail::read_extension_record(entry.path());
            if (!package.record.disk) continue;
            parse_record(package.record);
            package.info.present = package.record.current.has_value();
            if (package.record.current) {
                parse_package(package, *package.record.current);
                if (package.info.id != id) throw std::runtime_error("Stored extension ID differs from its package record");
            }
        } catch (const std::exception& error) {
            package.info.id = id;
            package.info.error = error.what();
        }
        describe_previous(package);
        packages.push_back(std::move(package));
    }
    std::sort(packages.begin(), packages.end(), [](const auto& a, const auto& b) { return a.info.id < b.info.id; });
    return packages;
}

std::string row_surface(std::string_view view) { return std::string(view) + "/item"; }
}

struct Extensions::State : std::enable_shared_from_this<Extensions::State> {
    struct Activation {
        std::function<std::shared_ptr<const CollectionSnapshot>()> read;
        std::function<std::string()> view_action_item;
        std::function<const detail::ProviderValues&()> context;
        std::map<std::string, LiveRowAction, std::less<>> native_actions;
        std::vector<std::string> commands;
        std::shared_ptr<const CollectionSnapshot> source, rendered;
        std::string scope;

        ActionContext source_target(ActionContext target) const {
            if (target.view != editor_action_view) target.scope = source ? source->scope : std::string{};
            return target;
        }
    };
    struct Provider {
        std::string owner, binding;
        std::shared_ptr<const CollectionSnapshot> initial;
        std::optional<NativeProvider> native;
        std::shared_ptr<Activation> active;
        bool live() const { return native || !binding.empty(); }
    };
    struct NativeBinding {
        std::filesystem::path binary;
        std::string source_id;
        NativeProviderSource source;
    };
    struct HostAction {
        ActionRegistry::Handler invoke;
        ActionRegistry::Availability status;
    };
    struct Shortcut {
        std::string package;
        ShortcutDefinition definition;
    };
    struct Bindings {
        std::vector<RevealCommand> reveals;
        std::vector<ContextCommand> contextual;
        std::vector<SettingDefinition> settings;
    };
    ViewLayout& layout;
    ActionRegistry& actions;
    std::function<void(std::string_view)> on_reveal;
    bool scanned = false, blocked = false, changing = false;
    std::filesystem::path directory;
    std::map<std::string, Record, std::less<>> records;
    std::set<std::string, std::less<>> disabled;
    std::vector<ExtensionInfo> packages;
    std::map<std::string, Provider, std::less<>> providers;
    std::map<std::string, LiveCollectionFactory, std::less<>> factories;
    std::map<std::string, NativeBinding, std::less<>> native_bindings;
    std::map<std::string, HostAction, std::less<>> host_actions;
    std::map<std::string, Bindings, std::less<>> bindings;
    std::map<ViewArea, std::string> sidebars;
    std::vector<SettingDefinition> settings;
    const Settings* preferences = nullptr;
    Settings* editable_preferences = nullptr;
    std::vector<SettingDefinition> host_settings;
    Settings* key_preferences = nullptr;
    std::vector<SettingDefinition> host_keys;
    std::map<std::string, Shortcut, std::less<>> shortcuts;
    std::function<bool(std::string_view)> reserved_shortcut;
    std::size_t next_activation = 0;
    std::uint64_t next_package_revision = 0;
    ActionContext editor{editor_action_view, {}, {}};

    State(ViewLayout& layout, ActionRegistry& actions, std::function<void(std::string_view)> reveal)
        : layout(layout), actions(actions), on_reveal(std::move(reveal)) {}

    std::shared_ptr<const CollectionSnapshot> snapshot(std::string_view view) const;

    ActionContext action_context(std::string_view view, bool external = false) const {
        if (view == editor_action_view)
            return {editor.view, editor.scope, editor.item, editor.scope, editor.item};
        if (!external) {
            if (!layout.visible(view) || layout.view_collapsed(view)) return {};
            const auto area = layout.area(view);
            const auto group = layout.container(view);
            if (layout.selected_container(area) != group ||
                (!layout.stacked(group) && layout.selected(area) != view)) return {};
        }
        const auto current = snapshot(view);
        if (!current) return {};
        const auto active = providers.at(current->id).active;
        const auto scoped = active && active->source && !active->source->scope.empty();
        auto item = scoped && active->view_action_item ? active->view_action_item() : std::string{};
        return {std::string(view), scoped ? current->scope : std::string{}, std::move(item), editor.scope, editor.item};
    }

    bool matches(const Conditions& conditions, const ActionContext& target, const detail::ProviderValues* values) const {
        return std::all_of(conditions.begin(), conditions.end(), [&](const auto& condition) {
            const auto& [key, expected] = condition;
            if (key.compare(0, provider_prefix.size(), provider_prefix) == 0) {
                if (!values) return false;
                const auto found = values->find(std::string_view(key).substr(provider_prefix.size()));
                return found != values->end() && found->second == expected;
            }
            if (const auto* value = std::get_if<bool>(&expected)) {
                const bool current = key == "editor.hasDocument" ? !target.document_scope.empty() && !target.document_item.empty() :
                    key == "target.hasItem" ? !target.item.empty() : target.view == editor_action_view;
                return current == *value;
            }
            const auto& choice = std::get<std::string>(expected);
            if (preferences && preferences->find(key)) return preferences->value(key) == SettingValue{choice};
            const auto row = std::find_if(settings.begin(), settings.end(), [&](const auto& item) { return item.id == key; });
            return row != settings.end() && row->initial == SettingValue{choice};
        });
    }

    std::string shortcut(std::string_view id) const {
        const auto found = shortcuts.find(id);
        if (found == shortcuts.end() || !layout.container_available(found->second.package)) return {};
        const auto& definition = found->second.definition;
        const auto current = configured_shortcut(definition, key_preferences);
        if (!valid_contributed_shortcut(current.chord) || (reserved_shortcut && reserved_shortcut(current.chord))) return {};
        const auto duplicate = std::any_of(shortcuts.begin(), shortcuts.end(), [&](const auto& entry) {
            if (entry.first == id || !layout.container_available(entry.second.package) ||
                    !shortcut_contexts_overlap(definition, entry.second.definition)) return false;
            const auto other = configured_shortcut(entry.second.definition, key_preferences);
            return other.chord == current.chord && (!current.overridden || other.overridden);
        });
        return duplicate ? std::string{} : std::string(current.chord);
    }

    ActionRegistry::Shortcut shortcut_label(std::string id) {
        return [owner = weak_from_this(), id = std::move(id)] {
            const auto state = owner.lock();
            return state ? state->shortcut(id) : std::string{};
        };
    }

    ActionStatus command_status(const ContextCommand& command, const ActionContext& context,
            const ActionContext& current, const ActionRegistry::Availability& status) const {
        const bool in_editor = context.view == editor_action_view;
        const detail::ProviderValues* values = nullptr;
        const auto found = providers.find(command.view);
        const auto active = found == providers.end() ? std::shared_ptr<Activation>{} : found->second.active;
        if (active && active->context) {
            if (in_editor) snapshot(command.view);
            values = &active->context();
        }
        if (current.view.empty() || !matches(command.when, current, values)) return ActionStatus{false, false};
        if (current != context) return ActionStatus{true, false, false, rmlui_visual::message("The action target changed. Reopen the menu.")};
        if (blocked) return ActionStatus{true, false, false, rmlui_visual::message("Finish the current dialog first.")};
        if (in_editor && (context.scope.empty() || context.item.empty()))
            return ActionStatus{true, false, false, rmlui_visual::message("Open a document to use this action.")};
        if (!in_editor && context.scope.empty() && providers.at(command.view).live())
            return ActionStatus{true, false, false, rmlui_visual::message("This view has no active data.")};
        if (!matches(command.enablement, current, values))
            return ActionStatus{true, false, false, command.disabled_reason};
        return status ? status(context) : ActionStatus{};
    }

    void bind(const ExtensionInfo& info, const ContextCommand& command, ActionRegistry& registry) {
        const auto active_provider = [view = command.view](const State& state) {
            const auto entry = state.providers.find(view);
            return entry == state.providers.end() ? std::shared_ptr<Activation>{} : entry->second.active;
        };
        const auto owner = weak_from_this();
        ActionRegistry::Handler invoke;
        ActionRegistry::Availability status;
        if (command.native) {
            invoke = [owner, active_provider, id = command.handler](const ActionContext& target) {
                if (const auto state = owner.lock())
                    if (const auto active = active_provider(*state))
                        active->native_actions.at(id).invoke(active->source_target(target));
            };
            status = [owner, active_provider, id = command.handler](const ActionContext& target) {
                if (const auto state = owner.lock())
                    if (const auto active = active_provider(*state))
                        return active->native_actions.at(id).status(active->source_target(target));
                return ActionStatus{false, false};
            };
        } else {
            const auto& host = host_actions.at(command.handler);
            invoke = host.invoke;
            status = host.status;
        }
        std::vector<ActionPlacement> placements;
        if (command.palette) placements.push_back({"palette", 3, 1});
        if (command.editor) placements.push_back({editor_title_actions, 0, 0});
        if (!command.view.empty()) placements.push_back({view_title_actions, 0, 0});
        registry.add_contextual({command.id, command.title, info.title, {}, {}, std::move(placements)}, std::move(invoke),
            [owner, package = info.id, command, status = std::move(status)](const ActionContext& context) {
                const auto state = owner.lock();
                const bool in_editor = context.view == editor_action_view;
                if (!state || !state->layout.container_available(package) || context.view.empty() ||
                    (in_editor ? !command.editor : context.view != command.view)) return ActionStatus{false, false};
                return state->command_status(command, context, state->action_context(context.view), status);
            }, shortcut_label(command.id));
    }

    std::shared_ptr<Activation> activate(const Provider& entry, const ExtensionInfo& info, ActionRegistry& registry,
            const std::vector<ContextCommand>& contextual) {
        const auto& view = entry.initial->id;
        auto active = std::make_shared<Activation>();
        LiveCollection collection;
        if (entry.native) {
            const auto& binding = native_bindings.at(info.id);
            auto native = detail::activate_native_provider(binding.binary, info.id, binding.source_id,
                binding.source, entry.native->keys);
            active->context = std::move(native.context);
            active->native_actions = std::move(native.actions);
            collection = std::move(native.view);
            for (const auto& command : contextual)
                if (command.native && command.view == view && !active->native_actions.count(command.handler))
                    throw std::runtime_error("Native provider does not supply action " + command.handler);
        } else {
            collection = factories.at(entry.binding)();
        }
        if (!collection.read) throw std::runtime_error("A live extension provider needs a snapshot callback");
        active->read = std::move(collection.read);
        active->view_action_item = std::move(collection.view_action_item);
        active->scope = std::to_string(++next_activation) + "/";
        int order = 0;
        for (auto& action : collection.row_actions) {
            if (!valid_id(action.id, false)) throw std::runtime_error("Invalid live row action ID " + action.id);
            const auto id = view + "." + action.id;
            registry.add_contextual({id, std::move(action.title), info.title, {}, {}, {{row_surface(view), 0, order++}}},
                std::move(action.invoke), [view, status = std::move(action.status)](const ActionContext& context) {
                    if (context.view != view || context.item.empty() || context.scope.empty())
                        return ActionStatus{false, false};
                    return status ? status(context) : ActionStatus{};
                });
            active->commands.push_back(id);
        }
        return active;
    }

    void deactivate(Provider& entry) {
        if (!entry.active) return;
        for (const auto& id : entry.active->commands) actions.remove(id);
        entry.active.reset();
    }

    struct Staged {
        ViewLayout layout;
        ActionRegistry actions;
        decltype(State::providers) providers;
        decltype(State::shortcuts) shortcuts;
        decltype(State::bindings) bindings;
        std::vector<SettingDefinition> settings;
        std::optional<Settings> preferences, key_preferences;

        explicit Staged(const State& state)
            : layout(state.layout), actions(state.actions), providers(state.providers), shortcuts(state.shortcuts),
              bindings(state.bindings) {}

        void remove(std::string_view id) {
            const auto found = bindings.find(id);
            if (found == bindings.end()) return;
            for (const auto& action : found->second.reveals) actions.remove(action.id);
            for (const auto& command : found->second.contextual) actions.remove(command.id);
            bindings.erase(found);
            for (auto at = providers.begin(); at != providers.end();) {
                if (at->second.owner != id) { ++at; continue; }
                if (const auto& active = at->second.active)
                    for (const auto& action : active->commands) actions.remove(action);
                at = providers.erase(at);
            }
            for (auto at = shortcuts.begin(); at != shortcuts.end();)
                if (at->second.package == id) at = shortcuts.erase(at);
                else ++at;
            if (!layout.remove_container(id)) throw std::runtime_error("Could not withdraw the extension views");
        }
    };

    void add_reveal(const ExtensionInfo& info, const RevealCommand& command, ActionRegistry& registry) {
        const auto owner = weak_from_this();
        const auto available = [owner, view = command.view] {
            const auto state = owner.lock();
            const bool enabled = state && state->layout.view_available(view);
            return ActionStatus{enabled, enabled && !state->blocked, false,
                enabled && state->blocked ? rmlui_visual::message("Finish the current dialog first.") : ""};
        };
        registry.add({command.id, command.title, info.title, {}, {}, {{"palette", 3, 0}}},
            [owner, view = command.view] {
                if (const auto state = owner.lock(); state && !state->blocked && state->layout.view_available(view)) {
                    state->layout.reveal(view);
                    if (state->on_reveal) state->on_reveal(view);
                }
            }, available, shortcut_label(command.id));
    }

    void check_capabilities(const Package& package) const {
        const auto& info = package.info;
        if (info.area != panel && !sidebars.count(info.area))
            throw std::runtime_error("The host does not provide the declared extension sidebar");
        for (const auto& view : package.views) {
            if (view.native) {
                const auto binding = native_bindings.find(info.id);
                if (binding == native_bindings.end())
                    throw std::runtime_error("The host has not authorized a native provider for " + info.id);
                if (binding->second.source_id != view.native->source)
                    throw std::runtime_error("Host does not provide native provider source " + view.native->source);
            } else if (!view.provider.empty() && !factories.count(view.provider)) {
                throw std::runtime_error("Host does not provide " + view.provider);
            }
        }
        for (const auto& command : package.contextual)
            if (!command.native && !host_actions.count(command.handler))
                throw std::runtime_error("Host does not provide action " + command.handler);
    }

    const ExtensionInfo* check_update(const ExtensionInfo& candidate, bool unchanged) const {
        const auto installed = std::find_if(packages.begin(), packages.end(), [&](const auto& info) {
            return info.id == candidate.id && info.error.empty() && info.present;
        });
        if (installed == packages.end()) return nullptr;
        if (!unchanged && !installed->version.empty() &&
                (candidate.version.empty() || package_version(candidate.version) <= package_version(installed->version)))
            throw std::runtime_error("Choose a newer extension version or use Roll Back");
        return &*installed;
    }

    ExtensionPreview inspect(Package&& package, bool details) const {
        ExtensionPreview preview;
        const auto append = [](std::string& names, const std::string& name) {
            if (!names.empty()) names += ", ";
            names += name;
        };
        const auto shortcut = [&](const auto& command) {
            if (!details) return;
            const auto key = package.shortcuts.find(command.id);
            if (key != package.shortcuts.end()) preview.commands += " [" + key->second + "]";
        };
        if (package.info.error.empty()) {
            try {
                check_capabilities(package);
                const auto record = records.find(package.info.id);
                const auto existing = std::find_if(packages.begin(), packages.end(), [&](const auto& info) {
                    return info.id == package.info.id;
                });
                preview.current = record != records.end() && record->second.current == package.record.current &&
                    bindings.count(package.info.id) && (existing == packages.end() || existing->error.empty());
                if (const auto* installed = check_update(package.info, preview.current))
                    preview.installed_version = installed->version;
                for (const auto& view : package.views) {
                    append(preview.views, view.initial.label);
                    if (details && !view.provider.empty()) preview.views += " (" + view.provider + ")";
                    if (details && view.native) preview.views += " (native: " + view.native->source + ")";
                }
                for (const auto& command : package.commands) {
                    append(preview.commands, command.title);
                    if (details) preview.commands += " (show " + command.view + ")";
                    shortcut(command);
                }
                for (const auto& command : package.contextual) {
                    append(preview.commands, command.title);
                    if (details) preview.commands += " (" + command.handler + ")";
                    shortcut(command);
                }
                for (const auto& setting : package.settings) append(preview.settings, setting.title);
                preview.baseline_ = next_package_revision;
                if (!preview.current) preview.bytes_ = std::move(*package.record.current);
            } catch (const std::exception& error) { package.info.error = error.what(); }
        }
        preview.info = std::move(package.info);
        return preview;
    }

    void contribute(Staged& staged, Package& package) {
        const auto& info = package.info;
        check_capabilities(package);
        if (staged.bindings.size() >= max_packages) throw std::runtime_error("The workbench already has 32 UI extensions");
        const bool enabled = !disabled.count(info.id);
        staged.layout.add_container(info.id, info.area, info.title, {true, true}, package.stacked);
        for (auto& view : package.views) {
            const auto id = view.initial.id;
            std::vector<std::string> destinations;
            for (auto area : view.sidebars)
                if (const auto host = sidebars.find(area); host != sidebars.end()) destinations.push_back(host->second);
            staged.layout.add_view({id, info.area, true, view.initial.label, std::move(destinations)}, info.id);
            Provider provider{info.id, std::move(view.provider),
                std::make_shared<const CollectionSnapshot>(std::move(view.initial)), std::move(view.native)};
            if (enabled && provider.live())
                provider.active = activate(provider, info, staged.actions, package.contextual);
            staged.providers.emplace(id, std::move(provider));
        }
        staged.layout.set_container_available(info.id, enabled);
        const auto key = [&](const auto& command, std::vector<std::string> views, std::string category) {
            const auto found = package.shortcuts.find(command.id);
            const auto initial = found == package.shortcuts.end() ? std::string{} : found->second;
            const auto setting = std::string(contributed_shortcut_prefix) + command.id;
            staged.shortcuts.emplace(command.id, Shortcut{info.id,
                {{setting, command.title, std::move(category), initial, {}, {}, initial}, std::move(views)}});
        };
        Bindings declared;
        for (const auto& command : package.commands) {
            key(command, {}, info.title);
            add_reveal(info, command, staged.actions);
        }
        declared.reveals = std::move(package.commands);
        for (const auto& command : package.contextual) {
            std::vector<std::string> views;
            auto category = info.title;
            if (command.editor) { views.emplace_back(editor_action_view); category += " · Editor"; }
            if (!command.view.empty()) {
                views.push_back(command.view);
                category += " · ";
                category += staged.layout.view_title(command.view);
            }
            key(command, std::move(views), std::move(category));
            bind(info, command, staged.actions);
            if (!enabled) staged.actions.remove(command.id);
        }
        declared.contextual = std::move(package.contextual);
        declared.settings = std::move(package.settings);
        staged.bindings.emplace(info.id, std::move(declared));
    }

    static Settings rebind(const Settings& current, std::vector<SettingDefinition> definitions) {
        Settings revised(std::move(definitions));
        for (auto scope : {SettingScope::User, SettingScope::Workspace, SettingScope::Session})
            if (!revised.restore(scope, current.serialize(scope)))
                throw std::runtime_error("The extension change is incompatible with a saved setting");
        return revised;
    }

    Staged prepare(Package& package) {
        Staged staged(*this);
        staged.remove(package.info.id);
        if (package.info.present) contribute(staged, package);
        if (!staged.layout.restore(layout.serialize()))
            throw std::runtime_error("Could not restore the extension layout");
        for (const auto& [id, entry] : staged.bindings)
            staged.settings.insert(staged.settings.end(), entry.settings.begin(), entry.settings.end());
        if (editable_preferences) {
            auto definitions = host_settings;
            definitions.insert(definitions.end(), staged.settings.begin(), staged.settings.end());
            staged.preferences = rebind(*preferences, std::move(definitions));
        }
        if (key_preferences) {
            auto definitions = host_keys;
            for (const auto& [id, shortcut] : staged.shortcuts) definitions.push_back(shortcut.definition.setting);
            staged.key_preferences = rebind(*key_preferences, std::move(definitions));
        }
        return staged;
    }

    void publish(Staged&& staged) noexcept {
        layout = std::move(staged.layout);
        actions = std::move(staged.actions);
        providers = std::move(staged.providers);
        shortcuts = std::move(staged.shortcuts);
        bindings = std::move(staged.bindings);
        settings = std::move(staged.settings);
        if (staged.preferences) *editable_preferences = std::move(*staged.preferences);
        if (staged.key_preferences) *key_preferences = std::move(*staged.key_preferences);
    }

    void commit(Package package) {
        describe_previous(package);
        auto staged = prepare(package);
        const auto& id = package.info.id;
        auto manifest = detail::extension_record_directory(directory) / (id + ".json");
        const auto expected = package.record.disk;
        package.record.disk = serialize_record(package.record);
        package.info.manifest = manifest;
        package.info.revision = next_package_revision + 1;
        auto next_records = records;
        auto next_packages = packages;
        next_packages.erase(std::remove_if(next_packages.begin(), next_packages.end(),
            [&](const auto& item) { return item.id == id; }), next_packages.end());
        next_packages.push_back(package.info);
        next_records.insert_or_assign(id, std::move(package.record));
        detail::replace_extension_record(manifest, expected, *next_records.at(id).disk);
        publish(std::move(staged));
        records = std::move(next_records);
        packages = std::move(next_packages);
        ++next_package_revision;
    }

    bool can_manage() const { return scanned && !directory.empty() && !blocked && !changing; }

    template<class Change>
    ExtensionChange apply(Change operation) {
        if (!can_manage()) return {rmlui_visual::message("The local UI extension directory is unavailable or the workbench is busy")};
        changing = true;
        struct Reset {
            bool& flag;
            ~Reset() { flag = false; }
        } reset{changing};
        try { operation(); }
        catch (const std::exception& error) { return {error.what()}; }
        return {};
    }

    bool enable(const ExtensionInfo& info, bool enabled) {
        if (enabled == layout.container_available(info.id)) return true;
        const auto& contributed = bindings.at(info.id).contextual;
        if (enabled) {
            auto registry = actions;
            std::vector<std::pair<Provider*, std::shared_ptr<Activation>>> staging;
            for (auto& [view, entry] : providers)
                if (entry.owner == info.id && entry.live())
                    staging.emplace_back(&entry, activate(entry, info, registry, contributed));
            for (const auto& command : contributed) bind(info, command, registry);
            actions = std::move(registry);
            for (auto& [entry, active] : staging) entry->active = std::move(active);
        } else {
            for (auto& [view, entry] : providers)
                if (entry.owner == info.id) deactivate(entry);
            for (const auto& command : contributed) actions.remove(command.id);
        }
        return layout.set_container_available(info.id, enabled);
    }
};

Extensions::Extensions(ViewLayout& layout, ActionRegistry& actions,
        std::function<void(std::string_view)> on_reveal)
    : state_(std::make_shared<State>(layout, actions, std::move(on_reveal))) {}

Extensions::~Extensions() {
    auto& state = *state_;
    for (auto& [view, entry] : state.providers) state.deactivate(entry);
    for (const auto& [id, binding] : state.bindings) {
        for (const auto& command : binding.reveals) state.actions.remove(command.id);
        for (const auto& command : binding.contextual) state.actions.remove(command.id);
        state.layout.set_container_available(id, false);
    }
}

void Extensions::register_provider(std::string id, LiveCollectionFactory activate) {
    auto& state = *state_;
    if (state.scanned) throw std::logic_error("Register UI extension providers before discovery");
    if (!valid_id(id, true) || !activate || !state.factories.emplace(id, std::move(activate)).second)
        throw std::invalid_argument("Invalid or duplicate UI extension provider " + id);
}

void Extensions::register_native_provider(std::string package, std::filesystem::path binary,
        std::string source_id, NativeProviderSource source) {
    auto& state = *state_;
    if (state.scanned) throw std::logic_error("Authorize native UI providers before discovery");
    if (!valid_id(package, true) || !valid_id(source_id, true) || !binary.is_absolute() || !source.read || !source.open ||
            !state.native_bindings.emplace(package, State::NativeBinding{
                std::move(binary), std::move(source_id), std::move(source)}).second)
        throw std::invalid_argument("Invalid or duplicate native UI provider " + package);
}

void Extensions::register_action(std::string id, ActionRegistry::Handler invoke, ActionRegistry::Availability status) {
    auto& state = *state_;
    if (state.scanned) throw std::logic_error("Register UI extension actions before discovery");
    if (!valid_id(id, true) || !invoke ||
        !state.host_actions.emplace(id, State::HostAction{std::move(invoke), std::move(status)}).second)
        throw std::invalid_argument("Invalid or duplicate UI extension action " + id);
}

void Extensions::register_sidebar(ViewArea area, std::string container) {
    auto& state = *state_;
    if (state.scanned) throw std::logic_error("Register UI extension destinations before discovery");
    if (area != ViewArea::PrimarySideBar && area != ViewArea::SecondarySideBar)
        throw std::invalid_argument("An extension sidebar destination needs a sidebar area");
    const auto containers = state.layout.containers(area);
    if (std::find(containers.begin(), containers.end(), container) == containers.end() ||
            !state.sidebars.emplace(area, std::move(container)).second)
        throw std::invalid_argument("Unknown or duplicate extension sidebar destination");
}

void Extensions::discover(const std::filesystem::path& directory) {
    auto& state = *state_;
    if (state.scanned) throw std::logic_error("UI extension discovery has already run");
    state.scanned = true;
    if (directory.empty()) return;
    std::vector<Package> legacy, managed;
    try {
        legacy = scan_directory(directory);
        managed = scan_managed(directory);
        state.directory = directory;
    } catch (const std::exception& error) {
        ExtensionInfo diagnostic{directory, {}, {}, error.what()};
        diagnostic.revision = ++state.next_package_revision;
        state.packages.push_back(std::move(diagnostic));
        return;
    }
    const auto admit = [&](Package& package) {
        if (package.info.present && package.info.error.empty()) {
            try { state.publish(state.prepare(package)); }
            catch (const std::exception& error) { package.info.error = error.what(); }
        }
        package.info.revision = ++state.next_package_revision;
        state.packages.push_back(package.info);
    };
    for (auto& package : managed) {
        admit(package);
        state.records.emplace(package.info.id, std::move(package.record));
    }

    std::map<std::string, std::size_t, std::less<>> counts;
    for (const auto& package : legacy)
        if (package.info.error.empty()) ++counts[package.info.id];
    for (auto& package : legacy) {
        const auto& id = package.info.id;
        if (state.records.count(id)) continue;
        if (package.info.error.empty() && counts[id] != 1)
            package.info.error = rmlui_visual::message("Multiple packages declare this extension ID");
        admit(package);
        if (counts[id] == 1 && package.record.current)
            state.records.emplace(id, std::move(package.record));
    }
}

bool Extensions::can_manage() const { return state_->can_manage(); }

std::uint64_t Extensions::revision() const { return state_->next_package_revision; }

std::vector<ExtensionPreview> Extensions::inspect_catalog(const std::filesystem::path& directory) const {
    std::vector<ExtensionPreview> result;
    std::vector<Package> packages;
    try {
        if (!directory.is_absolute() || !std::filesystem::is_directory(std::filesystem::symlink_status(directory)))
            throw std::runtime_error("Expected an absolute UI extension catalog directory");
        packages = scan_directory(directory);
    } catch (const std::exception& error) {
        result.emplace_back().info = {directory, {}, {}, error.what()};
        return result;
    }
    result.reserve(packages.size());
    for (auto& package : packages) result.push_back(state_->inspect(std::move(package), false));
    return result;
}

ExtensionPreview Extensions::inspect_manifest(const std::filesystem::path& manifest) const {
    try {
        if (!manifest.is_absolute() || !manifest_path(manifest) ||
                !std::filesystem::is_directory(std::filesystem::symlink_status(manifest.parent_path())))
            throw std::runtime_error("Choose a local .rvis.json manifest");
        return state_->inspect(read_package(manifest), true);
    } catch (const std::exception& error) {
        ExtensionPreview preview;
        preview.info = {manifest, {}, {}, error.what()};
        return preview;
    }
}

ExtensionChange Extensions::install_preview(const ExtensionPreview& preview) {
    return install_manifest(preview.info.manifest, &preview);
}

ExtensionChange Extensions::install(const std::filesystem::path& manifest) {
    return install_manifest(manifest, nullptr);
}

ExtensionChange Extensions::install_manifest(const std::filesystem::path& manifest, const ExtensionPreview* preview) {
    auto& state = *state_;
    return state.apply([&] {
        if (!manifest.is_absolute() || !manifest_path(manifest))
            throw std::runtime_error("Choose a local .rvis.json manifest");
        if (preview && (preview->bytes_.empty() || preview->baseline_ != revision() ||
                !std::filesystem::is_directory(std::filesystem::symlink_status(manifest.parent_path()))))
            throw std::runtime_error(rmlui_visual::message("The selected UI extension changed. Choose it again."));
        auto bytes = detail::read_extension_file(manifest, detail::manifest_limit);
        if (preview && bytes != preview->bytes_)
            throw std::runtime_error(rmlui_visual::message("The selected UI extension changed. Choose it again."));
        Package package;
        parse_package(package, bytes);
        const auto previous = state.records.find(package.info.id);
        if (previous != state.records.end()) {
            const auto& record = previous->second;
            package.record = record;
            const auto same_bytes = record.current == bytes;
            const auto existing = std::find_if(state.packages.begin(), state.packages.end(), [&](const auto& info) {
                return info.id == package.info.id;
            });
            if (same_bytes && record.disk && state.bindings.count(package.info.id) &&
                    (existing == state.packages.end() || existing->error.empty())) {
                const auto current = detail::extension_record_directory(state.directory) / (package.info.id + ".json");
                if (detail::read_extension_record(current) != record.disk)
                    throw std::runtime_error("This extension changed in another workbench. Reopen before updating it.");
                return;
            }
            state.check_update(package.info, same_bytes);
            if (!same_bytes && record.current) package.record.previous = record.current;
        }
        package.record.current = std::move(bytes);
        state.commit(std::move(package));
    });
}

ExtensionChange Extensions::remove(std::string_view id) {
    auto& state = *state_;
    return state.apply([&] {
        const auto found = state.records.find(id);
        if (found == state.records.end() || !found->second.current)
            throw std::runtime_error("The extension is already absent");
        Package package;
        const auto info = std::find_if(state.packages.begin(), state.packages.end(),
            [&](const auto& item) { return item.id == id; });
        package.info = *info;
        package.info.present = false;
        package.info.error.clear();
        package.record.previous = found->second.current;
        package.record.disk = found->second.disk;
        state.commit(std::move(package));
    });
}

ExtensionChange Extensions::rollback(std::string_view id) {
    auto& state = *state_;
    return state.apply([&] {
        const auto found = state.records.find(id);
        if (found == state.records.end() || !found->second.previous)
            throw std::runtime_error("There is no previous extension version to restore");
        Package package;
        parse_package(package, *found->second.previous);
        if (package.info.id != id) throw std::runtime_error("The previous manifest has a different extension ID");
        package.record = {found->second.previous, found->second.current, found->second.disk};
        state.commit(std::move(package));
    });
}

std::vector<ExtensionInfo> Extensions::installed() const {
    auto packages = state_->packages;
    for (auto& package : packages) {
        package.enabled = package.present && package.error.empty() && state_->layout.container_available(package.id);
        const auto record = state_->records.find(package.id);
        package.can_remove = record != state_->records.end() && record->second.current.has_value();
    }
    return packages;
}

ExtensionContributions Extensions::contributions(std::string_view id, std::string_view view) const {
    ExtensionContributions result;
    const auto& state = *state_;
    const auto binding = state.bindings.find(id);
    if (binding == state.bindings.end() || !state.layout.container_available(id)) return result;
    for (const auto& [key, provider] : state.providers) {
        if (provider.owner != id || !state.layout.view_available(key)) continue;
        result.views.push_back({key, provider.initial->label, provider.binding});
    }
    if (view != editor_action_view && std::none_of(result.views.begin(), result.views.end(),
            [&](const auto& entry) { return entry.id == view; })) return result;
    result.context = state.action_context(view, true);
    for (const auto& command : binding->second.reveals) {
        auto status = state.actions.status(command.id);
        if (status.visible) result.commands.push_back({command.id, command.title, command.view, {}, std::move(status)});
    }
    for (const auto& command : binding->second.contextual) {
        // Only host handlers have equivalents in an alternate presentation.
        if (command.native || (view == editor_action_view ? !command.editor : command.view != view)) continue;
        auto status = state.command_status(command, result.context, result.context, state.host_actions.at(command.handler).status);
        if (status.visible) result.commands.push_back({command.id, command.title, {}, command.handler, std::move(status)});
    }
    return result;
}

std::vector<ActivityDestination> Extensions::activity_destinations() const {
    std::vector<ActivityDestination> destinations;
    for (const auto& info : state_->packages)
        if (info.present && info.error.empty() && (!info.activity_glyph.empty() || !info.activity_icon.empty()))
            destinations.push_back({info.id, info.activity_icon.empty() ? info.activity_glyph : "$(" + info.activity_icon + ")",
                {}, info.activity_group});
    return destinations;
}

std::optional<ViewArea> Extensions::sidebar_area(std::string_view container) const {
    const auto found = std::find_if(state_->packages.begin(), state_->packages.end(), [&](const auto& info) {
        return info.id == container && info.present && info.error.empty() && info.area != panel;
    });
    return found == state_->packages.end() ? std::nullopt : state_->layout.container_area(container);
}

const std::vector<SettingDefinition>& Extensions::setting_definitions() const { return state_->settings; }

void Extensions::use_settings(Settings& settings) {
    auto& state = *state_;
    std::vector<SettingDefinition> host;
    for (const auto& definition : settings.definitions()) {
        const auto owned = std::any_of(state.settings.begin(), state.settings.end(),
            [&](const auto& package) { return package.id == definition.id; });
        if (!owned) host.push_back(definition);
    }
    state.host_settings = std::move(host);
    state.preferences = &settings;
    state.editable_preferences = &settings;
}

void Extensions::use_settings(const Settings& settings) {
    state_->preferences = &settings;
    state_->editable_preferences = nullptr;
}

void Extensions::use_shortcuts(Settings& keys) {
    auto& state = *state_;
    std::vector<SettingDefinition> host;
    for (const auto& row : keys.definitions())
        if (row.id.compare(0, contributed_shortcut_prefix.size(), contributed_shortcut_prefix) != 0) host.push_back(row);
    auto definitions = host;
    for (const auto& [id, shortcut] : state.shortcuts) definitions.push_back(shortcut.definition.setting);
    keys = State::rebind(keys, std::move(definitions));
    state.host_keys = std::move(host);
    state.key_preferences = &keys;
}

std::vector<ShortcutDefinition> Extensions::shortcut_definitions() const {
    std::vector<ShortcutDefinition> result;
    for (const auto& [id, entry] : state_->shortcuts) {
        auto& row = result.emplace_back(entry.definition);
        row.active = state_->layout.container_available(entry.package);
    }
    return result;
}

std::string Extensions::bound_shortcut(std::string_view id) const {
    if (id.substr(0, contributed_shortcut_prefix.size()) != contributed_shortcut_prefix) return {};
    return state_->shortcut(id.substr(contributed_shortcut_prefix.size()));
}

void Extensions::reserve_shortcuts(std::function<bool(std::string_view)> reserved) {
    state_->reserved_shortcut = std::move(reserved);
}

bool Extensions::has_shortcuts() const {
    return std::any_of(state_->shortcuts.begin(), state_->shortcuts.end(), [&](const auto& row) {
        return !configured_shortcut(row.second.definition, state_->key_preferences).chord.empty();
    });
}

bool Extensions::invoke_shortcut(std::string_view key, std::string_view view) const {
    if (key.empty() || state_->blocked) return false;
    for (const auto& [id, binding] : state_->shortcuts) {
        const auto& views = binding.definition.views;
        if (!views.empty() && std::find(views.begin(), views.end(), view) == views.end()) continue;
        if (configured_shortcut(binding.definition, state_->key_preferences).chord == key && state_->shortcut(id) == key &&
                state_->actions.invoke(id, state_->action_context(view), ActionTrigger::Shortcut)) return true;
    }
    return false;
}

void Extensions::restore_disabled(const std::vector<std::string>& ids) {
    auto& state = *state_;
    std::set<std::string, std::less<>> disabled;
    for (const auto& id : ids) if (valid_id(id, true)) disabled.insert(id);
    state.disabled = std::move(disabled);
    for (auto& package : state.packages) if (package.present && (package.error.empty() || state.bindings.count(package.id))) {
        const bool enabled = !state.disabled.count(package.id);
        const bool changed = state.layout.container_available(package.id) != enabled;
        const std::string previous_error = package.error;
        try {
            if (state.enable(package, enabled)) {
                package.error.clear();
                if (changed || !previous_error.empty()) package.revision = ++state.next_package_revision;
            }
        } catch (const std::exception& error) {
            state.disabled.insert(package.id);
            package.error = error.what();
            package.revision = ++state.next_package_revision;
        }
    }
}

const std::set<std::string, std::less<>>& Extensions::disabled_ids() const { return state_->disabled; }

bool Extensions::set_enabled(std::string_view id, bool enabled) {
    auto& state = *state_;
    const auto package = std::find_if(state.packages.begin(), state.packages.end(), [&](const auto& info) {
        return info.present && (info.error.empty() || state.bindings.count(info.id)) && info.id == id;
    });
    if (package == state.packages.end() || state.blocked || state.changing) return false;
    try {
        const bool changed = state.layout.container_available(id) != enabled;
        const std::string previous_error = package->error;
        if (!state.enable(*package, enabled)) return false;
        package->error.clear();
        if (enabled) state.disabled.erase(package->id);
        else state.disabled.insert(package->id);
        if (changed || !previous_error.empty()) package->revision = ++state.next_package_revision;
        return true;
    } catch (const std::exception& error) {
        package->error = error.what();
        package->revision = ++state.next_package_revision;
        return false;
    }
}

void Extensions::set_blocked(bool blocked) { state_->blocked = blocked; }

void Extensions::set_editor_target(std::string scope, std::string item) {
    state_->editor.scope = std::move(scope);
    state_->editor.item = std::move(item);
}

ActionContext Extensions::action_context(std::string_view view) const { return state_->action_context(view); }

bool Extensions::has_view(std::string_view view) const {
    return state_->providers.find(view) != state_->providers.end() && state_->layout.view_available(view);
}

const CollectionSnapshot* Extensions::collection(std::string_view view) const {
    return collection_snapshot(view).get();
}

std::shared_ptr<const CollectionSnapshot> Extensions::collection_snapshot(std::string_view view) const {
    return state_->snapshot(view);
}

std::shared_ptr<const CollectionSnapshot> Extensions::State::snapshot(std::string_view view) const {
    const auto found = providers.find(view);
    if (found == providers.end() || !layout.view_available(view)) return {};
    const std::string view_id = found->first;
    const auto active = found->second.active;
    if (!active) return found->second.initial;
    const auto source = active->read();
    const auto refreshed = providers.find(view_id);
    if (refreshed == providers.end() || !layout.view_available(view_id) || refreshed->second.active != active) return {};
    const auto& entry = refreshed->second;
    if (!source) {
        active->source.reset();
        active->rendered.reset();
        return entry.initial;
    }
    if (active->source != source) {
        auto snapshot = std::make_shared<CollectionSnapshot>(*source);
        snapshot->id = refreshed->first;
        snapshot->label = entry.initial->label;
        if (snapshot->state == CollectionState::Empty && snapshot->message.empty())
            snapshot->message = entry.initial->message;
        snapshot->scope = active->scope + source->scope;
        snapshot->row_actions = !active->commands.empty() && !source->scope.empty();
        active->rendered = std::move(snapshot);
        active->source = source;
    }
    return active->rendered;
}

std::optional<ExtensionRowContext> Extensions::capture_row(std::string_view view, const CollectionInteraction& input) const {
    if (state_->blocked || input.action != CollectionAction::ShowActions) return {};
    const auto snapshot = collection_snapshot(view);
    if (!snapshot || !snapshot->row_actions || input.scope != snapshot->scope) return {};
    const auto row = std::find_if(snapshot->rows.begin(), snapshot->rows.end(), [&](const auto& item) { return item.id == input.row; });
    if (row == snapshot->rows.end()) return {};
    const auto& active = state_->providers.find(view)->second.active;
    ExtensionRowContext context;
    context.target_ = {std::string(view), active->source->scope, row->id};
    context.scope_ = snapshot->scope;
    context.title_ = row->title;
    context.activation_ = active;
    return context;
}

bool Extensions::current(const ExtensionRowContext& context) const {
    if (state_->blocked || context.activation_.expired()) return false;
    const auto snapshot = collection_snapshot(context.target_.view);
    if (!snapshot || !snapshot->row_actions || snapshot->scope != context.scope_) return false;
    const auto& active = state_->providers.find(context.target_.view)->second.active;
    return context.activation_.lock() == active && std::any_of(snapshot->rows.begin(), snapshot->rows.end(),
        [&](const auto& item) { return item.id == context.target_.item; });
}

std::vector<ActionPresentation> Extensions::row_actions(const ExtensionRowContext& context) const {
    return current(context) ? state_->actions.actions_at(row_surface(context.target_.view), context.target_)
        : std::vector<ActionPresentation>{};
}

bool Extensions::invoke_row(std::string_view id, const ExtensionRowContext& context) const {
    if (!current(context)) return false;
    const auto& commands = state_->providers.find(context.target_.view)->second.active->commands;
    return std::find(commands.begin(), commands.end(), id) != commands.end() &&
        state_->actions.invoke(id, context.target_, ActionTrigger::Menu);
}

}
