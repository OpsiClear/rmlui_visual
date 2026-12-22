#pragma once

#include "form_layout.hpp"

#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ObserverPtr.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Rml {
class ElementFormControl;
}

namespace rmlui_visual {

// Native RmlUi panel rendering document GUI controls in SecondarySideBar.
// Mirrors PropertiesPane's view/revision tracking, focus/caret preservation, stream override display, and refusal
// queueing so scripts and UI hosts drive the same controls on Web and native C++ without divergence.
class InspectorModule::ControlsPane final : private Rml::EventListener {
    ModuleContext& context_;
    std::unique_ptr<EvaluatedView>& fallback_;
    const FilePickerHandler& file_picker_handler_;
    RmlPanes panes_;
    inspector_detail::FormLayout layout_;
    Rml::Element* element_ = nullptr;
    const GuiStreamOverrides* stream_overrides_ = nullptr;
    std::uint64_t stream_revision_ = 0;

    std::string structure_signature_;
    std::unordered_map<std::string, bool> folder_expanded_;
    std::unordered_map<std::string, std::string> shown_;
    std::unordered_map<std::string, std::string> color_swatches_;
    std::unordered_map<std::string, Rml::Element*> plot_elements_;
    std::unordered_map<std::string, Rml::Element*> image_elements_;
    std::unordered_map<std::string, Rml::Element*> folder_toggles_;
    std::unordered_map<std::string, Rml::Element*> folder_bodies_;
    std::unordered_map<std::string, Rml::Element*> data_surfaces_;
    std::unordered_map<std::string, GuiControlNode> editable_data_;
    Rml::ObserverPtr<Rml::Element> event_root_;
    Rml::ObserverPtr<Rml::Element> active_range_;

    bool built_ = false, dirty_ = true, updating_ = false, placed_ = false, placed_commit_ = false;
    const EvaluatedView* shown_view_ = nullptr;
    std::uint64_t shown_revision_ = 0, shown_types_ = 0, shown_stream_revision_ = 0, shown_language_ = 0;
    const EvaluatedView* asked_view_ = nullptr;
    std::uint64_t asked_revision_ = 0, asked_types_ = 0, asked_stream_revision_ = 0, asked_language_ = 0;
    RefusalQueue refusals_;

    const EvaluatedView& view() const;
    bool shows_view() const;
    void remember_view();
    void rebuild(const std::vector<GuiControlNode>& tree);
    void rebuild_keeping_focus(const std::vector<GuiControlNode>& tree);
    void refresh_values();
    void apply_node_values(const GuiControlNode& node, Rml::Element* focused);
    void set_text_control(Rml::ElementFormControl& control, const std::string& key, const std::string& draft,
        Rml::Element* focused);
    void commit_control(Rml::Element& target, std::optional<std::string> explicit_draft = std::nullopt);
    void record_result(const std::string& control_key, const std::string& committed_draft, OperatorResult result);
    void ProcessEvent(Rml::Event& event) override;

public:
    ControlsPane(ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback, const FilePickerHandler& picker);
    ~ControlsPane() override;
    void place(const Rect& box);
    void hide();
    void mark_dirty() { dirty_ = true; }
    void set_stream_overrides(const GuiStreamOverrides* overrides, std::uint64_t revision);
    bool take_placed_commit() { return std::exchange(placed_commit_, false); }
    void follow_view();
    bool take_view_moved();
    void drop_drafts();
    void clear();
    std::optional<OperatorResult> take_refusal() { return refusals_.take(); }
    bool take_refusal_pushed() { return refusals_.take_pushed(); }
};

} // namespace rmlui_visual
