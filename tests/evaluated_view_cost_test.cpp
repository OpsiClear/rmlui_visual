#include <rmlui_visual/evaluated_view.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

std::string numbered(int i) { return "o" + std::to_string(i); }

// A document of n objects with a double "x", and a provider that overrides every one at the time's value.
Document numbers(int n) {
    Document document;
    Change change;
    for (int i = 0; i < n; ++i) change.create(numbered(i), "cube", {{"x", 0.0}});
    document.apply(change);
    return document;
}

// The IDs are built once, so the cost tests measure the view and not the provider's strings.
EvaluationProvider everything(int n) {
    auto ids = std::make_shared<std::vector<std::string>>();
    for (int i = 0; i < n; ++i) ids->push_back(numbered(i));
    EvaluationProvider provider;
    provider.id = "all";
    provider.evaluate = [ids](const Document&, Time time, OverrideSink& sink) {
        for (const auto& id : *ids) sink.set(id, "x", double(time.flicks));
    };
    return provider;
}

}

int main() {
    return run_cases("evaluated_view_cost_test.cpp", {
        {"reads_after_an_evaluation_cost_a_lookup", [] {
            // The same 200 000 reads with 2 500 and with 20 000 overrides, half of them of undriven pairs. A read
            // must not evaluate again or walk the table: constant against linear, 8n against n, a bound of 3.
            struct Setup {
                Document document;
                EvaluatedView view;
                explicit Setup(int n) : document(numbers(n)), view(document) {
                    document.apply(Change().create("plain", "cube", {{"x", 1.0}}));
                    view.add_provider(everything(n));
                    view.get("o0", "x");
                }
                Seconds run() {
                    const auto start = std::chrono::steady_clock::now();
                    double sum = 0;
                    for (int i = 0; i < 100000; ++i) {
                        sum += std::get<double>(*view.get("o1", "x"));
                        sum += std::get<double>(*view.get("plain", "x"));
                    }
                    check(sum == 100000, "values");
                    return Seconds(std::chrono::steady_clock::now() - start);
                }
            };
            Setup small(2500), large(20000);
            check(constant_cost([&] { return small.run(); }, [&] { return large.run(); }),
                "a read grows with the table");
        }},
        {"an_evaluation_is_linear_in_its_overrides", [] {
            // Time changes, each read once, with n and 8n overrides: linear against quadratic, a bound of 24. The two
            // sizes take turns, so both see the same machine; each keeps its fastest of five runs.
            struct Setup {
                Document document;
                EvaluatedView view;
                std::string last;
                std::int64_t time = 0;
                explicit Setup(int n) : document(numbers(n)), view(document), last(numbered(n - 1)) {
                    view.add_provider(everything(n));
                    view.get(last, "x");
                }
                Seconds run(int evaluations) {
                    const auto start = std::chrono::steady_clock::now();
                    for (int i = 0; i < evaluations; ++i) {
                        view.set_time(Time{++time});
                        check(std::get<double>(*view.get(last, "x")) == double(time), "value");
                    }
                    return Seconds(std::chrono::steady_clock::now() - start);
                }
            };
            const auto linear_in = [](int n, int evaluations) {
                Setup small(n), large(8 * n);
                return linear_cost([&] { return small.run(evaluations); }, [&] { return large.run(evaluations); });
            };
            check(linear_in(2500, 160), "an evaluation is quadratic");
        }},
    });
}
