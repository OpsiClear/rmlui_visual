#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "properties_pane.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace rmlui_visual {

namespace {

// A plain click selects the row, Ctrl toggles it, and Shift selects the objects from the primary to the row, in
// document order, with the row as the primary.
void select_row(Selection& selection, const Document& document, const CollectionInteraction& interaction) {
    const auto& row = interaction.row;
    if (!document.contains(row)) return;
    if (interaction.ctrl) return selection.toggle(row);
    if (!interaction.shift) return selection.select(row);
    const auto objects = document.objects();
    const auto from = std::find(objects.begin(), objects.end(), selection.primary);
    if (from == objects.end()) return selection.select(row);
    const auto first = from - objects.begin();
    const auto last = std::find(objects.begin(), objects.end(), row) - objects.begin();
    selection.clear();
    for (auto at = first;; at += first <= last ? 1 : -1) {
        selection.add(objects[static_cast<std::size_t>(at)]);
        if (at == last) break;
    }
}

}

InspectorModule::InspectorModule() = default;
InspectorModule::~InspectorModule() = default;

std::string_view InspectorModule::id() const { return "inspector"; }

void InspectorModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: inspector");
    context_ = &context;
    outliner_.reset();
    if (context.content) pane_ = std::make_unique<PropertiesPane>(context);
    subscription_ = context.document.subscribe([this](const DocumentChange&) {
        outliner_.reset();
        if (pane_) pane_->mark_dirty();
    });

    ViewPaneDescriptor outliner;
    outliner.id = outliner_view;
    outliner.title = "Outliner";
    outliner.default_area = ViewArea::PrimarySideBar;
    outliner.collection = [this] {
        if (!outliner_) outliner_ = std::make_shared<const CollectionSnapshot>(outliner_snapshot(context_->document));
        return outliner_;
    };
    outliner.on_interaction = [this](const CollectionInteraction& interaction) {
        if (interaction.action == CollectionAction::Select)
            select_row(context_->selection, context_->document, interaction);
        else if (interaction.action == CollectionAction::ActivateEmpty) context_->operators.run(add_object_operator);
    };
    context.views.register_view(std::move(outliner));

    if (!pane_) return;
    ViewPaneDescriptor properties;
    properties.id = properties_view;
    properties.title = "Properties";
    properties.default_area = ViewArea::SecondarySideBar;
    properties.on_layout = [this](const Rect& box) { pane_->place(box); };
    properties.on_visibility_changed = [this](bool visible) {
        if (!visible && pane_) pane_->hide();
    };
    context.views.register_view(std::move(properties));
}

void InspectorModule::detach(ModuleContext& context) {
    if (!context_) return;
    context.document.unsubscribe(subscription_);
    for (const auto view : {outliner_view, properties_view}) {
        context.views.unregister_view(view);
        context.layout.remove_container(view);
    }
    if (pane_) pane_->clear();
    pane_.reset();
    outliner_.reset();
    context_ = nullptr;
}

}
