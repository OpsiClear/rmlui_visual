#pragma once

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/translate.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto outliner_view = "inspector.outliner";
inline constexpr auto properties_view = "inspector.properties";

// One row per object whose type and every ancestor's type are shown (shown_objects()), in the document's pre-order,
// titled with its name, detailed with its type and naming its parent, ready for CollectionTree::replace(). Null types
// list every object. A hidden type cuts its whole subtree, so the parent of a row always has a row. Names are not
// animatable, so the rows read the stored names and ignore the time.
std::vector<CollectionRow> outliner_rows(const Document& document, const ObjectTypes* types = nullptr);
// The Outliner as the tree projects it: a multi-select tree labelled "Outliner" whose rows start expanded and whose
// collapsed rows hide their descendants. An empty tree shows "No objects yet." with an "Add Cube" empty action that
// runs object.add.
std::shared_ptr<const CollectionSnapshot> outliner_snapshot(CollectionTree& tree);
// The Outliner of the document with every row expanded.
CollectionSnapshot outliner_snapshot(const Document& document);
// The form for the selection: name, location, rotation and scale as Vector fields with X, Y and Z, then color, with
// the values that the view shows at its time. Empty for an empty selection. A value that differs across the objects
// shows an empty draft with the placeholder "Mixed", where colors compare as their #RRGGBBAA text. Several objects
// disable the name, with the placeholder "Multiple objects". Costs the selection: each selected object's transform and
// color are read once, and a component or the color stops being compared at its first difference.
// The form covers the selected objects that the document holds, so a stale selection shows the remaining ones, and
// it shows the primary's values (local to its parent), or the last remaining object's when the primary is gone.
// An object without a transform shows the identity, and one without a color default_object_color. The labels and
// placeholders go through translate when it is set.
// The name covers every selected object. The location, rotation, scale and color fields cover the objects whose type
// types holds spatial, with the primary's values or else the last spatial object's, so a selection without a spatial
// object shows the name alone. Null types treats every type as spatial.
// Each location, rotation and scale component and the color field carry the key state that view.state() gives for
// the object whose values they show and that component ("translation.x" .. "scale.z", the whole color): Keyed and
// Animated as the view says, Unkeyed for a stored value. Every key state is None while no provider keys
// (view.keying() is null), so the form then has no key button. The name never has one.
std::vector<PropertyField> property_fields(const EvaluatedView& view, const Selection& selection,
    const Translate* translate = nullptr, const ObjectTypes* types = nullptr);
// Applies one committed control ("inspector-name", "inspector-location-x", ..., "inspector-color") to every
// selected object that still exists, as one undo step. Refuses, changing nothing, an invalid draft, an unknown
// control, an empty selection or an operator that refuses any of the objects, with the reason as a full sentence:
// the field's validation message, "Type a name." for a blank name, "Select an object.", "The field does not
// exist." or the operator's reason. The built-in reasons go through translate when it is set. A result that is
// done lists nothing as created.
// A vector component sets that component of each object's local transform and keeps its other components, so a
// selected parent and its selected child each get the value relative to their own parent. A color goes through
// object.set_color, and the name through object.rename, which only one object enables. A commit equal to the
// stored values records no undo step.
// An edit writes stored values, so a stored property commits the same at any time. When a selected object's property
// is driven, the commit runs the driver's commit operator for that property instead, with "object", the property's
// parameter ("transform", "color" or "name") holding the whole value the view shows with the edit applied, and
// "time" holding view.time(); when the driver has none, nothing changes and the reason is "The property is animated.
// Edit its keys instead." The step is named after the first object's operator. An exception from an operator or from
// a driver's commit_operator reaches the caller.
// A transform or color control commits to the spatial objects of the selection alone, as property_fields() shows
// them for the same types, and is refused with "The field does not exist." when there is none. Null types treats
// every type as spatial.
OperatorResult commit_property(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr,
    const ObjectTypes* types = nullptr);
// Keys the control's property ("inspector-location-x-key" keys transform's translation.x, "inspector-color-key" every
// color component) of every selected spatial object at view.time(), through view.keying()->key_operator, as one undo
// step. Refuses with "The property cannot be keyed." when no provider keys, and with the operator's reason.
// The operator gets "object", "property", "time" and, for a vector component, "component"; a color key leaves
// "component" out, which keys every component. Every run is polled before any runs, so a refusal of one object
// changes nothing. It also refuses, changing nothing, "Select an object." for an empty selection and "The field does
// not exist." for a control that is no key button of the form or a selection without a spatial object. The control,
// then an empty selection, then a selection without a spatial object are judged before "The property cannot be
// keyed.", and the operator's polls last. The built-in reasons go through translate when it is set. An exception from
// the operator reaches the caller.
OperatorResult key_property_field(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
    std::string_view control, const Translate* translate = nullptr, const ObjectTypes* types = nullptr);
// Applies an Outliner row selection, as VS Code's lists do, to the rows that the outliner snapshot shows. A selection
// without Shift (a plain click selects the row, Ctrl toggles it) makes the row the anchor. Shift selects the rows
// from the anchor to the row in display order, with the row as the primary, and keeps the anchor, so rows hidden
// under a collapsed row are not selected. Without an anchor among the rows, Shift acts as a plain click. A row that
// the snapshot does not show changes nothing.
void select_outliner_row(Selection& selection, std::string& anchor, const CollectionSnapshot& outliner,
    const CollectionInteraction& interaction);

} // namespace rmlui_visual
