#include "icon_markup.hpp"

#include <rmlui_visual/icon_names.hpp>

#include "rml_document.hpp"

#include <cstddef>
#include <stdexcept>

namespace rmlui_visual {
namespace {

std::string icon_span(std::string_view name) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (auto value = static_cast<unsigned>(*icon_codepoint(name)); value; value >>= 4)
        hex.insert(hex.begin(), digits[value & 15]);
    return "<span class=\"icon\" aria-hidden=\"true\">&#x" + hex + ";</span>";
}

// True when the whole text has the shape "$(name)", whether or not the name is known.
bool token_shaped(std::string_view text) {
    if (text.size() < 4 || text.substr(0, 2) != "$(" || text.back() != ')') return false;
    for (const char c : text.substr(2, text.size() - 3))
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

}

std::string glyph_markup(std::string_view glyph) {
    if (glyph_is_icon(glyph)) return icon_span(parse_icon_label(glyph).front().icon);
    if (token_shaped(glyph)) throw std::invalid_argument("Unknown icon: " + std::string(glyph.substr(2, glyph.size() - 3)));
    return escaped(glyph);
}

bool glyph_is_icon(std::string_view glyph) {
    const auto segments = parse_icon_label(glyph);
    return segments.size() == 1 && !segments.front().icon.empty() && glyph.front() == '$';
}

std::string label_markup(std::string_view label) {
    std::string markup;
    for (const auto& segment : parse_icon_label(label))
        markup += segment.icon.empty() ? escaped(segment.text) : icon_span(segment.icon);
    return markup;
}

std::string flex_label_markup(std::string_view label) {
    std::string markup;
    for (const auto& segment : parse_icon_label(label))
        markup += segment.icon.empty() ? "<span class=\"status-text\">" + escaped(segment.text) + "</span>"
                                       : icon_span(segment.icon);
    return markup;
}

std::string label_text(std::string_view label, std::size_t* icons) {
    std::string text;
    if (icons) *icons = 0;
    for (const auto& segment : parse_icon_label(label)) {
        text += segment.text;
        if (icons && !segment.icon.empty()) ++*icons;
    }
    return text;
}

}
