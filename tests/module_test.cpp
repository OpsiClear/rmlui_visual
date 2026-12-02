#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <new>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

// Every allocation in this executable, so a test can see that a selection lookup makes none.
std::size_t allocations = 0;

}

void* operator new(std::size_t size) {
    ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

// A document with cube-1 and cube-2 from the scene module, no undo steps, and "test.label", which requires "text"
// (String) and "size" (Real).
struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;
    OperatorParams labelled;

    Fixture() {
        operators.add(OperatorDefinition{{"test.label", "Label", "Test"}, "Labels an object.",
            {{"text", "The label's text.", ParameterType::String, true},
                {"size", "The label's size.", ParameterType::Real, true}}},
            [this](const Document&, const OperatorParams& params, const ActionContext&) {
                labelled = params;
                Change change;
                change.create("label", "label", {{"text", params.at("text")}, {"size", params.at("size")}});
                return change;
            });
        scene.attach(context);
        operators.run(add_object_operator);
        operators.run(add_object_operator);
        undo.clear();
    }
    ~Fixture() { scene.detach(context); }
};

ActionContext item(const char* id) {
    ActionContext context;
    context.item = id;
    return context;
}

const DocumentColor* color_of(const Document& document, std::string_view object) {
    const auto* value = document.get(object, object_color_property);
    return value ? std::get_if<DocumentColor>(value) : nullptr;
}

QuickPickResult picked(const char* id) { return {id}; }

void cancel_on_the_second_question_runs_nothing() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(prompt.begin("test.label", {}), "nothing to ask");
    prompt.items("hello");
    check(!prompt.accept({"accept"}, "hello"), "ran after one answer");
    check(prompt.active() && prompt.prompt().placeholder == "The label's size.", "the second question is not asked");
    check(!prompt.accept({}, ""), "a dismissal ran the operator");
    check(!prompt.active() && !f.undo.can_undo(), "cancelled prompt left a step");
    check(!f.document.contains("label") && f.labelled.empty(), "a cancelled prompt ran the operator");
}

void removed_target_is_refused() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(prompt.begin(rename_object_operator, item("cube-1")), "Rename Object asks nothing");
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})), "cube-1 not deleted");
    std::optional<OperatorResult> result;
    try {
        result = prompt.accept(picked("accept"), "Box");
    } catch (const std::exception&) {
        check(false, "a removed target threw");
    }
    check(result && !*result && result->reason == "Select an object.",
        "a removed target was not refused with a reason");
    check(!prompt.active() && f.undo.undo_label() == "Delete Object", "the refused run left a prompt or a step");
}

void invalid_text_disables_the_accept_row() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(prompt.begin("test.label", {}) && !prompt.accept(picked("accept"), "hello"), "the first answer failed");
    auto rows = prompt.items("abc");
    check(rows.size() == 1 && rows[0].id == "accept" && !rows[0].enabled && rows[0].disabled_reason == "Type a number.",
        "abc did not disable the accept row with its reason");
    check(!prompt.accept(picked("accept"), "abc") && prompt.active(), "an invalid answer was taken");
    rows = prompt.items("2.5");
    check(rows.size() == 1 && rows[0].enabled && rows[0].title == "Use \"2.5\"", "2.5 did not enable the accept row");
    const auto result = prompt.accept(picked("accept"), "2.5");
    check(result && *result && f.undo.undo_label() == "Label", "the last answer did not run the operator");
    check(std::get<std::string>(f.labelled.at("text")) == "hello" && std::get<double>(f.labelled.at("size")) == 2.5,
        "the answers did not reach the operator");
    check(!prompt.active() && prompt.items("x").empty(), "the prompt stayed active after the run");
}

void rows_and_texts_follow_the_type() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.kinds", "Kinds", "Test"}, "Takes every promptable kind.",
        {{"count", "How many.", ParameterType::Integer, true},
            {"tint", "Which color.", ParameterType::Color, true},
            {"shape", "Which shape.", ParameterType::String, true, std::nullopt, {"cube", "sphere"}},
            {"note", "A note.", ParameterType::String, true},
            {"size", "An optional size.", ParameterType::Real}}},
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            f.labelled = params;
            return Change();
        });
    const Translate translate = [](std::string_view english) { return "~" + std::string(english); };
    ParameterPrompt prompt(f.operators, &translate);
    check(!prompt.active() && prompt.items("x").empty(), "an idle prompt offers rows");
    check(prompt.begin("test.kinds", {}) && prompt.prompt().placeholder == "~How many.",
        "the placeholder is not the translated description");
    auto rows = prompt.items("1.5");
    check(rows.size() == 1 && !rows[0].enabled && rows[0].disabled_reason == "~Type a whole number.",
        "1.5 is a whole number");
    rows = prompt.items("3");
    check(rows[0].enabled && rows[0].title == "~Use \"3\"", "the accept row is not translated");
    check(!prompt.accept(picked("accept"), "3"), "ran early");
    rows = prompt.items("red");
    check(!rows[0].enabled && rows[0].disabled_reason == "~Type a color such as #FF8000.", "red is a color");
    check(!prompt.accept(picked("accept"), "#ff8000"), "ran early");
    rows = prompt.items("");
    check(rows.size() == 2 && rows[0].id == "cube" && rows[1].title == "sphere" && rows[0].enabled,
        "a choice parameter does not offer its choices");
    check(!prompt.accept(picked("cone"), "") && prompt.prompt().placeholder == "~Which shape.",
        "an unknown choice was taken");
    check(!prompt.accept(picked("sphere"), ""), "ran early");
    rows = prompt.items(" ");
    check(!rows[0].enabled && rows[0].disabled_reason == "~Type a value.", "a blank value was accepted");
    const auto result = prompt.accept(picked("accept"), "hi");
    check(result && *result, "the last answer did not run");
    check(std::get<std::int64_t>(f.labelled.at("count")) == 3 &&
        std::get<DocumentColor>(f.labelled.at("tint")) == DocumentColor{1, 128.0 / 255, 0, 1} &&
        std::get<std::string>(f.labelled.at("shape")) == "sphere" &&
        std::get<std::string>(f.labelled.at("note")) == "hi" && !f.labelled.count("size"),
        "the answers did not reach the operator with their types");
}

void begin_refuses_what_it_cannot_ask() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(!prompt.begin("test.unknown", {}) && !prompt.active(), "an unknown operator began");
    check(!prompt.begin(delete_object_operator, {}), "an operator that needs nothing began");
    check(!prompt.begin(set_transform_operator, item("cube-1")), "a Transform was asked for");
    check(prompt.begin("test.label", {}) && !prompt.begin(add_object_operator, {}) && !prompt.active(),
        "a failed begin kept the previous prompt");
}

// The run uses the context that begin() captured and reads the selection when the last answer is accepted.
void the_selection_at_accept_is_used() {
    Fixture f;
    f.selection.select("cube-1");
    ParameterPrompt prompt(f.operators);
    check(prompt.begin(set_color_operator, item("cube-1")), "Set Color asks nothing");
    f.selection.add("cube-2");
    const auto result = prompt.accept(picked("accept"), "#FF0000");
    check(result && *result && f.undo.undo_label() == "Set Color", "Set Color did not run");
    const DocumentColor red{1, 0, 0, 1};
    check(color_of(f.document, "cube-1") && *color_of(f.document, "cube-1") == red && color_of(f.document, "cube-2") &&
        *color_of(f.document, "cube-2") == red, "the run did not color the selection as it was at accept");
}

void replace_cancels_the_prompt() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(prompt.begin(rename_object_operator, item("cube-1")), "Rename Object asks nothing");
    Document other;
    Change change;
    change.create("cube-1", cube_object_type, {{object_name_property, std::string("Other")}});
    other.apply(change);
    f.document.replace(std::move(other));
    check(!prompt.active(), "a replace did not cancel the prompt");
    check(!prompt.accept(picked("accept"), "Box") && !f.undo.can_undo(), "a cancelled prompt ran");
    check(std::get<std::string>(*f.document.get("cube-1", object_name_property)) == "Other",
        "the new document's cube-1 was renamed");
}

// What a prompt asked through ask() delivered.
struct Asked {
    int accepted = 0, cancelled = 0;
    OperatorParams answers;
};

PromptQuestion text_question(std::string description, std::string query = {}) {
    PromptQuestion question;
    question.parameter = {"text", std::move(description), ParameterType::String, true};
    question.query = std::move(query);
    return question;
}

PromptQuestion choice_question(std::vector<std::string> choices) {
    PromptQuestion question;
    question.parameter = {"choice", "Which one?", ParameterType::String, true, std::nullopt, std::move(choices)};
    return question;
}

bool ask(ParameterPrompt& prompt, Asked& asked, std::vector<PromptQuestion> questions) {
    return prompt.ask(std::move(questions), [&asked](const OperatorParams& answers) {
        ++asked.accepted;
        asked.answers = answers;
    }, [&asked] { ++asked.cancelled; });
}

void asked_answers_reach_the_callback_once() {
    Fixture f;
    const Translate translate = [](std::string_view english) { return "~" + std::string(english); };
    ParameterPrompt prompt(f.operators, &translate);
    Asked asked;
    check(ask(prompt, asked, {text_question("Name it.", "draft"), choice_question({"Keep", "Drop"})}) &&
        prompt.active(), "ask() asked nothing");
    // The host's texts are shown as given, and the query starts with the question's text.
    check(prompt.prompt().placeholder == "Name it." && prompt.query() == "draft",
        "the question's text or its starting query is not the host's");
    check(!prompt.accept(picked("accept"), "Box") && asked.accepted == 0 && prompt.active() &&
        prompt.prompt().placeholder == "Which one?" && prompt.query().empty(), "the second question is not asked");
    const auto rows = prompt.items("");
    check(rows.size() == 2 && rows[0].id == "Keep" && rows[1].title == "Drop", "the choices are not the rows");
    check(!prompt.accept(picked("Drop"), "") && asked.accepted == 1 && asked.cancelled == 0 && !prompt.active(),
        "the last answer did not reach the callback once");
    check(std::get<std::string>(asked.answers.at("text")) == "Box" &&
        std::get<std::string>(asked.answers.at("choice")) == "Drop", "the answers are not the ones given");
    check(!prompt.accept(picked("Keep"), "") && asked.accepted == 1, "an answer after the end reached the callback");
    prompt.cancel();
    check(asked.cancelled == 0 && !f.undo.can_undo(), "a cancel after the end reached the callback");
}

void escape_on_an_asked_question_cancels() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    Asked asked;
    check(ask(prompt, asked, {text_question("Name it."), text_question("Name it again.")}), "ask() asked nothing");
    check(!prompt.accept(picked("accept"), "Box"), "the first answer ended the prompt");
    check(!prompt.accept({}, "") && !prompt.active() && asked.cancelled == 1 && asked.accepted == 0,
        "Escape on the second question did not cancel once");
}

// A later prompt replaces an asked question, as another picker does in the host, and delivers nothing to it.
void a_later_prompt_cancels_an_asked_question() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    Asked first, second;
    check(ask(prompt, first, {text_question("First.")}) && ask(prompt, second, {text_question("Second.")}),
        "ask() asked nothing");
    check(first.cancelled == 1 && first.accepted == 0 && second.cancelled == 0,
        "the replaced question was not cancelled");
    check(prompt.begin("test.label", {}) && second.cancelled == 1 && second.accepted == 0,
        "begin() did not cancel the asked question");
    prompt.cancel();
    check(!prompt.accept(picked("accept"), "late") && first.accepted == 0 && second.accepted == 0 &&
        first.cancelled == 1 && second.cancelled == 1, "a replaced question received an answer or a second cancel");
    check(!prompt.ask({}, [](const OperatorParams&) {}) && !prompt.active(), "an empty list was asked");
    PromptQuestion transform;
    transform.parameter = {"transform", "Where.", ParameterType::Transform, true};
    check(!prompt.ask({transform}, [](const OperatorParams&) {}), "a Transform was asked for");
    check(!prompt.ask({text_question("No callback.")}, {}), "a question without a callback was asked");
}

// A check refuses a typed answer with its reason, which disables the accept row, and the question stays open.
void an_invalid_answer_keeps_the_asked_question() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    Asked asked;
    auto question = text_question("Where?");
    question.validate = [](const DocumentValue& value) {
        const auto& text = std::get<std::string>(value);
        return !text.empty() && text.back() == '/' ? std::string("Type a file name.") : std::string();
    };
    check(ask(prompt, asked, {question}), "ask() asked nothing");
    auto rows = prompt.items("folder/");
    check(rows.size() == 1 && !rows[0].enabled && rows[0].disabled_reason == "Type a file name.",
        "the check's reason did not disable the accept row");
    check(!prompt.accept(picked("accept"), "folder/") && prompt.active() && asked.accepted == 0 && asked.cancelled == 0,
        "an answer the check refused was taken");
    rows = prompt.items("folder/file");
    check(rows[0].enabled, "an answer the check takes is disabled");
    check(!prompt.accept(picked("accept"), "folder/file") && asked.accepted == 1 &&
        std::get<std::string>(asked.answers.at("text")) == "folder/file", "the valid answer was not delivered");
}

// A replace that the callback makes does not cancel anything, since the prompt ended before the callback ran. A
// replace made elsewhere while the question is open cancels it.
void a_replace_cancels_only_an_open_asked_question() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    Asked asked;
    check(prompt.ask({choice_question({"Replace"})}, [&](const OperatorParams&) {
        ++asked.accepted;
        f.document.replace(Document());
    }, [&] { ++asked.cancelled; }), "ask() asked nothing");
    check(!prompt.accept(picked("Replace"), "") && asked.accepted == 1 && asked.cancelled == 0 &&
        f.document.objects().empty(), "the callback's own replace cancelled the question");
    check(ask(prompt, asked, {text_question("Name it.")}), "ask() asked nothing again");
    f.document.replace(Document());
    check(!prompt.active() && asked.cancelled == 1 && asked.accepted == 1,
        "a replace did not cancel the open question");
}

// An exception from the callback is a refusal with the exception's message.
void an_asked_callback_that_throws_is_refused() {
    Fixture f;
    ParameterPrompt prompt(f.operators);
    check(prompt.ask({text_question("Name it.")}, [](const OperatorParams&) {
        throw std::runtime_error("The disk is full");
    }), "ask() asked nothing");
    const auto result = prompt.accept(picked("accept"), "Box");
    check(result && !*result && result->reason == "The disk is full." && result->error == "The disk is full",
        "the callback's exception was not a refusal");
    check(!prompt.active(), "the prompt stayed active after the callback threw");
}

void exceptions_become_refusals() {
    Fixture f;
    f.operators.add(OperatorDefinition{{"test.throw", "Throw", "Test", "", "", {{"palette", 0, 0}}}, "Throws.",
        {{"text", "The text.", ParameterType::String, true}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change {
            throw std::runtime_error("The disk is full");
        });
    ParameterPrompt prompt(f.operators);
    check(prompt.begin("test.throw", {}), "Throw asks nothing");
    std::optional<OperatorResult> result;
    try {
        result = prompt.accept(picked("accept"), "x");
    } catch (const std::exception&) {
        check(false, "an operator's exception escaped accept()");
    }
    check(result && !*result && result->reason == "The disk is full.", "the exception was not a refusal");
    check(!prompt.active(), "the prompt stayed active after the exception");

    // A listener that throws during the commit leaves the edit applied, which the refusal reports.
    const auto token = f.document.subscribe([](const DocumentChange&) { throw std::logic_error("Listener failed"); });
    check(prompt.begin("test.label", {}) && !prompt.accept(picked("accept"), "a"), "Label asks nothing");
    try {
        result = prompt.accept(picked("accept"), "1");
    } catch (const std::exception&) {
        check(false, "a listener's exception escaped accept()");
    }
    f.document.unsubscribe(token);
    check(result && !*result && result->reason ==
        "Listener failed. The change was made, and the undo history was cleared." && f.document.contains("label") &&
        !f.undo.can_undo() && result->error == "Listener failed",
        "the listener's exception did not say that the change was made and undo was cleared, or lost its message");

    // So does invoke(), for an action whose change a listener rejects.
    const auto rejecting = f.document.subscribe([](const DocumentChange&) { throw 7; });
    const auto add = f.actions.capture_action(add_object_operator);
    const auto added = prompt.invoke(f.actions, *add);
    f.document.unsubscribe(rejecting);
    check(!added && added.reason == "The command failed. The change was made, and the undo history was cleared." &&
        f.document.contains("cube-3") && !f.undo.can_undo() &&
        added.error == "An exception that is not a std::exception",
        "invoke() did not say that a rejected change was made and undo was cleared");
    // run_guarded() is the same boundary for any run, and an exception before a change is a plain refusal.
    const auto plain = run_guarded(f.operators, []() -> OperatorResult { throw std::runtime_error("Nothing done"); });
    check(!plain && plain.reason == "Nothing done." && plain.error == "Nothing done",
        "run_guarded() did not refuse with the exception's message");
    const auto done = run_guarded(f.operators, [&] { return f.operators.run(add_object_operator); });
    check(done && f.document.contains("cube-4") && done.error.empty(), "run_guarded() did not pass a run's result on");
    // An operator that throws after an earlier commit of its group keeps the group's step, so the history stays.
    f.operators.add({"test.late", "Late", "Test"}, [](const Document&, const OperatorParams&, const ActionContext&)
        -> Change { throw std::runtime_error("Too late"); });
    f.undo.clear();
    const auto partial = run_guarded(f.operators, [&] {
        OperatorGroup group(f.operators, "Two Steps");
        f.operators.run(add_object_operator);
        return f.operators.run("test.late");
    });
    check(!partial && partial.reason == "Too late. The change was made." && f.document.contains("cube-5") &&
        f.undo.can_undo() && f.undo.undo_label() == "Two Steps",
        "a throw after a kept commit did not say that the change was made, or claimed that undo was cleared");

    // invoke() is the palette's boundary for operators that need nothing, for disabled ones and for prompts.
    f.operators.add({"test.boom", "Boom", "Test", "", "", {{"palette", 0, 1}}},
        [](const Document&, const OperatorParams&, const ActionContext&) -> Change { throw 7; });
    const auto boom = f.actions.capture_action("test.boom");
    check(boom && !prompt.invoke(f.actions, *boom) && prompt.invoke(f.actions, *boom).reason == "The command failed.",
        "an exception that is not std::exception escaped or was not reported");
    const auto removal = f.actions.capture_action(delete_object_operator);
    const auto refused = prompt.invoke(f.actions, *removal);
    check(!refused && refused.reason == "Select an object to delete.",
        "a disabled action was not refused with a reason");
    f.operators.set_prompt([&](std::string_view id, const ActionContext& context) { prompt.begin(id, context); });
    const auto rename = f.actions.capture_action(rename_object_operator, item("cube-1"));
    check(rename && bool(prompt.invoke(f.actions, *rename)) && prompt.active(), "invoke did not start the prompt");
    f.operators.remove(rename_object_operator);
    check(!prompt.invoke(f.actions, *rename), "a stale target was not refused");
    const auto result_after = prompt.accept(picked("accept"), "Box");
    check(result_after && !*result_after && !result_after->reason.empty(),
        "a removed operator did not refuse the prompt's run");
    f.operators.set_prompt({});
}

class ProbeModule : public Module {
public:
    std::string_view id() const override { return "probe"; }

    void attach(ModuleContext& context) override {
        context.operators.add({"probe.touch", "Touch Probe", "Probe"},
            [](const Document&, const OperatorParams&, const ActionContext&) {
                Change change;
                change.create("probe", "probe", {});
                return change;
            });
        context.views.register_view({"probe.view", "", "Probe", "", ViewArea::PrimarySideBar});
    }

    void detach(ModuleContext& context) override {
        context.operators.remove("probe.touch");
        context.views.unregister_view("probe.view");
        context.layout.remove_container("probe.view");
    }
};

void attach_detach_and_attach_again() {
    Document document;
    UndoStack undo(document);
    ActionRegistry actions;
    OperatorRegistry operators(document, undo, actions);
    ContextKeyService keys;
    ViewLayout layout({});
    WorkbenchController views(layout, actions, keys);
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    ProbeModule probe;

    probe.attach(context);
    check(actions.describe("probe.touch") && layout.has_view("probe.view"), "attach registered nothing");
    check(operators.run("probe.touch") && document.contains("probe"), "probe operator did not run");
    probe.detach(context);
    check(!actions.describe("probe.touch") && !layout.has_view("probe.view"), "detach left contributions");
    probe.attach(context);
    check(actions.describe("probe.touch") && layout.has_view("probe.view"), "second attach registered nothing");
    probe.detach(context);
}

void invoke_reports_a_throwing_poll() {
    Fixture f;
    f.operators.add({"test.fragile", "Fragile", "Test", "", "", {{"palette", 0, 2}}},
        [](const Document&, const OperatorParams&, const ActionContext&) { return Change(); },
        [](const Document&, const OperatorParams&, const ActionContext& context) -> ActionStatus {
            if (context.item == "cube-1") throw std::runtime_error("The poll failed on " + context.item);
            return {};
        });
    ParameterPrompt prompt(f.operators);
    const auto target = f.actions.capture_action("test.fragile", item("cube-1"));
    check(target && f.actions.present({*target}).front().status.disabled_reason == "The operator is not available.",
        "the palette did not show the throwing poll as unavailable");
    const auto refused = prompt.invoke(f.actions, *target);
    check(!refused && refused.reason == "The operator is not available." &&
        refused.error == "The poll failed on cube-1", "invoke() did not report the poll's exception for the log");
    const auto fine = f.actions.capture_action("test.fragile", item("cube-2"));
    check(fine && bool(prompt.invoke(f.actions, *fine)), "invoke() refused an operator whose poll allows it");
}

// The message of the invalid_argument that add() throws, or empty when it throws none.
std::string refusal_of_add(ObjectTypes& types, std::string type, ObjectTypeInfo info) {
    try {
        types.add(std::move(type), std::move(info));
    } catch (const std::invalid_argument& error) {
        return error.what();
    }
    return {};
}

void object_types_refuse_bad_registrations() {
    ObjectTypes types;
    check(types.revision() == 0 && types.shown("sequence") && !types.find("sequence"),
        "a new registry is not empty with revision 0");
    check(refusal_of_add(types, "", {"Nothing", true}) == "Empty object type" && types.revision() == 0,
        "an empty type was not refused with its message, or it advanced the revision");
    check(refusal_of_add(types, "track", {"Track", false}).empty(), "a new type was refused");
    const auto added = types.revision();
    check(added > 0 && types.find("track") && types.find("track")->label == "Track" && !types.shown("track"),
        "add did not register the hidden track or advance the revision");
    check(refusal_of_add(types, "track", {"Track", false}) == "Duplicate object type: track" &&
        refusal_of_add(types, "track", {"Lane", true}) == "Duplicate object type: track",
        "a repeat, with the same or other flags, was not refused with its message");
    check(types.revision() == added && types.find("track")->label == "Track" && !types.shown("track"),
        "a refused repeat changed the registration or the revision");
    check(!types.remove("clip") && types.revision() == added, "removing an unknown type changed the registry");
    check(types.remove("track") && types.revision() > added && !types.find("track") && types.shown("track"),
        "remove did not drop the type or advance the revision");
}

// Revisions come from one counter, so a registry assigned from another never shows the revision it had.
void object_types_carry_their_revision() {
    ObjectTypes lent, other;
    lent.add("track", {"Track", false});
    other.add("clip", {"Clip", false});
    other.add("key", {"Key", false});
    check(lent.revision() != other.revision(), "two registries share a revision");
    const auto before = lent.revision();
    ObjectTypes copy(lent);
    check(copy.revision() == before && copy.find("track"), "a copy did not carry the revision and types");
    lent = other;
    check(lent.revision() != before && lent.revision() == other.revision() && !lent.find("track"),
        "an assignment did not carry the other registry");
    ObjectTypes moved(std::move(other));
    check(moved.find("key") && moved.revision() == lent.revision(), "a move did not carry the types and revision");
    check(!other.find("key") && other.revision() == 0 && other.shown("key"), "a moved-from registry is not empty");
}

void shown_objects_cut_hidden_subtrees() {
    Document document;
    Change change;
    change.create("cube-1", "cube").create("seq-1", "sequence").create_child("seq-1", "track-1", "track")
        .create_child("track-1", "cube-2", "cube").create_child("seq-1", "group-1", "group")
        .create_child("group-1", "cube-3", "cube");
    document.apply(change);
    ObjectTypes types;
    types.add("sequence", {"Sequence", true});
    types.add("track", {"Track", false});
    check(shown_objects(document, &types) == std::vector<std::string>{"cube-1", "seq-1", "group-1", "cube-3"},
        "a hidden type or its subtree was shown, or an unregistered type was hidden");
    check(shown_objects(document, nullptr) == document.objects(), "no registry did not show every object");
    types.add("group", {"Group", false});
    types.remove("track");
    check(shown_objects(document, &types) == std::vector<std::string>{"cube-1", "seq-1", "track-1", "cube-2"},
        "the shown objects did not follow the registry");
}

// A context without a view reads through the module's own fallback, which shows the stored values, and a lent view
// wins over it.
void evaluated_view_falls_back_to_the_document() {
    Fixture f;
    std::unique_ptr<EvaluatedView> fallback;
    const auto& own = evaluated_view(f.context, fallback);
    check(fallback && &own == fallback.get() && &own.document() == &f.document,
        "no lent view did not give a fallback over the context's document");
    check(&evaluated_view(f.context, fallback) == &own, "a second call made another fallback");
    const auto* shown = own.get("cube-1", object_name_property);
    check(shown && *shown == *f.document.get("cube-1", object_name_property),
        "the fallback did not show the stored name");
    f.operators.run(rename_object_operator, {{"object", std::string("cube-1")}, {"name", std::string("Box")}});
    shown = own.get("cube-1", object_name_property);
    check(shown && std::get<std::string>(*shown) == "Box", "the fallback did not follow the document");
    EvaluatedView lent(f.document);
    f.context.evaluated = &lent;
    check(&evaluated_view(f.context, fallback) == &lent, "the fallback won over a lent view");
}

// The modules read the context's document and the lent view together, so a view of another document is refused.
void a_view_of_another_document_is_refused() {
    Fixture f;
    std::unique_ptr<EvaluatedView> fallback;
    Document other;
    EvaluatedView foreign(other);
    f.context.evaluated = &foreign;
    bool refused = false;
    try {
        evaluated_view(f.context, fallback);
    } catch (const std::logic_error& error) {
        refused = std::string_view(error.what()) == "The evaluated view reads another document";
    }
    check(refused && !fallback, "a view of another document was lent");
}

}

int main() {
    return run_cases("module_test.cpp", {
        {"document_and_property_panel_headers_coexist", [] {
            static_assert(!std::is_same_v<DocumentValue, PropertyValue>);
        }},
        {"modules_attach_detach_and_attach_again", attach_detach_and_attach_again},
        {"cancel_on_the_second_question_runs_nothing", cancel_on_the_second_question_runs_nothing},
        {"removed_target_is_refused", removed_target_is_refused},
        {"invalid_text_disables_the_accept_row", invalid_text_disables_the_accept_row},
        {"rows_and_texts_follow_the_type", rows_and_texts_follow_the_type},
        {"begin_refuses_what_it_cannot_ask", begin_refuses_what_it_cannot_ask},
        {"the_selection_at_accept_is_used", the_selection_at_accept_is_used},
        {"replace_cancels_the_prompt", replace_cancels_the_prompt},
        {"exceptions_become_refusals", exceptions_become_refusals},
        {"asked_answers_reach_the_callback_once", asked_answers_reach_the_callback_once},
        {"escape_on_an_asked_question_cancels", escape_on_an_asked_question_cancels},
        {"a_later_prompt_cancels_an_asked_question", a_later_prompt_cancels_an_asked_question},
        {"an_invalid_answer_keeps_the_asked_question", an_invalid_answer_keeps_the_asked_question},
        {"a_replace_cancels_only_an_open_asked_question", a_replace_cancels_only_an_open_asked_question},
        {"an_asked_callback_that_throws_is_refused", an_asked_callback_that_throws_is_refused},
        {"default_tick_requests_nothing", [] {
            Document document;
            UndoStack undo(document);
            ActionRegistry actions;
            OperatorRegistry operators(document, undo, actions);
            ContextKeyService keys;
            ViewLayout layout({});
            WorkbenchController views(layout, actions, keys);
            Selection selection;
            ModuleContext context{operators, document, selection, views, layout};
            check(!context.actions && !context.keys && !context.translate, "the new services are not null by default");
            ProbeModule probe;
            probe.attach(context);
            check(!probe.tick(context), "the default tick asked for another frame");
            probe.detach(context);
        }},
        {"prune_passes_the_primary_on", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube").create("c", "cube");
            document.apply(change);
            Selection selection;
            selection.select("a");
            selection.add("b");
            selection.add("c");
            Change remove;
            remove.remove("c");
            document.apply(remove);
            check(selection.prune(document) && selection.primary() == "b" &&
                selection.objects() == std::vector<std::string>{"a", "b"}, "primary not passed on");
            check(!selection.prune(document), "a second prune changed the selection");
        }},
        {"toggle_and_select", [] {
            Selection selection;
            selection.select("a");
            selection.toggle("b");
            check(selection.objects() == std::vector<std::string>{"a", "b"} && selection.primary() == "b" &&
                selection.contains("a") && selection.contains("b"), "toggle did not add b as the primary");
            selection.toggle("b");
            check(selection.objects() == std::vector<std::string>{"a"} && selection.primary() == "a" &&
                !selection.contains("b"), "toggle did not remove b and pass the primary to a");
            selection.select("");
            check(selection.empty() && selection.primary().empty(), "select of an empty ID did not clear");
            Selection other;
            other.add("a");
            other.select("b");
            check(other.objects() == std::vector<std::string>{"b"} && other.primary() == "b" && other != selection,
                "select did not replace the selection");
            other.clear();
            check(other == selection, "clear did not empty the selection");
        }},
        {"selection_revision_follows_changes_only", [] {
            Selection selection;
            const auto start = selection.revision();
            selection.add("a");
            selection.add("b");
            check(selection.contains("a") && selection.primary() == "b" && selection.size() == 2, "add");
            const auto added = selection.revision();
            check(added != start, "a change kept the revision");
            selection.add("b");
            selection.toggle("");
            check(selection.revision() == added, "a change that changed nothing advanced the revision");
            const Selection copy = selection;
            check(copy.revision() == selection.revision() && copy == selection, "a copy differs");
            selection.toggle("a");
            check(!selection.contains("a") && copy.revision() != selection.revision(), "toggle");
        }},
        {"bulk_forms_skip_repeats_and_empty_ids", [] {
            Selection selection;
            selection.replace({"a", "", "b", "a", "c"});
            check(selection.objects() == std::vector<std::string>{"a", "b", "c"} && selection.primary() == "c",
                "replace");
            selection.add_all({"b", "d"}, "b");
            check(selection.objects() == std::vector<std::string>{"a", "c", "b", "d"} && selection.primary() == "b",
                "add_all did not move b last and add d");
            selection.replace({"x"}, "missing");
            check(selection.primary() == "x", "a primary outside the members was kept");
            selection.replace({});
            check(selection.empty() && selection.primary().empty(), "an empty replace left members");
        }},
        {"a_selection_lookup_allocates_nothing", [] {
            // IDs longer than any small-string buffer, looked up by view, by a member's own string and by a miss.
            Selection selection;
            std::vector<std::string> ids;
            for (int i = 0; i < 64; ++i) ids.push_back("an-object-id-longer-than-a-small-string-" + std::to_string(i));
            selection.replace(ids);
            selection.toggle(ids[10]);
            selection.add(ids[10]);
            const std::string missing = "an-object-id-longer-than-a-small-string-missing";
            const auto copy = selection;
            const auto before = allocations;
            std::size_t found = 0;
            for (const auto& id : ids) found += selection.contains(std::string_view(id)) + copy.contains(id);
            found += selection.contains(missing) + copy.contains(std::string_view(missing).substr(0, 20));
            check(allocations == before, "a lookup allocated");
            check(found == 2 * ids.size(), "a lookup missed a member or found a stranger");
            // A copy's index is its own, so it outlives the selection it was copied from.
            Selection survivor;
            {
                Selection original;
                original.replace(ids);
                survivor = original;
            }
            for (const auto& id : ids) check(survivor.contains(id), "a copy lost a member");
        }},
        {"contains_after_middle_removal", [] {
            Selection selection;
            selection.replace({"a", "b", "c", "d"});
            selection.toggle("b");
            check(selection.contains("c") && selection.contains("d") && !selection.contains("b"),
                "index after removal");
            selection.add("a");
            check(selection.objects() == std::vector<std::string>{"c", "d", "a"} && selection.contains("c"), "re-add");
        }},
        {"removals_reindex_the_tail", [] {
            Selection selection;
            selection.replace({"a", "b", "c", "d"});
            selection.toggle("b");
            selection.toggle("d");
            selection.toggle("c");
            check(selection.objects() == std::vector<std::string>{"a"} && selection.primary() == "a" &&
                selection.contains("a") && !selection.contains("b") && !selection.contains("c") &&
                !selection.contains("d"), "the removals did not leave exactly a");
        }},
        {"no_op_changes_keep_the_revision", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube");
            document.apply(change);
            Selection selection;
            selection.clear();
            check(selection.revision() == 0, "clear on an empty selection advanced the revision");
            selection.select("a");
            auto revision = selection.revision();
            selection.select("a");
            check(selection.revision() == revision, "select of the sole member advanced the revision");
            selection.replace({"a", "b"});
            revision = selection.revision();
            selection.replace({"a", "b"}, "b");
            check(selection.revision() == revision, "replace to the same state advanced the revision");
            selection.add_all({"a", "b"});
            selection.add_all({"b"}, "b");
            check(selection.revision() == revision, "add_all to the same state advanced the revision");
            check(!selection.prune(document) && selection.revision() == revision,
                "a prune that removed nothing advanced the revision");
        }},
        {"changes_advance_the_revision", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube");
            document.apply(change);
            Selection selection;
            const auto advances = [&](auto&& mutate, const char* failure) {
                const auto revision = selection.revision();
                mutate();
                check(selection.revision() != revision, failure);
            };
            advances([&] { selection.select("a"); }, "select did not advance the revision");
            advances([&] { selection.replace({"a", "b", "c"}); }, "replace did not advance the revision");
            advances([&] { selection.add_all({"a"}); }, "add_all did not advance the revision");
            advances([&] { selection.replace({"a", "b", "c"}); }, "a new order did not advance the revision");
            advances([&] { selection.replace({"a", "b", "c"}, "a"); },
                "a primary-only change did not advance the revision");
            check(selection.objects() == std::vector<std::string>{"a", "b", "c"} && selection.primary() == "a",
                "the primary-only change altered the order");
            advances([&] { check(selection.prune(document), "prune removed nothing"); },
                "prune did not advance the revision");
            advances([&] { selection.clear(); }, "clear did not advance the revision");
        }},
        {"prune_of_a_middle_id_keeps_the_order", [] {
            Document document;
            Change change;
            change.create("a", "cube").create("b", "cube").create("c", "cube");
            document.apply(change);
            Selection selection;
            selection.replace({"a", "b", "c"});
            Change remove;
            remove.remove("b");
            document.apply(remove);
            check(selection.prune(document) && selection.objects() == std::vector<std::string>{"a", "c"} &&
                selection.primary() == "c" && selection.contains("a") && selection.contains("c") &&
                !selection.contains("b"), "the prune did not keep a and c in order");
        }},
        {"prune_from_a_change_matches_a_full_prune", [] {
            std::mt19937 random(1);
            const auto below = [&random](int bound) { return static_cast<int>(random() % unsigned(bound)); };
            const auto id = [](int i) { return "o" + std::to_string(i); };
            for (int round = 0; round < 200; ++round) {
                Document document;
                Change make;
                for (int i = 0; i < 24; ++i) {
                    if (i < 4 || below(3) == 0) make.create(id(i), "cube");
                    else make.create_child(id(below(i)), id(i), "cube");
                }
                document.apply(make);
                Selection selection;
                std::vector<std::string> chosen;
                for (int i = 0; i < 24; ++i)
                    if (below(2)) chosen.push_back(id(i));
                std::shuffle(chosen.begin(), chosen.end(), random);
                const auto primary = chosen.empty() ? std::string() : chosen[std::size_t(below(int(chosen.size())))];
                selection.replace(chosen, primary);
                // Removals with their cascades, a re-created ID, a create that is removed again, sets and moves.
                Change edit;
                std::vector<bool> gone(24, false);
                const auto remove = [&](int i) {
                    edit.remove(id(i));
                    for (const auto& object : document.objects())
                        if (object == id(i) || document.is_ancestor(id(i), object))
                            gone[std::size_t(std::stoi(object.substr(1)))] = true;
                };
                for (int i = 0; i < 24; ++i) {
                    if (gone[std::size_t(i)]) continue;
                    switch (below(6)) {
                        case 0: remove(i); break;
                        case 1: edit.set(id(i), "x", double(round)); break;
                        case 2:
                            remove(i);
                            edit.create(id(i), "cube");
                            break;
                        default: break;
                    }
                }
                edit.create("fresh", "cube").remove("fresh");
                DocumentChange reported;
                const auto subscription = document.subscribe([&](const DocumentChange& change) { reported = change; });
                document.apply(edit);
                document.unsubscribe(subscription);
                auto full = selection, from_change = selection;
                const bool full_changed = full.prune(document);
                const auto revision = from_change.revision();
                const bool changed = from_change.prune(document, reported);
                check(changed == full_changed && from_change == full && (revision != from_change.revision()) == changed,
                    "a prune from the change differs from a full prune");
                for (const auto& object : from_change.objects())
                    check(from_change.contains(object), "the index lost a kept ID");
            }
        }},
        {"prune_from_a_change_passes_the_primary_on", [] {
            Document document;
            document.apply(Change().create("a", "cube").create("b", "cube").create("c", "cube"));
            Selection selection;
            selection.replace({"a", "b", "c"});
            DocumentChange reported;
            const auto subscription = document.subscribe([&](const DocumentChange& change) { reported = change; });
            document.apply(Change().remove("c"));
            check(selection.prune(document, reported) && selection.primary() == "b" &&
                selection.objects() == std::vector<std::string>{"a", "b"}, "the primary was not passed on");
            check(!selection.prune(document, reported), "a second prune changed the selection");
            Document other;
            other.apply(Change().create("b", "cube"));
            document.replace(std::move(other));
            document.unsubscribe(subscription);
            check(reported.replaced && selection.prune(document, reported) &&
                selection.objects() == std::vector<std::string>{"b"} && selection.primary() == "b",
                "a replace did not prune in full");
        }},
        {"a_moved_from_selection_is_empty", [] {
            Selection selection;
            selection.replace({"a", "b"});
            const auto revision = selection.revision();
            Selection moved(std::move(selection));
            check(moved.objects() == std::vector<std::string>{"a", "b"} && moved.primary() == "b" &&
                moved.revision() == revision && moved.contains("a"), "the move did not carry the state");
            check(selection.empty() && selection.primary().empty() && selection.revision() == 0 &&
                !selection.contains("a") && selection == Selection(), "the moved-from selection is not empty");
            Selection assigned;
            assigned.select("x");
            assigned = std::move(moved);
            check(assigned.objects() == std::vector<std::string>{"a", "b"} && assigned.revision() == revision &&
                !assigned.contains("x") && assigned.contains("b"), "the move assignment did not carry the state");
            check(moved.empty() && moved.primary().empty() && moved.revision() == 0 && !moved.contains("a"),
                "the moved-from selection is not empty after a move assignment");
            moved.add("z");
            check(moved.objects() == std::vector<std::string>{"z"} && moved.contains("z") && moved.revision() != 0,
                "a moved-from selection did not take a new member");
        }},
        {"invoke_reports_a_throwing_poll", invoke_reports_a_throwing_poll},
        {"object_types_refuse_bad_registrations", object_types_refuse_bad_registrations},
        {"object_types_carry_their_revision", object_types_carry_their_revision},
        {"unregistered_types_are_spatial", [] {
            ObjectTypes types;
            types.add("sequence", {"Sequence", true, false});
            check(types.spatial("cube") && !types.spatial("sequence"), "spatial");
            // A registration that changes what spatial() answers advances the revision, as every add and remove does.
            const auto before = types.revision();
            types.remove("sequence");
            const auto removed = types.revision();
            check(removed > before && types.spatial("sequence"), "removing the non-spatial type kept it non-spatial");
            types.add("sequence", {"Sequence", true});
            check(types.revision() > removed && types.spatial("sequence") && types.find("sequence")->spatial,
                "a registration without the flag is not spatial");
            ObjectTypeInfo info{"Track", false};
            check(info.spatial, "an info of a label and a flag is not spatial");
        }},
        {"shown_objects_cut_hidden_subtrees", shown_objects_cut_hidden_subtrees},
        {"evaluated_view_falls_back_to_the_document", evaluated_view_falls_back_to_the_document},
        {"a_view_of_another_document_is_refused", a_view_of_another_document_is_refused},
    });
}
