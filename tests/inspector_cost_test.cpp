#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

struct Fixture {
    Document document;
    UndoStack undo{document};
    EvaluatedView view{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;

    // A lent registry must outlive the fixture, which detaches the scene last.
    explicit Fixture(ObjectTypes* types = nullptr) {
        context.types = types;
        scene.attach(context);
    }
    ~Fixture() { scene.detach(context); }
};

// Properties refreshes after every time change while the time plays, so a refresh costs what the selected objects
// hold, not the document: one selected cube among n and among 8n objects, constant against linear. The fields read the
// registry, in which the scene registers cubes, as the pane's do.
void fields_cost_what_the_selection_holds() {
    struct Setup {
        ObjectTypes types;
        Fixture f{&types};
        std::int64_t time = 0;
        explicit Setup(int n) {
            Change change;
            for (int i = 1; i <= n; ++i) {
                change.create("cube-" + std::to_string(i), "cube",
                    {{object_name_property, "Cube " + std::to_string(i)}, {object_transform_property, Transform()},
                        {object_color_property, default_object_color}});
            }
            f.document.apply(change);
            const auto selected = "cube-" + std::to_string(n / 2);
            f.selection.select(selected);
            // A keyer that drives the selected cube's transform, so each refresh reads its ten key states too.
            EvaluationProvider keyer;
            keyer.id = "keys";
            keyer.evaluate = [selected](const Document& document, Time, OverrideSink& sink) {
                sink.set(selected, object_transform_property, *document.get(selected, object_transform_property));
            };
            keyer.state = [](const Document&, Time time, std::string_view, std::string_view, std::string_view) {
                return time.flicks % 2 ? PropertyState::Keyed : PropertyState::Animated;
            };
            keyer.key_operator = "test.key";
            f.view.add_provider(std::move(keyer));
        }
        Seconds run(int refreshes) {
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < refreshes; ++i) {
                f.view.set_time(Time{++time});
                const auto fields = property_fields(f.view, f.selection, nullptr, &types);
                check(fields.size() == 5, "the form lost a field");
                check(fields[1].components[0].key == (time % 2 ? PropertyKeyState::Keyed : PropertyKeyState::Animated),
                    "the form did not read the key state");
            }
            return Seconds(std::chrono::steady_clock::now() - start);
        }
    };
    constexpr int n = 2000, refreshes = 5000;
    auto small = std::make_unique<Setup>(n), large = std::make_unique<Setup>(8 * n);
    check(constant_cost([&] { return small->run(refreshes); }, [&] { return large->run(refreshes); }),
        "a refresh grows with the document");
}

// Properties refreshes after every time change while the time plays, so with many objects selected a refresh reads
// each of them: 1,000 against 8,000 selected cubes, linear against quadratic. The colors differ only in the last
// object, so every color is compared.
void a_refresh_is_linear_in_the_selection() {
    struct Setup {
        ObjectTypes types;
        Fixture f{&types};
        std::int64_t time = 0;
        explicit Setup(int n) {
            Change change;
            std::vector<std::string> ids;
            for (int i = 1; i <= n; ++i) {
                ids.push_back("cube-" + std::to_string(i));
                change.create(ids.back(), "cube", {{object_transform_property, Transform()},
                    {object_color_property, i == n ? DocumentColor{1, 0, 0, 1} : default_object_color}});
            }
            f.document.apply(change);
            f.selection.replace(ids, ids.front());
        }
        Seconds run(int refreshes) {
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < refreshes; ++i) {
                f.view.set_time(Time{++time});
                const auto fields = property_fields(f.view, f.selection, nullptr, &types);
                check(fields.size() == 5 && fields[1].components[0].draft == "0" && fields[4].draft.empty(),
                    "the form did not show the shared location and the mixed color");
            }
            return Seconds(std::chrono::steady_clock::now() - start);
        }
    };
    constexpr int n = 1000, refreshes = 40;
    Setup small(n), large(8 * n);
    check(linear_cost([&] { return small.run(refreshes); }, [&] { return large.run(refreshes); }),
        "a refresh grows faster than the selection");
}

}

int main() {
    return run_cases("inspector_cost_test.cpp", {
        {"fields_cost_what_the_selection_holds", fields_cost_what_the_selection_holds},
        {"a_refresh_is_linear_in_the_selection", a_refresh_is_linear_in_the_selection},
    });
}
