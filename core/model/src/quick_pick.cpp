#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/search_text.hpp>

#include <algorithm>
#include <atomic>
#include <locale>
#include <sstream>
#include <tuple>
#include <unordered_set>

namespace rmlui_visual {
namespace {

// Replacing a provider session can reuse the same address and row IDs.
std::atomic<std::uint64_t> input_sessions{0};

// Advance by UTF-8 characters so a fuzzy match cannot join bytes from
// different characters. Exact matches keep their higher rank.
std::string_view next_character(std::string_view& text) {
    std::size_t end = 1;
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) ++end;
    const auto first = text.substr(0, end);
    text.remove_prefix(end);
    return first;
}

bool fuzzy_match(std::string_view term, std::string_view title) {
    while (!term.empty()) {
        const auto wanted = next_character(term);
        while (true) {
            if (title.empty()) return false;
            if (next_character(title) == wanted) break;
        }
    }
    return true;
}

struct Rank {
    int score;
    std::size_t priority;
    std::string label;
    std::size_t index;

    bool operator<(const Rank& other) const {
        if (score != other.score) return score < other.score;
        if (priority != other.priority) return priority > other.priority;
        return std::tie(label, index) < std::tie(other.label, other.index);
    }
};

class Search {
    std::string text_;
    std::vector<std::string_view> terms_;
    bool fuzzy_;

public:
    Search(std::string_view query, bool fuzzy)
        : text_(fold_search_text(query)), terms_(search_words(text_)), fuzzy_(fuzzy) {}

    std::optional<Rank> match(const CommandContribution& command, std::size_t index, bool match_id = true) const {
        const auto title = fold_search_text(command.title);
        auto label = fold_search_text(command.category) + " " + title;
        const auto source = fold_search_text(command.source_title);
        const auto rank = [&](const std::string& name) {
            return name == text_ ? 0 : name.compare(0, text_.size(), text_) == 0 ? 1 : 2;
        };
        int score = source.empty() ? rank(title) : std::min(rank(title), rank(source));
        if (!terms_.empty()) {
            auto searchable = label + " " + fold_search_text(command.shortcut) + " " +
                (match_id ? fold_search_text(command.id) : std::string{}) + " " + fold_search_text(command.keywords) +
                " " + fold_search_text(command.detail);
            if (!source.empty()) searchable += " " + fold_search_text(command.source_category) + " " + source;
            if (const auto keywords = localize(command.keywords); keywords.data() != command.keywords.data())
                searchable += " " + fold_search_text(keywords);
            for (const auto term : terms_) {
                if (searchable.find(term) != std::string::npos) continue;
                if (!fuzzy_ || !(fuzzy_match(term, title) || fuzzy_match(term, source))) return {};
                score = 3;
            }
        }
        return Rank{score, command.priority, std::move(label), index};
    }
};

constexpr auto spaces = " \t\r\n";

std::string_view trim(std::string_view value) {
    const auto start = value.find_first_not_of(spaces);
    if (start == std::string_view::npos) return {};
    return value.substr(start, value.find_last_not_of(spaces) - start + 1);
}

}

CommandContribution localized_command(CommandContribution command) {
    const auto title = localize(command.title);
    const auto category = localize(command.category);
    if (title.data() != command.title.data() || category.data() != command.category.data()) {
        command.source_title = std::exchange(command.title, title);
        command.source_category = std::exchange(command.category, category);
    }
    command.disabled_reason = localize(command.disabled_reason);
    return command;
}

QuickInputQuery quick_input_query(std::string_view value) {
    value = trim(value);
    if (!value.empty() && std::string_view(">@#:?").find(value.front()) != std::string_view::npos)
        return {value.substr(0, 1), trim(value.substr(1))};
    return {{}, value};
}

std::optional<std::pair<double, double>> quick_input_coordinates(std::string_view text) {
    text = trim(text);
    const auto split = text.find_first_of(", \t\r\n");
    if (split == std::string_view::npos) return {};
    const auto x = text.substr(0, split);
    auto y = trim(text.substr(split));
    if (!y.empty() && y.front() == ',') y = trim(y.substr(1));
    const auto number = [](std::string_view value, double& result) {
        if (!value.empty() && value.front() == '+') {
            value.remove_prefix(1);
            if (!value.empty() && value.front() == '-') return false;
        }
        // Some C++17 standard libraries lack floating-point from_chars.
        if (value.find_first_not_of("0123456789.-") != std::string_view::npos) return false;
        std::istringstream input{std::string(value)};
        input.imbue(std::locale::classic());
        return (input >> result) && input.eof();
    };
    std::pair<double, double> point;
    if (!number(x, point.first) || !number(y, point.second)) return {};
    return point;
}

struct QuickInput::Match {
    Rank rank;
    std::string id, title, category, shortcut, reason, detail;
    bool enabled, checked;

    Match(Rank key, const CommandContribution& item)
        : rank(std::move(key)), id(item.id), title(item.title), category(item.category), shortcut(item.shortcut),
          reason(item.disabled_reason), detail(item.detail), enabled(item.enabled), checked(item.checked) {}
    bool operator<(const Match& other) const { return rank < other.rank; }
    bool operator==(const Match& other) const {
        return std::tie(id, title, category, shortcut, reason, detail, enabled, checked, rank.priority) ==
            std::tie(other.id, other.title, other.category, other.shortcut, other.reason, other.detail,
                other.enabled, other.checked, other.rank.priority);
    }
};

QuickInput::QuickInput() : session_(++input_sessions) {}
QuickInput::~QuickInput() = default;

bool QuickInput::update(std::string_view value) {
    const bool refresh = query_ == value;
    const auto language = language_revision();
    if (!stale_ && refresh && language == language_) return false;
    language_ = language;
    if (refresh) matches_.swap(previous_);
    else query_ = value;
    matches_.clear();
    const auto request = query();
    const auto provider = std::find_if(providers.begin(), providers.end(),
        [&](const auto& p) { return p.prefix == request.prefix; });
    const auto limit = provider == providers.end() ? 0 : provider->limit;
    const Search search(request.prefix == ":" ? std::string_view{} : request.text, true);
    std::size_t index = 0;
    const auto add = [&](const CommandContribution& row) {
        if (row.id.empty()) return;
        // Opaque host keys may contain document revisions or other non-searchable identity.
        auto key = search.match(row, index++, request.prefix == ">");
        if (!key) return;
        // Bound storage, not the search: a late exact match must beat an early fuzzy match.
        if (limit && matches_.size() == limit) {
            if (!(*key < matches_.front().rank)) return;
            std::pop_heap(matches_.begin(), matches_.end());
            matches_.pop_back();
        }
        matches_.emplace_back(std::move(*key), row);
        if (limit) std::push_heap(matches_.begin(), matches_.end());
    };
    const auto message = provider == providers.end() ? localize(no_matches) :
        std::string_view(provider->disabled_reason.empty() ? provider->empty : provider->disabled_reason);
    if (request.prefix == "?") {
        auto priority = providers.size();
        for (const auto& entry : providers) {
            const auto title = entry.prefix.empty() ? entry.title : entry.prefix + " " + entry.title;
            add({"?" + entry.prefix, title, {}, entry.shortcut, entry.disabled_reason.empty(), {},
                entry.disabled_reason, {}, priority--});
        }
    } else if (provider != providers.end() && provider->disabled_reason.empty()) {
        provider->search(request.text, add);
    }
    std::sort(matches_.begin(), matches_.end());
    stale_ = false;
    if (refresh && message_ == message && matches_ == previous_) {
        matches_.swap(previous_);
        previous_.clear();
        return false;
    }
    message_ = message;
    rows_.clear();
    previous_.clear();
    rows_.reserve(matches_.size());
    for (const auto& item : matches_)
        rows_.push_back({item.id, item.title, item.category, item.shortcut, item.enabled, {}, item.reason,
            item.detail, item.rank.priority, item.checked});
    return true;
}

void QuickPick::set_query(std::string_view query, std::uint64_t session) {
    if (input_session_ != session) {
        input_session_ = session;
        cursors_.clear();
    } else if (query_ == query) return;
    query_ = query;
    selection_.clear();
    if (session) {
        const auto prefix = quick_input_query(query_).prefix;
        prefix_ = prefix.empty() ? 0 : prefix.front();
    }
}

void QuickPick::update(const QuickInput& input) {
    set_query(input.value(), input.session_);
    checked_.clear();
    checked_lookup_.clear();
    results_.resize(input.rows().size());
    for (std::size_t i = 0; i < results_.size(); ++i) results_[i] = i;
    restore_selection(input.rows());
}

void QuickPick::update(std::string_view query, const std::vector<CommandContribution>& commands,
        QuickPickPresentation presentation) {
    set_query(query, 0);
    if (!checked_.empty()) {
        std::unordered_set<std::string_view> enabled_ids;
        enabled_ids.reserve(commands.size());
        for (const auto& command : commands) {
            if (command.enabled) enabled_ids.insert(command.id);
        }
        checked_.erase(std::remove_if(checked_.begin(), checked_.end(), [&](const std::string& id) {
            if (enabled_ids.count(id)) return false;
            checked_lookup_.erase(id);
            return true;
        }), checked_.end());
    }
    const Search search(query_, presentation == QuickPickPresentation::Search);
    std::vector<Rank> matches;
    for (std::size_t i = 0; i < commands.size(); ++i)
        if (auto rank = search.match(commands[i], i)) matches.push_back(std::move(*rank));
    if (presentation != QuickPickPresentation::Menu) std::sort(matches.begin(), matches.end());

    results_.clear();
    for (const auto& match : matches) results_.push_back(match.index);
    restore_selection(commands);
}

std::string* QuickPick::provider_cursor() {
    for (auto& [prefix, id] : cursors_) if (prefix == prefix_) return &id;
    return nullptr;
}

void QuickPick::choose(std::size_t index, std::string_view id) {
    selected_ = index;
    if (!input_session_) selection_ = id;
    else if (auto* cursor = provider_cursor()) *cursor = id;
    else cursors_.emplace_back(prefix_, id);
}

void QuickPick::restore_selection(const std::vector<CommandContribution>& commands) {
    // A temporary fallback must not replace the user's cursor when filtering hides it.
    const auto* cursor = provider_cursor();
    const auto& preferred = cursor ? *cursor : selection_;
    selected_.reset();
    std::optional<std::size_t> first;
    for (const auto index : results_) {
        const auto& command = commands[index];
        if (!command.enabled) continue;
        if (!first) first = index;
        if (command.id == preferred) selected_ = index;
    }
    if (!selected_) selected_ = first;
    if (!cursor) selection_ = selected_ ? commands[*selected_].id : std::string_view{};
}

bool QuickPick::select(std::size_t index, const std::vector<CommandContribution>& commands) {
    if (index >= commands.size() || !commands[index].enabled ||
            std::find(results_.begin(), results_.end(), index) == results_.end()) return false;
    choose(index, commands[index].id);
    return true;
}

bool QuickPick::toggle(std::size_t index, const std::vector<CommandContribution>& commands) {
    if (index >= commands.size() || commands[index].id.empty() || !select(index, commands)) return false;
    const auto id = commands[index].id;
    const auto existing = std::find(checked_.begin(), checked_.end(), id);
    if (existing == checked_.end()) {
        checked_.emplace_back(id);
        checked_lookup_.emplace(id);
    } else {
        checked_lookup_.erase(*existing);
        checked_.erase(existing);
    }
    return true;
}

bool QuickPick::is_checked(std::string_view id) const {
    return checked_lookup_.find(id) != checked_lookup_.end();
}

void QuickPick::move(int direction, const std::vector<CommandContribution>& commands) {
    if (!selected_ || direction == 0) return;
    const auto cursor = std::find(results_.begin(), results_.end(), *selected_);
    if (cursor == results_.end()) return;
    const auto count = results_.size();
    auto position = static_cast<std::size_t>(cursor - results_.begin());
    for (std::size_t tried = 0; tried < count; ++tried) {
        position = direction > 0 ? (position + 1) % count : (position + count - 1) % count;
        const auto candidate = results_[position];
        if (candidate >= commands.size() || !commands[candidate].enabled) continue;
        if (!input_session_ || candidate != *selected_) choose(candidate, commands[candidate].id);
        return;
    }
    selected_.reset();
    selection_.clear();
}

}
