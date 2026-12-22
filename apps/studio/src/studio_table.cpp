#include "studio_table.hpp"

#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/scene_model.hpp>

#include <stdexcept>
#include <utility>
#include <variant>

namespace rmlui_visual {

StudioObjectTable::StudioObjectTable(StudioHost& studio, std::string id, StudioObjectTable* primary)
    : studio_(studio), primary_(primary ? primary : this), id_(std::move(id)), model_(id_) {
    auto* pane = panes_.create_editor(id_, *studio.context.content);
    if (!pane) throw std::runtime_error(message("Could not create Objects table"));
    panes_.set_visible(id_, false);
    model_.set_columns({{"name", message("Name"), false, true, 180}, {"type", message("Type")},
        {"id", message("Object ID")}});
    table_ = std::make_unique<TableView>(*pane, [this](std::string_view, std::string_view row,
            std::string_view sort, bool ascending, std::string_view filter, std::size_t offset, std::size_t limit,
            bool ctrl, bool shift) {
        if (row.empty()) {
            model_.set_query({std::string(sort), std::string(filter), ascending, offset, limit});
        } else {
            if (!studio_.document.contains(row)) return;
            model_.select(row, ctrl, shift);
        }
        pending_ = model_.snapshot();
        if (!row.empty()) {
            studio_.selection.replace(pending_->selected_ids, pending_->primary_id);
            selection_ = studio_.selection.revision();
        }
        ++studio_.ui_revision;
    });
    ViewPaneDescriptor descriptor;
    descriptor.id = id_;
    descriptor.title = message("Objects");
    descriptor.default_area = ViewArea::Editor;
    descriptor.open_by_default = false;
    descriptor.on_layout = [this](const Rect& bounds) { place(bounds, studio_.frame.framebuffer_scale); };
    descriptor.duplicate = [this]() -> std::optional<std::string> {
        auto& copies = primary_->copies_;
        const auto id = std::string(objects_view) + "." + std::to_string(primary_->next_copy_++);
        auto copy = std::make_unique<StudioObjectTable>(studio_, id, primary_);
        copy->model_.set_query(model_.snapshot().query);
        copies.emplace(id, std::move(copy));
        return id;
    };
    if (id_ != objects_view) descriptor.on_close = [primary = primary_, id = id_] {
        primary->copies_.erase(id);
    };
    descriptor.on_visibility_changed = [this](bool visible) { if (!visible) hide(); };
    // An editor can be focused before its first layout. Only focus the grid once its pane has a box.
    descriptor.on_focus = [this] {
        focus_ = true;
        return true;
    };
    studio.controller.register_view(std::move(descriptor));
}

StudioObjectTable::~StudioObjectTable() {
    // Unregistering a primary can synchronously close another entry (its in-group companion).
    while (!copies_.empty()) copies_.extract(copies_.begin()).mapped().reset();
    studio_.controller.unregister_view(id_);
}

StudioObjectTable* StudioObjectTable::find(std::string_view id) {
    if (id == id_) return this;
    const auto it = copies_.find(id);
    return it == copies_.end() ? nullptr : it->second.get();
}

void StudioObjectTable::place(const Rect& bounds, float ratio, bool focus) {
    panes_.place(id_, bounds, ratio);
    panes_.set_visible(id_, true);
    visible_ = true;
    focus_ |= focus;
}

void StudioObjectTable::hide() {
    visible_ = focus_ = false;
    panes_.set_visible(id_, false);
}

void StudioObjectTable::refresh_rows() {
    const auto& document = studio_.document;
    const auto& selection = studio_.selection;
    const auto* types = studio_.context.types;
    const auto revision = types ? types->revision() : 0;
    if (revision_ != document.revision() || types_ != revision) {
        std::vector<TableRow> rows;
        const auto objects = shown_objects(document, types);
        rows.reserve(objects.size());
        for (const auto& id : objects) {
            const auto* name = std::get_if<std::string>(document.get(id, object_name_property));
            rows.push_back({id, {{name && !name->empty() ? *name : id}, {std::string(document.type(id))}, {id}}});
        }
        model_.set_rows(std::move(rows));
        revision_ = document.revision();
        types_ = revision;
    } else if (selection_ == selection.revision()) {
        return;
    }
    model_.set_selection(selection.objects(), selection.primary());
    selection_ = selection.revision();
    pending_ = model_.snapshot();
}

void StudioObjectTable::update() {
    if (!visible_) return;
    refresh_rows();
    // Layout can request a different page while rendering this one. Keep that request for the next frame.
    if (auto next = std::exchange(pending_, {})) table_->update(*next);
    else table_->layout();
    if (std::exchange(focus_, false)) table_->focus();
}

void StudioObjectTable::update_main(bool present) {
    if (!studio_.controller.editor_detached(id_)) {
        if (present) update();
        else hide();
    }
    for (auto& entry : copies_) entry.second->update_main(present);
}

void StudioObjectTable::describe_accessibility(AccessibilityFrame& frame, float scale) {
    if (!studio_.controller.editor_detached(id_)) table_->describe_accessibility(frame, scale);
    for (auto& entry : copies_) entry.second->describe_accessibility(frame, scale);
}

bool StudioObjectTable::accessibility_request(const AccessibilityRequest& request) {
    if (!studio_.controller.editor_detached(id_) && table_->accessibility_request(request)) return true;
    for (auto& entry : copies_) if (entry.second->accessibility_request(request)) return true;
    return false;
}

void register_objects_table(StudioHost& studio) {
    studio.add_ui_action("studio.ui.objects", message("Objects Table"), [&studio] {
        (void)studio.ensure_object_table();
        if (studio.controller.editor_detached(objects_view)) return studio.dock_floating_editor(objects_view);
        if (studio.preferences.on(preview_setting) ? studio.controller.preview_editor(objects_view) :
                studio.controller.open_editor(objects_view)) studio.controller.request_focus(objects_view);
    }, {}, {}, 2);
}

}
