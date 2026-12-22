#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/icon_names.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr std::array<std::string_view, 7> trigger_names{
    "click", "shortcut", "menu", "palette", "gesture", "agent", "program"};

}

std::string_view action_trigger_name(ActionTrigger trigger) {
    return trigger_names[static_cast<std::size_t>(trigger)];
}

std::optional<ActionTrigger> parse_action_trigger(std::string_view name) {
    const auto found = std::find(trigger_names.begin(), trigger_names.end(), name);
    if (found == trigger_names.end()) return {};
    return static_cast<ActionTrigger>(found - trigger_names.begin());
}

void ToolbarPresentation::validate() const {
    if ((role == ToolbarRole::Choice) != !group.empty())
        throw std::invalid_argument("Only toolbar choices require a nonempty group");
    if (!unchecked_icon.empty() && (role != ToolbarRole::Toggle || !icon_codepoint(unchecked_icon)))
        throw std::invalid_argument("Toolbar uncheckedIcon must name a toggle's Material Symbol");
}

void ActionRegistry::add(ActionDefinition definition, std::function<void()> invoke,
        std::function<ActionStatus()> status, Shortcut shortcut) {
    if (!invoke) throw std::invalid_argument("An action needs a handler");
    Availability contextual_status;
    if (status) contextual_status = [status = std::move(status)](const ActionContext&) { return status(); };
    add_contextual(std::move(definition), [invoke = std::move(invoke)](const ActionContext&) { invoke(); },
        std::move(contextual_status), std::move(shortcut));
}

void ActionRegistry::add_contextual(ActionDefinition definition, Handler invoke, Availability status, Shortcut shortcut) {
    if (definition.id.empty() || definition.title.empty() || !invoke)
        throw std::invalid_argument("An action needs an ID, title and handler");
    const auto id = definition.id;
    if (bindings_.find(id) != bindings_.end())
        throw std::invalid_argument("Duplicate action ID: " + id);
    definition.toolbar.validate();
    for (auto it = definition.placements.begin(); it != definition.placements.end(); ++it) {
        if (it->surface.empty() || std::any_of(definition.placements.begin(), it, [&](const auto& previous) {
            return previous.surface == it->surface;
        })) throw std::invalid_argument("Empty or duplicate action placement: " + id);
    }
    std::optional<WhenClause> when_clause;
    if (!definition.when.empty()) {
        when_clause = WhenClause::parse(definition.when);
        if (!when_clause) throw std::invalid_argument("Invalid action when clause: " + id);
    }
    std::optional<WhenClause> enablement_clause;
    if (!definition.enablement.empty()) {
        enablement_clause = WhenClause::parse(definition.enablement);
        if (!enablement_clause) throw std::invalid_argument("Invalid action enablement clause: " + id);
    }
    bindings_.emplace(id, std::make_shared<const Binding>(
        Binding{std::move(definition), std::move(invoke), std::move(status), std::move(shortcut),
            std::move(when_clause), std::move(enablement_clause)}));
}

ActionStatus ActionRegistry::effective_status(const Binding& binding, const ActionContext& context) const {
    return apply_conditions(binding, binding.status ? binding.status(context) : ActionStatus{});
}

ActionStatus ActionRegistry::apply_conditions(const Binding& binding, ActionStatus current) const {
    if (context_keys_ && (binding.when_clause || binding.enablement_clause)) {
        if (binding.when_clause && !binding.when_clause->evaluate(*context_keys_)) {
            current.visible = false;
            current.enabled = false;
        } else if (binding.enablement_clause && !binding.enablement_clause->evaluate(*context_keys_)) {
            current.enabled = false;
        }
    }
    return current;
}

ActionDefinition ActionRegistry::Binding::presentation() const {
    auto result = definition;
    if (shortcut) result.shortcut = shortcut();
    return result;
}

bool ActionRegistry::remove(std::string_view id) {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return false;
    bindings_.erase(found);
    return true;
}

std::optional<ActionPresentation> ActionRegistry::describe(std::string_view id, const ActionContext& context) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return {};
    const auto binding = found->second;
    return ActionPresentation{binding->presentation(), effective_status(*binding, context)};
}

ActionStatus ActionRegistry::status(std::string_view id, const ActionContext& context) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return {false, false, false, {}};
    const auto binding = found->second;
    return effective_status(*binding, context);
}

bool ActionRegistry::invoke(std::string_view id, const ActionContext& context, ActionTrigger trigger) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return false;
    const auto binding = found->second;
    const auto current = effective_status(*binding, context);
    if (!current.visible || !current.enabled) return false;
    const auto latest = bindings_.find(id);
    if (latest == bindings_.end() || latest->second != binding) return false;
    observe_action(observer_, id, trigger, [&] { binding->invoke(context); });
    return true;
}

std::vector<ActionPresentation> ActionRegistry::actions_at(std::string_view surface, const ActionContext& context) const {
    return present(capture_actions(surface, context));
}

std::vector<ActionPresentation> ActionRegistry::all_actions(const ActionContext& context) const {
    std::vector<ActionPresentation> result;
    result.reserve(bindings_.size());
    for (auto it = bindings_.begin(); it != bindings_.end();) {
        const auto binding = it->second;
        result.push_back({binding->presentation(), effective_status(*binding, context), 0});
        it = bindings_.upper_bound(binding->definition.id);
    }
    return result;
}

ActionTarget ActionRegistry::make_target(const std::shared_ptr<const Binding>& binding, const ActionContext& context,
        int group) {
    ActionTarget target;
    target.id_ = binding->definition.id;
    target.context_ = context;
    target.binding_ = binding;
    target.group_ = group;
    return target;
}

std::optional<ActionTarget> ActionRegistry::capture_action(std::string_view id, const ActionContext& context) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return {};
    return make_target(found->second, context);
}

std::vector<ActionTarget> ActionRegistry::capture_actions(std::string_view surface, const ActionContext& context) const {
    struct Placed {
        const ActionPlacement* placement;
        std::shared_ptr<const Binding> binding;
    };
    std::vector<Placed> ordered;
    for (const auto& entry : bindings_) {
        const auto& binding = entry.second;
        for (const auto& placement : binding->definition.placements) {
            if (placement.surface == surface) {
                ordered.push_back({&placement, binding});
                break;
            }
        }
    }
    std::sort(ordered.begin(), ordered.end(), [](const Placed& a, const Placed& b) {
        return std::tie(a.placement->group, a.placement->order, a.binding->definition.id) <
            std::tie(b.placement->group, b.placement->order, b.binding->definition.id);
    });
    std::vector<ActionTarget> result;
    result.reserve(ordered.size());
    for (const auto& item : ordered)
        result.push_back(make_target(item.binding, context, item.placement->group));
    return result;
}

void ActionRegistry::visit_visible(const ActionContext& context,
        const std::function<bool(const ActionPresentation&, ActionTarget)>& visit) const {
    for (auto it = bindings_.begin(); it != bindings_.end();) {
        const auto binding = it->second;
        auto current = effective_status(*binding, context);
        if (current.visible && !visit({binding->presentation(), std::move(current)}, make_target(binding, context)))
            return;
        it = bindings_.upper_bound(binding->definition.id);
    }
}

std::optional<ActionPresentation> ActionRegistry::present_action(const ActionTarget& target) const {
    const auto found = bindings_.find(target.id_);
    if (found == bindings_.end() || target.binding_.lock() != found->second) return {};
    const auto binding = found->second;
    auto current = effective_status(*binding, target.context_);
    if (!current.visible) return {};
    return ActionPresentation{binding->presentation(), std::move(current), target.group_};
}

std::vector<ActionPresentation> ActionRegistry::present(const std::vector<ActionTarget>& targets) const {
    std::vector<ActionPresentation> result;
    result.reserve(targets.size());
    for (const auto& target : targets)
        if (auto item = present_action(target)) result.push_back(std::move(*item));
    return result;
}

bool ActionRegistry::invoke(const ActionTarget& target, ActionTrigger trigger) const {
    const auto found = bindings_.find(target.id_);
    return found != bindings_.end() && target.binding_.lock() == found->second &&
        invoke(target.id_, target.context_, trigger);
}

bool ActionRegistry::permits_parameters(const ActionTarget& target) const {
    const auto found = bindings_.find(target.id_);
    return found != bindings_.end() && target.binding_.lock() == found->second &&
        found->second->definition.parameterized && apply_conditions(*found->second, {}).enabled;
}

bool ActionRegistry::conditions_allow(std::string_view id) const {
    const auto found = bindings_.find(id);
    return found == bindings_.end() || apply_conditions(*found->second, {}).enabled;
}

}
