#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>

#include "check.hpp"

#include <chrono>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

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

std::string message_of(Document& document, const Change& change) {
    try { document.apply(change); } catch (const std::invalid_argument& error) { return error.what(); }
    return {};
}

// Everything observable about the document, in pre-order, so two states compare exactly.
using Entry = std::tuple<std::string, std::string, std::string, std::vector<std::string>, Properties>;
struct Snapshot {
    std::vector<std::string> roots;
    std::vector<Entry> entries;
    bool operator==(const Snapshot& other) const { return roots == other.roots && entries == other.entries; }
};

Properties properties_of(const Document& document, const std::string& id) {
    Properties properties;
    for (const auto* name : {"name", "size", "transform"})
        if (const auto* value = document.get(id, name)) properties.emplace(name, *value);
    return properties;
}

Snapshot snapshot(const Document& document) {
    Snapshot result;
    result.roots = document.roots();
    for (const auto& id : document.objects())
        result.entries.emplace_back(id, std::string(document.type(id)), std::string(document.parent(id)),
            document.children(id), properties_of(document, id));
    return result;
}

// Applies the change, its inverse, the change again and the inverse again, comparing every state.
void round_trips(const Change& change) {
    auto document = tree();
    Change name;
    name.set("c", "name", std::string("C")).set("a", "size", 3.0);
    document.apply(name);
    const auto before = snapshot(document);
    const auto inverse = document.apply(change);
    const auto after = snapshot(document);
    check(!(after == before), "the change did nothing");
    const auto redo = document.apply(inverse);
    check(snapshot(document) == before, "undo is not exact");
    const auto undo = document.apply(redo);
    check(snapshot(document) == after, "redo is not exact");
    document.apply(undo);
    check(snapshot(document) == before, "second undo is not exact");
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
        {"observers_receive_each_object_with_its_properties", [] {
            auto document = tree();
            std::vector<ObjectChange> seen;
            std::uint64_t revision = 0;
            const auto token = document.subscribe([&](const DocumentChange& change) {
                seen = change.changes;
                revision = change.revision;
            });
            Change change;
            change.set("c", "name", std::string("C")).set("c", "size", 2.0).move("d", "").remove("e");
            document.apply(change);
            document.unsubscribe(token);
            check(seen.size() == 3 && seen[0].id == "c" && seen[0].properties.size() == 2, "c detail");
            check(seen[1].id == "d" && seen[1].moved && seen[2].id == "e" && seen[2].removed, "d and e detail");
            check(revision == document.revision() && revision > 0, "revision");
        }},
        {"copies_do_not_carry_listeners", [] {
            auto document = tree();
            int calls = 0;
            document.subscribe([&](const DocumentChange&) { ++calls; });
            Document copy = document;
            Change change;
            change.create("f", "cube");
            copy.apply(change);
            check(calls == 0 && copy.size() == 6 && document.size() == 5, "copy shared listeners or data");
        }},
        {"assignment_copies_data_and_keeps_own_listeners", [] {
            auto source = tree();
            int source_calls = 0, target_calls = 0;
            source.subscribe([&](const DocumentChange&) { ++source_calls; });
            Document target;
            target.subscribe([&](const DocumentChange&) { ++target_calls; });
            target = source;
            check(target.size() == 5 && target.revision() == source.revision(), "objects or revision not copied");
            check(snapshot(target) == snapshot(source), "copy differs");
            Change change;
            change.create("f", "cube");
            target.apply(change);
            check(source_calls == 0 && target_calls == 1 && source.size() == 5, "listeners moved with the data");
        }},
        {"many_small_applies_stay_fast", [] {
            // 20 000 roots, then 4 000 single-property sets. Copying the root list on each apply would be about
            // 80 million string copies. The bound allows a slow machine 10x headroom over the indexed apply.
            Document document;
            Change create;
            for (int i = 0; i < 20000; ++i) create.create("o" + std::to_string(i), "cube");
            document.apply(create);
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 4000; ++i) {
                Change set;
                set.set("o" + std::to_string(i), "x", double(i));
                document.apply(set);
            }
            check(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500), "apply scales with n");
        }},
        {"preorder_is_neither_alphabetical_nor_creation_order", [] {
            auto document = tree();
            Change change;
            change.create_child("a", "z", "cube", {}, 0);
            document.apply(change);
            check(document.objects() == std::vector<std::string>{"a", "z", "b", "c", "d", "e"}, "pre-order");
        }},
        {"hierarchy_is_exact_after_undoing_a_cascade", [] {
            auto document = tree();
            Change remove;
            remove.remove("a");
            document.apply(document.apply(remove));
            check(document.roots() == std::vector<std::string>{"a", "e"}, "roots");
            check(document.children("a") == std::vector<std::string>{"b", "d"}, "children of a");
            check(document.children("b") == std::vector<std::string>{"c"}, "children of b");
            check(document.children("c").empty() && document.children("d").empty(), "leaves");
            check(document.parent("b") == "a" && document.parent("c") == "b" && document.parent("d") == "a" &&
                document.parent("a").empty() && document.parent("e").empty(), "parents");
        }},
        {"mixed_changes_undo_and_redo_exactly", [] {
            Change create_then_remove_parent, move_in_then_remove_root, remove_then_recreate, move_and_back,
                within_parent;
            create_then_remove_parent.create_child("b", "x", "cube", {{"name", std::string("X")}}).remove("b");
            move_in_then_remove_root.move("e", "b", 0).remove("a");
            remove_then_recreate.remove("c").create_child("d", "c", "light", {{"size", 1.0}});
            move_and_back.set("d", "name", std::string("D")).move("d", "", 0).move("d", "a", 1);
            within_parent.move("b", "a").move("e", "", 0);
            round_trips(create_then_remove_parent);
            round_trips(move_in_then_remove_root);
            round_trips(remove_then_recreate);
            round_trips(move_and_back);
            round_trips(within_parent);
        }},
        {"redo_through_the_undo_stack_is_exact", [] {
            auto document = tree();
            UndoStack undo(document);
            const auto before = snapshot(document);
            Change edit;
            edit.set("c", "name", std::string("C")).move("e", "b", 0);
            undo.commit("Edit", edit);
            Change remove;
            remove.remove("a");
            undo.commit("Remove", remove);
            const auto after = snapshot(document);
            check(undo.undo() && undo.undo() && snapshot(document) == before, "undo");
            check(undo.redo() && undo.redo() && snapshot(document) == after, "redo");
            check(undo.undo() && undo.undo() && snapshot(document) == before, "undo after redo");
        }},
        {"failed_apply_notifies_nobody_and_changes_nothing", [] {
            auto document = tree();
            const auto before = snapshot(document);
            int calls = 0;
            document.subscribe([&](const DocumentChange&) { ++calls; });
            Change change;
            change.set("e", "name", std::string("E")).create_child("e", "f", "cube").remove("b").move("a", "c");
            check(throws(document, change), "a move under a removed object was accepted");
            check(calls == 0 && snapshot(document) == before, "a failed apply changed something");
        }},
        {"refusals_name_the_offending_id", [] {
            auto document = tree();
            Change orphan, duplicate, cycle;
            orphan.create_child("missing", "x", "cube");
            duplicate.create("a", "cube");
            cycle.move("a", "c");
            check(message_of(document, orphan) == "Unknown parent ID: missing", "unknown parent");
            check(message_of(document, duplicate) == "Duplicate object ID: a", "duplicate");
            check(message_of(document, cycle) == "Cannot move an object under itself: a", "cycle");
        }},
        {"sets_on_a_large_parent_stay_fast", [] {
            // One parent with 20 000 children. A set on it must not copy its children list.
            Document document;
            Change create;
            create.create("parent", "group");
            for (int i = 0; i < 20000; ++i) create.create_child("parent", "o" + std::to_string(i), "cube");
            document.apply(create);
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 4000; ++i) {
                Change set;
                set.set("parent", "x", double(i));
                document.apply(set);
            }
            check(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(100), "apply copies children");
        }},
        {"one_large_apply_reports_in_linear_time", [] {
            // 50 000 sets in one apply. A linear search per reported ID is over a billion comparisons.
            Document document;
            Change create;
            for (int i = 0; i < 50000; ++i) create.create("o" + std::to_string(i), "cube");
            document.apply(create);
            Change set;
            for (int i = 0; i < 50000; ++i) set.set("o" + std::to_string(i), "x", double(i));
            const auto start = std::chrono::steady_clock::now();
            document.apply(set);
            check(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500), "report is quadratic");
        }},
    });
}
