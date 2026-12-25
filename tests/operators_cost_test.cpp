#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <string>

using namespace rmlui_visual;

namespace {

Transform moved(double x) {
    Transform transform;
    transform.translation.x = x;
    return transform;
}

std::string numbered(int i) { return "o" + std::to_string(i); }

// m merged commits that each move all k objects, as a Ctrl+drag of k objects over m pointer events.
Seconds merged_drag(int k, int m) {
    Document document;
    Change create;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube", {{"transform", moved(0)}});
    document.apply(create);
    UndoStack undo(document);
    const auto start = std::chrono::steady_clock::now();
    for (int step = 1; step <= m; ++step) {
        Change drag;
        for (int i = 0; i < k; ++i) drag.set(numbered(i), "transform", moved(step));
        undo.commit("Move", drag, "object.set_transform:drag");
    }
    return std::chrono::steady_clock::now() - start;
}

// One group of k commits, each setting one of k objects, as a Properties edit of k selected objects.
Seconds grouped_edit(int k) {
    Document document;
    Change create;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube");
    document.apply(create);
    UndoStack undo(document);
    const auto start = std::chrono::steady_clock::now();
    undo.begin_group("Set");
    for (int i = 0; i < k; ++i) {
        Change set;
        set.set(numbered(i), "x", double(i));
        undo.commit("Set", set);
    }
    undo.end_group();
    return std::chrono::steady_clock::now() - start;
}

void merged_drag_cost_is_linear() {
    // m against 8m commits, where copying the accumulated inverse on each commit is quadratic.
    check(linear_cost([] { return merged_drag(4, 750); }, [] { return merged_drag(4, 6000); }),
        "merged commits copy the whole step on each commit");
}

void group_cost_is_linear() {
    check(linear_cost([] { return grouped_edit(1500); }, [] { return grouped_edit(12000); }),
        "grouped commits copy the whole group on each commit");
}

}

int main() {
    return run_cases("operators_cost_test.cpp", {
        {"merged_drag_cost_is_linear", merged_drag_cost_is_linear},
        {"group_cost_is_linear", group_cost_is_linear},
    });
}
