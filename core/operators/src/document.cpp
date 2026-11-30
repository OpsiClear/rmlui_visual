#include <rmlui_visual/document.hpp>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

Change& Change::create(std::string id, std::string type, Properties properties) {
    Edit edit;
    edit.kind = Kind::Create;
    edit.id = std::move(id);
    edit.type = std::move(type);
    edit.properties = std::move(properties);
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

Change& Change::set(std::string id, std::string property, PropertyValue value) {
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

std::vector<std::string> Document::objects() const { return order_; }

const PropertyValue* Document::get(std::string_view id, std::string_view property) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) return nullptr;
    const auto value = found->second.properties.find(property);
    return value == found->second.properties.end() ? nullptr : &value->second;
}

Change Document::apply(const Change& change) {
    // Edits run against copies of the touched objects. A nullopt entry marks a removed object.
    std::map<std::string, std::optional<Object>, std::less<>> working;
    std::vector<std::string> created;
    std::vector<Change::Edit> inverse;
    DocumentChange report;
    const auto note_object = [&](const std::string& id) {
        if (std::find(report.objects.begin(), report.objects.end(), id) == report.objects.end())
            report.objects.push_back(id);
    };
    const auto note_property = [&](const std::string& name) {
        if (std::find(report.properties.begin(), report.properties.end(), name) == report.properties.end())
            report.properties.push_back(name);
    };
    const auto current = [&](const std::string& id) -> std::optional<Object>& {
        auto found = working.find(id);
        if (found == working.end()) {
            const auto stored = objects_.find(id);
            found = working.emplace(id, stored == objects_.end() ? std::nullopt : std::optional<Object>(stored->second))
                .first;
        }
        return found->second;
    };
    const auto existing = [&](const std::string& id) -> Object& {
        auto& object = current(id);
        if (!object) throw std::invalid_argument("Unknown object ID: " + id);
        return *object;
    };

    for (const auto& edit : change.edits()) {
        note_object(edit.id);
        switch (edit.kind) {
        case Change::Kind::Create: {
            auto& object = current(edit.id);
            if (object) throw std::invalid_argument("Duplicate object ID: " + edit.id);
            object = Object{edit.type, edit.properties};
            created.push_back(edit.id);
            for (const auto& entry : edit.properties) note_property(entry.first);
            Change::Edit undo;
            undo.kind = Change::Kind::Remove;
            undo.id = edit.id;
            inverse.push_back(std::move(undo));
            break;
        }
        case Change::Kind::Remove: {
            auto& object = existing(edit.id);
            Change::Edit undo;
            undo.kind = Change::Kind::Create;
            undo.id = edit.id;
            undo.type = object.type;
            undo.properties = object.properties;
            for (const auto& entry : object.properties) note_property(entry.first);
            inverse.push_back(std::move(undo));
            current(edit.id) = std::nullopt;
            break;
        }
        case Change::Kind::Set: {
            auto& object = existing(edit.id);
            Change::Edit undo;
            undo.id = edit.id;
            undo.property = edit.property;
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) {
                undo.kind = Change::Kind::Unset;
            } else {
                undo.kind = Change::Kind::Set;
                undo.value = old->second;
            }
            inverse.push_back(std::move(undo));
            object.properties.insert_or_assign(edit.property, edit.value);
            note_property(edit.property);
            break;
        }
        case Change::Kind::Unset: {
            auto& object = existing(edit.id);
            const auto old = object.properties.find(edit.property);
            if (old == object.properties.end()) break;
            Change::Edit undo;
            undo.kind = Change::Kind::Set;
            undo.id = edit.id;
            undo.property = edit.property;
            undo.value = old->second;
            inverse.push_back(std::move(undo));
            object.properties.erase(old);
            note_property(edit.property);
            break;
        }
        }
    }

    for (auto& entry : working) {
        if (!entry.second) {
            if (objects_.erase(entry.first)) order_.erase(std::find(order_.begin(), order_.end(), entry.first));
        } else if (const auto stored = objects_.find(entry.first); stored != objects_.end()) {
            stored->second = std::move(*entry.second);
        }
    }
    // Objects enter the creation order as the change created them.
    for (const auto& id : created) {
        const auto made = working.find(id);
        if (made == working.end() || !made->second || contains(id)) continue;
        objects_.emplace(id, std::move(*made->second));
        order_.push_back(id);
    }

    Change reverse;
    for (auto it = inverse.rbegin(); it != inverse.rend(); ++it) {
        switch (it->kind) {
        case Change::Kind::Create: reverse.create(std::move(it->id), std::move(it->type), std::move(it->properties)); break;
        case Change::Kind::Remove: reverse.remove(std::move(it->id)); break;
        case Change::Kind::Set: reverse.set(std::move(it->id), std::move(it->property), std::move(it->value)); break;
        case Change::Kind::Unset: reverse.unset(std::move(it->id), std::move(it->property)); break;
        }
    }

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

std::size_t Document::subscribe(std::function<void(const DocumentChange&)> listener) {
    if (!listener) throw std::invalid_argument("A listener needs a function");
    const auto token = next_token_++;
    listeners_.emplace(token, std::move(listener));
    return token;
}

void Document::unsubscribe(std::size_t token) { listeners_.erase(token); }

}
