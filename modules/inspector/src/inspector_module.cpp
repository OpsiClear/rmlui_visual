#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>

#include "controls_pane.hpp"
#include "properties_pane.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

void InspectorModule::set_file_picker_handler(FilePickerHandler handler) {
    file_picker_handler_ = std::move(handler);
    if (controls_pane_) controls_pane_->mark_dirty();
}

namespace {

// Whether the change alters the Outliner's rows: their set, order, parents or names.
bool shows_rows(const DocumentChange& change) {
    if (change.replaced) return true;
    for (const auto& object : change.changes) {
        if (object.created || object.removed || object.moved) return true;
        const auto& names = object.properties;
        if (std::find(names.begin(), names.end(), object_name_property) != names.end()) return true;
    }
    return false;
}

// The scene prunes the shared selection on the same condition. Pruning the copy on any other change would drop an ID
// the document never held from it alone, and the selection would then look changed elsewhere and move the anchor.
bool removes_objects(const DocumentChange& change) {
    if (change.replaced) return true;
    for (const auto& object : change.changes)
        if (object.removed) return true;
    return false;
}

std::uint64_t types_revision(const ModuleContext& context) { return context.types ? context.types->revision() : 0; }

}

InspectorModule::InspectorModule() = default;
InspectorModule::~InspectorModule() = default;

std::string_view InspectorModule::id() const { return "inspector"; }

void InspectorModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: inspector");
    context_ = &context;
    tree_ = CollectionTree(outliner_view);
    tree_.replace(outliner_rows(context.document, context.types));
    types_revision_ = types_revision(context);
    outliner_.reset();
    anchor_.clear();
    outliner_selection_ = context.selection;
    outliner_changed_ = false;
    if (context.content) {
        pane_ = std::make_unique<PropertiesPane>(context, fallback_view_);
        controls_pane_ = std::make_unique<ControlsPane>(context, fallback_view_, file_picker_handler_);
        controls_pane_->set_stream_overrides(stream_overrides_, stream_revision_);
    }
    subscription_ = context.document.subscribe([this](const DocumentChange& change) {
        const auto& document = context_->document;
        if (change.replaced) {
            // The new document can reuse IDs, so the Outliner's view state starts over with it.
            tree_ = CollectionTree(outliner_view);
            anchor_.clear();
            outliner_selection_.clear();
        }
        if (shows_rows(change)) {
            // With the registry's current types. A registry change since the last build is still left to the tick,
            // which asks for the frame that shows it.
            tree_.replace(outliner_rows(document, context_->types));
            outliner_.reset();
        }
        if (!document.contains(anchor_)) anchor_.clear();
        if (removes_objects(change)) outliner_selection_.prune(document, change);
        if (pane_) {
            if (change.replaced) pane_->drop_drafts();
            else pane_->mark_dirty();
        }
        if (controls_pane_) {
            if (change.replaced) controls_pane_->drop_drafts();
            else controls_pane_->mark_dirty();
        }
    });

    ViewPaneDescriptor outliner;
    outliner.id = outliner_view;
    outliner.title = message("Outliner");
    outliner.default_area = ViewArea::PrimarySideBar;
    outliner.collection = [this] { return this->outliner(); };
    outliner.on_interaction = [this](const CollectionInteraction& interaction) {
        if (interaction.action == CollectionAction::Select) {
            follow_types();
            if (!outliner_) outliner_ = outliner_snapshot(tree_);
            auto& selection = context_->selection;
            // Equal revisions are the fast path; a pruned copy has another revision but the same members.
            if (selection.revision() != outliner_selection_.revision() && selection != outliner_selection_)
                anchor_ = std::string(selection.primary());
            select_outliner_row(selection, anchor_, *outliner_, interaction);
            outliner_selection_ = selection;
        } else if (interaction.action == CollectionAction::ToggleBranch) {
            if (!tree_.toggle(interaction.row)) return;
            outliner_changed_ = true;
            outliner_.reset();
        } else if (interaction.action == CollectionAction::ActivateEmpty) {
            // The interaction comes from the controller's dispatch, which an exception must not cross.
            auto result = run_guarded(context_->operators,
                [this] { return context_->operators.run(add_object_operator); }, context_->translate);
            if (!result) refusals_.push(std::move(result));
        }
    };
    context.views.register_view(std::move(outliner));
    registered_views_.push_back(outliner_view);

    if (!pane_) return;
    ViewPaneDescriptor properties;
    properties.id = properties_view;
    properties.title = message("Properties");
    properties.default_area = ViewArea::SecondarySideBar;
    properties.on_layout = [this](const Rect& box) { pane_->place(box); };
    properties.on_visibility_changed = [this](bool visible) {
        if (!visible && pane_) pane_->hide();
    };
    context.views.register_view(std::move(properties));
    registered_views_.push_back(properties_view);

    if (!controls_pane_) return;
    ViewPaneDescriptor controls;
    controls.id = controls_view;
    controls.title = message("Controls");
    controls.default_area = ViewArea::SecondarySideBar;
    controls.on_layout = [this](const Rect& box) { controls_pane_->place(box); };
    controls.on_visibility_changed = [this](bool visible) {
        if (!visible && controls_pane_) controls_pane_->hide();
    };
    context.views.register_view(std::move(controls));
    registered_views_.push_back(controls_view);
}

void InspectorModule::detach(ModuleContext& context) {
    if (!context_) return;
    context.document.unsubscribe(subscription_);
    for (auto it = registered_views_.rbegin(); it != registered_views_.rend(); ++it) {
        context.views.unregister_view(*it);
        context.layout.remove_container(*it);
    }
    registered_views_.clear();
    if (pane_) pane_->clear();
    pane_.reset();
    if (controls_pane_) controls_pane_->clear();
    controls_pane_.reset();
    fallback_view_.reset();
    outliner_.reset();
    anchor_.clear();
    outliner_selection_.clear();
    tree_ = CollectionTree(outliner_view);
    outliner_changed_ = false;
    types_revision_ = 0;
    refusals_.clear();
    context_ = nullptr;
}

bool InspectorModule::follow_types() {
    const auto revision = types_revision(*context_);
    if (revision == types_revision_) return false;
    tree_.replace(outliner_rows(context_->document, context_->types));
    types_revision_ = revision;
    outliner_.reset();
    return true;
}

bool InspectorModule::tick(ModuleContext&) {
    if (!context_) return false;
    const bool retyped = follow_types();
    const bool committed = (pane_ && pane_->take_placed_commit()) |
        (controls_pane_ && controls_pane_->take_placed_commit());
    if (pane_) pane_->follow_view();
    if (controls_pane_) controls_pane_->follow_view();
    const bool moved = (pane_ && pane_->take_view_moved()) |
        (controls_pane_ && controls_pane_->take_view_moved());
    const bool refused = (pane_ && pane_->take_refusal_pushed()) |
        (controls_pane_ && controls_pane_->take_refusal_pushed()) | refusals_.take_pushed();
    return std::exchange(outliner_changed_, false) || retyped || committed || moved || refused;
}

std::shared_ptr<const CollectionSnapshot> InspectorModule::outliner() {
    if (!context_) return {};
    follow_types();
    if (!outliner_) outliner_ = outliner_snapshot(tree_);
    return outliner_;
}

std::optional<OperatorResult> InspectorModule::take_refusal() {
    if (auto refused = pane_ ? pane_->take_refusal() : std::nullopt) return refused;
    if (auto refused = controls_pane_ ? controls_pane_->take_refusal() : std::nullopt) return refused;
    return refusals_.take();
}

void InspectorModule::set_stream_overrides(const GuiStreamOverrides* overrides, std::uint64_t revision) {
    stream_overrides_ = overrides;
    stream_revision_ = revision;
    if (controls_pane_) controls_pane_->set_stream_overrides(overrides, revision);
}

}
