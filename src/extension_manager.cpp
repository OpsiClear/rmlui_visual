#include <rmlui_visual/extension_manager.hpp>

#include <algorithm>
#include <map>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto stale_package = "The selected UI extension changed. Choose it again.";

auto find_revision(const std::vector<ExtensionInfo>& packages, std::uint64_t revision) {
    return std::find_if(packages.begin(), packages.end(), [revision](const auto& item) { return item.revision == revision; });
}

std::string package_title(const ExtensionInfo& package) {
    if (!package.title.empty()) return package.title;
    const auto name = package.manifest.filename().u8string();
    return name.empty() ? package.manifest.u8string() : name;
}

}

void ExtensionManager::open(Workbench& workbench) {
    if (active_ || workbench.quick_pick_open()) return;
    active_ = true;
    browse();
    workbench.open_quick_pick({"Manage UI extensions", "No UI extensions installed."});
}

void ExtensionManager::close(Workbench& workbench) {
    if (active_) workbench.close_quick_pick();
    active_ = false;
    selected_.reset();
    browse_query_.clear();
    error_.clear();
}

void ExtensionManager::browse() {
    selected_.reset();
    query_ = browse_query_;
}

float ExtensionManager::present(Workbench& workbench, const Rect& bounds, const Extensions& extensions,
        const Translate& translate) {
    if (!active_) return 0;
    const auto text = [&](std::string_view label) { return translate ? translate(label) : std::string(label); };
    const auto packages = extensions.installed();
    auto selected = selected_ ? find_revision(packages, *selected_) : packages.end();
    if (selected_ && selected == packages.end()) {
        browse();
        error_ = stale_package;
    }

    header_ = {};
    header_.search = selected == packages.end();
    if (extensions.can_manage()) header_.controls.push_back({":install", text("Install or update UI extension...")});
    header_.controls.push_back({":close", text("Close")});
    prompt_ = text("Manage UI extensions");
    items_.clear();
    if (!error_.empty()) header_.message = error_ == stale_package ? text(stale_package) : error_;

    const auto version = [&](const std::string& value) { return value.empty() ? text("Unversioned") : value; };
    const auto summary = [&](const ExtensionInfo& package) {
        std::string result = package.present ? text("Version") + " " + version(package.version) : text("Removed");
        if (package.rollback_version) result += " · " + text("Roll Back") + " " + version(*package.rollback_version);
        if (!package.error.empty()) result += " · " + text("Unavailable");
        else if (package.present) result += " · " + text(package.enabled ? "Enabled" : "Disabled");
        return result;
    };
    if (selected != packages.end()) {
        if (!header_.message.empty()) header_.message += " · ";
        header_.message += package_title(*selected) + " · " + selected->id + " · " + summary(*selected);
        const auto add = [&](const char* id, const char* label, bool enabled = true,
                std::optional<Operation> operation = {}, std::string detail = {}) {
            auto control = std::string(id);
            if (operation) control += "/" + std::to_string(selected->revision);
            items_.push_back({std::move(control), text(label), std::move(detail), {}, selected->revision, enabled, operation});
        };
        add(":back", "Back");
        if (!selected->error.empty()) add(":compatibility", "Compatibility", false, {}, selected->error);
        if (selected->present && selected->error.empty())
            add(":toggle", selected->enabled ? "Disable UI Extension" : "Enable UI Extension", extensions.can_manage(),
                selected->enabled ? Operation::Disable : Operation::Enable);
        if (selected->rollback_version || !selected->rollback_error.empty())
            add(":rollback", "Roll Back", selected->can_rollback && extensions.can_manage(), Operation::Rollback,
                selected->rollback_error.empty() ? version(*selected->rollback_version) : selected->rollback_error);
        if (selected->can_remove) add(":remove", "Remove UI Extension", extensions.can_manage(), Operation::Remove);
    } else {
        std::map<std::string_view, std::size_t> counts;
        for (const auto& package : packages) ++counts[package.id];
        for (const auto& package : packages) {
            const auto path = package.manifest.u8string();
            auto id = !package.id.empty() && counts.at(package.id) == 1 ? "package/" + package.id : "file/" + path;
            auto detail = summary(package);
            if (!package.error.empty()) detail += " · " + package.error;
            items_.push_back({std::move(id), package_title(package), std::move(detail), package.id + " " + path, package.revision});
        }
    }
    rows_.clear();
    for (const auto& item : items_) rows_.push_back({item.id, item.title, {}, {}, item.enabled, item.keywords,
        item.enabled ? std::string_view{} : std::string_view(item.detail), item.detail,
        selected_ ? items_.size() - rows_.size() : 0});
    auto query = std::exchange(query_, {});
    const auto empty = text(packages.empty() ? "No UI extensions installed." : "No matches");
    workbench.update_quick_pick({prompt_, empty}, header_, query ? std::optional<std::string_view>{*query} : std::nullopt);
    return workbench.place_quick_pick(rows_, bounds);
}

void ExtensionManager::dispatch(Workbench& workbench) {
    if (!active_) return;
    const auto result = workbench.take_quick_pick_result(true);
    if (!result) return;
    const auto& id = result->id;
    if (result->dismissed() || id == ":close") { close(workbench); return; }
    if (id == ":back") { browse(); return; }
    if (id == ":install") {
        if (!selected_) browse_query_ = workbench.quick_pick_query();
        install_requested_ = true;
        active_ = false;
        workbench.close_quick_pick();
        return;
    }
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& row) { return row.id == id && row.enabled; });
    if (item == items_.end()) return;
    if (!selected_) {
        browse_query_ = workbench.quick_pick_query();
        selected_ = item->revision;
        query_ = std::string{};
        error_.clear();
    } else if (item->operation && !pending_) pending_ = Edit{*item->operation, item->revision};
}

bool ExtensionManager::take_install_request() { return std::exchange(install_requested_, false); }

void ExtensionManager::queue_install(std::filesystem::path manifest) {
    pending_ = Edit{Operation::Install, 0, std::move(manifest)};
}

std::optional<ExtensionChange> ExtensionManager::apply(Extensions& extensions) {
    const auto edit = std::exchange(pending_, {});
    if (!edit) return {};
    ExtensionChange result;
    if (edit->operation == Operation::Install) result = extensions.install(edit->manifest);
    else {
        const auto packages = extensions.installed();
        const auto package = find_revision(packages, edit->revision);
        if (package == packages.end()) {
            browse();
            result.error = stale_package;
        } else {
            const auto& id = package->id;
            if (edit->operation == Operation::Remove) result = extensions.remove(id);
            else if (edit->operation == Operation::Rollback) result = extensions.rollback(id);
            else if (!extensions.set_enabled(id, edit->operation == Operation::Enable))
                result.error = "The UI extension could not be changed.";
            const auto updated = extensions.installed();
            const auto next = std::find_if(updated.begin(), updated.end(), [&](const auto& item) { return item.id == id; });
            if (selected_ == edit->revision && next != updated.end()) {
                selected_ = next->revision;
                query_ = std::string{};
                if (!result && !next->error.empty()) result.error = next->error;
            }
        }
    }
    error_ = result.error;
    return result;
}

}
