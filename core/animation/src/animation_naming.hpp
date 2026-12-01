#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <variant>

namespace rmlui_visual {

// The property that holds a sequence's, track's or clip's display name.
inline constexpr const char* animation_name_property = "name";

// IDs of the form <type>-<N>, with N counted up from the document's size + 1 to the first free one, so an insert
// costs one or two lookups however many objects there are. Each type keeps counting within one change.
class IdMaker {
    const Document& document_;
    std::map<std::string, std::size_t, std::less<>> next_;

public:
    explicit IdMaker(const Document& document) : document_(document) {}
    std::string make(std::string_view type) {
        auto found = next_.find(type);
        if (found == next_.end()) found = next_.emplace(std::string(type), document_.size() + 1).first;
        for (auto& number = found->second;; ++number) {
            auto id = std::string(type) + "-" + std::to_string(number);
            if (!document_.contains(id)) {
                ++number;
                return id;
            }
        }
    }
};

// "<label> N" for a new object of the type under the parent, or among the roots for an empty parent: N is one more than
// the objects of the type there, stepped past a name one of them already has. A parent that the change creates is not
// in the document yet and counts nothing.
inline std::string fresh_name(const Document& document, const std::string& parent, std::string_view type,
        std::string_view label) {
    std::set<std::string, std::less<>> names;
    std::size_t count = 0;
    if (parent.empty() || document.contains(parent))
        for (const auto& id : parent.empty() ? document.roots() : document.children(parent)) {
            if (document.type(id) != type) continue;
            ++count;
            const auto* name = document.get(id, animation_name_property);
            if (name && std::holds_alternative<std::string>(*name)) names.insert(std::get<std::string>(*name));
        }
    for (auto number = count + 1;; ++number) {
        auto name = std::string(label) + " " + std::to_string(number);
        if (!names.count(name)) return name;
    }
}

}
