#include "icon_markup.hpp"

#include <rmlui_visual/icons.hpp>

#include "rml_document.hpp"

#include <cstddef>
#include <optional>
#include <stdexcept>

namespace rmlui_visual {
namespace {

struct Token {
    std::string name;
    std::size_t length = 0;
};

// Reads "$(name)" at the start of the text. The name matches [a-z0-9_]+.
std::optional<Token> token_at(std::string_view text) {
    if (text.size() < 4 || text[0] != '$' || text[1] != '(') return std::nullopt;
    std::size_t end = 2;
    while (end < text.size() && ((text[end] >= 'a' && text[end] <= 'z') || (text[end] >= '0' && text[end] <= '9') || text[end] == '_'))
        ++end;
    if (end == 2 || end >= text.size() || text[end] != ')') return std::nullopt;
    return Token{std::string(text.substr(2, end - 2)), end + 1};
}

std::string icon_span(char32_t codepoint) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (auto value = static_cast<unsigned>(codepoint); value; value >>= 4) hex.insert(hex.begin(), digits[value & 15]);
    return "<span class=\"icon\" aria-hidden=\"true\">&#x" + hex + ";</span>";
}

}

std::string glyph_markup(std::string_view glyph) {
    if (const auto token = token_at(glyph); token && token->length == glyph.size()) {
        const auto code = icon_codepoint(token->name);
        if (!code) throw std::invalid_argument("Unknown icon: " + token->name);
        return icon_span(*code);
    }
    return escaped(glyph);
}

std::string label_markup(std::string_view label) {
    std::string markup, pending;
    const auto flush = [&] {
        markup += escaped(pending);
        pending.clear();
    };
    for (std::size_t i = 0; i < label.size();) {
        if (label.substr(i, 3) == "\\$(") {
            pending += "\\$(";
            i += 3;
        } else if (const auto token = token_at(label.substr(i)); token && icon_codepoint(token->name)) {
            flush();
            markup += icon_span(*icon_codepoint(token->name));
            i += token->length;
        } else pending += label[i++];
    }
    flush();
    return markup;
}

std::string label_text(std::string_view label, std::size_t* icons) {
    std::string text;
    if (icons) *icons = 0;
    for (std::size_t i = 0; i < label.size();) {
        if (label.substr(i, 3) == "\\$(") {
            text += "\\$(";
            i += 3;
        } else if (const auto token = token_at(label.substr(i)); token && icon_codepoint(token->name)) {
            i += token->length;
            if (icons) ++*icons;
        }
        else text += label[i++];
    }
    return text;
}

}
