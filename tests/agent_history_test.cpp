#include "check.hpp"

#include <rmlui_visual/agent_session.hpp>
#include <rmlui_visual/session.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace {

using namespace rmlui_visual;
namespace fs = std::filesystem;

struct History {
    fs::path directory = fs::temp_directory_path() /
        ("rmlui_visual_agent_history_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path file = directory / "history.json";
    History() { check(fs::create_directory(directory), "failed to isolate history"); }
    ~History() {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }
};

struct Host {
    Session session{SessionOptions{{}, {}, 1}};
    AgentSession& agent;

    explicit Host(AgentOptions options) : agent(session.enable_agent(std::move(options))) {}
    explicit Host(const History& history) : Host(AgentOptions{history.file}) {}
};

void session_permissions() {
    History history;
    Host writer(history);
    const auto summary = [](const AgentSnapshot& state) -> const AgentToolInfo& {
        for (const auto& tool : state.tools)
            if (tool.name == "document_summary") return tool;
        throw std::runtime_error("Missing document summary");
    };
    const auto& state = writer.agent.snapshot();
    AgentCommand grant{"permission"};
    grant.tool = summary(state).id;
    grant.rule = "allow";
    writer.agent.dispatch(grant);
    writer.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"ask"})"));
    AgentCommand original{"switch"};
    original.conversation = state.conversation;
    writer.agent.dispatch({"branch"});
    writer.agent.dispatch({"new"});
    check(state.access == "ask" && summary(state).rule == "allow", "a new conversation dropped the session policy");
    writer.agent.dispatch(original);
    check(summary(state).id == grant.tool && summary(state).rule == "allow" && summary(state).effective == "ask",
        "switching conversations changed the registration or its policy");

    std::ifstream file(history.file, std::ios::binary);
    const std::string saved{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!saved.empty() && saved.find(grant.tool) == std::string::npos &&
        saved.find("document_summary") == std::string::npos && saved.find("\"access\"") == std::string::npos,
        "history disclosed the session registration or permissions");
    Host reader(history);
    const auto& restored = reader.agent.snapshot();
    check(restored.conversation == original.conversation && restored.conversations.size() == 3 &&
        restored.access == "standard" && summary(restored).id != grant.tool &&
        summary(restored).rule == "default" && summary(restored).effective == "ask",
        "a second session inherited permissions along with the conversation");
    writer.agent.dispatch(parse_agent_command_json(R"({"op":"access","access":"standard"})"));
    check(summary(state).effective == "allow" && summary(restored).effective == "ask",
        "two sessions using one history shared a live permission change");
}

void dangerous_history() {
    History history;
    AgentOptions options{history.file};
    options.dangerous_access = AgentDangerousAccess::Available;
    Host writer(options);
    writer.agent.dispatch({"dangerouslySkipPermissions"});
    writer.agent.dispatch({"branch"});
    const auto& active = writer.agent.snapshot();
    check(active.access == "dangerous", "a new conversation disabled the current session's chosen mode");
    Host reader(options), disabled(history);
    const auto& restored = reader.agent.snapshot();
    check(restored.conversation == active.conversation && restored.dangerous_available &&
        restored.access == "standard" && disabled.agent.snapshot().access == "standard" &&
        !disabled.agent.snapshot().dangerous_available, "history enabled or offered dangerous access in another session");
    std::ifstream file(history.file, std::ios::binary);
    const std::string saved{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    check(!saved.empty() && saved.find("dangerous") == std::string::npos, "dangerous access persisted to history");
}

void stale_history() {
    History history;
    Host writer(history), empty(history);
    writer.agent.dispatch({"configure", {}, "codex", "alpha"});
    empty.agent.dispatch({"new"});
    check(empty.agent.snapshot().status.find("changed") != std::string::npos,
        "a session opened before first save did not report a conflict");

    Host reader(history);
    const auto original = writer.agent.snapshot().conversation;
    check(reader.agent.snapshot().conversation == original && reader.agent.snapshot().model == "alpha",
        "a stale first save replaced the new history");
    writer.agent.dispatch({"configure", {}, "codex", "bravo"});
    reader.agent.dispatch({"branch"});
    check(reader.agent.snapshot().status.find("changed") != std::string::npos,
        "a same-size change was not detected");
    check(reader.agent.snapshot().conversations.size() == 2, "a conflict discarded the local branch");
    reader.agent.dispatch({"configure", {}, "codex", "gamma"});

    Host reopened(history);
    check(reopened.agent.snapshot().model == "bravo" && reopened.agent.snapshot().conversation == original &&
            reopened.agent.snapshot().conversations.size() == 1,
        "a stale session overwrote the saved history after a conflict");
    reopened.agent.dispatch({"new"});
    Host restored(history);
    check(restored.agent.snapshot().conversation == reopened.agent.snapshot().conversation &&
            restored.agent.snapshot().conversations.size() == 2,
        "a fresh session could not extend the saved history while other sessions were open");
}

} // namespace

int main() {
    return run_cases("agent_history_test", {
        {"stale history", stale_history},
        {"session permissions", session_permissions},
        {"dangerous access lifetime", dangerous_history},
    });
}
