#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/translate.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// Undo belongs to the UI thread. commit() applies the change to the document and records its inverse, unless
// the change left the document as it was. A replace of the document drops every step and any open group, and
// the replaced content becomes the saved state. Each commit, inside a group too, is applied by itself and must
// leave the document consistent, so a group removes a referrer before its target. Undo and redo apply a whole
// step at once and are never refused, because every state a step joins was consistent.
class UndoStack {
    // One (object, property) pair of a run of Set and Unset commits: the value before the run's first change to
    // it and the value after its last, where an empty optional stands for an unset property.
    struct Slot {
        std::string id, property;
        bool has_before = false, has_after = false;
        std::optional<DocumentValue> before, after;
        // The serial of the commit that recorded before.
        std::uint64_t recorded = 0;
    };
    // A commit, or a run of consecutive Set and Unset commits coalesced per pair, so a merged drag or a large
    // group costs time and memory in proportion to what it touches.
    struct Segment {
        bool coalesced = false;
        Change forward, inverse;
        std::vector<Slot> slots;
        std::map<std::pair<std::string, std::string>, std::size_t> index;
    };
    struct Step {
        std::string label, merge_key;
        std::vector<Segment> segments;
        std::uint64_t serial = 0;
        // The serial the step began with, which commits merged into it leave as it is.
        std::uint64_t origin = 0;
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
    // The redo steps that the keyed step on top dropped when it began, and that step's origin, held while it stays on
    // top, so discard() can put them back.
    std::vector<Step> kept_;
    std::uint64_t kept_for_ = 0;
    // base_ identifies the state before the oldest step, and saved_ the state a save wrote.
    std::uint64_t next_serial_ = 1, base_ = 0, saved_ = 0;
    std::size_t subscription_ = 0;
    // Counts clear() calls, so an apply whose listener cleared the stack records nothing on it.
    std::uint64_t clears_ = 0;

    void trim();
    void free_kept();
    // Truncates the redo steps for a step that goes on top, keeping them for discard() when the step has a merge key.
    void push(Step step);
    Change apply(const Change& change);
    static void record(Step& step, const Change& change, const Change& inverse, std::uint64_t serial);
    static Change forward_of(const Step& step);
    static Change inverse_of(const Step& step);

public:
    // Subscribes to the document, which must outlive the stack. Document::replace() clears the stack. Construct
    // the stack right after its document, so it is notified before other listeners. When a listener throws
    // during a commit, undo or redo, the change stays in the document, the stack drops every step and any open
    // group, the document stays modified until the next save, and the exception reaches the caller. A listener that
    // calls clear() during a commit, undo or redo also leaves the document modified until the next save.
    explicit UndoStack(Document& document, std::size_t limit = 256);
    ~UndoStack();
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;
    void commit(std::string label, const Change& change, std::string_view merge_key = {});
    // Commits until the matching end_group() form one step, and their own merge keys are ignored. A group with a merge
    // key continues the last step instead when that step has the same key and nothing came between, as consecutive
    // commits with one key merge, so a gesture whose every move is a group stays one step.
    void begin_group(std::string label, std::string_view merge_key = {});
    void end_group();
    bool can_undo() const;
    bool can_redo() const;
    // Both labels are unspecified while a group is open, when can_undo() and can_redo() are false: a group with a merge
    // key holds the step it continues until it ends.
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    // Takes back the last step and drops it, so redo cannot bring it back, when commits or groups with the merge key
    // made it and no step came after it: a cancelled gesture leaves no trace. The redo steps that the gesture's first
    // commit dropped come back after the cursor, as they were, unless a commit outside the step, an undo, a redo or a
    // clear came between. False, changing nothing, otherwise or for an empty key. Throws std::logic_error while a group
    // is open, as undo() does.
    bool discard(std::string_view merge_key);
    bool redo();
    // Drops every step and any open group, and keeps modified() as it was: a document with unsaved changes still
    // has them. The end_group() calls that would have closed a discarded group do nothing.
    void clear();
    // Identifies the document state at the cursor, or the open group's state while a group is open. A commit
    // that changes the document, including one that merges into a step, always gives a new state.
    std::uint64_t state() const;
    // Records the state a save wrote. Pass the state() taken when the save copied the document, so edits
    // made while the save ran stay modified.
    void mark_saved(std::uint64_t state);
    // True when state() differs from the saved state.
    bool modified() const;
    // Counts the clears: clear() calls, the clear of a Document::replace() and the one after a listener threw. A guard
    // compares it before and after a run to tell whether the steps were dropped.
    std::uint64_t clear_count() const;
};

using OperatorParams = std::map<std::string, DocumentValue, std::less<>>;

// Each type names one DocumentValue alternative: Integer is std::int64_t, Real is double, Color is DocumentColor,
// Ref is Ref, Time is Time and Blob is Blob.
enum class ParameterType { Bool, Integer, Real, String, Vec3, Transform, Color, Ref, Time, Blob };

// The types a prompt can ask for as typed text or a choice: String, Integer, Real and Color.
bool is_promptable(ParameterType type);

struct OperatorParameter {
    std::string name, description;          // the description is one sentence
    ParameterType type = ParameterType::String;
    bool required = false;
    std::optional<DocumentValue> initial;    // used when a run omits the parameter
    std::vector<std::string> choices;        // String only: the allowed values; empty allows any text
};

// The constructors keep OperatorRegistry::add({"id", "Title", "Category"}, ...) choosing the ActionDefinition
// overload. As an aggregate, the braced list would also initialize this type through brace elision.
struct OperatorDefinition {
    ActionDefinition action;
    std::string description;                 // one sentence
    std::vector<OperatorParameter> parameters;

    OperatorDefinition() = default;
    OperatorDefinition(ActionDefinition action, std::string description,
            std::vector<OperatorParameter> parameters = {})
        : action(std::move(action)), description(std::move(description)), parameters(std::move(parameters)) {}
};

struct OperatorDescription {
    std::string id, title, category, description;
    std::vector<OperatorParameter> parameters;
    bool declared = false;                   // false for an operator added without a definition
};

struct OperatorResult {
    bool done = false;
    std::string reason;                      // a full sentence when the run was refused
    std::vector<std::string> created;        // IDs the change created, in edit order
    // The message of the exception that a poll threw or that run_guarded() turned into this refusal, for the host's
    // log. Empty otherwise.
    std::string error;
    explicit operator bool() const { return done; }
};

// Every document edit goes through an operator. Each one is also an action, so palettes,
// shortcuts and menus need nothing extra.
class OperatorRegistry {
public:
    using Execute = std::function<Change(const Document&, const OperatorParams&, const ActionContext&)>;
    using Poll = std::function<ActionStatus(const Document&, const OperatorParams&, const ActionContext&)>;
    using MergeKey = std::function<std::string(const OperatorParams&, const ActionContext&)>;
    using Prompt = std::function<void(std::string_view id, const ActionContext& context)>;

private:
    struct Entry {
        std::string title;
        Execute execute;
        Poll poll;
        MergeKey merge_key;
        OperatorDescription description;
    };
    Document& document_;
    UndoStack& undo_;
    ActionRegistry& actions_;
    std::map<std::string, std::shared_ptr<const Entry>, std::less<>> entries_;
    Prompt prompt_;

    void add_entry(ActionDefinition definition, OperatorDescription description, Execute execute, Poll poll,
        MergeKey merge_key);
    // Fills initial values into filled, then refuses parameters that break the declaration or a disabled poll.
    OperatorResult admit(const Entry& entry, const OperatorParams& params, const ActionContext& context,
        OperatorParams& filled, bool require_visible = false) const;
    OperatorResult run_impl(std::string_view id, const OperatorParams& params, const ActionContext& context,
        const ActionTarget* target, ActionTrigger trigger = ActionTrigger::Program);
    // The status of the operator as an action, which passes no parameters. Sets prompts when the action would call
    // the prompt instead of running.
    ActionStatus action_status(const Entry& entry, const ActionContext& context, bool& prompts) const;

public:
    OperatorRegistry(Document& document, UndoStack& undo, ActionRegistry& actions);
    ~OperatorRegistry();
    OperatorRegistry(const OperatorRegistry&) = delete;
    OperatorRegistry& operator=(const OperatorRegistry&) = delete;
    // Throws std::invalid_argument for a duplicate or empty parameter name, a choice list on a non-String
    // parameter, or an initial value whose type differs from the parameter's, that is not one of its choices or
    // that sits on a required parameter.
    void add(OperatorDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});
    // Adds an undeclared operator, whose runs pass their parameters through unchecked.
    void add(ActionDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});
    bool remove(std::string_view id);
    std::optional<OperatorDescription> describe(std::string_view id) const;
    // The declared operators, sorted by ID, so a tool built from the list never offers an operator without a
    // schema. describe() also answers for an undeclared one, with declared false.
    std::vector<OperatorDescription> list() const;
    // Refuses an unknown operator, parameters that break its declaration, or a disabled poll, with the reason.
    // Initial values fill omitted parameters before the poll runs. A change that alters nothing succeeds
    // without an undo step. Exceptions from execute reach the caller and leave the document and undo stack
    // unchanged. A poll is a query, so an exception from it is caught instead: run() and poll() refuse with "The
    // operator is not available." and the message in OperatorResult::error, and the action's status is disabled
    // with that reason, without the message, because hosts ask for it every frame.
    OperatorResult run(std::string_view id, const OperatorParams& params = {}, const ActionContext& context = {});
    // As run, but only for a declared operator whose captured action is still bound, visible and enabled
    // with these parameters. The caller cannot substitute a different context. The action registry's observer sees
    // an accepted run as that action.
    OperatorResult run_captured(const ActionTarget& target, const OperatorParams& params = {},
        ActionTrigger trigger = ActionTrigger::Program);
    // Answers as run() would without executing: the same refusal and reason, or done with nothing created. It
    // checks the current document, so it cannot foresee a refusal that an earlier run of a batch would cause.
    OperatorResult poll(std::string_view id, const OperatorParams& params = {},
        const ActionContext& context = {}) const;
    // An operator invoked as an action runs without parameters, and its action's status is its poll with the
    // initial values filled in. A declared operator that lacks a required parameter is disabled with "The parameter
    // <name> is required." when its poll allows it. With a prompt set, an operator invoked as an action whose
    // missing required parameters are all promptable (String, Integer, Real or Color) reports its poll's status
    // and calls the prompt instead of running. Other missing parameters keep it disabled with "The parameter
    // <name> is required." when the poll allows it. An empty prompt removes it.
    void set_prompt(Prompt prompt);
    // The document the operators edit, for observers such as a prompt that must notice a replace.
    const Document& document() const { return document_; }
    // The stack the operators commit to, for observers such as a guard that must notice a clear.
    const UndoStack& undo() const { return undo_; }
    // Forward to the UndoStack, so a module holding only the registry can make several runs one undo step.
    // Prefer OperatorGroup, which also ends the group when a run throws. end_group() throws std::logic_error
    // when no group is open.
    void begin_group(std::string label, std::string_view merge_key = {});
    void end_group();
    // Forwards to UndoStack::discard(), so a module can take back a gesture it cancels and the history is as it was
    // before the gesture, its redo steps included.
    bool discard(std::string_view merge_key);
};

// Groups the runs made during its lifetime into one undo step, and ends the group even when a run throws.
class OperatorGroup {
    OperatorRegistry& operators_;

public:
    OperatorGroup(OperatorRegistry& operators, std::string label, std::string_view merge_key = {});
    ~OperatorGroup();
    OperatorGroup(const OperatorGroup&) = delete;
    OperatorGroup& operator=(const OperatorGroup&) = delete;
};

// Runs run and returns its result. An exception from it, as from an operator or a document listener, becomes a refusal
// whose reason is the exception's message as a sentence, or "The command failed." without one, and whose error is
// the message for the host's log. When the document changed before the exception, the reason adds that the change
// was made, and that the undo history was cleared when the registry's UndoStack was cleared meanwhile, as after a
// listener throws. A group that ends while the exception unwinds keeps its step. Built-in texts go through translate,
// or through localize() without one, and so does the refusal's reason, which is for the user.
OperatorResult run_guarded(const OperatorRegistry& operators, const std::function<OperatorResult()>& run,
    const Translate* translate = nullptr);

}
