#include "check.hpp"

#include <rmlui_visual/extension_manager.hpp>
#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/views.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

namespace fs = std::filesystem;
using Operation = ExtensionManager::Operation;
using CatalogSection = ExtensionManager::Section;

struct Catalog {
    fs::path root = fs::temp_directory_path() / ("rmlui_visual_catalog_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path directory = root / "synchronized", store = root / "installed";
    ViewLayout layout{{{"files", ViewArea::PrimarySideBar}}};
    ActionRegistry actions;
    Extensions extensions{layout, actions};
    ExtensionManager manager;
    unsigned activations = 0;

    Catalog() {
        check(fs::create_directory(root) && fs::create_directory(directory), "Cannot create a private extension catalog");
        extensions.register_provider("test.live", [&] {
            ++activations;
            return LiveCollection{[] { return std::make_shared<const CollectionSnapshot>(); }};
        });
        extensions.discover(store);
        manager.set_catalogs({{directory, "Approved"}});
    }
    ~Catalog() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    fs::path publish(std::string_view name, std::string_view version, std::string_view title = "Tools",
            std::string_view provider = "test.live") const {
        const auto path = directory / name;
        std::ofstream file(path, std::ios::binary);
        file << R"({"apiVersion":2,"id":"test.tools","version":")" << version << R"(","title":")" << title <<
            R"(","views":[{"id":"list","title":"Output","provider":")" << provider <<
            R"("}],"commands":[{"id":"open","title":"Review output","revealView":"list"}]})";
        file.close();
        check(bool(file), "Could not write a catalog fixture");
        return path;
    }
    const ExtensionManager::Entry& entry(CatalogSection section) {
        const auto& entries = manager.entries(extensions);
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& item) { return item.matches(section); });
        check(found != entries.end(), "Missing catalog entry");
        return *found;
    }
    void change(CatalogSection section, Operation operation) {
        check(manager.queue(entry(section).key, operation), "Expected an available lifecycle operation");
        const auto change = manager.apply(extensions);
        check(change && *change, "Catalog failed to apply a validated change");
    }
};

struct Result {
    std::string error;
    std::vector<ActivityDestination> destinations;
};

std::string manifest(int version, const std::string& container_field) {
    return "{\"apiVersion\": " + std::to_string(version) + ", \"id\": \"test.icons\", \"title\": \"Icons\","
        " \"container\": {\"area\": \"primarySidebar\", \"presentation\": \"tabs\"" + container_field + "},"
        " \"views\": [{\"id\": \"list\", \"title\": \"List\", \"rows\": [{\"id\": \"a\", \"title\": \"A\"}]}],"
        " \"commands\": [{\"id\": \"open\", \"title\": \"Open\", \"revealView\": \"list\"}]}";
}

Result load(const std::string& text) {
    const auto directory = std::filesystem::temp_directory_path() / "rmlui_visual_manifest_test";
    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "icons.rvis.json", std::ios::binary) << text;
    ViewLayout layout({{"files", ViewArea::PrimarySideBar}});
    ActionRegistry actions;
    Extensions extensions(layout, actions);
    extensions.register_sidebar(ViewArea::PrimarySideBar, "files");
    extensions.discover(directory);
    Result result;
    for (const auto& info : extensions.installed()) result.error = info.error;
    result.destinations = extensions.activity_destinations();
    std::filesystem::remove_all(directory);
    return result;
}

}

int main() {
    return run_cases("extensions_manifest_test", {
        {"version 7 activity icon", [] {
            const auto result = load(manifest(7, ", \"activityIcon\": \"description\""));
            check(result.error.empty(), ("A version 7 manifest with a known icon failed: " + result.error).c_str());
            check(result.destinations.size() == 1 && result.destinations[0].glyph == "$(description)",
                "The activity icon did not become the activity glyph");
        }},
        {"version 7 activity groups", [] {
            const auto result = load(manifest(7, R"(, "activityIcon": "description", "activityGroup": "docs")"));
            check(result.error.empty() && result.destinations.size() == 1 && result.destinations[0].activity_group == "docs",
                "A grouped extension lost its section on the activity bar");
            const auto invalid = load(manifest(7, R"(, "activityGlyph": "D", "activityGroup": false)"));
            check(!invalid.error.empty() && invalid.destinations.empty(), "A non-string extension group was accepted");
            check(!load(manifest(6, R"(, "activityGroup": "docs")")).error.empty(),
                "A version 6 manifest accepted activityGroup");
        }},
        {"unknown activity icon", [] {
            const auto result = load(manifest(7, ", \"activityIcon\": \"nope\""));
            check(result.error == "Unknown extension activity icon: nope",
                ("An unknown activity icon was not rejected: " + result.error).c_str());
            check(result.destinations.empty(), "A rejected manifest contributed an activity destination");
        }},
        {"unregistered host rejects an unknown icon", [] {
            // load() registers nothing: validation never depends on a host call.
            check(load(manifest(7, ", \"activityIcon\": \"nope\"")).error == "Unknown extension activity icon: nope",
                "A bare host accepted an unknown icon");
        }},
        {"activity icon outside the primary sidebar", [] {
            auto text = manifest(7, ", \"activityIcon\": \"description\"");
            text.replace(text.find("primarySidebar"), 14, "panel");
            const auto result = load(text);
            check(result.error == "An extension activity icon needs a primary sidebar",
                ("A known icon outside the primary sidebar was misreported: " + result.error).c_str());
        }},
        {"version 6 stays valid", [] {
            const auto result = load(manifest(6, ", \"activityGlyph\": \"D\""));
            check(result.error.empty() && result.destinations.size() == 1 && result.destinations[0].glyph == "D",
                ("A version 6 manifest changed: " + result.error).c_str());
        }},
        {"version 6 rejects the icon", [] {
            check(!load(manifest(6, ", \"activityIcon\": \"description\"")).error.empty(),
                "A version 6 manifest accepted activityIcon");
        }},
        {"extension settings cannot replace framework preferences", [] {
            const auto with_setting = [](const std::string& id) {
                auto text = manifest(7, ", \"activityIcon\": \"description\"");
                text.insert(text.size() - 1, ", \"settings\":[{\"id\":\"" + id +
                    "\",\"title\":\"Layout\",\"default\":\"wide\",\"choices\":[\"wide\",\"narrow\"]}]");
                return load(text);
            };
            check(with_setting("layout").destinations.size() == 1, "A local extension choice was rejected");
            const auto collision = with_setting(density_setting);
            check(!collision.error.empty() && collision.destinations.empty(),
                "A manifest declaring a framework setting was partially installed");
        }},
        {"a local file grant neither scans siblings nor authorizes a replacement", [] {
            Catalog catalog;
            for (int i = 0; i < 33; ++i) catalog.publish(std::to_string(i) + ".rvis.json", "2.0.0");
            const auto path = catalog.publish("one.rvis.json", "1.0.0");
            const auto preview = catalog.extensions.inspect_manifest(path);
            check(preview.info.error.empty() && preview.info.version == "1.0.0" &&
                preview.views.find("test.live") != std::string::npos && !catalog.activations,
                "Inspecting one approved file depended on catalog capacity or activated a provider");
            catalog.publish("one.rvis.json", "1.0.0", "Different contents");
            check(!catalog.extensions.install_preview(preview) && !catalog.activations,
                "A replacement manifest was installed without a new review");
            check(bool(catalog.extensions.install_preview(catalog.extensions.inspect_manifest(path))),
                "Installation failed after reviewing the replacement");
            catalog.layout.close("test.tools.list");
            const auto items = catalog.extensions.contributions("test.tools");
            check(items.views.size() == 1 && items.views[0].provider == "test.live" && items.commands.size() == 1 &&
                items.commands[0].reveal_view == items.views[0].id && !catalog.layout.visible(items.views[0].id),
                "Reading a contribution lost its reveal target or opened a desktop view");
            check(catalog.extensions.set_enabled("test.tools", false) &&
                catalog.extensions.contributions("test.tools").commands.empty(),
                "A disabled package still contributed actions");
        }},
        {"an alternate view observes its own context and host gates without desktop focus", [] {
            Catalog catalog;
            const auto file = catalog.directory / "actions.rvis.json";
            std::ofstream(file, std::ios::binary) << R"({"apiVersion":5,"id":"test.commands","title":"Commands",
                "views":[{"id":"list","title":"List","rows":[]}],
                "commands":[{"id":"details","title":"Inspect","handler":"test.inspect","view":"list",
                    "when":{"editor.hasDocument":true},"enablement":{"target.isEditor":false}}]})";
            ViewLayout layout({{"files", ViewArea::PrimarySideBar}});
            ActionRegistry actions;
            Extensions extensions(layout, actions);
            bool enabled = false;
            extensions.register_action("test.inspect", [](const auto&) {}, [&](const auto&) { return ActionStatus{true, enabled}; });
            extensions.discover(catalog.directory);
            const auto project = [&] { return extensions.contributions("test.commands", "test.commands.list"); };
            check(project().commands.empty(), "A hidden action escaped its document condition");
            extensions.set_editor_target("one", "image");
            const auto gated = project();
            check(gated.commands.size() == 1 && !gated.commands.front().status.enabled,
                "The alternate presentation ignored the host action gate");
            enabled = true;
            const auto ready = project();
            check(ready.commands.size() == 1 && ready.commands.front().status.enabled &&
                ready.context.document_scope == "one" && ready.commands.front().handler == "test.inspect" &&
                extensions.contributions("test.commands", "another.view").commands.empty(),
                "A command lost its host binding or escaped its selected view");
            extensions.set_blocked(true);
            const auto blocked = project();
            check(blocked.commands.size() == 1 && !blocked.commands.front().status.enabled,
                "A blocked workbench offered an extension command");
        }},
        {"catalog previews are passive and pin the reviewed manifest", [] {
            Catalog catalog;
            const auto file = catalog.publish("approved.rvis.json", "1.9.0");
            catalog.publish("ignored.json", "9.0.0");
            const auto& preview = catalog.entry(CatalogSection::Discover);
            check(catalog.manager.entries(catalog.extensions).size() == 1 && preview.preview.commands == "Review output" &&
                preview.preview.views == "Output" && !catalog.activations && !fs::exists(catalog.store) &&
                !catalog.actions.describe("test.tools.open"), "Preview invoked a provider, wrote to disk or registered actions");
            const auto key = preview.key;
            check(!catalog.manager.queue(file.u8string(), Operation::Install) &&
                !catalog.manager.queue(key, Operation::Remove) && catalog.manager.queue(key, Operation::Install),
                "The catalog accepted an unscoped operation or rejected the selected package");
            catalog.publish("approved.rvis.json", "1.9.0", "Changed after review");
            const auto stale = catalog.manager.apply(catalog.extensions);
            check(stale && !*stale && !catalog.activations && catalog.extensions.installed().empty() &&
                !fs::exists(catalog.store), "An unreviewed rewrite of the same ID and version was activated");
            check(catalog.entry(CatalogSection::Discover).preview.info.title == "Changed after review" &&
                !catalog.manager.queue(key, Operation::Install), "Refresh retained a stale catalog key");
            catalog.change(CatalogSection::Discover, Operation::Install);
            check(catalog.activations == 1 && catalog.extensions.has_view("test.tools.list") &&
                catalog.entry(CatalogSection::Discover).preview.current && fs::exists(file) &&
                catalog.entry(CatalogSection::Installed).preview.info.manifest.parent_path() == catalog.store / ".packages",
                "Install did not use the owned package store or marked the installed bytes as an update");
        }},
        {"synchronized catalog respects versions, disablement and rollback", [] {
            Catalog catalog;
            catalog.publish("tools.rvis.json", "1.9.0");
            catalog.change(CatalogSection::Discover, Operation::Install);
            catalog.publish("tools.rvis.json", "1.10.0", "Updated tools");
            catalog.manager.refresh();
            const auto old = catalog.entry(CatalogSection::Updates).key;
            check(catalog.manager.queue(old, Operation::Update) && catalog.extensions.set_enabled("test.tools", false),
                "Could not stage an update across a disable operation");
            const auto stale = catalog.manager.apply(catalog.extensions);
            check(stale && !*stale && catalog.entry(CatalogSection::Installed).preview.info.version == "1.9.0",
                "Confirmation survived a change to the installed package");
            catalog.change(CatalogSection::Updates, Operation::Update);
            const auto& updated = catalog.entry(CatalogSection::Installed).preview.info;
            check(updated.version == "1.10.0" && updated.rollback_version == "1.9.0" &&
                !updated.enabled && catalog.activations == 1, "Update reactivated a disabled provider or lost the previous version");
            catalog.publish("tools.rvis.json", "1.9.0");
            catalog.manager.refresh();
            check(!catalog.entry(CatalogSection::Discover).supports(Operation::Update) &&
                !catalog.entry(CatalogSection::Discover).preview.info.error.empty(), "Catalog offered a downgrade as an update");
            catalog.change(CatalogSection::Installed, Operation::Rollback);
            check(catalog.entry(CatalogSection::Installed).preview.info.version == "1.9.0" &&
                !catalog.extensions.has_view("test.tools.list"), "Rollback did not restore the disabled prior version");
        }},
        {"catalog capabilities and refresh are checked before install", [] {
            Catalog catalog;
            catalog.publish("a.rvis.json", "1.0.0", "Tools", "test.unknown");
            catalog.publish("b.rvis.json", "1.0.0");
            const auto& items = catalog.manager.entries(catalog.extensions);
            check(items.size() == 2 && items[0].preview.info.error == "Host does not provide test.unknown" &&
                !items[0].supports(Operation::Install) && items[1].supports(Operation::Install),
                "A matching title or ID masked a missing host capability");
            const auto key = items[1].key;
            catalog.manager.refresh();
            check(!catalog.manager.queue(key, Operation::Install) && !catalog.activations,
                "A queued operation reused a catalog entry after refresh");
        }},
        {"version 8 typed settings", [] {
            const auto package = [](int version, const std::string& settings, const std::string& condition) {
                return "{\"apiVersion\": " + std::to_string(version) + ", \"id\": \"test.tools\", \"title\": \"Tools\","
                    " \"views\": [{\"id\": \"list\", \"title\": \"List\", \"rows\": []}],"
                    " \"settings\": [" + settings + "], \"commands\": [{\"id\": \"inspect\", \"title\": \"Inspect\","
                    " \"handler\": \"test.inspect\", \"view\": \"list\", \"when\": {" + condition + "}}]}";
            };
            const std::string wrap = R"({"id": "wrap", "title": "Wrap lines", "default": true})";
            const std::string width = R"({"id": "width", "title": "Width", "section": "Page", "default": 80, "minimum": 20})";
            const Catalog catalog;
            const auto file = catalog.directory / "tools.rvis.json";
            ViewLayout layout({{"files", ViewArea::PrimarySideBar}});
            ActionRegistry actions;
            Extensions extensions(layout, actions);
            extensions.register_action("test.inspect", [](const auto&) {}, [](const auto&) { return ActionStatus{}; });
            Settings settings({{"host.width", "Width", "Host", 10.}});
            settings.set(SettingScope::Session, "host.width", 12.);
            extensions.discover(catalog.store);
            extensions.use_settings(settings);
            const auto install = [&](const std::string& text) {
                std::ofstream(file, std::ios::binary) << text;
                return extensions.install(file);
            };
            check(!install(package(7, wrap, R"("target.isEditor": false)")), "Version 7 accepted a checkbox");
            check(!install(package(8, R"({"id": "wrap", "title": "Wrap lines", "default": 1, "maximum": 0})", R"("target.isEditor": false)")),
                "A default outside its range was accepted");
            const auto change = install(package(8, wrap + "," + width, R"("config.wrap": true)"));
            check(bool(change), change.error.c_str());
            const auto* wrapped = settings.find("extension.test.tools.wrap");
            const auto* sized = settings.find("extension.test.tools.width");
            check(wrapped && wrapped->toggle && wrapped->owner == "Tools" && wrapped->category == "Tools" &&
                sized && sized->category == "Page" && settings.set(SettingScope::User, sized->id, 120.),
                "Typed settings lost their type, section or package");
            check(settings.value("host.width") == SettingValue{12.}, "Installing a package ended a session value");
            const auto offered = [&] { return !extensions.contributions("test.tools", "test.tools.list").commands.empty(); };
            check(offered() && settings.set(SettingScope::User, wrapped->id, "off") && !offered(),
                "A command ignored the checkbox in its condition");
        }},
        {"version 9", [] {
            check(load(manifest(9, "")).error == "Unsupported UI extension API version", "Version 9 was accepted");
        }},
    });
}
