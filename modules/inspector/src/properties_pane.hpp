#pragma once

#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/EventListener.h>

#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Rml { class ElementFormControl; }

namespace rmlui_visual {

// The Properties form for the selection, mounted under the host's content element. A control commits on Enter, when
// it loses focus, or when the selection changes while it has focus, and only when its text differs from what the pane
// last showed in it. A commit goes to the selection the form was built for, so a draft never reaches objects selected
// after it was typed. Controls follow the document, except a focused control while it holds an edit. A replaced
// document can reuse the IDs, so the form is built again at once, and its drafts are dropped without a commit.
class InspectorModule::PropertiesPane final : private Rml::EventListener {
    ModuleContext& context_;
    RmlPanes panes_;
    Rml::Element* element_ = nullptr;
    // The selection the form shows, and the IDs and enabled states of its fields, which a refresh keeps.
    Selection rendered_;
    std::string form_;
    // The text that each control showed when the pane last set it, and the color the swatch shows.
    std::unordered_map<std::string, std::string> shown_;
    std::string swatch_;
    bool built_ = false, dirty_ = true, updating_ = false;
    // Set when place() committed or refused a draft, which the host placed other parts before.
    bool placed_commit_ = false;
    // The refused or failed commits, until each is taken. A commit that applies drops the refusals without an error,
    // whose reasons it outdates.
    RefusalQueue refusals_;

    std::vector<PropertyField> fields(const Selection& selection) const;
    void rebuild();
    void refresh_values();
    void show(Rml::ElementFormControl& control, const std::string& id, const std::string& draft,
        const std::string& placeholder);
    void show_swatch(const std::string& color);
    // Commits the control's draft to the objects the form was built for, when it differs from what the pane showed.
    // Returns whether it ran the commit, which may have been refused.
    bool commit(const std::string& id, const std::string& draft);
    // Commits the draft of the pane's focused control, if any, unless every object the form showed is gone.
    bool commit_focused();
    void ProcessEvent(Rml::Event& event) override;

public:
    explicit PropertiesPane(ModuleContext& context);
    ~PropertiesPane() override;
    void place(const Rect& box);
    void hide();
    void mark_dirty() { dirty_ = true; }
    // Whether place() committed or refused a draft since the last call.
    bool take_placed_commit() { return std::exchange(placed_commit_, false); }
    // Builds the form again now, dropping every draft without committing it. For a DocumentChange::replaced.
    void drop_drafts();
    void clear();
    std::optional<OperatorResult> take_refusal() { return refusals_.take(); }
};

}
