#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/property_panel.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <utility>
#include <variant>

namespace rmlui_visual {

namespace {

constexpr auto accept_item = "accept";

OperatorResult refused(std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    return result;
}

// Exception messages are fragments, while a refusal's reason is a full sentence. An empty message gives the
// fallback.
std::string sentence(std::string text, std::string fallback) {
    if (text.empty()) return fallback;
    if (text.back() != '.' && text.back() != '!' && text.back() != '?') text += '.';
    return text;
}

std::optional<PropertyValue> validated(PropertyKind kind, std::string_view query) {
    PropertyField field;
    field.kind = kind;
    auto validation = validate_property(field, query);
    return std::move(validation.value);
}

}

OperatorResult run_guarded(const OperatorRegistry& operators, const std::function<OperatorResult()>& run,
        const Translate* translate) {
    const auto text = [&](std::string_view english) {
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    const auto& document = operators.document();
    const auto& undo = operators.undo();
    const auto revision = document.revision();
    const auto clears = undo.clear_count();
    std::string error, reason;
    try {
        return run();
    } catch (const std::exception& caught) {
        error = caught.what();
        reason = sentence(error, text("The command failed."));
        if (error.empty()) error = "An exception without a message";
    } catch (...) {
        error = "An exception that is not a std::exception";
        reason = text("The command failed.");
    }
    // A change that stays in the document is reported, and so is the clear of the steps that a listener's throw
    // causes. A group that ends while the exception unwinds keeps its step.
    if (document.revision() != revision) {
        reason += " " + (undo.clear_count() != clears ? text("The change was made, and the undo history was cleared.") :
            text("The change was made."));
    }
    auto result = refused(std::move(reason));
    result.error = std::move(error);
    return result;
}

ParameterPrompt::ParameterPrompt(OperatorRegistry& operators, const Translate* translate)
    : operators_(operators), translate_(translate) {
    // The captured context names objects of the replaced document, so a replace ends the prompt.
    subscription_ = operators_.document().subscribe([this](const DocumentChange& change) {
        if (change.replaced) cancel();
    });
}

ParameterPrompt::~ParameterPrompt() { operators_.document().unsubscribe(subscription_); }

std::string ParameterPrompt::text(std::string_view english) const {
    return translate_ && *translate_ ? (*translate_)(english) : std::string(english);
}

bool ParameterPrompt::begin(std::string_view id, const ActionContext& context) {
    cancel();
    const auto described = operators_.describe(id);
    if (!described || !described->declared) return false;
    std::vector<PromptQuestion> questions;
    for (const auto& parameter : described->parameters) {
        if (!parameter.required || parameter.initial) continue;
        if (!is_promptable(parameter.type)) return false;
        questions.push_back({parameter, {}, {}});
    }
    if (questions.empty()) return false;
    id_ = std::string(id);
    context_ = context;
    questions_ = std::move(questions);
    active_ = true;
    show_question();
    return true;
}

bool ParameterPrompt::ask(std::vector<PromptQuestion> questions, std::function<void(const OperatorParams&)> accept,
        std::function<void()> cancel) {
    this->cancel();
    if (!accept || questions.empty()) return false;
    for (const auto& question : questions)
        if (!question.parameter.required || !is_promptable(question.parameter.type)) return false;
    questions_ = std::move(questions);
    accepted_ = std::move(accept);
    cancelled_ = std::move(cancel);
    active_ = true;
    show_question();
    return true;
}

bool ParameterPrompt::active() const { return active_; }

std::string_view ParameterPrompt::query() const {
    return active_ ? std::string_view(questions_[current_].query) : std::string_view();
}

void ParameterPrompt::show_question() {
    const auto& description = questions_[current_].parameter.description;
    placeholder_ = accepted_ ? description : text(description);
    empty_ = text("No matching choices.");
}

QuickPickPrompt ParameterPrompt::prompt() const { return {placeholder_, empty_}; }

std::optional<DocumentValue> ParameterPrompt::value_of(std::string_view query, std::string& reason) const {
    const auto& question = questions_[current_];
    auto value = typed_value(question.parameter.type, query, reason);
    if (!value || !question.validate) return value;
    reason = question.validate(*value);
    if (reason.empty()) return value;
    return {};
}

std::optional<DocumentValue> ParameterPrompt::typed_value(ParameterType type, std::string_view query,
        std::string& reason) const {
    switch (type) {
    case ParameterType::String:
        if (query.find_first_not_of(" \t\r\n") != std::string_view::npos) return DocumentValue(std::string(query));
        reason = text("Type a value.");
        return {};
    case ParameterType::Integer:
        if (const auto value = validated(PropertyKind::Integer, query)) return std::get<std::int64_t>(*value);
        reason = text("Type a whole number.");
        return {};
    case ParameterType::Real:
        if (const auto value = validated(PropertyKind::Real, query)) return std::get<double>(*value);
        reason = text("Type a number.");
        return {};
    case ParameterType::Color: {
        // The validated value is the normalized #RRGGBBAA text, which parse_color accepts.
        const auto value = validated(PropertyKind::Color, query);
        if (const auto color = value ? parse_color(std::get<std::string>(*value)) : std::nullopt) return *color;
        reason = text("Type a color such as #FF8000.");
        return {};
    }
    case ParameterType::Bool:
    case ParameterType::Vec3:
    case ParameterType::Transform:
    case ParameterType::Ref:
    case ParameterType::Time:
        break;
    }
    return {};
}

std::vector<CommandContribution> ParameterPrompt::items(std::string_view query) {
    if (!active_) return {};
    const auto& question = questions_[current_].parameter;
    std::vector<CommandContribution> rows;
    if (!question.choices.empty()) {
        for (const auto& choice : question.choices) rows.push_back({choice, choice, {}, {}});
        return rows;
    }
    reason_.clear();
    const bool valid = value_of(query, reason_).has_value();
    accept_title_ = text("Use") + " \"" + std::string(query) + "\"";
    rows.push_back({accept_item, accept_title_, {}, {}, valid, {}, valid ? std::string_view() : reason_});
    return rows;
}

std::optional<OperatorResult> ParameterPrompt::accept(const QuickPickResult& result, std::string_view query) {
    if (!active_) return {};
    if (result.dismissed()) {
        cancel();
        return {};
    }
    const auto& question = questions_[current_].parameter;
    std::optional<DocumentValue> value;
    if (!question.choices.empty()) {
        if (std::find(question.choices.begin(), question.choices.end(), result.id) != question.choices.end())
            value = result.id;
    } else if (result.id == accept_item) {
        std::string reason;
        value = value_of(query, reason);
    }
    if (!value) return {};
    answers_.insert_or_assign(question.name, std::move(*value));
    if (++current_ < questions_.size()) {
        show_question();
        return {};
    }
    const auto id = std::move(id_);
    const auto context = std::move(context_);
    const auto params = std::move(answers_);
    const auto accepted = std::move(accepted_);
    // The prompt is over before the run, so a listener that replaces the document finds nothing to cancel.
    reset();
    if (!accepted) return guarded_run(id, params, context);
    auto run = run_guarded(operators_, [&] {
        accepted(params);
        OperatorResult done;
        done.done = true;
        return done;
    }, translate_);
    if (!run) return run;
    return {};
}

void ParameterPrompt::reset() {
    active_ = false;
    id_.clear();
    context_ = {};
    questions_.clear();
    accepted_ = {};
    cancelled_ = {};
    current_ = 0;
    answers_.clear();
}

void ParameterPrompt::cancel() {
    if (!active_) return;
    const auto cancelled = std::move(cancelled_);
    reset();
    if (cancelled) cancelled();
}

OperatorResult ParameterPrompt::guarded_run(const std::string& id, const OperatorParams& params,
        const ActionContext& context) {
    return run_guarded(operators_, [&] { return operators_.run(id, params, context); }, translate_);
}

OperatorResult ParameterPrompt::invoke(const ActionRegistry& actions, const ActionTarget& target) {
    bool ran = false;
    auto result = run_guarded(operators_, [&] {
        ran = actions.invoke(target);
        OperatorResult done;
        done.done = true;
        return done;
    }, translate_);
    if (!result || ran) return result;
    // An operator whose poll threw is disabled without the exception's message, which an explicit poll returns for
    // the host's log.
    if (operators_.describe(target.id())) {
        auto polled = operators_.poll(target.id(), {}, target.context());
        if (!polled && !polled.error.empty()) return polled;
    }
    const auto shown = actions.present({target});
    if (shown.empty() || shown.front().status.disabled_reason.empty())
        return refused(text("The command is not available."));
    return refused(shown.front().status.disabled_reason);
}

}
