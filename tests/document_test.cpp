#include <rmlui_visual/document.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/sha256.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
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

std::string numbered(int i) { return "o" + std::to_string(i); }

// 4 000 applies of one Set each, on a document of n roots.
Seconds small_applies(int n) {
    Document document;
    Change create;
    for (int i = 0; i < n; ++i) create.create(numbered(i), "cube");
    document.apply(create);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000; ++i) {
        Change set;
        set.set(numbered(i % n), "x", double(i));
        document.apply(set);
    }
    return std::chrono::steady_clock::now() - start;
}

// 4 000 applies of one Set each on a parent of n children.
Seconds parent_sets(int n) {
    Document document;
    Change create;
    create.create("parent", "group");
    for (int i = 0; i < n; ++i) create.create_child("parent", numbered(i), "cube");
    document.apply(create);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000; ++i) {
        Change set;
        set.set("parent", "x", double(i));
        document.apply(set);
    }
    return std::chrono::steady_clock::now() - start;
}

// One apply of k Sets, each on another of k roots.
Seconds one_apply(int k) {
    Document document;
    Change create, set;
    for (int i = 0; i < k; ++i) create.create(numbered(i), "cube");
    document.apply(create);
    for (int i = 0; i < k; ++i) set.set(numbered(i), "x", double(i));
    const auto start = std::chrono::steady_clock::now();
    document.apply(set);
    return std::chrono::steady_clock::now() - start;
}

// 4 000 reorders among the roots of an object with n children, whose depth never grows.
Seconds root_reorders(int n) {
    Document document;
    Change create;
    create.create("first", "cube").create("big", "group").create("last", "cube");
    for (int i = 0; i < n; ++i) create.create_child("big", numbered(i), "cube");
    document.apply(create);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000; ++i) {
        Change move;
        move.move("big", "", static_cast<std::size_t>(i % 3));
        document.apply(move);
    }
    return std::chrono::steady_clock::now() - start;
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

std::vector<Referrer> sorted(std::vector<Referrer> referrers) {
    std::sort(referrers.begin(), referrers.end(), [](const Referrer& left, const Referrer& right) {
        return std::tie(left.object, left.property) < std::tie(right.object, right.property);
    });
    return referrers;
}

// The referrers of the ID, rebuilt by walking every object and property, sorted.
std::vector<Referrer> oracle(const Document& document, const std::string& id) {
    std::vector<Referrer> referrers;
    for (const auto& object : document.objects())
        for (const auto& entry : document.properties(object))
            if (const auto* ref = std::get_if<Ref>(&entry.second); ref && ref->id == id)
                referrers.push_back({object, entry.first});
    return sorted(std::move(referrers));
}

// True when no stored reference dangles and referrers() of every object, every target and each extra ID equals a
// rebuild from the properties.
bool index_is_whole(const Document& document, const std::vector<std::string>& extra = {}) {
    std::map<std::string, std::vector<Referrer>> rebuilt;
    for (const auto& object : document.preorder())
        for (const auto& entry : document.properties(object))
            if (const auto* ref = std::get_if<Ref>(&entry.second)) rebuilt[ref->id].push_back({object, entry.first});
    for (const auto& entry : rebuilt)
        if (!document.contains(entry.first)) return false;
    auto ids = document.objects();
    ids.insert(ids.end(), extra.begin(), extra.end());
    for (const auto& id : ids) {
        const auto found = rebuilt.find(id);
        const auto expected = found == rebuilt.end() ? std::vector<Referrer>() : sorted(found->second);
        if (sorted(document.referrers(id)) != expected) return false;
    }
    return true;
}

// Every object with its type, parent, children, every property and its sorted referrers, in pre-order, after the
// roots.
struct ExactState {
    std::vector<std::string> roots;
    std::vector<std::tuple<std::string, std::string, std::string, std::vector<std::string>, Properties,
        std::vector<Referrer>>> entries;
    bool operator==(const ExactState& other) const { return roots == other.roots && entries == other.entries; }
};

ExactState exact_state(const Document& document) {
    ExactState state;
    state.roots = document.roots();
    for (const auto& id : document.preorder())
        state.entries.emplace_back(id, std::string(document.type(id)), std::string(document.parent(id)),
            document.children(id), document.properties(id), sorted(document.referrers(id)));
    return state;
}

bool same_edits(const Change& left, const Change& right) {
    if (left.edits().size() != right.edits().size()) return false;
    for (std::size_t i = 0; i < left.edits().size(); ++i) {
        const auto& a = left.edits()[i];
        const auto& b = right.edits()[i];
        if (a.kind != b.kind || a.id != b.id || a.type != b.type || a.property != b.property ||
            a.parent != b.parent || a.properties != b.properties || !(a.value == b.value) || a.position != b.position)
            return false;
    }
    return true;
}

// A forest of count objects named n0, n1, ..., each under a random earlier object or at a random root position.
Document random_forest(std::mt19937& random, int count) {
    Document document;
    Change change;
    for (int i = 0; i < count; ++i) {
        Properties properties;
        if (random() % 3 == 0) properties.emplace("size", double(i));
        const auto position = random() % 2 ? static_cast<std::size_t>(-1) : std::size_t(random() % 4);
        if (i == 0 || random() % 4 == 0) change.create(numbered(i), "group", properties, position);
        else change.create_child(numbered(int(random() % i)), numbered(i), "cube", properties, position);
    }
    document.apply(change);
    return document;
}

// Applies the edits in one apply and one per apply, and checks that both reach the same state after the change,
// after undo and after redo, with the same inverse.
void agrees_with_one_edit_per_apply(const Document& original, const std::vector<Change>& edits) {
    Change change;
    for (const auto& edit : edits) change.append(edit);
    Document batched(original), sequential(original);
    std::vector<Change> inverses;
    for (const auto& edit : edits) inverses.push_back(sequential.apply(edit));
    Change sequential_inverse;
    for (auto it = inverses.rbegin(); it != inverses.rend(); ++it) sequential_inverse.append(*it);
    const auto inverse = batched.apply(change);
    const auto after = exact_state(sequential);
    check(exact_state(batched) == after, "the batched apply left another state");
    check(same_edits(inverse, sequential_inverse), "the batched apply returned another inverse");
    batched.apply(inverse);
    check(exact_state(batched) == exact_state(original), "the batched undo is not exact");
    batched.apply(change);
    check(exact_state(batched) == after, "the batched redo is not exact");
}

// A Ref as the text "@" and its ID, which the document does not check.
DocumentValue plain_value(const DocumentValue& value) {
    if (const auto* ref = std::get_if<Ref>(&value)) return std::string("@") + ref->id;
    return value;
}

Properties plain_properties(const Properties& properties) {
    Properties result;
    for (const auto& entry : properties) result.emplace(entry.first, plain_value(entry.second));
    return result;
}

Change plain_change(const Change& change) {
    Change result;
    for (const auto& edit : change.edits()) {
        switch (edit.kind) {
        case Change::Kind::Create:
            result.create_child(edit.parent, edit.id, edit.type, plain_properties(edit.properties), edit.position);
            break;
        case Change::Kind::Remove: result.remove(edit.id); break;
        case Change::Kind::Set: result.set(edit.id, edit.property, plain_value(edit.value)); break;
        case Change::Kind::Unset: result.unset(edit.id, edit.property); break;
        case Change::Kind::Move: result.move(edit.id, edit.parent, edit.position); break;
        }
    }
    return result;
}

// The same hierarchy with every Ref stored as text, so it replays changes without reference checks.
Document plain_copy(const Document& document) {
    Change make;
    for (const auto& id : document.preorder())
        make.create_child(std::string(document.parent(id)), id, std::string(document.type(id)),
            plain_properties(document.properties(id)));
    Document copy;
    copy.apply(make);
    return copy;
}

// p { c0 .. c5 } under a, beside b, and the root q.
Document family() {
    Document document;
    Change make;
    make.create("a", "group").create_child("a", "p", "group").create("q", "group").create_child("a", "b", "cube");
    for (int i = 0; i < 6; ++i) make.create_child("p", "c" + std::to_string(i), "cube", {{"size", double(i)}});
    document.apply(make);
    return document;
}

// A forest of count objects o0, o1, ..., some of whose "to" and "on" properties refer to one of them.
Document random_reference_forest(std::mt19937& random, int count) {
    Document document;
    Change make;
    for (int i = 0; i < count; ++i) {
        Properties properties;
        if (random() % 2) properties.emplace("to", Ref{numbered(int(random() % count))});
        if (random() % 4 == 0) properties.emplace("on", Ref{numbered(int(random() % count))});
        if (random() % 3 == 0) properties.emplace("size", double(i));
        if (i == 0 || random() % 4 == 0) make.create(numbered(i), "group", properties);
        else make.create_child(numbered(int(random() % i)), numbered(i), "cube", properties);
    }
    document.apply(make);
    return document;
}

// Every ID a random reference change can name, the empty one included.
std::vector<std::string> reference_ids(int count) {
    std::vector<std::string> ids{"", "x0", "x1", "x2", numbered(count)};
    for (int i = 0; i < count; ++i) ids.push_back(numbered(i));
    return ids;
}

// One Set of a "to" or "on" property of a random reference forest's object: a Ref to one of its objects, or a
// number.
Change random_set(std::mt19937& random, int count) {
    const auto object = numbered(int(random() % count));
    const std::string property = random() % 3 ? "to" : "on";
    const auto pick = random() % 4;
    const auto target = numbered(int(random() % count));
    return Change().set(object, property, pick ? DocumentValue(Ref{target}) : DocumentValue(1.0));
}

// One to six random edits of a random reference forest, which may be refused or leave a dangling reference.
Change random_reference_change(std::mt19937& random, int count) {
    const auto existing = [&] { return numbered(int(random() % count)); };
    const auto fresh = [&] { return "x" + std::to_string(random() % 3); };
    const auto target = [&]() -> DocumentValue {
        const auto pick = random() % 16;
        if (pick == 0) return Ref{""};
        if (pick < 4) return Ref{fresh()};
        return Ref{numbered(int(random() % (count + 1)))};
    };
    Change change;
    const int edits = 1 + int(random() % 6);
    for (int e = 0; e < edits; ++e) {
        const std::string property = random() % 3 ? "to" : "on";
        const auto parent = [&] { return random() % 3 ? std::string() : existing(); };
        switch (random() % 7) {
        case 0: case 1: change.remove(random() % 6 ? existing() : fresh()); break;
        case 2: {
            Properties properties;
            if (random() % 2) properties.emplace("to", target());
            change.create_child(parent(), random() % 6 ? fresh() : existing(), "cube", properties);
            break;
        }
        case 3: change.set(existing(), property, target()); break;
        case 4: change.set(existing(), property, 1.0); break;
        case 5: change.unset(existing(), property); break;
        default: change.move(existing(), parent()); break;
        }
    }
    return change;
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
            Change name;
            name.set("c", "name", std::string("C"));
            document.apply(name);
            std::vector<ObjectChange> seen;
            std::vector<std::string> properties;
            std::uint64_t revision = 0;
            const auto token = document.subscribe([&](const DocumentChange& change) {
                seen = change.changes;
                properties = change.properties;
                revision = change.revision;
            });
            // d gets two properties, e moves, b goes with its child c, and f is new.
            Change change;
            change.set("d", "name", std::string("D")).set("d", "size", 2.0).move("e", "a").remove("b")
                .create("f", "cube", {{"size", 1.0}});
            document.apply(change);
            document.unsubscribe(token);
            const auto flags = [](const ObjectChange& entry, bool created, bool removed, bool moved) {
                return entry.created == created && entry.removed == removed && entry.moved == moved;
            };
            check(seen.size() == 5, "touched objects");
            check(seen[0].id == "d" && seen[0].properties == std::vector<std::string>{"name", "size"} &&
                flags(seen[0], false, false, false), "d detail");
            check(seen[1].id == "e" && seen[1].properties.empty() && flags(seen[1], false, false, true), "e detail");
            check(seen[2].id == "b" && seen[2].properties.empty() && flags(seen[2], false, true, false), "b detail");
            check(seen[3].id == "c" && seen[3].properties == std::vector<std::string>{"name"} &&
                flags(seen[3], false, true, false), "c detail");
            check(seen[4].id == "f" && seen[4].properties == std::vector<std::string>{"size"} &&
                flags(seen[4], true, false, false), "f detail");
            check(properties == std::vector<std::string>{"name", "size"}, "property names");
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
        {"many_small_applies_stay_fast", [] {
            // The same 4 000 single-property sets on 2 500 and on 20 000 roots. Their cost must not grow with
            // the document, as it would if each apply copied the root list.
            check(constant_cost([] { return small_applies(2500); }, [] { return small_applies(20000); }),
                "apply scales with n");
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
            const auto revision = document.revision();
            int calls = 0;
            document.subscribe([&](const DocumentChange&) { ++calls; });
            Change change;
            change.set("e", "name", std::string("E")).create_child("e", "f", "cube").remove("b").move("a", "c");
            check(throws(document, change), "a move under a removed object was accepted");
            check(calls == 0 && snapshot(document) == before, "a failed apply changed something");
            check(document.revision() == revision, "a failed apply bumped the revision");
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
            // The same 4 000 sets on a parent of 2 500 and of 20 000 children. A set must not copy the list.
            check(constant_cost([] { return parent_sets(2500); }, [] { return parent_sets(20000); }),
                "apply copies children");
        }},
        {"one_large_apply_reports_in_linear_time", [] {
            // One apply of 10 000 sets against one of 80 000, where a linear search per reported ID is quadratic.
            check(linear_cost([] { return one_apply(10000); }, [] { return one_apply(80000); }),
                "report is quadratic");
        }},
        {"a_reorder_does_not_walk_the_moved_subtree", [] {
            // The same 4 000 reorders of an object with 2 500 and with 20 000 children. A move that cannot deepen
            // the object must not measure the subtree below it.
            check(constant_cost([] { return root_reorders(2500); }, [] { return root_reorders(20000); }),
                "a reorder walks the moved subtree");
        }},
        {"noop_edits_touch_nothing", [] {
            auto document = tree();
            Change name;
            name.set("c", "name", std::string("C"));
            document.apply(name);
            const auto revision = document.revision();
            int calls = 0;
            DocumentChange seen;
            document.subscribe([&](const DocumentChange& change) {
                ++calls;
                seen = change;
            });
            Change same, absent;
            same.set("c", "name", std::string("C"));
            absent.unset("c", "size");
            check(document.apply(same).empty() && document.apply(absent).empty(), "a no-op has an inverse");
            check(calls == 0 && document.revision() == revision, "a no-op notified or bumped the revision");
            Change mixed;
            mixed.set("c", "name", std::string("C")).unset("d", "size").set("e", "size", 1.0);
            document.apply(mixed);
            check(calls == 1 && document.revision() == revision + 1, "one notification for the real edit");
            check(seen.objects == std::vector<std::string>{"e"} &&
                seen.properties == std::vector<std::string>{"size"} && seen.changes.size() == 1 &&
                seen.changes[0].id == "e", "a no-op was reported");
        }},
        {"move_takes_the_content_and_leaves_the_listeners", [] {
            auto source = tree();
            Change name;
            name.set("c", "name", std::string("C"));
            source.apply(name);
            const auto content = snapshot(source);
            const auto revision = source.revision();
            int calls = 0;
            source.subscribe([&](const DocumentChange&) { ++calls; });
            Document moved(std::move(source));
            check(snapshot(moved) == content && moved.revision() == revision, "content or revision not moved");
            check(source.size() == 0 && source.roots().empty(), "the moved-from document kept objects");
            Change change;
            change.create("f", "cube");
            moved.apply(change);
            check(calls == 0, "the source's listener followed the content");
            source.apply(change);
            check(calls == 1, "the source lost its listener");
        }},
        {"colors_round_trip_as_values_and_text", [] {
            Document document;
            Change change;
            change.create("c", "cube", {{"color", DocumentColor{1, 0.5, 0, 1}}});
            document.apply(change);
            check(std::get<DocumentColor>(*document.get("c", "color")) == DocumentColor{1, 0.5, 0, 1}, "stored color");
            check(format_color(DocumentColor{1, 0, 0, 1}) == "#FF0000FF", "format");
            check(parse_color("#ff000080") && parse_color("#FF0000")->a == 1, "parse");
            check(!parse_color("red") && !parse_color("#FF00") && !parse_color("#GG0000"), "bad text parsed");
        }},
        {"color_text_rounds_and_an_equal_color_is_a_no_op", [] {
            const auto parsed = parse_color("#1a2B3c80");
            const DocumentColor expected{26 / 255.0, 43 / 255.0, 60 / 255.0, 128 / 255.0};
            check(parsed && *parsed == expected, "parsed channels");
            check(format_color(*parsed) == "#1A2B3C80", "format is not upper case or not exact");
            check(format_color(DocumentColor{0.5, 0.499, 1.5, -1}) == "#807FFF00", "rounding or clamping");
            check(!parse_color("") && !parse_color("FF0000") && !parse_color("#FF0000F") &&
                !parse_color("#FF0000FF0") && !parse_color(" #FF0000"), "malformed text parsed");
            check(DocumentColor{1, 0, 0, 1} != DocumentColor{1, 0, 0, 0.5}, "alpha ignored by equality");
            check(DocumentColor{} == DocumentColor{0, 0, 0, 1}, "default is not opaque black");
            Document document;
            Change create;
            create.create("c", "cube", {{"color", DocumentColor{1, 0, 0, 1}}});
            document.apply(create);
            const auto revision = document.revision();
            Change same;
            same.set("c", "color", DocumentColor{1, 0, 0, 1});
            check(document.apply(same).empty() && document.revision() == revision, "an equal color changed");
            Change other;
            other.set("c", "color", DocumentColor{1, 0, 0, 0.5});
            check(!document.apply(other).empty() && document.revision() == revision + 1, "a new alpha was a no-op");
        }},
        {"replace_notifies_and_keeps_listeners", [] {
            auto document = tree();
            bool replaced = false;
            document.subscribe([&](const DocumentChange& change) { replaced = change.replaced; });
            const auto before = document.revision();
            Document next;
            Change change;
            change.create("z", "cube");
            next.apply(change);
            document.replace(std::move(next));
            check(replaced && document.objects() == std::vector<std::string>{"z"} && document.revision() > before,
                "replace");
        }},
        {"replace_revision_passes_both_documents", [] {
            Document document;
            Change create;
            create.create("a", "cube");
            document.apply(create);
            Document next;
            Change edits;
            edits.create("b", "cube").set("b", "size", 1.0);
            next.apply(edits);
            next.apply(Change().set("b", "size", 2.0));
            next.apply(Change().set("b", "size", 3.0));
            const auto mine = document.revision(), theirs = next.revision();
            check(theirs > mine, "the fixture needs the newer revision on the replacement");
            std::uint64_t seen = 0;
            std::size_t objects = 1;
            document.subscribe([&](const DocumentChange& change) {
                seen = change.revision;
                objects = change.objects.size() + change.changes.size();
            });
            document.replace(std::move(next));
            check(document.revision() > mine && document.revision() > theirs, "the revision did not pass both");
            check(seen == document.revision() && objects == 0, "the notification's revision or object list");
            check(document.objects() == std::vector<std::string>{"b"} && next.size() == 0 && next.roots().empty(),
                "the content did not move");
            document.replace(std::move(document));
            check(document.objects() == std::vector<std::string>{"b"} && seen == document.revision(),
                "a replace with itself lost the content");
        }},
        {"listeners_cannot_edit_the_notifying_document", [] {
            auto document = tree();
            int refused = 0;
            bool edit_from_listener = true;
            document.subscribe([&](const DocumentChange&) {
                if (!edit_from_listener) return;
                edit_from_listener = false;
                try { document.apply(Change().set("e", "size", 9.0)); } catch (const std::logic_error&) { ++refused; }
                try { document.replace(Document()); } catch (const std::logic_error&) { ++refused; }
            });
            document.apply(Change().set("e", "name", std::string("E")));
            check(refused == 2, "a listener edited the document that notified it");
            check(document.size() == 5 && !document.get("e", "size"), "the refused edits changed the document");
            edit_from_listener = true;
            document.replace(tree());
            check(refused == 4, "a listener edited the document during a replace");
            const auto token = document.subscribe([](const DocumentChange&) { throw std::runtime_error("listener"); });
            try { document.apply(Change().set("e", "size", 1.0)); } catch (const std::runtime_error&) {}
            document.unsubscribe(token);
            document.apply(Change().set("e", "size", 2.0));
            check(std::get<double>(*document.get("e", "size")) == 2.0, "a throwing listener left the guard set");
            Document other;
            document.subscribe([&](const DocumentChange&) { other.apply(Change().create("x", "cube")); });
            document.apply(Change().set("e", "size", 3.0));
            check(other.contains("x"), "a listener could not edit another document");
        }},
        {"replace_refuses_a_notifying_source", [] {
            Document source;
            source.apply(Change().create("x", "cube"));
            Document target;
            bool refused = false;
            source.subscribe([&](const DocumentChange&) {
                try { target.replace(std::move(source)); } catch (const std::logic_error&) { refused = true; }
            });
            source.apply(Change().set("x", "size", 1.0));
            check(refused && source.contains("x") && target.size() == 0 && target.revision() == 0,
                "a document took the content of a document that was notifying");
        }},
        {"depth_cap_refuses_a_deeper_create", [] {
            Document document;
            Change change;
            change.create("n1", "group");
            for (std::size_t i = 2; i <= document_max_depth; ++i)
                change.create_child("n" + std::to_string(i - 1), "n" + std::to_string(i), "group");
            document.apply(change);
            check(document.size() == document_max_depth, "a chain of exactly the cap was refused");
            const auto deepest = "n" + std::to_string(document_max_depth);
            const auto revision = document.revision();
            check(message_of(document, Change().create("x", "cube").create_child(deepest, "y", "cube")) ==
                "Hierarchy too deep: y", "a create past the cap was accepted");
            check(document.revision() == revision && !document.contains("x") && !document.contains("y"),
                "a refused create changed the document");
            // An earlier edit in the same change counts: lifting n2 to the roots makes room for one more level.
            document.apply(Change().move("n2", "").create_child(deepest, "y", "cube"));
            check(document.parent("y") == deepest && document.parent("n2").empty(), "the lifted chain");
        }},
        {"depth_cap_counts_a_moved_subtree", [] {
            Document document;
            Change change;
            change.create("n1", "group");
            for (std::size_t i = 2; i <= document_max_depth; ++i)
                change.create_child("n" + std::to_string(i - 1), "n" + std::to_string(i), "group");
            change.create("s", "group").create_child("s", "s2", "group");
            document.apply(change);
            const auto revision = document.revision();
            const auto at = [](std::size_t depth) { return "n" + std::to_string(depth); };
            check(message_of(document, Change().move("s", at(document_max_depth - 1))) == "Hierarchy too deep: s",
                "a subtree moved past the cap");
            check(message_of(document, Change().move("s", at(document_max_depth))) == "Hierarchy too deep: s",
                "an object moved past the cap");
            check(document.revision() == revision && document.parent("s").empty(), "a refused move changed it");
            document.apply(Change().move("s", at(document_max_depth - 2)));
            check(document.parent("s") == at(document_max_depth - 2), "a subtree that fits was refused");
        }},
        {"depth_cap_chain_undoes_and_redoes", [] {
            Document document;
            Change change;
            change.create("n1", "group", {{"size", 1.0}});
            for (std::size_t i = 2; i <= document_max_depth; ++i)
                change.create_child("n" + std::to_string(i - 1), "n" + std::to_string(i), "group");
            document.apply(change);
            const auto before = snapshot(document);
            const auto undo = document.apply(Change().remove("n1"));
            check(document.size() == 0, "the chain was not removed");
            const auto redo = document.apply(undo);
            check(snapshot(document) == before, "undo did not rebuild the chain at the cap");
            document.apply(redo);
            check(document.size() == 0, "redo did not remove the chain again");
        }},
        {"properties_lists_every_property_by_name", [] {
            Document document;
            document.apply(Change().create("a", "cube", {{"size", 2.0}, {"name", std::string("A")}}));
            const auto& properties = document.properties("a");
            check(properties.size() == 2 && properties.begin()->first == "name", "properties by name");
            check(std::get<double>(properties.at("size")) == 2.0, "property value");
            bool threw = false;
            try { document.properties("missing"); } catch (const std::invalid_argument&) { threw = true; }
            check(threw, "properties of an unknown ID");
        }},
        {"preorder_is_cached_and_follows_changes", [] {
            auto document = tree();                         // a { b { c }, d }, e
            const auto* first = &document.preorder();
            check(&document.preorder() == first, "preorder is rebuilt without a change");
            Change move;
            move.move("e", "b", 0);
            document.apply(move);
            check(document.preorder() == std::vector<std::string>{"a", "b", "e", "c", "d"}, "stale preorder");
        }},
        {"preorder_follows_creates_removes_and_replaces", [] {
            auto document = tree();
            check(document.preorder() == document.objects(), "objects() is not a copy of preorder()");
            document.apply(Change().set("c", "size", 1.0));
            check(document.preorder() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "a set changed it");
            document.apply(Change().create_child("b", "x", "cube", {}, 0));
            check(document.preorder() == std::vector<std::string>{"a", "b", "x", "c", "d", "e"}, "after a create");
            document.apply(Change().remove("b"));
            check(document.preorder() == std::vector<std::string>{"a", "d", "e"}, "after a remove");
            Document copy(document);
            check(copy.preorder() == document.preorder(), "copy");
            document.replace(tree());
            check(document.preorder() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "after a replace");
            Document moved(std::move(document));
            check(moved.preorder().size() == 5 && document.preorder().empty(), "a move kept a stale preorder");
        }},
        {"batched_removal_undoes_to_the_same_positions", [] {
            Document document;
            Change make;
            for (const char* id : {"p", "q"}) make.create(id, "group");
            for (int i = 0; i < 8; ++i) make.create_child("p", "c" + std::to_string(i), "cube");
            document.apply(make);
            const auto before = document.children("p");
            Change remove;
            remove.remove("c5").remove("c1").remove("c6").remove("c0");
            const auto inverse = document.apply(remove);
            check(document.children("p") == std::vector<std::string>{"c2", "c3", "c4", "c7"}, "compaction");
            document.apply(inverse);
            check(document.children("p") == before, "positions not restored");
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
        {"batched_and_one_at_a_time_removal_agree", [] {
            // Random changes, half of them removals only, applied in one apply and one edit per apply. The states
            // after the change, after undo and after redo, and the inverses, must be the same.
            std::mt19937 random(1);
            int batched_rounds = 0;
            for (int round = 0; round < 300; ++round) {
                const int count = 40 + round % 80;
                const auto original = random_forest(random, count);
                const bool removals_only = round % 2 == 0;
                Document sequential(original);
                Change change;
                std::vector<Change> edits, inverses;
                const int wanted = 1 + int(random() % 40);
                for (int e = 0; e < wanted && sequential.size() > 0; ++e) {
                    const auto& ids = sequential.preorder();
                    const auto pick = [&] { return ids[random() % ids.size()]; };
                    const auto parent = [&] { return random() % 4 == 0 ? std::string() : pick(); };
                    const auto position = [&] {
                        return random() % 2 ? static_cast<std::size_t>(-1) : std::size_t(random() % 4);
                    };
                    Change edit;
                    switch (removals_only ? 0 : random() % 6) {
                    case 0: case 1: case 2: edit.remove(pick()); break;
                    case 3: edit.create_child(parent(), numbered(int(random() % (count + 10))), "cube",
                        {{"size", 1.0}}, position()); break;
                    case 4: edit.move(pick(), parent(), position()); break;
                    default: edit.set(pick(), "size", double(random() % 3)); break;
                    }
                    try {
                        inverses.push_back(sequential.apply(edit));
                    } catch (const std::invalid_argument&) {
                        continue;
                    }
                    change.append(edit);
                    edits.push_back(std::move(edit));
                }
                if (removals_only) {
                    std::map<std::string, int> removals;
                    for (const auto& edit : change.edits()) ++removals[std::string(original.parent(edit.id))];
                    for (const auto& entry : removals)
                        if (entry.second > 1) {
                            ++batched_rounds;
                            break;
                        }
                }
                Change sequential_inverse;
                for (auto it = inverses.rbegin(); it != inverses.rend(); ++it) sequential_inverse.append(*it);

                Document batched(original);
                const auto inverse = batched.apply(change);
                const auto after = exact_state(sequential);
                check(exact_state(batched) == after, "the batched apply left another state");
                check(same_edits(inverse, sequential_inverse), "the batched apply returned another inverse");
                check(batched.preorder() == Document(batched).objects(), "a stale preorder after the change");

                batched.apply(inverse);
                for (auto it = inverses.rbegin(); it != inverses.rend(); ++it) sequential.apply(*it);
                check(exact_state(batched) == exact_state(original), "the batched undo is not exact");
                check(exact_state(sequential) == exact_state(original), "the one-at-a-time undo is not exact");

                batched.apply(change);
                for (const auto& edit : edits) sequential.apply(edit);
                check(exact_state(batched) == after && exact_state(sequential) == after, "redo is not exact");
            }
            check(batched_rounds > 100, "too few rounds remove two siblings in one change");
        }},
        {"equal_ref_and_time_sets_are_no_ops", [] {
            Document document;
            Change make;
            make.create("a", "x", {{"at", Time{3}}, {"to", Ref{"a"}}}).create("b", "x");
            document.apply(make);
            const auto revision = document.revision();
            Change same;
            same.set("a", "at", Time{3}).set("a", "to", Ref{"a"});
            check(document.apply(same).empty() && document.revision() == revision,
                "an equal set changed the document");
            Change other;
            other.set("a", "at", Time{4}).set("a", "to", Ref{"b"});
            const auto inverse = document.apply(other);
            check(document.revision() == revision + 1 && inverse.edits().size() == 2, "a different set did nothing");
            check(std::get<Time>(*document.get("a", "at")) == Time{4} &&
                std::get<Ref>(*document.get("a", "to")).id == "b", "a different set was not stored");
            check(!(DocumentValue(Time{3}) == DocumentValue(std::int64_t(3))), "a Time equals an integer");
            check(!(DocumentValue(Ref{"a"}) == DocumentValue(std::string("a"))), "a Ref equals a string");
        }},
        {"times_compare_and_add", [] {
            check(Time{2} + Time{3} == Time{5} && Time{2} - Time{3} == Time{-1} && Time{4} * 3 == Time{12},
                "arithmetic");
            check(Time{1} < Time{2} && Time{2} <= Time{2} && Time{3} > Time{2} && Time{2} >= Time{2} &&
                Time{1} != Time{2} && !(Time{2} < Time{2}), "comparison");
            check(flicks_per_second == 705'600'000 && time_limit == std::int64_t(1) << 52, "constants");
            check(within_time_limit(Time{time_limit}) && within_time_limit(Time{-time_limit}) &&
                within_time_limit(Time{0}), "inside the limit");
            check(!within_time_limit(Time{time_limit + 1}) && !within_time_limit(Time{-time_limit - 1}) &&
                !within_time_limit(Time{std::numeric_limits<std::int64_t>::min()}) &&
                !within_time_limit(Time{std::numeric_limits<std::int64_t>::max()}), "beyond the limit");
        }},
        {"removing_a_recreated_id_again_agrees", [] {
            // c1 leaves p, comes back under q and leaves again, so its stored parent is not where it goes from.
            agrees_with_one_edit_per_apply(family(),
                {Change().remove("c1"), Change().create_child("q", "c1", "cube"), Change().remove("c1")});
            agrees_with_one_edit_per_apply(family(), {Change().remove("c1"), Change().remove("c3"),
                Change().create_child("q", "c1", "cube", {}, 0), Change().remove("c4"), Change().remove("c1")});
        }},
        {"removing_children_then_their_parent_or_ancestor_agrees", [] {
            agrees_with_one_edit_per_apply(family(),
                {Change().remove("c1"), Change().remove("c4"), Change().remove("c2"), Change().remove("p")});
            agrees_with_one_edit_per_apply(family(),
                {Change().remove("c4"), Change().remove("c0"), Change().remove("a")});
            agrees_with_one_edit_per_apply(family(), {Change().remove("c5"), Change().remove("c3"),
                Change().remove("b"), Change().remove("p"), Change().remove("q")});
        }},
        {"batched_removal_reports_each_object", [] {
            auto document = family();
            document.apply(Change().create_child("c3", "g", "cube", {{"name", std::string("G")}}));
            std::vector<DocumentChange> seen;
            document.subscribe([&](const DocumentChange& change) { seen.push_back(change); });
            const auto revision = document.revision();
            document.apply(Change().remove("c3").remove("c1").remove("c5"));
            check(seen.size() == 1, "one apply notified more than once");
            const auto& report = seen.front();
            check(report.objects == std::vector<std::string>{"c3", "g", "c1", "c5"}, "objects or their order");
            check(report.properties == std::vector<std::string>{"size", "name"}, "properties or their order");
            check(report.changes.size() == 4 && report.revision == revision + 1 && !report.replaced, "the summary");
            for (std::size_t i = 0; i < report.changes.size(); ++i) {
                const auto& entry = report.changes[i];
                check(entry.id == report.objects[i] && entry.removed && !entry.created && !entry.moved, "the flags");
                check(entry.properties == std::vector<std::string>{entry.id == "g" ? "name" : "size"},
                    "an object's properties");
            }
        }},
        {"a_bad_edit_after_many_removals_changes_nothing", [] {
            Document document;
            Change make, change;
            make.create("p", "group").create("kept", "cube");
            for (int i = 0; i < 1000; ++i) make.create_child("p", numbered(i), "cube");
            document.apply(make);
            for (int i = 0; i < 1000; ++i) change.remove(numbered(i));
            change.move("kept", "missing");
            const auto before = exact_state(document);
            const auto revision = document.revision();
            int notified = 0;
            document.subscribe([&](const DocumentChange&) { ++notified; });
            check(message_of(document, change) == "Unknown parent ID: missing", "the bad move was not refused");
            check(exact_state(document) == before && document.revision() == revision && notified == 0,
                "a refused change touched the document");
        }},
        {"removing_children_then_their_parent_and_its_ancestor_agrees", [] {
            agrees_with_one_edit_per_apply(family(),
                {Change().remove("c1"), Change().remove("c4"), Change().remove("p"), Change().remove("a")});
        }},
        {"dangling_references_are_refused", [] {
            Document document;
            Change make;
            make.create("cube", "cube").create("chan", "channel", {{"target", Ref{"cube"}}});
            document.apply(make);
            Change remove_target, point_away, both;
            remove_target.remove("cube");
            point_away.set("chan", "target", Ref{"missing"});
            both.remove("chan").remove("cube");
            check(throws(document, remove_target) && document.contains("cube"), "a referenced object was removed");
            check(throws(document, point_away), "a Ref to a missing object was set");
            check(document.referrers("cube") == std::vector<Referrer>{{"chan", "target"}}, "index");
            document.apply(both);
            check(document.referrers("cube").empty(), "the index kept a removed referrer");
        }},
        {"undo_and_redo_keep_references_whole", [] {
            Document document;
            UndoStack undo(document);
            undo.commit("Make", Change().create("cube", "cube"));
            undo.commit("Channel", Change().create("chan", "channel", {{"target", Ref{"cube"}}}));
            undo.commit("Delete", Change().remove("chan").remove("cube"));
            for (int i = 0; i < 3; ++i) {
                check(undo.undo(), "undo");
                for (const char* id : {"cube", "chan"})
                    check(sorted(document.referrers(id)) == oracle(document, id), "the index differs from a rebuild");
            }
            check(!document.contains("cube") && document.referrers("cube").empty(), "after three undos");
            for (int i = 0; i < 3; ++i) check(undo.redo(), "redo");
            check(!document.contains("cube") && !document.contains("chan"), "after three redos");
        }},
        {"replace_and_copies_carry_the_index", [] {
            Document document, other;
            other.apply(Change().create("a", "x").create("b", "x", {{"to", Ref{"a"}}}));
            document.replace(std::move(other));
            const Document copy(document);
            check(document.referrers("a") == std::vector<Referrer>{{"b", "to"}} &&
                copy.referrers("a") == document.referrers("a"), "replace or a copy lost the index");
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
        {"references_are_judged_on_the_final_state", [] {
            // t is the target, r refers to it, u is another object.
            const auto base = [] {
                Document document;
                document.apply(Change().create("t", "x").create("u", "x").create("r", "x", {{"to", Ref{"t"}}}));
                return document;
            };
            const std::vector<std::string> ids{"t", "u", "r", "late", "new", "s", "kid", "missing", ""};
            const std::vector<Change> valid{
                Change().create("late", "x", {{"to", Ref{"new"}}}).create("new", "x"),
                Change().remove("t").create("t", "y"),
                Change().remove("r").remove("t"),
                Change().remove("t").remove("r"),
                Change().set("r", "to", Ref{"u"}).remove("t"),
                Change().remove("t").set("r", "to", Ref{"u"}),
                Change().set("r", "to", 1.0).remove("t"),
                Change().remove("t").unset("r", "to"),
                Change().remove("r").create("r", "x").remove("t"),
                Change().set("r", "to", Ref{"missing"}).remove("r"),
                Change().create("s", "x", {{"me", Ref{"s"}}}),
                Change().create_child("t", "kid", "x", {{"up", Ref{"t"}}}).remove("r").remove("t"),
                Change().create("late", "x", {{"to", Ref{"t"}}}).remove("late").create("late", "x").remove("r")
                    .remove("t"),
            };
            for (std::size_t i = 0; i < valid.size(); ++i) {
                auto document = base();
                const auto before = exact_state(document);
                Change inverse;
                try {
                    inverse = document.apply(valid[i]);
                } catch (const std::invalid_argument& error) {
                    check(false, ("valid change " + std::to_string(i) + " refused: " + error.what()).c_str());
                }
                const auto after = exact_state(document);
                check(index_is_whole(document, ids), ("index after change " + std::to_string(i)).c_str());
                const auto redo = document.apply(inverse);
                check(exact_state(document) == before && index_is_whole(document, ids),
                    ("undo of change " + std::to_string(i)).c_str());
                document.apply(redo);
                check(exact_state(document) == after && index_is_whole(document, ids),
                    ("redo of change " + std::to_string(i)).c_str());
            }
            const std::vector<std::pair<Change, std::string>> refused{
                {Change().remove("t"), "r.to"},
                {Change().set("r", "to", 1.0).set("r", "to", Ref{"t"}).remove("t"), "r.to"},
                {Change().remove("r").create("r", "x", {{"to", Ref{"t"}}}).remove("t"), "r.to"},
                {Change().remove("t").create_child("u", "t", "x").remove("u"), "r.to"},
                {Change().create("e", "x", {{"to", Ref{""}}}), "e.to"},
                {Change().set("u", "to", Ref{""}), "u.to"},
                {Change().set("u", "to", Ref{"gone"}).create("gone", "x").remove("gone"), "u.to"},
                {Change().create("n", "x", {{"to", Ref{"t"}}}).set("r", "to", Ref{"u"}).remove("t"), "n.to"},
                {Change().set("u", "to", Ref{"u"}).remove("u").create("u", "x", {{"to", Ref{"w"}}}), "u.to"},
            };
            for (std::size_t i = 0; i < refused.size(); ++i) {
                auto document = base();
                const auto before = exact_state(document);
                const auto revision = document.revision();
                int notified = 0;
                document.subscribe([&](const DocumentChange&) { ++notified; });
                check(message_of(document, refused[i].first) == "Dangling reference: " + refused[i].second,
                    ("refusal " + std::to_string(i)).c_str());
                check(exact_state(document) == before && document.revision() == revision && notified == 0,
                    ("refusal " + std::to_string(i) + " touched the document").c_str());
            }
        }},
        {"references_move_with_sets_and_unsets", [] {
            Document document;
            document.apply(Change().create("t", "x").create("u", "x")
                .create("r", "x", {{"a", Ref{"t"}}, {"b", Ref{"t"}}}));
            check(sorted(document.referrers("t")) == std::vector<Referrer>{{"r", "a"}, {"r", "b"}}, "two properties");
            const auto unset = document.apply(Change().unset("r", "a"));
            check(document.referrers("t") == std::vector<Referrer>{{"r", "b"}}, "an unset kept its entry");
            check(message_of(document, Change().remove("t")) == "Dangling reference: r.b", "the other property");
            const auto moved = document.apply(Change().set("r", "b", Ref{"u"}));
            check(document.referrers("t").empty() && document.referrers("u") == std::vector<Referrer>{{"r", "b"}},
                "a Ref overwritten by a Ref");
            const auto plain = document.apply(Change().set("r", "b", std::string("u")));
            check(document.referrers("u").empty() && index_is_whole(document), "a Ref overwritten by text");
            document.apply(plain);
            check(document.referrers("u") == std::vector<Referrer>{{"r", "b"}}, "undo of the text");
            document.apply(moved);
            check(document.referrers("u").empty() && document.referrers("t") == std::vector<Referrer>{{"r", "b"}},
                "undo of the new Ref");
            document.apply(unset);
            check(sorted(document.referrers("t")) == std::vector<Referrer>{{"r", "a"}, {"r", "b"}} &&
                index_is_whole(document), "undo of the unset");
        }},
        {"moves_and_replaces_keep_the_index", [] {
            Document source;
            source.apply(Change().create("a", "x").create("b", "x", {{"to", Ref{"a"}}}));
            Document moved(std::move(source));
            check(moved.referrers("a") == std::vector<Referrer>{{"b", "to"}} && source.referrers("a").empty(),
                "a move lost or left the index");
            check(message_of(moved, Change().remove("a")) == "Dangling reference: b.to", "the moved index");
            // A stale entry would make b a referrer of a in the moved-from document and refuse the removal.
            source.apply(Change().create("a", "x").create("b", "x"));
            check(!throws(source, Change().remove("a")), "the moved-from document kept its index");
            Document target;
            target.apply(Change().create("z", "x", {{"self", Ref{"z"}}}));
            target.replace(std::move(moved));
            check(target.referrers("z").empty() && target.referrers("a") == std::vector<Referrer>{{"b", "to"}},
                "replace kept the old index or lost the new one");
            check(moved.referrers("a").empty() && moved.size() == 0, "the replaced-from document kept its index");
            target.replace(std::move(target));
            check(target.referrers("a") == std::vector<Referrer>{{"b", "to"}} && index_is_whole(target, {"z"}),
                "a replace with itself lost the index");
            Document copy(target);
            copy.apply(Change().remove("b").remove("a"));
            check(target.referrers("a").size() == 1 && copy.referrers("a").empty() && index_is_whole(copy, {"a"}),
                "a copy shares the index");
            check(throws(target, Change().remove("a")), "the original lost its index to the copy");
        }},
        {"batched_removal_with_referrers_among_the_siblings", [] {
            // a { p { c0 .. c5 }, b }, q, where c1 refers to c4, c3 to c5, q to c2 and c0 to itself.
            auto document = family();
            document.apply(Change().set("c1", "to", Ref{"c4"}).set("c3", "to", Ref{"c5"}).set("q", "to", Ref{"c2"})
                .set("c0", "to", Ref{"c0"}));
            const auto before = exact_state(document);
            check(message_of(document, Change().remove("c5").remove("c4").remove("c1")) == "Dangling reference: c3.to",
                "a batched removal left a referrer");
            check(message_of(document, Change().remove("c1").remove("c2").remove("c4")) == "Dangling reference: q.to",
                "a batched removal left an outside referrer");
            check(exact_state(document) == before, "a refused batch touched the document");
            agrees_with_one_edit_per_apply(document,
                {Change().remove("c1"), Change().remove("c4"), Change().remove("c3"), Change().remove("c5"),
                    Change().remove("c0")});
            agrees_with_one_edit_per_apply(document,
                {Change().remove("q"), Change().remove("c1"), Change().remove("c3"), Change().remove("p"),
                    Change().remove("a")});
            Document batched(document);
            const auto inverse = batched.apply(Change().remove("c5").remove("c3").remove("c0").remove("c4")
                .remove("c1"));
            check(batched.children("p") == std::vector<std::string>{"c2"} &&
                index_is_whole(batched, {"c0", "c1", "c3", "c4", "c5"}), "the index after a batched removal");
            batched.apply(inverse);
            check(exact_state(batched) == before && index_is_whole(batched), "the index after its undo");
        }},
        {"references_agree_with_a_rebuild_in_random_changes", [] {
            // Random changes on random forests with references. A copy that stores each Ref as text replays the
            // structure without reference checks, so it predicts the outcome: its own refusal, a dangling reference
            // at the end, or success with the same state. Every accepted change undoes and redoes exactly.
            std::mt19937 random(1);
            int accepted = 0, dangling = 0;
            for (int round = 0; round < 600; ++round) {
                const int count = 8 + round % 24;
                const auto original = random_reference_forest(random, count);
                const auto ids = reference_ids(count);
                check(index_is_whole(original, ids), "the index after a random make");
                const auto change = random_reference_change(random, count);

                auto model = plain_copy(original);
                std::string predicted;
                try { model.apply(plain_change(change)); } catch (const std::invalid_argument& error) {
                    predicted = error.what();
                }
                std::vector<std::string> dangles;
                if (predicted.empty())
                    for (const auto& id : model.preorder())
                        for (const auto& entry : model.properties(id)) {
                            const auto* text = std::get_if<std::string>(&entry.second);
                            if (text && !model.contains(text->substr(1))) dangles.push_back(id + "." + entry.first);
                        }

                Document document(original);
                const auto before = exact_state(document);
                const auto revision = document.revision();
                std::string message;
                Change inverse;
                try { inverse = document.apply(change); } catch (const std::invalid_argument& error) {
                    message = error.what();
                }
                if (!predicted.empty() || !dangles.empty()) {
                    const std::string prefix = "Dangling reference: ";
                    if (predicted.empty()) {
                        check(message.compare(0, prefix.size(), prefix) == 0 && std::find(dangles.begin(),
                            dangles.end(), message.substr(prefix.size())) != dangles.end(),
                            ("round " + std::to_string(round) + " named no dangling reference: " + message).c_str());
                        ++dangling;
                    } else {
                        check(message == predicted, ("round " + std::to_string(round) + " refused with " + message +
                            " instead of " + predicted).c_str());
                    }
                    check(exact_state(document) == before && document.revision() == revision,
                        "a refused change touched the document");
                    continue;
                }
                check(message.empty(), ("round " + std::to_string(round) + " refused: " + message).c_str());
                ++accepted;
                const auto after = exact_state(document);
                check(exact_state(plain_copy(document)) == exact_state(model), "the change left another state");
                check(index_is_whole(document, ids), "the index after a random change");
                Change redo;
                try { redo = document.apply(inverse); } catch (const std::invalid_argument& error) {
                    check(false, ("round " + std::to_string(round) + " undo refused: " + error.what()).c_str());
                }
                check(exact_state(document) == before && index_is_whole(document, ids), "a random undo");
                try { document.apply(redo); } catch (const std::invalid_argument& error) {
                    check(false, ("round " + std::to_string(round) + " redo refused: " + error.what()).c_str());
                }
                check(exact_state(document) == after && index_is_whole(document, ids), "a random redo");
            }
            check(accepted > 100 && dangling > 100, "too few rounds accepted or refused a dangling reference");
        }},
        {"references_stay_whole_through_random_undo_steps", [] {
            // Two or three random valid changes committed as separate steps, merged by one key or in one group,
            // then undone, redone and undone again; each undo and redo reaches the state its step started from.
            // Merged rounds where two consecutive commits only set and unset, one of them a Ref, so a coalesced
            // slot holds a Ref.
            std::mt19937 random(1);
            int separate = 0, merged = 0, grouped = 0, coalesced_refs = 0;
            const auto sets_only = [](const Change& change) {
                return std::all_of(change.edits().begin(), change.edits().end(), [](const Change::Edit& edit) {
                    return edit.kind == Change::Kind::Set || edit.kind == Change::Kind::Unset;
                });
            };
            const auto sets_ref = [](const Change& change) {
                return std::any_of(change.edits().begin(), change.edits().end(), [](const Change::Edit& edit) {
                    return edit.kind == Change::Kind::Set && std::holds_alternative<Ref>(edit.value);
                });
            };
            for (int round = 0; round < 300; ++round) {
                const int count = 8 + round % 24;
                Document document(random_reference_forest(random, count));
                const auto ids = reference_ids(count);
                UndoStack undo(document);
                const int mode = round % 3;
                std::vector<ExactState> checkpoints{exact_state(document)};
                if (mode == 2) undo.begin_group("Group");
                const int commits = 2 + int(random() % 2);
                std::optional<Change> previous;
                bool coalesced_ref = false;
                for (int k = 0; k < commits; ++k) {
                    std::optional<Change> valid;
                    for (int attempt = 0; attempt < 1000 && !valid; ++attempt) {
                        // Merged rounds favor a single Set, often of a Ref, so their commits coalesce.
                        auto change = mode == 1 && random() % 2 ? random_set(random, count) :
                            random_reference_change(random, count);
                        Document probe(document);
                        try {
                            probe.apply(change);
                            valid = std::move(change);
                        } catch (const std::invalid_argument&) {
                        }
                    }
                    check(valid.has_value(), ("round " + std::to_string(round) + " found no valid change").c_str());
                    const auto state = undo.state();
                    undo.commit("Edit", *valid, mode == 1 ? "drag" : "");
                    check(index_is_whole(document, ids), "the index after a commit");
                    if (undo.state() == state) continue;
                    if (mode == 0 || checkpoints.size() == 1) checkpoints.push_back(exact_state(document));
                    else checkpoints.back() = exact_state(document);
                    if (mode == 1 && previous && sets_only(*previous) && sets_only(*valid) &&
                            (sets_ref(*previous) || sets_ref(*valid)))
                        coalesced_ref = true;
                    previous = std::move(valid);
                }
                if (mode == 2) undo.end_group();
                (mode == 0 ? separate : mode == 1 ? merged : grouped) += checkpoints.size() > 1;
                coalesced_refs += coalesced_ref;
                const auto steps = checkpoints.size() - 1;
                for (int pass = 0; pass < 3; ++pass) {
                    const bool undoing = pass != 1;
                    for (std::size_t i = 0; i < steps; ++i) {
                        const auto reached = undoing ? steps - 1 - i : i + 1;
                        check(undoing ? undo.undo() : undo.redo(), "a step is missing");
                        check(exact_state(document) == checkpoints[reached] && index_is_whole(document, ids),
                            ("round " + std::to_string(round) + " pass " + std::to_string(pass) + " step " +
                                std::to_string(i) + " is not exact").c_str());
                    }
                    check(undoing ? !undo.can_undo() : !undo.can_redo(), "an extra step");
                }
            }
            check(separate > 50 && merged > 50 && grouped > 50, "too few rounds changed the document");
            check(coalesced_refs > 10, ("only " + std::to_string(coalesced_refs) +
                " merged rounds coalesced a Ref").c_str());
        }},
        {"a_refusal_names_the_smallest_dangling_referrer", [] {
            // Whatever order the referrers were created in, and after undo and redo rebuild the index.
            Document document;
            UndoStack undo(document);
            undo.commit("Target", Change().create("t", "x"));
            undo.commit("First", Change().create("r1", "x", {{"to", Ref{"t"}}}));
            undo.commit("Second", Change().create("r0", "x", {{"to", Ref{"t"}}}));
            for (int cycle = 0; cycle < 4; ++cycle) {
                check(message_of(document, Change().remove("t")) == "Dangling reference: r0.to",
                    ("cycle " + std::to_string(cycle)).c_str());
                for (int i = 0; i < 1 + cycle % 2; ++i) check(undo.undo(), "undo");
                for (int i = 0; i < 1 + cycle % 2; ++i) check(undo.redo(), "redo");
            }
            Document many;
            Change make;
            make.create("t", "x").create("u", "x");
            for (int i = 63; i > 0; --i)
                make.create("r" + std::to_string(i), "x", {{i % 2 ? "b" : "a", Ref{i % 3 ? "t" : "u"}}});
            make.create("r0", "y", {{"z", Ref{"t"}}, {"b", Ref{"u"}}});
            many.apply(make);
            check(message_of(many, Change().remove("t")) == "Dangling reference: r0.z", "one target");
            check(message_of(many, Change().remove("u").remove("t")) == "Dangling reference: r0.b", "two targets");
            check(message_of(many, Change().remove("t").remove("u")) == "Dangling reference: r0.b",
                "two targets in the other order");
            check(message_of(many, Change().remove("r0").remove("t")) == "Dangling reference: r1.b",
                "the smallest remaining referrer");
        }},
        {"group_commits_are_each_consistent_and_undo_whole", [] {
            // Each commit in a group is applied by itself and must leave no dangling reference, so the channel
            // goes before its target. Undo and redo apply the whole group at once and are never refused.
            Document document;
            UndoStack undo(document);
            undo.commit("Make", Change().create("cube", "cube").create("other", "cube")
                .create("chan", "channel", {{"target", Ref{"cube"}}}));
            const auto made = exact_state(document);
            undo.begin_group("Delete");
            const auto refusal = [&] {
                try {
                    undo.commit("Delete Cube", Change().remove("cube"));
                } catch (const std::invalid_argument& error) {
                    return std::string(error.what());
                }
                return std::string();
            }();
            undo.end_group();
            check(refusal == "Dangling reference: chan.target" && exact_state(document) == made &&
                undo.undo_label() == "Make", "a group removed a referenced cube before its channel");
            undo.begin_group("Delete");
            undo.commit("Delete Channel", Change().remove("chan"));
            undo.commit("Delete Cube", Change().remove("cube"));
            undo.end_group();
            const auto deleted = exact_state(document);
            undo.begin_group("Retarget");
            undo.commit("Add", Change().create("a", "x"));
            undo.commit("Aim", Change().set("other", "to", Ref{"a"}));
            undo.commit("Aim", Change().set("other", "to", Ref{"other"}));
            undo.commit("Remove", Change().remove("a"));
            undo.end_group();
            const auto retargeted = exact_state(document);
            for (int cycle = 0; cycle < 2; ++cycle) {
                check(undo.undo() && exact_state(document) == deleted && index_is_whole(document, {"a"}), "undo 1");
                check(undo.undo() && exact_state(document) == made && index_is_whole(document), "undo 2");
                check(undo.redo() && exact_state(document) == deleted && index_is_whole(document), "redo 1");
                check(undo.redo() && exact_state(document) == retargeted && index_is_whole(document, {"a"}),
                    "redo 2");
            }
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
        {"remove_with_referrers_takes_chains", [] {
            Document document;
            document.apply(Change().create("a", "x").create("b", "x", {{"to", Ref{"a"}}})
                .create("c", "x", {{"to", Ref{"b"}}}).create("g", "x").create_child("g", "d", "x", {{"to", Ref{"a"}}}));
            document.apply(remove_with_referrers(document, {"a"}));
            check(document.objects() == std::vector<std::string>{"g"}, "a chain or a child referrer was left");
        }},
        {"remove_with_referrers_orders_its_removals", [] {
            // b and d refer to a and c to b; e refers to g's child f, and g's child h to g.
            Document document;
            document.apply(Change().create("a", "x").create("d", "x", {{"to", Ref{"a"}}})
                .create("b", "x", {{"to", Ref{"a"}}}).create("c", "x", {{"to", Ref{"b"}}}).create("g", "x")
                .create_child("g", "f", "x").create_child("g", "h", "x", {{"to", Ref{"g"}}})
                .create("e", "x", {{"to", Ref{"f"}}}).create("k", "x"));
            const auto before = exact_state(document);
            check(remove_with_referrers(document, {"zz"}).empty(), "an unknown ID removed something");
            const auto change = remove_with_referrers(document, {"zz", "g", "a", "f", "a"});
            std::vector<std::string> removed;
            for (const auto& edit : change.edits()) {
                check(edit.kind == Change::Kind::Remove, "the change does more than remove");
                removed.push_back(edit.id);
            }
            // The referrers in discovery order, each target's sorted by object, then the IDs given, without the
            // unknown one, the repeat and the descendant that g's removal carries.
            check(removed == std::vector<std::string>{"e", "b", "d", "c", "g", "a"}, "the removals' order");
            auto undo = document.apply(change);
            check(document.objects() == std::vector<std::string>{"k"} && index_is_whole(document, {"a", "g"}),
                "the removal left an object or a reference");
            document.apply(undo);
            check(exact_state(document) == before && index_is_whole(document), "undo did not restore everything");
        }},
        {"remove_with_referrers_ends_on_cycles", [] {
            // p refers to its child q, q to p and to itself, and r to q.
            Document document;
            document.apply(Change().create("p", "x", {{"to", Ref{"q"}}})
                .create_child("p", "q", "x", {{"to", Ref{"p"}}, {"self", Ref{"q"}}})
                .create("r", "x", {{"to", Ref{"q"}}}).create("s", "x"));
            const auto change = remove_with_referrers(document, {"q"});
            // q is not removed by name, because the removal of its parent p carries it.
            check(change.edits().size() == 2 && change.edits()[0].id == "p" && change.edits()[1].id == "r",
                "an ancestor that refers to the target is not removed alone");
            document.apply(change);
            check(document.objects() == std::vector<std::string>{"s"} && index_is_whole(document, {"p", "q"}),
                "the cycle was not removed whole");
        }},
        {"remove_with_referrers_removes_the_smallest_closed_set", [] {
            // Against a fixed point: the subtrees of the IDs, grown by the subtree of every object with a Ref into
            // them until nothing changes.
            std::mt19937 random(1);
            for (int round = 0; round < 300; ++round) {
                Document document = random_reference_forest(random, 30);
                const auto before = exact_state(document);
                std::vector<std::string> ids;
                for (int i = 1 + int(random() % 3); i > 0; --i) ids.push_back(numbered(int(random() % 32)));
                std::set<std::string> gone;
                const auto take = [&](const std::string& id) {
                    std::vector<std::string> stack{id};
                    while (!stack.empty()) {
                        auto at = std::move(stack.back());
                        stack.pop_back();
                        for (const auto& child : document.children(at)) stack.push_back(child);
                        gone.insert(std::move(at));
                    }
                };
                for (const auto& id : ids)
                    if (document.contains(id)) take(id);
                for (bool grew = true; grew;) {
                    grew = false;
                    for (const auto& object : document.preorder()) {
                        if (gone.count(object)) continue;
                        for (const auto& entry : document.properties(object)) {
                            const auto* ref = std::get_if<Ref>(&entry.second);
                            if (ref && gone.count(ref->id)) {
                                take(object);
                                grew = true;
                                break;
                            }
                        }
                    }
                }
                std::vector<std::string> kept;
                for (const auto& object : document.preorder())
                    if (!gone.count(object)) kept.push_back(object);
                const auto change = remove_with_referrers(document, ids);
                std::set<std::string> named;
                for (const auto& edit : change.edits())
                    check(edit.kind == Change::Kind::Remove && named.insert(edit.id).second,
                        "an object is removed twice");
                const auto undo = document.apply(change);
                check(document.objects() == kept && index_is_whole(document), "the removal is not the closed set");
                document.apply(undo);
                check(exact_state(document) == before, "undo did not restore the forest");
            }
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
        {"blob_sha256_shape_validation_and_zero_copy_sharing", [] {
            check(sha256_hex("") ==
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "empty sha256 vector");
            check(sha256_hex("abc") ==
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "abc sha256 vector");

            std::vector<std::uint8_t> raw(24, 0x2a);
            const auto blob = Blob::from_bytes(raw, BlobDType::Float32, {2, 3}, "application/x-positions");
            check(blob.byte_size() == 24 && blob.dtype == BlobDType::Float32 &&
                blob.shape == std::vector<std::uint64_t>({2, 3}) && blob.mime == "application/x-positions" &&
                blob.hash == sha256_hex(raw.data(), raw.size()), "blob metadata");

            const auto auto_shaped = Blob::from_bytes(std::vector<std::uint8_t>(16, 1), BlobDType::Float64);
            check(auto_shaped.shape == std::vector<std::uint64_t>({2}), "inferred 1D element shape");

            auto threw_invalid = [](auto fn) {
                try { fn(); } catch (const std::invalid_argument&) { return true; }
                return false;
            };
            check(threw_invalid([] { Blob::from_bytes({1, 2, 3}, BlobDType::Float32); }),
                "unaligned byte count refused");
            check(threw_invalid([] { Blob::from_bytes(std::vector<std::uint8_t>(16, 0), BlobDType::Float32, {2, 3}); }),
                "mismatched shape refused");
            check(threw_invalid([] {
                Blob::from_bytes({}, BlobDType::Float32,
                    {std::numeric_limits<std::uint64_t>::max(), 2});
            }), "overflowing shape refused");

            Document doc;
            doc.apply(Change().create("mesh", "mesh", {{"positions", blob}}));
            const auto* stored = std::get_if<Blob>(doc.get("mesh", "positions"));
            check(stored && stored->data.get() == blob.data.get() && *stored == blob,
                "document stores blob without copying underlying buffer");
            Document copy(doc);
            const auto* copied = std::get_if<Blob>(copy.get("mesh", "positions"));
            check(copied && copied->data.get() == blob.data.get(), "document copy shares immutable blob buffer");
        }},
    });
}
