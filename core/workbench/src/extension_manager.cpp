#include <rmlui_visual/extension_manager.hpp>

#include <algorithm>
#include <map>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto stale_package = "The selected UI extension changed. Choose it again.";
constexpr auto change_failed = "The UI extension could not be changed.";

std::string package_title(const ExtensionInfo& package) {
    if (!package.title.empty()) return package.title;
    const auto name = package.manifest.filename().u8string();
    return name.empty() ? package.manifest.u8string() : name;
}

std::string_view completed(ExtensionManager::Operation operation) {
    using Operation = ExtensionManager::Operation;
    switch (operation) {
    case Operation::Install: return "Installed";
    case Operation::Update: return "Updated";
    case Operation::Enable: return "Enabled";
    case Operation::Disable: return "Disabled";
    case Operation::Rollback: return "Rolled back";
    case Operation::Remove: return "Removed";
    }
    return {};
}

}

bool ExtensionManager::Entry::supports(Operation operation) const {
    const auto& info = preview.info;
    if (!source.empty()) {
        if (!info.error.empty() || preview.current) return false;
        return operation == (preview.installed_version ? Operation::Update : Operation::Install);
    }
    if (operation == Operation::Remove) return info.can_remove;
    if (operation == Operation::Rollback) return info.can_rollback;
    return info.present && info.error.empty() && operation == (info.enabled ? Operation::Disable : Operation::Enable);
}

bool ExtensionManager::Entry::matches(Section section) const {
    if (section == Section::Updates) return supports(Operation::Update);
    return source.empty() == (section == Section::Installed);
}

std::string ExtensionManager::Entry::summary(const Translate& translate) const {
    const auto text = [&](std::string_view label) { return translate ? translate(label) : std::string(label); };
    const auto version = [&](const std::string& value) { return value.empty() ? text("Unversioned") : value; };
    const auto& info = preview.info;
    if (!source.empty()) {
        auto result = text(source) + " · ";
        if (!info.error.empty()) result += text("Unavailable");
        else if (preview.current) result += text("Up to date");
        else if (preview.installed_version)
            result += text("Installed") + " " + version(*preview.installed_version) + " · " + text("Update");
        else result += text("Install");
        return result + " " + version(info.version);
    }
    std::string result = info.present ? text("Version") + " " + version(info.version) : text("Removed");
    if (info.rollback_version) result += " · " + text("Roll Back") + " " + version(*info.rollback_version);
    if (!info.error.empty()) result += " · " + text("Unavailable");
    else if (info.present) result += " · " + text(info.enabled ? "Enabled" : "Disabled");
    return result;
}

void ExtensionManager::set_catalogs(std::vector<Catalog> catalogs) {
    catalogs_ = std::move(catalogs);
    section_.reset();
    refresh();
}

const std::vector<ExtensionManager::Entry>& ExtensionManager::entries(const Extensions& extensions) {
    if (!dirty_ && session_ == &extensions && revision_ == extensions.revision()) return entries_;
    session_ = &extensions;
    revision_ = extensions.revision();
    dirty_ = false;
    const auto scope = std::to_string(++generation_) + "/";
    entries_.clear();
    auto installed = extensions.installed();
    entries_.reserve(installed.size());
    for (auto& info : installed) {
        auto& entry = entries_.emplace_back();
        entry.key = "installed/" + scope + std::to_string(info.revision);
        entry.preview.info = std::move(info);
    }
    for (const auto& catalog : catalogs_) {
        auto candidates = extensions.inspect_catalog(catalog.directory);
        entries_.reserve(entries_.size() + candidates.size());
        for (auto& preview : candidates) {
            auto& entry = entries_.emplace_back();
            entry.key = "catalog/" + scope + std::to_string(entries_.size());
            entry.source = catalog.label.empty() ? "Catalog" : catalog.label;
            entry.preview = std::move(preview);
        }
    }
    if (!section_) section_ = installed.empty() && !catalogs_.empty() ? Section::Discover : Section::Installed;
    return entries_;
}

const ExtensionManager::Entry* ExtensionManager::find(std::string_view key) const {
    const auto entry = std::find_if(entries_.begin(), entries_.end(), [&](const auto& item) { return item.key == key; });
    return entry == entries_.end() ? nullptr : &*entry;
}

bool ExtensionManager::queue(std::string_view key, Operation operation) {
    if (pending_ || dirty_) return false;
    const auto* entry = find(key);
    if (!entry || !entry->supports(operation)) return false;
    pending_ = Edit{operation, entry->key};
    return true;
}

void ExtensionManager::open(Workbench& workbench) {
    if (active_ || workbench.quick_pick_open()) return;
    active_ = true;
    refresh();
    browse();
    workbench.open_quick_pick({"Search UI extensions", "No UI extensions installed."});
    picker_session_ = workbench.quick_pick_session();
}

void ExtensionManager::close(Workbench& workbench) {
    if (active_ && picker_session_ && workbench.quick_pick_session() == picker_session_)
        workbench.close_quick_pick();
    active_ = false;
    picker_session_ = 0;
    selected_.clear();
    browse_query_.clear();
    error_.clear();
    feedback_ = {};
}

void ExtensionManager::browse() {
    selected_.clear();
    query_ = browse_query_;
}

float ExtensionManager::present(Workbench& workbench, const Rect& bounds, const Extensions& extensions,
        const Translate& translate) {
    if (!active_) return 0;
    if (!workbench.quick_pick_open() || workbench.quick_pick_session() != picker_session_) {
        close(workbench);
        return 0;
    }
    const auto text = [&](std::string_view label) { return translate ? translate(label) : std::string(label); };
    const auto& inventory = entries(extensions);
    const auto* selected = selected_.empty() ? nullptr : find(selected_);
    if (!selected && !selected_.empty()) {
        browse();
        error_ = stale_package;
    }
    const bool manageable = extensions.can_manage() && !pending_;
    header_ = {};
    header_.search = !selected;
    if (!catalogs_.empty() && !selected) {
        const auto updates = std::count_if(inventory.begin(), inventory.end(), [](const auto& entry) {
            return entry.matches(Section::Updates);
        });
        header_.controls = {{":installed", text("Installed"), 0, section_ == Section::Installed},
            {":discover", text("Discover"), 0, section_ == Section::Discover},
            {":updates", text("Updates") + " (" + std::to_string(updates) + ")", 0, section_ == Section::Updates},
            {":refresh", text("Refresh")}};
    }
    if (manageable) header_.controls.push_back({":install", text("Install or update UI extension..."), 1});
    header_.controls.push_back({":close", text("Close"), 1});
    prompt_ = text(selected ? "Manage UI extensions" : "Search UI extensions");
    items_.clear();
    if (!error_.empty()) header_.message = error_ == stale_package || error_ == change_failed ? text(error_) : error_;
    else if (!feedback_.empty()) header_.message = text(feedback_);
    if (selected) {
        const auto& preview = selected->preview;
        const auto& info = preview.info;
        if (!header_.message.empty()) header_.message += " · ";
        header_.message += package_title(info) + " · " + info.id + " · " + selected->summary(translate);
        const auto add = [&](const char* id, const char* label, bool enabled = true,
                std::optional<Operation> operation = {}, std::string detail = {}) {
            auto control = std::string(id);
            if (operation) control += "/" + (selected->source.empty() ? std::to_string(info.revision) : selected->key);
            items_.push_back({std::move(control), text(label), std::move(detail), {}, selected->key, enabled, operation});
        };
        add(":back", "Back");
        if (!info.error.empty()) add(":compatibility", "Compatibility", false, {}, info.error);
        if (selected->supports(Operation::Install)) add(":acquire", "Install", manageable, Operation::Install);
        if (selected->supports(Operation::Update)) add(":acquire", "Update", manageable, Operation::Update);
        if (selected->supports(Operation::Enable)) add(":toggle", "Enable UI Extension", manageable, Operation::Enable);
        if (selected->supports(Operation::Disable)) add(":toggle", "Disable UI Extension", manageable, Operation::Disable);
        if (info.rollback_version || !info.rollback_error.empty())
            add(":rollback", "Roll Back", manageable && info.can_rollback, Operation::Rollback,
                !info.rollback_error.empty() ? info.rollback_error :
                info.rollback_version->empty() ? text("Unversioned") : *info.rollback_version);
        if (selected->supports(Operation::Remove)) add(":remove", "Remove UI Extension", manageable, Operation::Remove);
        if (!preview.views.empty()) add(":views", "Views", false, {}, preview.views);
        if (!preview.commands.empty()) add(":commands", "Commands", false, {}, preview.commands);
        if (!preview.settings.empty()) add(":settings", "Settings", false, {}, preview.settings);
    } else {
        std::map<std::string_view, std::size_t> counts;
        if (section_ == Section::Installed)
            for (const auto& entry : inventory) if (entry.source.empty()) ++counts[entry.preview.info.id];
        for (const auto& entry : inventory) {
            if (!entry.matches(*section_)) continue;
            const auto& preview = entry.preview;
            const auto& info = preview.info;
            auto id = entry.source.empty() && !info.id.empty() && counts.at(info.id) == 1 ? "package/" + info.id : entry.key;
            auto detail = entry.summary(translate);
            if (!info.error.empty()) detail += " · " + info.error;
            auto terms = info.id + " " + info.manifest.u8string() + " " + preview.views + " " + preview.commands + " " + preview.settings;
            items_.push_back({std::move(id), package_title(info), std::move(detail), std::move(terms), entry.key});
        }
    }
    rows_.clear();
    rows_.reserve(items_.size());
    for (const auto& item : items_) rows_.push_back({item.id, item.title, {}, {}, item.enabled, item.keywords,
        item.enabled ? std::string_view{} : std::string_view(item.detail), item.detail,
        selected ? items_.size() - rows_.size() : 0});
    auto query = std::exchange(query_, {});
    const auto empty = text(!items_.empty() ? "No matches" : section_ == Section::Updates ? "No updates available." :
        section_ == Section::Discover ? "No UI extensions available." : "No UI extensions installed.");
    workbench.update_quick_pick({prompt_, empty}, header_, query ? std::optional<std::string_view>{*query} : std::nullopt);
    return workbench.place_quick_pick(rows_, bounds);
}

void ExtensionManager::dispatch(Workbench& workbench) {
    if (!active_) return;
    if (!workbench.quick_pick_open() || workbench.quick_pick_session() != picker_session_) {
        close(workbench);
        return;
    }
    const auto result = workbench.take_quick_pick_result(true);
    if (!result) return;
    const auto& id = result->id;
    if (result->dismissed() || id == ":close") { close(workbench); return; }
    if (id == ":back") { browse(); return; }
    if (selected_.empty()) browse_query_ = workbench.quick_pick_query();
    if (id == ":install") {
        install_requested_ = true;
        if (workbench.quick_pick_session() == picker_session_) workbench.close_quick_pick();
        active_ = false;
        picker_session_ = 0;
        return;
    }
    error_.clear();
    feedback_ = {};
    if (id == ":refresh") { refresh(); browse(); return; }
    if (id == ":installed" || id == ":discover" || id == ":updates") {
        section_ = id == ":installed" ? Section::Installed : id == ":updates" ? Section::Updates : Section::Discover;
        browse();
        return;
    }
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& row) { return row.id == id && row.enabled; });
    if (item == items_.end()) return;
    if (selected_.empty()) {
        selected_ = item->key;
        query_ = std::string{};
    } else if (item->operation && !queue(item->key, *item->operation)) error_ = stale_package;
}

bool ExtensionManager::take_install_request() { return std::exchange(install_requested_, false); }

void ExtensionManager::queue_install(std::filesystem::path manifest) {
    if (!pending_) pending_ = Edit{Operation::Install, {}, std::move(manifest)};
}

std::optional<ExtensionChange> ExtensionManager::apply(Extensions& extensions) {
    auto edit = std::exchange(pending_, {});
    if (!edit) return {};
    ExtensionChange result;
    if (edit->key.empty()) {
        result = extensions.install(edit->manifest);
        if (result) section_ = Section::Installed;
    } else {
        entries(extensions);
        const auto* entry = find(edit->key);
        if (!entry || !entry->supports(edit->operation)) {
            browse();
            result.error = stale_package;
        } else {
            const auto id = entry->preview.info.id;
            if (!entry->source.empty()) result = extensions.install_preview(entry->preview);
            else if (edit->operation == Operation::Remove) result = extensions.remove(id);
            else if (edit->operation == Operation::Rollback) result = extensions.rollback(id);
            else if (!extensions.set_enabled(id, edit->operation == Operation::Enable)) result.error = change_failed;
            if (result && !entry->source.empty()) section_ = Section::Installed;
            if (!result && !entry->source.empty()) { refresh(); browse(); }
            if (selected_ == edit->key) {
                const auto& updated = entries(extensions);
                const auto next = std::find_if(updated.begin(), updated.end(), [&](const auto& item) {
                    return item.source.empty() && item.preview.info.id == id;
                });
                if (next != updated.end()) {
                    selected_ = next->key;
                    query_ = std::string{};
                    if (!result && !next->preview.info.error.empty()) result.error = next->preview.info.error;
                }
            }
        }
    }
    error_ = result.error;
    feedback_ = result ? completed(edit->operation) : std::string_view{change_failed};
    return result;
}

}
