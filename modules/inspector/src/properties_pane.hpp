#pragma once

#include "form_layout.hpp"

#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/rml_panes.hpp>

#include <RmlUi/Core/EventListener.h>

#include <cstdint>
#include <memory>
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
// after it was typed. Controls show the values of the context's view, or of the module's fallback view, and follow
// them in place when the view or its revision moves, as when the time changes, without building the form again. A
// focused control that holds an edit keeps the user's text; a focused control without one follows the values and
// keeps its focus, its caret and its selected range, where a selection of the whole text stays whole. A replaced
// document can reuse the IDs, so the form is built again at once, and its drafts are dropped without a commit.
// The values follow in place() and again in the module's tick, which sees what the frame's input changed.
// A key state that changes changes its button in place. A button that appears or goes builds the form again, and the
// focused control keeps its focus, its edit and its caret through that. A click on a key button, or Enter or Space on
// a focused one, keys its property of the objects the form was built for through key_property_field(); pressing the
// button moves the focus to it first, so a field's edit commits as on any blur.
class InspectorModule::PropertiesPane final : private Rml::EventListener {
    ModuleContext& context_;
    std::unique_ptr<EvaluatedView>& fallback_;
    RmlPanes panes_;
    Rml::Element* element_ = nullptr;
    inspector_detail::FormLayout layout_;
    // The selection the form shows, and the IDs and enabled states of its fields, which a refresh keeps.
    Selection rendered_;
    std::string form_;
    // The text that each control showed when the pane last set it, and the color the swatch shows.
    std::unordered_map<std::string, std::string> shown_;
    std::string swatch_;
    bool built_ = false, dirty_ = true, updating_ = false;
    // Whether the host places the pane, from place() until hide().
    bool placed_ = false;
    // The view and its revision that the controls show, and the ones that take_view_moved() last reported. A view is
    // compared by address too, because the host may lend another one between frames. Revisions are unique across views,
    // so a view built where a destroyed one was still differs. The revision of ModuleContext::types goes with them,
    // because the registry decides which objects the transform and color fields cover. The language the labels are in
    // goes with them too.
    const EvaluatedView* shown_view_ = nullptr;
    std::uint64_t shown_revision_ = 0, shown_types_ = 0, shown_language_ = 0;
    const EvaluatedView* asked_view_ = nullptr;
    std::uint64_t asked_revision_ = 0, asked_types_ = 0, asked_language_ = 0;
    // Set when place() committed or refused a draft, which the host placed other parts before.
    bool placed_commit_ = false;
    // The refused or failed commits, until each is taken. A commit that applies drops the refusals without an error,
    // whose reasons it outdates.
    RefusalQueue refusals_;

    const EvaluatedView& view() const;
    bool shows_view() const;
    void remember_view();
    std::vector<PropertyField> fields(const Selection& selection) const;
    void rebuild();
    // Builds the form again for the same objects and gives the focus, an edit and the caret back to the control with
    // the focused one's ID. A focused field that is gone or disabled after the rebuild drops its draft uncommitted.
    void rebuild_keeping_focus();
    void refresh_values();
    void show(Rml::ElementFormControl& control, const std::string& id, const std::string& draft,
        const std::string& placeholder);
    void show_swatch(const std::string& color);
    // Commits the control's draft to the objects the form was built for, when it differs from what the pane showed.
    // Returns whether it ran the commit, which may have been refused.
    bool commit(const std::string& id, const std::string& draft);
    // Commits the draft of the pane's focused control, if any, unless every object the form showed is gone.
    bool commit_focused();
    // Keys the property of the enabled key button that holds the click's target, if any.
    void press(Rml::Element* target);
    void key(const std::string& id);
    void ProcessEvent(Rml::Event& event) override;

public:
    PropertiesPane(ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback);
    ~PropertiesPane() override;
    void place(const Rect& box);
    void hide();
    void mark_dirty() { dirty_ = true; }
    // Whether place() committed or refused a draft since the last call.
    bool take_placed_commit() { return std::exchange(placed_commit_, false); }
    // Shows in place the values of a view, a revision or a registry that moved since place(), when the form still
    // shows the selection: the module's tick calls it, so a time that the frame's input or an earlier tick set shows
    // in that frame.
    void follow_view();
    // Whether the placed pane's view, its revision or the registry's revision moved since the pane showed it, once
    // per move.
    bool take_view_moved();
    // Builds the form again now, dropping every draft without committing it. For a DocumentChange::replaced.
    void drop_drafts();
    void clear();
    std::optional<OperatorResult> take_refusal() { return refusals_.take(); }
    // Whether a refusal was queued since the last call, once.
    bool take_refusal_pushed() { return refusals_.take_pushed(); }
};

}
