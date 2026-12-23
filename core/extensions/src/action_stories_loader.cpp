#include <rmlui_visual/action_stories_loader.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;

class StoryReader {
    std::vector<std::string> problems_;

    void report(const std::string& where, const std::string& what) { problems_.push_back(where + ": " + what); }

    static bool is_text(const Json& value) {
        return value.is_string() &&
            value.get_ref<const std::string&>().find_first_not_of(" \t\r\n") != std::string::npos;
    }

    bool object(const Json& value, const std::string& where, std::initializer_list<std::string_view> keys) {
        if (!value.is_object()) {
            report(where, "must be an object");
            return false;
        }
        for (auto it = value.begin(); it != value.end(); ++it)
            if (std::find(keys.begin(), keys.end(), it.key()) == keys.end())
                report(where, "unknown key \"" + it.key() + "\"");
        return true;
    }

    std::string text(const Json& value, const char* key, const std::string& where, bool required = true) {
        const auto found = value.find(key);
        if (found == value.end() && !required) return {};
        if (found != value.end() && is_text(*found)) return found->get<std::string>();
        report(where, std::string(key) + " must be nonempty text");
        return {};
    }

    std::vector<std::string> texts(const Json& value, const char* key, const std::string& where,
            bool required = false) {
        const auto found = value.find(key);
        if (found == value.end() && !required) return {};
        if (found == value.end() || !found->is_array() || found->empty() ||
                !std::all_of(found->begin(), found->end(), is_text)) {
            report(where, std::string(key) + " must be a nonempty list of text");
            return {};
        }
        auto result = found->get<std::vector<std::string>>();
        std::set<std::string_view> seen;
        for (const auto& item : result)
            if (!seen.insert(item).second) report(where, std::string("duplicate ") + key + " entry \"" + item + "\"");
        return result;
    }

    std::vector<std::string> hosts(const Json& value, const std::string& where) {
        auto result = texts(value, "hosts", where);
        for (const auto& host : result)
            if (host != "desktop" && host != "web") report(where, "unknown host \"" + host + "\"");
        return result;
    }

    // The rows of a nonempty list, or nothing after reporting a problem.
    const Json::array_t* rows(const Json& value, const char* key, const std::string& where, bool required = true) {
        const auto found = value.find(key);
        if (found == value.end() && !required) return nullptr;
        if (found != value.end() && found->is_array() && !found->empty()) return &found->get_ref<const Json::array_t&>();
        report(where, std::string(key) + " must be a nonempty list");
        return nullptr;
    }

    // Names a row by its ID where it has one, and by its position otherwise.
    static std::string row_name(const Json& row, const char* kind, const char* list, std::size_t index) {
        if (row.is_object())
            if (const auto id = row.find("id"); id != row.end() && is_text(*id))
                return std::string(kind) + " " + id->get_ref<const std::string&>();
        return std::string(list) + "[" + std::to_string(index) + "]";
    }

    void check_duplicate(std::set<std::string>& ids, const std::string& id, const std::string& where) {
        if (!id.empty() && !ids.insert(id).second) report(where, "duplicate ID");
    }

    ActionStoryStep step(const Json& value, const std::string& where) {
        ActionStoryStep result;
        result.title = text(value, "title", where, false);
        result.actions = texts(value, "actions", where, true);
        for (const auto& name : texts(value, "triggers", where)) {
            if (const auto trigger = parse_action_trigger(name)) result.triggers.push_back(*trigger);
            else report(where, "unknown trigger \"" + name + "\"");
        }
        result.result = text(value, "result", where);
        result.expect = text(value, "expect", where, false);
        if (!WhenClause::parse(result.expect)) report(where, "invalid expect clause");
        result.changes = texts(value, "changes", where);
        if (!value.contains("expect") && !value.contains("changes")) report(where, "needs expect or changes");
        if (const auto optional = value.find("optional"); optional != value.end()) {
            if (!optional->is_boolean()) report(where, "optional must be true or false");
            else result.optional = optional->get<bool>();
        }
        return result;
    }

public:
    ActionStoryCatalog read(const Json& document) {
        ActionStoryCatalog catalog;
        const std::string root = "document";
        if (object(document, root, {"interactions", "stories"})) {
            std::set<std::string> ids;
            if (const auto* list = rows(document, "interactions", root, false)) {
                for (std::size_t i = 0; i < list->size(); ++i) {
                    const auto& value = (*list)[i];
                    const auto where = row_name(value, "interaction", "interactions", i);
                    if (!object(value, where, {"id", "title", "hosts"})) continue;
                    ActionInteraction interaction;
                    interaction.id = text(value, "id", where);
                    interaction.title = text(value, "title", where);
                    interaction.hosts = hosts(value, where);
                    check_duplicate(ids, interaction.id, where);
                    catalog.interactions.push_back(std::move(interaction));
                }
            }
            ids.clear();
            if (const auto* list = rows(document, "stories", root)) {
                for (std::size_t i = 0; i < list->size(); ++i) {
                    const auto& value = (*list)[i];
                    const auto where = row_name(value, "story", "stories", i);
                    if (!object(value, where, {"id", "group", "role", "want", "benefit", "given", "when", "keywords",
                            "hosts", "steps"})) continue;
                    ActionStory story;
                    story.id = text(value, "id", where);
                    story.group = text(value, "group", where, false);
                    story.role = text(value, "role", where);
                    story.want = text(value, "want", where);
                    story.benefit = text(value, "benefit", where);
                    story.given = text(value, "given", where, false);
                    story.when = text(value, "when", where, false);
                    if (!WhenClause::parse(story.when)) report(where, "invalid when clause");
                    // Someone who cannot start the story needs to know what to do first.
                    if (value.contains("when") && !value.contains("given")) report(where, "when needs given");
                    story.keywords = text(value, "keywords", where, false);
                    story.hosts = hosts(value, where);
                    check_duplicate(ids, story.id, where);
                    if (const auto* steps = rows(value, "steps", where)) {
                        story.steps.reserve(steps->size());
                        for (std::size_t s = 0; s < steps->size(); ++s) {
                            const auto& row = (*steps)[s];
                            const auto step_where = where + " step " + std::to_string(s + 1);
                            if (object(row, step_where, {"title", "actions", "triggers", "result", "expect", "changes",
                                    "optional"})) story.steps.push_back(step(row, step_where));
                        }
                        if (!story.steps.empty() && std::all_of(story.steps.begin(), story.steps.end(),
                                [](const auto& step) { return step.optional; }))
                            report(where, "needs a step that is not optional");
                    }
                    catalog.stories.push_back(std::move(story));
                }
            }
        }
        if (problems_.empty()) return catalog;
        std::string message = "Invalid action stories:";
        for (const auto& problem : problems_) message += "\n" + problem;
        throw std::invalid_argument(message);
    }
};

}

ActionStoryCatalog parse_action_stories(std::string_view json) {
    Json document;
    try {
        document = Json::parse(json.begin(), json.end());
    } catch (const Json::exception& error) {
        throw std::invalid_argument(std::string("Invalid action stories: ") + error.what());
    }
    return StoryReader{}.read(document);
}

}
