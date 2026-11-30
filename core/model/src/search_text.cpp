#include <rmlui_visual/search_text.hpp>
#include <utf8proc.h>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>

namespace rmlui_visual {
namespace {

utf8proc_int32_t search_space(utf8proc_int32_t code, void*) {
    if ((code >= '\t' && code <= '\r') || code == 0x85) return ' ';
    const auto category = utf8proc_category(code);
    return category == UTF8PROC_CATEGORY_ZS || category == UTF8PROC_CATEGORY_ZL || category == UTF8PROC_CATEGORY_ZP ? ' ' : code;
}

std::optional<std::string> map(std::string_view text, utf8proc_option_t flags, utf8proc_custom_func transform = nullptr) {
    utf8proc_uint8_t* raw = nullptr;
    const auto count = utf8proc_map_custom(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
        static_cast<utf8proc_ssize_t>(text.size()), &raw, flags, transform, nullptr);
    std::unique_ptr<utf8proc_uint8_t, decltype(&std::free)> result(raw, &std::free);
    if (count == UTF8PROC_ERROR_INVALIDUTF8) return {};
    if (count == UTF8PROC_ERROR_NOMEM) throw std::bad_alloc{};
    if (count < 0) throw std::length_error(utf8proc_errmsg(count));
    return std::string(reinterpret_cast<const char*>(result.get()), static_cast<std::size_t>(count));
}

std::string search_utf8(std::string_view text) {
    std::string valid;
    valid.reserve(text.size());
    while (!text.empty()) {
        utf8proc_int32_t code = 0;
        const auto count = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data()),
            static_cast<utf8proc_ssize_t>(text.size()), &code);
        if (count < 0) {
            valid += ' ';
            text.remove_prefix(1);
        } else {
            valid.append(text.substr(0, count));
            text.remove_prefix(count);
        }
    }
    return valid;
}

}

std::string fold_search_text(std::string_view text) {
    if (std::all_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x80; })) {
        std::string folded(text);
        for (auto& c : folded) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            else if (c >= '\t' && c <= '\r') c = ' ';
        }
        return folded;
    }
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<utf8proc_ssize_t>::max()))
        throw std::length_error("Unicode search text is too long");
    constexpr auto decompose = static_cast<utf8proc_option_t>(UTF8PROC_DECOMPOSE | UTF8PROC_STABLE);
    constexpr auto fold = static_cast<utf8proc_option_t>(UTF8PROC_CASEFOLD | UTF8PROC_COMPOSE | UTF8PROC_STABLE);
    auto canonical = map(text, decompose);
    if (!canonical) canonical = map(search_utf8(text), decompose);
    return map(canonical.value(), fold, search_space).value();
}

std::vector<std::pair<std::size_t, std::size_t>> search_match_ranges(std::string_view text,
        const std::vector<std::string_view>& folded_terms, bool fuzzy) {
    if (folded_terms.empty() || text.empty()) return {};

    // Keep the original offsets when case folding composes or expands characters.
    struct Boundary { std::size_t original, folded; };
    std::vector<Boundary> boundaries{{0, 0}};
    std::string folded;
    utf8proc_int32_t previous = 0, state = 0;
    for (std::size_t offset = 0; offset < text.size();) {
        utf8proc_int32_t code;
        const auto count = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(text.data() + offset),
            static_cast<utf8proc_ssize_t>(std::min<std::size_t>(4, text.size() - offset)), &code);
        if (count < 0) code = 0xfffd;
        if (utf8proc_grapheme_break_stateful(previous, code, &state) && offset > 0) {
            const auto from = boundaries.back().original;
            folded += fold_search_text(text.substr(from, offset - from));
            boundaries.push_back({offset, folded.size()});
        }
        previous = code;
        offset += count > 0 ? static_cast<std::size_t>(count) : 1;
    }
    folded += fold_search_text(text.substr(boundaries.back().original));
    boundaries.push_back({text.size(), folded.size()});

    std::vector<bool> matched(folded.size());
    for (const auto term : folded_terms) {
        const auto exact = folded.find(term);
        if (exact != std::string::npos) {
            std::fill_n(matched.begin() + exact, term.size(), true);
        } else if (fuzzy) {
            std::vector<std::pair<std::size_t, std::size_t>> positions;
            std::size_t from = 0;
            auto remaining = term;
            while (!remaining.empty()) {
                std::size_t length = 1;
                while (length < remaining.size() && (static_cast<unsigned char>(remaining[length]) & 0xc0) == 0x80) ++length;
                const auto at = folded.find(remaining.substr(0, length), from);
                if (at == std::string::npos) break;
                positions.emplace_back(at, length);
                from = at + length;
                remaining.remove_prefix(length);
            }
            if (remaining.empty())
                for (const auto& [start, size] : positions) std::fill_n(matched.begin() + start, size, true);
        }
    }
    std::vector<std::pair<std::size_t, std::size_t>> ranges;
    for (std::size_t i = 1; i < boundaries.size(); ++i) {
        const auto [first, begin] = boundaries[i - 1];
        const auto [last, end] = boundaries[i];
        if (std::find(matched.begin() + begin, matched.begin() + end, true) == matched.begin() + end) continue;
        if (!ranges.empty() && ranges.back().second == first) ranges.back().second = last;
        else ranges.emplace_back(first, last);
    }
    return ranges;
}

}
