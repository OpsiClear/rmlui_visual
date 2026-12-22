#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {
namespace {

bool contains(const std::vector<std::string>& list, std::string_view value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

bool on_host(const std::vector<std::string>& hosts, std::string_view host) {
    return hosts.empty() || contains(hosts, host);
}

void check_host(std::string_view host) {
    if (host != "desktop" && host != "web") throw std::invalid_argument("Unknown story host: " + std::string(host));
}

bool performs(const ActionStoryStep& step, std::string_view action, ActionTrigger trigger) {
    const auto& triggers = step.triggers;
    const bool accepted = triggers.empty() ? trigger != ActionTrigger::Program
                                           : std::find(triggers.begin(), triggers.end(), trigger) != triggers.end();
    return accepted && contains(step.actions, action);
}

}

std::vector<std::string> action_story_problems(const ActionStoryCatalog& catalog,
        const std::vector<std::string>& commands, std::string_view host) {
    check_host(host);
    const std::set<std::string_view> registered(commands.begin(), commands.end());
    auto available = registered;
    std::vector<std::string> problems;
    for (const auto& interaction : catalog.interactions) {
        if (registered.count(interaction.id))
            problems.push_back("interaction " + interaction.id + ": reuses a command ID");
        if (on_host(interaction.hosts, host)) available.insert(interaction.id);
    }
    const auto on = " on " + std::string(host);
    std::set<std::string_view> covered;
    for (const auto& story : catalog.stories) {
        if (!on_host(story.hosts, host)) continue;
        for (std::size_t i = 0; i < story.steps.size(); ++i) {
            for (const auto& action : story.steps[i].actions) {
                covered.insert(action);
                if (!available.count(action))
                    problems.push_back("story " + story.id + " step " + std::to_string(i + 1) + ": unknown action \"" +
                        action + "\"" + on);
            }
        }
    }
    for (const auto& command : commands)
        if (!covered.count(command)) problems.push_back("command " + command + ": no story" + on);
    for (const auto& interaction : catalog.interactions)
        if (on_host(interaction.hosts, host) && !covered.count(interaction.id))
            problems.push_back("interaction " + interaction.id + ": no story" + on);
    return problems;
}

std::string action_story_sentence(const ActionStory& story) {
    const bool vowel = !story.role.empty() &&
        std::string_view("aeiouAEIOU").find(story.role.front()) != std::string_view::npos;
    return localize(vowel ? message("As an {role}, I want to {want}, so that {benefit}.") :
        message("As a {role}, I want to {want}, so that {benefit}."),
        {{"role", localize(story.role)}, {"want", localize(story.want)}, {"benefit", localize(story.benefit)}});
}

std::vector<const ActionStory*> stories_for_action(const ActionStoryCatalog& catalog, std::string_view action,
        std::string_view host) {
    check_host(host);
    std::vector<const ActionStory*> result;
    for (const auto& story : catalog.stories) {
        if (on_host(story.hosts, host) && std::any_of(story.steps.begin(), story.steps.end(),
                [&](const auto& step) { return contains(step.actions, action); }))
            result.push_back(&story);
    }
    return result;
}

std::string_view action_step_state_name(ActionStepState state) {
    constexpr std::array<std::string_view, 4> names{"idle", "pending", "met", "unmet"};
    return names[static_cast<std::size_t>(state)];
}

std::string_view action_story_state_name(ActionStoryState state) {
    constexpr std::array<std::string_view, 4> names{"idle", "active", "completed", "unmet"};
    return names[static_cast<std::size_t>(state)];
}

ActionRecorder::ActionRecorder(ActionStoryCatalog catalog, std::string_view host, const ContextKeyService& keys,
        std::size_t capacity)
    : catalog_(std::move(catalog)), keys_(keys), capacity_(capacity) {
    check_host(host);
    if (!capacity_) throw std::invalid_argument("An action recorder needs a nonzero capacity");
    for (const auto& story : catalog_.stories) {
        if (!on_host(story.hosts, host)) continue;
        if (story.steps.empty()) throw std::invalid_argument("An action story needs a step: " + story.id);
        Track track{&story, {}, {}, {}};
        track.expected.reserve(story.steps.size());
        for (const auto& step : story.steps) {
            auto clause = WhenClause::parse(step.expect);
            if (!clause) throw std::invalid_argument("Invalid expect clause in action story: " + story.id);
            track.expected.push_back(std::move(*clause));
        }
        tracks_.push_back(std::move(track));
        progress_.push_back({story.id, ActionStoryState::Idle,
            std::vector<ActionStepState>(story.steps.size(), ActionStepState::Idle)});
    }
}

void ActionRecorder::before_action(std::string_view id, ActionTrigger trigger) {
    ActionRecord record;
    record.action = id;
    if (running_.empty()) {
        // A result that arrived since the last check still counts for the step that asked for it.
        refresh();
        matched_.clear();
        record.trigger = trigger;
        for (std::size_t i = 0; i < tracks_.size(); ++i) {
            const auto step = next_step(i, id, trigger);
            if (!step) continue;
            begin_step(i, *step);
            matched_.push_back(i);
            record.matches.push_back({progress_[i].story, *step, ActionStepState::Pending});
        }
    } else {
        record.parent = running_.back();
    }
    record.sequence = ++sequence_;
    running_.push_back(record.sequence);
    if (records_.size() == capacity_) {
        records_.pop_front();
        ++dropped_;
    }
    records_.push_back(std::move(record));
    ++revision_;
}

void ActionRecorder::after_action() {
    running_.pop_back();
    if (!running_.empty()) return;
    for (const auto track : matched_) check_result(track);
    matched_.clear();
}

void ActionRecorder::refresh() {
    if (!running_.empty()) return;
    const auto keys = keys_.effective_revision();
    if (checked_keys_ == keys) return;
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        const auto cursor = tracks_[i].cursor;
        if (cursor && progress_[i].steps[*cursor] == ActionStepState::Pending) check_result(i);
    }
    checked_keys_ = keys;
}

void ActionRecorder::clear() {
    records_.clear();
    matched_.clear();
    dropped_ = 0;
    for (auto& track : tracks_) track.cursor.reset();
    for (auto& story : progress_) {
        story.state = ActionStoryState::Idle;
        std::fill(story.steps.begin(), story.steps.end(), ActionStepState::Idle);
    }
    ++revision_;
}

std::optional<std::size_t> ActionRecorder::next_step(std::size_t track, std::string_view action,
        ActionTrigger trigger) const {
    const auto& steps = tracks_[track].story->steps;
    const auto& cursor = tracks_[track].cursor;
    const bool first = performs(steps.front(), action, trigger);
    // One action can both end a story and start it, as a toggle does. A completed story starts over.
    if (first && progress_[track].state == ActionStoryState::Completed) return std::size_t{0};
    for (auto i = cursor ? *cursor + 1 : 0; i < steps.size(); ++i) {
        if (performs(steps[i], action, trigger)) return i;
        if (!steps[i].optional) break;
    }
    if (cursor && performs(steps[*cursor], action, trigger)) return cursor;
    if (cursor && first) return std::size_t{0};
    return {};
}

void ActionRecorder::begin_step(std::size_t index, std::size_t step) {
    auto& track = tracks_[index];
    auto& steps = progress_[index].steps;
    if (track.cursor && *track.cursor != step && steps[*track.cursor] == ActionStepState::Pending)
        settle(index, ActionStepState::Unmet);
    if (track.cursor && step < *track.cursor) std::fill(steps.begin(), steps.end(), ActionStepState::Idle);
    track.cursor = step;
    steps[step] = ActionStepState::Pending;
    track.before.clear();
    for (const auto& key : track.story->steps[step].changes) track.before.push_back(keys_.get(key));
    update_story(index);
}

void ActionRecorder::check_result(std::size_t index) {
    const auto& track = tracks_[index];
    const auto& changes = track.story->steps[*track.cursor].changes;
    if (!track.expected[*track.cursor].evaluate(keys_)) return;
    bool changed = changes.empty();
    for (std::size_t i = 0; i < changes.size() && !changed; ++i) changed = keys_.get(changes[i]) != track.before[i];
    if (changed) settle(index, ActionStepState::Met);
}

// Only the current step can be pending, so every pending match of the story shares the verdict.
void ActionRecorder::settle(std::size_t index, ActionStepState state) {
    auto& story = progress_[index];
    story.steps[*tracks_[index].cursor] = state;
    for (auto& record : records_)
        for (auto& match : record.matches)
            if (match.state == ActionStepState::Pending && match.story == story.story) match.state = state;
    update_story(index);
    ++revision_;
}

void ActionRecorder::update_story(std::size_t index) {
    const auto& steps = tracks_[index].story->steps;
    auto& story = progress_[index];
    story.state = story.steps.back() == ActionStepState::Met ? ActionStoryState::Completed : ActionStoryState::Active;
    for (std::size_t i = 0; i < steps.size(); ++i)
        if (!steps[i].optional && story.steps[i] == ActionStepState::Unmet) story.state = ActionStoryState::Unmet;
}

}
