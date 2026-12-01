#include <rmlui_visual/icon_names.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>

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

// The length of a "$(name)" token at the start of the text and its name, or 0.
std::size_t token_length(std::string_view text, std::string_view& name) {
    if (text.size() < 4 || text[0] != '$' || text[1] != '(') return 0;
    std::size_t end = 2;
    while (end < text.size() && name_char(text[end])) ++end;
    if (end == 2 || end >= text.size() || text[end] != ')') return 0;
    name = text.substr(2, end - 2);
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

std::vector<IconSegment> parse_icon_label(std::string_view label) {
    std::vector<IconSegment> segments;
    const auto literal = [&](std::string_view text) {
        if (segments.empty() || !segments.back().icon.empty()) segments.push_back({});
        segments.back().text += text;
    };
    for (std::size_t i = 0; i < label.size();) {
        std::string_view name;
        if (label.substr(i, 3) == "\\$(") {
            literal("$(");
            i += 3;
        } else if (const auto length = label[i] == '$' ? token_length(label.substr(i), name) : 0;
                length && icon_codepoint(name)) {
            segments.push_back({{}, std::string(name)});
            i += length;
        } else literal(label.substr(i++, 1));
    }
    return segments;
}

std::string strip_icons(std::string_view text) {
    const auto segments = parse_icon_label(text);
    std::string result;
    bool space_pending = false;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const auto& segment = segments[i];
        if (!segment.icon.empty()) continue;
        std::string_view piece = segment.text;
        const bool lead = !piece.empty() && space(piece.front()), trail = !piece.empty() && space(piece.back());
        const bool after_icon = i > 0, before_icon = i + 1 < segments.size();
        if (after_icon || before_icon) {
            while (!piece.empty() && space(piece.front())) piece.remove_prefix(1);
            while (!piece.empty() && space(piece.back())) piece.remove_suffix(1);
        }
        if (after_icon && lead) space_pending = true;
        if (piece.empty()) continue;
        if (space_pending && !result.empty()) result += ' ';
        result += piece;
        space_pending = before_icon && trail;
    }
    return result;
}

std::string accessible_icon_name(std::string_view label, std::string_view fallback) {
    auto name = strip_icons(label);
    return name.empty() ? strip_icons(fallback) : name;
}

}
