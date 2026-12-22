#include <rmlui_visual/table_pane.hpp>

#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/workbench.hpp>
#include "icon_markup.hpp"
#include "mounted_pane.hpp"
#include "pane_toolbar.hpp"
#include "view_elements.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <utility>

namespace rmlui_visual {
namespace {

constexpr auto no_index = std::numeric_limits<std::size_t>::max();
constexpr auto resize_help = message("Left/Right to resize, Home to reset");
constexpr auto pan_help = message("Left/Right to scroll columns, Ctrl+Left/Right for the first or last column");

float default_width(const TableColumn& column) {
    return std::isfinite(column.width_dp) ? std::max(1.f, column.width_dp) : 1.f;
}

std::string column_name(const TableColumn& column) {
    return column.label.empty() ? column.id : std::string(localize(column.label));
}

std::string column_width(const TableColumn& column, long pixels) {
    return localize("{column} column width: {pixels} pixels",
        {{"column", column_name(column)}, {"pixels", std::to_string(pixels)}});
}

Rect client_rect(Rml::Element* element, float ratio) {
    const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Border);
    return {(offset.x + element->GetClientLeft()) / ratio, (offset.y + element->GetClientTop()) / ratio,
        element->GetClientWidth() / ratio, element->GetClientHeight() / ratio};
}

bool same_order(const TableQuery& a, const TableQuery& b) {
    return a.sort_column == b.sort_column && a.ascending == b.ascending && a.filter_text == b.filter_text;
}

struct ColumnHeader {
    Rml::Element* cell = nullptr;
    Rml::ElementText* label = nullptr;
    Rml::Element* indicator = nullptr;
    std::size_t index = 0;
    std::optional<float> width_dp;
};

}

struct TableView::Impl final : Rml::EventListener {
    view_elements::Root root;
    Interaction interact;
    TableSnapshot snapshot;
    std::string label, empty_message;
    view_elements::Captions captions;
    bool initialized = false;
    std::optional<TableQuery> pending_query;
    std::map<std::string, ColumnHeader, std::less<>> column_headers;
    std::vector<float> scaled_widths;
    Rml::Element *toolbar, *status;
    Rml::ElementText* status_text;
    Rml::ElementFormControlInput* filter;
    Rml::Element *search, *clear, *pan, *previous_columns, *next_columns, *header, *headers, *viewport, *content, *empty;
    Rml::ElementText* empty_text;
    Rml::Element* cursor_line = nullptr;
    Rml::Element* pane = nullptr;
    float pitch = 0.f, density = 0.f, cell_inset = 0.f, viewport_height = 0.f;
    std::size_t first = no_index, last = no_index, cursor = no_index, mounted_cols = 0;
    std::size_t requested = no_index, pending = no_index;
    std::optional<std::size_t> scroll_to;
    bool pending_ctrl = false, pending_shift = false, resetting = false, geometry_changed = false;

    Impl(Rml::Element& parent, Interaction callback)
        : root(parent, "rv-table"), interact(std::move(callback)) {
        toolbar = view_elements::append(*root, "div", "rv-table-toolbar");
        search = view_elements::append(*toolbar, "div", "rv-table-search");
        filter = static_cast<Rml::ElementFormControlInput*>(view_elements::append(*search, "input", "rv-table-filter"));
        filter->SetAttribute("type", "text");
        captions.attribute(filter, "placeholder", message("Filter rows"));
        captions.attribute(filter, "aria-label", message("Filter rows"));
        view_elements::append(*search, "div", "rv-table-icon")->SetInnerRML(glyph_markup("$(filter_list)"));
        clear = view_elements::append(*search, "button", "rv-table-clear");
        clear->SetInnerRML(glyph_markup("$(close)"));
        captions.attribute(clear, "aria-label", message("Clear filter"));
        pan = view_elements::append(*toolbar, "div", "rv-table-pan");
        const auto pan_button = [this](const char* name, const char* icon) {
            auto* button = view_elements::append(*pan, "button");
            captions.attribute(button, "aria-label", name);
            button->SetInnerRML(glyph_markup(icon));
            return button;
        };
        previous_columns = pan_button(message("Show previous columns"), "$(chevron_left)");
        captions.text(view_elements::append(*pan, "span", "rv-table-pan-label"), message("Columns"));
        next_columns = pan_button(message("Show next columns"), "$(chevron_right)");
        status = view_elements::append(*toolbar, "div", "rv-table-count");
        status->SetAttribute("role", "status");
        status->SetAttribute("aria-live", "polite");
        status->SetAttribute("aria-atomic", "true");
        status_text = static_cast<Rml::ElementText*>(status->AppendChild(status->GetOwnerDocument()->CreateTextNode("")));
        header = view_elements::append(*root, "div", "rv-table-header");
        headers = view_elements::append(*header, "div", "rv-table-line");
        auto* body = view_elements::append(*root, "div", "rv-table-body");
        viewport = view_elements::append(*body, "div", "rv-table-viewport");
        viewport->SetAttribute("tabindex", "0");
        viewport->SetAttribute("role", "grid");
        captions.attribute(viewport, "aria-label", message("Table"));
        viewport->SetAttribute("aria-multiselectable", "true");
        content = view_elements::append(*viewport, "div", "rv-table-content");
        empty = view_elements::append(*body, "div", "rv-table-empty");
        empty->SetAttribute("role", "status");
        empty_text = static_cast<Rml::ElementText*>(empty->AppendChild(empty->GetOwnerDocument()->CreateTextNode("")));
        name_shortcuts();
        root->AddEventListener("click", this);
        root->AddEventListener("keydown", this, true);
        root->AddEventListener("change", this);
        viewport->AddEventListener("scroll", this);
    }

    void name_shortcuts() {
        for (const auto& [button, key] : {std::pair(clear, "Escape"), std::pair(previous_columns, "Left"),
                std::pair(next_columns, "Right")})
            button->SetAttribute("data-help", button->GetAttribute<Rml::String>("aria-label", "") + " (" + key + ")");
    }

    void send(std::string row, TableQuery query, bool ctrl = false, bool shift = false) {
        auto callback = interact;
        const auto view = snapshot.view_id;
        if (callback) callback(view, row, query.sort_column, query.ascending, query.filter_text,
            query.offset, query.limit, ctrl, shift);
    }

    const TableQuery& query() const { return pending_query ? *pending_query : snapshot.query; }

    void update_sort(ColumnHeader& entry) {
        const bool sorted = query().sort_column == snapshot.columns[entry.index].id;
        if (!sorted) {
            if (entry.indicator) {
                entry.cell->RemoveChild(entry.indicator);
                entry.indicator = nullptr;
                entry.cell->RemoveAttribute("aria-sort");
                entry.cell->SetClass("sorted", false);
            }
            return;
        }
        const char* direction = query().ascending ? "ascending" : "descending";
        if (entry.cell->GetAttribute<Rml::String>("aria-sort", "") == direction) return;
        entry.cell->SetAttribute("aria-sort", direction);
        entry.cell->SetClass("sorted", true);
        if (!entry.indicator)
            entry.indicator = view_elements::append(*entry.cell, "div", "rv-table-sort-icon");
        entry.indicator->SetInnerRML(glyph_markup(query().ascending ? "$(arrow_upward)" : "$(arrow_downward)"));
    }

    bool filtered() const { return !snapshot.query.filter_text.empty() && snapshot.total_unfiltered > 0; }

    bool detailed_count() const {
        return filtered() || snapshot.rows.size() < snapshot.total_rows || snapshot.selected_ids.size() > 1 ||
            !label.empty();
    }

    void describe_count() {
        const auto total = filtered() ? snapshot.total_unfiltered : snapshot.total_rows;
        const auto shown = std::to_string(snapshot.total_rows), all = std::to_string(total);
        auto count = !filtered() ? total == 1 ? std::string(localize("1 row")) :
                localize("{total} rows", {{"total", all}}) :
            total == 1 ? localize("{shown} of 1 row", {{"shown", shown}}) :
                localize("{shown} of {total} rows", {{"shown", shown}, {"total", all}});
        if (!snapshot.rows.empty() && snapshot.rows.size() < snapshot.total_rows) {
            const auto offset = snapshot.query.offset;
            count += " · " + localize("Loaded {first}–{last}", {{"first", std::to_string(offset + 1)},
                {"last", std::to_string(offset + snapshot.rows.size())}});
        }
        const auto selected = snapshot.selected_ids.size();
        if (selected && detailed_count()) 
            count += " · " + localize("{count} selected overall", {{"count", std::to_string(selected)}});
        if (!label.empty()) count += " · " + label;
        if (status_text->GetText() != count) {
            status_text->SetText(count);
            status->SetAttribute("title", count);
            geometry_changed = true;
        }
    }

    void describe_empty() {
        const bool no_rows = !content->GetNumChildren();
        viewport->SetAttribute("aria-busy", pending_query || (snapshot.total_rows && no_rows) ? "true" : "false");
        empty->SetClass("visible", no_rows);
        if (no_rows) {
            empty_text->SetText(std::string(snapshot.total_rows || pending_query ? localize("Loading rows…") :
                filtered() ? localize("No rows match this filter. Clear the filter to see all rows.") :
                empty_message.empty() ? localize("No results yet.") : std::string_view(empty_message)));
        }
    }

    void change_query(TableQuery next) {
        if (same_order(next, query())) return;
        const bool sorted = next.sort_column != query().sort_column || next.ascending != query().ascending;
        next.offset = 0;
        pending = no_index;
        pending_query = std::move(next);
        if (sorted)
            for (auto& item : column_headers) update_sort(item.second);
        search->SetClass("filtered", !query().filter_text.empty());
        describe_empty();
        send({}, query());
    }

    void set_filter(const std::string& text) {
        filter->SetValue(text);
        auto next = query();
        next.filter_text = text;
        change_query(std::move(next));
    }

    // Return whether stored input targets no longer identify the same source or primary row.
    bool update(const TableSnapshot& value, std::string_view caption = {}, std::string_view hint = {}) {
        const bool new_view = !initialized || snapshot.view_id != value.view_id;
        if (!root || (!new_view && value.revision < snapshot.revision)) return false;
        const bool renamed = label != caption;
        const bool new_hint = empty_message != hint;
        if (renamed) label = caption;
        if (new_hint) empty_message = hint;
        const bool translated = captions.follow_language();
        if (translated) name_shortcuts();
        if (!new_view && snapshot.revision == value.revision) {
            if (translated) rebuild_header();
            if (renamed || translated) describe_count();
            if (new_hint || translated) describe_empty();
            layout();
            return false;
        }
        initialized = true;
        // One view may present independent sources. A filter draft, pending page or scroll cannot cross schemas.
        const bool new_source = new_view || !std::equal(snapshot.columns.begin(), snapshot.columns.end(),
            value.columns.begin(), value.columns.end(), [](const auto& a, const auto& b) { return a.id == b.id; });
        const bool new_target = new_source || value.primary_id != snapshot.primary_id;
        const bool new_order = new_source || !same_order(snapshot.query, value.query);
        // An unsolicited page jump must not immediately request the old window before the host can reveal its row.
        const bool page_jump = pane && requested == no_index && value.query.offset != snapshot.query.offset;
        resetting = true;
        if (new_source) {
            viewport->SetScrollLeft(0);
            if (pane) pane->SetScrollTop(0);
        }
        if (new_order || page_jump) {
            pending = requested = no_index;
            scroll_to = value.query.offset;
        }
        if (new_order || page_jump || (!value.primary_id.empty() && value.primary_id != snapshot.primary_id) ||
                cursor >= value.total_rows)
            cursor = no_index;
        if (pending >= value.total_rows) pending = no_index;
        if (new_source || (pending_query && same_order(*pending_query, value.query))) pending_query.reset();
        const auto draft = filter->GetValue();
        const bool editing = !new_source && filter == root->GetContext()->GetFocusElement() &&
            draft != snapshot.query.filter_text;
        snapshot = value;
        if (!editing && draft != query().filter_text) filter->SetValue(query().filter_text);
        search->SetClass("filtered", !(editing ? draft : query().filter_text).empty());
        viewport->SetAttribute("aria-rowcount", std::to_string(snapshot.total_rows + 1));
        viewport->SetAttribute("aria-colcount", std::to_string(snapshot.columns.size()));
        describe_count();
        first = last = no_index;
        rebuild_header(new_view);
        resetting = false;
        layout();
        return new_target;
    }

    void update_extent() {
        const auto width = std::accumulate(scaled_widths.begin(), scaled_widths.end(), 0.f);
        set_px(headers, "width", width);
        if (set_px(content, "width", width)) geometry_changed = true;
    }

    void set_header_width(const ColumnHeader& entry) {
        const auto i = entry.index;
        const auto& column = snapshot.columns[i];
        const float dp = entry.width_dp.value_or(default_width(column));
        scaled_widths[i] = std::max(1.f, dp * root->GetContext()->GetDensityIndependentPixelRatio());
        set_px(entry.cell, "width", scaled_widths[i]);
        auto help = column_width(column, std::lround(dp)) + ". ";
        help.append(column.sortable ? localize("Sort") : localize("Reset width")).append(". ").append(localize(resize_help));
        entry.cell->SetAttribute("title", help);
    }

    bool fit_toolbar(bool wrap) {
        const float available = toolbar->GetBox().GetSize(Rml::BoxArea::Content).x;
        if (available <= 0) return false;
        // RmlUi measures words individually. Use the advance of the actual shaped run for flex sizing.
        const float width = static_cast<float>(Rml::ElementUtilities::GetStringWidth(status, status_text->GetText()));
        bool changed = set_px(status, "width", width);
        const bool single = width + design_metric(*root, "--space-3") * density <= available;
        if (single != status->IsClassSet("single-line")) {
            status->SetClass("single-line", single);
            changed = true;
        }
        if (wrap) {
            const float minimum = design_metric(*root, "--size-command-center-min") * density;
            changed |= set_px(search, "min-width", std::min(minimum, available));
        } else if (toolbar->IsClassSet("wrap")) {
            search->RemoveProperty("min-width");
            changed = true;
        }
        return changed;
    }

    bool sync_columns(bool measure = false) {
        const float width = viewport->GetClientWidth();
        const bool clipped = width > 0 && viewport->GetScrollWidth() > width;
        const bool compact = width > 0 && width < 10 * pitch;
        const bool wrap = compact || clipped || detailed_count();
        const bool wrapping_changed = wrap != toolbar->IsClassSet("wrap");
        const bool fitted = pane && (measure || wrapping_changed) && fit_toolbar(wrap);
        if (fitted || clipped != pan->IsClassSet("visible") || compact != pan->IsClassSet("compact") ||
                wrapping_changed) {
            toolbar->SetClass("wrap", wrap);
            pan->SetClass("visible", clipped);
            pan->SetClass("compact", compact);
            captions.attribute(filter, "placeholder", compact ? message("Filter") : message("Filter rows"));
            root->GetOwnerDocument()->UpdateDocument();
        }
        const bool resized = set_px(header, "width", viewport->GetClientWidth());
        const float left = viewport->GetScrollLeft();
        header->SetScrollLeft(left);
        if (!clipped) return resized;
        const auto disable = [](Rml::Element* button, bool disabled) {
            if (button->HasAttribute("disabled") == disabled) return;
            if (disabled) button->SetAttribute("disabled", true);
            else button->RemoveAttribute("disabled");
        };
        disable(previous_columns, left <= 0.f);
        disable(next_columns, left >= viewport->GetScrollWidth() - viewport->GetClientWidth());
        return resized;
    }

    void pan_columns(bool right, bool edge) {
        const auto width = viewport->GetClientWidth();
        const auto end = std::max(0.f, viewport->GetScrollWidth() - width);
        const auto step = std::max(1.f, width - pitch);
        const auto next = edge ? (right ? end : 0.f) : viewport->GetScrollLeft() + (right ? step : -step);
        viewport->SetScrollLeft(std::clamp(next, 0.f, end));
        sync_columns();
    }

    void reveal_column(Rml::Element* cell) {
        if (!cell || cell->GetParentNode() != headers) return;
        const auto index = column_headers.at(cell->GetAttribute<Rml::String>("data-sort", "")).index;
        const float left = std::accumulate(scaled_widths.begin(), scaled_widths.begin() + index, 0.f);
        const float visible = viewport->GetClientWidth();
        const float scroll = viewport->GetScrollLeft();
        if (left < scroll) viewport->SetScrollLeft(left);
        else if (left + scaled_widths[index] > scroll + visible)
            viewport->SetScrollLeft(std::min(left, left + scaled_widths[index] - visible));
        sync_columns();
    }

    void set_cell_width(Rml::Element* cell, std::size_t index) const {
        const float width = scaled_widths[index];
        set_px(cell, "width", width);
        if (index == 0 && cell->IsClassSet("with-badge"))
            set_px(cell->GetLastChild(), "max-width", std::max(0.f, width * 0.5f - cell_inset));
    }

    void resize_column(ColumnHeader& entry, int delta) {
        const auto index = entry.index;
        const float base = default_width(snapshot.columns[index]);
        const auto previous = entry.width_dp.value_or(base);
        if (!delta) entry.width_dp.reset();
        else entry.width_dp = std::clamp(std::round(previous) + delta, std::min(32.f, base), std::max(4096.f, base));
        if (previous == entry.width_dp.value_or(base)) return;
        set_header_width(entry);
        update_extent();
        if (first != no_index) {
            for (int i = 0; i < content->GetNumChildren(); ++i)
                set_cell_width(content->GetChild(i)->GetChild(static_cast<int>(index)), index);
        }
        root->GetOwnerDocument()->UpdateDocument();
        geometry_changed = false;
        reveal_column(entry.cell);
    }

    void rebuild_header(bool new_view = false) {
        const auto* focused = root->GetContext()->GetFocusElement();
        Rml::Element* restore_focus = nullptr;
        for (auto it = column_headers.begin(); it != column_headers.end();) {
            if (std::any_of(snapshot.columns.begin(), snapshot.columns.end(),
                    [&](const TableColumn& column) { return column.id == it->first; })) {
                ++it;
            } else {
                headers->RemoveChild(it->second.cell);
                it = column_headers.erase(it);
            }
        }
        scaled_widths.resize(snapshot.columns.size());
        std::size_t index = 0;
        for (const auto& column : snapshot.columns) {
            auto [entry, created] = column_headers.try_emplace(column.id);
            if (created) {
                auto* cell = view_elements::append(*headers, "button", "rv-table-cell");
                entry->second.cell = cell;
                auto* label = view_elements::append(*cell, "span", "rv-table-text");
                entry->second.label = static_cast<Rml::ElementText*>(
                    label->AppendChild(label->GetOwnerDocument()->CreateTextNode("")));
                cell->SetAttribute("role", "columnheader");
                cell->SetAttribute("data-sort", column.id);
                cell->SetAttribute("aria-keyshortcuts", "ArrowLeft ArrowRight Home Control+ArrowLeft Control+ArrowRight");
                cell->AddEventListener("focus", this);
            }
            if (new_view) entry->second.width_dp.reset();
            auto* cell = entry->second.cell;
            if (const auto label = localize(column.label); entry->second.label->GetText() != label)
                entry->second.label->SetText(std::string(label));
            cell->SetClass("numeric", column.numeric);
            const auto name = column_name(column);
            cell->SetAttribute("aria-label", column.sortable ? name :
                localize("Reset {column} width", {{"column", name}}));
            entry->second.index = index;
            update_sort(entry->second);
            auto* position = headers->GetChild(static_cast<int>(index++));
            if (position != cell) {
                if (focused == cell) restore_focus = cell;
                headers->InsertBefore(headers->RemoveChild(cell), position);
            }
            set_header_width(entry->second);
        }
        update_extent();
        if (restore_focus) restore_focus->Focus();
    }

    const TableRow* row_at(std::size_t i) const {
        if (i < snapshot.query.offset || i - snapshot.query.offset >= snapshot.rows.size()) return nullptr;
        return &snapshot.rows[i - snapshot.query.offset];
    }

    std::size_t primary_index() const {
        if (snapshot.primary_id.empty()) return no_index;
        const auto match = std::find_if(snapshot.rows.begin(), snapshot.rows.end(), [&](const TableRow& row) {
            return row.id == snapshot.primary_id;
        });
        return match == snapshot.rows.end() ? no_index : snapshot.query.offset + (match - snapshot.rows.begin());
    }

    std::size_t active_index() const {
        if (pending != no_index) return pending;
        return cursor == no_index ? primary_index() : cursor;
    }

    void reveal_index(std::size_t index, float height) {
        const float y = static_cast<float>(index) * pitch;
        const float scroll = viewport->GetScrollTop();
        resetting = true;
        if (y < scroll) viewport->SetScrollTop(y);
        else if (y + pitch > scroll + height) viewport->SetScrollTop(y + pitch - height);
        resetting = false;
    }

    void mark_cursor(std::size_t index) {
        // Only the intersection of the visible window and the loaded page is mounted.
        auto* line = first <= index && index < last && row_at(index) ?
            content->GetChild(static_cast<int>(index - std::max(first, snapshot.query.offset))) : nullptr;
        viewport->SetClass("has-cursor", line != nullptr);
        if (cursor_line == line) return;
        Rml::ElementPtr outline;
        if (cursor_line) {
            cursor_line->SetClass("cursor", false);
            outline = cursor_line->RemoveChild(cursor_line->GetLastChild());
        }
        cursor_line = line;
        if (line) {
            line->SetClass("cursor", true);
            if (outline) line->AppendChild(std::move(outline));
            else view_elements::append(*line, "div", "rv-table-outline");
        }
    }

    void layout() {
        if (!root) return;
        auto* context = root->GetContext();
        if (!context) return;
        const float ratio = context->GetDensityIndependentPixelRatio();
        const float next_pitch = std::max(1.f, std::round(design_metric(*root, "--size-row") * ratio));
        const bool rescale = pitch != next_pitch || density != ratio;
        const float top = rescale && pitch > 0.f ? viewport->GetScrollTop() / pitch : 0.f;
        if (rescale) {
            pitch = next_pitch;
            density = ratio;
            first = last = no_index;
            rebuild_header();
            set_px(header, "height", pitch);
            // In a short mount, scroll the whole pane before sacrificing the last usable data row.
            if (pane) set_px(viewport->GetParentNode(), "min-height", pitch + design_metric(*root, "--size-scrollbar") * ratio);
        }
        const float padding = design_metric(*root, "--space-icon");
        cell_inset = (padding + design_metric(*root, "--border-width")) * ratio;
        set_px(filter, "padding-left", (padding + design_metric(*root, "--size-icon-s") +
            design_metric(*root, "--space-2")) * ratio);
        const bool extent_changed = set_px(content, "height", static_cast<float>(snapshot.total_rows) * pitch);
        const bool measure = rescale || geometry_changed;
        if (extent_changed || scroll_to || measure) {
            resetting = true;
            root->GetOwnerDocument()->UpdateDocument();
            geometry_changed = false;
            if (scroll_to) viewport->SetScrollTop(static_cast<float>(*std::exchange(scroll_to, {})) * pitch);
            else if (rescale) viewport->SetScrollTop(top * pitch);
            resetting = false;
        }
        const bool resized = sync_columns(measure);
        if (resized || first == no_index) reveal_column(context->GetFocusElement());
        const float height = viewport->GetClientHeight();
        if (height <= 0.f) return;
        const float previous = std::exchange(viewport_height, height);
        if (pane && height < previous) {
            // A wrapped toolbar or a docking change can push the active row below the fold.
            // Keep it in view only if the user hadn't scrolled away from it.
            const auto index = active_index();
            if (index != no_index) {
                const float y = static_cast<float>(index) * pitch - viewport->GetScrollTop();
                if (y >= 0 && y < previous && y + pitch > height) reveal_index(index, height);
            }
        }
        const auto start = std::min(snapshot.total_rows, static_cast<std::size_t>(viewport->GetScrollTop() / pitch));
        const auto count = static_cast<std::size_t>(std::ceil(height / pitch)) + 1;
        const auto end = start + std::min(snapshot.total_rows - start, count);
        if (start != first || end != last) {
            first = start;
            last = end;
            if (cursor_line) {
                cursor_line->SetClass("cursor", false);
                if (auto* last_child = cursor_line->GetLastChild();
                        last_child && last_child->IsClassSet("rv-table-outline"))
                    cursor_line->RemoveChild(last_child);
                cursor_line = nullptr;
            }
            if (mounted_cols != snapshot.columns.size()) {
                view_elements::clear(*content);
                mounted_cols = snapshot.columns.size();
            }
            const auto update_row = [&](Rml::Element* line, std::size_t i, const TableRow& row) {
                line->SetClass("selected", row.selected);
                line->SetAttribute("aria-rowindex", std::to_string(i + 2));
                line->SetAttribute("aria-selected", row.selected ? "true" : "false");
                line->SetAttribute("data-row", std::to_string(i));
                line->SetAttribute("data-row-id", row.id);
                set_px(line, "top", static_cast<float>(i) * pitch);
                set_px(line, "height", pitch);
                for (std::size_t j = 0; j < snapshot.columns.size(); ++j) {
                    auto* cell = line->GetChild(static_cast<int>(j));
                    if (!cell) continue;
                    cell->SetClass("numeric", snapshot.columns[j].numeric);
                    const bool badge = j == 0 && !row.badge.empty();
                    const std::string label = j < row.cells.size() ? row.cells[j].text : std::string();
                    cell->SetClass("with-badge", badge);
                    if (cell->GetAttribute<Rml::String>("title", "") != label)
                        cell->SetAttribute("title", label);
                    if (!badge) {
                        auto* existing_text = cell->GetNumChildren() == 1
                            ? rmlui_dynamic_cast<Rml::ElementText*>(cell->GetFirstChild())
                            : nullptr;
                        if (existing_text) {
                            if (existing_text->GetText() != label) existing_text->SetText(label);
                        } else {
                            while (auto* ch = cell->GetFirstChild()) cell->RemoveChild(ch);
                            if (j < row.cells.size() || !label.empty())
                                cell->AppendChild(cell->GetOwnerDocument()->CreateTextNode(label));
                        }
                    } else {
                        auto* span_text = cell->GetNumChildren() == 2 ? cell->GetChild(0) : nullptr;
                        auto* span_badge = cell->GetNumChildren() == 2 ? cell->GetChild(1) : nullptr;
                        auto* text_node = span_text && span_text->IsClassSet("rv-table-text") &&
                                span_text->GetNumChildren() == 1
                            ? rmlui_dynamic_cast<Rml::ElementText*>(span_text->GetFirstChild())
                            : nullptr;
                        auto* badge_node = span_badge && span_badge->IsClassSet("rv-table-badge") &&
                                span_badge->GetNumChildren() == 1
                            ? rmlui_dynamic_cast<Rml::ElementText*>(span_badge->GetFirstChild())
                            : nullptr;
                        if (text_node && badge_node) {
                            if (text_node->GetText() != label) text_node->SetText(label);
                            if (badge_node->GetText() != row.badge) badge_node->SetText(row.badge);
                            if (span_badge->GetAttribute<Rml::String>("title", "") != row.badge)
                                span_badge->SetAttribute("title", row.badge);
                        } else {
                            while (auto* ch = cell->GetFirstChild()) cell->RemoveChild(ch);
                            auto* text = view_elements::append(*cell, "span", "rv-table-text");
                            text->AppendChild(text->GetOwnerDocument()->CreateTextNode(label));
                            view_elements::append(*cell, "span", "rv-table-badge", row.badge)
                                ->SetAttribute("title", row.badge);
                        }
                    }
                    set_cell_width(cell, j);
                }
            };
            std::size_t slot = 0;
            for (std::size_t i = start; i < end; ++i) {
                const auto* row = row_at(i);
                if (!row) continue;
                Rml::Element* line = slot < static_cast<std::size_t>(content->GetNumChildren())
                    ? content->GetChild(static_cast<int>(slot)) : nullptr;
                if (!line) {
                    line = view_elements::append(*content, "div", "rv-table-row");
                    line->SetClass("rv-table-line", true);
                    line->SetAttribute("role", "row");
                    for (std::size_t j = 0; j < snapshot.columns.size(); ++j) {
                        auto* cell = view_elements::append(*line, "div", "rv-table-cell");
                        cell->SetAttribute("role", "gridcell");
                        cell->SetClipArea(Rml::BoxArea::Content);
                    }
                }
                update_row(line, i, *row);
                ++slot;
            }
            while (static_cast<std::size_t>(content->GetNumChildren()) > slot)
                content->RemoveChild(content->GetLastChild());
            mark_cursor(active_index());
            describe_empty();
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
        if (requested == offset || pending_query) return;
        requested = offset;
        auto query = snapshot.query;
        query.offset = offset;
        query.limit = std::max(query.limit, count * 3);
        send({}, query);
    }

    void select(std::size_t index, bool ctrl, bool shift) {
        if (const auto* row = row_at(index)) {
            cursor = index;
            mark_cursor(index);
            send(row->id, snapshot.query, ctrl, shift);
        }
    }

    std::string accessibility_id() const {
        return "host/table/" + std::to_string(snapshot.view_id.size()) + ":" + snapshot.view_id;
    }

    void describe_controls(AccessibilityFrame& frame, float ratio, const std::string& owner, Rect clip) const;
    bool submit_accessibility(const AccessibilityRequest& request, const std::string& owner);

    void ProcessEvent(Rml::Event& event) override {
        if (resetting) return;
        if (event.GetType() == "scroll") return layout();
        if (event.GetType() == "focus") return reveal_column(event.GetTargetElement());
        if (event.GetType() == "change" && event.GetTargetElement() == filter) {
            auto next = query();
            next.filter_text = filter->GetValue();
            return change_query(std::move(next));
        }
        const bool ctrl = event.GetParameter<bool>("ctrl_key", false) || event.GetParameter<bool>("meta_key", false);
        const bool shift = event.GetParameter<bool>("shift_key", false);
        if (event.GetType() == "click") {
            for (auto* button : {previous_columns, next_columns}) {
                if (!belongs_to(event.GetTargetElement(), button)) continue;
                if (!pan->IsClassSet("visible") || button->HasAttribute("disabled")) return;
                viewport->Focus();
                return pan_columns(button == next_columns, false);
            }
            if (belongs_to(event.GetTargetElement(), clear)) {
                filter->Focus();
                return set_filter("");
            }
            if (auto* column = view_elements::find_target(event, root.get(), "data-sort")) {
                const auto id = column->GetAttribute<Rml::String>("data-sort", "");
                auto& entry = column_headers.at(id);
                if (!snapshot.columns[entry.index].sortable) return resize_column(entry, 0);
                auto next = query();
                next.ascending = next.sort_column != id || !next.ascending;
                next.sort_column = id;
                change_query(std::move(next));
            } else if (auto* row = view_elements::find_target(event, root.get(), "data-row")) {
                viewport->Focus();
                pending = no_index;
                select(static_cast<std::size_t>(std::stoull(row->GetAttribute<Rml::String>("data-row", "0"))), ctrl, shift);
            }
            return;
        }
        if (event.GetType() != "keydown") return;
        const int key = event.GetParameter<int>("key_identifier", 0);
        if (event.GetTargetElement() == filter && key == Rml::Input::KI_ESCAPE && !query().filter_text.empty()) {
            event.StopPropagation();
            return set_filter("");
        }
        const bool horizontal = key == Rml::Input::KI_LEFT || key == Rml::Input::KI_RIGHT;
        const bool alt = event.GetParameter<bool>("alt_key", false);
        if (event.GetTargetElement() == viewport && horizontal && !alt && pan->IsClassSet("visible")) {
            event.StopPropagation();
            return pan_columns(key == Rml::Input::KI_RIGHT, ctrl);
        }
        if (auto* column = view_elements::find_target(event, root.get(), "data-sort")) {
            if (alt || (!horizontal && (ctrl || key != Rml::Input::KI_HOME))) return;
            if (ctrl) {
                event.StopPropagation();
                (key == Rml::Input::KI_LEFT ? headers->GetFirstChild() : headers->GetLastChild())->Focus();
                return;
            }
            event.StopPropagation();
            const int step = shift ? 1 : 8;
            auto& entry = column_headers.at(column->GetAttribute<Rml::String>("data-sort", ""));
            return resize_column(entry, key == Rml::Input::KI_HOME ? 0 : key == Rml::Input::KI_LEFT ? -step : step);
        }
        if (event.GetTargetElement() != viewport || !snapshot.total_rows || pitch <= 0.f || first == no_index) return;
        if (key == Rml::Input::KI_SPACE || key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER) {
            const auto target_idx = active_index();
            if (target_idx == no_index) return;
            event.StopPropagation();
            select(target_idx, ctrl, shift);
            return;
        }
        const auto current = active_index();
        const auto end = snapshot.total_rows - 1;
        auto index = std::min(current == no_index ? first : current, end);
        const float height = std::max(pitch, viewport->GetClientHeight());
        const auto page = static_cast<std::size_t>(std::ceil(height / pitch));
        switch (key) {
        case Rml::Input::KI_HOME: index = 0; break;
        case Rml::Input::KI_END: index = end; break;
        case Rml::Input::KI_PRIOR: index -= std::min(page, index); break;
        case Rml::Input::KI_NEXT: index += std::min(page, end - index); break;
        case Rml::Input::KI_UP: if (current != no_index && index) --index; break;
        case Rml::Input::KI_DOWN: if (current != no_index && index < end) ++index; break;
        default: return;
        }
        event.StopPropagation();
        if (pane) viewport->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        reveal_index(index, height);
        if (ctrl) {
            pending = no_index;
            cursor = index;
            mark_cursor(index);
        } else {
            pending = index;
            pending_ctrl = ctrl;
            pending_shift = shift;
        }
        layout();
    }
};

TableView::TableView(Rml::Element& parent, Interaction callback)
    : impl_(std::make_unique<Impl>(parent, std::move(callback))) {}
TableView::~TableView() = default;
void TableView::update(const TableSnapshot& snapshot) { impl_->update(snapshot); }
void TableView::layout() { impl_->layout(); }
bool TableView::focus() { return impl_->root && impl_->viewport->Focus(); }

void TableView::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    const auto& p = *impl_;
    if (frame.modal || !p.root || !p.root->IsVisible(true)) return;
    const auto root = p.accessibility_id();
    const auto box = element_rect(p.root.get(), framebuffer_scale);
    frame.controls.emplace_back(root, "", std::string(localize("Table")), AccessibleRole::Group, box);
    p.describe_controls(frame, framebuffer_scale, root, box);
}

void TableView::Impl::describe_controls(AccessibilityFrame& frame, float framebuffer_scale, const std::string& root,
        Rect pane) const {
    const auto& p = *this;
    const auto clipped = [&](Rml::Element* element) { return intersect(pane, element_rect(element, framebuffer_scale)); };
    const auto clip = clipped(p.header);
    const auto* focused = p.root->GetContext()->GetFocusElement();
    auto& filter = frame.controls.emplace_back(root + "/filter", root, std::string(localize("Filter rows")), AccessibleRole::Edit,
        clipped(p.filter));
    filter.focusable = true;
    filter.value = p.filter->GetValue();
    if (focused == p.filter) frame.focused = filter.id;
    if (!p.query().filter_text.empty()) {
        auto& clear = frame.controls.emplace_back(root + "/clear", root, std::string(localize("Clear filter")), AccessibleRole::Button,
            clipped(p.clear));
        clear.focusable = clear.invokable = true;
        clear.help = "Escape";
        if (focused == p.clear) frame.focused = clear.id;
    }
    if (p.pan->IsClassSet("visible")) {
        for (auto* button : {p.previous_columns, p.next_columns}) {
            const auto id = root + (button == p.previous_columns ? "/previous-columns" : "/next-columns");
            auto& control = frame.controls.emplace_back(id, root, button->GetAttribute<Rml::String>("aria-label", ""),
                AccessibleRole::Button, clipped(button));
            control.enabled = control.invokable = control.focusable = !button->HasAttribute("disabled");
            control.help = button->GetAttribute<Rml::String>("data-help", "");
            if (focused == button) frame.focused = id;
        }
    }
    for (const auto& column : p.snapshot.columns) {
        const auto& entry = p.column_headers.at(column.id);
        auto& control = frame.controls.emplace_back(root + "/column/" + column.id, root,
            entry.cell->GetAttribute<Rml::String>("aria-label", ""), AccessibleRole::Button,
            intersect(clip, element_rect(entry.cell, framebuffer_scale)));
        control.focusable = control.invokable = true;
        control.help = entry.cell->GetAttribute<Rml::String>("title", "");
        if (entry.indicator)
            control.help.append(". ").append(p.query().ascending ? localize("Sorted ascending") :
                localize("Sorted descending"));
        const auto pixels = std::lround(entry.width_dp.value_or(default_width(column)));
        control.value = localize("column width: {pixels} pixels", {{"pixels", std::to_string(pixels)}});
        if (focused == entry.cell) {
            frame.focused = control.id;
            frame.controls.emplace_back(root + "/width", root, column_width(column, pixels),
                AccessibleRole::Status, control.bounds).live = true;
        }
    }
    if (!p.status_text->GetText().empty()) {
        frame.controls.emplace_back(root + "/count", root, p.status_text->GetText(), AccessibleRole::Status,
            clipped(p.status)).live = true;
    }
    const auto grid = root + "/grid";
    const auto bounds = intersect(pane, client_rect(p.viewport, framebuffer_scale));
    auto& list = frame.controls.emplace_back(grid, root, std::string(localize("Rows")), AccessibleRole::List, bounds);
    list.multiple = list.focusable = true;
    if (p.pan->IsClassSet("visible")) list.help = localize(pan_help);
    if (focused == p.viewport) frame.focused = grid;
    if (p.empty->IsClassSet("visible"))
        frame.controls.emplace_back(root + "/empty", grid, p.empty_text->GetText(), AccessibleRole::Status, bounds).live = true;
    for (std::size_t i = std::max(p.first, p.snapshot.query.offset); i < p.last; ++i) {
        const auto* row = p.row_at(i);
        if (!row) break;
        auto* line = p.content->GetChild(static_cast<int>(i - std::max(p.first, p.snapshot.query.offset)));
        const auto box = intersect(bounds, element_rect(line, framebuffer_scale));
        if (box.width <= 0 || box.height <= 0) continue;
        std::string label;
        for (const auto& cell : row->cells) {
            if (!label.empty()) label += ", ";
            label += cell.text;
        }
        if (!row->badge.empty()) label += " " + row->badge;
        auto& item = frame.controls.emplace_back(root + "/row/" + row->id, grid, std::move(label),
            AccessibleRole::ListItem, box);
        item.focusable = true;
        item.invokable = bool(p.interact);
        item.selected = row->selected;
        if (focused == p.viewport && line == p.cursor_line) frame.focused = item.id;
    }
}

bool TableView::accessibility_request(const AccessibilityRequest& request) {
    return impl_->root && impl_->root->IsVisible(true) && impl_->submit_accessibility(request, impl_->accessibility_id());
}

bool TableView::Impl::submit_accessibility(const AccessibilityRequest& request, const std::string& root) {
    auto& p = *this;
    if (request.id == root + "/filter") {
        if (request.action == AccessibleAction::Focus) return p.filter->Focus(true);
        if (request.action != AccessibleAction::SetValue || request.value.find_first_of("\r\n\t") != std::string::npos)
            return false;
        p.set_filter(request.value);
        return true;
    }
    if (request.id == root + "/clear" && !p.query().filter_text.empty()) {
        if (request.action == AccessibleAction::Focus) return p.clear->Focus(true);
        if (request.action != AccessibleAction::Invoke) return false;
        p.clear->DispatchEvent("click", {});
        return true;
    }
    if (p.pan->IsClassSet("visible")) {
        for (auto* button : {p.previous_columns, p.next_columns}) {
            if (request.id != root + (button == p.previous_columns ? "/previous-columns" : "/next-columns")) continue;
            if (button->HasAttribute("disabled")) return false;
            if (request.action == AccessibleAction::Focus) return button->Focus(true);
            if (request.action != AccessibleAction::Invoke) return false;
            button->DispatchEvent("click", {});
            return true;
        }
    }
    if (request.id == root + "/grid") return request.action == AccessibleAction::Focus && p.viewport->Focus(true);
    const std::string_view id = request.id;
    const auto rows = root + "/row/";
    if (id.substr(0, rows.size()) == rows) {
        for (auto i = std::max(p.first, p.snapshot.query.offset); i < p.last; ++i) {
            const auto* row = p.row_at(i);
            if (!row) break;
            if (row->id != id.substr(rows.size())) continue;
            if (request.action == AccessibleAction::Focus) {
                p.pending = no_index;
                p.cursor = i;
                p.mark_cursor(i);
                p.cursor_line->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
                return p.viewport->Focus(true);
            }
            const bool toggle = request.action == AccessibleAction::AddSelection ||
                request.action == AccessibleAction::RemoveSelection;
            if (!p.interact || (toggle ? row->selected == (request.action == AccessibleAction::AddSelection) :
                    request.action != AccessibleAction::Invoke && request.action != AccessibleAction::Select)) return false;
            p.pending = no_index;
            p.select(i, toggle, false);
            return true;
        }
        return false;
    }
    const auto prefix = root + "/column/";
    if (id.substr(0, prefix.size()) != prefix) return false;
    const auto entry = p.column_headers.find(id.substr(prefix.size()));
    if (entry == p.column_headers.end()) return false;
    auto* cell = entry->second.cell;
    if (request.action == AccessibleAction::Focus) return cell->Focus(true);
    if (request.action != AccessibleAction::Invoke) return false;
    cell->DispatchEvent("click", {});
    return true;
}

struct TablePane::Impl final : MountedPane {
    PaneToolbar toolbar;
    TableView table;
    std::string owner;
    float width = 0, height = 0;

    Impl(Workbench& host, TableView::Interaction on_table, std::function<void(std::string_view)> on_action)
        : MountedPane(document(host), PaneOverflow::Auto), toolbar(*root(), std::move(on_action)),
          table(*root(), std::move(on_table)) {
        root()->SetClass("rv-table-pane", true);
        table.impl_->pane = root();
        attach(host);
    }

    void relayout() {
        auto& view = *table.impl_;
        view.geometry_changed = true;
        if (visible && view.initialized) view.layout();
    }

    void blur() override {
        MountedPane::blur();
        table.impl_->pending = no_index;
    }

    void scroll_wheel(float wheel, int) override {
        auto& view = *table.impl_;
        auto* hover = root()->GetContext()->GetHoverElement();
        const bool grid = belongs_to(hover, view.viewport) || belongs_to(hover, view.header);
        // RmlUi targets only the innermost scroller, even for horizontal-only overflow. Expose the
        // grid first on the way down, then hand unused travel back to the pane on the way up.
        float remaining = std::round(-wheel * 3 * view.pitch);
        const auto scroll = [&](Rml::Element* element) {
            const float top = element->GetScrollTop();
            element->SetScrollTop(top + remaining);
            remaining -= element->GetScrollTop() - top;
        };
        if (remaining > 0) scroll(root());
        if (grid && remaining != 0) scroll(view.viewport);
        if (remaining < 0) scroll(root());
    }

    void describe_accessibility(AccessibilityFrame& frame, float ratio) const override {
        if (frame.modal || !visible || owner.empty()) return;
        root()->GetOwnerDocument()->UpdateDocument();
        if (!root()->IsVisible(true)) return;
        const auto clip = client_rect(root(), ratio);
        if (clip.width <= 0 || clip.height <= 0) return;
        frame.controls.emplace_back(owner, "", std::string(localize("Table")), AccessibleRole::Group, element_rect(root(), ratio));
        toolbar.describe_accessibility(frame, ratio, owner, clip);
        table.impl_->describe_controls(frame, ratio, owner, clip);
    }

    bool accessibility_request(const AccessibilityRequest& request) override {
        if (!interactive() || owner.empty() || request.id.compare(0, owner.size(), owner) ||
                request.id.size() <= owner.size() || request.id[owner.size()] != '/' || !root()->IsVisible(true))
            return false;
        if (request.action == AccessibleAction::Focus) {
            workbench->clear_focus();
            workbench->set_focus_origin(FocusOrigin::Keyboard);
        }
        const bool accepted = toolbar.accessibility_request(request, owner) ||
            table.impl_->submit_accessibility(request, owner);
        if (accepted && request.action == AccessibleAction::Focus)
            root()->GetContext()->GetFocusElement()->ScrollIntoView(Rml::ScrollAlignment::Adaptive);
        return accepted;
    }
};

TablePane::TablePane(Workbench& host, TableView::Interaction on_table, std::function<void(std::string_view)> on_action)
    : impl_(std::make_unique<Impl>(host, std::move(on_table), std::move(on_action))) {}

TablePane::~TablePane() { impl_->detach(); }

void TablePane::set_visible(bool visible) {
    auto& p = *impl_;
    if (p.visible == visible || !p.root()) return;
    p.set_visible(visible);
    if (visible) p.relayout();
}

void TablePane::place(Rect bounds, float ratio) {
    auto& p = *impl_;
    if (!p.place(bounds, ratio)) return;
    const float width = bounds.width * ratio, height = bounds.height * ratio;
    if (width == p.width && height == p.height) return;
    p.width = width;
    p.height = height;
    p.relayout();
}

void TablePane::set_toolbar(const std::vector<ActionBarItem>& sources, const std::vector<ActionBarItem>& actions,
        std::string_view summary) {
    auto& p = *impl_;
    if (!p.root() || !p.toolbar.update(sources, actions, summary)) return;
    p.cancel_press();
    p.relayout();
}

void TablePane::update(const TableSnapshot& snapshot, std::string_view label, std::string_view empty_message) {
    auto& p = *impl_;
    if (p.table.impl_->update(snapshot, label, empty_message)) {
        p.cancel_press();
        p.owner = "table/" + std::to_string(view_elements::next_overlay_session());
    }
}

void TablePane::reveal_primary() {
    auto& p = *impl_;
    if (!p.visible) return;
    auto& view = *p.table.impl_;
    const auto index = view.primary_index();
    if (index == no_index) return;
    p.cancel_press();
    view.pending = no_index;
    view.cursor = index;
    view.reveal_index(index, std::max(view.pitch, view.viewport->GetClientHeight()));
    view.layout();
    view.mark_cursor(index);
    view.viewport->ScrollIntoView(Rml::ScrollAlignment::Nearest);
}

void TablePane::focus() { impl_->focus(impl_->table.impl_->viewport); }
void TablePane::blur() { impl_->blur(); }
bool TablePane::keyboard_active() const { return impl_->keyboard_active(); }
bool TablePane::input(const QuickPickInput& input) { return impl_->input(input); }
std::optional<Rect> TablePane::caret() const { return impl_->caret(); }

void TablePane::describe_accessibility(AccessibilityFrame& frame, float ratio) const {
    impl_->describe_accessibility(frame, ratio);
}

bool TablePane::accessibility_request(const AccessibilityRequest& request) {
    return impl_->accessibility_request(request);
}

}
