#include <rmlui_visual/evaluated_view.hpp>

#include "check.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

EvaluationProvider constant(std::string id, int order, double value, int* calls = nullptr) {
    EvaluationProvider provider;
    provider.id = std::move(id);
    provider.order = order;
    provider.evaluate = [value, calls](const Document&, Time, OverrideSink& sink) {
        if (calls) ++*calls;
        sink.set("a", "x", value);
    };
    return provider;
}

template <typename Function>
bool throws_invalid(Function function, const std::string& message) {
    try {
        function();
    } catch (const std::invalid_argument& error) {
        return error.what() == message;
    }
    return false;
}

// The cost tests compare two sizes instead of wall-clock bounds, so a slow machine or a Debug build passes.
using Seconds = std::chrono::duration<double>;

// The fastest of three runs, so a pause on a busy machine does not count.
template <typename Run>
Seconds fastest(Run run) {
    auto best = run();
    for (int i = 0; i < 2; ++i) best = std::min(best, run());
    return best;
}

std::string numbered(int i) { return "o" + std::to_string(i); }

// A document of n objects with a double "x", and a provider that overrides every one at the time's value.
Document numbers(int n) {
    Document document;
    Change change;
    for (int i = 0; i < n; ++i) change.create(numbered(i), "cube", {{"x", 0.0}});
    document.apply(change);
    return document;
}

EvaluationProvider everything(int n) {
    EvaluationProvider provider;
    provider.id = "all";
    provider.evaluate = [n](const Document&, Time time, OverrideSink& sink) {
        for (int i = 0; i < n; ++i) sink.set(numbered(i), "x", double(time.flicks));
    };
    return provider;
}

}

int main() {
    return run_cases("evaluated_view_test.cpp", {
        {"without_providers_it_reads_the_document", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            check(std::get<double>(*view.get("a", "x")) == 1 && !view.get("a", "y"), "pass-through");
            check(view.state("a", "x") == PropertyState::Stored && !view.driver("a", "x"), "state");
        }},
        {"higher_order_wins_and_evaluation_is_lazy", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            int calls = 0;
            view.add_provider(constant("late", 200, 3, &calls));
            view.add_provider(constant("early", 100, 2));
            check(std::get<double>(*view.get("a", "x")) == 3 && view.driver("a", "x")->id == "late", "order");
            view.get("a", "x");
            check(calls == 1, "a second read evaluated again");
            view.set_time(Time{1});
            view.get("a", "x");
            check(calls == 2, "a time change did not evaluate again");
        }},
        {"revision_follows_the_document_time_and_providers", [] {
            Document document;
            document.apply(Change().create("a", "x"));
            EvaluatedView view(document);
            auto r = view.revision();
            document.apply(Change().set("a", "x", 2.0));
            check(view.revision() != r, "document change");
            r = view.revision();
            view.set_time(Time{0});
            check(view.revision() == r, "the same time advanced it");
            view.add_provider(constant("p", 0, 1));
            check(view.revision() != r, "provider");
        }},
        {"a_throwing_provider_contributes_nothing", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            EvaluationProvider bad;
            bad.id = "bad";
            bad.evaluate = [](const Document&, Time, OverrideSink& sink) {
                sink.set("a", "x", 9.0);
                throw std::runtime_error("broken");
            };
            view.add_provider(std::move(bad));
            check(std::get<double>(*view.get("a", "x")) == 1, "a partial override leaked");
            check(view.take_errors() == std::vector<std::string>{"bad: broken"} && view.take_errors().empty(),
                "errors not taken once");
        }},
        {"a_replace_reaches_the_table", [] {
            Document document, other;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            other.apply(Change().create("a", "x", {{"x", 5.0}}));
            EvaluatedView view(document);
            view.get("a", "x");
            document.replace(std::move(other));
            check(std::get<double>(*view.get("a", "x")) == 5, "a replace left a stale value");
        }},
        {"a_replace_drops_overrides_of_vanished_objects", [] {
            Document document, other;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            other.apply(Change().create("b", "x", {{"x", 5.0}}));
            EvaluatedView view(document);
            view.add_provider(constant("p", 0, 3));
            check(std::get<double>(*view.get("a", "x")) == 3, "override");
            document.replace(std::move(other));
            check(!view.get("a", "x") && !view.driver("a", "x") && view.state("a", "x") == PropertyState::Stored,
                "an override outlived its object");
            check(std::get<double>(*view.get("b", "x")) == 5, "the new content");
        }},
        {"a_removed_object_leaves_no_override", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}).create("b", "x", {{"x", 2.0}}));
            EvaluatedView view(document);
            view.add_provider(constant("p", 0, 3));
            check(std::get<double>(*view.get("a", "x")) == 3, "override");
            document.apply(Change().remove("a"));
            check(!view.get("a", "x") && !view.driver("a", "x"), "an override outlived its object");
            document.apply(Change().unset("b", "x"));
            check(!view.get("b", "x"), "an unset property came back");
        }},
        {"overrides_of_missing_pairs_or_other_types_are_ignored", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}, {"n", std::int64_t(4)}}));
            const auto revision = document.revision();
            EvaluatedView view(document);
            EvaluationProvider stray;
            stray.id = "stray";
            stray.evaluate = [](const Document&, Time, OverrideSink& sink) {
                sink.set("a", "y", 2.0);             // no such property
                sink.set("z", "x", 2.0);             // no such object
                sink.set("a", "x", std::string("2")); // a string over a double
                sink.set("a", "n", 2.0);             // a double over an integer
            };
            view.add_provider(std::move(stray));
            check(std::get<double>(*view.get("a", "x")) == 1 && std::get<std::int64_t>(*view.get("a", "n")) == 4,
                "a type-changing override");
            check(!view.get("a", "y") && !view.get("z", "x"), "an override created a pair");
            check(!view.driver("a", "x") && !view.driver("a", "y") && view.state("a", "x") == PropertyState::Stored,
                "an ignored override drives");
            check(view.take_errors().empty() && document.revision() == revision, "side effects");
        }},
        {"ties_go_to_the_latest_added_and_a_provider_set_wins_in_order", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            EvaluationProvider twice;
            twice.id = "twice";
            twice.evaluate = [](const Document&, Time, OverrideSink& sink) {
                sink.set("a", "x", 7.0);
                sink.set("a", "x", 8.0);
            };
            view.add_provider(std::move(twice));
            check(std::get<double>(*view.get("a", "x")) == 8, "a later set in one provider lost");
            view.add_provider(constant("second", 0, 2));
            check(view.driver("a", "x")->id == "second" && std::get<double>(*view.get("a", "x")) == 2, "tie");
            check(view.remove_provider("second") && !view.remove_provider("second"), "remove");
            check(view.driver("a", "x")->id == "twice" && std::get<double>(*view.get("a", "x")) == 8, "removed");
            check(view.remove_provider("twice") && std::get<double>(*view.get("a", "x")) == 1 &&
                    !view.driver("a", "x"), "the stored value did not return");
        }},
        {"registration_refuses_bad_providers", [] {
            Document document;
            EvaluatedView view(document);
            check(&view.document() == &document, "document");
            check(throws_invalid([&] { view.add_provider(constant("", 0, 1)); }, "Empty provider ID"), "empty");
            view.add_provider(constant("p", 0, 1));
            check(throws_invalid([&] { view.add_provider(constant("p", 5, 1)); }, "Duplicate provider: p"),
                "duplicate");
            EvaluationProvider none;
            none.id = "none";
            check(throws_invalid([&] { view.add_provider(none); }, "A provider needs an evaluate function: none"),
                "no evaluate");
            const auto revision = view.revision();
            check(!view.remove_provider("none") && view.revision() == revision, "a refused provider was kept");
        }},
        {"state_and_keying_follow_the_driver", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}).create("b", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            check(!view.keying(), "keying without providers");
            auto keyed = constant("keyed", 100, 2);
            keyed.state = [](const Document&, Time time, std::string_view object, std::string_view property,
                    std::string_view component) {
                if (object != "a" || property != "x") throw std::logic_error("wrong pair");
                return time == Time{5} && component == "y" ? PropertyState::Keyed : PropertyState::Animated;
            };
            keyed.key_operator = "key.insert";
            view.add_provider(std::move(keyed));
            check(view.state("a", "x") == PropertyState::Animated, "between keys");
            view.set_time(Time{5});
            check(view.state("a", "x", "y") == PropertyState::Keyed, "on a key");
            check(view.state("b", "x") == PropertyState::Stored, "undriven");
            check(view.keying()->id == "keyed", "keying");
            auto plain = constant("plain", 200, 3);
            view.add_provider(std::move(plain));
            check(view.state("a", "x", "y") == PropertyState::Animated, "a driver without state");
            check(view.keying()->id == "keyed", "a provider without a key operator keys");
            auto low = constant("low", 0, 4);
            low.key_operator = "key.low";
            view.add_provider(std::move(low));
            check(view.keying()->id == "keyed", "keying ignores order");
            view.remove_provider("keyed");
            check(view.keying()->id == "low", "keying after a removal");
        }},
        {"errors_are_reported_once_per_evaluation", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            EvaluationProvider odd;
            odd.id = "odd";
            odd.evaluate = [](const Document&, Time, OverrideSink&) { throw 42; };
            view.add_provider(std::move(odd));
            auto flaky = constant("flaky", 0, 2);
            flaky.state = [](const Document&, Time, std::string_view, std::string_view, std::string_view)
                    -> PropertyState { throw std::runtime_error("no state"); };
            view.add_provider(std::move(flaky));
            for (int i = 0; i < 10; ++i) {
                check(std::get<double>(*view.get("a", "x")) == 2, "the good provider lost its override");
                check(view.state("a", "x") == PropertyState::Animated, "a failed state");
            }
            check(view.take_errors() == std::vector<std::string>{"odd: an exception that is not a std::exception",
                    "flaky: no state"}, "errors not once per evaluation");
            view.get("a", "x");
            view.state("a", "x");
            check(view.take_errors().empty(), "an unchanged revision reported again");
            view.set_time(Time{1});
            view.state("a", "x");
            check(view.take_errors().size() == 2, "a new evaluation did not report");
            for (std::int64_t time = 2; time < 5; ++time) {
                view.set_time(Time{time});
                view.get("a", "x");
            }
            check(view.take_errors() == std::vector<std::string>{"odd: an exception that is not a std::exception"},
                "a waiting message was added again");
        }},
        {"a_provider_with_outside_inputs_refreshes_when_added_again", [] {
            // A provider is a function of the document and the time. One that reads anything else is removed and
            // added again when that changes, which advances the revision.
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            double outside = 2;
            const auto provider = [&outside] {
                EvaluationProvider reader;
                reader.id = "reader";
                reader.evaluate = [&outside](const Document&, Time, OverrideSink& sink) {
                    sink.set("a", "x", outside);
                };
                return reader;
            };
            view.add_provider(provider());
            check(std::get<double>(*view.get("a", "x")) == 2, "first");
            outside = 3;
            const auto revision = view.revision();
            view.remove_provider("reader");
            view.add_provider(provider());
            check(view.revision() != revision && std::get<double>(*view.get("a", "x")) == 3, "stale value");
        }},
        {"reads_after_an_evaluation_cost_a_lookup", [] {
            // The same 200 000 reads with 2 500 and with 20 000 overrides, half of them of undriven pairs. A read
            // must not evaluate again or walk the table: constant against linear, 8n against n, a bound of 3.
            const auto cost = [](int n) {
                auto document = numbers(n);
                document.apply(Change().create("plain", "cube", {{"x", 1.0}}));
                EvaluatedView view(document);
                view.add_provider(everything(n));
                view.get("o0", "x");
                return fastest([&] {
                    const auto start = std::chrono::steady_clock::now();
                    double sum = 0;
                    for (int i = 0; i < 100000; ++i) {
                        sum += std::get<double>(*view.get("o1", "x"));
                        sum += std::get<double>(*view.get("plain", "x"));
                    }
                    check(sum == 100000, "values");
                    return Seconds(std::chrono::steady_clock::now() - start);
                });
            };
            check(cost(20000) / cost(2500) < 3, "a read grows with the table");
        }},
        {"an_evaluation_is_linear_in_its_overrides", [] {
            // One time change and one read, with 5 000 and 20 000 overrides: linear against quadratic, n against
            // 4n, a bound of 8.
            const auto cost = [](int n) {
                auto document = numbers(n);
                EvaluatedView view(document);
                view.add_provider(everything(n));
                std::int64_t time = 0;
                return fastest([&] {
                    const auto start = std::chrono::steady_clock::now();
                    view.set_time(Time{++time});
                    check(std::get<double>(*view.get(numbered(n - 1), "x")) == double(time), "value");
                    return Seconds(std::chrono::steady_clock::now() - start);
                });
            };
            check(cost(20000) / cost(5000) < 8, "an evaluation is quadratic");
        }},
    });
}
