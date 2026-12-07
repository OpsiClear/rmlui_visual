#pragma once

#include <rmlui_visual/module.hpp>
#include <rmlui_visual/scene_model.hpp>

#include <string_view>

namespace rmlui_visual {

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
    SceneController controller_;

public:
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
};

} // namespace rmlui_visual
