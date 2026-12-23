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
    constexpr std::array<std::string_view, 3> names{"idle", "pending", "met"};
    return names[static_cast<std::size_t>(state)];
}

std::string_view action_story_state_name(ActionStoryState state) {
    constexpr std::array<std::string_view, 3> names{"idle", "active", "completed"};
    return names[static_cast<std::size_t>(state)];
}

ActionRecorder::ActionRecorder(ActionStoryCatalog catalog, std::string_view host, const ContextKeyService& keys,
        std::size_t capacity)
    : catalog_(std::move(catalog)), keys_(keys), capacity_(capacity) {
    check_host(host);
    if (!capacity_) throw std::invalid_argument("An action recorder needs a nonzero capacity");
    for (const auto& story : catalog_.stories) {
        if (!on_host(story.hosts, host)) continue;
        if (std::all_of(story.steps.begin(), story.steps.end(), [](const auto& step) { return step.optional; }))
            throw std::invalid_argument("An action story needs a step that is not optional: " + story.id);
        auto when = WhenClause::parse(story.when);
        if (!when) throw std::invalid_argument("Invalid when clause in action story: " + story.id);
        Track track{&story, std::move(*when), {}, {}};
        track.expected.reserve(story.steps.size());
        for (const auto& step : story.steps) {
            auto clause = WhenClause::parse(step.expect);
            if (!clause) throw std::invalid_argument("Invalid expect clause in action story: " + story.id);
            track.expected.push_back(std::move(*clause));
        }
        tracks_.push_back(std::move(track));
        progress_.push_back({story.id, ActionStoryState::Idle,
            std::vector<ActionStepState>(story.steps.size(), ActionStepState::Idle), {}});
        update_story(progress_.size() - 1);
    }
}

void ActionRecorder::before_action(std::string_view id, ActionTrigger trigger) {
    ActionRecord record;
    record.sequence = ++sequence_;
    record.action = id;
    if (running_.empty()) {
        // A result that arrived since the last check still counts for the step that asked for it.
        refresh();
        record.trigger = trigger;
        if (followed_) {
            const auto& steps = tracks_[*followed_].story->steps;
            for (std::size_t i = 0; i < steps.size(); ++i) {
                if (!performs(steps[i], id, trigger)) continue;
                auto& attempt = attempts_.emplace_back(Attempt{*followed_, i, {}, record.sequence});
                for (const auto& key : steps[i].changes) attempt.before.push_back(keys_.get(key));
            }
        }
        if (!attempts_.empty()) stop_waiting();
    } else {
        record.parent = running_.back();
    }
    running_.push_back(record.sequence);
    if (records_.size() == capacity_) {
        records_.pop_front();
        ++dropped_;
    }
    records_.push_back(std::move(record));
}

void ActionRecorder::after_action() {
    running_.pop_back();
    if (!running_.empty()) return;
    judge_action();
    look();
}

void ActionRecorder::refresh() {
    // A handler can pass through states that the user never sees.
    if (running_.empty() && checked_keys_ != keys_.effective_revision()) look();
}

void ActionRecorder::follow(std::string_view story) {
    const auto next = story.empty() ? std::optional<std::size_t>{} : track(story);
    if (followed_ != next) {
        stop_waiting();
        followed_ = next;
        ++progress_revision_;
        checked_keys_.reset();
    }
    refresh();
}

const std::string& ActionRecorder::followed() const {
    static const std::string none;
    return followed_ ? progress_[*followed_].story : none;
}

void ActionRecorder::restart(std::string_view story) {
    const auto index = track(story);
    if (followed_ == index) stop_waiting();
    // The running action has nothing left to finish here.
    if (!attempts_.empty() && attempts_.front().track == index) attempts_.clear();
    tracks_[index].last.reset();
    auto& steps = progress_[index].steps;
    std::fill(steps.begin(), steps.end(), ActionStepState::Idle);
    update_story(index);
    ++progress_revision_;
    checked_keys_.reset();
    refresh();
}

void ActionRecorder::clear() {
    records_.clear();
    attempts_.clear();
    waiting_.reset();
    followed_.reset();
    dropped_ = 0;
    for (std::size_t i = 0; i < tracks_.size(); ++i) {
        tracks_[i].last.reset();
        std::fill(progress_[i].steps.begin(), progress_[i].steps.end(), ActionStepState::Idle);
        update_story(i);
    }
    ++progress_revision_;
}

bool ActionRecorder::available(std::string_view story) const { return tracks_[track(story)].when.evaluate(keys_); }

std::size_t ActionRecorder::track(std::string_view story) const {
    const auto found = std::find_if(progress_.begin(), progress_.end(),
        [&](const auto& progress) { return progress.story == story; });
    if (found == progress_.end()) throw std::invalid_argument("Unknown action story: " + std::string(story));
    return static_cast<std::size_t>(found - progress_.begin());
}

bool ActionRecorder::finished(const Attempt& attempt) const {
    return progress_[attempt.track].steps[attempt.step] == ActionStepState::Met;
}

bool ActionRecorder::holds(const Attempt& attempt) const {
    const auto& track = tracks_[attempt.track];
    if (!track.expected[attempt.step].evaluate(keys_)) return false;
    const auto& changes = track.story->steps[attempt.step].changes;
    if (changes.empty()) return true;
    for (std::size_t i = 0; i < changes.size(); ++i)
        if (keys_.get(changes[i]) != attempt.before[i]) return true;
    return false;
}

void ActionRecorder::judge_action() {
    if (attempts_.empty()) return;
    const auto first = [&](bool done, bool held) {
        return std::find_if(attempts_.begin(), attempts_.end(),
            [&](const Attempt& attempt) { return finished(attempt) == done && (!held || holds(attempt)); });
    };
    // An unfinished step comes first even if it has to wait: the host may publish its keys after the handler, so that
    // the result of a finished step still seems to hold.
    auto match = first(false, true);
    if (match == attempts_.end()) match = first(false, false);
    if (match == attempts_.end()) match = first(true, true);
    if (match == attempts_.end()) match = attempts_.begin();
    if (holds(*match)) {
        settle(*match, ActionStepState::Met);
    } else {
        // The handler may have opened another story, and only the followed one waits.
        const bool waits = match->track == followed_;
        settle(*match, waits ? ActionStepState::Pending : ActionStepState::Idle);
        if (waits) waiting_ = std::move(*match);
    }
    attempts_.clear();
}

void ActionRecorder::stop_waiting() {
    if (!waiting_) return;
    settle(*waiting_, ActionStepState::Idle);
    waiting_.reset();
}

// Finds what the context keys prove without an action: the result that a step waits for, and every state that holds.
void ActionRecorder::look() {
    checked_keys_ = keys_.effective_revision();
    if (!followed_) return;
    if (waiting_ && holds(*waiting_)) {
        settle(*waiting_, ActionStepState::Met);
        waiting_.reset();
    }
    const auto& track = tracks_[*followed_];
    auto& states = progress_[*followed_].steps;
    bool changed = false;
    for (std::size_t i = 0; i < states.size(); ++i) {
        if (states[i] == ActionStepState::Met || !track.story->steps[i].changes.empty() ||
                !track.expected[i].evaluate(keys_)) continue;
        states[i] = ActionStepState::Met;
        changed = true;
    }
    if (!changed) return;
    update_story(*followed_);
    ++progress_revision_;
}

// The step and the action's record share the verdict, except that a finished step stays finished.
void ActionRecorder::settle(const Attempt& attempt, ActionStepState verdict) {
    auto& track = tracks_[attempt.track];
    auto& step = progress_[attempt.track].steps[attempt.step];
    if (step != ActionStepState::Met) step = verdict;
    if (verdict == ActionStepState::Met) track.last = attempt.step;
    // Sequences have no gaps, but the ring can have dropped the record.
    if (!records_.empty() && attempt.sequence >= records_.front().sequence)
        records_[static_cast<std::size_t>(attempt.sequence - records_.front().sequence)].match =
            ActionStoryMatch{track.story->id, attempt.step, verdict};
    update_story(attempt.track);
    ++progress_revision_;
}

void ActionRecorder::update_story(std::size_t index) {
    const auto& track = tracks_[index];
    const auto& steps = track.story->steps;
    auto& progress = progress_[index];
    const auto unfinished = [&](std::size_t from, bool required) -> std::optional<std::size_t> {
        for (auto i = from; i < steps.size(); ++i)
            if (progress.steps[i] != ActionStepState::Met && !(required && steps[i].optional)) return i;
        return {};
    };
    const auto required = unfinished(0, true);
    if (!required) {
        progress.state = ActionStoryState::Completed;
        progress.current.reset();
        return;
    }
    const bool idle = std::all_of(progress.steps.begin(), progress.steps.end(),
        [](ActionStepState step) { return step == ActionStepState::Idle; });
    progress.state = idle ? ActionStoryState::Idle : ActionStoryState::Active;
    // Only an action moves the user on. A step that was true from the start does not skip those before it.
    progress.current = unfinished(track.last ? *track.last + 1 : 0, false);
    if (!progress.current) progress.current = required;
}

}
