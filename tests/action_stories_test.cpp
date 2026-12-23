#include <rmlui_visual/action_stories_loader.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace rmlui_visual;
using Json = nlohmann::json;

namespace {

struct HandlerFailure {};

void expect(const Json& actual, const Json& expected, const std::string& what) {
    if (actual != expected)
        throw std::runtime_error(what + ": expected " + expected.dump() + ", got " + actual.dump());
}

Json sorted(std::vector<std::string> lines) {
    std::sort(lines.begin(), lines.end());
    return lines;
}

std::vector<std::string> parse_problems(const Json& document) {
    try {
        parse_action_stories(document.dump());
    } catch (const std::invalid_argument& error) {
        std::istringstream text(error.what());
        std::vector<std::string> lines;
        std::string line;
        std::getline(text, line);
        while (std::getline(text, line)) lines.push_back(line);
        return lines;
    }
    return {};
}

void set_keys(ContextKeyService& keys, const Json& values) {
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (it->is_boolean()) keys.set(it.key(), it->get<bool>());
        else if (it->is_number()) keys.set(it.key(), it->get<double>());
        else keys.set(it.key(), it->get<std::string>());
    }
}

Json progress_json(const ActionStoryProgress& story) {
    Json steps = Json::array();
    for (const auto state : story.steps) steps.push_back(action_step_state_name(state));
    Json result{{"state", action_story_state_name(story.state)}, {"steps", std::move(steps)}};
    if (story.current) result["current"] = *story.current;
    return result;
}

Json records_json(const ActionRecorder& recorder) {
    Json rows = Json::array();
    for (const auto& record : recorder.records()) {
        Json row{{"sequence", record.sequence}, {"parent", record.parent}, {"action", record.action},
            {"trigger", action_trigger_name(record.trigger)}};
        if (const auto& match = record.match)
            row["match"] = {{"story", match->story}, {"step", match->step},
                {"state", action_step_state_name(match->state)}};
        rows.push_back(std::move(row));
    }
    return rows;
}

// Commands go through the registry and interactions through perform(), as in a host.
class Replay {
    ContextKeyService keys_;
    ActionRegistry actions_;
    ActionRecorder recorder_;
    const Json* step_ = nullptr;

    // What a handler does, or what happens between two actions.
    void apply(const Json& step) {
        if (step.contains("set")) set_keys(keys_, step.at("set"));
        if (step.contains("follow")) recorder_.follow(step.at("follow").get<std::string>());
        if (step.contains("restart")) recorder_.restart(step.at("restart").get<std::string>());
        if (step.value("clear", false)) recorder_.clear();
        if (step.value("refresh", false)) recorder_.refresh();
    }

    void handle() {
        const auto& step = *step_;
        apply(step);
        if (step.contains("nested"))
            for (const auto& nested : step.at("nested")) dispatch(nested);
        if (step.value("throws", false)) throw HandlerFailure{};
    }

    void dispatch(const Json& step) {
        const auto id = step.at("do").get<std::string>();
        const auto trigger = parse_action_trigger(step.at("by").get<std::string>());
        check(trigger.has_value(), "The fixture names an unknown trigger");
        const auto* outer = std::exchange(step_, &step);
        bool threw = false;
        try {
            if (actions_.describe(id)) {
                const bool refused = step.value("refused", false);
                check(actions_.invoke(id, {}, *trigger) != refused, "Only the refused action may report false");
            } else {
                recorder_.perform(id, *trigger, [this] { handle(); });
            }
        } catch (const HandlerFailure&) {
            threw = true;
        }
        step_ = outer;
        check(threw == step.value("throws", false), "A handler's exception must reach the caller");
    }

public:
    Replay(const Json& fixture, const Json& trace)
        : recorder_(parse_action_stories(fixture.at("catalog").dump()), trace.at("host").get<std::string>(), keys_,
              trace.value("capacity", std::size_t{256})) {
        set_keys(keys_, trace.at("keys"));
        for (const auto& id : fixture.at("commands").at(trace.at("host").get<std::string>()))
            actions_.add({id.get<std::string>(), "Command"}, [this] { handle(); },
                [this] { return ActionStatus{true, !step_ || !step_->value("refused", false)}; });
        actions_.observe(&recorder_);
    }

    void run(const Json& trace) {
        std::size_t index = 0;
        for (const auto& step : trace.at("steps")) {
            const auto where = "step " + std::to_string(++index);
            if (step.contains("do")) dispatch(step);
            else apply(step);
            if (step.contains("followed")) expect(recorder_.followed(), step.at("followed"), where + " followed");
            if (!step.contains("progress")) continue;
            const auto& expected = step.at("progress");
            for (auto it = expected.begin(); it != expected.end(); ++it) {
                const auto& stories = recorder_.progress();
                const auto story = std::find_if(stories.begin(), stories.end(),
                    [&](const auto& entry) { return entry.story == it.key(); });
                check(story != stories.end(), "The recorder has no progress for a story of its host");
                expect(progress_json(*story), it.value(), where + " " + it.key());
            }
        }
        expect(records_json(recorder_), trace.at("records"), "records");
        expect(recorder_.dropped(), trace.value("dropped", 0), "dropped");
        if (!trace.contains("progress")) return;
        Json all = Json::array();
        for (const auto& story : recorder_.progress()) {
            auto row = progress_json(story);
            row["story"] = story.story;
            all.push_back(std::move(row));
        }
        expect(all, trace.at("progress"), "progress");
    }
};

void shared_catalog(const Json& fixture) {
    const auto catalog = parse_action_stories(fixture.at("catalog").dump());
    for (const auto& story : catalog.stories)
        if (fixture.at("sentences").contains(story.id))
            expect(action_story_sentence(story), fixture.at("sentences").at(story.id), story.id);
    for (const auto& lookup : fixture.at("lookups")) {
        Json found = Json::array();
        const auto action = lookup.at("action").get<std::string>();
        for (const auto* story : stories_for_action(catalog, action, lookup.at("host").get<std::string>()))
            found.push_back(story->id);
        expect(found, lookup.at("stories"), action);
    }
}

void shared_availability(const Json& fixture) {
    for (const auto& test : fixture.at("availability")) {
        ContextKeyService keys;
        set_keys(keys, test.at("keys"));
        const ActionRecorder recorder{parse_action_stories(fixture.at("catalog").dump()), "desktop", keys};
        const auto story = test.at("story").get<std::string>();
        expect(recorder.available(story), test.at("available"), story + " with " + test.at("keys").dump());
    }
}

void shared_rejections(const Json& fixture) {
    for (const auto& test : fixture.at("invalid"))
        expect(sorted(parse_problems(test.at("document"))), sorted(test.at("problems").get<std::vector<std::string>>()),
            test.at("name").get<std::string>());
}

void shared_coverage(const Json& fixture) {
    for (const auto& test : fixture.at("coverage")) {
        const auto host = test.at("host").get<std::string>();
        const auto& document = test.contains("document") ? test.at("document") : fixture.at("catalog");
        const auto& commands = test.contains("commands") ? test.at("commands") : fixture.at("commands").at(host);
        const auto problems = action_story_problems(parse_action_stories(document.dump()),
            commands.get<std::vector<std::string>>(), host);
        expect(sorted(problems), sorted(test.at("problems").get<std::vector<std::string>>()),
            test.at("name").get<std::string>());
    }
}

ActionStoryCatalog one_story(std::vector<ActionStoryStep> steps) {
    ActionStoryCatalog catalog;
    catalog.stories.push_back({"story", "tester", "act", "it shows", {}, {}, std::move(steps)});
    return catalog;
}

void handlers_can_replace_themselves() {
    ContextKeyService keys;
    ActionRegistry actions;
    ActionRecorder recorder{one_story({{{"once"}, {}, "Done", "done", {}}}), "desktop", keys};
    recorder.follow("story");
    actions.observe(&recorder);
    actions.add({"once", "Once"}, [&] {
        actions.remove("once");
        actions.add({"once", "Again"}, [] {});
        keys.set("done", true);
    });
    check(actions.invoke("once", {}, ActionTrigger::Click) && recorder.records().size() == 1 &&
            recorder.records().front().action == "once" &&
            recorder.progress().front().state == ActionStoryState::Completed,
        "Replacing the running action's binding must not lose its result");
    check(actions.invoke("once") && recorder.records().back().parent == 0,
        "The replacement must not look nested in the action that installed it");
}

void handlers_can_detach_or_clear_the_recorder() {
    ContextKeyService keys;
    ActionRegistry actions;
    ActionRecorder recorder{one_story({{{"detach", "clear"}, {}, "Done", {}, {"done"}}}), "desktop", keys};
    actions.observe(&recorder);
    recorder.follow("story");
    actions.add({"clear", "Clear"}, [&] {
        keys.set("done", true);
        recorder.clear();
    });
    actions.add({"detach", "Detach"}, [&] {
        keys.set("done", false);
        actions.observe(nullptr);
    });
    check(actions.invoke("clear", {}, ActionTrigger::Menu) && recorder.records().empty() &&
            recorder.progress().front().state == ActionStoryState::Idle,
        "An action that clears the recorder must not write its result afterwards");
    recorder.follow("story");
    check(actions.invoke("detach", {}, ActionTrigger::Menu) &&
            recorder.progress().front().state == ActionStoryState::Completed,
        "Detaching during an action must still finish that action");
    check(actions.invoke("detach", {}, ActionTrigger::Menu) && recorder.records().size() == 1,
        "A detached recorder must see nothing more");
}

void both_conditions_must_hold() {
    ContextKeyService keys;
    ActionRecorder recorder{one_story({{{"load"}, {}, "Loaded", "ready", {"name", "size"}}}), "desktop", keys};
    recorder.follow("story");
    const auto state = [&] { return recorder.progress().front().steps.front(); };
    keys.set("ready", true);
    recorder.perform("load", ActionTrigger::Click, [] {});
    check(state() == ActionStepState::Pending, "A clause that already held does not prove a change");
    keys.set("ready", false);
    keys.set("size", 2.0);
    recorder.refresh();
    check(state() == ActionStepState::Pending, "A change alone does not satisfy the clause");
    const auto revision = recorder.revision();
    keys.set("ready", true);
    recorder.refresh();
    check(state() == ActionStepState::Met && recorder.revision() != revision,
        "The clause and one changed key together meet the step");
}

}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    const auto fixture = Json::parse(input);
    std::vector<TestCase> cases{
        {"shared catalog", [&] { shared_catalog(fixture); }},
        {"shared availability", [&] { shared_availability(fixture); }},
        {"shared rejections", [&] { shared_rejections(fixture); }},
        {"shared coverage", [&] { shared_coverage(fixture); }},
        {"self-removing action", handlers_can_replace_themselves},
        {"detaching and clearing handlers", handlers_can_detach_or_clear_the_recorder},
        {"expect and changes", both_conditions_must_hold},
    };
    for (const auto& trace : fixture.at("traces"))
        cases.push_back({trace.at("name").get_ref<const std::string&>().c_str(),
            [&fixture, &trace] { Replay(fixture, trace).run(trace); }});
    return run_cases("action_stories_test", cases);
}
