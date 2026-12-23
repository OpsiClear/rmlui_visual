#pragma once

#include <rmlui_visual/search_text.hpp>

#include <RmlUi/Core/StringUtilities.h>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual {

// Finds an item of a list by the text typed so far, without filtering the list. Letters that follow each other quickly
// are one phrase.
class TypeAhead {
    using Clock = std::chrono::steady_clock;
    std::string phrase_;
    Clock::time_point last_;

    bool active(Clock::time_point now) {
        if (now - last_ >= std::chrono::milliseconds(700)) phrase_.clear();
        return !phrase_.empty();
    }

public:
    void clear() { phrase_.clear(); }
    // Whether a phrase is being typed, so that a space belongs to it.
    bool active() { return active(Clock::now()); }

    // `label` returns the folded text of the item at an index, or nothing for one that cannot be chosen. A label that
    // starts with the phrase wins over one with a word that does, and that over any other place.
    template <class Label>
    std::optional<std::size_t> find(std::u32string_view text, std::size_t count, std::size_t current, Label label) {
        const auto now = Clock::now();
        active(now);
        std::string typed;
        for (const auto character : text)
            if (character >= U' ' && character != U'\x7f')
                typed += Rml::StringUtilities::ToUTF8(static_cast<Rml::Character>(character));
        if (typed.empty()) return {};
        auto fragment = fold_search_text(typed);
        if (fragment == " " && (phrase_.empty() || phrase_.back() == ' ')) return {};
        last_ = now;

        const auto search = [&](std::size_t from) -> std::optional<std::size_t> {
            std::optional<std::size_t> word, substring;
            for (std::size_t i = 0; i < count; ++i) {
                const auto index = (from + i) % count;
                const std::optional<std::string_view> folded = label(index);
                if (!folded) continue;
                const auto at = folded->find(phrase_);
                if (at == 0) return index;
                if (at == std::string_view::npos) continue;
                if (!word && (*folded)[at - 1] == ' ') word = index;
                if (!substring) substring = index;
            }
            return word ? word : substring;
        };
        // Refine from the current item. Repeating an initial or starting a new phrase cycles from the next one.
        if (!phrase_.empty() && phrase_ != fragment) {
            phrase_ += fragment;
            // A combining mark may arrive in a separate character callback from its base.
            if (static_cast<unsigned char>(fragment.front()) >= 0x80) phrase_ = fold_search_text(phrase_);
            if (const auto match = search(current)) return match;
            if (fragment == " ") return {};
        }
        phrase_ = std::move(fragment);
        return search(current + 1);
    }
};

}
