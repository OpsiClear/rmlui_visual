#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace rmlui_visual {

struct Vec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const Vec3& other) const { return x == other.x && y == other.y && z == other.z; }
    bool operator!=(const Vec3& other) const { return !(*this == other); }
};

struct Transform {
    Vec3 translation, rotation_degrees, scale{1, 1, 1};
    bool operator==(const Transform& other) const {
        return translation == other.translation && rotation_degrees == other.rotation_degrees && scale == other.scale;
    }
    bool operator!=(const Transform& other) const { return !(*this == other); }
};

using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform>;
using Properties = std::map<std::string, DocumentValue, std::less<>>;

// The objects and property names one apply() touched, each listed once.
struct DocumentChange {
    std::vector<std::string> objects, properties;
};

// An ordered list of edits. Document::apply returns the Change that reverses it.
class Change {
public:
    enum class Kind { Create, Remove, Set, Unset };
    struct Edit {
        Kind kind = Kind::Set;
        std::string id, type, property;
        Properties properties;
        DocumentValue value;
        // Where Create inserts the object in creation order; npos appends. Remove inverses record it.
        std::size_t position = static_cast<std::size_t>(-1);
    };

private:
    std::vector<Edit> edits_;

public:
    Change& create(std::string id, std::string type, Properties properties = {},
        std::size_t position = static_cast<std::size_t>(-1));
    Change& remove(std::string id);
    Change& set(std::string id, std::string property, DocumentValue value);
    Change& unset(std::string id, std::string property);
    Change& append(const Change& other);
    bool empty() const { return edits_.empty(); }
    const std::vector<Edit>& edits() const { return edits_; }
};

// The document holds data only. View state such as selection or camera never goes here.
class Document {
    struct Object {
        std::string type;
        Properties properties;
    };
    std::map<std::string, Object, std::less<>> objects_;
    std::vector<std::string> order_;
    mutable std::map<std::size_t, std::function<void(const DocumentChange&)>> listeners_;
    mutable std::size_t next_token_ = 1;

public:
    bool contains(std::string_view id) const;
    std::string_view type(std::string_view id) const;
    std::vector<std::string> objects() const;
    const DocumentValue* get(std::string_view id, std::string_view property) const;
    // Validates every edit before changing anything, so a throw leaves the document untouched.
    Change apply(const Change& change);
    // Observing is not editing, so a module holding the read-only document can subscribe.
    std::size_t subscribe(std::function<void(const DocumentChange&)> listener) const;
    void unsubscribe(std::size_t token) const;
};

}
