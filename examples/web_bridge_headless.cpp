#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#else
#include <poll.h>
#include <unistd.h>
#endif

#include <rmlui_visual/session.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {

using namespace rmlui_visual;
using Clock = std::chrono::steady_clock;
volatile std::sig_atomic_t interrupted = 0;

void interrupt(int) { interrupted = 1; }

bool stdin_closed() {
    char buffer[256];
#ifdef _WIN32
    const auto input = GetStdHandle(STD_INPUT_HANDLE);
    if (!input || input == INVALID_HANDLE_VALUE) return true;
    switch (GetFileType(input)) {
    case FILE_TYPE_CHAR: {
        DWORD mode = 0;
        if (GetConsoleMode(input, &mode)) return _kbhit() && _getch() == 26; // Ctrl+Z
        DWORD count = 0;
        return !ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0;
    }
    case FILE_TYPE_PIPE: {
        DWORD available = 0;
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) return true;
        if (available == 0) return false;
        DWORD count = 0;
        return !ReadFile(input, buffer, std::min(available, DWORD(sizeof(buffer))), &count, nullptr) || count == 0;
    }
    case FILE_TYPE_DISK: {
        DWORD count = 0;
        return !ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0;
    }
    default:
        return true;
    }
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) return false;
    if (input.revents & (POLLNVAL | POLLERR)) return true;
    return (input.revents & (POLLIN | POLLHUP)) && read(STDIN_FILENO, buffer, sizeof(buffer)) == 0;
#endif
}

unsigned read_number(std::string_view text, unsigned maximum) {
    unsigned result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || result > maximum)
        throw std::invalid_argument("Invalid number: " + std::string(text));
    return result;
}

std::string string_param(const OperatorParams& params, const char* key, std::string fallback = {}) {
    const auto found = params.find(key);
    if (found == params.end()) return fallback;
    return std::get<std::string>(found->second);
}

void register_operators(Session& session) {
    auto& operators = session.operators();
    auto& undo = session.undo();
    auto& actions = session.actions();

    operators.add({"doc.createObject", "Create Object", "Document"},
        [](const Document& document, const OperatorParams& params, const ActionContext&) {
            auto id = string_param(params, "id");
            if (id.empty()) {
                for (unsigned suffix = 1; id.empty(); ++suffix) {
                    auto candidate = "object-" + std::to_string(suffix);
                    if (!document.contains(candidate)) id = std::move(candidate);
                }
            }
            const auto type = string_param(params, "type", "object");
            const auto parent = string_param(params, "parent");
            Change change;
            if (parent.empty()) change.create(std::move(id), type);
            else change.create_child(parent, std::move(id), type);
            return change;
        });
    operators.add({"doc.setProperty", "Set Property", "Document"},
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            return Change().set(std::get<std::string>(params.at("id")), std::get<std::string>(params.at("property")),
                params.at("value"));
        });
    operators.add({"doc.removeObject", "Remove Object", "Document"},
        [](const Document& document, const OperatorParams& params, const ActionContext&) {
            return remove_with_referrers(document, {std::get<std::string>(params.at("id"))});
        });
    // The registry initially supplies these as actions. Rebind them as operators so either wire request works.
    const auto add_history = [&](ActionDefinition action, auto available, auto execute, std::string reason) {
        actions.remove(action.id);
        operators.add(OperatorDefinition{std::move(action), {}},
            [&undo, execute](const Document&, const OperatorParams&, const ActionContext&) {
                (undo.*execute)();
                return Change();
            },
            [&undo, available, reason = std::move(reason)](const Document&, const OperatorParams&, const ActionContext&) {
                ActionStatus status;
                status.enabled = (undo.*available)();
                if (!status.enabled) status.disabled_reason = reason;
                return status;
            });
    };
    add_history({"edit.undo", "Undo", "Edit", "Ctrl+Z", {}, {{"palette", 0, 0}, {"menubar.edit", 0, 0}}},
        &UndoStack::can_undo, &UndoStack::undo, "Nothing to undo.");
    add_history({"edit.redo", "Redo", "Edit", "Ctrl+Shift+Z", {}, {{"palette", 0, 1}, {"menubar.edit", 0, 1}}},
        &UndoStack::can_redo, &UndoStack::redo, "Nothing to redo.");
}

int run(int argc, char** argv) {
    WebBridgeOptions options;
    SessionWebHooks hooks;
    AgentDangerousAccess dangerous_access = AgentDangerousAccess::Disabled;
    bool print_port = false;
    std::optional<std::chrono::seconds> max_seconds;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        auto next = [&]() -> std::string_view {
            if (++i == argc) throw std::invalid_argument("Missing argument for " + std::string(flag));
            return argv[i];
        };
        if (flag == "--help") {
            std::printf("Usage: rmlui_visual_web_bridge_headless [--port port] [--host host]"
                " [--web-token token [--agent [--agent-tools]"
                " [--allow-dangerous-agent-access | --dangerously-skip-permissions]]]"
                " [--static-dir dir] [--config file] [--print-port] [--max-seconds n]\n"
                "  --agent-tools  Allow trusted, authenticated clients to register Assistant tools\n"
                "  --allow-dangerous-agent-access  Start with standard approvals; allow chat clients to skip them later\n"
                "  --dangerously-skip-permissions  Start without approval prompts for eligible Assistant tools\n"
                "  Warning: Either access flag requires --agent and authorizes all trusted chat clients in this session,"
                " not just local clients.\n");
            return 0;
        }
        if (flag == "--port") options.port = static_cast<std::uint16_t>(read_number(next(), 65535));
        else if (flag == "--host") options.host = next();
        else if (flag == "--agent") hooks.share_agent = true;
        else if (flag == "--agent-tools") hooks.share_agent_tools = true;
        else if (flag == "--allow-dangerous-agent-access" || flag == "--dangerously-skip-permissions") {
            const auto access = flag == "--allow-dangerous-agent-access" ?
                AgentDangerousAccess::Available : AgentDangerousAccess::Enabled;
            if (dangerous_access != AgentDangerousAccess::Disabled && dangerous_access != access)
                throw std::invalid_argument(
                    "Cannot combine --allow-dangerous-agent-access and --dangerously-skip-permissions");
            dangerous_access = access;
        } else if (flag == "--web-token") options.auth_token = next();
        else if (flag == "--static-dir") options.static_dir = std::filesystem::u8path(next());
        else if (flag == "--config") {
            auto loaded = load_ui_config_file(std::filesystem::u8path(next()));
            if (!loaded) throw std::runtime_error(loaded.error);
            options.ui_config = std::move(loaded.config);
        } else if (flag == "--print-port") {
            print_port = true;
        } else if (flag == "--max-seconds") {
            max_seconds = std::chrono::seconds(read_number(next(), std::numeric_limits<unsigned>::max()));
        } else {
            throw std::invalid_argument("Unknown argument: " + std::string(flag));
        }
    }

    if (hooks.share_agent_tools && (!hooks.share_agent || options.auth_token.empty()))
        throw std::invalid_argument("--agent-tools requires --agent and --web-token");
    if (dangerous_access != AgentDangerousAccess::Disabled && !hooks.share_agent)
        throw std::invalid_argument("Dangerous Assistant access requires --agent");
    if (hooks.share_agent && options.auth_token.empty())
        throw std::invalid_argument("--agent requires --web-token to share Assistant with web clients");

    Session session;
    if (options.ui_config) session.layout() = build_view_layout(*options.ui_config);
    session.document().apply(Change().create("world", "scene")
        .create_child("world", "camera", "camera")
        .create_child("world", "mesh-0", "mesh"));
    register_operators(session);
    if (hooks.share_agent) {
        AgentOptions agent;
        agent.dangerous_access = dangerous_access;
        session.enable_agent(std::move(agent));
    }

    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);

    std::string error;
    if (!session.start_web(std::move(options), std::move(hooks), &error)) throw std::runtime_error(error);
    if (print_port) {
        std::printf("WEB_BRIDGE_PORT=%u\n", static_cast<unsigned>(session.web_port()));
        std::fflush(stdout);
    }
    const auto started = Clock::now();
    while (session.web_running() && !interrupted && (!max_seconds || Clock::now() - started < *max_seconds) &&
        !stdin_closed()) {
        session.tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return session.web_running() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
