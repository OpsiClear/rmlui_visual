#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace rmlui_visual {

struct TableColumn {
    std::string id, label;
    bool numeric = false;
    bool sortable = true;
    float width_dp = 120.f;
};

struct TableCell {
    std::string text;
    std::optional<double> numeric_value;
};

struct TableRow {
    std::string id;
    std::vector<TableCell> cells;
    bool selected = false;
    std::string badge;
};

struct TableQuery {
    std::string sort_column, filter_text;
    bool ascending = true;
    std::size_t offset = 0;
    std::size_t limit = 100;
};

struct TableSnapshot {
    std::string view_id;
    std::vector<TableColumn> columns;
    std::vector<TableRow> rows;
    std::size_t total_rows = 0;
    std::size_t total_unfiltered = 0;
    std::uint64_t revision = 0;
    TableQuery query;
    std::vector<std::string> selected_ids;
    std::string primary_id, anchor_id;
};

class TableModel {
public:
    explicit TableModel(std::string view_id = {});

    void set_columns(std::vector<TableColumn> columns);
    void set_rows(std::vector<TableRow> rows);
    void set_query(TableQuery query);
    // Replace in host order, ignoring repeats and missing rows. The primary (or last remaining ID) anchors Shift.
    void set_selection(const std::vector<std::string>& ids, std::string_view primary);
    // Shift uses the complete filtered and sorted order. Ctrl+Shift adds that range.
    void select(std::string_view row_id, bool ctrl = false, bool shift = false);
    void clear_selection();
    TableSnapshot snapshot() const;

private:
    void rebuild_order();
    bool is_selected(std::string_view id) const;

    std::string view_id_;
    std::vector<TableColumn> columns_;
    std::vector<TableRow> rows_;
    std::unordered_set<std::string> row_ids_;
    TableQuery query_;
    std::vector<std::size_t> order_;
    std::vector<std::string> selected_ids_;
    std::string primary_id_, anchor_id_;
    std::uint64_t revision_ = 0;
};

} // namespace rmlui_visual
