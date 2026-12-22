#include <rmlui_visual/agent_session.hpp>
#include <rmlui_visual/agent_actions.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/session.hpp>

#include "agent_builtin_tools.hpp"
#include "agent_history.hpp"
#include "agent_process.hpp"
#include "agent_viewport.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <map>
#include <new>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <variant>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using detail::agent_line;

constexpr std::size_t max_line_bytes = 16 * 1024 * 1024;
constexpr std::size_t max_image_bytes = 8 * 1024 * 1024;
constexpr std::size_t max_calls = 32;
constexpr std::size_t max_arguments = 1024 * 1024;
constexpr std::size_t max_tool_bytes = 64 * 1024;
constexpr auto rejected_operation = message("Rejected by the user");
constexpr auto undone_edit = message("Undid the last assistant edit");
constexpr auto changed_context = message("The document or selection changed; request the operation again");
constexpr auto overlay_schema = R"({"type":"object","properties":{"overlays":{"type":"boolean"}},)"
    R"("required":[],"additionalProperties":false})";

int base64_digit(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

std::size_t image_bytes(std::string_view url) {
    constexpr std::string_view png = "data:image/png;base64,";
    constexpr std::string_view jpeg = "data:image/jpeg;base64,";
    const bool is_png = url.substr(0, png.size()) == png;
    if (!is_png && url.substr(0, jpeg.size()) != jpeg)
        throw std::invalid_argument("Attach a PNG or JPEG as an inline data URL");
    const auto data = url.substr(is_png ? png.size() : jpeg.size());
    // Check the complete signature in place. Only four bits of the eleventh digit belong to the PNG signature.
    if (is_png ? data.size() < 12 || data.substr(0, 10) != "iVBORw0KGg" || data[10] < 'o' || data[10] > 'r'
               : data.substr(0, 4) != "/9j/") throw std::invalid_argument("Invalid PNG or JPEG signature");
    if (data.size() % 4) throw std::invalid_argument("Invalid image padding");
    const auto padding = data.back() != '=' ? 0u : data[data.size() - 2] == '=' ? 2u : 1u;
    const auto bytes = data.size() / 4 * 3 - padding;
    if (bytes > max_image_bytes) throw std::invalid_argument(message("Images must total at most 8 MiB"));
    const auto digits = data.substr(0, data.size() - padding);
    if (std::any_of(digits.begin(), digits.end(), [](char c) { return base64_digit(c) < 0; }) ||
            (base64_digit(digits.back()) & ((1 << (2 * padding)) - 1)))
        throw std::invalid_argument("Invalid base64 image");
    return bytes;
}

bool approval_command(std::string_view op) {
    return op == "approve" || op == "reject" || op == "allow";
}

bool permission_command(std::string_view op) {
    return op == "access" || op == "permission" || op == "resetPermissions" || op == "dangerouslySkipPermissions";
}

std::size_t validate_command(const AgentCommand& command) {
    const auto& op = command.op;
    const bool decision = approval_command(op);
    if (!decision && !permission_command(op) && op != "send" && op != "configure" && op != "cancel" &&
            op != "login" && op != "logout" && op != "status" && op != "new" && op != "branch" &&
            op != "switch" && op != "undo")
        throw std::invalid_argument("Unknown assistant command");
    if ((op != "send" && (!command.text.empty() || command.selection || !command.images.empty())) ||
            (op != "configure" && (!command.provider.empty() || !command.model.empty())) ||
            (op != "switch" && !command.conversation.empty()) || (!decision && !command.approval.empty()) ||
            (op != "access" && !command.access.empty()) ||
            (op != "permission" && (!command.tool.empty() || !command.rule.empty())))
        throw std::invalid_argument("Unexpected fields for this assistant command");
    if (decision && !detail::valid_agent_id(command.approval)) throw std::invalid_argument("Invalid approval ID");
    if (op == "access" && command.access != "standard" && command.access != "ask" && command.access != "off")
        throw std::invalid_argument("Invalid assistant tool access mode");
    if (op == "permission" && (!detail::valid_agent_id(command.tool) ||
            (command.rule != "default" && command.rule != "ask" && command.rule != "allow" && command.rule != "deny")))
        throw std::invalid_argument("Invalid assistant tool permission");
    if (op == "switch" && !detail::valid_agent_id(command.conversation))
        throw std::invalid_argument("Invalid conversation ID");
    if (op == "configure" && (!detail::valid_agent_id(command.provider) || !detail::valid_agent_model(command.model)))
        throw std::invalid_argument("Invalid assistant provider or model");
    if (op != "send") return 0;
    if (command.text.size() > detail::agent_prompt_bytes) throw std::invalid_argument(message("Message exceeds 64 KiB"));
    if (command.text.find('\0') != std::string::npos || std::none_of(command.text.begin(), command.text.end(),
            [](unsigned char c) { return c > 32 && c != 127; }))
        throw std::invalid_argument(message("Enter a message"));
    if (command.images.size() > detail::agent_image_count) throw std::invalid_argument(message("Attach at most four images"));
    std::size_t total = 0;
    for (const auto& image : command.images) {
        total += image_bytes(image);
        if (total > max_image_bytes) throw std::invalid_argument(message("Images must total at most 8 MiB"));
    }
    return total;
}

std::string_view operation(const AgentCommand& command) {
    if (command.op == "send" && !command.selection && command.images.empty()) {
        for (std::string_view shortcut : {"/new", "/branch", "/status", "/login", "/logout", "/undo", "/help"}) {
            if (command.text == shortcut) return shortcut.substr(1);
        }
    }
    return command.op;
}

bool valid_tool_name(std::string_view name) {
    return detail::valid_agent_id(name) && name.size() <= 64 && name.find('.') == std::string_view::npos;
}

bool blank_description(std::string_view text) {
    // Match the SDKs' Unicode whitespace rules, independent of the host locale.
    constexpr std::string_view spaces = " \t\n\r\f\v\x1c\x1d\x1e\x1f\xc2\x85\u00a0\u1680"
        "\u2000\u2001\u2002\u2003\u2004\u2005\u2006\u2007\u2008\u2009\u200a\u2028\u2029\u202f\u205f\u3000\ufeff";
    while (!text.empty()) {
        const auto lead = static_cast<unsigned char>(text.front());
        const std::size_t bytes = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : 3;
        if (bytes > text.size() || spaces.find(text.substr(0, bytes)) == std::string_view::npos) return false;
        text.remove_prefix(bytes);
    }
    return true;
}

std::string tool_label(std::string_view name) {
    std::string label(name);
    for (auto& c : label) {
        if (c == '_' || c == '-') c = ' ';
    }
    if (!label.empty() && label.front() >= 'a' && label.front() <= 'z') label.front() -= 'a' - 'A';
    return label;
}

void append_field(std::string& preview, const Json& value) {
    if (value.is_boolean()) preview += value.get<bool>() ? "Yes" : "No";
    else if (value.is_string() && !value.get_ref<const std::string&>().empty()) {
        preview += value.get_ref<const std::string&>();
    } else {
        const auto start = preview.size();
        preview += value.dump();
        if (value.is_number_float() && preview.size() >= start + 3 && preview.compare(preview.size() - 2, 2, ".0") == 0)
            preview.resize(preview.size() - 2);
    }
}

// Only reflow small records and simple lists. Nested results and free-form reports keep their original text.
std::string tool_preview(std::string_view name, bool ok, const std::string& text) {
    auto preview = tool_label(name);
    const auto title = preview.size();
    const auto limit = detail::agent_tool_preview_bytes;
    const auto start = ok && text.size() <= limit ? text.find_first_not_of(" \r\n\t") : std::string::npos;
    if (start != std::string::npos && text[start] == '{') {
        const auto fields = Json::parse(text, nullptr, false);
        if (fields.is_object() && !fields.empty() && fields.size() <= 16) {
            for (const auto& [key, value] : fields.items()) {
                if (key.empty() || value.is_object() || (value.is_array() && (value.size() > 8 ||
                        std::any_of(value.begin(), value.end(), [](const Json& item) { return item.is_structured(); })))) {
                    preview.resize(title);
                    break;
                }
                preview.append("\n").append(tool_label(key)).append(": ");
                if (value.is_array()) {
                    if (value.empty()) preview += "None";
                    for (std::size_t i = 0; i < value.size(); ++i) {
                        if (i) preview += ", ";
                        append_field(preview, value[i]);
                    }
                } else append_field(preview, value);
            }
            if (preview.size() > title && preview.size() <= limit) return preview;
        }
    }
    preview.resize(title);
    if (text.empty()) return preview;
    preview += ": ";
    if (text.size() > limit - preview.size())
        preview.append(detail::agent_prefix(text, limit - preview.size() - 3)).append("...");
    else preview += text;
    return preview;
}

Json parse_object(std::string_view text, int depth_limit, std::size_t event_limit) {
    if (text.size() > max_line_bytes) throw std::invalid_argument("Assistant message exceeds 16 MiB");
    std::size_t fields = 0;
    auto value = Json::parse(text, [&](int depth, Json::parse_event_t event, Json& item) {
        if (depth > depth_limit || !event_limit) throw std::invalid_argument("Assistant message is too complex");
        // A duplicate key, including in tool arguments, leaves more keys than stored fields.
        if (event == Json::parse_event_t::key) ++fields;
        else if (event == Json::parse_event_t::object_end) fields -= item.size();
        --event_limit;
        return true;
    }, false);
    if (!value.is_object()) throw std::invalid_argument("Expected an assistant JSON object");
    if (fields) throw std::invalid_argument("Duplicate assistant JSON field");
    return value;
}

std::string encode(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

class RuntimeBackend final : public AgentBackend {
public:
    RuntimeBackend(std::filesystem::path entry, const std::function<void()>& wake)
        : entry_(std::move(entry)), process_(wake) {
        if (!entry_.empty() && !entry_.is_absolute())
            throw std::invalid_argument("The assistant runtime path must be absolute");
    }

    void send(std::string line) override {
        process_.start(entry_);
        process_.send(std::move(line));
    }

    std::vector<std::string> drain() override { return process_.drain(); }
    void stop() noexcept override { process_.stop(); }

private:
    std::filesystem::path entry_;
    AgentProcess process_;
};

using Clock = std::chrono::steady_clock;

struct ToolRequest {
    std::string call_id;
};

struct ProjectRenderRequest {
    std::string call_id;
    bool overlays = false;
};

struct DeferredCall {
    struct Reply {
        bool ok;
        std::string payload;
    };
    Clock::time_point deadline;
    std::optional<Reply> reply;
    bool owner_command = false;
};

struct Run {
    std::string id;
    AgentBackend* backend;
    bool chat;
    std::uint64_t document, selection;
    std::size_t images_left, image_bytes_left;
    std::size_t reply_bytes = 0;
    bool account_received = false;
    std::set<std::string> calls;
    std::string call, tool, granted_arguments;
    JobHandle job;
    std::shared_ptr<std::optional<JobResult<std::string>>> completion;
    // Validate view requests before review. Only execution assigns a host call ID and starts the deadline.
    std::variant<ToolRequest, ProjectRenderRequest, AgentViewportCommand> request;
    std::optional<DeferredCall> deferred;
    bool unloading = false;
};

struct Edit {
    std::string conversation;
    std::uint64_t document, undo;
};

using Execute = decltype(AgentTool::execute);
using Work = decltype(AgentTool::work);

struct Deferred {
    std::function<void(std::string_view, std::string_view)> start;
    std::function<void(std::string_view)> cancel;
};

struct ProjectRender {
    bool overlays;
};
using Callback = std::variant<Execute, Work, Deferred, ProjectRender, AgentViewportKind>;

struct Tool {
    bool approval, builtin, always_ask, read_only;
    Callback callback;
    Json schema;

    bool owns_edits() const { return approval && !read_only; }
};

} // namespace

std::string agent_snapshot_json(const AgentSnapshot& state) {
    Json out{{"revision", state.revision}, {"conversation", state.conversation}, {"provider", state.provider},
        {"model", state.model}, {"phase", state.phase}, {"status", state.status}, {"account", state.account},
        {"connected", state.connected}, {"canUndo", state.can_undo}, {"models", state.models},
        {"messages", detail::agent_messages_json(state.messages)}, {"approval", nullptr}, {"access", state.access},
        {"dangerousAvailable", state.dangerous_available}};
    auto& tools = out["tools"] = Json::array();
    for (const auto& item : state.tools) {
        tools.push_back({{"id", item.id}, {"name", item.name}, {"description", item.description},
            {"source", item.source}, {"rule", item.rule}, {"effective", item.effective}, {"alwaysAsk", item.always_ask}});
    }
    auto& conversations = out["conversations"] = Json::array();
    for (const auto& item : state.conversations) conversations.push_back({{"id", item.id}, {"title", item.title}});
    auto& providers = out["providers"] = Json::array();
    for (const auto& item : state.providers) {
        providers.push_back({{"id", item.id}, {"label", item.label}, {"login", item.login}});
    }
    if (state.approval) {
        const auto& item = *state.approval;
        out["approval"] = {{"id", item.id}, {"name", item.name}, {"arguments", item.arguments}};
    }
    return encode(out);
}

AgentCommand parse_agent_command_json(std::string_view json) {
    if (json.find('\0') != std::string_view::npos) throw std::invalid_argument("Invalid assistant command JSON");
    auto object = parse_object(json, 2, 24);
    AgentCommand command;
    try {
        command.op = std::move(object.at("op").get_ref<std::string&>());
        const auto& op = command.op;
        if (permission_command(op) || op == "allow") {
            const auto fields = op == "permission" ? 3u : (op == "access" || op == "allow") ? 2u : 1u;
            if (object.size() != fields) throw std::invalid_argument("Unexpected assistant permission fields");
        }
        for (auto& [key, item] : object.items()) {
            if (key == "op") continue;
            if (key == "selection") command.selection = item.get<bool>();
            else if (key == "images") {
                if (!item.is_array()) throw std::invalid_argument("Expected an array of images");
                command.images.reserve(item.size());
                for (auto& image : item) command.images.push_back(std::move(image.get_ref<std::string&>()));
            } else {
                auto& value = item.get_ref<std::string&>();
                if (key == "text") command.text = std::move(value);
                else if (key == "provider") command.provider = std::move(value);
                else if (key == "model") command.model = std::move(value);
                else if (key == "conversation") command.conversation = std::move(value);
                else if (key == "approval") command.approval = std::move(value);
                else if (key == "access" && op == "access") command.access = std::move(value);
                else if (key == "tool" && op == "permission") command.tool = std::move(value);
                else if (key == "rule" && op == "permission") command.rule = std::move(value);
                else throw std::invalid_argument("Unknown assistant command field");
            }
        }
    } catch (const Json::exception&) {
        throw std::invalid_argument("Wrong type for an assistant command field");
    }
    validate_command(command);
    return command;
}

struct AgentSession::Impl {
    Session& session;
    std::function<void()> wake;
    AgentSnapshot state;
    detail::AgentHistory history;
    std::map<std::string, std::shared_ptr<AgentBackend>> backends;
    AgentActionCatalog commands;
    std::map<std::string, Tool, std::less<>> tools;
    std::chrono::milliseconds deferred_timeout;
    std::function<std::string()> selection_context;
    decltype(AgentOptions::tool_policy) tool_policy;
    decltype(AgentOptions::command_filter) command_filter;
    std::optional<Run> active;
    std::optional<Edit> edit;
    std::uint64_t polled = 0;
    std::uint64_t turn_sequence = 0;
    bool communicating = false, querying_policy = false;

    Impl(Session& owner, AgentOptions options)
        : session(owner), wake(std::move(options.wake)), history(state, std::move(options.history)),
          deferred_timeout(options.deferred_tool_timeout), selection_context(std::move(options.selection_context)),
          tool_policy(std::move(options.tool_policy)), command_filter(std::move(options.command_filter)) {
        if (deferred_timeout.count() < 1 || deferred_timeout > std::chrono::seconds{120})
            throw std::invalid_argument("Choose a deferred tool timeout between 1 ms and 120 s");
        auto runtime = std::make_shared<RuntimeBackend>(std::move(options.runtime), wake);
        state.providers = {{"codex", "Codex"}, {"antigravity", "Antigravity"}, {"pi", "Pi"},
            {"compatible", message("Compatible"), false}};
        for (const auto& provider : state.providers) backends.emplace(provider.id, runtime);
        state.dangerous_available = options.dangerous_access == AgentDangerousAccess::Available ||
            options.dangerous_access == AgentDangerousAccess::Enabled;
        if (options.dangerous_access == AgentDangerousAccess::Enabled) state.access = "dangerous";
        const auto include = [this](const ActionPresentation& action) { return allows_command(action); };
        for (auto& tool : detail::builtin_agent_tools(session, options.document_tools, &commands, include,
                std::move(options.project_state)))
            add_tool(std::move(tool), true);
        if (options.render_project) {
            AgentTool render{"render_project", options.render_overlays ?
                "Capture the project's current view for this turn. Includes visible annotations and overlays "
                "without labels by default. Set overlays to false for a clean image." :
                "Capture the project's current view as an image for this turn.",
                options.render_overlays ? overlay_schema : detail::empty_agent_schema, true};
            render.read_only = true;
            add_tool(std::move(render), true, ProjectRender{options.render_overlays});
        }
        if (options.viewport != AgentViewportKind::None) {
            AgentTool control{"control_viewport", detail::agent_viewport_description(options.viewport),
                detail::agent_viewport_schema(options.viewport), true};
            control.read_only = true;   // Camera movement never owns document edits.
            add_tool(std::move(control), true, options.viewport);
        }
        state.revision = 1;
    }

    void shutdown() {
        communicating = true;
        if (active) {
            auto* backend = active->backend;
            finish("cancelled", message("Stopped"));
            backend->stop();
        }
    }

    void require_outside_callback() const {
        if (communicating || querying_policy) throw std::invalid_argument(message("Finish the current assistant callback first"));
    }

    void require_idle() const {
        require_outside_callback();
        if (active) throw std::invalid_argument(message("Stop the current assistant request first"));
    }

    bool allows_command(const ActionPresentation& action) {
        if (querying_policy) throw std::invalid_argument(message("Finish the current assistant policy query first"));
        CallbackScope scope(querying_policy);
#ifdef RMLUI_VISUAL_WITH_WEB_BRIDGE
        // Declared operators have a separate typed bridge API. Plain actions share its export policy.
        if (!action.definition.parameterized && session.shared_agent_actions_ && session.agent_->impl_.get() == this &&
                !session.shared_agent_actions_(action.definition.id)) return false;
#endif
        return !command_filter || command_filter(action);
    }

    const AgentProvider& provider(const std::string& id) const {
        const auto found = std::find_if(state.providers.begin(), state.providers.end(),
            [&](const AgentProvider& item) { return item.id == id; });
        if (found == state.providers.end()) throw std::invalid_argument(message("Choose an available assistant provider"));
        return *found;
    }

    auto tool_info(std::string_view name) {
        return std::find_if(state.tools.begin(), state.tools.end(),
            [&](const AgentToolInfo& info) { return info.name == name; });
    }

    void project_permission(AgentToolInfo& info) const {
        if (state.access == "off" || info.rule == "deny") info.effective = "deny";
        else if (state.access == "ask" || info.rule == "ask") info.effective = "ask";
        else if (state.access == "dangerous") info.effective = tools.at(info.name).always_ask ? "ask" : "allow";
        else if (info.always_ask || (info.rule == "default" && tools.at(info.name).approval)) info.effective = "ask";
        else info.effective = "allow";
    }

    bool change_permissions(const AgentCommand& command) {
        if (command.op == "permission") {
            const auto info = std::find_if(state.tools.begin(), state.tools.end(),
                [&](const AgentToolInfo& item) { return item.id == command.tool; });
            if (info == state.tools.end()) throw std::invalid_argument(message("This tool is no longer registered"));
            if (info->always_ask && command.rule == "allow")
                throw std::invalid_argument(message("This tool does not accept a session grant"));
            if (info->rule == command.rule) return false;
            info->rule = command.rule;
            project_permission(*info);
            return true;
        }
        const bool reset = command.op == "resetPermissions";
        std::string_view access = command.access;
        if (reset) access = "standard";
        else if (command.op == "dangerouslySkipPermissions") {
            if (!state.dangerous_available) throw std::invalid_argument(message("The host does not allow skipping permissions"));
            access = "dangerous";
        }
        const bool mode_changed = state.access != access;
        if (!mode_changed && !reset) return false;
        if (mode_changed) state.access = access;
        bool changed = mode_changed;
        for (auto& info : state.tools) {
            if (reset && info.rule != "default") {
                info.rule = "default";
                changed = true;
            } else if (!mode_changed) continue;
            project_permission(info);
        }
        return changed;
    }

    void add_tool(AgentTool tool, bool builtin = false) {
        if (static_cast<bool>(tool.work) == static_cast<bool>(tool.execute))
            throw std::invalid_argument("Supply exactly one tool callback");
        Callback callback = tool.work ? Callback{std::move(tool.work)} : Callback{std::move(tool.execute)};
        add_tool(std::move(tool), builtin, std::move(callback));
    }

    void add_tool(AgentTool tool, bool builtin, Callback callback) {
        require_idle();
        const auto* deferred = std::get_if<Deferred>(&callback);
        if (deferred && (!deferred->start || !deferred->cancel || tool.execute || tool.work))
            throw std::invalid_argument("Supply only start and cancel callbacks for a deferred tool");
        if (!valid_tool_name(tool.name) || tool.description.size() > 4096 || blank_description(tool.description) ||
                tool.schema.size() > max_tool_bytes || tool.schema.find('\0') != std::string::npos)
            throw std::invalid_argument("Supply a valid tool name, description and schema");
        if (builtin) tool.source = "builtin";
        else if (tool.source != "host" && tool.source != (deferred ? "remote" : "python"))
            throw std::invalid_argument("Invalid assistant tool source");
        auto schema = parse_object(tool.schema, 32, max_tool_bytes);
        if (deferred && (!schema.contains("type") || schema.at("type") != "object"))
            throw std::invalid_argument("Supply an object schema for a deferred tool");
        Tool entry{tool.approval, builtin, tool.always_ask, tool.read_only, std::move(callback), std::move(schema)};
        if (tools.size() >= 64) throw std::invalid_argument("Register at most 64 assistant tools");
        const auto position = tools.lower_bound(tool.name);
        if (position != tools.end() && position->first == tool.name)
            throw std::invalid_argument("Assistant tool already registered");
        if (tool_policy) {
            CallbackScope scope(querying_policy);
            const auto policy = tool_policy(tool.name, tool.source);
            if (policy == AgentToolPolicy::Deny) {
                if (builtin) return;
                throw std::invalid_argument("The host does not allow this assistant tool");
            }
            if (policy == AgentToolPolicy::RequireApproval) entry.always_ask = true;
        }
        AgentToolInfo info{detail::agent_id(), std::move(tool.name), std::move(tool.description),
            std::move(tool.source), "default", {}, entry.always_ask || tool.no_session_grant};
        const auto registered = tools.emplace_hint(position, info.name, std::move(entry));
        try {
            project_permission(info);
            state.tools.push_back(std::move(info));
        } catch (const std::bad_alloc&) {
            tools.erase(registered);
            throw;
        }
        if (!builtin) ++state.revision;
    }

    void erase_tool(decltype(tools)::iterator tool) {
        state.tools.erase(tool_info(tool->first));
        tools.erase(tool);
    }

    void remove_tool(std::string_view name) {
        if (querying_policy) throw std::invalid_argument(message("Finish the current assistant policy query first"));
        const auto tool = tools.find(name);
        if (tool == tools.end() || tool->second.builtin) return;
        if (!active || active->tool != name) {
            erase_tool(tool);
            ++state.revision;
            return;
        }
        // A callback can unload itself. Keep its callable and the run alive until it returns.
        active->unloading = true;
        if (!communicating) dispatch({"cancel"});
    }

    bool can_undo() const {
        return !active && edit && edit->conversation == state.conversation &&
            session.document().revision() == edit->document && session.undo().state() == edit->undo &&
            session.undo().can_undo();
    }

    void cancel_deferred() {
        active->deferred.reset();
        auto* request = std::get_if<ToolRequest>(&active->request);
        if (!request) return;
        auto id = std::move(request->call_id);
        const auto& callback = std::get<Deferred>(tools.at(active->tool).callback);
        try {
            callback.cancel(id);
        } catch (...) {
            // A failed cancellation notification cannot keep the turn alive or escape shutdown.
        }
    }

    void finish(std::string phase, std::string status) {
        const bool chat = active->chat;
        active->job.cancel();
        if (active->deferred) cancel_deferred();
        if (active->unloading) erase_tool(tools.find(active->tool));
        active.reset();
        state.approval.reset();
        state.phase = std::move(phase);
        state.status = std::move(status);
        if (chat) {
            commands.clear();   // Discovery binds action targets to this turn, not the conversation.
            ++turn_sequence;
            history.save();
        }
    }

    struct CallbackScope {
        bool& flag;
        explicit CallbackScope(bool& busy) : flag(busy) { flag = true; }
        ~CallbackScope() { flag = false; }
    };

    // Keep transport failures in the shared snapshot, never in the session event loop. Protocol parsing
    // errors in particular can contain raw input, which isn't appropriate to forward to clients.
    // Return whether settling a callback or a failure changed the snapshot beyond the operation itself.
    template<class F>
    bool communicate(F operation) {
        CallbackScope scope(communicating);
        try {
            operation();
            const bool settled = active && !active->unloading && active->deferred && poll_deferred();
            if (!active || !active->unloading) return settled;
            stop(false);
            return true;
        } catch (const Json::exception&) {
            state.status = message("Invalid response from the assistant provider");
        } catch (const std::exception& error) {
            state.status = agent_line(error.what());
        } catch (...) {
            state.status = message("Assistant callback failed");
        }
        if (active) {
            active->backend->stop();
            finish("error", state.status.empty() ? message("Assistant request failed") : std::move(state.status));
        } else state.phase = "error";
        return true;
    }

    void start(std::string_view op, const AgentCommand& command, std::size_t attachment_bytes) {
        const auto& selected = provider(state.provider);
        if ((op == "login" || op == "logout") && !selected.login)
            throw std::invalid_argument(message("This provider does not manage sign-in"));
        const auto id = detail::agent_id();
        const bool chat = op == "send";
        Json request{{"id", id}, {"provider", selected.id}, {"op", chat ? "run" : op}};
        if (chat) {
            request["model"] = state.model;
            auto& messages = request["messages"] = Json::array();
            for (const auto& message : state.messages) {
                if (message.role != "tool") {
                    messages.push_back({{"role", message.role}, {"text", message.text}});
                } else if (message.text == rejected_operation || message.text == undone_edit) {
                    // Only host decisions carry forward. A tool's data was shared for its own turn, not future ones.
                    messages.push_back({{"role", "assistant"}, {"text", "[Host: " + message.text + "]"}});
                }
            }
            Json prompt{{"role", "user"}, {"text", command.text}};
            if (command.selection) {
                std::string context;
                if (selection_context) {
                    if (communicate([&] { context = selection_context(); })) return;
                } else context = agent_selection_context(session);
                if (context.size() > max_tool_bytes) throw std::invalid_argument(message("Selection context exceeds 64 KiB"));
                if (!context.empty()) {
                    if (selection_context && !Json::accept(context))
                        throw std::invalid_argument("Selection context must be valid JSON");
                    auto& text = prompt["text"].get_ref<std::string&>();
                    text.append("\n\nCurrent selection (JSON):\n").append(context);
                }
            }
            if (!command.images.empty()) prompt["images"] = command.images;
            messages.push_back(std::move(prompt));
            auto& catalog = request["tools"] = Json::array();
            for (const auto& info : state.tools) {
                if (info.effective == "deny") continue;
                auto& item = catalog.emplace_back();
                item["name"] = info.name;
                item["description"] = info.description;
                item["schema"] = tools.at(info.name).schema;
            }
        }
        auto line = encode(request);
        if (line.size() > max_line_bytes) throw std::invalid_argument(message("Reduce the attachments or tool descriptions"));
        active.emplace(Run{id, backends.at(selected.id).get(), chat, session.document().revision(),
            session.selection().revision(), detail::agent_image_count - command.images.size(),
            max_image_bytes - attachment_bytes});
        if (chat) {
            ++turn_sequence;
            history.append({"user", command.text, static_cast<int>(command.images.size())});
        }
        state.phase = "running";
        state.status = chat ? message("Working") : op == "login" ? message("Signing in") : op == "logout" ? message("Signing out") : message("Checking account");
        communicate([&] { active->backend->send(std::move(line)); });
    }

    std::string history_text(bool ok, const std::string& text) const {
        const auto& run = *active;
        if (ok) {
            // A view's metadata belongs to this provider turn, not the saved conversation.
            if (const auto* command = std::get_if<AgentViewportCommand>(&run.request)) {
                if (command->action == "fit") return message("Control viewport: Fit view");
                if (command->action == "pan") return message("Control viewport: Panned");
                if (command->action == "zoom") return message("Control viewport: Zoomed");
                if (command->action == "center") return message("Control viewport: Centered view");
                if (command->action == "frame") return message("Control viewport: Framed region");
                if (command->action == "orbit") return message("Control viewport: Orbited");
            } else if (const auto* render = std::get_if<ProjectRenderRequest>(&run.request)) {
                if (std::get<ProjectRender>(tools.at(run.tool).callback).overlays)
                    return render->overlays ? message("Render project: Captured with overlays") :
                        message("Render project: Captured without overlays");
            } else if (run.tool == "project_state" && tools.at(run.tool).builtin) {
                return message("Project state: Inspected current project");
            }
        }
        return tool_preview(run.tool, ok, text);
    }

    void result(bool ok, std::string text, std::string image = {}) {
        auto& run = *active;
        if (run.unloading) return;
        if (ok && !context_current()) {
            const auto& tool = tools.at(run.tool);
            if (tool.approval && tool.read_only) {
                ok = false;
                text = changed_context;
                image.clear();
            }
        }
        if (text.size() > max_tool_bytes) {
            ok = false;
            text = message("Tool result exceeds 64 KiB");
        }
        if (!ok) {
            text = agent_line(text);
            if (text.empty()) text = message("Tool request failed");
        }
        history.append({"tool", history_text(ok, text)});
        state.status = ok ? message("Working") : text;
        Json response{{"id", run.id}, {"op", "result"}, {"callId", run.call},
            {"ok", ok}, {"text", std::move(text)}};
        if (!image.empty()) response["image"] = std::move(image);
        auto line = encode(response);
        run.call.clear();
        run.tool.clear();
        run.request.emplace<ToolRequest>();
        run.completion.reset();
        run.job = {};
        run.backend->send(std::move(line));
    }

    bool context_current() const {
        return active->document == session.document().revision() && active->selection == session.selection().revision();
    }

    void record_context() {
        active->document = session.document().revision();
        active->selection = session.selection().revision();
    }

    template<class Request>
    const Request* pending_call() const {
        if (querying_policy || !active || active->unloading || !active->deferred || active->deferred->reply)
            return nullptr;
        return std::get_if<Request>(&active->request);
    }

    bool tool_context_current(std::string_view id) const {
        const auto* pending = pending_call<ToolRequest>();
        return pending && pending->call_id == id && !active->deferred->owner_command &&
            Clock::now() < active->deferred->deadline && context_current();
    }

    bool begin_tool_command(std::string_view id) {
        if (!tool_context_current(id) || !tools.at(active->tool).owns_edits()) return false;
        active->deferred->owner_command = true;
        return true;
    }

    void end_tool_command(std::string_view id) {
        const auto* pending = pending_call<ToolRequest>();
        if (pending && pending->call_id == id && std::exchange(active->deferred->owner_command, false) &&
                Clock::now() < active->deferred->deadline) record_context();
    }

    template<class Request>
    const Request* pending_view() const {
        const auto* pending = pending_call<Request>();
        if (communicating || !pending || Clock::now() >= active->deferred->deadline || !context_current()) return nullptr;
        return pending;
    }

    template<class Request>
    void complete(std::string_view id, bool ok, std::string payload) {
        const auto* pending = pending_call<Request>();
        if (!pending || pending->call_id != id) return;
        if (Clock::now() < active->deferred->deadline)
            active->deferred->reply.emplace(DeferredCall::Reply{ok, std::move(payload)});
        // Drain a queued provider disconnect first. Inline replies settle when start returns.
        if (!communicating) advance();
    }

    void render_result(std::string image) {
        std::size_t bytes;
        try {
            bytes = image_bytes(image);
        } catch (const std::invalid_argument& error) {
            return result(false, error.what());
        }
        if (bytes > active->image_bytes_left) return result(false, message("Images must total at most 8 MiB per turn"));
        --active->images_left;
        active->image_bytes_left -= bytes;
        result(true, "Project viewport captured", std::move(image));
    }

    void viewport_result(std::string state_json) {
        if (state_json.size() > max_tool_bytes) return result(false, message("Viewport state exceeds 64 KiB"));
        if (state_json.find('\0') != std::string::npos) return result(false, message("Invalid viewport state"));
        try {
            parse_object(state_json, 32, max_tool_bytes);
        } catch (const std::invalid_argument&) {
            return result(false, message("Viewport state must be a JSON object"));
        }
        result(true, std::move(state_json));
    }

    bool poll_deferred() {
        if (!std::holds_alternative<ToolRequest>(active->request) && !context_current()) {
            active->deferred.reset();
            result(false, changed_context);
        } else if (active->deferred->reply) {
            auto reply = std::move(*active->deferred->reply);
            active->deferred.reset();
            if (reply.ok && std::holds_alternative<ProjectRenderRequest>(active->request))
                render_result(std::move(reply.payload));
            else if (reply.ok && std::holds_alternative<AgentViewportCommand>(active->request))
                viewport_result(std::move(reply.payload));
            else result(reply.ok, std::move(reply.payload));
        } else {
            if (Clock::now() < active->deferred->deadline) return false;
            cancel_deferred();
            result(false, message("Tool request timed out"));
        }
        return true;
    }

    void execute(const Tool& tool, std::string arguments) {
        auto& run = *active;
        const auto* deferred = std::get_if<Deferred>(&tool.callback);
        if (deferred || !std::holds_alternative<ToolRequest>(run.request)) {
            state.status = localize("Running {tool}", {{"tool", tool_label(run.tool)}});
            std::visit([](auto& request) { request.call_id = detail::agent_id(); }, run.request);
            run.deferred.emplace(DeferredCall{Clock::now() + deferred_timeout});
            if (!deferred) return;
            try {
                deferred->start(std::get<ToolRequest>(run.request).call_id, arguments);
            } catch (...) {
                cancel_deferred();
                result(false, message("Tool callback failed"));
            }
            return;
        }
        if (const auto* work = std::get_if<Work>(&tool.callback)) {
            state.status = localize("Running {tool}", {{"tool", tool_label(run.tool)}});
            // The completion owns only its mailbox; cancellation or destruction can drop the run immediately.
            run.completion = std::make_shared<std::optional<JobResult<std::string>>>();
            run.job = session.jobs().submit<std::string>(
                [work = *work, args = std::move(arguments)](JobProgress& progress) { return work(args, progress); },
                [output = run.completion](JobResult<std::string> value) { output->emplace(std::move(value)); }, wake);
            return;
        }
        const auto previous = session.undo().state();
        const auto clears = session.undo().clear_count();
        bool ok = false;
        std::string text;
        try {
            // Isolate even a merge-keyed operator from the user's preceding undo step.
            std::optional<OperatorGroup> group;
            if (tool.owns_edits()) group.emplace(session.operators(), "Assistant: " + run.tool);
            text = std::get<Execute>(tool.callback)(arguments);
            ok = true;
        } catch (const Json::exception&) {
            text = message("Invalid tool arguments");
        } catch (const std::exception& error) {
            text = error.what();
        }
        if (tool.owns_edits()) {
            if (run.document != session.document().revision() && session.undo().state() != previous &&
                    clears == session.undo().clear_count() && session.undo().can_undo()) {
                edit = Edit{state.conversation, session.document().revision(), session.undo().state()};
            }
            record_context();
        }
        result(ok, std::move(text));
    }

    void stop(bool rejected) {
        // A rejection ends this turn. Returning it as a tool error would let the model try another operation.
        active->backend->send(encode({{"id", active->id}, {"op", "cancel"}}));
        if (rejected) {
            history.append({"tool", rejected_operation});
            finish("idle", {});
        } else finish("cancelled", message("Stopped"));
    }

    void execute_checked(const Tool& tool, std::string arguments, AgentToolInfo* grant = nullptr) {
        // A session grant skips the prompt, not the document and selection checks on approved operations.
        if (!context_current()) return result(false, changed_context);
        if (grant) {
            grant->rule = "allow";
            project_permission(*grant);
        }
        execute(tool, std::move(arguments));
    }

    void approve(AgentToolInfo* grant) {
        auto arguments = std::move(state.approval->arguments);
        state.approval.reset();
        state.phase = "running";
        execute_checked(tools.at(active->tool), std::move(arguments), grant);
    }

    void tool_call(Json& event) {
        auto& run = *active;
        if (!run.chat || !run.call.empty()) throw std::runtime_error("Unexpected assistant tool request");
        auto& id = event.at("callId").get_ref<std::string&>();
        auto& name = event.at("name").get_ref<std::string&>();
        if (run.calls.size() == max_calls) throw std::runtime_error("Assistant exceeded the tool call limit");
        if (id.empty() || id.size() > 256 || !run.calls.insert(id).second || !valid_tool_name(name))
            throw std::runtime_error("Invalid or repeated assistant tool request");
        run.call = std::move(id);
        run.tool = std::move(name);
        const auto found = tools.find(run.tool);
        if (found == tools.end()) return result(false, message("Tool is not registered"));
        const auto& tool = found->second;
        const auto& effective = tool_info(run.tool)->effective;
        if (effective == "deny") return result(false, message("Tool is blocked by the current permissions"));
        const auto& args = event.at("args");
        if (!args.is_object()) return result(false, message("Tool arguments must be a JSON object"));
        if (const auto* render = std::get_if<ProjectRender>(&tool.callback)) {
            bool overlays = render->overlays;
            if (!args.empty()) {
                if (!overlays) return result(false, message("Project rendering takes no arguments"));
                const auto option = args.find("overlays");
                if (args.size() != 1 || option == args.end() || !option->is_boolean())
                    return result(false, message("Project rendering accepts only a boolean overlays option"));
                overlays = option->get<bool>();
            }
            if (!run.images_left) return result(false, message("Use at most four images per turn"));
            if (run.image_bytes_left < 3) return result(false, message("Images must total at most 8 MiB per turn"));
            run.request.emplace<ProjectRenderRequest>().overlays = overlays;
        } else if (const auto* viewport = std::get_if<AgentViewportKind>(&tool.callback)) {
            try {
                run.request.emplace<AgentViewportCommand>(detail::parse_agent_viewport_command(*viewport, args));
            } catch (const std::invalid_argument& error) {
                return result(false, error.what());
            }
        }
        auto arguments = args.dump();
        const bool ask = effective == "ask";
        if (arguments.size() > (tool.approval || ask ? max_tool_bytes : max_arguments))
            return result(false, message("Tool arguments are too large"));
        if (!ask) {
            if (!tool.approval) return execute(tool, std::move(arguments));
            run.granted_arguments = std::move(arguments);
            return;
        }
        state.phase = "approval";
        state.status = message("Review this operation");
        state.approval = AgentApproval{detail::agent_id(), run.tool, std::move(arguments)};
    }

    bool poll_job() {
        auto& run = *active;
        auto& output = *run.completion;
        if (output) {
            if (output->cancelled) result(false, message("Processing cancelled"));
            else if (!output->value) result(false, std::move(output->error));
            else result(true, std::move(*output->value));
            return true;
        }
        const auto status = run.job.status();
        if (status.phase.empty()) return false;
        std::string line = agent_line(status.phase);
        if (std::isfinite(status.fraction)) line += " " + std::to_string(static_cast<int>(100 * status.fraction)) + "%";
        if (line == state.status) return false;
        state.status = std::move(line);
        return true;
    }

    void account(Json& event) {
        if (active->chat || active->account_received) throw std::runtime_error("Unexpected assistant account response");
        auto& models = event.at("models").get_ref<Json::array_t&>();
        std::vector<std::string> names;
        for (auto& model : models) {
            auto& name = model.get_ref<std::string&>();
            if (!name.empty() && detail::valid_agent_model(name)) names.push_back(std::move(name));
            if (names.size() == 512) break;
        }
        state.connected = event.at("connected").get<bool>();
        state.account = state.connected ? agent_line(event.value("account", ""), 256) : "";
        state.models = std::move(names);
        state.status = agent_line(event.value("message", ""));
        if (state.status.empty()) state.status = state.connected ? message("Connected") : message("Not connected");
        active->account_received = true;
    }

    bool receive(std::string_view line) {
        auto event = parse_object(line, 32, 128 * 1024);
        auto& run = *active;
        if (event.at("id") != run.id) return false;   // A cancelled request can still have events in flight.
        const auto& kind = event.at("event").get_ref<const std::string&>();
        if (kind == "delta") {
            if (!run.chat) throw std::runtime_error("Unexpected assistant reply");
            auto& text = event.at("text").get_ref<std::string&>();
            if (text.empty()) return false;
            run.reply_bytes += text.size();
            if (run.reply_bytes > detail::agent_reply_bytes) throw std::runtime_error("Assistant reply exceeded 256 KiB");
            history.delta(std::move(text));
        } else if (kind == "progress") {
            if (!run.call.empty() || run.account_received) return false;
            auto text = agent_line(event.at("text").get_ref<const std::string&>());
            if (text.empty() || text == state.status) return false;
            state.status = std::move(text);
        } else if (kind == "tool") tool_call(event);
        else if (kind == "account") account(event);
        else if (kind == "done") {
            if (!run.call.empty() || (!run.chat && !run.account_received))
                throw std::runtime_error("Incomplete assistant response");
            if (run.chat) state.connected = true;
            finish("idle", run.chat ? agent_line(event.value("text", "")) : std::move(state.status));
        } else if (kind == "error") {
            auto text = agent_line(event.value("text", ""));
            finish("error", text.empty() ? message("Assistant provider failed") : std::move(text));
        } else if (kind == "cancelled") finish("cancelled", message("Stopped"));
        else throw std::runtime_error("Unknown assistant event");
        return true;
    }

    void advance() {
        bool changed = false;
        if (active && communicate([&] {
            // A closed transport can deliver complete lines before surfacing the disconnect. Even an
            // unattended grant must wait for the same empty drain as a manual approval.
            do {
                auto batch = active->backend->drain();
                if (active->unloading) return;
                if (batch.empty()) {
                    if (active->granted_arguments.empty()) break;
                    execute_checked(tools.at(active->tool), std::exchange(active->granted_arguments, {}));
                    if (active->unloading) return;
                }
                for (const auto& line : batch) {
                    changed |= receive(line);
                    if (!active || active->unloading) return;
                }
            } while (state.approval || !active->granted_arguments.empty() ||
                (active->deferred && active->deferred->reply));
            if (active->completion) changed |= poll_job();
        })) changed = true;
        const bool undo = can_undo();
        if (changed || state.can_undo != undo) {
            state.can_undo = undo;
            ++state.revision;
        }
    }

    bool poll() {
        if (communicating || querying_policy) return false;
        advance();
        return std::exchange(polled, state.revision) != state.revision;
    }

    void dispatch(const AgentCommand& command) {
        require_outside_callback();
        const auto attachment_bytes = validate_command(command);
        const auto op = operation(command);
        if (approval_command(op)) {
            // Owner input can precede the next tick. A queued cancellation must win over a late click.
            if (state.approval && command.approval == state.approval->id) advance();
            if (!active || !state.approval || command.approval != state.approval->id)
                throw std::invalid_argument(message("This approval is no longer pending"));
            auto* grant = op == "allow" ? &*tool_info(active->tool) : nullptr;
            if (grant && (state.access != "standard" || grant->always_ask))
                throw std::invalid_argument(message("This operation requires approval every time"));
            communicate([&] {
                if (op == "reject") stop(true);
                else approve(grant);
            });
        } else if (op == "cancel") {
            if (!active) throw std::invalid_argument(message("No assistant request is running"));
            communicate([&] { stop(false); });
        } else {
            require_idle();
            if (permission_command(op)) {
                if (!change_permissions(command)) return;
            } else if (op == "send" || op == "status" || op == "login" || op == "logout") {
                start(op, command, attachment_bytes);
            } else local(op, command);
        }
        state.can_undo = can_undo();
        ++state.revision;
    }

    void local(std::string_view op, const AgentCommand& command) {
        if (op == "configure") {
            provider(command.provider);
            if (state.provider != command.provider) {
                state.provider = command.provider;
                state.connected = false;
                state.account.clear();
                state.models.clear();
            }
            state.model = command.model;
        } else if (op == "switch") {
            ++turn_sequence;
            history.select(command.conversation);
        } else if (op == "new" || op == "branch") {
            ++turn_sequence;
            history.create(op == "branch");
        } else if (op == "undo") {
            if (!can_undo()) throw std::invalid_argument(message("There is no unchanged assistant edit to undo"));
            CallbackScope scope(communicating);   // Undo notifies document listeners synchronously.
            session.undo().undo();
            edit.reset();
            history.append({"tool", undone_edit});
        }
        state.phase = "idle";
        if (op == "help") state.status = "/new · /branch · /status · /login · /logout · /undo · /help";
        else {
            state.status.clear();
            history.save();
        }
    }
};

AgentSession::AgentSession(Session& session, AgentOptions options)
    : impl_(std::make_unique<Impl>(session, std::move(options))) {
    ++session.agent_count_;
}

AgentSession::~AgentSession() {
    impl_->shutdown();
    --impl_->session.agent_count_;
}

const AgentSnapshot& AgentSession::snapshot() const { return impl_->state; }
bool AgentSession::poll() { return impl_->poll(); }
void AgentSession::dispatch(const AgentCommand& command) { impl_->dispatch(command); }
void AgentSession::cancel_chat() {
    if (impl_->active && impl_->active->chat) impl_->dispatch({"cancel"});
}
std::uint64_t AgentSession::turn_id() const { return impl_->turn_sequence; }

bool AgentSession::allows_command(const ActionPresentation& action) const { return impl_->allows_command(action); }
void AgentSession::register_tool(AgentTool tool) { impl_->add_tool(std::move(tool)); }

void AgentSession::register_deferred_tool(AgentTool definition,
        std::function<void(std::string_view, std::string_view)> start, std::function<void(std::string_view)> cancel) {
    impl_->add_tool(std::move(definition), false, Deferred{std::move(start), std::move(cancel)});
}

void AgentSession::complete_tool(std::string_view call_id, bool ok, std::string text) {
    impl_->complete<ToolRequest>(call_id, ok, std::move(text));
}

bool AgentSession::tool_context_current(std::string_view call_id) const {
    return impl_->tool_context_current(call_id);
}

std::string_view AgentSession::pending_project_render() const {
    if (const auto* request = impl_->pending_view<ProjectRenderRequest>()) return request->call_id;
    return {};
}

bool AgentSession::project_render_overlays() const {
    const auto* request = impl_->pending_view<ProjectRenderRequest>();
    return request && request->overlays;
}

void AgentSession::complete_project_render(std::string_view call_id, std::string image_url) {
    impl_->complete<ProjectRenderRequest>(call_id, true, std::move(image_url));
}

void AgentSession::fail_project_render(std::string_view call_id, std::string error) {
    impl_->complete<ProjectRenderRequest>(call_id, false, std::move(error));
}

const AgentViewportCommand* AgentSession::pending_viewport_command() const {
    return impl_->pending_view<AgentViewportCommand>();
}

void AgentSession::complete_viewport_command(std::string_view call_id, std::string state_json) {
    impl_->complete<AgentViewportCommand>(call_id, true, std::move(state_json));
}

void AgentSession::fail_viewport_command(std::string_view call_id, std::string error) {
    impl_->complete<AgentViewportCommand>(call_id, false, std::move(error));
}

bool AgentSession::begin_tool_command(std::string_view call_id) { return impl_->begin_tool_command(call_id); }
void AgentSession::end_tool_command(std::string_view call_id) { impl_->end_tool_command(call_id); }
void AgentSession::unregister_tool(std::string_view name) { impl_->remove_tool(name); }

void AgentSession::register_backend(AgentProvider provider, std::unique_ptr<AgentBackend> backend) {
    impl_->require_idle();
    if (!backend || !detail::valid_agent_id(provider.id) || provider.label.empty() ||
            agent_line(provider.label, 128) != provider.label) throw std::invalid_argument("Invalid assistant backend");
    if (impl_->backends.size() >= 64) throw std::invalid_argument("Register at most 64 assistant providers");
    if (!impl_->backends.emplace(provider.id, std::move(backend)).second)
        throw std::invalid_argument("Assistant provider already registered");
    impl_->state.providers.push_back(std::move(provider));
    ++impl_->state.revision;
}

} // namespace rmlui_visual
