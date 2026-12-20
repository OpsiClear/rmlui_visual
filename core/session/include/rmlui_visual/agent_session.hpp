#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/agent.hpp>
#include <rmlui_visual/agent_tools.hpp>
#include <rmlui_visual/agent_viewport.hpp>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Session;

enum class AgentToolPolicy { Inherit, RequireApproval, Deny };
enum class AgentDangerousAccess { Disabled, Available, Enabled };

struct AgentOptions {
    std::filesystem::path history;   // Empty keeps conversations in memory only.
    std::filesystem::path runtime;   // Absolute path to the Node entry point, or empty for the installed runtime.
    std::function<void()> wake;      // Worker notification, with the lifetime and threading rules of JobSystem::set_wake.
    std::chrono::milliseconds deferred_tool_timeout{std::chrono::seconds{120}};   // 1 ms through 120 s.
    bool document_tools = true;     // Include the document summary, scene operators and registered commands.
    // Called on the session thread only for explicit selection attachments. Return up to 64 KiB of JSON
    // or an empty string to attach nothing. Without a callback the session's selection is used.
    std::function<std::string()> selection_context;
    // Pure, synchronous session-thread queries. Do not re-enter the session or mutate its registries.
    // Registration-time limits survive permission resets. Deny omits a built-in or rejects a custom tool.
    std::function<AgentToolPolicy(std::string_view name, std::string_view source)> tool_policy;
    // Further restrict command discovery and invocation; returning true cannot make an ineligible action available.
    std::function<bool(const ActionPresentation&)> command_filter;
    // Available lets any trusted session client explicitly skip ordinary reviews. Enabled also starts that way.
    AgentDangerousAccess dangerous_access = AgentDangerousAccess::Disabled;
    // Read-only session-thread query after authorization. Return up to 64 KiB of provider-safe JSON object
    // metadata. Overrides project_state's default metadata or enables it when document_tools is false.
    std::function<std::string()> project_state;
    // Opt in only when the host can capture the project's current view. Fulfil requests on the session thread.
    bool render_project = false;
    // Opt in to camera control independently of document tools and image capture.
    AgentViewportKind viewport = AgentViewportKind::None;
    // With render_project, include visible annotations and overlays by default, without labels or UI chrome.
    // Hosts enabling this must also support a clean capture when the caller requests overlays=false.
    bool render_overlays = false;
};

// An in-process backend uses the same JSON requests and events as the bundled stdio service, without newlines.
// send queues a request, result or cancellation; drain returns ready events without waiting. Both run on the
// session thread. stop interrupts outstanding work after a transport failure; the next send starts a fresh run.
class AgentBackend {
public:
    virtual ~AgentBackend() = default;
    virtual void send(std::string request_json) = 0;
    virtual std::vector<std::string> drain() = 0;
    virtual void stop() noexcept = 0;
};

// Owned and driven on the session thread. Session::tick drains job completions before polling the assistant.
class AgentSession {
public:
    explicit AgentSession(Session& session, AgentOptions options = {});
    ~AgentSession();
    AgentSession(const AgentSession&) = delete;
    AgentSession& operator=(const AgentSession&) = delete;

    const AgentSnapshot& snapshot() const;
    bool poll();   // True when the snapshot changed since the previous poll, including local commands.
    void dispatch(const AgentCommand& command);
    // Check the host filter when routing commands through an external action registry.
    bool allows_command(const ActionPresentation& action) const;
    void register_tool(AgentTool tool);
    // Leave execute and work empty. Start returns without waiting; copy the ID and arguments if needed later.
    // Keep polling while running. Expiry, interruption and shutdown call cancel, never a second completion.
    void register_deferred_tool(AgentTool definition,
        std::function<void(std::string_view call_id, std::string_view arguments)> start,
        std::function<void(std::string_view call_id)> cancel);
    void complete_tool(std::string_view call_id, bool ok, std::string text);   // Ignores stale or duplicate replies.
    // Check a deferred read against the current document, selection and deadline without taking edit ownership.
    bool tool_context_current(std::string_view call_id) const;
    // Empty without a live authorized render. Copy the ID before the next session update or asynchronous work.
    // Check any host-managed view identity before capture. The session checks its document and selection.
    // Return one inline PNG/JPEG via encode_agent_image, or a provider-safe error. A turn shares a four-image,
    // 8 MiB budget with user attachments. Stale IDs are ignored; image bytes are never saved to history.
    std::string_view pending_project_render() const;
    bool project_render_overlays() const;   // False for a clean capture or no live request.
    void complete_project_render(std::string_view call_id, std::string image_url);
    void fail_project_render(std::string_view call_id, std::string error);
    // Borrowed until the next session update; null without a live authorized command. Check the host's
    // active view before moving its camera. Never change the document or selection to satisfy a command.
    // Return up to 64 KiB of provider-safe camera state as a JSON object, or a provider-safe error.
    const AgentViewportCommand* pending_viewport_command() const;
    void complete_viewport_command(std::string_view call_id, std::string state_json);
    void fail_viewport_command(std::string_view call_id, std::string error);
    // Bracket only a command from the verified owner of the deferred call. Pair a true begin with end,
    // using the original call ID. Unrelated changes still invalidate the next approval.
    bool begin_tool_command(std::string_view call_id);
    void end_tool_command(std::string_view call_id);
    // Removing the current tool stops its turn, including pending approval. Built-in tools cannot be removed.
    void unregister_tool(std::string_view name);
    void register_backend(AgentProvider provider, std::unique_ptr<AgentBackend> backend);

private:
    friend class Session;
    friend class AgentActionRouter;
    void cancel_chat();
    std::uint64_t turn_id() const;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::string agent_snapshot_json(const AgentSnapshot& state);
AgentCommand parse_agent_command_json(std::string_view json);

} // namespace rmlui_visual
