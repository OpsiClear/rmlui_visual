#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

class Document;

struct ObjectTypeInfo {
    std::string label;
    // Whether the Outliner lists objects of the type. A hidden type hides its objects' descendants too.
    bool outliner = true;
};

// The object types that modules declare, which decide what the Outliner lists and Select All selects, and which
// parents Set Parent refuses: one whose type or an ancestor's type is hidden. Nothing else reads them: the selection
// takes any ID, the other operators act on any object, Delete removes hidden descendants with their parent, Properties
// shows any selected object, and a viewport picks what its renderer draws.
class ObjectTypes {
    std::map<std::string, ObjectTypeInfo, std::less<>> types_;
    std::uint64_t revision_ = 0;

public:
    ObjectTypes() = default;
    ObjectTypes(const ObjectTypes&) = default;
    ObjectTypes& operator=(const ObjectTypes&) = default;
    // A moved-from registry is empty with revision 0, as a new one is.
    ObjectTypes(ObjectTypes&& other);
    ObjectTypes& operator=(ObjectTypes&& other);

    // Throws std::invalid_argument for an empty type and for a registered one, whatever its info. A module removes
    // the types it added when it detaches.
    void add(std::string type, ObjectTypeInfo info);
    bool remove(std::string_view type);
    const ObjectTypeInfo* find(std::string_view type) const;
    // True for an unregistered type.
    bool shown(std::string_view type) const;
    // Advances on every add and remove. Revisions come from one process-wide counter and a copy keeps its own, so a
    // consumer that compares the revision with the one it stored sees any change of the registry it reads.
    std::uint64_t revision() const { return revision_; }
};

// The objects whose type and every ancestor's type are shown, in the document's pre-order. Null shows every object.
// An object of a shown type under a hidden ancestor is not shown.
std::vector<std::string> shown_objects(const Document& document, const ObjectTypes* types);

}
