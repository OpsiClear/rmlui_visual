#include <rmlui_visual/inspector_model.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/scene_model.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr auto name_control = "inspector-name";
constexpr auto color_control = "inspector-color";
constexpr std::string_view key_suffix = "-key";
constexpr char axes[] = {'x', 'y', 'z'};

struct Group {
    const char* id;
    const char* label;
    Vec3 Transform::*member;
    // The transform part that the group's component addresses start with, as in "translation.x".
    const char* part;
};

constexpr Group groups[] = {{"inspector-location", message("Location"), &Transform::translation, "translation"},
    {"inspector-rotation", message("Rotation"), &Transform::rotation_degrees, "rotation_degrees"},
    {"inspector-scale", message("Scale"), &Transform::scale, "scale"}};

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

std::string component_address(const Group& group, std::size_t axis) {
    return std::string(group.part) + "." + axes[axis];
}

// The key state of one component of the object, or of its whole property for an empty component.
PropertyKeyState key_state(const EvaluatedView& view, bool keyed, std::string_view object, std::string_view property,
        std::string_view component) {
    if (!keyed) return PropertyKeyState::None;
    switch (view.state(object, property, component)) {
    case PropertyState::Keyed: return PropertyKeyState::Keyed;
    case PropertyState::Animated: return PropertyKeyState::Animated;
    case PropertyState::Stored: break;
    }
    return PropertyKeyState::Unkeyed;
}

// The selected objects that the document holds, in the order chosen.
std::vector<std::string> present(const Document& document, const Selection& selection) {
    std::vector<std::string> objects;
    for (const auto& object : selection.objects())
        if (document.contains(object)) objects.push_back(object);
    return objects;
}

// The objects that have a transform and a color, in the same order. Without a registry every object has.
std::vector<std::string> spatial_only(const Document& document, std::vector<std::string> objects,
        const ObjectTypes* types) {
    if (!types) return objects;
    objects.erase(std::remove_if(objects.begin(), objects.end(),
        [&](const std::string& object) { return !types->spatial(document.type(object)); }), objects.end());
    return objects;
}

// A copy, because the view's pointers last only until its next revision, which a commit brings.
template<typename T>
T shown_value(const EvaluatedView& view, std::string_view object, std::string_view property, T fallback) {
    const auto* value = view.get(object, property);
    const auto* found = value ? std::get_if<T>(value) : nullptr;
    return found ? *found : fallback;
}

Transform transform_of(const EvaluatedView& view, std::string_view object) {
    return shown_value(view, object, object_transform_property, Transform());
}

DocumentColor color_of(const EvaluatedView& view, std::string_view object) {
    return shown_value(view, object, object_color_property, default_object_color);
}

// A color as the four bytes format_color() shows, rounded and clamped the same way, so two colors compare as their
// text does without building it.
std::uint32_t color_bytes(const DocumentColor& color) {
    std::uint32_t bytes = 0;
    for (const double channel : {color.r, color.g, color.b, color.a}) {
        const std::uint32_t byte = !(channel > 0) ? 0 : channel >= 1 ? 255 :
            static_cast<std::uint32_t>(std::lround(channel * 255));
        bytes = bytes << 8 | byte;
    }
    return bytes;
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

// A refusal's reason is a full sentence, while the property panel's validation messages have no full stop and name an
// exceeded range alone.
std::string validation_reason(PropertyField field, std::string_view draft, std::string_view error) {
    if (const auto* range = std::get_if<SettingRange>(&field.range)) {
        const auto minimum = format_number(range->minimum), maximum = format_number(range->maximum);
        field.range = {};
        if (validate_property(field, draft))
            return localize("Enter a number from {minimum} to {maximum}.",
                {{"minimum", minimum}, {"maximum", maximum}});
    }
    return localize("{problem}.", {{"problem", error}});
}

using Text = std::function<std::string(std::string_view)>;

struct Run {
    std::string id;
    OperatorParams params;
};

// The runs that give each object's property the value that make_value builds, polled, or the first refusal. A stored
// property goes through stored_operator with "object" and parameter. A driven one goes through its driver's commit
// operator with the time too, and without one the edit is refused.
template<typename MakeValue>
OperatorResult edit_runs(const OperatorRegistry& operators, const EvaluatedView& view,
        const std::vector<std::string>& objects, std::string_view property, std::string_view parameter,
        std::string_view stored_operator, const MakeValue& make_value, const Text& text, std::vector<Run>& runs) {
    for (const auto& object : objects) {
        Run run{std::string(stored_operator), {{"object", object}, {std::string(parameter), make_value(object)}}};
        if (const auto* driver = view.driver(object, property)) {
            run.id = driver->commit_operator ? driver->commit_operator(property) : std::string();
            if (run.id.empty()) return refused(text(message("The property is animated. Edit its keys instead.")));
            run.params.emplace("time", view.time());
        }
        if (auto polled = operators.poll(run.id, run.params); !polled) return polled;
        runs.push_back(std::move(run));
    }
    OperatorResult result;
    result.done = true;
    return result;
}

// Runs every object's edit as one undo step named after the first one's operator. When any is refused, none runs and
// the result is that refusal.
template<typename MakeValue>
OperatorResult edit_each(OperatorRegistry& operators, const EvaluatedView& view,
        const std::vector<std::string>& objects, std::string_view property, std::string_view parameter,
        std::string_view stored_operator, const MakeValue& make_value, const Text& text) {
    std::vector<Run> runs;
    if (auto polled = edit_runs(operators, view, objects, property, parameter, stored_operator, make_value, text, runs);
            !polled)
        return polled;
    const auto described = operators.describe(runs.front().id);
    OperatorGroup group(operators, described ? described->title : runs.front().id);
    OperatorResult result;
    result.done = true;
    for (const auto& run : runs) {
        auto ran = operators.run(run.id, run.params);
        if (!ran && result) result = std::move(ran);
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
    auto projected = tree.snapshot({}, message("Outliner"), message("No objects yet."), {}, true);
    if (projected->state != CollectionState::Empty) return projected;
    auto empty = std::make_shared<CollectionSnapshot>(*projected);
    empty->empty_action = CollectionEmptyAction{add_object_operator, message("Add Cube"), true};
    return empty;
}

CollectionSnapshot outliner_snapshot(const Document& document) {
    CollectionTree tree(outliner_view);
    tree.replace(outliner_rows(document));
    return *outliner_snapshot(tree);
}

std::vector<PropertyField> property_fields(const EvaluatedView& view, const Selection& selection,
        const Translate* translate, const ObjectTypes* types) {
    const auto present_objects = present(view.document(), selection);
    if (present_objects.empty()) return {};
    const auto text = [translate](std::string_view english) { return translated(translate, english); };
    std::vector<PropertyField> fields;

    PropertyField name;
    name.id = name_control;
    name.label = text(message("Name"));
    name.kind = PropertyKind::Text;
    if (present_objects.size() == 1) {
        name.draft = shown_value(view, present_objects.front(), object_name_property, std::string());
    } else {
        name.enabled = false;
        name.placeholder = text(message("Multiple objects"));
    }
    fields.push_back(std::move(name));

    // The transform and color fields cover the spatial objects alone, with the primary's values or else the last one's.
    const auto objects = spatial_only(view.document(), present_objects, types);
    if (objects.empty()) return fields;
    const auto mixed_text = text(message("Mixed"));
    const auto chosen = std::find(objects.begin(), objects.end(), selection.primary());
    const auto& primary = chosen != objects.end() ? *chosen : objects.back();
    const auto shown = transform_of(view, primary);
    // One pass over the objects finds the components that differ from the primary's, and stops once all of them do.
    // The view's values stay put while it is read, so they are compared where they are.
    constexpr std::size_t group_count = sizeof(groups) / sizeof(groups[0]);
    std::array<bool, group_count * 3> mixed{};
    std::size_t shared = mixed.size();
    const Transform identity;
    for (const auto& object : objects) {
        const auto* value = view.get(object, object_transform_property);
        const auto* stored = value ? std::get_if<Transform>(value) : nullptr;
        const auto& transform = stored ? *stored : identity;
        for (std::size_t g = 0; g < group_count; ++g)
            for (std::size_t axis = 0; axis < 3; ++axis) {
                auto& differs = mixed[g * 3 + axis];
                if (differs || component(transform, groups[g], axis) == component(shown, groups[g], axis)) continue;
                differs = true;
                --shared;
            }
        if (shared == 0) break;
    }
    const bool keyed = view.keying() != nullptr;
    for (std::size_t g = 0; g < group_count; ++g) {
        const auto& group = groups[g];
        PropertyField field;
        field.id = group.id;
        field.label = text(group.label);
        field.kind = PropertyKind::Vector;
        if (group.member == &Transform::scale) field.range = SettingRange{0.001, 1000};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            PropertyComponent part;
            part.suffix = std::string(1, axes[axis]);
            part.label = std::string(1, static_cast<char>(axes[axis] - 'a' + 'A'));
            if (!mixed[g * 3 + axis]) part.draft = format_number(component(shown, group, axis));
            else part.placeholder = mixed_text;
            part.key = key_state(view, keyed, primary, object_transform_property, component_address(group, axis));
            field.components.push_back(std::move(part));
        }
        fields.push_back(std::move(field));
    }

    PropertyField color;
    color.id = color_control;
    color.label = text(message("Color"));
    color.kind = PropertyKind::Color;
    // Colors compare as the text the field shows, so stored values that read the same are not Mixed, and the first
    // that differs ends the comparison.
    const auto value = color_of(view, primary);
    const auto bytes = color_bytes(value);
    const bool shared_color = std::all_of(objects.begin(), objects.end(), [&](const std::string& object) {
        const auto* shown_color = view.get(object, object_color_property);
        const auto* stored = shown_color ? std::get_if<DocumentColor>(shown_color) : nullptr;
        return color_bytes(stored ? *stored : default_object_color) == bytes;
    });
    if (shared_color) color.draft = format_color(value);
    else color.placeholder = mixed_text;
    color.key = key_state(view, keyed, primary, object_color_property, {});
    fields.push_back(std::move(color));
    return fields;
}

OperatorResult commit_property(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
        std::string_view control, std::string_view draft, const Translate* translate, const ObjectTypes* types) {
    const Text text = [translate](std::string_view english) { return translated(translate, english); };
    const auto objects = present(view.document(), selection);
    if (objects.empty()) return refused(text(message("Select an object.")));
    const auto fields = property_fields(view, selection, nullptr, types);
    // The transform and color fields exist only for spatial objects, and commit to them alone.
    const auto placed = spatial_only(view.document(), objects, types);
    const auto missing_field = [&] { return refused(text(message("The field does not exist."))); };
    if (control == name_control) {
        // Disabled for several objects, so the validation refuses it.
        const auto* field = find_field(fields, name_control);
        const auto validation = validate_property(*field, draft);
        if (!validation) return refused(validation_reason(*field, draft, validation.error));
        if (trimmed(draft).empty()) return refused(text(message("Type a name.")));
        std::vector<Run> runs;
        const auto name = [&](const std::string&) { return std::string(draft); };
        if (auto polled = edit_runs(operators, view, {objects.front()}, object_name_property, "name",
                rename_object_operator, name, text, runs); !polled)
            return polled;
        return operators.run(runs.front().id, runs.front().params);
    }
    if (control == color_control) {
        const auto* field = find_field(fields, color_control);
        if (!field) return missing_field();
        const auto validation = validate_property(*field, draft);
        if (!validation) return refused(validation_reason(*field, draft, validation.error));
        // The validation's value is the normalized #RRGGBBAA text, which parse_color accepts.
        const auto color = parse_color(std::get<std::string>(*validation.value));
        if (!color) return refused(text(message("Type a color such as #FF8000.")));
        return edit_each(operators, view, placed, object_color_property, "color", set_color_operator,
            [&](const std::string&) { return *color; }, text);
    }
    for (const auto& group : groups) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            if (control != control_id(group, axis)) continue;
            const auto* field = find_field(fields, group.id);
            if (!field) return missing_field();
            const auto validation = validate_property(*field, draft);
            if (!validation) return refused(validation_reason(*field, draft, validation.error));
            const auto value = std::get<double>(*validation.value);
            // Each object's shown transform with the typed component: the stored one for a stored transform, so its
            // other components stay as stored, and the evaluated one for a driven transform, whose commit operator
            // keys only the components that changed.
            return edit_each(operators, view, placed, object_transform_property, "transform",
                set_transform_operator, [&](const std::string& object) {
                    auto transform = transform_of(view, object);
                    component(transform.*group.member, axis) = value;
                    return transform;
                }, text);
        }
    }
    return missing_field();
}

OperatorResult key_property_field(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
        std::string_view control, const Translate* translate, const ObjectTypes* types) {
    const Text text = [translate](std::string_view english) { return translated(translate, english); };
    const auto missing_field = [&] { return refused(text(message("The field does not exist."))); };
    if (control.size() <= key_suffix.size() || control.substr(control.size() - key_suffix.size()) != key_suffix)
        return missing_field();
    const auto keyed = control.substr(0, control.size() - key_suffix.size());
    std::string property, component;
    if (keyed == color_control) property = object_color_property;
    for (const auto& group : groups) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            if (keyed != control_id(group, axis)) continue;
            property = object_transform_property;
            component = component_address(group, axis);
        }
    }
    if (property.empty()) return missing_field();
    const auto objects = present(view.document(), selection);
    if (objects.empty()) return refused(text(message("Select an object.")));
    const auto placed = spatial_only(view.document(), objects, types);
    if (placed.empty()) return missing_field();
    const auto* keying = view.keying();
    if (!keying) return refused(text(message("The property cannot be keyed.")));
    // A copy, because a run may change the providers that the pointer belongs to.
    const auto key_operator = keying->key_operator;
    std::vector<OperatorParams> runs;
    for (const auto& object : placed) {
        OperatorParams params{{"object", object}, {"property", property}, {"time", view.time()}};
        if (!component.empty()) params.emplace("component", component);
        if (auto polled = operators.poll(key_operator, params); !polled) return polled;
        runs.push_back(std::move(params));
    }
    const auto described = operators.describe(key_operator);
    OperatorGroup group(operators, described ? described->title : key_operator);
    OperatorResult result;
    result.done = true;
    for (const auto& params : runs) {
        auto ran = operators.run(key_operator, params);
        if (!ran && result) result = std::move(ran);
    }
    return result;
}

void select_outliner_row(Selection& selection, std::string& anchor, const CollectionSnapshot& outliner,
        const CollectionInteraction& interaction) {
    const auto& rows = outliner.rows;
    const auto shows = [&](std::string_view id) {
        return std::find_if(rows.begin(), rows.end(), [&](const CollectionRow& row) { return row.id == id; });
    };
    const auto& row = interaction.row;
    const auto to = shows(row);
    if (to == rows.end()) return;
    const auto from = shows(anchor);
    if (!interaction.shift || interaction.ctrl || from == rows.end()) {
        anchor = row;
        return interaction.ctrl ? selection.toggle(row) : selection.select(row);
    }
    const auto first = from - rows.begin(), last = to - rows.begin();
    std::vector<std::string> range;
    range.reserve(static_cast<std::size_t>(first <= last ? last - first : first - last) + 1);
    for (auto at = first;; at += first <= last ? 1 : -1) {
        range.push_back(rows[static_cast<std::size_t>(at)].id);
        if (at == last) break;
    }
    selection.replace(std::move(range), row);
}

}
