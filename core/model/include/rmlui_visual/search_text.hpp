#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// For search keys only. Canonical decomposition, default full case folding,
// and composition retain accents. Unicode whitespace becomes ASCII space.
// Malformed UTF-8 bytes act as separators. The source bytes are still owned by
// the caller and remain the authority for identity, display and persistence.
std::string fold_search_text(std::string_view text);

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
