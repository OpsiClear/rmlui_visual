#include "agent_builtin_tools.hpp"
#include "agent_history.hpp"

#include <rmlui_visual/session.hpp>
#include <rmlui_visual/locale.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Decoder = std::function<OperatorParams(std::string_view)>;

constexpr std::size_t max_values = 32768;

std::string schema_for(Json properties) {
    auto required = Json::array();
    for (auto it = properties.begin(); it != properties.end(); ++it) required.push_back(it.key());
    return Json{{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)},
        {"additionalProperties", false}}.dump();
}

Json arguments(std::string_view input, std::size_t count) {
    static constexpr int max_arg_json_depth = 64;
    const Json::parser_callback_t depth_guard = [](int depth, Json::parse_event_t, Json&) {
        if (depth > max_arg_json_depth) throw std::invalid_argument("Unexpected tool arguments");
        return true;
    };
    auto args = Json::parse(input, depth_guard, false);
    if (!args.is_object() || args.size() != count) throw std::invalid_argument("Unexpected tool arguments");
    return args;
}

std::string object_summary(const Document& document, const Selection* selection) {
    Json summary{{"count", selection ? selection->size() : document.size()}};
    auto& objects = summary["objects"] = Json::array();
    // Leave room for six-byte JSON escapes under the result limit. Never return a partial object ID.
    std::size_t remaining = 8192;
    bool truncated = false;
    auto field = [&](Json& row, const char* key, std::string_view text) {
        if (text.size() > remaining) {
            truncated = true;
            return;
        }
        row[key] = text;
        remaining -= text.size();
    };
    if (selection) field(summary, "primary", selection->primary());
    auto collect = [&](const auto& visit, const std::vector<std::string>& ids) -> bool {
        for (const auto& id : ids) {
            if (objects.size() == 64 || id.size() > remaining) return false;
            Json row;
            field(row, "id", id);
            if (selection && !document.contains(id)) {
                row["missing"] = true;
            } else {
                field(row, "type", document.type(id));
                const auto* value = document.get(id, object_name_property);
                if (const auto* name = value ? std::get_if<std::string>(value) : nullptr) field(row, "name", *name);
            }
            objects.push_back(std::move(row));
            if (!selection && !visit(visit, document.children(id))) return false;
        }
        return true;
    };
    const bool complete = collect(collect, selection ? selection->objects() : document.roots());
    summary["truncated"] = !complete || truncated;
    return summary.dump();
}

std::string host_project_state(const std::function<std::string()>& read) {
    std::string result;
    try {
        result = read();
    } catch (const std::exception&) {
        // A host's diagnostics can include private paths. Only its explicit metadata goes to the provider.
        throw std::runtime_error("Could not read the project state");
    }
    if (result.size() > 64 * 1024) throw std::runtime_error("Project state exceeds 64 KiB");
    const auto start = result.find_first_not_of(" \n\r\t");
    if (start == std::string::npos || result[start] != '{' || result.find('\0') != std::string::npos ||
            !Json::accept(result))
        throw std::runtime_error("Project state must be a JSON object");
    return result;
}

std::string numeric_statistics(std::string_view input, JobProgress& progress) {
    const auto report = [&](double fraction, const char* phase) {
        if (progress.cancelled()) throw std::runtime_error(message("Statistics cancelled"));
        progress.report(fraction, phase);
    };
    report(0, message("Reading values"));
    const auto args = arguments(input, 1);
    const auto values = args.find("values");
    if (values == args.end() || !values->is_array() || values->empty() || values->size() > max_values)
        throw std::invalid_argument(message("Supply between 1 and 32768 numbers"));
    report(0.25, message("Checking values"));
    double low = std::numeric_limits<double>::infinity(), high = -low;
    for (const auto& value : *values) {
        if (!value.is_number()) throw std::invalid_argument(message("Each value must be a finite number"));
        const double x = value.get<double>();
        low = std::min(low, x);
        high = std::max(high, x);
    }
    double mean = low, deviation = 0;
    if (low != high) {
        report(0.5, message("Computing mean"));
        // Scale by a power of two to avoid overflow even for opposite extremes. Compensate the sum
        // so small readings between cancelling large values still contribute to the mean.
        const double magnitude = std::max(std::abs(low), std::abs(high));
        const double scale = std::scalbn(1.0, std::ilogb(magnitude));
        double sum = 0, correction = 0;
        for (const auto& value : *values) {
            const double x = value.get<double>() / scale;
            const double next = sum + x;
            correction += std::abs(sum) >= std::abs(x) ? (sum - next) + x : (x - next) + sum;
            sum = next;
        }
        const auto count = static_cast<double>(values->size());
        const double center = (sum + correction) / count;
        mean = std::clamp(center * scale, low, high);
        report(0.75, message("Computing deviation"));
        double residual = 0, squares = 0;
        for (const auto& value : *values) {
            const double delta = value.get<double>() / scale - center;
            residual += delta;
            squares += delta * delta;
        }
        const double variance = (squares - residual * residual / count) / count;
        deviation = std::min(magnitude, std::sqrt(std::max(0.0, variance)) * scale);
    }
    report(1, message("Statistics complete"));
    return Json{{"count", values->size()}, {"min", low}, {"max", high}, {"mean", mean}, {"stddev", deviation}}.dump();
}

std::optional<ActionTarget> operator_target(Session& session, std::string_view id, const ActionContext& context = {}) {
    const auto op = session.operators().describe(id);
    if (!op || !op->declared) return {};
    return session.actions().capture_action(id, context);
}

AgentTool operator_tool(Session& session, ActionTarget target, std::string_view name, std::string_view description,
        std::string_view schema, Decoder decode) {
    if (schema.empty() != !decode) throw std::invalid_argument("Supply both an operator schema and a decoder");
    auto execute = [&session, target = std::move(target), decode = std::move(decode)](std::string_view input) {
        OperatorParams params;
        if (decode) params = decode(input);
        else arguments(input, 0);
        const auto before = session.document().revision();
        auto result = session.operators().run_captured(target, params, ActionTrigger::Agent);
        if (!result) throw std::runtime_error(result.reason);
        return Json{{"changed", session.document().revision() != before}, {"created", std::move(result.created)}}.dump();
    };
    return {std::string(name), std::string(description), std::string(schema.empty() ? detail::empty_agent_schema : schema),
        true, std::move(execute), {}};
}

std::string take_text(Json& args, const char* key) {
    const auto it = args.find(key);
    if (it == args.end() || !it->is_string()) throw std::invalid_argument(std::string("Expected text for ") + key);
    auto& text = it->get_ref<std::string&>();
    if (text.find_first_not_of(' ') == std::string::npos ||
            std::any_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; }))
        throw std::invalid_argument(std::string("Expected nonblank single-line text for ") + key);
    return std::move(text);
}

OperatorParams scene_parameters(std::string_view input, bool rename) {
    auto args = arguments(input, rename ? 2 : 1);
    OperatorParams params;
    params.emplace("name", take_text(args, "name"));
    if (rename) params.emplace("object", take_text(args, "object"));
    return params;
}

bool editor_command(const ActionPresentation& action) {
    const auto& definition = action.definition;
    const std::string_view id = definition.id;
    // Dedicated tools and assistant undo carry their own grants and scope. File, account and installation
    // controls do not belong to the editor command surface, even when placed in the command palette.
    if (id == add_object_operator || id == rename_object_operator || id == "edit.undo" || id == "edit.redo")
        return false;
    for (auto rest = id; !rest.empty();) {
        const auto end = rest.find('.');
        const auto part = rest.substr(0, end);
        if (part == "agent" || part == "assistant" || part == "settings" || part == "permissions" ||
                part == "provider" || part == "credentials" || part == "extensions" || part == "recent" ||
                part == "file" || part == "shell" || part == "terminal" || part == "admin" ||
                part == "exit" || part == "quit" || part == "shutdown") return false;
        if (end == std::string_view::npos) break;
        rest.remove_prefix(end + 1);
    }
    return definition.parameterized || std::any_of(definition.placements.begin(), definition.placements.end(),
        [](const ActionPlacement& item) { return item.surface == "palette" || item.surface == editor_title_actions; });
}

ActionContext command_context(const Session& session) {
    auto context = session.extensions().action_context(editor_action_view);
    if (context.item.empty()) context.item = session.selection().primary();
    return context;
}

// The turn's baseline follows assistant edits, but a listed command must retain its original targets.
// A selection can change even when its primary (the editor's context item) stays the same.
struct CommandPage {
    std::function<bool(const ActionPresentation&)> include;
    ActionContext editor;
    std::string sequence;
    std::uint64_t selection = 0, timeline_selection = 0, clears = 0;

    void capture(const Session& session) {
        editor = command_context(session);
        sequence = session.timeline().sequence();
        selection = session.selection().revision();
        timeline_selection = session.timeline().selection().revision();
        clears = session.undo().clear_count();
    }

    bool current(const Session& session) const {
        return selection == session.selection().revision() && clears == session.undo().clear_count() &&
            timeline_selection == session.timeline().selection().revision() && sequence == session.timeline().sequence() &&
            editor == command_context(session);
    }
};

void add_command_tools(std::vector<AgentTool>& tools, Session& session, AgentActionCatalog* commands,
        std::function<bool(const ActionPresentation&)> filter) {
    const auto page = std::make_shared<CommandPage>();
    page->include = [&session, filter = std::move(filter)](const ActionPresentation& action) {
        return editor_command(action) && !session.keys().truthy(ctx_modal_open) && (!filter || filter(action));
    };
    const auto bind = [&](auto catalog) {
        auto list = AgentActionCatalog::list_tool();
        list.execute = [&session, catalog, page](std::string_view arguments) {
            page->capture(session);
            return catalog->list(session.actions(), arguments, page->editor, &session.operators(), page->include);
        };
        tools.push_back(std::move(list));
        auto run = AgentActionCatalog::run_tool();
        run.execute = [&session, catalog, page](std::string_view arguments) {
            if (!page->current(session)) {
                catalog->clear();
                throw std::runtime_error("List commands again for the current editor and selection");
            }
            return catalog->invoke(session.actions(), arguments, &session.operators(), page->include);
        };
        tools.push_back(std::move(run));
    };
    // AgentSession owns and clears its catalog each turn. Standalone tool pairs share their own catalog.
    if (commands) bind(commands);
    else bind(std::make_shared<AgentActionCatalog>());
}

} // namespace

AgentTool agent_action_tool(Session& session, std::string_view action_id, std::string_view name,
        std::string_view description, const ActionContext& context) {
    auto target = session.actions().capture_action(action_id, context);
    if (!target) throw std::invalid_argument("Unknown agent action: " + std::string(action_id));
    auto execute = [&session, target = std::move(*target)](std::string_view input) {
        arguments(input, 0);
        if (!session.actions().invoke(target, ActionTrigger::Agent)) throw std::runtime_error("Action is not available");
        return std::string(R"({"invoked":true})");
    };
    return {std::string(name), std::string(description), detail::empty_agent_schema, true, std::move(execute), {}};
}

AgentTool agent_operator_tool(Session& session, std::string_view operator_id, std::string_view name,
        std::string_view description, std::string_view schema, Decoder decode, const ActionContext& context) {
    auto target = operator_target(session, operator_id, context);
    if (!target) throw std::invalid_argument("Unknown agent operator: " + std::string(operator_id));
    return operator_tool(session, std::move(*target), name, description, schema, std::move(decode));
}

std::vector<AgentTool> default_agent_tools(Session& session) {
    return detail::builtin_agent_tools(session, true);
}

std::vector<AgentTool> detail::builtin_agent_tools(Session& session, bool document_tools, AgentActionCatalog* commands,
        std::function<bool(const ActionPresentation&)> command_filter, std::function<std::string()> project_state) {
    std::vector<AgentTool> tools;
    tools.reserve(document_tools ? 7 : project_state ? 2 : 1);
    if (document_tools) {
        tools.push_back({"document_summary", "Share up to 64 object IDs, types and names in document order.",
            detail::empty_agent_schema, true, [&session](std::string_view input) {
                arguments(input, 0);
                return object_summary(session.document(), nullptr);
            }, {}});
        tools.back().read_only = true;
    }
    if (document_tools || project_state) {
        tools.push_back({"project_state", project_state ? "Read the current project's state from the host." :
            "Read the current project revision, changes, undo availability, selection, active timeline and up to "
            "64 visible object IDs, types and parent relationships. Does not include names or property values.",
            detail::empty_agent_schema, true, [&session, read = std::move(project_state)](std::string_view input) {
                arguments(input, 0);
                return read ? host_project_state(read) : agent_project_state(session);
            }, {}});
        tools.back().read_only = true;
    }
    tools.push_back({"numeric_statistics", "Compute count, min, max, mean and population standard deviation (stddev).",
        schema_for({{"values", {{"type", "array"}, {"items", {{"type", "number"}}},
            {"minItems", 1}, {"maxItems", max_values}}}}), false, {}, numeric_statistics});
    if (!document_tools) return tools;
    const Json text{{"type", "string"}, {"minLength", 1}};
    if (auto target = operator_target(session, add_object_operator)) {
        tools.push_back(operator_tool(session, std::move(*target), "add_cube",
            "Add a cube with a nonblank, single-line name and return its created ID.",
            schema_for({{"name", text}}), [](std::string_view input) { return scene_parameters(input, false); }));
    }
    if (auto target = operator_target(session, rename_object_operator)) {
        tools.push_back(operator_tool(session, std::move(*target), "rename_object",
            "Rename one object by its exact object ID. Provide a nonblank, single-line name.",
            schema_for({{"object", text}, {"name", text}}),
            [](std::string_view input) { return scene_parameters(input, true); }));
    }
    add_command_tools(tools, session, commands, std::move(command_filter));
    return tools;
}

std::string agent_project_state(const Session& session) {
    const auto& document = session.document();
    const auto& selection = session.selection();
    const auto& undo = session.undo();
    Json state{{"revision", document.revision()}, {"modified", undo.modified()}, {"canUndo", undo.can_undo()},
        {"canRedo", undo.can_redo()}, {"count", document.size()}, {"rootCount", document.roots().size()}};

    // A portable ID is at most 128 ASCII bytes, with no path separators or JSON escapes. Four IDs
    // per row (including the selection list) leave ample space for metadata within the 64 KiB limit.
    constexpr std::size_t limit = 64;
    const auto visible_type = [&](std::string_view id) -> std::string_view {
        if (!detail::valid_agent_id(id)) return {};
        const auto type = document.type(id);
        return detail::valid_agent_id(type) && session.types().shown(type) ? type : std::string_view{};
    };
    auto& objects = state["objects"] = Json::array();
    // Bound the walk even if the document consists almost entirely of hidden subtrees.
    std::size_t visited = 0;
    const auto collect = [&](const auto& self, const std::vector<std::string>& ids, std::string_view parent) -> void {
        for (const auto& id : ids) {
            if (objects.size() == limit || visited == 4 * limit) return;
            ++visited;
            const auto type = visible_type(id);
            if (type.empty()) continue;
            const auto& children = document.children(id);
            objects.push_back({{"id", id}, {"type", type}, {"parent", parent},
                {"childCount", children.size()}, {"selected", selection.contains(id)}});
            if (!children.empty()) self(self, children, id);
        }
    };
    collect(collect, document.roots(), "");

    // The primary can be outside both bounded lists. Apply the same outliner ancestry rule to it.
    const auto visible_target = [&](std::string_view id) {
        if (id.empty() || !document.contains(id)) return false;
        for (; !id.empty(); id = document.parent(id))
            if (visible_type(id).empty()) return false;
        return true;
    };
    const auto primary = selection.primary();
    auto& active = state["selection"];
    active["count"] = selection.size();
    active["revision"] = selection.revision();
    const bool show_primary = visible_target(primary);
    active["primary"] = show_primary ? primary : std::string_view{""};
    auto& ids = active["objects"] = Json::array();
    for (std::size_t i = 0; i < std::min(selection.size(), limit); ++i) {
        const auto& id = selection.objects()[i];
        if (id == primary ? show_primary : visible_target(id)) ids.push_back(id);
    }
    active["truncated"] = ids.size() != selection.size();
    state["truncated"] = objects.size() != document.size() || ids.size() != selection.size();

    const auto& timeline = session.timeline();
    if (timeline.attached() && visible_target(timeline.sequence())) {
        const auto& transport = timeline.transport();
        auto& view = state["timeline"];
        view = {{"sequence", timeline.sequence()}, {"timeFlicks", transport.playhead().flicks},
            {"playing", transport.playing()}, {"loop", transport.loop()}, {"flicksPerSecond", flicks_per_second},
            {"selectedCount", timeline.selection().size()}};
        if (const auto& range = transport.range()) {
            view["startFlicks"] = range->start.flicks;
            view["durationFlicks"] = range->duration.flicks;
            view["rateNumerator"] = range->rate.numerator;
            view["rateDenominator"] = range->rate.denominator;
        }
    }
    return state.dump();
}

std::string agent_selection_context(const Session& session) {
    return object_summary(session.document(), &session.selection());
}

namespace {

std::size_t image_size(std::uintmax_t size) {
    if (size > 8 * 1024 * 1024) throw std::invalid_argument(message("Choose an image no larger than 8 MiB"));
    if (size < 3) throw std::invalid_argument(message("Choose a PNG or JPEG file"));
    return static_cast<std::size_t>(size);
}

// Only the final block may contain fewer than three bytes in its last group.
void append_image_block(std::string& url, const unsigned char* bytes, std::size_t count, std::size_t size) {
    constexpr unsigned char png[] = {137, 80, 78, 71, 13, 10, 26, 10};
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (url.empty()) {
        const bool is_png = count >= sizeof(png) && std::equal(std::begin(png), std::end(png), bytes);
        if (!is_png && !(bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff))
            throw std::invalid_argument(message("Choose a PNG or JPEG file"));
        const std::string_view prefix = is_png ? "data:image/png;base64," : "data:image/jpeg;base64,";
        url.reserve(prefix.size() + ((size + 2) / 3) * 4);
        url += prefix;
    }
    for (std::size_t i = 0; i < count; i += 3) {
        const unsigned a = bytes[i], b = i + 1 < count ? bytes[i + 1] : 0, c = i + 2 < count ? bytes[i + 2] : 0;
        url += alphabet[a >> 2];
        url += alphabet[((a & 3) << 4) | (b >> 4)];
        url += i + 1 < count ? alphabet[((b & 15) << 2) | (c >> 6)] : '=';
        url += i + 2 < count ? alphabet[c & 63] : '=';
    }
}

} // namespace

std::string encode_agent_image(std::string_view bytes) {
    const auto size = image_size(bytes.size());
    std::string url;
    append_image_block(url, reinterpret_cast<const unsigned char*>(bytes.data()), size, size);
    return url;
}

std::string read_agent_image(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) throw std::invalid_argument(message("Choose a PNG or JPEG file"));
    const auto file_size = std::filesystem::file_size(path, error);
    if (error) throw std::runtime_error(message("Could not read the image"));
    const auto size = image_size(file_size);
    std::ifstream input(path, std::ios::binary);
    std::array<unsigned char, 3 * 4096> bytes;
    std::string url;
    for (auto left = size; left;) {
        const auto count = std::min(left, bytes.size());
        if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(count)))
            throw std::runtime_error(message("Could not read the image"));
        append_image_block(url, bytes.data(), count, size);
        left -= count;
    }
    if (input.peek() != std::char_traits<char>::eof() || input.bad())
        throw std::runtime_error(message("The image changed while it was being read"));
    return url;
}

} // namespace rmlui_visual
