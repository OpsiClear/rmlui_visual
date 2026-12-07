#include <rmlui_visual/quick_pick.hpp>
#include <rmlui_visual/search_text.hpp>

#include <algorithm>
#include <tuple>

namespace rmlui_visual {
namespace {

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

}

void QuickPick::update(std::string_view query, const std::vector<CommandContribution>& commands,
        QuickPickPresentation presentation) {
    if (query_ != query) {
        query_ = query;
        selection_.clear();
    }
    checked_.erase(std::remove_if(checked_.begin(), checked_.end(), [&](const std::string& id) {
        return std::none_of(commands.begin(), commands.end(), [&](const auto& command) {
            return command.enabled && command.id == id;
        });
    }), checked_.end());
    const auto text = fold_search_text(query_);
    const auto terms = search_words(text);
    struct Match { std::size_t index; int rank; std::string label; };
    std::vector<Match> matches;
    for (std::size_t i = 0; i < commands.size(); ++i) {
        const auto& command = commands[i];
        auto title = fold_search_text(command.title);
        auto label = fold_search_text(command.category) + " " + title;
        const auto searchable = label + " " + fold_search_text(command.shortcut) + " " +
            fold_search_text(command.id) + " " + fold_search_text(command.keywords) + " " + fold_search_text(command.detail);
        int rank = title == text ? 0 : title.compare(0, text.size(), text) == 0 ? 1 : 2;
        if (!std::all_of(terms.begin(), terms.end(),
                [&](std::string_view term) { return searchable.find(term) != std::string::npos; })) {
            if (presentation != QuickPickPresentation::Search ||
                    !std::all_of(terms.begin(), terms.end(), [&](std::string_view term) {
                        return searchable.find(term) != std::string::npos || fuzzy_match(term, title);
                    })) continue;
            rank = 3;
        }
        matches.push_back({i, rank, std::move(label)});
    }
    if (presentation != QuickPickPresentation::Menu)
        std::stable_sort(matches.begin(), matches.end(), [&](const Match& a, const Match& b) {
            if (a.rank == b.rank && commands[a.index].priority != commands[b.index].priority)
                return commands[a.index].priority > commands[b.index].priority;
            return std::tie(a.rank, a.label) < std::tie(b.rank, b.label);
        });

    results_.clear();
    selected_.reset();
    std::optional<std::size_t> first;
    for (const auto& match : matches) {
        results_.push_back(match.index);
        const auto& command = commands[match.index];
        if (!command.enabled) continue;
        if (!first) first = match.index;
        if (command.id == selection_) selected_ = match.index;
    }
    if (!selected_) selected_ = first;
    selection_ = selected_ ? commands[*selected_].id : std::string_view{};
}

bool QuickPick::select(std::size_t index, const std::vector<CommandContribution>& commands) {
    if (index >= commands.size() || !commands[index].enabled ||
            std::find(results_.begin(), results_.end(), index) == results_.end()) return false;
    selected_ = index;
    selection_ = commands[index].id;
    return true;
}

bool QuickPick::toggle(std::size_t index, const std::vector<CommandContribution>& commands) {
    if (index >= commands.size() || commands[index].id.empty() || !select(index, commands)) return false;
    const auto existing = std::find(checked_.begin(), checked_.end(), selection_);
    if (existing == checked_.end()) checked_.push_back(selection_);
    else checked_.erase(existing);
    return true;
}

bool QuickPick::is_checked(std::string_view id) const {
    return std::find(checked_.begin(), checked_.end(), id) != checked_.end();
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
        selected_ = candidate;
        selection_ = commands[candidate].id;
        return;
    }
    selected_.reset();
    selection_.clear();
}

}
