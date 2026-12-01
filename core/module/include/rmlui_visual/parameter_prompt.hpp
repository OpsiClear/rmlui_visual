#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/quick_pick.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Runs run and returns its result. An exception from it, as from an operator or a document listener, becomes a refusal
// whose reason is the exception's message as a sentence, or "The command failed." without one, and whose error is
// the message for the host's log. When the document changed before the exception, the reason adds that the change
// was made, and that the undo history was cleared when the registry's UndoStack was cleared meanwhile, as after a
// listener throws. A group that ends while the exception unwinds keeps its step. Built-in texts go through translate
// when it is set.
OperatorResult run_guarded(const OperatorRegistry& operators, const std::function<OperatorResult()>& run,
        const Translate* translate = nullptr);

// A question that ParameterPrompt::ask() puts to the user, without an operator: a required promptable parameter, whose
// description and choices are shown as given, the text that its query starts with, and a check of a typed value.
struct PromptQuestion {
    OperatorParameter parameter;
    std::string query;
    // Returns a full sentence that refuses the value, which disables the accept row with it, or an empty string.
    // Choices are not checked.
    std::function<std::string(const DocumentValue&)> validate;
};

// Asks for an operator's missing promptable parameters one at a time in a Quick Pick, then runs it. A host shows
// prompt() and items() in its Quick Pick and passes each result to accept(). Hand it the operator through
// OperatorRegistry::set_prompt(), so palette, menu and shortcut runs that lack a parameter ask for it.
// The run gets the context that begin() captured, so an item that disappears meanwhile makes it refuse with the
// operator's reason. Operators that read view state, such as the scene's operators reading the selection, read it
// as it is when the last answer is accepted. A Document::replace() cancels the prompt, because the captured context
// names objects of the old document. The prompt never throws from an operator: accept() and invoke() run through
// run_guarded(). Built-in texts go through translate when it is set. Both the registry and its document outlive
// the prompt.
class ParameterPrompt {
    OperatorRegistry& operators_;
    const Translate* translate_;
    std::size_t subscription_ = 0;
    std::string id_;
    ActionContext context_;
    std::vector<PromptQuestion> questions_;
    // Set by ask(), which hands the answers to accepted_ instead of running an operator.
    std::function<void(const OperatorParams&)> accepted_;
    std::function<void()> cancelled_;
    std::size_t current_ = 0;
    OperatorParams answers_;
    bool active_ = false;
    // The texts that prompt() and items() point into.
    std::string placeholder_, empty_, accept_title_, reason_;

    std::string text(std::string_view english) const;
    // The query as the current question's value, or nothing with the reason in reason.
    std::optional<DocumentValue> value_of(std::string_view query, std::string& reason) const;
    std::optional<DocumentValue> typed_value(ParameterType type, std::string_view query, std::string& reason) const;
    void show_question();
    // Ends the prompt without calling its cancel callback.
    void reset();
    OperatorResult guarded_run(const std::string& id, const OperatorParams& params, const ActionContext& context);

public:
    explicit ParameterPrompt(OperatorRegistry& operators, const Translate* translate = nullptr);
    ~ParameterPrompt();
    ParameterPrompt(const ParameterPrompt&) = delete;
    ParameterPrompt& operator=(const ParameterPrompt&) = delete;
    // Starts asking for the required parameters without an initial value, in declaration order, and drops any
    // earlier prompt. Returns false when the operator is unknown or undeclared, needs nothing, or needs a parameter
    // that is not promptable.
    bool begin(std::string_view id, const ActionContext& context);
    // Asks the questions in order, like begin() but without an operator, after cancelling any earlier prompt. The
    // answers go to accept once, after the last one; cancel runs instead when the prompt ends without them: Escape,
    // cancel(), a later begin() or ask(), or a Document::replace() made while a question is open. The prompt has
    // ended before either callback runs, so accept may begin another prompt or replace the document, which then
    // cancels nothing. cancel may run inside a document listener, so it must not edit or replace the document. Texts
    // are shown as given: the host translates them. Returns false, asking nothing, without accept, for an empty list
    // or for a question that is not required or not promptable.
    bool ask(std::vector<PromptQuestion> questions, std::function<void(const OperatorParams&)> accept,
        std::function<void()> cancel = {});
    bool active() const;
    // The text that the current question's query starts with; empty while inactive.
    std::string_view query() const;
    // The current question: the parameter's description as the placeholder. The views point into this object and
    // stay valid until the next call.
    QuickPickPrompt prompt() const;
    // The rows for the typed query: the choices, or one "accept" row that is disabled with its reason while the
    // query is not a valid value. Empty while inactive. The views point into this object and stay valid until the
    // next call.
    std::vector<CommandContribution> items(std::string_view query);
    // Applies a result. A dismissed result cancels. A result that is no valid answer keeps the question. Returns
    // the run's result once the last answer is in, and nothing before. For ask(), it returns a refusal only when the
    // accept callback threw, and otherwise nothing.
    std::optional<OperatorResult> accept(const QuickPickResult& result, std::string_view query);
    // Ends the prompt; for ask(), it calls the cancel callback when a question was open.
    void cancel();
    // Invokes a captured palette or menu action, which may start this prompt through the registry's prompt. Returns
    // a refusal with the action's disabled reason when it cannot run, or with the message of an exception it threw,
    // and otherwise done, whether the action ran or started a prompt. For an operator whose poll threw, the refusal
    // carries the poll's message in its error, so a host logs it once per invocation and not on every frame.
    OperatorResult invoke(const ActionRegistry& actions, const ActionTarget& target);
};

}
