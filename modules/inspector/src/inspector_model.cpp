#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr auto name_control = "inspector-name";
constexpr auto color_control = "inspector-color";
constexpr char axes[] = {'x', 'y', 'z'};

struct Group {
    const char* id;
    const char* label;
    Vec3 Transform::*member;
};

constexpr Group groups[] = {{"inspector-location", "Location", &Transform::translation},
    {"inspector-rotation", "Rotation", &Transform::rotation_degrees}, {"inspector-scale", "Scale", &Transform::scale}};

std::string format_number(double value) {
    char buffer[40];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

double& component(Vec3& vector, std::size_t axis) { return axis == 0 ? vector.x : axis == 1 ? vector.y : vector.z; }

double component(const Transform& transform, const Group& group, std::size_t axis) {
    auto vector = transform.*group.member;
    return component(vector, axis);
}

std::string control_id(const Group& group, std::size_t axis) { return std::string(group.id) + "-" + axes[axis]; }

// The selected objects that the document holds, in the order chosen.
std::vector<std::string> present(const Document& document, const Selection& selection) {
    std::vector<std::string> objects;
    for (const auto& object : selection.objects())
        if (document.contains(object)) objects.push_back(object);
    return objects;
}

Transform transform_of(const Document& document, std::string_view object) {
    const auto* value = document.get(object, object_transform_property);
    const auto* found = value ? std::get_if<Transform>(value) : nullptr;
    return found ? *found : Transform();
}

DocumentColor color_of(const Document& document, std::string_view object) {
    const auto* value = document.get(object, object_color_property);
    const auto* found = value ? std::get_if<DocumentColor>(value) : nullptr;
    return found ? *found : default_object_color;
}

const PropertyField* find_field(const std::vector<PropertyField>& fields, std::string_view id) {
    for (const auto& field : fields)
        if (field.id == id) return &field;
    return nullptr;
}

OperatorResult refused(std::string reason) {
    OperatorResult result;
    result.reason = std::move(reason);
    return result;
}

// The property panel's validation messages are fragments, such as "Enter a finite number" or "Range 0.001 to
// 1000". A refusal's reason is a full sentence.
std::string validation_reason(const std::string& error) {
    constexpr std::string_view range = "Range ";
    if (error.compare(0, range.size(), range) == 0) return "Enter a number from " + error.substr(range.size()) + ".";
    return error.empty() || error.back() == '.' ? error : error + ".";
}

// Runs the operator once per object, with the parameters that make_params gives it, as one undo step named after
// the operator. When the operator refuses any object, it runs on none and the result is its refusal.
template<typename MakeParams>
OperatorResult run_on_each(OperatorRegistry& operators, std::string_view id, const std::vector<std::string>& objects,
        const MakeParams& make_params) {
    std::vector<OperatorParams> runs;
    for (const auto& object : objects) {
        runs.push_back(make_params(object));
        if (auto polled = operators.poll(id, runs.back()); !polled) return polled;
    }
    const auto described = operators.describe(id);
    OperatorGroup group(operators, described ? described->title : std::string(id));
    OperatorResult result;
    result.done = true;
    for (const auto& params : runs) {
        auto run = operators.run(id, params);
        if (!run && result) result = std::move(run);
    }
    return result;
}

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

}

std::vector<CollectionRow> outliner_rows(const Document& document, const ObjectTypes* types) {
    std::vector<CollectionRow> rows;
    for (const auto& object : shown_objects(document, types)) {
        CollectionRow row;
        row.id = object;
        row.parent = std::string(document.parent(object));
        const auto* name = document.get(object, object_name_property);
        const auto* text = name ? std::get_if<std::string>(name) : nullptr;
        row.title = text ? *text : object;
        row.detail = std::string(document.type(object));
        rows.push_back(std::move(row));
    }
    return rows;
}

std::shared_ptr<const CollectionSnapshot> outliner_snapshot(CollectionTree& tree) {
    auto projected = tree.snapshot({}, "Outliner", "No objects yet.", {}, true);
    if (projected->state != CollectionState::Empty) return projected;
    auto empty = std::make_shared<CollectionSnapshot>(*projected);
    empty->empty_action = CollectionEmptyAction{add_object_operator, "Add Cube", true};
    return empty;
}

CollectionSnapshot outliner_snapshot(const Document& document) {
    CollectionTree tree(outliner_view);
    tree.replace(outliner_rows(document));
    return *outliner_snapshot(tree);
}

std::vector<PropertyField> property_fields(const Document& document, const Selection& selection,
        const Translate* translate) {
    const auto objects = present(document, selection);
    if (objects.empty()) return {};
    const auto text = [translate](std::string_view english) {
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    const auto mixed = text("Mixed");
    const auto chosen = std::find(objects.begin(), objects.end(), selection.primary());
    const auto& primary = chosen != objects.end() ? *chosen : objects.back();
    std::vector<PropertyField> fields;

    PropertyField name;
    name.id = name_control;
    name.label = text("Name");
    name.kind = PropertyKind::Text;
    if (objects.size() == 1) {
        const auto* stored = document.get(primary, object_name_property);
        const auto* found = stored ? std::get_if<std::string>(stored) : nullptr;
        name.draft = found ? *found : std::string();
    } else {
        name.enabled = false;
        name.placeholder = text("Multiple objects");
    }
    fields.push_back(std::move(name));

    std::vector<Transform> transforms;
    for (const auto& object : objects) transforms.push_back(transform_of(document, object));
    const auto shown = transform_of(document, primary);
    for (const auto& group : groups) {
        PropertyField field;
        field.id = group.id;
        field.label = text(group.label);
        field.kind = PropertyKind::Vector;
        if (group.member == &Transform::scale) field.range = SettingRange{0.001, 1000};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            PropertyComponent part;
            part.suffix = std::string(1, axes[axis]);
            part.label = std::string(1, static_cast<char>(axes[axis] - 'a' + 'A'));
            const auto value = component(shown, group, axis);
            const bool shared = std::all_of(transforms.begin(), transforms.end(),
                [&](const Transform& transform) { return component(transform, group, axis) == value; });
            if (shared) part.draft = format_number(value);
            else part.placeholder = mixed;
            field.components.push_back(std::move(part));
        }
        fields.push_back(std::move(field));
    }

    PropertyField color;
    color.id = color_control;
    color.label = text("Color");
    color.kind = PropertyKind::Color;
    // Colors compare as the text the field shows, so stored values that read the same are not Mixed.
    const auto value = format_color(color_of(document, primary));
    const bool shared = std::all_of(objects.begin(), objects.end(),
        [&](const std::string& object) { return format_color(color_of(document, object)) == value; });
    if (shared) color.draft = value;
    else color.placeholder = mixed;
    fields.push_back(std::move(color));
    return fields;
}

OperatorResult commit_property(OperatorRegistry& operators, const Document& document, const Selection& selection,
        std::string_view control, std::string_view draft, const Translate* translate) {
    const auto text = [translate](std::string_view english) {
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    const auto objects = present(document, selection);
    if (objects.empty()) return refused(text("Select an object."));
    const auto fields = property_fields(document, selection);
    if (control == name_control) {
        // Disabled for several objects, so the validation refuses it.
        const auto validation = validate_property(*find_field(fields, name_control), draft);
        if (!validation) return refused(validation_reason(validation.error));
        if (trimmed(draft).empty()) return refused(text("Type a name."));
        return operators.run(rename_object_operator, {{"object", objects.front()}, {"name", std::string(draft)}});
    }
    if (control == color_control) {
        const auto validation = validate_property(*find_field(fields, color_control), draft);
        if (!validation) return refused(validation_reason(validation.error));
        // The validation's value is the normalized #RRGGBBAA text, which parse_color accepts.
        const auto color = parse_color(std::get<std::string>(*validation.value));
        if (!color) return refused(text("Type a color such as #FF8000."));
        return run_on_each(operators, set_color_operator, objects, [&](const std::string& object) {
            return OperatorParams{{"object", object}, {"color", *color}};
        });
    }
    for (const auto& group : groups) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            if (control != control_id(group, axis)) continue;
            const auto validation = validate_property(*find_field(fields, group.id), draft);
            if (!validation) return refused(validation_reason(validation.error));
            const auto value = std::get<double>(*validation.value);
            return run_on_each(operators, set_transform_operator, objects, [&](const std::string& object) {
                auto transform = transform_of(document, object);
                component(transform.*group.member, axis) = value;
                return OperatorParams{{"object", object}, {"transform", transform}};
            });
        }
    }
    return refused(text("The field does not exist."));
}

}
