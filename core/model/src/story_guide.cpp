#include <rmlui_visual/story_guide.hpp>

#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <charconv>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr std::string_view step_prefix = "story:step:";

std::string step_row(std::size_t step) { return std::string(step_prefix) + std::to_string(step); }

void append(std::string& text, std::string_view part) {
    if (part.empty()) return;
    if (!text.empty()) text += " · ";
    text += part;
}

// Nothing for a story that has not started.
std::string progress_text(const ActionStoryProgress& progress) {
    if (progress.state == ActionStoryState::Idle) return {};
    if (progress.state == ActionStoryState::Completed) return std::string(localize("Completed"));
    const auto count = std::count(progress.steps.begin(), progress.steps.end(), ActionStepState::Met);
    return localize("{count} of {total} done",
        {{"count", std::to_string(count)}, {"total", std::to_string(progress.steps.size())}});
}

std::string preparation(const ActionStory& story) {
    return localize("Before you start: {given}", {{"given", localize(story.given)}});
}

bool accepts_click(const ActionStoryStep& step) {
    return step.triggers.empty() ||
        std::find(step.triggers.begin(), step.triggers.end(), ActionTrigger::Click) != step.triggers.end();
}

}

StoryGuide::StoryGuide(ActionRecorder& recorder, const ActionRegistry& actions, const ContextKeyService& keys)
    : recorder_(recorder), actions_(actions), keys_(keys) {}

StoryGuide::Source StoryGuide::source() const {
    return {recorder_.progress_revision(), keys_.effective_revision(), language_revision()};
}

const std::vector<CommandContribution>& StoryGuide::items() {
    const auto now = source();
    if (items_source_ == now) return items_;
    items_source_ = now;
    const auto& progress = recorder_.progress();
    items_.clear();
    items_.reserve(progress.size());
    item_texts_.clear();
    item_texts_.reserve(progress.size());  // The items point into it.
    auto story = recorder_.catalog().stories.begin();
    for (const auto& entry : progress) {
        while (story->id != entry.story) ++story;
        auto& text = item_texts_.emplace_back();
        text.id = "story:" + story->id;
        const auto want = localize(story->want), group = localize(story->group);
        text.title = capitalize(want);
        if (entry.state == ActionStoryState::Completed || recorder_.available(story->id)) {
            text.detail = capitalize(localize(story->role));
            append(text.detail, progress_text(entry));
        } else {
            text.detail = preparation(*story);
        }
        const auto add_keywords = [&](std::string_view source) {
            for (const auto words : {source, localize(source)})
                if (text.keywords.find(words) == std::string::npos) text.keywords.append(" ").append(words);
        };
        add_keywords(story->keywords);
        add_keywords(story->group);
        for (const auto& step : story->steps) {
            add_keywords(step.title);
            for (const auto& action : step.actions) add_keywords(action_title(action));
        }

        auto& item = items_.emplace_back();
        item.id = text.id;
        item.title = text.title;
        item.category = group;
        item.keywords = text.keywords;
        item.detail = text.detail;
        // Without a query the picker sorts by priority.
        item.priority = progress.size() - items_.size() + 1;
        item.checked = entry.story == recorder_.followed();
        if (want != story->want) item.source_title = story->want;
        if (group != story->group) item.source_category = story->group;
    }
    return items_;
}

void StoryGuide::open(std::string_view story) {
    recorder_.follow(story);
    show_followed();
}

void StoryGuide::close() { open({}); }

void StoryGuide::show_followed() {
    const auto& id = recorder_.followed();
    const auto& stories = recorder_.catalog().stories;
    const auto& progress = recorder_.progress();
    const auto story = std::find_if(stories.begin(), stories.end(), [&](const auto& item) { return item.id == id; });
    const auto entry = std::find_if(progress.begin(), progress.end(), [&](const auto& item) { return item.story == id; });
    story_ = story == stories.end() ? nullptr : &*story;
    progress_ = entry == progress.end() ? nullptr : &*entry;
    folded_ = false;
    picked_.reset();
    rows_source_.reset();
    announced_.reset();
}

// A host can also call the recorder's follow() and clear() itself.
void StoryGuide::sync() {
    if ((story_ ? std::string_view(story_->id) : std::string_view{}) != recorder_.followed()) show_followed();
}

std::size_t StoryGuide::finished_steps() const {
    const auto& steps = progress_->steps;
    return static_cast<std::size_t>(std::count(steps.begin(), steps.end(), ActionStepState::Met));
}

// A step that the user opened to read stays open until one is finished. Otherwise the pane would skip those before it.
std::optional<std::size_t> StoryGuide::open_step() const {
    if (picked_ && picked_->finished == finished_steps()) return picked_->step;
    return progress_->current;
}

std::optional<std::size_t> StoryGuide::next_step() const {
    const auto open = open_step();
    return open && !finished(*open) ? open : progress_->current;
}

bool StoryGuide::needs_preparation() const {
    // A story can undo what it needed at its start.
    if (story_->given.empty() || progress_->state == ActionStoryState::Completed) return false;
    return story_->when.empty() ? progress_->state == ActionStoryState::Idle : !recorder_.available(story_->id);
}

// The source title, which can hold icons.
std::string StoryGuide::action_title(std::string_view id) const {
    if (const auto command = actions_.describe(id)) return command->definition.title;
    const auto& interactions = recorder_.catalog().interactions;
    const auto found = std::find_if(interactions.begin(), interactions.end(),
        [&](const auto& interaction) { return interaction.id == id; });
    return found == interactions.end() ? std::string(id) : found->title;
}

std::string StoryGuide::step_title(std::size_t index) const {
    const auto& step = story_->steps[index];
    const auto source = step.title.empty() ? action_title(step.actions.front()) : step.title;
    return strip_icons(localize(source));
}

// A command can become possible without any context key changing.
bool StoryGuide::commands_changed() const {
    if (statuses_.empty()) return false;
    const auto& actions = story_->steps[*open_step()].actions;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const auto now = actions_.status(actions[i]);
        const auto& shown = statuses_[i];
        if (now.visible != shown.visible || now.enabled != shown.enabled || now.disabled_reason != shown.disabled_reason)
            return true;
    }
    return false;
}

const std::vector<CollectionRow>& StoryGuide::rows(StoryGuideColors colors) {
    sync();
    const auto now = source();
    if (rows_source_ == now && colors_.done == colors.done && colors_.action == colors.action && !commands_changed())
        return rows_;
    rows_source_ = now;
    colors_ = colors;
    rows_.clear();
    statuses_.clear();
    command_ = {};
    if (!story_) return rows_;

    auto& root = rows_.emplace_back();
    root.id = "story";
    root.title = folded_ ? capitalize(localize(story_->want)) : action_story_sentence(*story_);
    root.detail = progress_text(*progress_);
    root.expanded = !folded_;
    root.layout = CollectionRowLayout::Wrapped;
    root.icon = "$(school)";
    if (folded_) {
        if (const auto next = next_step())
            append(root.detail, localize("Next: {step}", {{"step", step_title(*next)}}));
        return rows_;
    }

    if (needs_preparation())
        add_row("story:given", "$(info)", preparation(*story_)).layout = CollectionRowLayout::Wrapped;
    const auto open = open_step();
    for (std::size_t i = 0; i < story_->steps.size(); ++i) add_step(i, i == open);
    if (finished_steps()) add_row("story:restart", "$(restart_alt)", std::string(localize("Start over")));
    add_row("story:close", "$(close)", std::string(localize("Close story")));
    return rows_;
}

CollectionRow& StoryGuide::add_row(std::string id, const char* icon, std::string title) {
    auto& row = rows_.emplace_back();
    row.id = std::move(id);
    row.title = std::move(title);
    row.parent = "story";
    row.depth = 1;
    row.icon = icon;
    return row;
}

void StoryGuide::add_step(std::size_t index, bool open) {
    const auto& step = story_->steps[index];
    const bool done = finished(index);
    auto& row = add_row(step_row(index), done ? "$(check_circle)" : "$(radio_button_unchecked)", step_title(index));
    row.icon_label = localize(done ? message("Done") : message("Not done"));
    row.layout = CollectionRowLayout::Wrapped;
    if (done) row.color = colors_.done;
    if (!open) return;

    if (step.optional) row.detail = localize("Optional");
    append(row.detail, localize(step.result));
    std::string reason, title, shortcut;
    bool possible = false;
    for (const auto& id : step.actions) {
        const auto command = actions_.describe(id);
        statuses_.push_back(command ? command->status : actions_.status(id));
        const auto& status = statuses_.back();
        if (command && !(status.visible && status.enabled)) {
            if (reason.empty()) reason = localize(status.disabled_reason);
            continue;
        }
        possible = true;
        // A command without a place of its own needs the item it acts on.
        if (!command || !command_.empty() || command->definition.placements.empty() || !accepts_click(step)) continue;
        command_ = id;
        title = localize(command->definition.category);
        append(title, strip_icons(localize(command->definition.title)));
        shortcut = command->definition.shortcut;
    }
    if (!possible && !done)
        append(row.detail, reason.empty() ? std::string(localize("Not available yet")) :
            localize("Not available yet: {reason}", {{"reason", reason}}));
    if (command_.empty()) return;
    auto& run = add_row("story:run", "$(play_arrow)", std::move(title));
    run.parent = step_row(index);
    run.depth = 2;
    run.color = colors_.action;
    run.detail = std::move(shortcut);
}

std::string_view StoryGuide::select(std::string_view row) {
    sync();
    if (!story_) return {};
    if (row == "story:run") return command_;
    rows_source_.reset();
    if (row == "story") {
        folded_ = !folded_;
    } else if (row == "story:restart") {
        recorder_.restart(story_->id);
        picked_.reset();
        announced_.reset();
    } else if (row == "story:close") {
        close();
    } else if (row.substr(0, step_prefix.size()) == step_prefix) {
        std::size_t step = 0;
        const auto* end = row.data() + row.size();
        const auto parsed = std::from_chars(row.data() + step_prefix.size(), end, step);
        if (parsed.ec == std::errc{} && parsed.ptr == end && step < story_->steps.size())
            picked_ = Pick{step, finished_steps()};
    }
    return {};
}

std::string StoryGuide::focus_row() {
    sync();
    if (!story_) return {};
    if (!folded_ && needs_preparation()) return "story:given";
    const auto open = folded_ ? std::nullopt : open_step();
    return open ? step_row(*open) : "story";
}

std::string StoryGuide::take_announcement() {
    sync();
    const auto revision = recorder_.progress_revision();
    if (!story_ || (announced_ && announced_revision_ == revision)) return {};
    announced_revision_ = revision;
    const auto before = std::exchange(announced_, *progress_);
    if (!before || before->state == ActionStoryState::Completed) return {};
    if (progress_->state == ActionStoryState::Completed) return std::string(localize("User story completed"));
    for (auto i = progress_->steps.size(); i-- > 0;)
        if (finished(i) && before->steps[i] != ActionStepState::Met)
            return localize("Done: {step}. Next: {next}",
                {{"step", step_title(i)}, {"next", step_title(*next_step())}});
    return {};
}

}
