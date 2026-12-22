#include <rmlui_visual/scene_types.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/scene_types_data.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

namespace rmlui_visual {
namespace {

// Registered text stays English without a host translation; whatever shows it localizes it.
std::string registered(const Translate* translate, std::string_view english) {
    return translate && *translate ? (*translate)(english) : std::string(english);
}

bool matches_parameter_type(ParameterType type, const DocumentValue& value) {
    switch (type) {
    case ParameterType::Bool: return std::holds_alternative<bool>(value);
    case ParameterType::Integer: return std::holds_alternative<std::int64_t>(value);
    case ParameterType::Real: return std::holds_alternative<double>(value);
    case ParameterType::String: return std::holds_alternative<std::string>(value);
    case ParameterType::Vec3: return std::holds_alternative<Vec3>(value);
    case ParameterType::Transform: return std::holds_alternative<Transform>(value);
    case ParameterType::Color: return std::holds_alternative<DocumentColor>(value);
    case ParameterType::Ref: return std::holds_alternative<Ref>(value);
    case ParameterType::Time: return std::holds_alternative<Time>(value);
    case ParameterType::Blob: return std::holds_alternative<Blob>(value);
    }
    return false;
}

std::optional<DocumentValue> coerce_parameter_value(ParameterType type, const DocumentValue& value) {
    if (matches_parameter_type(type, value)) return value;
    if (type == ParameterType::Real) {
        if (const auto* integer = std::get_if<std::int64_t>(&value))
            return static_cast<double>(*integer);
    }
    return std::nullopt;
}

bool is_finite_value(const DocumentValue& value) {
    if (const auto* d = std::get_if<double>(&value)) return std::isfinite(*d);
    if (const auto* v = std::get_if<Vec3>(&value))
        return std::isfinite(v->x) && std::isfinite(v->y) && std::isfinite(v->z);
    if (const auto* t = std::get_if<Transform>(&value))
        return std::isfinite(t->translation.x) && std::isfinite(t->translation.y) && std::isfinite(t->translation.z) &&
            std::isfinite(t->rotation_degrees.x) && std::isfinite(t->rotation_degrees.y) && std::isfinite(t->rotation_degrees.z) &&
            std::isfinite(t->scale.x) && std::isfinite(t->scale.y) && std::isfinite(t->scale.z);
    if (const auto* c = std::get_if<DocumentColor>(&value))
        return std::isfinite(c->r) && std::isfinite(c->g) && std::isfinite(c->b) && std::isfinite(c->a);
    return true;
}

std::size_t depth_of(const Document& document, std::string_view id) {
    std::size_t depth = 1;
    for (auto at = document.parent(id); !at.empty(); at = document.parent(at)) ++depth;
    return depth;
}

const ScenePropertySpec* find_prop(const SceneTypeSchema& schema, std::string_view name) {
    for (const auto& item : schema.properties) {
        if (item.name == name) return &item;
    }
    return nullptr;
}

ActionStatus disabled_status(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

const std::string* find_string(const OperatorParams& params, std::string_view key) {
    const auto it = params.find(key);
    return it == params.end() ? nullptr : std::get_if<std::string>(&it->second);
}

struct AddObjectPlan {
    std::string id, type, parent, refusal;
    Properties properties;
};

AddObjectPlan plan_add_object(const Document& document, const OperatorParams& params, const ObjectTypes* types) {
    AddObjectPlan plan;
    const auto* type = find_string(params, "type");
    if (!type || type->empty()) {
        plan.refusal = message("Specify an object type.");
        return plan;
    }
    const auto* schema = find_scene_type_schema(*type);
    if (!schema) {
        plan.refusal = message("Unknown scene object type.");
        return plan;
    }
    plan.type = *type;

    if (const auto* given_id = find_string(params, "id"); given_id && !given_id->empty()) {
        if (document.contains(*given_id)) {
            plan.refusal = message("The object already exists.");
            return plan;
        }
        plan.id = *given_id;
    } else {
        std::size_t n = 1;
        while (document.contains(plan.type + "-" + std::to_string(n))) ++n;
        plan.id = plan.type + "-" + std::to_string(n);
    }

    if (const auto* parent = find_string(params, "parent"); parent && !parent->empty()) {
        if (!document.contains(*parent)) {
            plan.refusal = message("The parent does not exist.");
            return plan;
        }
        if (depth_of(document, *parent) >= document_max_depth) {
            plan.refusal = message("Hierarchy too deep.");
            return plan;
        }
        if (schema->spatial) {
            if (types && !types->spatial(document.type(*parent))) {
                plan.refusal = message("Only scene objects can be parents.");
                return plan;
            }
        } else {
            const auto* parent_schema = find_scene_type_schema(document.type(*parent));
            if (!parent_schema || parent_schema->category != SceneTypeCategory::Gui) {
                plan.refusal = message("GUI controls can only be parented under GUI containers.");
                return plan;
            }
        }
        plan.parent = *parent;
    }

    for (const auto& [key, val] : params) {
        if (key == "type" || key == "id" || key == "parent") continue;
        const auto* spec = find_prop(*schema, key);
        if (!spec) {
            plan.refusal = "Unknown property for type: " + key + ".";
            return plan;
        }
        const auto coerced = coerce_parameter_value(spec->type, val);
        if (!coerced || !is_finite_value(*coerced)) {
            plan.refusal = "Invalid value type for property: " + key + ".";
            return plan;
        }
        plan.properties.emplace(key, *coerced);
    }

    for (const auto& spec : schema->properties) {
        if (plan.properties.count(spec.name)) continue;
        if (spec.required) {
            plan.refusal = "The property " + spec.name + " is required.";
            return plan;
        }
        if (spec.default_value) plan.properties.emplace(spec.name, *spec.default_value);
    }
    return plan;
}

std::string validate_set_property(const Document& document, const OperatorParams& params, DocumentValue* out_value) {
    const auto* object = find_string(params, "object");
    const auto* property = find_string(params, "property");
    const auto val_it = params.find("value");
    if (!object || object->empty() || !document.contains(*object)) return message("The object does not exist.");
    if (!property || property->empty()) return message("Specify a property name.");
    if (val_it == params.end()) return message("Specify a property value.");
    if (const auto* schema = find_scene_type_schema(document.type(*object))) {
        if (const auto* spec = find_prop(*schema, *property)) {
            const auto coerced = coerce_parameter_value(spec->type, val_it->second);
            if (!coerced || !is_finite_value(*coerced)) return "Invalid value type for property: " + *property + ".";
            if (out_value) *out_value = *coerced;
            return {};
        }
    }
    if (!is_finite_value(val_it->second)) return "Enter finite numbers for property: " + *property + ".";
    if (out_value) *out_value = val_it->second;
    return {};
}

} // namespace

std::string_view scene_type_category_name(SceneTypeCategory category) {
    switch (category) {
    case SceneTypeCategory::Geometry: return "geometry";
    case SceneTypeCategory::Primitive: return "primitive";
    case SceneTypeCategory::Helper: return "helper";
    case SceneTypeCategory::Camera: return "camera";
    case SceneTypeCategory::Light: return "light";
    case SceneTypeCategory::Gui: return "gui";
    }
    return "primitive";
}

std::string_view parameter_type_name(ParameterType type) {
    switch (type) {
    case ParameterType::Bool: return "bool";
    case ParameterType::Integer: return "int";
    case ParameterType::Real: return "real";
    case ParameterType::String: return "string";
    case ParameterType::Vec3: return "vec3";
    case ParameterType::Transform: return "transform";
    case ParameterType::Color: return "color";
    case ParameterType::Ref: return "ref";
    case ParameterType::Time: return "time";
    case ParameterType::Blob: return "blob";
    }
    return "string";
}

const std::vector<SceneTypeSchema>& canonical_scene_types() {
    static const std::vector<SceneTypeSchema> schemas = detail::build_generated_canonical_schemas();
    return schemas;
}

const SceneTypeSchema* find_scene_type_schema(std::string_view type_id) {
    const auto& all = canonical_scene_types();
    for (const auto& schema : all) {
        if (schema.id == type_id) return &schema;
    }
    return nullptr;
}

std::vector<std::string> register_canonical_scene_types(ObjectTypes& types, const Translate* translate) {
    std::vector<std::string> added;
    try {
        for (const auto& schema : canonical_scene_types()) {
            if (types.find(schema.id)) continue;
            types.add(schema.id, {registered(translate, schema.label), schema.outliner, schema.spatial});
            added.push_back(schema.id);
        }
    } catch (...) {
        for (const auto& id : added) types.remove(id);
        throw;
    }
    return added;
}

std::vector<std::string> register_scene_type_operators(OperatorRegistry& operators, const ObjectTypes* types,
        const Translate* translate) {
    const auto category = registered(translate, message("Scene"));
    std::vector<std::string> added;
    try {
        operators.add({scene_add_object_operator, registered(translate, message("Add Scene Object")), category},
            [types](const Document& doc, const OperatorParams& params, const ActionContext&) {
                auto plan = plan_add_object(doc, params, types);
                if (!plan.refusal.empty()) return Change();
                Change change;
                if (plan.parent.empty()) change.create(plan.id, plan.type, std::move(plan.properties));
                else change.create_child(plan.parent, plan.id, plan.type, std::move(plan.properties));
                return change;
            },
            [types, translate](const Document& doc, const OperatorParams& params, const ActionContext&) {
                const auto plan = plan_add_object(doc, params, types);
                return plan.refusal.empty() ? ActionStatus() : disabled_status(registered(translate, plan.refusal));
            });
        added.push_back(scene_add_object_operator);

        operators.add({scene_set_property_operator, registered(translate, message("Set Scene Property")), category},
            [](const Document& doc, const OperatorParams& params, const ActionContext&) {
                DocumentValue value = false;
                if (!validate_set_property(doc, params, &value).empty()) return Change();
                const auto& object = *find_string(params, "object");
                const auto& property = *find_string(params, "property");
                return Change().set(object, property, std::move(value));
            },
            [translate](const Document& doc, const OperatorParams& params, const ActionContext&) {
                const auto refusal = validate_set_property(doc, params, nullptr);
                return refusal.empty() ? ActionStatus() : disabled_status(registered(translate, refusal));
            });
        added.push_back(scene_set_property_operator);

        OperatorParameter object_param;
        object_param.name = "object";
        object_param.description = "The object whose visibility to update.";
        object_param.type = ParameterType::String;
        object_param.required = false;
        OperatorParameter visible_param;
        visible_param.name = "visible";
        visible_param.description = "Whether the object is visible.";
        visible_param.type = ParameterType::Bool;
        visible_param.required = true;
        operators.add(
            OperatorDefinition({scene_set_visible_operator, registered(translate, message("Set Visibility")), category},
                "Sets the visibility flag on a scene or GUI object.", {object_param, visible_param}),
            [](const Document& doc, const OperatorParams& params, const ActionContext& run) {
                const auto* object = find_string(params, "object");
                const std::string target = object ? *object : run.item;
                const auto vis_it = params.find("visible");
                if (target.empty() || !doc.contains(target) || vis_it == params.end()) return Change();
                const auto* vis = std::get_if<bool>(&vis_it->second);
                if (!vis) return Change();
                return Change().set(target, object_visible_property, *vis);
            },
            [translate](const Document& doc, const OperatorParams& params, const ActionContext& run) {
                const auto* object = find_string(params, "object");
                const std::string target = object ? *object : run.item;
                return !target.empty() && doc.contains(target) ? ActionStatus() :
                    disabled_status(registered(translate, message("Select an object.")));
            });
        added.push_back(scene_set_visible_operator);
    } catch (...) {
        for (const auto& id : added) operators.remove(id);
        throw;
    }
    return added;
}

} // namespace rmlui_visual
