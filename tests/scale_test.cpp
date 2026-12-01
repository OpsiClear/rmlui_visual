#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace rmlui_visual;

namespace {

// One timed run of a case, in seconds, which prepares its state before it starts the clock.
using Trial = std::function<double()>;

Trial timed(std::function<void()> setup, std::function<void()> run) {
    return [setup = std::move(setup), run = std::move(run)] {
        setup();
        const auto start = std::chrono::steady_clock::now();
        run();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
}

// The fastest of the given number of runs of large over the fastest of as many of small, with the runs interleaved so
// a busy moment of the machine slows both. Cases are sized so the small run takes at least 2 ms in Release.
double ratio(const Trial& small, const Trial& large, int runs = 3) {
    double best_small = 1e9, best_large = 1e9;
    for (int i = 0; i < runs; ++i) {
        best_small = std::min(best_small, small());
        best_large = std::min(best_large, large());
    }
    return best_large / best_small;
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

// Eight times the size may cost at most 24 times as long, in the best of five runs: linear work takes about 8, or 10
// to 14 as the larger size outgrows the caches, and quadratic work about 64. A trial keeps what it prepares alive, so
// both sizes exist while their runs interleave.
void linear(const char* what, const std::function<Trial(int)>& prepare, int size = 10000) {
    check(ratio(prepare(size), prepare(8 * size), 5) < 24, what);
}

// Eight times the size may cost at most three times as long: constant work takes about 1, linear about 8.
void constant(const char* what, const std::function<Trial(int)>& prepare) {
    check(ratio(prepare(2500), prepare(20000)) < 3, what);
}

}

int main() {
    return run_cases("scale_test.cpp", {
        {"select_all_is_linear", [] {
            // Each Select All copies every ID twice, which costs more per ID once the copies outgrow the allocator's
            // small blocks and the caches, so the case repeats it on small documents to reach the 2 ms floor.
            linear("Select All is not linear", [](int n) {
                auto f = std::make_shared<Fixture>(n);
                return timed([] {}, [f] {
                    for (int i = 0; i < 256; ++i) {
                        f->selection.clear();
                        f->actions.invoke(select_all_action);
                    }
                });
            }, 250);
        }},
        {"select_all_of_shown_objects_is_linear", [] {
            // Half the objects are hidden children of the other half.
            linear("Select All of the shown objects is not linear", [](int n) {
                auto f = std::make_shared<Fixture>(n, 2, true);
                return timed([f] { f->selection.clear(); }, [f, n] {
                    f->actions.invoke(select_all_action);
                    check(f->selection.size() == static_cast<std::size_t>(n / 2),
                        "Select All selected a hidden object");
                });
            });
        }},
        {"delete_of_a_tenth_is_linear", [] {
            // One child of each root of ten goes, so the document's own cost of removing siblings stays small.
            linear("deleting a tenth of the objects is not linear", [](int n) {
                auto f = std::make_shared<Fixture>(n, 10);
                std::vector<std::string> chosen;
                for (int i = 2; i <= n; i += 10) chosen.push_back("cube-" + std::to_string(i));
                return timed([f, chosen] { f->undo.undo(); f->selection.replace(chosen); },
                    [f] { f->operators.run(delete_object_operator); });
            });
        }},
        {"delete_of_a_tenth_of_the_roots_is_linear", [] {
            // Every tenth root goes in one change, which the document compacts from its roots once.
            linear("deleting a tenth of the roots is not linear", [](int n) {
                auto f = std::make_shared<Fixture>(n);
                std::vector<std::string> chosen;
                for (int i = 1; i <= n; i += 10) chosen.push_back("cube-" + std::to_string(i));
                return timed([f, chosen] { f->undo.undo(); f->selection.replace(chosen); },
                    [f] { f->operators.run(delete_object_operator); });
            });
        }},
        {"repeated_polls_are_memoized", [] {
            Fixture f(10000);
            // Each run starts from a new selection revision, so its first poll computes.
            const auto renew = [&] {
                f.selection.clear();
                f.actions.invoke(select_all_action);
            };
            const auto one = timed(renew, [&] { f.actions.status(delete_object_operator); });
            const auto many = timed(renew, [&] {
                for (int i = 0; i < 1000; ++i) f.actions.status(delete_object_operator);
            });
            // A memo keyed on revisions costs about one computation, and one that compared the selection's members
            // would cost several.
            check(ratio(one, many) < 4, "a thousand polls cost more than a few computations");
        }},
        {"a_transform_change_does_not_walk_the_selection", [] {
            // Neither the scene's selection nor the inspector's copy of it is pruned by a change that removes nothing.
            struct Inspected {
                Fixture f;
                InspectorModule inspector;
                double x = 0;
                explicit Inspected(int n) : f(n) {
                    f.actions.invoke(select_all_action);
                    inspector.attach(f.context);
                }
                ~Inspected() { inspector.detach(f.context); }
            };
            constant("a transform change walks the selection", [](int n) {
                auto s = std::make_shared<Inspected>(n);
                return timed([] {}, [s, n] {
                    for (int i = 0; i < 1000; ++i) {
                        Transform moved;
                        moved.translation.x = ++s->x;
                        s->f.operators.run(set_transform_operator,
                            {{"object", std::string("cube-1")}, {"transform", moved}});
                    }
                    check(s->f.selection.size() == static_cast<std::size_t>(n),
                        "the transform changes altered the selection");
                });
            });
        }},
        {"pruning_one_deleted_object_does_not_walk_the_selection", [] {
            // Every object is selected, and the change removed the one selected last. Each run puts it back and prunes
            // it again from the same change.
            struct Pruned {
                Document document;
                Selection selection;
                DocumentChange removal;
                explicit Pruned(int n) {
                    Change cubes;
                    for (int i = 1; i <= n; ++i) cubes.create("cube-" + std::to_string(i), cube_object_type);
                    document.apply(cubes);
                    selection.replace(document.preorder());
                    const auto subscription = document.subscribe([this](const DocumentChange& change) {
                        removal = change;
                    });
                    document.apply(Change().remove("cube-" + std::to_string(n)));
                    document.unsubscribe(subscription);
                }
            };
            constant("pruning one deleted object walks the selection", [](int n) {
                auto p = std::make_shared<Pruned>(n);
                const auto last = "cube-" + std::to_string(n);
                return timed([] {}, [p, n, last] {
                    for (int i = 0; i < 20000; ++i) {
                        p->selection.add(last);
                        p->selection.prune(p->document, p->removal);
                    }
                    check(p->selection.size() == static_cast<std::size_t>(n - 1) && !p->selection.contains(last),
                        "the prune did not drop the deleted object alone");
                });
            });
        }},
        {"world_matrices_are_linear", [] {
            // Chains 64 deep, each object moved by one along x from its parent, read children first so most reads
            // walk up to a cached ancestor. Each run starts with an empty cache.
            struct Chains {
                Document document;
                EvaluatedView view{document};
                explicit Chains(int n) {
                    Change change;
                    Transform step;
                    step.translation.x = 1;
                    for (int i = 0; i < n; ++i) {
                        auto id = "cube-" + std::to_string(i);
                        if (i % 64) change.create_child("cube-" + std::to_string(i - 1), id, cube_object_type,
                            {{object_transform_property, step}});
                        else change.create(id, cube_object_type, {{object_transform_property, step}});
                    }
                    document.apply(change);
                }
            };
            linear("world matrices are not linear", [](int n) {
                auto chains = std::make_shared<Chains>(n);
                return timed([] {}, [chains, n] {
                    const WorldMatrices worlds(chains->view);
                    const auto& order = chains->document.preorder();
                    for (auto at = order.rbegin(); at != order.rend(); ++at) worlds.world(*at);
                    check(worlds.world("cube-" + std::to_string(n - 1))[12] == (n - 1) % 64 + 1,
                        "the last chain's end is not at its depth");
                });
            });
        }},
    });
}
