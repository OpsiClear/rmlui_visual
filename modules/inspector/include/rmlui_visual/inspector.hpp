#pragma once

#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/refusal_queue.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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

// The Outliner in the primary side bar, and Properties in the secondary side bar. Properties needs
// ModuleContext::content; without it only the Outliner is contributed. The Outliner's rows start expanded, and
// its disclosures and the Left and Right keys collapse and expand them. A selection changed elsewhere, such as a
// click in a viewport, moves the Outliner's Shift anchor to the selection's primary, so a Shift+click ranges from the
// object chosen last.
// The Outliner lists the objects of ModuleContext::types' shown types. Its clicks, Shift ranges and anchor act on the
// rows it shows, so an anchor whose type is hidden acts as no anchor, and a row that a hidden type removes loses its
// collapse state. Properties shows every selected object, whatever its type, with the values that
// ModuleContext::evaluated shows at its time, or that the module's own pass-through view shows without one; its
// transform and color fields cover the objects of the types that ModuleContext::types holds spatial, and follow a
// change of the registry in the next frame. Its values follow the view, its time and the document in place when the
// host places the pane and again in tick(), so a host that ticks the inspector after the modules that move the time
// or edit the document shows their changes in the frame they make them.
// While the view has a keying provider, Properties shows the key buttons of property_fields() and follows their states
// in place; a button that appears or goes builds the form again, keeping the focused field's edit and caret. A click
// on a button, or Enter or Space on a focused one, runs key_property_field() for the objects the form shows. Pressing
// the button takes the focus from a field first, which commits its edit as leaving the field does. The host's sheet
// sizes and colors the buttons, and gives them a tab index to reach them from the keyboard.
class InspectorModule final : public Module {
    class PropertiesPane;

    ModuleContext* context_ = nullptr;
    std::unique_ptr<PropertiesPane> pane_;
    // The view that Properties reads while the host lends none, created on first use and dropped on detach.
    std::unique_ptr<EvaluatedView> fallback_view_;
    // The Outliner's rows and collapse state. Replacing the rows drops the collapse state of an object that
    // disappeared or lost its last child.
    CollectionTree tree_{outliner_view};
    std::shared_ptr<const CollectionSnapshot> outliner_;
    // The Outliner's Shift range anchor, view state that is dropped when its object disappears, and the selection
    // the Outliner's last click left, pruned as the selection is. A selection that differs from it was made
    // elsewhere.
    std::string anchor_;
    Selection outliner_selection_;
    // Set when a disclosure changed the Outliner, which the next frame shows.
    bool outliner_changed_ = false;
    // The revision of ModuleContext::types that the rows were built with, or 0 without a registry.
    std::uint64_t types_revision_ = 0;
    // The Outliner's refused or failed Add Cube runs, until each is taken.
    RefusalQueue refusals_;
    std::size_t subscription_ = 0;

    // Rebuilds the rows when the registry changed since they were built, and returns whether it did.
    bool follow_types();

public:
    InspectorModule();
    ~InspectorModule() override;
    std::string_view id() const override;
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    // Asks for another frame after a disclosure collapsed or expanded a row, after a change of ModuleContext::types
    // rebuilt the Outliner, and after Properties committed or refused a draft while it was placed, as when the
    // selection changed while a field held an edit, because the host placed other parts, such as the title or the
    // Outliner, before that change. When the shown Properties pane's view, its time or the type registry moved since
    // the pane was placed, as after a time change that came after the side bars, the tick shows the new values in
    // place and asks for no frame. Only when it cannot, because the selection changed after the pane was placed, does
    // it ask once, and not again until the next move, so an idle host stays idle. It also asks once after a refusal
    // was queued for take_refusal() since the last tick.
    bool tick(ModuleContext& context) override;
    // The next refused or failed Properties commit or key, else the Outliner's next refused or failed Add Cube, once,
    // in the order they happened. Each call takes one, so a host that takes one per frame shows each in turn, and
    // nothing when every refusal was taken. A commit that applies drops the earlier commit refusals that carry no
    // error, whose reasons it outdates, and keeps those whose error the log must see. Its reason is a full sentence,
    // which a host shows, as the studio does in its status bar, and its error is the message of the exception that
    // the module caught, for the host's log. Exceptions from these runs never leave the module.
    std::optional<OperatorResult> take_refusal();
    // The Outliner's snapshot as its view shows it. It stays the same object until the rows change: a replace, an
    // object created, removed or moved, a rename, a disclosure or a change of ModuleContext::types. Empty while
    // detached.
    std::shared_ptr<const CollectionSnapshot> outliner();
};

}
