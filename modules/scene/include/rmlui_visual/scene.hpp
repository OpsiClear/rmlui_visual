#pragma once

#include <rmlui_visual/module.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace rmlui_visual {

inline constexpr auto cube_object_type = "cube";
inline constexpr auto object_name_property = "name";            // std::string
inline constexpr auto object_transform_property = "transform";  // Transform
inline constexpr auto object_color_property = "color";          // DocumentColor
inline constexpr auto add_object_operator = "object.add";
inline constexpr auto delete_object_operator = "object.delete";
inline constexpr auto set_transform_operator = "object.set_transform";
inline constexpr auto rename_object_operator = "object.rename";
inline constexpr auto set_parent_operator = "object.set_parent";
inline constexpr auto clear_parent_operator = "object.clear_parent";
inline constexpr auto set_color_operator = "object.set_color";
// The color object.add gives a new cube. A renderer draws an object without a color property in this color too.
inline constexpr DocumentColor default_object_color{0.78, 0.78, 0.78, 1};
inline constexpr auto select_all_action = "selection.all";
inline constexpr auto clear_selection_action = "selection.clear";
inline constexpr auto selection_count_key = "scene.selectionCount";   // double

// A 4x4 affine matrix in column-major order: element (row, column) is at index column * 4 + row, and elements 12,
// 13 and 14 hold the translation. It maps column vectors, so a world point is the matrix times a local one.
using Matrix4 = std::array<double, 16>;
inline constexpr Matrix4 identity_matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// The transform's matrix: it scales, then rotates about X, then Y, then Z (Rz * Ry * Rx), then translates.
Matrix4 transform_matrix(const Transform& transform);
// The product a * b, which applies b first.
Matrix4 matrix_product(const Matrix4& a, const Matrix4& b);
// Transforms are relative to the parent, so an object's world matrix is its parent's world matrix times its own
// transform's matrix, with each transform as the view shows it. An object without a transform property counts as
// the identity, as does an unknown ID.
Matrix4 object_world_matrix(const EvaluatedView& view, std::string_view object);
// The world matrix of the object's parent: the identity for a root or an unknown ID.
Matrix4 parent_world_matrix(const EvaluatedView& view, std::string_view object);

// World matrices cached until the view's revision changes, each computed once from its parent's. A time change
// advances the revision as a document change does, so neither leaves a stale matrix. It is bound to one view for life,
// which must outlive it, so a consumer builds a new one when the context's view changes.
class WorldMatrices {
    const EvaluatedView& view_;
    mutable std::uint64_t revision_ = 0;
    mutable std::unordered_map<std::string, Matrix4> cache_;

public:
    explicit WorldMatrices(const EvaluatedView& view);
    // The identity for an unknown ID. Valid until the view's revision changes.
    const Matrix4& world(std::string_view object) const;
    Matrix4 parent_world(std::string_view object) const;
};

// Registers the object operators, each with a declared schema. Transforms are relative to the parent, and moving
// an object keeps its transform, so it moves with its new parent. An operator finds its object in the "object"
// parameter. Without one, object.set_transform and object.rename use ActionContext::item, and object.delete,
// object.clear_parent and object.set_color use the selection, unless the item is outside the selection, which then
// acts alone.
// An "object" or "parent" parameter that names a missing object is refused with "The object does not exist." or
// "The parent does not exist."
// One rule covers every operator and gesture that moves or removes several objects: an object whose ancestor is
// also acted on is carried by that ancestor and left alone. Delete, Set Parent, Clear Parent and the viewport's
// Ctrl+drag follow it. Set Color does not, because a child does not inherit its parent's color.
// An object whose type ModuleContext::types registers non-spatial has no transform, color or parent in the scene.
// Acting on the selection or the context item, Set Transform, Set Color, Set Parent and Clear Parent skip it, and the
// carry rule counts the spatial objects only, so a selected non-spatial ancestor carries none of its descendants. An
// "object" parameter naming one is refused with "The object has no transform." (Set Transform), "The object has no
// color." (Set Color) or "Only scene objects can be parented." (Set Parent and Clear Parent). Set Parent refuses a
// selection whose every child is non-spatial with "Only scene objects can be parented." too, and a non-spatial parent,
// given or the primary, with "Only scene objects can be parents.", which it asks before whether the Outliner hides the
// parent. Delete and Rename act on every type.
//   object.add            Creates cube-N, with the smallest unused N >= 1, named "Cube N", with an identity
//                         transform and default_object_color. A "name" parameter overrides the name.
//   object.delete         Removes the targets with their descendants and, through remove_with_referrers(), every
//                         object that refers to a removed one, in one change. Disabled with "Select an object to
//                         delete." without a target.
//   object.set_transform  Parameters "object", "transform" (Transform) and an optional "gesture" (int64).
//                         Disabled without a transform, and with "A transform must hold finite numbers." for a
//                         transform holding NaN or an infinity, and with "Select an object." when the target is
//                         missing or non-spatial. Commits that share a gesture merge into one undo step.
//   object.rename         Parameters "object" and "name". The name is trimmed; an empty one changes nothing.
//   object.set_parent     Moves "object" to the end of the children of "parent", or of the selection's primary
//                         without one ("Set Parent needs a parent." when that is missing or the object itself).
//                         Without parameters it moves the selected objects other than the primary under the
//                         primary, in document order, skipping those that already are its descendants. Disabled
//                         with "Select the children, then the parent last." without a child or a parent, with "Only
//                         scene objects can be parented." when every selected child is non-spatial, with "An
//                         object cannot become a child of its own descendant." for a cycle, with "The objects
//                         are already under the parent." when the run would change nothing, with "An object
//                         cannot go under a parent that the Outliner hides." when ModuleContext::types hides the
//                         parent's type or an ancestor's, and with "The hierarchy cannot be deeper than 256
//                         levels." (document_max_depth) when a moved object or one of its descendants would land
//                         deeper than the cap.
//   object.clear_parent   Moves each spatial target that has a parent to the end of the roots. Disabled with "Select
//                         an object that has a parent." when none has one, and with "Only scene objects can be
//                         parented." for a non-spatial "object".
//   object.set_color      Parameters "object" and "color" (DocumentColor). Colors every target in one change.
//                         Disabled with "A color must hold finite numbers." for a channel that is NaN or an infinity
//                         and with "Select an object." without a spatial target. The registry refuses a run without a
//                         color.
// Rename Object and Set Color are on the palette, where a host's prompt asks for the name or the color.
// A transform, name or color equal to the stored one changes nothing, so it adds no undo step and keeps the redo steps.
// The selection drops the objects that stop existing.
// With ModuleContext::actions it also registers two view-state actions, which add no undo step:
//   selection.all         Select All: every object that shown_objects() lists for ModuleContext::types, in
//                         pre-order, with the last as the primary.
//   selection.clear       Clear Selection, enabled when scene.selectionCount > 0 if ModuleContext::keys is lent.
// With ModuleContext::keys, tick() publishes the selection's size as scene.selectionCount. Built-in titles,
// categories and disabled reasons go through ModuleContext::translate. With ModuleContext::types it registers the
// shown type "cube", labelled "Cube", and detach() removes it; attach() throws std::invalid_argument when the type is
// taken. A throwing attach() registers nothing.
class SceneModule final : public Module {
    ModuleContext* context_ = nullptr;
    // The registry that attach() added the cube type to, or null.
    ObjectTypes* types_ = nullptr;
    std::size_t subscription_ = 0;
    std::optional<std::size_t> published_count_;

public:
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
};

}
