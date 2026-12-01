#pragma once

#include <rmlui_visual/context_keys.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto editor_action_view = "workbench.editor";
inline constexpr auto editor_title_actions = "editor.title";
inline constexpr auto view_title_actions = "view.title";

struct ActionPlacement {
    std::string surface;
    int group = 0, order = 0;
};

struct ActionDefinition {
    std::string id, title, category, shortcut, keywords;
    std::vector<ActionPlacement> placements;
    std::string when;
    std::string enablement;
};

struct ActionStatus {
    bool visible = true, enabled = true, checked = false;
    std::string disabled_reason;
};

struct ActionContext {
    std::string view, scope, item;
    std::string document_scope, document_item;
    bool operator==(const ActionContext& other) const {
        return view == other.view && scope == other.scope && item == other.item &&
            document_scope == other.document_scope && document_item == other.document_item;
    }
    bool operator!=(const ActionContext& other) const { return !(*this == other); }
};

// A menu retains the target and binding it opened with. Removing an action
// invalidates its old targets, even if the same ID is registered again.
class ActionTarget {
    friend class ActionRegistry;
    std::string id_;
    ActionContext context_;
    std::weak_ptr<const void> binding_;
    int group_ = 0;

public:
    std::string_view id() const { return id_; }
    // The context the target was captured with, which an invocation passes on.
    const ActionContext& context() const { return context_; }
};

struct ActionPresentation {
    ActionDefinition definition;
    ActionStatus status;
    int group = 0;
};

// Actions belong to the UI thread. Each placement refers to the same binding
// and invocation checks the current status even after a menu has been drawn.
class ActionRegistry {
public:
    using Handler = std::function<void(const ActionContext&)>;
    using Availability = std::function<ActionStatus(const ActionContext&)>;
    using Shortcut = std::function<std::string()>;

private:
    struct Binding {
        ActionDefinition definition;
        Handler invoke;
        Availability status;
        Shortcut shortcut;
        std::optional<WhenClause> when_clause;
        std::optional<WhenClause> enablement_clause;
        mutable const ContextKeyService* cached_ctx = nullptr;
        mutable std::uint64_t cached_rev = 0;
        mutable bool cached_when = true;
        mutable bool cached_enablement = true;
        ActionDefinition presentation() const;
    };
    std::map<std::string, std::shared_ptr<const Binding>, std::less<>> bindings_;
    const ContextKeyService* context_keys_ = nullptr;
    ActionStatus effective_status(const Binding& binding, const ActionContext& context) const;

public:
    void use_context_keys(const ContextKeyService* context) { context_keys_ = context; }
    void add(ActionDefinition definition, std::function<void()> invoke,
        std::function<ActionStatus()> status = {}, Shortcut shortcut = {});
    void add_contextual(ActionDefinition definition, Handler invoke, Availability status = {}, Shortcut shortcut = {});
    bool remove(std::string_view id);
    std::optional<ActionPresentation> describe(std::string_view id, const ActionContext& context = {}) const;
    ActionStatus status(std::string_view id, const ActionContext& context = {}) const;
    bool invoke(std::string_view id, const ActionContext& context = {}) const;
    std::vector<ActionPresentation> actions_at(std::string_view surface, const ActionContext& context = {}) const;
    std::optional<ActionTarget> capture_action(std::string_view id, const ActionContext& context = {}) const;
    std::vector<ActionTarget> capture_actions(std::string_view surface, const ActionContext& context = {}) const;
    std::vector<ActionPresentation> present(const std::vector<ActionTarget>& targets) const;
    bool invoke(const ActionTarget& target) const;
};

}
