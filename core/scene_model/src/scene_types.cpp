#include <rmlui_visual/scene_types.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

namespace rmlui_visual {
namespace {

std::string translated(const Translate* translate, std::string_view english) {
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

ScenePropertySpec prop(std::string name, ParameterType type, bool required, std::optional<DocumentValue> def,
        std::string desc) {
    return {std::move(name), type, required, std::move(def), std::move(desc)};
}

std::vector<ScenePropertySpec> base_spatial_props(bool with_color = true) {
    std::vector<ScenePropertySpec> props;
    props.push_back(prop(object_name_property, ParameterType::String, false, std::nullopt, "Display name."));
    props.push_back(prop(object_transform_property, ParameterType::Transform, false, Transform{},
        "Local transform relative to parent."));
    props.push_back(prop(object_visible_property, ParameterType::Bool, false, true,
        "Whether the object is visible."));
    if (with_color) {
        props.push_back(prop(object_color_property, ParameterType::Color, false, default_object_color,
            "Base RGBA color."));
    }
    return props;
}

std::vector<ScenePropertySpec> material_props(std::vector<ScenePropertySpec> props) {
    props.push_back(prop("wireframe", ParameterType::Bool, false, false, "Render wireframe triangles."));
    props.push_back(prop("flat_shading", ParameterType::Bool, false, false, "Use flat face shading."));
    props.push_back(prop("opacity", ParameterType::Real, false, 1.0, "Material opacity."));
    props.push_back(prop("cast_shadow", ParameterType::Bool, false, true, "Cast shadows onto other geometry."));
    props.push_back(prop("receive_shadow", ParameterType::Bool, false, true, "Receive shadows from lights."));
    return props;
}

std::vector<ScenePropertySpec> base_gui_props(std::string default_label) {
    return {
        prop("label", ParameterType::String, false, std::move(default_label), "Control label."),
        prop("hint", ParameterType::String, false, std::string(), "Optional tooltip text."),
        prop("order", ParameterType::Real, false, 0.0, "Display sort order."),
        prop("visible", ParameterType::Bool, false, true, "Control visibility."),
        prop("disabled", ParameterType::Bool, false, false, "Whether user edits are disabled."),
    };
}

std::vector<SceneTypeSchema> build_canonical_schemas() {
    std::vector<SceneTypeSchema> schemas;

    // Cube primitive (aligned with SceneController).
    schemas.push_back({cube_object_type, "Cube", SceneTypeCategory::Primitive, true, true, base_spatial_props()});

    // Box primitive.
    {
        auto p = material_props(base_spatial_props());
        p.push_back(prop("dimensions", ParameterType::Vec3, false, Vec3{1.0, 1.0, 1.0}, "Box X/Y/Z extents."));
        schemas.push_back({box_object_type, "Box", SceneTypeCategory::Primitive, true, true, std::move(p)});
    }

    // Icosphere primitive.
    {
        auto p = material_props(base_spatial_props());
        p.push_back(prop("radius", ParameterType::Real, false, 0.5, "Sphere radius."));
        p.push_back(prop("subdivisions", ParameterType::Integer, false, std::int64_t{2}, "Icosphere subdivisions."));
        schemas.push_back({icosphere_object_type, "Icosphere", SceneTypeCategory::Primitive, true, true, std::move(p)});
    }

    // Cylinder primitive.
    {
        auto p = material_props(base_spatial_props());
        p.push_back(prop("radius", ParameterType::Real, false, 0.5, "Cylinder radius."));
        p.push_back(prop("height", ParameterType::Real, false, 1.0, "Cylinder height."));
        p.push_back(prop("radial_segments", ParameterType::Integer, false, std::int64_t{24},
            "Number of radial segments."));
        schemas.push_back({cylinder_object_type, "Cylinder", SceneTypeCategory::Primitive, true, true, std::move(p)});
    }

    // Triangle mesh.
    {
        auto p = material_props(base_spatial_props());
        p.push_back(prop("vertices", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 vertex positions."));
        p.push_back(prop("faces", ParameterType::Blob, true, std::nullopt, "UInt32 Mx3 triangle indices."));
        p.push_back(prop("normals", ParameterType::Blob, false, std::nullopt, "Optional Float32 Nx3 normals."));
        p.push_back(prop("uvs", ParameterType::Blob, false, std::nullopt, "Optional Float32 Nx2 UV coordinates."));
        p.push_back(prop("colors", ParameterType::Blob, false, std::nullopt, "Optional vertex colors."));
        schemas.push_back({mesh_object_type, "Mesh", SceneTypeCategory::Geometry, true, true, std::move(p)});
    }

    // glTF / GLB asset.
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("data", ParameterType::Blob, true, std::nullopt, "Raw GLB binary payload."));
        p.push_back(prop("scale", ParameterType::Real, false, 1.0, "Uniform import scale."));
        schemas.push_back({glb_object_type, "GLB Asset", SceneTypeCategory::Geometry, true, true, std::move(p)});
    }

    // Point cloud.
    {
        auto p = base_spatial_props();
        p.push_back(prop("points", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 point positions."));
        p.push_back(prop("colors", ParameterType::Blob, false, std::nullopt, "UInt8 or Float32 per-point RGB."));
        p.push_back(prop("point_size", ParameterType::Real, false, 0.05, "World point size."));
        p.push_back(prop("point_shape", ParameterType::String, false, std::string("square"), "square, diamond, or circle."));
        schemas.push_back({point_cloud_object_type, "Point Cloud", SceneTypeCategory::Geometry, true, true,
            std::move(p)});
    }

    // 3D Gaussian splats.
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("centers", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 splat centers."));
        p.push_back(prop("rgbs", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 splat colors."));
        p.push_back(prop("opacities", ParameterType::Blob, true, std::nullopt, "Float32 Nx1 splat opacities."));
        p.push_back(prop("covariances", ParameterType::Blob, true, std::nullopt, "Float32 Nx6/Nx3x3 covariances."));
        schemas.push_back({gaussian_splats_object_type, "Gaussian Splats", SceneTypeCategory::Geometry, true, true,
            std::move(p)});
    }

    // Line segments.
    {
        auto p = base_spatial_props();
        p.push_back(prop("points", ParameterType::Blob, true, std::nullopt, "Float32 Nx2x3 segment endpoints."));
        p.push_back(prop("colors", ParameterType::Blob, false, std::nullopt, "Optional per-vertex colors."));
        p.push_back(prop("line_width", ParameterType::Real, false, 1.0, "Stroke width in pixels."));
        schemas.push_back({line_segments_object_type, "Line Segments", SceneTypeCategory::Geometry, true, true,
            std::move(p)});
    }

    // Catmull-Rom spline.
    {
        auto p = base_spatial_props();
        p.push_back(prop("points", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 control points."));
        p.push_back(prop("curve_type", ParameterType::String, false, std::string("centripetal"),
            "centripetal, chordal, or catmullrom."));
        p.push_back(prop("tension", ParameterType::Real, false, 0.5, "Spline tension."));
        p.push_back(prop("closed", ParameterType::Bool, false, false, "Whether the spline forms a loop."));
        p.push_back(prop("line_width", ParameterType::Real, false, 1.0, "Stroke width in pixels."));
        p.push_back(prop("segments", ParameterType::Integer, false, std::int64_t{64}, "Tessellated segment count."));
        schemas.push_back({spline_catmull_rom_type, "Catmull-Rom Spline", SceneTypeCategory::Geometry, true, true,
            std::move(p)});
    }

    // Cubic Bezier spline.
    {
        auto p = base_spatial_props();
        p.push_back(prop("points", ParameterType::Blob, true, std::nullopt, "Float32 Nx3 spline anchor points."));
        p.push_back(prop("control_points", ParameterType::Blob, true, std::nullopt,
            "Float32 Mx3 Bezier tangent control points."));
        p.push_back(prop("line_width", ParameterType::Real, false, 1.0, "Stroke width in pixels."));
        p.push_back(prop("segments", ParameterType::Integer, false, std::int64_t{64}, "Tessellated segment count."));
        schemas.push_back({spline_cubic_bezier_type, "Cubic Bezier Spline", SceneTypeCategory::Geometry, true, true,
            std::move(p)});
    }

    // Group & helpers.
    schemas.push_back({group_object_type, "Group", SceneTypeCategory::Helper, true, true, base_spatial_props(false)});
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("show_axes", ParameterType::Bool, false, true, "Display XYZ axes."));
        p.push_back(prop("axes_length", ParameterType::Real, false, 0.5, "Length of coordinate axes."));
        p.push_back(prop("axes_radius", ParameterType::Real, false, 0.025, "Radius of coordinate axes."));
        p.push_back(prop("origin_radius", ParameterType::Real, false, 0.05, "Origin sphere radius."));
        p.push_back(prop("origin_color", ParameterType::Color, false, DocumentColor{0.93, 0.87, 0.0, 1.0},
            "Origin sphere color."));
        schemas.push_back({frame_object_type, "Coordinate Frame", SceneTypeCategory::Helper, true, true, std::move(p)});
    }
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("width", ParameterType::Real, false, 10.0, "Grid width."));
        p.push_back(prop("height", ParameterType::Real, false, 10.0, "Grid height."));
        p.push_back(prop("plane", ParameterType::String, false, std::string("xy"), "Plane orientation: xy, xz, yz."));
        p.push_back(prop("cell_color", ParameterType::Color, false, DocumentColor{0.78, 0.78, 0.78, 1.0},
            "Minor cell line color."));
        p.push_back(prop("cell_thickness", ParameterType::Real, false, 1.0, "Minor line thickness."));
        p.push_back(prop("cell_size", ParameterType::Real, false, 0.5, "Minor cell size."));
        p.push_back(prop("section_color", ParameterType::Color, false, DocumentColor{0.55, 0.55, 0.55, 1.0},
            "Major section line color."));
        p.push_back(prop("section_thickness", ParameterType::Real, false, 1.0, "Major line thickness."));
        p.push_back(prop("section_size", ParameterType::Real, false, 1.0, "Major section size."));
        schemas.push_back({grid_object_type, "Grid", SceneTypeCategory::Helper, true, true, std::move(p)});
    }
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("data", ParameterType::Blob, true, std::nullopt, "Encoded image bytes."));
        p.push_back(prop("format", ParameterType::String, false, std::string("png"), "png or jpeg."));
        p.push_back(prop("render_width", ParameterType::Real, false, 1.0, "Quad width in world units."));
        p.push_back(prop("render_height", ParameterType::Real, false, 1.0, "Quad height in world units."));
        schemas.push_back({image_object_type, "Image", SceneTypeCategory::Helper, true, true, std::move(p)});
    }
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("text", ParameterType::String, true, std::nullopt, "Displayed annotation text."));
        p.push_back(prop("font_size_mode", ParameterType::String, false, std::string("screen"),
            "screen or scene."));
        p.push_back(prop("font_size_scene", ParameterType::Real, false, 0.25, "World text height."));
        p.push_back(prop("font_size_screen", ParameterType::Real, false, 14.0, "Screen font size."));
        p.push_back(prop("depth_test", ParameterType::Bool, false, true, "Depth-test label against scene geometry."));
        p.push_back(prop("anchor", ParameterType::String, false, std::string("center"), "Text anchor placement."));
        schemas.push_back({label_object_type, "Label", SceneTypeCategory::Helper, true, true, std::move(p)});
    }

    // Camera frustum.
    {
        auto p = base_spatial_props();
        p.push_back(prop("fov", ParameterType::Real, false, 1.04719755, "Vertical field of view in radians."));
        p.push_back(prop("aspect", ParameterType::Real, false, 1.77777778, "Aspect ratio width / height."));
        p.push_back(prop("scale", ParameterType::Real, false, 0.3, "Frustum display scale."));
        p.push_back(prop("line_width", ParameterType::Real, false, 2.0, "Frustum wire thickness."));
        p.push_back(prop("image", ParameterType::Blob, false, std::nullopt, "Optional frustum preview image."));
        p.push_back(prop("look_at", ParameterType::Ref, false, std::nullopt, "Optional target object reference."));
        schemas.push_back({camera_frustum_type, "Camera Frustum", SceneTypeCategory::Camera, true, true, std::move(p)});
    }

    // Lights.
    {
        auto p = base_spatial_props();
        p.push_back(prop("intensity", ParameterType::Real, false, 1.0, "Light intensity."));
        p.push_back(prop("cast_shadow", ParameterType::Bool, false, false, "Cast light shadows."));
        schemas.push_back({light_directional_type, "Directional Light", SceneTypeCategory::Light, true, true, p});
        schemas.push_back({light_ambient_type, "Ambient Light", SceneTypeCategory::Light, true, true,
            {prop(object_name_property, ParameterType::String, false, std::nullopt, "Display name."),
                prop(object_visible_property, ParameterType::Bool, false, true, "Visibility."),
                prop(object_color_property, ParameterType::Color, false, DocumentColor{1, 1, 1, 1}, "Light color."),
                prop("intensity", ParameterType::Real, false, 1.0, "Light intensity.")}});
    }
    {
        auto p = base_spatial_props(false);
        p.push_back(prop("sky_color", ParameterType::Color, false, DocumentColor{1, 1, 1, 1}, "Upper hemisphere color."));
        p.push_back(prop("ground_color", ParameterType::Color, false, DocumentColor{0.3, 0.3, 0.3, 1},
            "Lower hemisphere color."));
        p.push_back(prop("intensity", ParameterType::Real, false, 1.0, "Light intensity."));
        schemas.push_back({light_hemisphere_type, "Hemisphere Light", SceneTypeCategory::Light, true, true, std::move(p)});
    }
    {
        auto p = base_spatial_props();
        p.push_back(prop("intensity", ParameterType::Real, false, 1.0, "Light intensity."));
        p.push_back(prop("distance", ParameterType::Real, false, 0.0, "Maximum attenuation range."));
        p.push_back(prop("decay", ParameterType::Real, false, 2.0, "Physical attenuation exponent."));
        schemas.push_back({light_point_type, "Point Light", SceneTypeCategory::Light, true, true, std::move(p)});
    }
    {
        auto p = base_spatial_props();
        p.push_back(prop("intensity", ParameterType::Real, false, 1.0, "Light intensity."));
        p.push_back(prop("distance", ParameterType::Real, false, 0.0, "Maximum range."));
        p.push_back(prop("angle", ParameterType::Real, false, 1.04719755, "Spot cone half-angle in radians."));
        p.push_back(prop("penumbra", ParameterType::Real, false, 0.0, "Soft cone falloff."));
        p.push_back(prop("decay", ParameterType::Real, false, 2.0, "Distance decay."));
        schemas.push_back({light_spot_type, "Spot Light", SceneTypeCategory::Light, true, true, std::move(p)});
    }

    // Typed GUI controls (hidden from Outliner and non-spatial in 3D scene).
    {
        auto p = base_gui_props("Folder");
        p.push_back(prop("expand_by_default", ParameterType::Bool, false, true, "Expanded initially."));
        schemas.push_back({gui_folder_type, "GUI Folder", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    schemas.push_back({gui_button_type, "GUI Button", SceneTypeCategory::Gui, false, false, base_gui_props("Button")});
    {
        auto p = base_gui_props("Checkbox");
        p.push_back(prop("value", ParameterType::Bool, false, false, "Boolean control state."));
        schemas.push_back({gui_checkbox_type, "GUI Checkbox", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Number");
        p.push_back(prop("value", ParameterType::Real, false, 0.0, "Numeric value."));
        p.push_back(prop("min", ParameterType::Real, false, std::nullopt, "Optional minimum value."));
        p.push_back(prop("max", ParameterType::Real, false, std::nullopt, "Optional maximum value."));
        p.push_back(prop("step", ParameterType::Real, false, 0.1, "Increment step size."));
        schemas.push_back({gui_number_type, "GUI Number", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Slider");
        p.push_back(prop("value", ParameterType::Real, false, 0.5, "Slider value."));
        p.push_back(prop("min", ParameterType::Real, false, 0.0, "Minimum value."));
        p.push_back(prop("max", ParameterType::Real, false, 1.0, "Maximum value."));
        p.push_back(prop("step", ParameterType::Real, false, 0.01, "Slider step size."));
        schemas.push_back({gui_slider_type, "GUI Slider", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Vector3");
        p.push_back(prop("value", ParameterType::Vec3, false, Vec3{}, "3-component vector value."));
        p.push_back(prop("min", ParameterType::Vec3, false, std::nullopt, "Optional component minimums."));
        p.push_back(prop("max", ParameterType::Vec3, false, std::nullopt, "Optional component maximums."));
        p.push_back(prop("step", ParameterType::Real, false, 0.1, "Component step size."));
        schemas.push_back({gui_vector3_type, "GUI Vector3", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Text");
        p.push_back(prop("value", ParameterType::String, false, std::string(), "Text string value."));
        schemas.push_back({gui_text_type, "GUI Text", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Dropdown");
        p.push_back(prop("value", ParameterType::String, false, std::string(), "Selected option."));
        p.push_back(prop("options", ParameterType::String, false, std::string(), "Newline-separated options."));
        schemas.push_back({gui_dropdown_type, "GUI Dropdown", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Color");
        p.push_back(prop("value", ParameterType::Color, false, default_object_color, "RGBA color value."));
        schemas.push_back({gui_color_type, "GUI Color", SceneTypeCategory::Gui, false, false, std::move(p)});
    }
    {
        auto p = base_gui_props("Markdown");
        p.push_back(prop("content", ParameterType::String, false, std::string(), "Markdown content."));
        schemas.push_back({gui_markdown_type, "GUI Markdown", SceneTypeCategory::Gui, false, false, std::move(p)});
    }

    return schemas;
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
        plan.refusal = "Specify an object type.";
        return plan;
    }
    const auto* schema = find_scene_type_schema(*type);
    if (!schema) {
        plan.refusal = "Unknown scene object type.";
        return plan;
    }
    plan.type = *type;

    if (const auto* given_id = find_string(params, "id"); given_id && !given_id->empty()) {
        if (document.contains(*given_id)) {
            plan.refusal = "The object already exists.";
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
            plan.refusal = "The parent does not exist.";
            return plan;
        }
        if (schema->spatial) {
            if (types && !types->spatial(document.type(*parent))) {
                plan.refusal = "Only scene objects can be parents.";
                return plan;
            }
        } else {
            const auto* parent_schema = find_scene_type_schema(document.type(*parent));
            if (!parent_schema || parent_schema->category != SceneTypeCategory::Gui) {
                plan.refusal = "GUI controls can only be parented under GUI containers.";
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
        if (!coerced) {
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
    if (!object || object->empty() || !document.contains(*object)) return "The object does not exist.";
    if (!property || property->empty()) return "Specify a property name.";
    if (val_it == params.end()) return "Specify a property value.";
    if (const auto* schema = find_scene_type_schema(document.type(*object))) {
        if (const auto* spec = find_prop(*schema, *property)) {
            const auto coerced = coerce_parameter_value(spec->type, val_it->second);
            if (!coerced) return "Invalid value type for property: " + *property + ".";
            if (out_value) *out_value = *coerced;
            return {};
        }
    }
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
    static const std::vector<SceneTypeSchema> schemas = build_canonical_schemas();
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
            types.add(schema.id, {translated(translate, schema.label), schema.outliner, schema.spatial});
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
    const auto category = translated(translate, "Scene");
    std::vector<std::string> added;
    try {
        operators.add({scene_add_object_operator, translated(translate, "Add Scene Object"), category},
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
                return plan.refusal.empty() ? ActionStatus() : disabled_status(translated(translate, plan.refusal));
            });
        added.push_back(scene_add_object_operator);

        operators.add({scene_set_property_operator, translated(translate, "Set Scene Property"), category},
            [](const Document& doc, const OperatorParams& params, const ActionContext&) {
                DocumentValue value = false;
                if (!validate_set_property(doc, params, &value).empty()) return Change();
                const auto& object = *find_string(params, "object");
                const auto& property = *find_string(params, "property");
                return Change().set(object, property, std::move(value));
            },
            [translate](const Document& doc, const OperatorParams& params, const ActionContext&) {
                const auto refusal = validate_set_property(doc, params, nullptr);
                return refusal.empty() ? ActionStatus() : disabled_status(translated(translate, refusal));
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
            OperatorDefinition({scene_set_visible_operator, translated(translate, "Set Visibility"), category},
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
                    disabled_status(translated(translate, "Select an object."));
            });
        added.push_back(scene_set_visible_operator);
    } catch (...) {
        for (const auto& id : added) operators.remove(id);
        throw;
    }
    return added;
}

} // namespace rmlui_visual
