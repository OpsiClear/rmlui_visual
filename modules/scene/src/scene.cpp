#include <rmlui_visual/scene.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>

namespace rmlui_visual {

namespace {

constexpr auto category = "Object";

std::string target_of(const OperatorParams& params, const ActionContext& context) {
    const auto found = params.find("object");
    if (found != params.end()) {
        if (const auto* object = std::get_if<std::string>(&found->second)) return *object;
    }
    return context.item;
}

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

Change add_cube(const Document& document, const OperatorParams& params, const ActionContext&) {
    std::size_t number = 1;
    while (document.contains("cube-" + std::to_string(number))) ++number;
    std::string name = "Cube " + std::to_string(number);
    const auto found = params.find("name");
    if (found != params.end()) {
        if (const auto* given = std::get_if<std::string>(&found->second)) name = *given;
    }
    Change change;
    change.create("cube-" + std::to_string(number), cube_object_type,
        {{object_name_property, name}, {object_transform_property, Transform{}}});
    return change;
}

Change delete_object(const Document& document, const OperatorParams& params, const ActionContext& context) {
    Change change;
    const auto object = target_of(params, context);
    if (document.contains(object)) change.remove(object);
    return change;
}

ActionStatus target_status(const Document& document, const OperatorParams& params, const ActionContext& context,
    const char* reason) {
    ActionStatus status;
    if (!document.contains(target_of(params, context))) {
        status.enabled = false;
        status.disabled_reason = reason;
    }
    return status;
}

ActionStatus delete_status(const Document& document, const OperatorParams& params, const ActionContext& context) {
    return target_status(document, params, context, "Select an object to delete.");
}

ActionStatus object_status(const Document& document, const OperatorParams& params, const ActionContext& context) {
    return target_status(document, params, context, "Select an object.");
}

const Transform* transform_of(const OperatorParams& params) {
    const auto found = params.find("transform");
    return found == params.end() ? nullptr : std::get_if<Transform>(&found->second);
}

// A palette or menu has no transform to pass, so only a run with one is enabled.
ActionStatus transform_status(const Document& document, const OperatorParams& params, const ActionContext& context) {
    if (transform_of(params)) return object_status(document, params, context);
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = "Set Transform needs a transform.";
    return status;
}

// An unchanged value gives an empty change, which adds no undo step and keeps the redo steps.
Change set_transform(const Document& document, const OperatorParams& params, const ActionContext& context) {
    Change change;
    const auto object = target_of(params, context);
    const auto* transform = transform_of(params);
    if (!transform || !document.contains(object)) return change;
    const auto* stored = document.get(object, object_transform_property);
    const auto* current = stored ? std::get_if<Transform>(stored) : nullptr;
    if (!current || *current != *transform) change.set(object, object_transform_property, *transform);
    return change;
}

std::string set_transform_merge_key(const OperatorParams& params, const ActionContext& context) {
    const auto found = params.find("gesture");
    if (found == params.end()) return {};
    const auto* gesture = std::get_if<std::int64_t>(&found->second);
    if (!gesture) return {};
    return std::string(set_transform_operator) + ":" + target_of(params, context) + ":" + std::to_string(*gesture);
}

Change rename_object(const Document& document, const OperatorParams& params, const ActionContext& context) {
    Change change;
    const auto object = target_of(params, context);
    const auto found = params.find("name");
    if (found == params.end() || !document.contains(object)) return change;
    const auto* given = std::get_if<std::string>(&found->second);
    if (!given) return change;
    const auto name = trimmed(*given);
    const auto* stored = document.get(object, object_name_property);
    const auto* current = stored ? std::get_if<std::string>(stored) : nullptr;
    if (!name.empty() && (!current || *current != name)) change.set(object, object_name_property, name);
    return change;
}

}

std::string_view SceneModule::id() const { return "scene"; }

void SceneModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: scene");
    auto& operators = context.operators;
    operators.add({add_object_operator, "Add Cube", category, "", "", {{"palette", 1, 0}}}, add_cube);
    operators.add({delete_object_operator, "Delete Object", category, "", "", {{"palette", 1, 1}}}, delete_object,
        delete_status);
    operators.add({set_transform_operator, "Set Transform", category}, set_transform, transform_status,
        set_transform_merge_key);
    operators.add({rename_object_operator, "Rename Object", category}, rename_object, object_status);
    subscription_ = context.document.subscribe([&context](const DocumentChange&) {
        if (!context.selection.object.empty() && !context.document.contains(context.selection.object))
            context.selection.object.clear();
    });
    context_ = &context;
}

void SceneModule::detach(ModuleContext& context) {
    if (!context_) return;
    context.document.unsubscribe(subscription_);
    for (const auto id : {add_object_operator, delete_object_operator, set_transform_operator,
             rename_object_operator})
        context.operators.remove(id);
    context_ = nullptr;
}

}
