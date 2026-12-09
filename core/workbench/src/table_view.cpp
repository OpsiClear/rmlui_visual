#include <rmlui_visual/table_view.hpp>

#include <rmlui_visual/design_tokens.hpp>
#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto no_index = std::numeric_limits<std::size_t>::max();

}

struct TableView::Impl final : Rml::EventListener {
    view_elements::Root root;
    Interaction interact;
    TableSnapshot snapshot;
    std::optional<std::string> pending_filter;
    std::map<std::string, Rml::Element*, std::less<>> column_headers;
    Rml::ElementFormControlInput* filter;
    Rml::Element *header, *headers, *viewport, *content;
    float pitch = 0.f;
    std::size_t first = no_index, last = no_index, cursor = no_index;
    std::size_t requested = no_index, pending = no_index;
    std::optional<std::size_t> scroll_to;
    bool pending_ctrl = false, pending_shift = false, resetting = false;

    Impl(Rml::Element& parent, Interaction callback)
        : root(parent, "rv-table"), interact(std::move(callback)) {
        filter = static_cast<Rml::ElementFormControlInput*>(view_elements::append(*root, "input", "rv-table-filter"));
        filter->SetAttribute("type", "text");
        filter->SetAttribute("placeholder", "Filter rows");
        filter->SetAttribute("aria-label", "Filter rows");
        header = view_elements::append(*root, "div", "rv-table-header");
        headers = view_elements::append(*header, "div", "rv-table-line");
        viewport = view_elements::append(*root, "div", "rv-table-viewport");
        viewport->SetAttribute("tabindex", "0");
        viewport->SetAttribute("role", "grid");
        content = view_elements::append(*viewport, "div", "rv-table-content");
        root->AddEventListener("click", this);
        root->AddEventListener("keydown", this);
        root->AddEventListener("change", this);
        viewport->AddEventListener("scroll", this);
    }

    void send(std::string row, TableQuery query, bool ctrl = false, bool shift = false) {
        auto callback = interact;
        const auto view = snapshot.view_id;
        if (callback) callback(view, row, query.sort_column, query.ascending, query.filter_text,
            query.offset, query.limit, ctrl, shift);
    }

    void update(const TableSnapshot& value) {
        if (!root || (snapshot.view_id == value.view_id && value.revision < snapshot.revision)) return;
        if (snapshot.view_id == value.view_id && snapshot.revision == value.revision && first != no_index) {
            layout();
            return;
        }
        const bool new_view = snapshot.view_id != value.view_id;
        const bool new_order = new_view || snapshot.query.sort_column != value.query.sort_column ||
            snapshot.query.ascending != value.query.ascending || snapshot.query.filter_text != value.query.filter_text;
        resetting = true;
        if (new_order) {
            cursor = pending = requested = no_index;
            scroll_to = value.query.offset;
        }
        if (new_view || pending_filter == value.query.filter_text) pending_filter.reset();
        const bool edited = !new_view && filter == root->GetContext()->GetFocusElement() &&
            filter->GetValue() != snapshot.query.filter_text;
        snapshot = value;
        if (!pending_filter && !edited && filter->GetValue() != value.query.filter_text)
            filter->SetValue(value.query.filter_text);
        first = last = no_index;
        rebuild_header();
        resetting = false;
        layout();
    }

    float scaled_width(const TableColumn& column) const {
        const float ratio = root->GetContext()->GetDensityIndependentPixelRatio();
        return std::isfinite(column.width_dp) ? std::max(1.f, column.width_dp * ratio) : 1.f;
    }

    void rebuild_header() {
        const auto* focused = root->GetContext()->GetFocusElement();
        Rml::Element* restore_focus = nullptr;
        for (auto it = column_headers.begin(); it != column_headers.end();) {
            if (std::any_of(snapshot.columns.begin(), snapshot.columns.end(),
                    [&](const TableColumn& column) { return column.id == it->first; })) {
                ++it;
            } else {
                headers->RemoveChild(it->second);
                it = column_headers.erase(it);
            }
        }
        float width = 0.f;
        int index = 0;
        for (const auto& column : snapshot.columns) {
            std::string label = column.label;
            if (snapshot.query.sort_column == column.id) label += snapshot.query.ascending ? " ^" : " v";
            auto [entry, created] = column_headers.try_emplace(column.id);
            if (created) {
                entry->second = view_elements::append(*headers, "button", "rv-table-cell", label);
                entry->second->SetAttribute("data-sort", column.id);
            }
            auto* cell = entry->second;
            if (auto* text = dynamic_cast<Rml::ElementText*>(cell->GetFirstChild())) text->SetText(label);
            else if (!label.empty()) cell->AppendChild(cell->GetOwnerDocument()->CreateTextNode(label));
            if (!column.sortable) cell->SetAttribute("disabled", "");
            else cell->RemoveAttribute("disabled");
            auto* position = headers->GetChild(index++);
            if (position != cell) {
                if (focused == cell) restore_focus = cell;
                headers->InsertBefore(headers->RemoveChild(cell), position);
            }
            set_px(cell, "width", scaled_width(column));
            width += scaled_width(column);
        }
        if (restore_focus) restore_focus->Focus();
        set_px(headers, "width", width);
        set_px(content, "width", width);
    }

    const TableRow* row_at(std::size_t i) const {
        if (i < snapshot.query.offset || i - snapshot.query.offset >= snapshot.rows.size()) return nullptr;
        return &snapshot.rows[i - snapshot.query.offset];
    }

    void layout() {
        if (!root) return;
        auto* context = root->GetContext();
        if (!context) return;
        const float next_pitch = std::max(1.f, design_metric(*root, "--size-row") *
            context->GetDensityIndependentPixelRatio());
        if (pitch != next_pitch) {
            pitch = next_pitch;
            first = last = no_index;
            rebuild_header();
            set_px(header, "height", pitch);
        }
        const bool extent_changed = set_px(content, "height", static_cast<float>(snapshot.total_rows) * pitch);
        if (extent_changed || scroll_to) {
            resetting = true;
            root->GetOwnerDocument()->UpdateDocument();
            if (scroll_to) viewport->SetScrollTop(static_cast<float>(*std::exchange(scroll_to, {})) * pitch);
            resetting = false;
        }
        header->SetScrollLeft(viewport->GetScrollLeft());
        const float height = viewport->GetClientHeight();
        if (height <= 0.f) return;
        const auto start = std::min(snapshot.total_rows, static_cast<std::size_t>(viewport->GetScrollTop() / pitch));
        const auto count = static_cast<std::size_t>(std::ceil(height / pitch)) + 1;
        const auto end = start + std::min(snapshot.total_rows - start, count);
        if (start != first || end != last) {
            first = start;
            last = end;
            view_elements::clear(*content);
            for (std::size_t i = start; i < end; ++i) {
                const auto* row = row_at(i);
                if (!row) continue;
                auto* line = view_elements::append(*content, "div", "rv-table-row");
                line->SetClass("rv-table-line", true);
                line->SetClass("selected", row->selected);
                line->SetAttribute("role", "row");
                line->SetAttribute("aria-selected", row->selected ? "true" : "false");
                line->SetAttribute("data-row", std::to_string(i));
                set_px(line, "top", static_cast<float>(i) * pitch);
                set_px(line, "height", pitch);
                for (std::size_t j = 0; j < snapshot.columns.size(); ++j) {
                    std::string label = j < row->cells.size() ? row->cells[j].text : std::string{};
                    if (j == 0 && !row->badge.empty()) label += " " + row->badge;
                    auto* cell = view_elements::append(*line, "div", "rv-table-cell", label);
                    cell->SetClass("numeric", snapshot.columns[j].numeric);
                    cell->SetAttribute("role", "gridcell");
                    set_px(cell, "width", scaled_width(snapshot.columns[j]));
                }
            }
        }
        if (pending != no_index && row_at(pending)) {
            const auto index = std::exchange(pending, no_index);
            select(index, pending_ctrl, pending_shift);
            return;
        }
        if (start == end || (row_at(start) && row_at(end - 1))) {
            requested = no_index;
            return;
        }
        const auto offset = start > count ? start - count : 0;
        if (requested == offset || pending_filter) return;
        requested = offset;
        auto query = snapshot.query;
        query.offset = offset;
        query.limit = std::max(query.limit, count * 3);
        send({}, query);
    }

    void select(std::size_t index, bool ctrl, bool shift) {
        if (const auto* row = row_at(index)) {
            cursor = index;
            send(row->id, snapshot.query, ctrl, shift);
        }
    }

    void ProcessEvent(Rml::Event& event) override {
        if (resetting) return;
        if (event.GetType() == "scroll") return layout();
        if (event.GetType() == "change" && event.GetTargetElement() == filter) {
            auto query = snapshot.query;
            query.filter_text = filter->GetValue();
            query.offset = 0;
            if (query.filter_text != pending_filter.value_or(snapshot.query.filter_text)) {
                pending_filter = query.filter_text;
                send({}, query);
            }
            return;
        }
        const bool ctrl = event.GetParameter<bool>("ctrl_key", false) || event.GetParameter<bool>("meta_key", false);
        const bool shift = event.GetParameter<bool>("shift_key", false);
        if (event.GetType() == "click") {
            if (auto* column = view_elements::find_target(event, root.get(), "data-sort")) {
                if (column->HasAttribute("disabled")) return;
                auto query = snapshot.query;
                const auto id = column->GetAttribute<Rml::String>("data-sort", "");
                query.ascending = query.sort_column != id || !query.ascending;
                query.sort_column = id;
                if (pending_filter) query.filter_text = *pending_filter;
                query.offset = 0;
                send({}, query);
            } else if (auto* row = view_elements::find_target(event, root.get(), "data-row")) {
                viewport->Focus();
                pending = no_index;
                select(static_cast<std::size_t>(std::stoull(row->GetAttribute<Rml::String>("data-row", "0"))), ctrl, shift);
            }
            return;
        }
        if (event.GetType() != "keydown" || event.GetTargetElement() != viewport ||
            !snapshot.total_rows || pitch <= 0.f || first == no_index) return;
        const int key = event.GetParameter<int>("key_identifier", 0);
        if (key != Rml::Input::KI_UP && key != Rml::Input::KI_DOWN) return;
        event.StopPropagation();
        auto index = pending != no_index ? pending : cursor;
        if (index == no_index) {
            const auto match = std::find_if(snapshot.rows.begin(), snapshot.rows.end(), [&](const TableRow& row) {
                return row.id == snapshot.primary_id;
            });
            if (match != snapshot.rows.end()) index = snapshot.query.offset + (match - snapshot.rows.begin());
        }
        if (index == no_index) index = first;
        else if (key == Rml::Input::KI_UP && index > 0) --index;
        else if (key == Rml::Input::KI_DOWN && index < snapshot.total_rows - 1) ++index;
        index = std::min(index, snapshot.total_rows - 1);
        const float y = static_cast<float>(index) * pitch;
        const float scroll = viewport->GetScrollTop();
        const float height = viewport->GetClientHeight();
        if (y < scroll) viewport->SetScrollTop(y);
        else if (y + pitch > scroll + height) viewport->SetScrollTop(y + pitch - height);
        pending = index;
        pending_ctrl = ctrl;
        pending_shift = shift;
        layout();
    }
};

TableView::TableView(Rml::Element& parent, Interaction callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
TableView::~TableView() = default;
void TableView::update(const TableSnapshot& snapshot) { impl_->update(snapshot); }
void TableView::layout() { impl_->layout(); }
bool TableView::focus() { return impl_->root && impl_->viewport->Focus(); }

}
