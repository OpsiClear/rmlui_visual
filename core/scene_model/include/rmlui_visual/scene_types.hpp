#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/scene_model.hpp>
#include <rmlui_visual/translate.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto object_visible_property = "visible";

// Canonical object type IDs for scene nodes, cameras, lights, helpers, and typed GUI controls.
inline constexpr auto box_object_type = "box";
inline constexpr auto icosphere_object_type = "icosphere";
inline constexpr auto cylinder_object_type = "cylinder";
inline constexpr auto mesh_object_type = "mesh";
inline constexpr auto glb_object_type = "glb";
inline constexpr auto point_cloud_object_type = "point_cloud";
inline constexpr auto gaussian_splats_object_type = "gaussian_splats";
inline constexpr auto line_segments_object_type = "line_segments";
inline constexpr auto spline_catmull_rom_type = "spline_catmull_rom";
inline constexpr auto spline_cubic_bezier_type = "spline_cubic_bezier";
inline constexpr auto group_object_type = "group";
inline constexpr auto frame_object_type = "frame";
inline constexpr auto grid_object_type = "grid";
inline constexpr auto image_object_type = "image";
inline constexpr auto label_object_type = "label";
inline constexpr auto camera_frustum_type = "camera_frustum";
inline constexpr auto light_directional_type = "light_directional";
inline constexpr auto light_ambient_type = "light_ambient";
inline constexpr auto light_hemisphere_type = "light_hemisphere";
inline constexpr auto light_point_type = "light_point";
inline constexpr auto light_spot_type = "light_spot";
inline constexpr auto gui_folder_type = "gui_folder";
inline constexpr auto gui_button_type = "gui_button";
inline constexpr auto gui_checkbox_type = "gui_checkbox";
inline constexpr auto gui_number_type = "gui_number";
inline constexpr auto gui_slider_type = "gui_slider";
inline constexpr auto gui_vector3_type = "gui_vector3";
inline constexpr auto gui_text_type = "gui_text";
inline constexpr auto gui_dropdown_type = "gui_dropdown";
inline constexpr auto gui_color_type = "gui_color";
inline constexpr auto gui_markdown_type = "gui_markdown";
inline constexpr auto scene_environment_type = "scene_environment";
inline constexpr auto scene_fog_type = "scene_fog";
inline constexpr auto viewport_post_fx_type = "viewport_post_fx";
inline constexpr auto scene_camera_type = "scene_camera";
inline constexpr auto gui_plot_type = "gui_plot";
inline constexpr auto gui_image_type = "gui_image";
inline constexpr auto gui_range_slider_type = "gui_range_slider";
inline constexpr auto gui_scatter_type = "gui_scatter";
inline constexpr auto gui_channel_list_type = "gui_channel_list";
inline constexpr auto gui_file_picker_type = "gui_file_picker";

inline constexpr auto scene_add_object_operator = "scene.add_object";
inline constexpr auto scene_set_property_operator = "scene.set_property";
inline constexpr auto scene_set_visible_operator = "scene.set_visible";

enum class SceneTypeCategory { Geometry, Primitive, Helper, Camera, Light, Gui };

struct ScenePropertySpec {
    std::string name;
    ParameterType type = ParameterType::String;
    bool required = false;
    std::optional<DocumentValue> default_value;
    std::string description;
};

struct SceneTypeSchema {
    std::string id;
    std::string label;
    SceneTypeCategory category = SceneTypeCategory::Primitive;
    bool outliner = true;
    bool spatial = true;
    std::vector<ScenePropertySpec> properties;
};

std::string_view scene_type_category_name(SceneTypeCategory category);
std::string_view parameter_type_name(ParameterType type);

// Returns the immutable list of canonical object schemas shared across C++, Web, and Python frontends.
const std::vector<SceneTypeSchema>& canonical_scene_types();
const SceneTypeSchema* find_scene_type_schema(std::string_view type_id);

// Registers canonical scene and GUI types not yet present in `types` and returns the added type IDs.
std::vector<std::string> register_canonical_scene_types(ObjectTypes& types, const Translate* translate = nullptr);

// Registers scene.add_object, scene.set_property, and scene.set_visible on `operators` and returns their IDs.
std::vector<std::string> register_scene_type_operators(OperatorRegistry& operators,
    const ObjectTypes* types = nullptr, const Translate* translate = nullptr);

} // namespace rmlui_visual
