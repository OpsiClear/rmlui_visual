#include <rmlui_visual/actions.hpp>

#include <algorithm>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace rmlui_visual {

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
    auto current = binding.status ? binding.status(context) : ActionStatus{};
    if (context_keys_ && (binding.when_clause || binding.enablement_clause)) {
        const auto rev = context_keys_->effective_revision();
        if (binding.cached_ctx != context_keys_ || binding.cached_rev != rev) {
            binding.cached_when = !binding.when_clause || binding.when_clause->evaluate(*context_keys_);
            binding.cached_enablement = !binding.enablement_clause || binding.enablement_clause->evaluate(*context_keys_);
            binding.cached_ctx = context_keys_;
            binding.cached_rev = rev;
        }
        if (!binding.cached_when) {
            current.visible = false;
            current.enabled = false;
        } else if (!binding.cached_enablement) {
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

bool ActionRegistry::invoke(std::string_view id, const ActionContext& context) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return false;
    const auto binding = found->second;
    const auto current = effective_status(*binding, context);
    if (!current.visible || !current.enabled) return false;
    const auto latest = bindings_.find(id);
    if (latest == bindings_.end() || latest->second != binding) return false;
    binding->invoke(context);
    return true;
}

std::vector<ActionPresentation> ActionRegistry::actions_at(std::string_view surface, const ActionContext& context) const {
    return present(capture_actions(surface, context));
}

std::optional<ActionTarget> ActionRegistry::capture_action(std::string_view id, const ActionContext& context) const {
    const auto found = bindings_.find(id);
    if (found == bindings_.end()) return {};
    ActionTarget target;
    target.id_ = found->first;
    target.context_ = context;
    target.binding_ = found->second;
    return target;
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
    for (const auto& item : ordered) {
        auto& target = result.emplace_back();
        target.id_ = item.binding->definition.id;
        target.context_ = context;
        target.binding_ = item.binding;
        target.group_ = item.placement->group;
    }
    return result;
}

std::vector<ActionPresentation> ActionRegistry::present(const std::vector<ActionTarget>& targets) const {
    std::vector<ActionPresentation> result;
    result.reserve(targets.size());
    for (const auto& target : targets) {
        const auto found = bindings_.find(target.id_);
        if (found == bindings_.end() || target.binding_.lock() != found->second) continue;
        const auto binding = found->second;
        auto current = effective_status(*binding, target.context_);
        if (current.visible) result.push_back({binding->presentation(), std::move(current), target.group_});
    }
    return result;
}

bool ActionRegistry::invoke(const ActionTarget& target) const {
    const auto found = bindings_.find(target.id_);
    return found != bindings_.end() && target.binding_.lock() == found->second && invoke(target.id_, target.context_);
}

}
