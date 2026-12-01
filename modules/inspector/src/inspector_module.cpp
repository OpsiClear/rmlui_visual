#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "properties_pane.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

void select_outliner_row(Selection& selection, std::string& anchor, const Document& document,
        const CollectionInteraction& interaction, const OutlinerCollapsed& collapsed) {
    const auto& row = interaction.row;
    std::vector<std::string> rows;
    auto snapshot = outliner_snapshot(document, collapsed);
    for (auto& shown : snapshot.rows) rows.push_back(std::move(shown.id));
    const auto to = std::find(rows.begin(), rows.end(), row);
    if (to == rows.end()) return;
    const auto from = std::find(rows.begin(), rows.end(), anchor);
    if (!interaction.shift || interaction.ctrl || from == rows.end()) {
        anchor = row;
        return interaction.ctrl ? selection.toggle(row) : selection.select(row);
    }
    const auto first = from - rows.begin(), last = to - rows.begin();
    selection.clear();
    for (auto at = first;; at += first <= last ? 1 : -1) {
        selection.add(rows[static_cast<std::size_t>(at)]);
        if (at == last) break;
    }
}

InspectorModule::InspectorModule() = default;
InspectorModule::~InspectorModule() = default;

std::string_view InspectorModule::id() const { return "inspector"; }

void InspectorModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: inspector");
    context_ = &context;
    outliner_.reset();
    anchor_.clear();
    collapsed_.clear();
    outliner_changed_ = false;
    if (context.content) pane_ = std::make_unique<PropertiesPane>(context);
    subscription_ = context.document.subscribe([this](const DocumentChange&) {
        const auto& document = context_->document;
        outliner_.reset();
        if (!document.contains(anchor_)) anchor_.clear();
        for (auto at = collapsed_.begin(); at != collapsed_.end();) {
            if (document.contains(*at) && !document.children(*at).empty()) ++at;
            else at = collapsed_.erase(at);
        }
        if (pane_) pane_->mark_dirty();
    });

    ViewPaneDescriptor outliner;
    outliner.id = outliner_view;
    outliner.title = "Outliner";
    outliner.default_area = ViewArea::PrimarySideBar;
    outliner.collection = [this] {
        if (!outliner_)
            outliner_ = std::make_shared<const CollectionSnapshot>(outliner_snapshot(context_->document, collapsed_));
        return outliner_;
    };
    outliner.on_interaction = [this](const CollectionInteraction& interaction) {
        const auto& document = context_->document;
        if (interaction.action == CollectionAction::Select) {
            select_outliner_row(context_->selection, anchor_, document, interaction, collapsed_);
        } else if (interaction.action == CollectionAction::ToggleBranch) {
            const auto& row = interaction.row;
            if (!document.contains(row) || document.children(row).empty()) return;
            if (!collapsed_.erase(row)) collapsed_.insert(row);
            outliner_changed_ = true;
            outliner_.reset();
        } else if (interaction.action == CollectionAction::ActivateEmpty) {
            context_->operators.run(add_object_operator);
        }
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
    anchor_.clear();
    collapsed_.clear();
    outliner_changed_ = false;
    context_ = nullptr;
}

bool InspectorModule::tick(ModuleContext&) {
    return std::exchange(outliner_changed_, false);
}

}
