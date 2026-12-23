#include <rmlui_visual/action_stories_loader.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/story_guide.hpp>
#include <nlohmann/json.hpp>

#include "check.hpp"

#include <algorithm>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace rmlui_visual;
using Json = nlohmann::json;

namespace {

constexpr StoryGuideColors colors{0x00aa00, 0x0000ff};

void expect(const Json& actual, const Json& expected, const std::string& what) {
    if (actual != expected)
        throw std::runtime_error(what + ": expected " + expected.dump() + ", got " + actual.dump());
}

void set_keys(ContextKeyService& keys, const Json& values) {
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (it->is_boolean()) keys.set(it.key(), it->get<bool>());
        else if (it->is_number()) keys.set(it.key(), it->get<double>());
        else keys.set(it.key(), it->get<std::string>());
    }
}

// Empty text is left out, as in the fixture.
Json rows_json(const std::vector<CollectionRow>& rows) {
    Json result = Json::array();
    for (const auto& row : rows) {
        Json item{{"id", row.id}, {"depth", row.depth}, {"icon", row.icon}, {"title", row.title}};
        if (!row.parent.empty()) item["parent"] = row.parent;
        if (!row.detail.empty()) item["detail"] = row.detail;
        if (!row.icon_label.empty()) item["iconLabel"] = row.icon_label;
        if (row.expanded) item["expanded"] = *row.expanded;
        if (row.color) item["color"] = *row.color == colors.done ? "done" : "action";
        if (row.layout == CollectionRowLayout::Wrapped) item["layout"] = "Wrapped";
        result.push_back(std::move(item));
    }
    return result;
}

Json items_json(const std::vector<CommandContribution>& items) {
    Json result = Json::array();
    for (const auto& item : items) {
        Json row{{"id", item.id}, {"title", item.title}, {"detail", item.detail}};
        if (!item.category.empty()) row["category"] = item.category;
        if (item.checked) row["checked"] = true;
        result.push_back(std::move(row));
    }
    return result;
}

std::vector<std::string_view> search(const std::vector<CommandContribution>& items, std::string_view query) {
    QuickPick pick;
    pick.update(query, items);
    std::vector<std::string_view> found;
    for (const auto index : pick.results()) found.push_back(items[index].id);
    return found;
}

struct Host {
    ContextKeyService keys;
    ActionRegistry actions;
    ActionRecorder recorder;
    StoryGuide guide{recorder, actions, keys};
    Json statuses = Json::object();
    std::function<void()> handle = [] {};
    std::size_t polls = 0;

    explicit Host(const Json& fixture)
        : recorder(parse_action_stories(fixture.at("catalog").dump()), "desktop", keys) {
        for (const auto& command : fixture.at("commands")) {
            ActionDefinition definition;
            definition.id = command.at("id").get<std::string>();
            definition.title = command.at("title").get<std::string>();
            definition.category = command.value("category", "");
            definition.shortcut = command.value("shortcut", "");
            if (command.at("placed").get<bool>()) definition.placements = {{"menubar.view"}};
            const auto id = definition.id;
            actions.add(std::move(definition), [this] { handle(); }, [this, id] {
                ++polls;
                const auto status = statuses.value(id, Json::object());
                return ActionStatus{status.value("visible", true), status.value("enabled", true), false,
                    status.value("disabledReason", "")};
            });
        }
        actions.observe(&recorder);
    }

    void run(const std::string& id, ActionTrigger trigger, std::function<void()> handler) {
        handle = std::move(handler);
        if (actions.describe(id)) check(actions.invoke(id, {}, trigger), "The scenario runs a disabled command");
        else recorder.perform(id, trigger, handle);
    }
};

void shared_scenario(const Json& fixture, const Json& scenario) {
    struct Language {
        ~Language() { select_language("en"); }
    } restore;
    if (scenario.contains("messages")) add_messages(scenario.at("messages").dump());
    if (scenario.contains("language"))
        check(select_language(scenario.at("language").get<std::string>()), "Unknown language in the fixture");
    Host host(fixture);
    auto& guide = host.guide;
    set_keys(host.keys, scenario.at("keys"));
    host.statuses = scenario.value("status", Json::object());

    std::size_t index = 0;
    for (const auto& step : scenario.at("steps")) {
        const auto where = " after step " + std::to_string(++index);
        if (step.contains("status")) host.statuses = step.at("status");
        const auto change = [&] {
            if (step.contains("set")) set_keys(host.keys, step.at("set"));
            if (step.contains("open")) guide.open(step.at("open").get<std::string>());
        };
        if (step.contains("do")) {
            host.run(step.at("do").get<std::string>(), *parse_action_trigger(step.at("by").get<std::string>()), change);
        } else {
            change();
            if (step.contains("set")) host.recorder.refresh();
        }
        if (step.value("close", false)) guide.close();
        if (step.contains("select"))
            expect(guide.select(step.at("select").get<std::string>()), step.value("runs", ""), "command" + where);

        expect(guide.take_announcement(), step.value("announcement", ""), "announcement" + where);
        if (step.contains("story")) expect(guide.story(), step.at("story"), "story" + where);
        if (step.contains("focus")) expect(guide.focus_row(), step.at("focus"), "focus" + where);
        // The rows are current in every step, not only in those that list them.
        const auto rows = rows_json(guide.rows(colors));
        if (step.contains("rows")) expect(rows, step.at("rows"), "rows" + where);
        if (!step.contains("items")) continue;
        const auto& items = guide.items();
        auto expected = step.at("items");
        for (auto& item : expected) {
            const auto id = item.at("id").get<std::string>();
            for (const auto& query : item.value("found", Json::array())) {
                const auto found = search(items, query.get<std::string>());
                check(std::find(found.begin(), found.end(), id) != found.end(), "A search does not find its story");
            }
            item.erase("found");
        }
        expect(items_json(items), expected, "items" + where);
        check(std::is_sorted(items.begin(), items.end(), [](const auto& a, const auto& b) {
            return a.priority > b.priority;
        }), "The picker does not keep the catalog order");
    }
}

void unchanged_frames_only_ask_for_the_open_step(const Json& fixture) {
    Host host(fixture);
    set_keys(host.keys, {{"page", "table"}, {"runs", 2}, {"panelOpen", true}});
    auto& guide = host.guide;
    guide.open("compare-runs");
    guide.items();
    guide.rows(colors);
    const auto cost = [&](const auto& call) {
        host.polls = 0;
        call();
        return host.polls;
    };
    check(cost([&] { guide.items(); }) == 0 && cost([&] { guide.rows(colors); }) == 1,
        "An unchanged frame built the items or the rows again");
    host.run("report.copy", ActionTrigger::Click, [] {});
    check(cost([&] { guide.items(); }) == 0 && cost([&] { guide.rows(colors); }) == 1,
        "An action outside the story built the items or the rows again");
    host.statuses = {{"compare.open", {{"enabled", false}, {"disabledReason", "Open a run first."}}}};
    const auto& rows = guide.rows(colors);
    check(rows[1].detail.find("Open a run first.") != std::string::npos && rows[2].id == "story:step:1",
        "The open step does not follow its command");
}

void the_recorder_decides_what_is_open(const Json& fixture) {
    Host host(fixture);
    auto& guide = host.guide;
    guide.open("share-report");
    guide.select("story:step:3");
    host.recorder.follow("pick-goal");
    check(guide.story() == "pick-goal" && guide.focus_row() == "story:step:0" && guide.rows(colors).size() == 5,
        "The pane kept a step of the story that was open before");
    host.recorder.clear();
    check(guide.story().empty() && guide.focus_row().empty() && guide.rows(colors).empty() &&
            guide.select("story:run").empty(),
        "Clearing the recorder left its story open");
}

}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1]);
    const auto fixture = Json::parse(input);
    std::vector<TestCase> cases{
        {"unchanged frames", [&] { unchanged_frames_only_ask_for_the_open_step(fixture); }},
        {"a recorder that the host drives", [&] { the_recorder_decides_what_is_open(fixture); }},
    };
    for (const auto& scenario : fixture.at("scenarios"))
        cases.push_back({scenario.at("name").get_ref<const std::string&>().c_str(),
            [&fixture, &scenario] { shared_scenario(fixture, scenario); }});
    return run_cases("story_guide_test", cases);
}
