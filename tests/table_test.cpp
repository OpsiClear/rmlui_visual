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
