#include <rmlui_visual/collection.hpp>

#include "check.hpp"

using namespace rmlui_visual;

namespace {

CollectionFacets inventory() {
    const std::string area[]{"east", "west", "east", "west", "east", "west"};
    const std::string kind[]{"a:1", "b", "b", "a:1", "b", ""};
    const std::string state[]{"new", "new", "used", "used", "new", "new"};
    CollectionFacets facets;
    facets.reset(6, {
        {"area", "Area", [&](std::size_t i) -> std::string_view { return area[i]; },
            [&](std::size_t i) { return area[i]; }},
        {"kind", "Kind", [&](std::size_t i) -> std::string_view { return kind[i]; },
            [&](std::size_t i) { return kind[i].empty() ? "Unspecified" : i > 1 ? "Later" : "Same"; }},
        {"state", "State", [&](std::size_t i) -> std::string_view { return state[i]; },
            [&](std::size_t i) { return state[i]; }},
    });
    return facets;
}

const CollectionFacetChoice& choice(const CollectionFacets& facets, std::string_view id) {
    for (const auto& item : facets.choices())
        if (item.id == id) return item;
    throw std::runtime_error("Missing choice: " + std::string(id));
}

} // namespace

int main() {
    return run_cases("collection_test", {
        {"group order follows matching source indices, not captions", [] {
            auto facets = inventory();
            const auto& groups = facets.groups();
            check(groups.size() == 2 && groups[0].id == "area:east" &&
                groups[0].indices == std::vector<std::size_t>{0, 2, 4}, "noncontiguous source indices");
            check(facets.apply(choice(facets, "facet:filter:kind:b").id) && groups.size() == 2 &&
                groups[0].id == "area:west" && groups[0].indices == std::vector<std::size_t>{1} &&
                groups[1].indices == std::vector<std::size_t>{2, 4}, "filter can change first group");
            check(facets.apply("facet:group:kind") && groups.size() == 1 && groups[0].id == "kind:b" &&
                choice(facets, "facet:group:kind").checked && !choice(facets, "facet:group:area").checked,
                "changing grouping preserves the filter");
            check(facets.apply("facet:clear") && groups.size() == 3 && groups[0].id == "kind:a:1" &&
                groups[0].label == "Same" && groups[1].label == "Same" && groups[1].id == "kind:b" &&
                groups[2].id == "kind:" && facets.control().badge.empty(),
                "clear retains grouping, raw keys and first labels even when labels collide");
        }},
        {"counts exclude only the axis being refined", [] {
            auto facets = inventory();
            check(facets.apply("facet:filter:kind:b") && facets.apply("facet:filter:area:east") &&
                facets.control().badge == "2/6" && facets.control().detail == "east \xc2\xb7 Same",
                "filter summary counts the intersection in axis order");
            check(choice(facets, "facet:filter:area:west").detail == "1 match" &&
                choice(facets, "facet:filter:kind:a:1").detail == "1 match" &&
                choice(facets, "facet:filter:kind:b").detail == "2 matches" &&
                choice(facets, "facet:filter:state:new").detail == "1 match",
                "a row missing multiple filters cannot inflate alternatives on any axis");
            check(!facets.apply("facet:filter:kind:") && !facets.apply("facet:filter:kind:unknown") &&
                choice(facets, "facet:filter:kind:b").checked, "stale or unknown choices preserve selection");
            check(facets.apply("facet:filter:kind:a:1") && facets.control().badge == "1/6" &&
                facets.groups().front().indices == std::vector<std::size_t>{0}, "replace one filter");
            check(facets.apply("facet:filter:kind:a:1") && facets.control().badge == "3/6" &&
                !choice(facets, "facet:filter:kind:a:1").checked, "toggle off just the checked choice");
        }},
        {"missing values and source changes", [] {
            auto facets = inventory();
            check(facets.apply("facet:filter:kind:") && facets.control().detail == "Unspecified" &&
                facets.groups().size() == 1 && facets.groups()[0].indices == std::vector<std::size_t>{5} &&
                !facets.apply("facet:filter:area:west"), "empty key matches only itself and hides trivial axes");
            facets.clear();
            check(!facets.apply("facet:clear") && facets.apply("facet:group:kind") &&
                facets.apply("facet:filter:area:east"), "clear makes other choices available again");
            facets.reset(1, {{"area", "Area", [](std::size_t) { return "north"; },
                [](std::size_t) { return "North"; }}});
            check(facets.control().badge.empty() && facets.groups().size() == 1 &&
                facets.groups()[0].id == "area:north" && !facets.apply("facet:filter:area:east") &&
                !facets.apply("facet:group:kind"), "new input discards old selection, grouping and choices");
            facets.reset(0, {});
            check(facets.groups().empty() && facets.choices().empty(), "empty source retains no choices or rows");
        }},
    });
}
