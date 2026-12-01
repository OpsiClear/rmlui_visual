#include <rmlui_visual/operators.hpp>

#include <stdexcept>
#include <utility>

namespace rmlui_visual {

OperatorRegistry::OperatorRegistry(Document& document, UndoStack& undo, ActionRegistry& actions)
    : document_(document), undo_(undo), actions_(actions) {
    ActionStatus no_undo, no_redo;
    no_undo.enabled = false;
    no_undo.disabled_reason = "Nothing to undo.";
    no_redo.enabled = false;
    no_redo.disabled_reason = "Nothing to redo.";
    actions_.add({"edit.undo", "Undo", "Edit", "Ctrl+Z", {}, {{"palette", 0, 0}, {"menubar.edit", 0, 0}}},
        [this] { undo_.undo(); }, [this, no_undo] { return undo_.can_undo() ? ActionStatus() : no_undo; });
    try {
        actions_.add({"edit.redo", "Redo", "Edit", "Ctrl+Shift+Z", {}, {{"palette", 0, 1}, {"menubar.edit", 0, 1}}},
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

void OperatorRegistry::add(ActionDefinition definition, Execute execute, Poll poll, MergeKey merge_key) {
    if (!execute) throw std::invalid_argument("An operator needs an execute function: " + definition.id);
    const auto id = definition.id;
    auto entry = std::make_shared<const Entry>(Entry{definition.title, std::move(execute), std::move(poll),
        std::move(merge_key)});
    actions_.add_contextual(std::move(definition),
        [this, id](const ActionContext& context) { run(id, {}, context); },
        [this, entry](const ActionContext& context) {
            return entry->poll ? entry->poll(document_, {}, context) : ActionStatus();
        });
    entries_.emplace(id, std::move(entry));
}

bool OperatorRegistry::remove(std::string_view id) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return false;
    actions_.remove(id);
    entries_.erase(found);
    return true;
}

bool OperatorRegistry::run(std::string_view id, const OperatorParams& params, const ActionContext& context) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) return false;
    const auto entry = found->second;
    if (entry->poll && !entry->poll(document_, params, context).enabled) return false;
    const auto change = entry->execute(document_, params, context);
    if (change.empty()) return true;
    undo_.commit(entry->title, change, entry->merge_key ? entry->merge_key(params, context) : std::string());
    return true;
}

}
