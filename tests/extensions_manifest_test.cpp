#include "check.hpp"

#include <rmlui_visual/extensions.hpp>
#include <rmlui_visual/views.hpp>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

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
        {"version 8", [] {
            check(load(manifest(8, "")).error == "Unsupported UI extension API version", "Version 8 was accepted");
        }},
    });
}
