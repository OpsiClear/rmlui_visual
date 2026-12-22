#include <rmlui_visual/agent_actions.hpp>

#include "agent_history.hpp"

#include <rmlui_visual/detail/operator_json.hpp>
#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/search_text.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
constexpr std::size_t max_bytes = 64 * 1024;
constexpr std::size_t page_size = 64;
constexpr auto unavailable = "Command is not available; list commands again";

Json command_arguments(std::string_view input) {
    if (input.size() > max_bytes || input.find('\0') != std::string_view::npos)
        throw std::invalid_argument("Invalid command arguments");
    auto args = Json::parse(input, [](int depth, Json::parse_event_t, Json&) {
        if (depth > 5) throw std::invalid_argument("Command arguments are too deeply nested");
        return true;
    }, false);
    if (!args.is_object()) throw std::invalid_argument("Expected a command argument object");
    return args;
}

bool matches(const ActionDefinition& definition, const std::vector<std::string_view>& terms) {
    if (terms.empty()) return true;
    const auto text = fold_search_text(definition.id + " " + definition.title + " " + definition.category);
    return std::all_of(terms.begin(), terms.end(), [&](auto word) { return text.find(word) != std::string::npos; });
}

Json command_json(const ActionPresentation& action, const std::optional<OperatorDescription>& op) {
    const auto& definition = action.definition;
    Json row{{"id", definition.id}, {"title", detail::agent_line(definition.title)},
        {"category", detail::agent_line(definition.category)}, {"enabled", action.status.enabled},
        {"checked", action.status.checked}};
    if (op) {
        row["description"] = detail::agent_line(op->description);
        auto& fields = row["parameters"] = Json::array();
        for (const auto& parameter : op->parameters) {
            Json field{{"name", parameter.name}, {"type", parameter_type_name(parameter.type)},
                {"description", detail::agent_line(parameter.description)}, {"required", parameter.required}};
            if (!parameter.choices.empty()) field["choices"] = parameter.choices;
            fields.push_back(std::move(field));
        }
    }
    return row;
}

Blob inline_blob(const Json& value, BlobDType dtype, std::vector<std::uint64_t> shape, std::string mime) {
    const auto& data = value.at("data");
    if (!data.is_array() || value.size() != 2u + value.contains("dtype") + value.contains("shape") + value.contains("mime"))
        throw std::invalid_argument("Supply inline blob bytes and optional dtype, shape and mime");
    std::vector<std::uint8_t> bytes;
    bytes.reserve(data.size());
    for (const auto& item : data) {
        const auto byte = operator_json::read_integer(item);
        if (byte < 0 || byte > 255) throw std::invalid_argument("Expected a byte between 0 and 255");
        bytes.push_back(static_cast<std::uint8_t>(byte));
    }
    return Blob::from_bytes(std::move(bytes), dtype, std::move(shape), std::move(mime));
}

DocumentValue parameter_value(const Json& value, std::optional<ParameterType> type) {
    if (!type) throw std::invalid_argument("Unknown operator parameter");
    if (value.is_object() && *type != ParameterType::Blob && value.size() != (*type == ParameterType::Transform ? 4u : 2u))
        throw std::invalid_argument("Unexpected fields in operator value");
    auto result = operator_json::read_value(value, type, inline_blob);
    if (const auto* time = std::get_if<Time>(&result); time && !within_time_limit(*time))
        throw std::invalid_argument("Time is out of range");
    if (const auto* ref = std::get_if<Ref>(&result); ref && ref->id.empty())
        throw std::invalid_argument("Expected an object reference");
    return result;
}

std::string operator_result(OperatorResult result, bool changed) {
    // Reserve room for JSON escapes. A large creation must not turn into a failed tool after committing.
    std::size_t budget = 8192;
    std::size_t count = 0;
    for (const auto& id : result.created) {
        if (count == page_size || id.size() > budget) break;
        budget -= id.size();
        ++count;
    }
    Json reply{{"invoked", true}, {"changed", changed}};
    if (count != result.created.size()) {
        result.created.resize(count);
        reply["truncated"] = true;
    }
    reply["created"] = std::move(result.created);
    return reply.dump();
}

} // namespace

AgentTool AgentActionCatalog::list_tool() {
    AgentTool tool{"list_commands", "List available workbench commands by ID, title or category. Repeat with the same query "
        "and nextOffset as offset for another page. Only the latest page in this turn can be invoked. List again "
        "after changing editor or selection. Enabled is the status without parameters; supplying declared operator "
        "parameters can enable a command.",
        R"({"type":"object","properties":{"query":{"type":"string"},"offset":{"type":"integer","minimum":0}},"required":[],"additionalProperties":false})",
        true};
    tool.read_only = true;
    return tool;
}

AgentTool AgentActionCatalog::run_tool() {
    AgentTool tool{"run_command", "Invoke one command from the latest list_commands page. Opening a panel or starting "
        "work does not mean a job has finished.",
        R"({"type":"object","properties":{"id":{"type":"string","minLength":1},"params":{"type":"object",)"
        R"("description":"Only listed parameters. Use scalars, #RRGGBB or #RRGGBBAA for color, [x,y,z] for vec3, )"
        R"(or objects tagged with $type: transform (translation, rotation, scale vectors), ref (id), time (flicks), )"
        R"(blob (data byte array, optional dtype, shape, mime)."}},"required":["id"],"additionalProperties":false})",
        true};
    tool.no_session_grant = true;
    return tool;
}

void AgentActionCatalog::clear() {
    actions_ = nullptr;
    operators_ = nullptr;
    commands_.clear();
}

std::string AgentActionCatalog::list(const ActionRegistry& actions, std::string_view arguments,
        const ActionContext& context, const OperatorRegistry* operators,
        const std::function<bool(const ActionPresentation&)>& include) {
    clear();
    const auto args = command_arguments(arguments);
    std::string query;
    std::int64_t offset = 0;
    for (const auto& [key, value] : args.items()) {
        if (key == "query" && value.is_string()) query = fold_search_text(value.get_ref<const std::string&>());
        else if (key == "offset") offset = operator_json::read_integer(value);
        else throw std::invalid_argument("Expected optional query text and an offset");
    }
    if (offset < 0) throw std::invalid_argument("Expected a nonnegative offset");
    const auto terms = search_words(query);
    std::string page = R"({"commands":[)";
    std::int64_t position = 0;
    std::optional<std::int64_t> next;
    actions.visit_visible(context, [&](const ActionPresentation& action, ActionTarget target) {
        const auto& definition = action.definition;
        if (!matches(definition, terms) || (include && !include(action))) return true;
        std::optional<OperatorDescription> op;
        if (definition.parameterized) {
            if (!operators) return true;
            op = operators->describe(definition.id);
            if (!op || !op->declared) return true;
        }
        if (position++ < offset) return true;
        // Never split an ID or a parameter declaration across pages. Leave room for the cursor and delimiters.
        const auto row = command_json(action, op).dump();
        if (row.size() > max_bytes - 64) return true;
        if (commands_.size() == page_size || page.size() + row.size() > max_bytes - 48) {
            next = position - 1;
            return false;
        }
        if (!commands_.empty()) page += ',';
        page += row;
        commands_.push_back({std::move(target), definition.parameterized});
        return true;
    });
    page += ']';
    if (next) page += R"(,"nextOffset":)" + std::to_string(*next);
    page += '}';
    actions_ = &actions;
    operators_ = operators;
    return page;
}

std::string AgentActionCatalog::invoke(const ActionRegistry& actions, std::string_view arguments,
        OperatorRegistry* operators, const std::function<bool(const ActionPresentation&)>& include) {
    const auto args = command_arguments(arguments);
    const auto id = args.find("id");
    const auto params = args.find("params");
    if (id == args.end() || !id->is_string() || id->get_ref<const std::string&>().empty() ||
            args.size() != (params == args.end() ? 1u : 2u) || (params != args.end() && !params->is_object()))
        throw std::invalid_argument("Supply a command ID and optional parameters");
    const auto& name = id->get_ref<const std::string&>();
    const auto command = std::find_if(commands_.begin(), commands_.end(), [&](const auto& item) {
        return item.target.id() == name;
    });
    if (actions_ != &actions || command == commands_.end()) throw std::runtime_error(unavailable);
    const auto& target = command->target;
    if (include) {
        const auto current = actions.present_action(target);
        if (!current || !include(*current)) throw std::runtime_error(unavailable);
    }
    if (!command->parameterized) {
        if (params != args.end() && !params->empty()) throw std::invalid_argument("This command takes no parameters");
        if (!actions.invoke(target, ActionTrigger::Agent)) throw std::runtime_error(unavailable);
        return R"({"invoked":true})";
    }
    if (!operators || operators != operators_) throw std::runtime_error(unavailable);
    const auto op = operators->describe(name);
    if (!op || !op->declared) throw std::runtime_error(unavailable);
    OperatorParams values;
    try {
        values = operator_json::read_params(args, op, parameter_value);
    } catch (const Json::exception&) {
        throw std::invalid_argument("Invalid operator parameter value");
    }
    const auto revision = operators->document().revision();
    auto result = operators->run_captured(target, values, ActionTrigger::Agent);
    if (!result) throw std::runtime_error("Command is not available with these parameters");
    return operator_result(std::move(result), revision != operators->document().revision());
}

} // namespace rmlui_visual
