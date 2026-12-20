#include <rmlui_visual/table.hpp>

#include "check.hpp"

#include <limits>
#include <vector>

using namespace rmlui_visual;

namespace {

TableModel example() {
    TableModel model("metrics");
    model.set_columns({{"label", "Label"}, {"score", "Score", true}});
    model.set_rows({
        {"c", {{"Stra\xc3\x9f" "e", {}}, {"Unknown", {}}}, false, "active"},
        {"a", {{"ALPHA", {}}, {"12", 12.0}}},
        {"b", {{"alpha", {}}, {"2", 2.0}}},
        {"d", {{"Cafe\xcc\x81", {}}, {"NaN", std::numeric_limits<double>::quiet_NaN()}}},
        {"e", {{"Last", {}}, {"Inf", std::numeric_limits<double>::infinity()}}},
        {"f", {{"Short", {}}}},
    });
    return model;
}

std::vector<std::string> ids(const TableSnapshot& snapshot) {
    std::vector<std::string> result;
    for (const auto& row : snapshot.rows) result.push_back(row.id);
    return result;
}

} // namespace

int main() {
    return run_cases("table_test", {
        {"unicode_and_total_counts", [] {
            auto model = example();
            model.set_query({"label", "STRASSE active"});
            auto snapshot = model.snapshot();
            check(ids(snapshot) == std::vector<std::string>{"c"}, "full fold and badge filtering");
            check(snapshot.total_rows == 1 && snapshot.total_unfiltered == 6, "filtered totals");
            model.set_query({"", "CAF\xc3\x89"});
            check(ids(model.snapshot()) == std::vector<std::string>{"d"}, "canonical equivalents");
            model.set_query({"label", "cafe"});
            check(model.snapshot().rows.empty(), "folding preserves accents");
        }},
        {"sorting_and_pages", [] {
            auto model = example();
            model.set_query({"score"});
            check(ids(model.snapshot()) == std::vector<std::string>({"b", "a", "c", "d", "e", "f"}), "numeric order");
            model.set_query({"score", "", false, 1, 2});
            auto snapshot = model.snapshot();
            check(ids(snapshot) == std::vector<std::string>({"b", "c"}), "descending page with missing last");
            check(snapshot.total_rows == 6 && snapshot.query.offset == 1, "page does not affect total");
            model.set_query({"label", "", false});
            check(ids(model.snapshot()) == std::vector<std::string>({"c", "f", "e", "d", "a", "b"}),
                "folded ties use ascending row IDs even when descending");
            model.set_query({"score", "", true, std::numeric_limits<std::size_t>::max(), 0});
            check(model.snapshot().rows.empty(), "out of range page");
        }},
        {"external_selection_preserves_query_and_sets_range_anchor", [] {
            auto model = example();
            model.set_query({"score", "alpha", true, 1, 1});
            model.select("a");
            const auto before = model.snapshot();
            model.set_selection({"missing", "b", "d", "b", "a"}, "b");
            const auto page = model.snapshot();
            check(page.revision > before.revision && page.selected_ids == std::vector<std::string>({"b", "d", "a"}) &&
                page.primary_id == "b" && page.anchor_id == "b", "external order includes filtered and off-page rows");
            check(page.total_rows == 2 && page.query.offset == 1 && page.query.filter_text == "alpha" &&
                page.query.sort_column == "score" && ids(page) == std::vector<std::string>{"a"} && page.rows[0].selected,
                "selection updates the sorted page without replacing the query");
            model.set_selection({"b", "d", "a", "missing"}, "b");
            check(model.snapshot().revision == page.revision, "unchanged effective selection does not echo a revision");
            model.select("a", false, true);
            const auto range = model.snapshot();
            check(range.selected_ids == std::vector<std::string>({"b", "a"}) && range.anchor_id == "b" &&
                range.primary_id == "a", "Shift uses the external primary in filtered order, not the current page");
            model.set_selection(range.selected_ids, range.primary_id);
            check(model.snapshot().anchor_id == "a", "an external change can reset only the range anchor");
            model.set_selection({"a", "b"}, "missing");
            const auto fallback = model.snapshot();
            check(fallback.primary_id == "b" && fallback.anchor_id == "b", "last present ID replaces a missing primary");
            model.set_selection({"missing"}, "missing");
            const auto cleared = model.snapshot();
            check(cleared.primary_id.empty() && cleared.anchor_id.empty() && cleared.selected_ids.empty() &&
                !cleared.rows[0].selected, "a selection outside the table clears every selection indicator");
        }},
        {"range_selection_across_pages", [] {
            auto model = example();
            model.set_query({"label", "", true, 0, 2});
            model.select("b");
            model.set_query({"label", "", true, 4, 2});
            model.select("f", false, true);
            auto page = model.snapshot();
            check(page.selected_ids == std::vector<std::string>({"b", "d", "e", "f"}), "range spans pages");
            check(page.anchor_id == "b" && page.primary_id == "f" && page.rows[0].selected && !page.rows[1].selected,
                "primary, anchor and page flags");
            model.select("c", true);
            model.select("e", true, true);
            auto selected = model.snapshot();
            check(selected.selected_ids.size() == 5 && selected.anchor_id == "c", "additive range");
            model.select("e", true);
            model.set_rows({{"c", {}}, {"f", {}}});
            selected = model.snapshot();
            check(selected.selected_ids == std::vector<std::string>({"f", "c"}), "source replacement prunes IDs");
            model.clear_selection();
            check(model.snapshot().revision > selected.revision && model.snapshot().selected_ids.empty(),
                "clear increments revision");
        }},
    });
}
