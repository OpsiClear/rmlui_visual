#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <set>
#include <stdexcept>
#include <utility>
#include <variant>

namespace rmlui_visual {

namespace {

static_assert(std::variant_size_v<DocumentValue> == 10,
    "A new DocumentValue alternative needs a ParameterType value and a case in has_type");

bool has_type(ParameterType type, const DocumentValue& value) {
    switch (type) {
    case ParameterType::Bool: return std::holds_alternative<bool>(value);
    case ParameterType::Integer: return std::holds_alternative<std::int64_t>(value);
    case ParameterType::Real: return std::holds_alternative<double>(value);
    case ParameterType::String: return std::holds_alternative<std::string>(value);
    case ParameterType::Vec3: return std::holds_alternative<Vec3>(value);
    case ParameterType::Transform: return std::holds_alternative<Transform>(value);
    case ParameterType::Color: return std::holds_alternative<DocumentColor>(value);
    case ParameterType::Ref: return std::holds_alternative<Ref>(value);
    case ParameterType::Time: return std::holds_alternative<Time>(value);
    case ParameterType::Blob: return std::holds_alternative<Blob>(value);
    }
    return false;
}

// Only called once the value is known to have the parameter's type.
bool is_choice(const OperatorParameter& parameter, const DocumentValue& value) {
    if (parameter.choices.empty()) return true;
    const auto& text = std::get<std::string>(value);
    return std::find(parameter.choices.begin(), parameter.choices.end(), text) != parameter.choices.end();
}

const OperatorParameter* find_parameter(const OperatorDescription& description, std::string_view name) {
    for (const auto& parameter : description.parameters)
        if (parameter.name == name) return &parameter;
    return nullptr;
}

constexpr auto unavailable = message("The operator is not available.");

// Calls the poll. A poll is a query, so an exception from it disables the operator with the unavailable reason, and
// its message goes to error for the host's log.
ActionStatus guarded_poll(const OperatorRegistry::Poll& poll, const Document& document, const OperatorParams& params,
        const ActionContext& context, std::string& error) {
    try {
        return poll(document, params, context);
    } catch (const std::exception& caught) {
        error = caught.what();
        if (error.empty()) error = "An exception without a message";
    } catch (...) {
        error = "An exception that is not a std::exception";
    }
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = unavailable;
    return status;
}

std::string guard_sentence(std::string text, std::string fallback) {
    if (text.empty()) return fallback;
    if (text.back() != '.' && text.back() != '!' && text.back() != '?') text += '.';
    return text;
}

OperatorResult refused(std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    return result;
}

std::string required_reason(const OperatorParameter& parameter) {
    return "The parameter " + parameter.name + " is required.";
}

// Returns why the parameters break the declaration, or nothing when they fit. Each kind of fault is checked
// across every parameter before the next kind.
std::string parameter_fault(const OperatorDescription& description, const OperatorParams& params) {
    for (const auto& [name, value] : params)
        if (!find_parameter(description, name)) return "The operator has no parameter named " + name + ".";
    for (const auto& [name, value] : params)
        if (!has_type(find_parameter(description, name)->type, value))
            return "The parameter " + name + " has the wrong type.";
    for (const auto& [name, value] : params)
        if (!is_choice(*find_parameter(description, name), value))
            return "The value of " + name + " is not one of its choices.";
    for (const auto& parameter : description.parameters)
        if (parameter.required && !params.count(parameter.name)) return required_reason(parameter);
    return {};
}

}

bool is_promptable(ParameterType type) {
    return type == ParameterType::String || type == ParameterType::Integer || type == ParameterType::Real ||
        type == ParameterType::Color;
}

OperatorRegistry::OperatorRegistry(Document& document, UndoStack& undo, ActionRegistry& actions)
    : document_(document), undo_(undo), actions_(actions) {
    ActionStatus no_undo, no_redo;
    no_undo.enabled = false;
    no_undo.disabled_reason = message("Nothing to undo.");
    no_redo.enabled = false;
    no_redo.disabled_reason = message("Nothing to redo.");
    actions_.add({"edit.undo", message("Undo"), message("Edit"), "Ctrl+Z", {}, {{"palette", 0, 0}, {"menubar.edit", 0, 0}}},
        [this] { undo_.undo(); }, [this, no_undo] { return undo_.can_undo() ? ActionStatus() : no_undo; });
    try {
        actions_.add({"edit.redo", message("Redo"), message("Edit"), "Ctrl+Shift+Z", {}, {{"palette", 0, 1}, {"menubar.edit", 0, 1}}},
            [this] { undo_.redo(); }, [this, no_redo] { return undo_.can_redo() ? ActionStatus() : no_redo; });
    } catch (...) {
        actions_.remove("edit.undo");
        throw;
    }
}

OperatorRegistry::~OperatorRegistry() {
    for (const auto& entry : entries_) actions_.remove(entry.first);
    actions_.remove("edit.undo");
    actions_.remove("edit.redo");
}

void OperatorRegistry::add_entry(ActionDefinition definition, OperatorDescription description, Execute execute,
        Poll poll, MergeKey merge_key) {
    if (!execute) throw std::invalid_argument("An operator needs an execute function: " + definition.id);
    const auto id = definition.id;
    description.id = definition.id;
    description.title = definition.title;
    description.category = definition.category;
    definition.parameterized = true;
    auto entry = std::make_shared<const Entry>(Entry{definition.title, std::move(execute), std::move(poll),
        std::move(merge_key), std::move(description)});
    actions_.add_contextual(std::move(definition),
        [this, id, entry](const ActionContext& context) {
            bool prompts = false;
            const auto status = action_status(*entry, context, prompts);
            // A copy, so a prompt that replaces itself is not destroyed while it runs.
            const auto prompt = prompt_;
            if (prompts && status.enabled && prompt) prompt(id, context);
            else run(id, {}, context);
        },
        [this, entry](const ActionContext& context) {
            bool prompts = false;
            return action_status(*entry, context, prompts);
        });
    entries_.emplace(id, std::move(entry));
}

void OperatorRegistry::add(OperatorDefinition definition, Execute execute, Poll poll, MergeKey merge_key) {
    const auto& id = definition.action.id;
    std::set<std::string_view> names;
    for (const auto& parameter : definition.parameters) {
        const auto& name = parameter.name;
        if (name.empty()) throw std::invalid_argument("Empty operator parameter name: " + id);
        if (!names.insert(name).second) throw std::invalid_argument("Duplicate operator parameter: " + id + " " + name);
        if (!parameter.choices.empty() && parameter.type != ParameterType::String)
            throw std::invalid_argument("Choices on a parameter that is not a string: " + id + " " + name);
        if (parameter.initial && !has_type(parameter.type, *parameter.initial))
            throw std::invalid_argument("Initial value of the wrong type: " + id + " " + name);
        if (parameter.initial && !is_choice(parameter, *parameter.initial))
            throw std::invalid_argument("Initial value outside the choices: " + id + " " + name);
        if (parameter.initial && parameter.required)
            throw std::invalid_argument("Required parameter with an initial value: " + id + " " + name);
    }
    OperatorDescription description;
    description.description = std::move(definition.description);
    description.parameters = std::move(definition.parameters);
    description.declared = true;
    add_entry(std::move(definition.action), std::move(description), std::move(execute), std::move(poll),
        std::move(merge_key));
}

void OperatorRegistry::add(ActionDefinition definition, Execute execute, Poll poll, MergeKey merge_key) {
    add_entry(std::move(definition), {}, std::move(execute), std::move(poll), std::move(merge_key));
}

bool OperatorRegistry::remove(std::string_view id) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return false;
    actions_.remove(id);
    entries_.erase(found);
    return true;
}

std::optional<OperatorDescription> OperatorRegistry::describe(std::string_view id) const {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return {};
    return found->second->description;
}

std::vector<OperatorDescription> OperatorRegistry::list() const {
    std::vector<OperatorDescription> described;
    for (const auto& entry : entries_)
        if (entry.second->description.declared) described.push_back(entry.second->description);
    return described;
}

OperatorResult OperatorRegistry::admit(const Entry& entry, const OperatorParams& params, const ActionContext& context,
        OperatorParams& filled, bool require_visible) const {
    filled = params;
    if (entry.description.declared) {
        auto fault = parameter_fault(entry.description, params);
        if (!fault.empty()) return refused(std::move(fault));
        for (const auto& parameter : entry.description.parameters)
            if (parameter.initial && !filled.count(parameter.name)) filled.emplace(parameter.name, *parameter.initial);
    }
    if (!actions_.conditions_allow(entry.description.id)) return refused(unavailable);
    if (entry.poll) {
        std::string error;
        const auto status = guarded_poll(entry.poll, document_, filled, context, error);
        if (!status.enabled || (require_visible && !status.visible)) {
            auto result = refused(status.disabled_reason.empty() ? unavailable : status.disabled_reason);
            result.error = std::move(error);
            return result;
        }
    }
    OperatorResult result;
    result.done = true;
    return result;
}

ActionStatus OperatorRegistry::action_status(const Entry& entry, const ActionContext& context, bool& prompts) const {
    prompts = false;
    OperatorParams filled;
    const auto& parameters = entry.description.parameters;
    for (const auto& parameter : parameters)
        if (parameter.initial) filled.emplace(parameter.name, *parameter.initial);
    // The status is asked every frame, so a poll's exception message is left for poll() and run() to report.
    std::string error;
    auto status = entry.poll ? guarded_poll(entry.poll, document_, filled, context, error) : ActionStatus();
    if (!status.enabled || !entry.description.declared) return status;
    for (const auto& parameter : parameters) {
        if (!parameter.required) continue;
        if (!prompt_ || !is_promptable(parameter.type)) {
            status.enabled = false;
            // This status is for menus. A run gives an agent the same reason in English.
            status.disabled_reason = localize(message("The parameter {name} is required."),
                {{"name", parameter.name}});
            prompts = false;
            return status;
        }
        prompts = true;
    }
    return status;
}

void OperatorRegistry::set_prompt(Prompt prompt) { prompt_ = std::move(prompt); }

OperatorResult OperatorRegistry::poll(std::string_view id, const OperatorParams& params,
        const ActionContext& context) const {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return refused("There is no operator " + std::string(id) + ".");
    const auto entry = found->second;
    OperatorParams filled;
    return admit(*entry, params, context, filled);
}

OperatorResult OperatorRegistry::run(std::string_view id, const OperatorParams& params,
        const ActionContext& context) {
    return run_impl(id, params, context, nullptr);
}

OperatorResult OperatorRegistry::run_captured(const ActionTarget& target, const OperatorParams& params,
        ActionTrigger trigger) {
    return run_impl(target.id(), params, target.context(), &target, trigger);
}

OperatorResult OperatorRegistry::run_impl(std::string_view id, const OperatorParams& params,
        const ActionContext& context, const ActionTarget* target, ActionTrigger trigger) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return refused("There is no operator " + std::string(id) + ".");
    const auto entry = found->second;
    if (target && (!entry->description.declared || !actions_.permits_parameters(*target))) return refused(unavailable);
    OperatorParams filled;
    auto result = admit(*entry, params, context, filled, target != nullptr);
    if (!result) return result;
    if (target && !actions_.permits_parameters(*target)) return refused(unavailable);
    // An operator that runs as an action's handler was already reported by the registry.
    observe_action(target ? actions_.observer() : nullptr, id, trigger, [&] {
        const auto change = entry->execute(document_, filled, context);
        if (change.empty()) return;
        undo_.commit(entry->title, change, entry->merge_key ? entry->merge_key(filled, context) : std::string());
        // A change can create an ID and remove it again, so only the IDs that remain count as created.
        std::set<std::string_view> listed;
        for (const auto& edit : change.edits()) {
            if (edit.kind != Change::Kind::Create || !document_.contains(edit.id)) continue;
            if (listed.insert(edit.id).second) result.created.push_back(edit.id);
        }
    });
    return result;
}

void OperatorRegistry::begin_group(std::string label, std::string_view merge_key) {
    undo_.begin_group(std::move(label), merge_key);
}

void OperatorRegistry::end_group() { undo_.end_group(); }

bool OperatorRegistry::discard(std::string_view merge_key) { return undo_.discard(merge_key); }

OperatorGroup::OperatorGroup(OperatorRegistry& operators, std::string label, std::string_view merge_key)
        : operators_(operators) {
    operators_.begin_group(std::move(label), merge_key);
}

OperatorGroup::~OperatorGroup() {
    // Only an unbalanced end_group() inside the scope makes this throw, and that call already closed the group.
    try {
        operators_.end_group();
    } catch (const std::logic_error&) {
    }
}

OperatorResult run_guarded(const OperatorRegistry& operators, const std::function<OperatorResult()>& run,
        const Translate* translate) {
    const auto text = [&](std::string_view english) { return translated(translate, english); };
    const auto& document = operators.document();
    const auto& undo = operators.undo();
    const auto revision = document.revision();
    const auto clears = undo.clear_count();
    std::string error, reason;
    try {
        auto result = run();
        // Polls keep their reasons in English, which agents read. This one goes to the user.
        if (!result) result.reason = localize(result.reason);
        return result;
    } catch (const std::exception& caught) {
        error = caught.what();
        reason = guard_sentence(error, text(message("The command failed.")));
        if (error.empty()) error = "An exception without a message";
    } catch (...) {
        error = "An exception that is not a std::exception";
        reason = text(message("The command failed."));
    }
    // A change that stays in the document is reported, and so is the clear of the steps that a listener's throw
    // causes. A group that ends while the exception unwinds keeps its step.
    if (document.revision() != revision) {
        reason += " " + (undo.clear_count() != clears ? text(message("The change was made, and the undo history was cleared.")) :
            text(message("The change was made.")));
    }
    OperatorResult result;
    result.reason = std::move(reason);
    result.error = std::move(error);
    return result;
}

}
