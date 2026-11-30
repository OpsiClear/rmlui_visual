#include <rmlui_visual/icon_names.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace rmlui_visual {
namespace {

struct Icon {
    std::string_view name;
    char32_t codepoint;
};

// Generated from third_party/material-symbols/codepoints.txt and sorted by name.
constexpr Icon icons[] = {
#include "icon_table.inc"
};

bool name_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

bool space(char c) { return c == ' ' || c == '\t'; }

// The length of a known "$(name)" token at the start of the text, or 0.
std::size_t token_length(std::string_view text) {
    if (text.size() < 4 || text[0] != '$' || text[1] != '(') return 0;
    std::size_t end = 2;
    while (end < text.size() && name_char(text[end])) ++end;
    if (end == 2 || end >= text.size() || text[end] != ')' || !icon_codepoint(text.substr(2, end - 2))) return 0;
    return end + 1;
}

}

std::optional<char32_t> icon_codepoint(std::string_view name) {
    const auto* end = std::end(icons);
    const auto* found = std::lower_bound(std::begin(icons), end, name,
        [](const Icon& icon, std::string_view key) { return icon.name < key; });
    if (found == end || found->name != name) return std::nullopt;
    return found->codepoint;
}

std::string strip_icons(std::string_view text) {
    std::string result;
    std::string_view piece;
    bool removed = false, space_pending = false;
    std::size_t start = 0;
    const auto flush = [&](std::size_t end, bool token_follows) {
        piece = text.substr(start, end - start);
        const bool lead = !piece.empty() && space(piece.front()), trail = !piece.empty() && space(piece.back());
        while (!piece.empty() && space(piece.front())) piece.remove_prefix(1);
        while (!piece.empty() && space(piece.back())) piece.remove_suffix(1);
        if (start > 0 && lead) space_pending = true;
        if (piece.empty()) return;
        if (space_pending && !result.empty()) result += ' ';
        result += piece;
        space_pending = token_follows && trail;
    };
    for (std::size_t i = 0; i < text.size();) {
        const auto length = text[i] == '$' ? token_length(text.substr(i)) : 0;
        if (!length) {
            ++i;
            continue;
        }
        flush(i, true);
        removed = true;
        i += length;
        start = i;
    }
    if (!removed) return std::string(text);
    flush(text.size(), false);
    return result;
}

}
