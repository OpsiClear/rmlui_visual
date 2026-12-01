#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

using namespace rmlui_visual;

namespace {

// The fastest of three runs, in seconds. Sizes are chosen so the small run takes at least 2 ms in Release.
double fastest(const std::function<void()>& setup, const std::function<void()>& run) {
    double best = 1e9;
    for (int i = 0; i < 3; ++i) {
        setup();
        const auto start = std::chrono::steady_clock::now();
        run();
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
    return best;
}

// The members of tests/scene_test.cpp's Fixture, with count cubes made directly. With a group of g, every g-th cube
// from cube-1 on is a root and the cubes after it are its children. With hidden children, the children are of a type
// that the lent registry hides.
struct Fixture {
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ObjectTypes types;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    explicit Fixture(int count, int group = 1, bool hidden_children = false) {
        context.actions = &actions;
        if (hidden_children) {
            types.add("key", {"Key", false});
            context.types = &types;
        }
        Change cubes;
        std::string root;
        for (int i = 1; i <= count; ++i) {
            auto id = "cube-" + std::to_string(i);
            if ((i - 1) % group) {
                cubes.create_child(root, std::move(id), hidden_children ? "key" : cube_object_type);
            } else {
                cubes.create(id, cube_object_type);
                root = std::move(id);
            }
        }
        document.apply(cubes);
        scene.attach(context);
    }
    ~Fixture() { scene.detach(context); }
};

// Four times the size may cost at most eight times as long: linear work takes about 4, quadratic about 16.
void linear(const char* what, const std::function<double(int)>& cost) {
    const double small = cost(20000), large = cost(80000);
    check(large / small < 8, what);
}

// Eight times the size may cost at most three times as long: constant work takes about 1, linear about 8.
void constant(const char* what, const std::function<double(int)>& cost) {
    const double small = cost(2500), large = cost(20000);
    check(large / small < 3, what);
}

}

int main() {
    return run_cases("scale_test.cpp", {
        {"select_all_is_linear", [] {
            linear("Select All is not linear", [](int n) {
                Fixture f(n);
                return fastest([&] { f.selection.clear(); }, [&] { f.actions.invoke(select_all_action); });
            });
        }},
        {"select_all_of_shown_objects_is_linear", [] {
            // Half the objects are hidden children of the other half.
            linear("Select All of the shown objects is not linear", [](int n) {
                Fixture f(n, 2, true);
                const double cost = fastest([&] { f.selection.clear(); }, [&] { f.actions.invoke(select_all_action); });
                check(f.selection.size() == static_cast<std::size_t>(n / 2), "Select All selected a hidden object");
                return cost;
            });
        }},
        {"delete_of_a_tenth_is_linear", [] {
            // One child of each root of ten goes, so the document's own cost of removing siblings stays small.
            linear("deleting a tenth of the objects is not linear", [](int n) {
                Fixture f(n, 10);
                std::vector<std::string> chosen;
                for (int i = 2; i <= n; i += 10) chosen.push_back("cube-" + std::to_string(i));
                return fastest([&] { f.undo.undo(); f.selection.replace(chosen); },
                    [&] { f.operators.run(delete_object_operator); });
            });
        }},
        {"delete_of_a_tenth_of_the_roots_is_linear", [] {
            // Every tenth root goes in one change, which the document compacts from its roots once.
            linear("deleting a tenth of the roots is not linear", [](int n) {
                Fixture f(n);
                std::vector<std::string> chosen;
                for (int i = 1; i <= n; i += 10) chosen.push_back("cube-" + std::to_string(i));
                return fastest([&] { f.undo.undo(); f.selection.replace(chosen); },
                    [&] { f.operators.run(delete_object_operator); });
            });
        }},
        {"repeated_polls_are_memoized", [] {
            Fixture f(10000);
            // Each run starts from a new selection revision, so its first poll computes.
            const auto renew = [&] {
                f.selection.clear();
                f.actions.invoke(select_all_action);
            };
            const double one = fastest(renew, [&] { f.actions.status(delete_object_operator); });
            const double many = fastest(renew, [&] {
                for (int i = 0; i < 1000; ++i) f.actions.status(delete_object_operator);
            });
            // A memo keyed on revisions costs about one computation, and one that compared the selection's members
            // would cost several.
            check(many / one < 4, "a thousand polls cost more than a few computations");
        }},
        {"a_transform_change_does_not_walk_the_selection", [] {
            // Neither the scene's selection nor the inspector's copy of it is pruned by a change that removes nothing.
            constant("a transform change walks the selection", [](int n) {
                Fixture f(n);
                f.actions.invoke(select_all_action);
                InspectorModule inspector;
                inspector.attach(f.context);
                double x = 0;
                const double cost = fastest([] {}, [&] {
                    for (int i = 0; i < 1000; ++i) {
                        Transform moved;
                        moved.translation.x = ++x;
                        f.operators.run(set_transform_operator,
                            {{"object", std::string("cube-1")}, {"transform", moved}});
                    }
                });
                check(f.selection.size() == static_cast<std::size_t>(n), "the transform changes altered the selection");
                inspector.detach(f.context);
                return cost;
            });
        }},
    });
}
