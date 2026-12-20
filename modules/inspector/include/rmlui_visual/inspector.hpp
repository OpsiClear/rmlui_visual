#pragma once

#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/inspector_model.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/property_panel.hpp>
#include <rmlui_visual/refusal_queue.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual {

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
public:
    struct FilePickerRequest {
        std::string id, path, mode, filters;
    };
    using FilePickerHandler = std::function<std::optional<std::string>(const FilePickerRequest&)>;

private:
    class PropertiesPane;
    class ControlsPane;

    ModuleContext* context_ = nullptr;
    FilePickerHandler file_picker_handler_;
    std::unique_ptr<PropertiesPane> pane_;
    std::unique_ptr<ControlsPane> controls_pane_;
    const GuiStreamOverrides* stream_overrides_ = nullptr;
    std::uint64_t stream_revision_ = 0;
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
    std::vector<std::string_view> registered_views_;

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
    void set_stream_overrides(const GuiStreamOverrides* overrides, std::uint64_t revision = 0);
    void set_file_picker_handler(FilePickerHandler handler);
};

} // namespace rmlui_visual
