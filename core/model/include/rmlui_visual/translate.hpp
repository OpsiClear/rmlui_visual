#pragma once

#include <rmlui_visual/locale.hpp>

#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace rmlui_visual {

using Translate = std::function<std::string(std::string_view)>;

// Text for display: the host's translation, or the selected language's when the host supplies none.
inline std::string translated(const Translate* translate, std::string_view english) {
    return translate && *translate ? (*translate)(english) : std::string(localize(english));
}

inline std::string translated(const Translate& translate, std::string_view english) {
    return translated(&translate, english);
}

// Fills the {name} fields after translating the whole sentence.
inline std::string translated(const Translate* translate, std::string_view english,
        std::initializer_list<std::pair<std::string_view, std::string_view>> args) {
    return translate && *translate ? localize((*translate)(english), args) : localize(english, args);
}

} // namespace rmlui_visual
