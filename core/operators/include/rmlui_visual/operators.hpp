#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/document.hpp>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Undo belongs to the UI thread. commit() applies the change to the document and records its inverse.
class UndoStack {
    struct Step {
        std::string label, merge_key;
        Change forward, inverse;
    };
    Document& document_;
    std::size_t limit_;
    std::vector<Step> steps_;
    std::size_t cursor_ = 0;
    bool mergeable_ = false;
    int group_depth_ = 0;
    Step group_;

public:
    explicit UndoStack(Document& document, std::size_t limit = 256);
    void commit(std::string label, const Change& change, std::string_view merge_key = {});
    void begin_group(std::string label);
    void end_group();
    bool can_undo() const;
    bool can_redo() const;
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    void clear();
};

using OperatorParams = std::map<std::string, DocumentValue, std::less<>>;

// Every document edit goes through an operator. Each one is also an action, so palettes,
// shortcuts and menus need nothing extra.
class OperatorRegistry {
public:
    using Execute = std::function<Change(const Document&, const OperatorParams&, const ActionContext&)>;
    using Poll = std::function<ActionStatus(const Document&, const OperatorParams&, const ActionContext&)>;
    using MergeKey = std::function<std::string(const OperatorParams&, const ActionContext&)>;

private:
    struct Entry {
        std::string title;
        Execute execute;
        Poll poll;
        MergeKey merge_key;
    };
    Document& document_;
    UndoStack& undo_;
    ActionRegistry& actions_;
    std::map<std::string, std::shared_ptr<const Entry>, std::less<>> entries_;

public:
    OperatorRegistry(Document& document, UndoStack& undo, ActionRegistry& actions);
    ~OperatorRegistry();
    OperatorRegistry(const OperatorRegistry&) = delete;
    OperatorRegistry& operator=(const OperatorRegistry&) = delete;
    void add(ActionDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});
    bool remove(std::string_view id);
    // Returns false when the operator is unknown or disabled. Exceptions from execute reach the caller
    // and leave the document and undo stack unchanged.
    bool run(std::string_view id, const OperatorParams& params = {}, const ActionContext& context = {});
};

}
