#pragma once

#include <rmlui_visual/action_stories.hpp>
#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/quick_pick.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct StoryGuideColors {
    std::uint32_t done = 0, action = 0;  // 0xRRGGBB, for a finished step and for the command to run.
};

// Presents the host's stories as Quick Pick items, and the story that the recorder follows as collection rows. A host
// places both and passes a chosen row back, so stories read and react alike everywhere. The recorder, the registry and
// the context keys must outlive the guide.
class StoryGuide {
    struct Source {
        std::uint64_t progress, keys, language;
        bool operator==(const Source& other) const {
            return progress == other.progress && keys == other.keys && language == other.language;
        }
    };
    struct ItemText {
        std::string id, title, detail, keywords;
    };
    // A step that the user opened, and how many were finished then.
    struct Pick {
        std::size_t step, finished;
    };

    ActionRecorder& recorder_;
    const ActionRegistry& actions_;
    const ContextKeyService& keys_;

    std::optional<Source> items_source_;
    std::vector<ItemText> item_texts_;
    std::vector<CommandContribution> items_;

    const ActionStory* story_ = nullptr;  // The one that the pane shows, or null.
    const ActionStoryProgress* progress_ = nullptr;
    bool folded_ = false;
    std::optional<Pick> picked_;
    std::optional<Source> rows_source_;
    StoryGuideColors colors_;
    std::vector<ActionStatus> statuses_;  // One per action of the open step, as the rows show them.
    std::vector<CollectionRow> rows_;
    std::string_view command_;  // Behind the run row.
    std::optional<ActionStoryProgress> announced_;
    std::uint64_t announced_revision_ = 0;

    Source source() const;
    void show_followed();
    void sync();
    std::size_t finished_steps() const;
    bool finished(std::size_t step) const { return progress_->steps[step] == ActionStepState::Met; }
    std::optional<std::size_t> open_step() const;
    std::optional<std::size_t> next_step() const;
    bool needs_preparation() const;
    bool commands_changed() const;
    std::string action_title(std::string_view id) const;
    std::string step_title(std::size_t step) const;
    CollectionRow& add_row(std::string id, const char* icon, std::string title);
    void add_step(std::size_t step, bool open);

public:
    StoryGuide(ActionRecorder& recorder, const ActionRegistry& actions, const ContextKeyService& keys);
    StoryGuide(const StoryGuide&) = delete;
    StoryGuide& operator=(const StoryGuide&) = delete;

    // The stories in catalog order, for a grouped Quick Pick. An item's ID is "story:" followed by the story's. Valid
    // until the next call.
    const std::vector<CommandContribution>& items();

    // Follows the story and shows it unfolded at its next step.
    void open(std::string_view story);
    // Follows no story. The progress stays.
    void close();
    // The open story's ID, empty for none.
    const std::string& story() const { return recorder_.followed(); }
    // The open story as all rows of a tree, parents first. None without a story. Valid until the next call.
    const std::vector<CollectionRow>& rows(StoryGuideColors colors);
    // Handles a chosen row. Returns the ID of the command to run for it, or nothing.
    std::string_view select(std::string_view row);
    // The row to focus after open().
    std::string focus_row();
    // What a screen reader should say about the progress since the last call, or nothing. Call it each frame: the first
    // call after open() only remembers what is already done.
    std::string take_announcement();
};

}
