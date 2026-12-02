#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline.hpp>

#include "timeline_operators.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

namespace {

using Text = std::function<std::string(std::string_view)>;

constexpr auto select_object_reason = "Select an object to key.";
constexpr auto not_keyable_reason = "Only scene objects can be keyed.";

const std::string* string_parameter(const OperatorParams& params, std::string_view name) {
    const auto found = params.find(name);
    return found == params.end() ? nullptr : std::get_if<std::string>(&found->second);
}

const Time* time_parameter(const OperatorParams& params) {
    const auto found = params.find("time");
    return found == params.end() ? nullptr : std::get_if<Time>(&found->second);
}

ActionStatus disabled(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

OperatorParameter parameter(const char* name, const char* description, ParameterType type, bool required = false) {
    OperatorParameter declared;
    declared.name = name;
    declared.description = description;
    declared.type = type;
    declared.required = required;
    return declared;
}

// The edit a commit operator's run makes, or nothing when a required parameter is missing, which the registry refuses
// before the poll runs. The action status polls without parameters, and the registry then names the missing one.
std::optional<AnimationEdit> commit_edit(const Document& document, const AnimationIndex& index,
        const OperatorParams& params, std::string_view property) {
    const auto* object = string_parameter(params, "object");
    const auto* time = time_parameter(params);
    const auto value = params.find(property);
    if (!object || !time || value == params.end()) return std::nullopt;
    return commit_value(document, index, {*object, std::string(property), value->second, *time});
}

// The edit animation.key_property makes. Without "object" it keys the spatial members of the selection, each built
// against a copy of the document with the earlier ones applied, so the first creates the sequence the others use.
std::optional<AnimationEdit> key_edit(const Document& document, const AnimationIndex& index,
        const OperatorParams& params, const Selection& selection, const ObjectTypes* types) {
    const auto* property = string_parameter(params, "property");
    const auto* time = time_parameter(params);
    if (!property || !time) return std::nullopt;
    std::vector<std::string> objects;
    if (const auto* object = string_parameter(params, "object")) {
        // Keying a timeline item would animate the animation.
        if (types && document.contains(*object) && !types->spatial(document.type(*object)))
            return AnimationEdit{Change(), not_keyable_reason};
        objects.push_back(*object);
    } else {
        for (const auto& id : selection.objects())
            if (document.contains(id) && (!types || types->spatial(document.type(id)))) objects.push_back(id);
    }
    if (objects.empty()) return AnimationEdit{Change(), select_object_reason};
    KeyRequest request;
    request.property = *property;
    if (const auto* component = string_parameter(params, "component")) request.components.push_back(*component);
    request.time = *time;
    request.sequence = index.sequence();
    const auto shown = [&](const std::string& object) {
        // A missing object or property has no value, and key_property() refuses it before reading the value.
        return index.value(*time, object, *property).value_or(DocumentValue());
    };
    if (objects.size() == 1) {
        request.object = objects.front();
        request.value = shown(request.object);
        return key_property(document, request);
    }
    Document working(document);
    AnimationEdit total;
    for (const auto& object : objects) {
        request.object = object;
        request.value = shown(object);
        auto edit = key_property(working, request);
        if (!edit.refusal.empty()) return AnimationEdit{Change(), std::move(edit.refusal)};
        working.apply(edit.change);
        total.change.append(edit.change);
    }
    return total;
}

ActionStatus status_of(const std::optional<AnimationEdit>& edit, const Text& text) {
    return edit && !edit->refusal.empty() ? disabled(text(edit->refusal)) : ActionStatus();
}

std::string transform_merge_key(const OperatorParams& params, const ActionContext&) {
    const auto found = params.find("gesture");
    if (found == params.end()) return {};
    const auto* gesture = std::get_if<std::int64_t>(&found->second);
    if (!gesture) return {};
    return std::string(animated_transform_operator) + ":" + std::to_string(*gesture);
}

}

std::vector<std::string> add_timeline_operators(ModuleContext& context, std::shared_ptr<const AnimationIndex> index) {
    const Text text = [&context](std::string_view english) {
        return context.translate && *context.translate ? (*context.translate)(english) : std::string(english);
    };
    auto& operators = context.operators;
    const auto category = text("Animation");
    std::vector<std::string> added;
    const auto add = [&](ActionDefinition action, const char* description, std::vector<OperatorParameter> parameters,
            OperatorRegistry::Execute execute, OperatorRegistry::Poll poll, OperatorRegistry::MergeKey merge_key = {}) {
        auto id = action.id;
        operators.add(OperatorDefinition(std::move(action), description, std::move(parameters)), std::move(execute),
            std::move(poll), std::move(merge_key));
        added.push_back(std::move(id));
    };
    try {
        add({key_property_operator, text("Key Property"), category},
            "Keys a property of objects at a time in the current sequence, creating the sequence, track, clip and "
            "channel it lacks.",
            {parameter("object", "The scene object to key; when omitted, the operator keys the spatial objects of the "
                "selection.", ParameterType::String),
                parameter("property", "The property to key.", ParameterType::String, true),
                parameter("component", "The component to key, such as translation.x; when omitted, the operator keys "
                    "every component of the property.", ParameterType::String),
                parameter("time", "The sequence time of the key.", ParameterType::Time, true)},
            [&context, index](const Document& document, const OperatorParams& params, const ActionContext&) {
                auto edit = key_edit(document, *index, params, context.selection, context.types);
                return edit && edit->refusal.empty() ? std::move(edit->change) : Change();
            },
            [&context, index, text](const Document& document, const OperatorParams& params, const ActionContext&) {
                return status_of(key_edit(document, *index, params, context.selection, context.types), text);
            });
        const auto commit = [index](std::string_view property) {
            return [index, property](const Document& document, const OperatorParams& params, const ActionContext&) {
                auto edit = commit_edit(document, *index, params, property);
                return edit && edit->refusal.empty() ? std::move(edit->change) : Change();
            };
        };
        const auto poll = [index, text](std::string_view property) {
            return [index, property, text](const Document& document, const OperatorParams& params,
                    const ActionContext&) {
                return status_of(commit_edit(document, *index, params, property), text);
            };
        };
        add({animated_transform_operator, text("Set Transform at Time"), category},
            "Sets an object's transform as shown at a time, keying the animated components that change and storing "
            "the others.",
            {parameter("object", "The object to change.", ParameterType::String, true),
                parameter("transform", "The whole transform to show at the time, relative to the parent.",
                    ParameterType::Transform, true),
                parameter("time", "The sequence time the transform is shown at.", ParameterType::Time, true),
                parameter("gesture", "A drag's number, so the commits that share it merge into one undo step.",
                    ParameterType::Integer)},
            commit(object_transform_property), poll(object_transform_property), transform_merge_key);
        add({animated_color_operator, text("Set Color at Time"), category},
            "Sets an object's color as shown at a time, keying the animated channels that change and storing the "
            "others.",
            {parameter("object", "The object to change.", ParameterType::String, true),
                parameter("color", "The whole color to show at the time.", ParameterType::Color, true),
                parameter("time", "The sequence time the color is shown at.", ParameterType::Time, true)},
            commit(object_color_property), poll(object_color_property));
    } catch (...) {
        for (const auto& id : added) operators.remove(id);
        throw;
    }
    return added;
}

}
