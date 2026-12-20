#include <rmlui_visual/search_text.hpp>
#include <rmlui_visual/table.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {

TableModel::TableModel(std::string view_id) : view_id_(std::move(view_id)) {}

void TableModel::set_columns(std::vector<TableColumn> columns) {
    columns_ = std::move(columns);
    rebuild_order();
}

void TableModel::set_rows(std::vector<TableRow> rows) {
    row_ids_.clear();
    row_ids_.reserve(rows.size());
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const TableRow& row) {
        return row.id.empty() || !row_ids_.insert(row.id).second;
    }), rows.end());
    selected_ids_.erase(std::remove_if(selected_ids_.begin(), selected_ids_.end(), [&](const std::string& id) {
        return !row_ids_.count(id);
    }), selected_ids_.end());
    std::unordered_set<std::string> selected_set(selected_ids_.begin(), selected_ids_.end());
    for (const auto& row : rows) {
        if (row.selected && selected_set.insert(row.id).second) selected_ids_.push_back(row.id);
    }
    if (!selected_set.count(primary_id_)) primary_id_ = selected_ids_.empty() ? std::string{} : selected_ids_.front();
    if (!row_ids_.count(anchor_id_)) anchor_id_ = primary_id_;
    rows_ = std::move(rows);
    rebuild_order();
}

void TableModel::set_query(TableQuery query) {
    query_ = std::move(query);
    rebuild_order();
}

bool TableModel::is_selected(std::string_view id) const {
    return std::find(selected_ids_.begin(), selected_ids_.end(), id) != selected_ids_.end();
}

void TableModel::rebuild_order() {
    order_.clear();
    const auto filter = fold_search_text(query_.filter_text);
    const auto terms = search_words(filter);
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (terms.empty()) {
            order_.push_back(i);
            continue;
        }
        const auto& row = rows_[i];
        auto text = fold_search_text(row.id + " " + row.badge);
        for (const auto& cell : row.cells) {
            text += ' ';
            text += fold_search_text(cell.text);
        }
        if (std::all_of(terms.begin(), terms.end(), [&](auto term) { return text.find(term) != text.npos; }))
            order_.push_back(i);
    }
    const auto column = std::find_if(columns_.begin(), columns_.end(), [&](const TableColumn& item) {
        return item.id == query_.sort_column && item.sortable;
    });
    if (!query_.sort_column.empty() && column != columns_.end()) {
        const auto index = static_cast<std::size_t>(column - columns_.begin());
        std::vector<std::string> keys(rows_.size());
        std::vector<std::optional<double>> numbers(rows_.size());
        for (const auto i : order_) {
            if (index >= rows_[i].cells.size()) continue;
            const auto& cell = rows_[i].cells[index];
            if (column->numeric) {
                if (cell.numeric_value && std::isfinite(*cell.numeric_value)) numbers[i] = cell.numeric_value;
            } else {
                keys[i] = fold_search_text(cell.text);
            }
        }
        std::sort(order_.begin(), order_.end(), [&](std::size_t a, std::size_t b) {
            if (column->numeric) {
                if (numbers[a].has_value() != numbers[b].has_value()) return numbers[a].has_value();
                if (numbers[a] != numbers[b])
                    return query_.ascending ? numbers[a] < numbers[b] : numbers[b] < numbers[a];
            } else if (keys[a] != keys[b]) {
                return query_.ascending ? keys[a] < keys[b] : keys[b] < keys[a];
            }
            return rows_[a].id < rows_[b].id;
        });
    }
    ++revision_;
}

void TableModel::set_selection(const std::vector<std::string>& ids, std::string_view primary) {
    if (ids.empty() || rows_.empty()) return clear_selection();
    if (primary == primary_id_ && primary == anchor_id_ && ids == selected_ids_) return;

    std::vector<std::string> selected;
    std::unordered_set<std::string_view> included;
    selected.reserve(std::min(ids.size(), rows_.size()));
    for (const auto& id : ids) {
        if (row_ids_.count(id) && included.insert(id).second) selected.push_back(id);
    }
    if (selected.empty()) return clear_selection();
    if (!included.count(primary)) primary = selected.back();
    if (primary == primary_id_ && primary == anchor_id_ && selected == selected_ids_) return;
    primary_id_ = primary;
    anchor_id_ = primary_id_;
    selected_ids_ = std::move(selected);
    ++revision_;
}

void TableModel::select(std::string_view row_id, bool ctrl, bool shift) {
    const auto find = [&](std::string_view id) {
        return std::find_if(order_.begin(), order_.end(), [&](auto index) { return rows_[index].id == id; });
    };
    const auto target = find(row_id);
    if (target == order_.end()) return;
    const auto& id = rows_[*target].id;
    const auto anchor = shift ? find(anchor_id_) : order_.end();
    if (anchor != order_.end()) {
        std::unordered_set<std::string> included;
        if (!ctrl) selected_ids_.clear();
        else included.insert(selected_ids_.begin(), selected_ids_.end());
        for (auto it = std::min(anchor, target); it <= std::max(anchor, target); ++it) {
            const auto& range_id = rows_[*it].id;
            if (included.insert(range_id).second) selected_ids_.push_back(range_id);
        }
        primary_id_ = id;
    } else {
        anchor_id_ = id;
        const auto selected = std::find(selected_ids_.begin(), selected_ids_.end(), id);
        if (ctrl && selected != selected_ids_.end()) {
            selected_ids_.erase(selected);
            if (primary_id_ == id) primary_id_ = selected_ids_.empty() ? std::string{} : selected_ids_.back();
        } else {
            if (!ctrl) selected_ids_.clear();
            selected_ids_.push_back(id);
            primary_id_ = id;
        }
    }
    ++revision_;
}

void TableModel::clear_selection() {
    if (selected_ids_.empty() && anchor_id_.empty()) return;
    selected_ids_.clear();
    primary_id_.clear();
    anchor_id_.clear();
    ++revision_;
}

TableSnapshot TableModel::snapshot() const {
    TableSnapshot result{view_id_, columns_, {}, order_.size(), rows_.size(), revision_, query_,
        selected_ids_, primary_id_, anchor_id_};
    const auto start = std::min(query_.offset, order_.size());
    const auto count = std::min(query_.limit, order_.size() - start);
    result.rows.reserve(count);
    const std::unordered_set<std::string> selected(selected_ids_.begin(), selected_ids_.end());
    for (auto i = start; i < start + count; ++i) {
        auto row = rows_[order_[i]];
        row.selected = selected.count(row.id) != 0;
        result.rows.push_back(std::move(row));
    }
    return result;
}

} // namespace rmlui_visual
