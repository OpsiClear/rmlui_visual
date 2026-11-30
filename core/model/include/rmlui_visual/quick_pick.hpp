#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

struct CommandContribution {
    std::string_view id, title, category, shortcut;
    bool enabled = true;
    std::string_view keywords;
    std::string_view disabled_reason{};
    std::string_view detail{};
    std::size_t priority = 0;
    // A view menu shows a check in the row's leading slot. Other presentations ignore it.
    bool checked = false;
};

enum class QuickPickPresentation { Picker, Menu, Search };

struct QuickPickPrompt {
    std::string_view placeholder, empty;
    QuickPickPresentation presentation = QuickPickPresentation::Picker;
    // A nonempty action enables multiple selection in searchable pickers.
    std::string_view accept_selection{};
};

enum class QuickPickKey {
    Up, Down, Accept, Dismiss, Left, Right, Home, End, Backspace, Delete, A, C, V, X, Tab, ToggleSelection
};

struct QuickPickControl {
    std::string id, label;
    unsigned row = 0;
    bool selected = false;
    bool operator==(const QuickPickControl& other) const {
        return id == other.id && label == other.label && row == other.row && selected == other.selected;
    }
};

struct QuickPickHeader {
    std::vector<QuickPickControl> controls;
    std::string message;
    bool search = true;
};

enum class QuickPickPart { Row, Reason, Shortcut, AcceptSelection, Separator };

struct QuickPickResult {
    std::string id;
    std::vector<std::string> ids{};
    bool dismissed() const { return id.empty() && ids.empty(); }
};

// Result indices refer to the most recent command snapshot.
class QuickPick {
    std::string query_, selection_;
    std::vector<std::size_t> results_;
    std::vector<std::string> checked_;
    std::optional<std::size_t> selected_;

public:
    void update(std::string_view query, const std::vector<CommandContribution>& commands,
        QuickPickPresentation presentation = QuickPickPresentation::Picker);
    bool select(std::size_t index, const std::vector<CommandContribution>& commands);
    bool toggle(std::size_t index, const std::vector<CommandContribution>& commands);
    void move(int direction, const std::vector<CommandContribution>& commands);
    const std::vector<std::size_t>& results() const { return results_; }
    std::optional<std::size_t> selected() const { return selected_; }
    const std::vector<std::string>& checked() const { return checked_; }
    bool is_checked(std::string_view id) const;
};

}
