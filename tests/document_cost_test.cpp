#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace rmlui_visual;

namespace {

std::string numbered(int i) { return "o" + std::to_string(i); }

// 4 000 applies of one Set each, on a document of n roots.
Trial small_applies(int n) {
    auto document = std::make_shared<Document>();
    Change create;
    for (int i = 0; i < n; ++i) create.create(numbered(i), "cube");
    document->apply(create);
    auto round = std::make_shared<int>(0);
    return timed([] {}, [document, n, round] {
        const int base = (*round)++ * 4000;
        for (int i = 0; i < 4000; ++i) {
            Change set;
            set.set(numbered(i % n), "x", double(base + i));
            document->apply(set);
        }
    });
}

// 4 000 applies of one Set each on a parent of n children.
Trial parent_sets(int n) {
    auto document = std::make_shared<Document>();
    Change create;
    create.create("parent", "group");
    for (int i = 0; i < n; ++i) create.create_child("parent", numbered(i), "cube");
    document->apply(create);
    auto round = std::make_shared<int>(0);
    return timed([] {}, [document, round] {
        const int base = (*round)++ * 4000;
        for (int i = 0; i < 4000; ++i) {
            Change set;
            set.set("parent", "x", double(base + i));
            document->apply(set);
        }
    });
}

// One apply of k Sets, each on another of k roots.
Trial one_apply(int k) {
    auto document = std::make_shared<Document>();
    auto set_a = std::make_shared<Change>();
    auto set_b = std::make_shared<Change>();
    Change create;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube");
    document->apply(create);
    for (int i = 0; i < k; ++i) {
        set_a->set(numbered(i), "x", double(i));
        set_b->set(numbered(i), "x", double(i + 1));
    }
    auto flip = std::make_shared<bool>(false);
    return timed([] {}, [document, set_a, set_b, flip] {
        *flip = !*flip;
        document->apply(*flip ? *set_a : *set_b);
    });
}

// 4 000 reorders among the roots of an object with n children, whose depth never grows.
Trial root_reorders(int n) {
    auto document = std::make_shared<Document>();
    Change create;
    create.create("first", "cube").create("big", "group").create("last", "cube");
    for (int i = 0; i < n; ++i) create.create_child("big", numbered(i), "cube");
    document->apply(create);
    return timed([] {}, [document] {
        for (int i = 0; i < 4000; ++i) {
            Change move;
            move.move("big", "", static_cast<std::size_t>(i % 3));
            document->apply(move);
        }
    });
}

// A removal of every tenth of n objects, which are roots or children of one parent, timed from a copy of the
// prebuilt document.
Trial removing_a_tenth(int n, bool children) {
    auto prebuilt = std::make_shared<Document>();
    auto remove = std::make_shared<Change>();
    Change make;
    if (children) make.create("p", "group");
    for (int i = 0; i < n; ++i) {
        if (children) make.create_child("p", "r" + std::to_string(i), "cube");
        else make.create("r" + std::to_string(i), "cube");
    }
    for (int i = 0; i < n; i += 10) remove->remove("r" + std::to_string(i));
    prebuilt->apply(make);
    auto document = std::make_shared<std::optional<Document>>();
    return timed([=] { document->emplace(*prebuilt); }, [=] { (*document)->apply(*remove); });
}

}

int main() {
    return run_cases("document_cost_test.cpp", {
        {"many_small_applies_stay_fast", [] {
            // The same 4 000 single-property sets on 2 500 and on 20 000 roots. Their cost must not grow with
            // the document, as it would if each apply copied the root list.
            check(constant_cost(small_applies(2500), small_applies(20000)),
                "apply scales with n");
        }},
        {"sets_on_a_large_parent_stay_fast", [] {
            // The same 4 000 sets on a parent of 2 500 and of 20 000 children. A set must not copy the list.
            check(constant_cost(parent_sets(2500), parent_sets(20000)),
                "apply copies children");
        }},
        {"one_large_apply_reports_in_linear_time", [] {
            // One apply of 10 000 sets against one of 80 000, where a linear search per reported ID is quadratic.
            check(linear_cost(one_apply(10000), one_apply(80000)),
                "report is quadratic");
        }},
        {"a_reorder_does_not_walk_the_moved_subtree", [] {
            // The same 4 000 reorders of an object with 2 500 and with 20 000 children. A move that cannot deepen
            // the object must not measure the subtree below it.
            check(constant_cost(root_reorders(2500), root_reorders(20000)),
                "a reorder walks the moved subtree");
        }},
        {"removing_a_tenth_of_many_siblings_is_linear", [] {
            // n against 8n. Each run starts from a copy of the prebuilt document, because undoing a large removal
            // costs more than the removal.
            check(linear_cost(removing_a_tenth(10000, false), removing_a_tenth(80000, false)),
                "removing siblings is quadratic");
        }},
        {"removing_a_tenth_of_many_children_is_linear", [] {
            // As above, under one parent, whose list validation also replays.
            check(linear_cost(removing_a_tenth(10000, true), removing_a_tenth(80000, true)),
                "removing children is quadratic");
        }},
        {"referrer_lookup_does_not_scan", [] {
            // n against 8n referrers of one hub: an edit that finds its entry in O(1) costs about the same, one
            // that scans the hub's referrers about 8 times as much.
            const auto cost = [](int n) {
                auto document = std::make_shared<Document>();
                Change make;
                make.create("hub", "x").create("other", "x");
                for (int i = 0; i < n; ++i) make.create("r" + std::to_string(i), "x", {{"to", Ref{"hub"}}});
                document->apply(make);
                return timed([] {}, [document] {
                    for (int i = 0; i < 4000; ++i)
                        document->apply(Change().set("r0", "to", Ref{i % 2 ? "hub" : "other"}));
                });
            };
            check(constant_cost(cost(5000), cost(40000)), "a reference edit scans the referrers");
        }},
        {"removing_a_hub_with_its_referrers_is_linear", [] {
            // One change removes n referrers of a hub, then the hub: n against 8n, where a scan of the referrers or
            // of the document per removal is quadratic.
            const auto cost = [](int n) {
                auto prebuilt = std::make_shared<Document>();
                auto remove = std::make_shared<Change>();
                Change make;
                make.create("hub", "x");
                for (int i = 0; i < n; ++i) make.create("r" + std::to_string(i), "x", {{"to", Ref{"hub"}}});
                for (int i = 0; i < n; ++i) remove->remove("r" + std::to_string(i));
                remove->remove("hub");
                prebuilt->apply(make);
                auto document = std::make_shared<std::optional<Document>>();
                return timed([=] { document->emplace(*prebuilt); }, [=] { (*document)->apply(*remove); });
            };
            check(linear_cost(cost(10000), cost(80000)), "removing referrers is quadratic");
        }},
        {"removing_a_referenced_object_does_not_scan_the_document", [] {
            // The same 2 000 removals of a target with its referrer, each undone, among n and 8n other objects.
            const auto cost = [](int n) {
                auto document = std::make_shared<Document>();
                Change make;
                make.create("g", "group").create_child("g", "hub", "x")
                    .create_child("g", "ref", "x", {{"to", Ref{"hub"}}});
                for (int i = 0; i < n; ++i) make.create(numbered(i), "x", {{"to", Ref{numbered(n - 1 - i)}}});
                document->apply(make);
                const auto remove = Change().remove("hub").remove("ref");
                return timed([] {}, [document, remove] {
                    for (int i = 0; i < 2000; ++i) document->apply(document->apply(remove));
                });
            };
            check(constant_cost(cost(5000), cost(40000)), "removing a referenced object scans the document");
        }},
        {"remove_with_referrers_costs_what_it_removes", [] {
            // The same removal, a target with 10 referrers, among n and 8n other objects: about the same cost, where
            // a scan of the document costs about 8 times as much.
            const auto among = [](int n) {
                auto document = std::make_shared<Document>();
                Change make;
                make.create("hub", "x");
                for (int i = 0; i < 10; ++i) make.create("r" + std::to_string(i), "x", {{"to", Ref{"hub"}}});
                for (int i = 0; i < n; ++i) make.create(numbered(i), "x", {{"to", Ref{numbered(n - 1 - i)}}});
                document->apply(make);
                return timed([] {}, [document] {
                    for (int i = 0; i < 2000; ++i) remove_with_referrers(*document, {"hub"});
                });
            };
            check(constant_cost(among(5000), among(40000)), "remove_with_referrers scans the document");
            // A chain of n and 8n objects, each referring to the one before, where rescanning what each step
            // removed is quadratic.
            const auto chain = [](int n) {
                auto document = std::make_shared<Document>();
                Change make;
                make.create(numbered(0), "x");
                for (int i = 1; i < n; ++i) make.create(numbered(i), "x", {{"to", Ref{numbered(i - 1)}}});
                document->apply(make);
                return timed([] {}, [document, n] {
                    const auto size = remove_with_referrers(*document, {numbered(0)}).edits().size();
                    check(size == static_cast<std::size_t>(n), "the chain was not removed whole");
                });
            };
            check(linear_cost(chain(10000), chain(80000)), "remove_with_referrers is not linear");
        }},
    });
}
