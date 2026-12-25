#include <rmlui_visual/jobs_view.hpp>
#include <rmlui_visual/session.hpp>
#include <rmlui_visual/table.hpp>
#include <rmlui_visual/version.hpp>
#include <rmlui_visual/web_bridge.hpp>

#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {

using namespace rmlui_visual;

unsigned read_number(std::string_view text, unsigned maximum) {
    unsigned result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || result > maximum) {
        throw std::invalid_argument("Invalid number: " + std::string(text));
    }
    return result;
}

TableSnapshot sample_table() {
    TableQuery query;
    TableSnapshot snapshot;
    snapshot.view_id = "hybrid.table";
    snapshot.columns = {
        {"name", "Name", false, true, 160.f},
        {"value", "Value", true, true, 100.f},
    };
    snapshot.rows = {
        {"row-1", {{"Alpha", std::nullopt}, {"1.5", 1.5}}, false, ""},
        {"row-2", {{"Beta", std::nullopt}, {"2.75", 2.75}}, false, ""},
    };
    snapshot.total_rows = snapshot.rows.size();
    snapshot.total_unfiltered = snapshot.rows.size();
    snapshot.query = query;
    snapshot.revision = 1;
    return snapshot;
}

JobsSnapshot sample_jobs() {
    JobsSnapshot snapshot;
    snapshot.view_id = "hybrid.jobs";
    snapshot.revision = 1;
    JobEntry entry;
    entry.id = "job-1";
    entry.label = "Index workspace";
    entry.phase = "Complete";
    entry.fraction = 1.0;
    entry.finished = true;
    snapshot.entries.push_back(std::move(entry));
    return snapshot;
}

int run(int argc, char** argv) {
    WebBridgeOptions options;
    std::filesystem::path config_path = std::filesystem::u8path(HYBRID_CONFIG_PATH);
    bool print_port = false;
    bool check_mode = false;
    std::optional<std::chrono::seconds> max_seconds;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto next = [&]() -> std::string_view {
            if (++i == argc) throw std::invalid_argument("Missing argument for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--port") options.port = static_cast<std::uint16_t>(read_number(next(), 65535));
        else if (arg == "--host") options.host = next();
        else if (arg == "--config") config_path = std::filesystem::u8path(next());
        else if (arg == "--static-dir") options.static_dir = std::filesystem::u8path(next());
        else if (arg == "--print-port") print_port = true;
        else if (arg == "--check") check_mode = true;
        else if (arg == "--max-seconds") max_seconds = std::chrono::seconds(read_number(next(), std::numeric_limits<unsigned>::max()));
        else throw std::invalid_argument("Unknown argument: " + std::string(arg));
    }

    auto loaded = load_ui_config_file(config_path);
    if (!loaded) throw std::runtime_error(loaded.error);
    if (!loaded.diagnostics.empty()) throw std::runtime_error(loaded.diagnostics.front());
    options.ui_config = std::move(loaded.config);

    Session session;
    session.layout() = build_view_layout(*options.ui_config);

    SessionWebHooks hooks;
    hooks.on_table_interaction = [](const WebTableInteraction&) {};
    hooks.on_job_command = [](const WebJobCommand&) {};

    std::string error;
    if (!session.start_web(std::move(options), std::move(hooks), &error)) {
        throw std::runtime_error(error);
    }

    if (auto* bridge = session.web_bridge()) {
        bridge->publish_table(sample_table());
        bridge->publish_jobs(sample_jobs());
    }

    if (check_mode) {
        std::printf("hybrid_starter check passed (contract v%d, port %u)\n",
            contract_version, static_cast<unsigned>(session.web_port()));
        return 0;
    }
    if (print_port) {
        std::printf("WEB_BRIDGE_PORT=%u\n", static_cast<unsigned>(session.web_port()));
        std::fflush(stdout);
    }

    const auto started = std::chrono::steady_clock::now();
    while (session.web_running() && (!max_seconds || std::chrono::steady_clock::now() - started < *max_seconds)) {
        session.tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 0;
}

}

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "hybrid_starter error: %s\n", error.what());
        return 1;
    }
}
