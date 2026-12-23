#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// A user action that is not a registered command, such as a graph gesture. Its ID shares the commands' namespace.
struct ActionInteraction {
    std::string id, title;
    std::vector<std::string> hosts;  // "desktop" and "web". Empty means both.
};

struct ActionStoryStep {
    std::vector<std::string> actions;  // Any one of them performs the step.
    std::vector<ActionTrigger> triggers;  // Empty accepts every trigger but Program.
    std::string result;
    std::string expect;  // A when-clause that holds after the action.
    std::vector<std::string> changes;  // At least one of these context keys differs from its value before the action.
    bool optional = false;
    std::string title;  // What to do, where the first action's own title does not say it.
};

struct ActionStory {
    std::string id, role, want, benefit;
    std::string given;  // What to do before the story can start.
    std::vector<std::string> hosts;  // As in ActionInteraction.
    std::vector<ActionStoryStep> steps;
    std::string group;  // The story's heading in a list.
    std::string when;  // A when-clause that holds while the story can be followed. Empty always holds.
    std::string keywords;  // Extra search words.
};

// parse_action_stories() in action_stories_loader.hpp reads one from JSON.
struct ActionStoryCatalog {
    std::vector<ActionInteraction> interactions;
    std::vector<ActionStory> stories;
};

// Checks one host's stories against its commands: every named action exists there, no interaction reuses a command ID,
// and each command and interaction has a story. Returns every problem.
std::vector<std::string> action_story_problems(const ActionStoryCatalog& catalog,
    const std::vector<std::string>& commands, std::string_view host);
// "As a {role}, I want to {want}, so that {benefit}."
std::string action_story_sentence(const ActionStory& story);
// The host's stories with a step that names the action, in catalog order. They point into the catalog.
std::vector<const ActionStory*> stories_for_action(const ActionStoryCatalog& catalog, std::string_view action,
    std::string_view host);

// Pending means that the step's action ran and its result has not appeared yet.
enum class ActionStepState { Idle, Pending, Met };
// Completed means that every step that is not optional is met.
enum class ActionStoryState { Idle, Active, Completed };

std::string_view action_step_state_name(ActionStepState state);
std::string_view action_story_state_name(ActionStoryState state);

struct ActionStoryMatch {
    std::string story;
    std::size_t step = 0;
    ActionStepState state = ActionStepState::Pending;
};

struct ActionRecord {
    std::uint64_t sequence = 0, parent = 0;  // Sequences start at 1. A parent of 0 means the action was not nested.
    std::string action;
    ActionTrigger trigger = ActionTrigger::Program;
    std::optional<ActionStoryMatch> match;  // Judged once the action's handler has finished.
};

struct ActionStoryProgress {
    std::string story;
    ActionStoryState state = ActionStoryState::Idle;
    std::vector<ActionStepState> steps;
    std::optional<std::size_t> current;  // The step to do next. None once the story is completed.
};

// Follows the user through the one story that they opened, in memory only. The steps may be done in any order, and a
// finished step stays finished. Attach it with ActionRegistry::observe() and detach it before destroying it. The
// context keys must outlive it. Records hold IDs and states, never titles or context values.
class ActionRecorder final : public ActionObserver {
    struct Track {
        const ActionStory* story;
        WhenClause when;
        std::vector<WhenClause> expected;  // One per step. An empty clause always holds.
        std::optional<std::size_t> last;  // The step that an action finished most recently.
    };
    // A step that an action names, with the values of its `changes` keys before that action.
    struct Attempt {
        std::size_t track, step;
        std::vector<std::optional<ContextValue>> before;
        std::uint64_t sequence;  // The action's record.
    };

    ActionStoryCatalog catalog_;
    const ContextKeyService& keys_;
    std::size_t capacity_;
    std::vector<Track> tracks_;
    std::vector<ActionStoryProgress> progress_;  // In step with tracks_.
    std::optional<std::size_t> followed_;
    std::deque<ActionRecord> records_;
    std::vector<std::uint64_t> running_;
    std::vector<Attempt> attempts_;  // Of the running user action, in step order.
    std::optional<Attempt> waiting_;  // Belongs to the followed story.
    std::uint64_t sequence_ = 0, dropped_ = 0, progress_revision_ = 0;
    std::optional<std::uint64_t> checked_keys_;

    std::size_t track(std::string_view story) const;
    bool finished(const Attempt& attempt) const;
    bool holds(const Attempt& attempt) const;
    void judge_action();
    void stop_waiting();
    void look();
    void settle(const Attempt& attempt, ActionStepState verdict);
    void update_story(std::size_t track);

public:
    ActionRecorder(ActionStoryCatalog catalog, std::string_view host, const ContextKeyService& keys,
        std::size_t capacity = 256);
    ActionRecorder(const ActionRecorder&) = delete;
    ActionRecorder& operator=(const ActionRecorder&) = delete;

    void before_action(std::string_view id, ActionTrigger trigger) override;
    void after_action() override;

    // Reports an interaction around its handler. The handler must commit the state that the story declares.
    template <class Handler>
    void perform(std::string_view id, ActionTrigger trigger, Handler&& handler) {
        observe_action(this, id, trigger, std::forward<Handler>(handler));
    }
    // Looks for results that arrived without an action. Call it after asynchronous updates and after
    // WorkbenchController::present(), which publishes the layout keys. It costs nothing while no key changed.
    void refresh();

    // Follows one of the host's stories instead of the current one, or none for an empty ID. The progress of both
    // stays. Steps without `changes` whose result already holds are met at once, or after the running action.
    void follow(std::string_view story);
    // The ID of the followed story, empty for none.
    const std::string& followed() const;
    // Forgets one story's progress. A followed story stays followed.
    void restart(std::string_view story);
    // Forgets every record and all progress, and follows no story.
    void clear();
    // Whether the story's `when` holds now.
    bool available(std::string_view story) const;

    const ActionStoryCatalog& catalog() const { return catalog_; }
    // One entry per story of the host, in catalog order.
    const std::vector<ActionStoryProgress>& progress() const { return progress_; }
    const std::deque<ActionRecord>& records() const { return records_; }
    std::uint64_t dropped() const { return dropped_; }
    // Changes whenever the progress or the followed story does.
    std::uint64_t progress_revision() const { return progress_revision_; }
    // Changes whenever the records do, too.
    std::uint64_t revision() const { return sequence_ + progress_revision_; }
};

}
