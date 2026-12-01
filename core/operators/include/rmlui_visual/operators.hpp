#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/document.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Undo belongs to the UI thread. commit() applies the change to the document and records its inverse, unless
// the change left the document as it was. A replace of the document drops every step and any open group, and
// the replaced content becomes the saved state.
class UndoStack {
    struct Step {
        std::string label, merge_key;
        Change forward, inverse;
        std::uint64_t serial = 0;
    };
    Document& document_;
    std::size_t limit_;
    std::vector<Step> steps_;
    std::size_t cursor_ = 0;
    bool mergeable_ = false;
    int group_depth_ = 0;
    // Groups that clear() discarded while open. Their end_group() calls do nothing.
    int discarded_groups_ = 0;
    Step group_;
    // base_ identifies the state before the oldest step, and saved_ the state a save wrote.
    std::uint64_t next_serial_ = 1, base_ = 0, saved_ = 0;
    std::size_t subscription_ = 0;
    // Counts clear() calls, so an apply whose listener cleared the stack records nothing on it.
    std::uint64_t clears_ = 0;

    void trim();
    Change apply(const Change& change);

public:
    // Subscribes to the document, which must outlive the stack. Document::replace() clears the stack. Construct
    // the stack right after its document, so it is notified before other listeners. When a listener throws
    // during a commit, undo or redo, the change stays in the document, the stack drops every step and any open
    // group, the document stays modified until the next save, and the exception reaches the caller.
    explicit UndoStack(Document& document, std::size_t limit = 256);
    ~UndoStack();
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;
    void commit(std::string label, const Change& change, std::string_view merge_key = {});
    void begin_group(std::string label);
    void end_group();
    bool can_undo() const;
    bool can_redo() const;
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    // Drops every step and any open group. The current document state becomes the saved one. The end_group()
    // calls that would have closed a discarded group do nothing.
    void clear();
    // Identifies the document state at the cursor, or the open group's state while a group is open. A commit
    // that changes the document, including one that merges into a step, always gives a new state.
    std::uint64_t state() const;
    // Records the state a save wrote. Pass the state() taken when the save copied the document, so edits
    // made while the save ran stay modified.
    void mark_saved(std::uint64_t state);
    // True when state() differs from the saved state.
    bool modified() const;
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
