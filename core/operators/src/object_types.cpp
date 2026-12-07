#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/document.hpp>

#include <atomic>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

// One counter for every registry, so a revision never repeats across copies.
std::atomic<std::uint64_t> object_type_revisions{0};

}

ObjectTypes::ObjectTypes(ObjectTypes&& other)
        : types_(std::move(other.types_)), revision_(std::exchange(other.revision_, 0)) {
    other.types_.clear();
}

ObjectTypes& ObjectTypes::operator=(ObjectTypes&& other) {
    if (this == &other) return *this;
    types_ = std::move(other.types_);
    revision_ = std::exchange(other.revision_, 0);
    other.types_.clear();
    return *this;
}

void ObjectTypes::add(std::string type, ObjectTypeInfo info) {
    if (type.empty()) throw std::invalid_argument("Empty object type");
    if (types_.count(type)) throw std::invalid_argument("Duplicate object type: " + type);
    types_.emplace(std::move(type), std::move(info));
    revision_ = ++object_type_revisions;
}

bool ObjectTypes::remove(std::string_view type) {
    const auto found = types_.find(type);
    if (found == types_.end()) return false;
    types_.erase(found);
    revision_ = ++object_type_revisions;
    return true;
}

const ObjectTypeInfo* ObjectTypes::find(std::string_view type) const {
    const auto found = types_.find(type);
    return found == types_.end() ? nullptr : &found->second;
}

bool ObjectTypes::shown(std::string_view type) const {
    const auto* info = find(type);
    return !info || info->outliner;
}

bool ObjectTypes::spatial(std::string_view type) const {
    const auto* info = find(type);
    return !info || info->spatial;
}

std::vector<std::string> shown_objects(const Document& document, const ObjectTypes* types) {
    if (!types) return document.objects();
    std::vector<std::string> shown;
    // A walk that skips a hidden object's subtree, with the siblings still to visit on the stack in reverse order.
    std::vector<const std::string*> pending;
    const auto push = [&](const std::vector<std::string>& ids) {
        for (auto at = ids.rbegin(); at != ids.rend(); ++at) pending.push_back(&*at);
    };
    push(document.roots());
    while (!pending.empty()) {
        const auto& id = *pending.back();
        pending.pop_back();
        if (!types->shown(document.type(id))) continue;
        shown.push_back(id);
        push(document.children(id));
    }
    return shown;
}

}
