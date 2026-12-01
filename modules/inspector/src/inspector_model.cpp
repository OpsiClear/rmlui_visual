#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include <charconv>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

namespace {

constexpr char axes[] = {'x', 'y', 'z'};
constexpr auto groups = {"location", "rotation", "scale"};

std::string format_number(double value) {
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

double& component(Vec3& vector, std::size_t axis) { return axis == 0 ? vector.x : axis == 1 ? vector.y : vector.z; }

Vec3& group_of(Transform& transform, std::string_view group) {
    if (group == "location") return transform.translation;
    if (group == "rotation") return transform.rotation_degrees;
    return transform.scale;
}

std::string capitalized(std::string_view word) {
    std::string text(word);
    text[0] = static_cast<char>(text[0] - 'a' + 'A');
    return text;
}

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

}

CollectionSnapshot outliner_snapshot(const Document& document, const OutlinerCollapsed& collapsed) {
    CollectionSnapshot snapshot;
    snapshot.id = outliner_view;
    snapshot.label = "Outliner";
    snapshot.multiple = true;
    snapshot.tree = true;
    std::map<std::string_view, std::size_t> depths;
    // The pre-order lists a subtree right after its root, so the rows hidden under a collapsed object are the ones
    // that follow it at a greater depth.
    std::optional<std::size_t> hiding;
    for (const auto& object : document.objects()) {
        const auto parent = document.parent(object);
        const auto depth = parent.empty() ? 0 : depths.at(parent) + 1;
        depths.emplace(object, depth);
        if (hiding && depth > *hiding) continue;
        hiding.reset();
        CollectionRow row;
        row.id = object;
        row.parent = std::string(parent);
        row.depth = depth;
        const auto* name = document.get(object, object_name_property);
        const auto* text = name ? std::get_if<std::string>(name) : nullptr;
        row.title = text ? *text : object;
        row.detail = std::string(document.type(object));
        if (!document.children(object).empty()) {
            row.expanded = !collapsed.count(object);
            if (!*row.expanded) hiding = depth;
        }
        snapshot.rows.push_back(std::move(row));
    }
    if (snapshot.rows.empty()) {
        snapshot.state = CollectionState::Empty;
        snapshot.message = "No objects yet.";
        snapshot.empty_action = CollectionEmptyAction{add_object_operator, "Add Cube", true};
    } else {
        snapshot.state = CollectionState::Ready;
    }
    return snapshot;
}

std::vector<PropertyField> property_fields(const Document& document, std::string_view object) {
    if (!document.contains(object)) return {};
    std::vector<PropertyField> fields;
    PropertyField name;
    name.id = "inspector-name";
    name.label = "Name";
    name.kind = PropertyKind::Text;
    const auto* stored = document.get(object, object_name_property);
    const auto* text = stored ? std::get_if<std::string>(stored) : nullptr;
    name.draft = text ? *text : std::string();
    fields.push_back(std::move(name));

    Transform transform;
    const auto* value = document.get(object, object_transform_property);
    if (const auto* found = value ? std::get_if<Transform>(value) : nullptr) transform = *found;
    for (const auto group : groups) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            PropertyField field;
            field.id = std::string("inspector-") + group + "-" + axes[axis];
            field.label = capitalized(group) + " " + static_cast<char>(axes[axis] - 'a' + 'A');
            field.kind = PropertyKind::Real;
            if (std::string_view(group) == "scale") field.range = SettingRange{0.001, 1000};
            field.draft = format_number(component(group_of(transform, group), axis));
            fields.push_back(std::move(field));
        }
    }
    return fields;
}

bool commit_property(OperatorRegistry& operators, const Document& document, std::string_view object,
        std::string_view field, std::string_view draft) {
    const auto fields = property_fields(document, object);
    for (const auto& candidate : fields) {
        if (candidate.id != field) continue;
        const auto validation = validate_property(candidate, draft);
        if (!validation) return false;
        if (field == "inspector-name") {
            if (trimmed(draft).empty()) return false;
            return bool(operators.run(rename_object_operator,
                {{"object", std::string(object)}, {"name", std::string(draft)}}));
        }
        Transform transform;
        if (const auto* stored = document.get(object, object_transform_property))
            if (const auto* found = std::get_if<Transform>(stored)) transform = *found;
        for (const auto group : groups) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                if (candidate.id != std::string("inspector-") + group + "-" + axes[axis]) continue;
                component(group_of(transform, group), axis) = std::get<double>(*validation.value);
            }
        }
        return bool(operators.run(set_transform_operator, {{"object", std::string(object)}, {"transform", transform}}));
    }
    return false;
}

}
