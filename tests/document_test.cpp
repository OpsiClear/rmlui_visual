#include <rmlui_visual/document.hpp>

#include "check.hpp"

#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

Document tree() {
    // a { b { c }, d }, e
    Document document;
    Change change;
    change.create("a", "group").create_child("a", "b", "group").create_child("b", "c", "cube")
        .create_child("a", "d", "cube").create("e", "cube");
    document.apply(change);
    return document;
}

bool throws(Document& document, const Change& change) {
    try { document.apply(change); } catch (const std::invalid_argument&) { return true; }
    return false;
}

}

int main() {
    return run_cases("document_test.cpp", {
        {"children_keep_order_and_objects_is_preorder", [] {
            auto document = tree();
            check(document.objects() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "pre-order");
            check(document.children("a") == std::vector<std::string>{"b", "d"}, "children of a");
            check(document.parent("c") == "b" && document.parent("a").empty(), "parents");
            check(document.is_ancestor("a", "c") && !document.is_ancestor("c", "a"), "ancestry");
        }},
        {"remove_cascades_and_undoes_in_one_step", [] {
            auto document = tree();
            Change color;
            color.set("c", "name", std::string("C"));
            document.apply(color);
            Change remove;
            remove.remove("a");
            const auto inverse = document.apply(remove);
            check(document.objects() == std::vector<std::string>{"e"}, "subtree left behind");
            document.apply(inverse);
            check(document.objects() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "order not restored");
            check(std::get<std::string>(*document.get("c", "name")) == "C", "property not restored");
        }},
        {"remove_of_a_removed_descendant_is_refused", [] {
            auto document = tree();
            Change change;
            change.remove("a").remove("c");
            check(throws(document, change) && document.contains("c"), "a failed change touched the document");
        }},
        {"move_reparents_and_undoes", [] {
            auto document = tree();
            Change move;
            move.move("e", "b", 0);
            const auto inverse = document.apply(move);
            check(document.children("b") == std::vector<std::string>{"e", "c"}, "move position");
            document.apply(inverse);
            check(document.roots() == std::vector<std::string>{"a", "e"}, "move not undone");
        }},
        {"invalid_edits_leave_the_document_untouched", [] {
            auto document = tree();
            Change cycle, orphan, empty;
            cycle.set("e", "name", std::string("E")).move("a", "c");
            orphan.create_child("missing", "x", "cube");
            empty.create("", "cube");
            check(throws(document, cycle) && !document.get("e", "name"), "cycle applied partly");
            check(throws(document, orphan) && !document.contains("x"), "orphan created");
            check(throws(document, empty), "empty ID accepted");
        }},
    });
}
