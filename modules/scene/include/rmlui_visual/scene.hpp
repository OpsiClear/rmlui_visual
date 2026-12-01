#pragma once

#include <rmlui_visual/module.hpp>

#include <cstddef>
#include <optional>
#include <string_view>

namespace rmlui_visual {

inline constexpr auto cube_object_type = "cube";
inline constexpr auto object_name_property = "name";            // std::string
inline constexpr auto object_transform_property = "transform";  // Transform
inline constexpr auto add_object_operator = "object.add";
inline constexpr auto delete_object_operator = "object.delete";
inline constexpr auto set_transform_operator = "object.set_transform";
inline constexpr auto rename_object_operator = "object.rename";
inline constexpr auto set_parent_operator = "object.set_parent";
inline constexpr auto clear_parent_operator = "object.clear_parent";
inline constexpr auto select_all_action = "selection.all";
inline constexpr auto clear_selection_action = "selection.clear";
inline constexpr auto selection_count_key = "scene.selectionCount";   // double

// Registers the object operators, each with a declared schema. Transforms are relative to the parent, and moving
// an object keeps its transform, so it moves with its new parent. An operator finds its object in the "object"
// parameter. Without one, object.set_transform and object.rename use ActionContext::item, and object.delete and
// object.clear_parent use the selection, unless the item is outside the selection, which then acts alone.
//   object.add            Creates cube-N, with the smallest unused N >= 1, named "Cube N", with an identity
//                         transform. A "name" parameter overrides the name.
//   object.delete         Removes each object whose ancestor is not also a target, with its descendants, in one
//                         change. Disabled with "Select an object to delete." without a target.
//   object.set_transform  Parameters "object", "transform" (Transform) and an optional "gesture" (int64).
//                         Disabled without a transform. Commits that share a gesture merge into one undo step.
//   object.rename         Parameters "object" and "name". The name is trimmed; an empty one changes nothing.
//   object.set_parent     Moves "object" to the end of the children of "parent". Without parameters it moves the
//                         selected objects other than the primary under the primary, in document order, skipping
//                         those that already are its descendants. Disabled with "Select the children, then the
//                         parent last." without a child or a parent, and with "An object cannot become a child of
//                         its own descendant." for a cycle.
//   object.clear_parent   Moves each target that has a parent to the end of the roots. Disabled with "Select an
//                         object that has a parent." when none has one.
// A transform, name or position equal to the stored one changes nothing, so it adds no undo step and keeps the
// redo steps. The selection drops the objects that stop existing.
// With ModuleContext::actions it also registers two view-state actions, which add no undo step:
//   selection.all         Select All: every object in pre-order, with the last as the primary.
//   selection.clear       Clear Selection, enabled when scene.selectionCount > 0 if ModuleContext::keys is lent.
// With ModuleContext::keys, tick() publishes the selection's size as scene.selectionCount. Built-in titles,
// categories and disabled reasons go through ModuleContext::translate. A throwing attach() registers nothing.
class SceneModule final : public Module {
    ModuleContext* context_ = nullptr;
    std::size_t subscription_ = 0;
    std::optional<std::size_t> published_count_;

public:
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
};

}
