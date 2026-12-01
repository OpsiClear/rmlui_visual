#include <rmlui_visual/document.hpp>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

Change& Change::create(std::string id, std::string type, Properties properties, std::size_t position) {
    return create_child({}, std::move(id), std::move(type), std::move(properties), position);
}

Change& Change::create_child(std::string parent, std::string id, std::string type, Properties properties,
        std::size_t position) {
    Edit edit;
    edit.kind = Kind::Create;
    edit.id = std::move(id);
    edit.type = std::move(type);
    edit.parent = std::move(parent);
    edit.properties = std::move(properties);
    edit.position = position;
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::remove(std::string id) {
    Edit edit;
    edit.kind = Kind::Remove;
    edit.id = std::move(id);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::set(std::string id, std::string property, DocumentValue value) {
    Edit edit;
    edit.kind = Kind::Set;
    edit.id = std::move(id);
    edit.property = std::move(property);
    edit.value = std::move(value);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::unset(std::string id, std::string property) {
    Edit edit;
    edit.kind = Kind::Unset;
    edit.id = std::move(id);
    edit.property = std::move(property);
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::move(std::string id, std::string parent, std::size_t position) {
    Edit edit;
    edit.kind = Kind::Move;
    edit.id = std::move(id);
    edit.parent = std::move(parent);
    edit.position = position;
    edits_.push_back(std::move(edit));
    return *this;
}

Change& Change::append(const Change& other) {
    edits_.insert(edits_.end(), other.edits_.begin(), other.edits_.end());
    return *this;
}

bool Document::contains(std::string_view id) const { return objects_.find(id) != objects_.end(); }

std::string_view Document::type(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.type;
}

std::vector<std::string> Document::objects() const {
    std::vector<std::string> ids;
    ids.reserve(objects_.size());
    std::vector<const std::string*> pending;
    for (auto it = roots_.rbegin(); it != roots_.rend(); ++it) pending.push_back(&*it);
    while (!pending.empty()) {
        const auto& id = *pending.back();
        pending.pop_back();
        ids.push_back(id);
        const auto& children = objects_.find(id)->second.children;
        for (auto it = children.rbegin(); it != children.rend(); ++it) pending.push_back(&*it);
    }
    return ids;
}

std::string_view Document::parent(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.parent;
}

const std::vector<std::string>& Document::children(std::string_view id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw std::invalid_argument("Unknown object ID: " + std::string(id));
    return found->second.children;
}

bool Document::is_ancestor(std::string_view ancestor, std::string_view id) const {
    if (objects_.find(ancestor) == objects_.end()) return false;
    auto found = objects_.find(id);
    if (found == objects_.end()) return false;
    while (!found->second.parent.empty()) {
        if (found->second.parent == ancestor) return true;
        found = objects_.find(found->second.parent);
    }
    return false;
}

const DocumentValue* Document::get(std::string_view id, std::string_view property) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) return nullptr;
    const auto value = found->second.properties.find(property);
    return value == found->second.properties.end() ? nullptr : &value->second;
}

void Document::validate(const Change& change) const {
    // Replays the structure of every edit on an overlay of the touched IDs, so each edit sees the earlier ones.
    struct Overlay {
        bool exists = false;
        std::string parent;
        std::vector<std::string> children;
    };
    std::map<std::string, Overlay, std::less<>> overlay;
    const auto state = [&](const std::string& id) -> Overlay& {
        const auto found = overlay.find(id);
        if (found != overlay.end()) return found->second;
        Overlay entry;
        const auto stored = objects_.find(id);
        if (stored != objects_.end()) {
            entry.exists = true;
            entry.parent = stored->second.parent;
            entry.children = stored->second.children;
        }
        return overlay.emplace(id, std::move(entry)).first->second;
    };
    const auto existing = [&](const std::string& id) -> Overlay& {
        auto& entry = state(id);
        if (!entry.exists) throw std::invalid_argument("Unknown object ID: " + id);
        return entry;
    };
    const auto require_parent = [&](const std::string& parent) {
        if (!parent.empty() && !state(parent).exists) throw std::invalid_argument("Unknown parent ID: " + parent);
    };
    const auto attach = [&](const std::string& id, const std::string& parent) {
        if (!parent.empty()) state(parent).children.push_back(id);
        state(id).parent = parent;
    };
    const auto detach = [&](const std::string& id) {
        const auto parent = state(id).parent;
        if (parent.empty()) return;
        auto& siblings = state(parent).children;
        siblings.erase(std::find(siblings.begin(), siblings.end(), id));
    };

    for (const auto& edit : change.edits()) {
        switch (edit.kind) {
        case Change::Kind::Create: {
            if (edit.id.empty()) throw std::invalid_argument("Object ID cannot be empty");
            if (state(edit.id).exists) throw std::invalid_argument("Duplicate object ID: " + edit.id);
            require_parent(edit.parent);
            state(edit.id).exists = true;
            attach(edit.id, edit.parent);
            break;
        }
        case Change::Kind::Remove: {
            existing(edit.id);
            detach(edit.id);
            std::vector<std::string> pending{edit.id};
            while (!pending.empty()) {
                auto& entry = state(pending.back());
                pending.pop_back();
                entry.exists = false;
                pending.insert(pending.end(), entry.children.begin(), entry.children.end());
                entry.children.clear();
            }
            break;
        }
        case Change::Kind::Set:
        case Change::Kind::Unset: existing(edit.id); break;
        case Change::Kind::Move: {
            existing(edit.id);
            require_parent(edit.parent);
            for (auto ancestor = edit.parent; !ancestor.empty(); ancestor = state(ancestor).parent)
                if (ancestor == edit.id) throw std::invalid_argument("Cannot move an object under itself: " + edit.id);
            detach(edit.id);
            attach(edit.id, edit.parent);
            break;
        }
        }
    }
}

std::vector<std::string>& Document::siblings(const std::string& parent) {
    return parent.empty() ? roots_ : objects_.find(parent)->second.children;
}

Change Document::apply(const Change& change) {
    validate(change);

    // Validation passed, so nothing below throws except on allocation failure. Each edit gets one inverse
    // segment, and the segments run in reverse edit order.
    std::vector<Change> segments;
    segments.reserve(change.edits().size());
    DocumentChange report;
    const auto note_object = [&](const std::string& id) {
        if (std::find(report.objects.begin(), report.objects.end(), id) == report.objects.end())
            report.objects.push_back(id);
    };
    const auto note_property = [&](const std::string& name) {
        if (std::find(report.properties.begin(), report.properties.end(), name) == report.properties.end())
            report.properties.push_back(name);
    };
    const auto insert = [&](const std::string& id, const std::string& parent, std::size_t position) {
        auto& list = siblings(parent);
        const auto at = std::min(position, list.size());
        list.insert(list.begin() + static_cast<std::ptrdiff_t>(at), id);
    };
    const auto detach = [&](const std::string& id, const std::string& parent) {
        auto& list = siblings(parent);
        const auto slot = std::find(list.begin(), list.end(), id);
        const auto position = static_cast<std::size_t>(slot - list.begin());
        list.erase(slot);
        return position;
    };

    for (const auto& edit : change.edits()) {
        note_object(edit.id);
        Change segment;
        switch (edit.kind) {
        case Change::Kind::Create:
            objects_.emplace(edit.id, Object{edit.type, edit.properties, edit.parent, {}});
            insert(edit.id, edit.parent, edit.position);
            for (const auto& entry : edit.properties) note_property(entry.first);
            segment.remove(edit.id);
            break;
        case Change::Kind::Remove: {
            // The inverse recreates the subtree in pre-order, each object at its original position.
            const auto parent = objects_.find(edit.id)->second.parent;
            std::vector<std::pair<std::string, std::size_t>> pending{{edit.id, detach(edit.id, parent)}};
            while (!pending.empty()) {
                const auto [id, position] = std::move(pending.back());
                pending.pop_back();
                auto node = objects_.extract(id);
                auto& object = node.mapped();
                note_object(id);
                for (const auto& entry : object.properties) note_property(entry.first);
                for (auto i = object.children.size(); i-- > 0;) pending.emplace_back(object.children[i], i);
                segment.create_child(std::move(object.parent), id, std::move(object.type),
                    std::move(object.properties), position);
            }
            break;
        }
        case Change::Kind::Set: {
            auto& object = objects_.find(edit.id)->second;
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) segment.unset(edit.id, edit.property);
            else segment.set(edit.id, edit.property, old->second);
            object.properties.insert_or_assign(edit.property, edit.value);
            note_property(edit.property);
            break;
        }
        case Change::Kind::Unset: {
            auto& object = objects_.find(edit.id)->second;
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) break;
            segment.set(edit.id, edit.property, std::move(old->second));
            object.properties.erase(old);
            note_property(edit.property);
            break;
        }
        case Change::Kind::Move: {
            auto& object = objects_.find(edit.id)->second;
            auto old_parent = object.parent;
            const auto old_position = detach(edit.id, old_parent);
            object.parent = edit.parent;
            insert(edit.id, edit.parent, edit.position);
            segment.move(edit.id, std::move(old_parent), old_position);
            break;
        }
        }
        segments.push_back(std::move(segment));
    }

    Change reverse;
    for (auto it = segments.rbegin(); it != segments.rend(); ++it) reverse.append(*it);

    if (!report.objects.empty()) {
        std::vector<std::size_t> tokens;
        for (const auto& entry : listeners_) tokens.push_back(entry.first);
        for (const auto token : tokens) {
            const auto found = listeners_.find(token);
            if (found == listeners_.end()) continue;
            const auto listener = found->second;
            listener(report);
        }
    }
    return reverse;
}

std::size_t Document::subscribe(std::function<void(const DocumentChange&)> listener) const {
    if (!listener) throw std::invalid_argument("A listener needs a function");
    const auto token = next_token_++;
    listeners_.emplace(token, std::move(listener));
    return token;
}

void Document::unsubscribe(std::size_t token) const { listeners_.erase(token); }

}
