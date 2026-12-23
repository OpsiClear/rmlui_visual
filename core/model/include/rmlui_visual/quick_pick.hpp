#pragma once

#include <rmlui_visual/locale.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct CommandContribution {
    std::string_view id, title, category, shortcut;
    bool enabled = true;
    std::string_view keywords;
    std::string_view disabled_reason{};
    std::string_view detail{};
    std::size_t priority = 0;
    // A menu or single-choice picker shows a check beside the current setting.
    bool checked = false;
    // The English title and category behind translated ones. Search matches them too, and nothing shows them.
    std::string_view source_title{}, source_category{};
};

// A registered command's title, category and disabled reason in the selected language, still found by its English ones.
// The views borrow from the command and from the loaded catalogs.
CommandContribution localized_command(CommandContribution command);

enum class QuickPickPresentation { Picker, Menu, Search };

// A provider lends each row only for the duration of add(). A query is resolved
// synchronously, including when text input and Enter arrive in one event.
struct QuickInputProvider {
    using Add = std::function<void(const CommandContribution&)>;
    std::string prefix, title, shortcut, empty;
    std::function<void(std::string_view, const Add&)> search;
    std::string disabled_reason{};
    std::size_t limit = 0;
    // Optional headings for prioritized and ordinary rows in place of category separators.
    std::pair<std::string, std::string> priority_groups{};
};

struct QuickInputQuery {
    std::string_view prefix, text;
};

QuickInputQuery quick_input_query(std::string_view value);
std::optional<std::pair<double, double>> quick_input_coordinates(std::string_view text);

// The empty prefix lists documents. >, @, # and : are commands, document
// symbols, workspace results and locations. ? lists the registered providers.
class QuickInput {
    friend class QuickPick;
    struct Match;
    const std::uint64_t session_;
    std::vector<Match> matches_, previous_;
    std::vector<CommandContribution> rows_;
    std::string query_, message_;
    std::uint64_t language_ = 0;
    bool stale_ = true;

public:
    QuickInput();
    ~QuickInput();
    QuickInput(const QuickInput&) = delete;
    QuickInput& operator=(const QuickInput&) = delete;

    std::vector<QuickInputProvider> providers;
    std::string initial_prefix, hint;
    // Shown in the selected language.
    std::string no_matches = rmlui_visual::message("No matching results");
    void invalidate() { stale_ = true; }
    bool update(std::string_view query);
    std::string_view value() const { return query_; }
    QuickInputQuery query() const { return quick_input_query(query_); }
    const std::vector<CommandContribution>& rows() const { return rows_; }
    std::string_view message() const { return message_; }
};

struct QuickPickPrompt {
    std::string_view placeholder, empty;
    QuickPickPresentation presentation = QuickPickPresentation::Picker;
    // A nonempty action enables multiple selection in searchable pickers.
    std::string_view accept_selection{};
    // Optional single-select provider session. Place with an empty command list.
    std::shared_ptr<QuickInput> input{};
    // Shows each category as a heading above its rows until the user types. Priorities keep a category together.
    bool grouped = false;
};

enum class QuickPickKey {
    Up, Down, Accept, Dismiss, Left, Right, Home, End, Backspace, Delete, A, C, V, X, Tab, ToggleSelection,
    PageUp, PageDown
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
    std::uint64_t input_session_ = 0;
    char prefix_ = 0;
    std::vector<std::pair<char, std::string>> cursors_;
    std::vector<std::size_t> results_;
    std::vector<std::string> checked_;
    std::set<std::string, std::less<>> checked_lookup_;
    std::optional<std::size_t> selected_;
    void set_query(std::string_view query, std::uint64_t session);
    std::string* provider_cursor();
    void choose(std::size_t index, std::string_view id);
    void restore_selection(const std::vector<CommandContribution>& commands);

public:
    void update(std::string_view query, const std::vector<CommandContribution>& commands,
        QuickPickPresentation presentation = QuickPickPresentation::Picker);
    void update(const QuickInput& input);
    bool select(std::size_t index, const std::vector<CommandContribution>& commands);
    bool toggle(std::size_t index, const std::vector<CommandContribution>& commands);
    void move(int direction, const std::vector<CommandContribution>& commands);
    const std::vector<std::size_t>& results() const { return results_; }
    std::optional<std::size_t> selected() const { return selected_; }
    const std::vector<std::string>& checked() const { return checked_; }
    bool is_checked(std::string_view id) const;
};

}
