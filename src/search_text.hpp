#pragma once

#include <rmlui_visual/search_text.hpp>
#include <utility>
#include <vector>

namespace rmlui_visual {

inline std::vector<std::string_view> search_words(std::string_view query) {
    std::vector<std::string_view> result;
    for (auto from = query.find_first_not_of(" \t"); from != std::string_view::npos;) {
        const auto end = query.find_first_of(" \t", from);
        result.push_back(query.substr(from, end - from));
        from = query.find_first_not_of(" \t", end);
    }
    return result;
}

// Return byte ranges [begin, end) in the original text, aligned to grapheme boundaries.
std::vector<std::pair<std::size_t, std::size_t>> search_match_ranges(std::string_view text,
    const std::vector<std::string_view>& folded_terms, bool fuzzy);

}
