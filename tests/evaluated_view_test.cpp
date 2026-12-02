#include <rmlui_visual/evaluated_view.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

using namespace rmlui_visual;

namespace {

// Every allocation in this executable, so a test can see that a steady evaluation makes none.
std::size_t allocations = 0;

}

void* operator new(std::size_t size) {
    ++allocations;
    if (void* memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

static_assert(std::is_constructible_v<EvaluatedView, const Document&>);
static_assert(!std::is_constructible_v<EvaluatedView, Document&&>, "a view bound to a temporary document");
static_assert(!std::is_copy_constructible_v<EvaluatedView> && !std::is_copy_assignable_v<EvaluatedView>,
    "a copy would report its source's revision");
static_assert(!std::is_move_constructible_v<EvaluatedView> && !std::is_move_assignable_v<EvaluatedView>,
    "a moved-from view would report the moved-to view's revision");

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
        {"a_bound_view_reads_a_copy_as_it_stood", [] {
            // A provider that reads the document it is given serves a copy as it is; one with bind gets a provider of
            // its own for the copy. The bound view keeps the source's time and order and never sees later edits.
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}, {"y", 0.0}}));
            EvaluatedView view(document);
            EvaluationProvider doubled;
            doubled.id = "doubled";
            doubled.order = 100;
            doubled.evaluate = [](const Document& read, Time time, OverrideSink& sink) {
                sink.set("a", "x", 2 * std::get<double>(*read.get("a", "x")) + double(time.flicks));
            };
            int bound = 0;
            EvaluationProvider counted = constant("counted", 50, 5);
            const Document* bound_to = nullptr;
            counted.bind = [&bound, &bound_to](const Document& copy) {
                ++bound;
                bound_to = &copy;
                auto own = constant("counted", 50, 7);
                own.evaluate = [](const Document&, Time, OverrideSink& sink) { sink.set("a", "y", 7.0); };
                return own;
            };
            view.add_provider(doubled);
            view.add_provider(counted);
            view.set_time(Time{3});
            const Document copy(document);
            const auto values = view.bound_to(copy);
            document.apply(Change().set("a", "x", 10.0));
            check(bound == 1 && bound_to == &copy && values->time() == Time{3} && &values->document() == &copy,
                "the copy was not bound once at the view's time");
            check(std::get<double>(*values->get("a", "x")) == 5 && std::get<double>(*values->get("a", "y")) == 7 &&
                    values->driver("a", "x")->id == "doubled", "the bound view does not read the copy as it stood");
            check(std::get<double>(*view.get("a", "x")) == 23, "the source view lost its own values");
            values->set_time(Time{4});
            check(std::get<double>(*values->get("a", "x")) == 6, "the bound view did not follow its own time");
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
            const auto revision = view.revision();
            check(view.remove_provider("second") && view.revision() != revision, "a removal kept the revision");
            check(!view.remove_provider("second"), "removed twice");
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
            check(view.keying()->id == "keyed", "keying ignored order");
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
        {"a_provider_revision_invalidates_in_place", [] {
            // The provider reads state outside the document and reports its changes through its revision.
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}).create("b", "x", {{"x", 1.0}}));
            const auto document_revision = document.revision();
            EvaluatedView view(document);
            double outside = 2;
            std::uint64_t outside_revision = 7;
            int calls = 0;
            EvaluationProvider reader;
            reader.id = "reader";
            reader.key_operator = "key.reader";
            reader.evaluate = [&](const Document&, Time, OverrideSink& sink) {
                ++calls;
                sink.set("a", "x", outside);
                sink.set("b", "x", outside);
            };
            reader.revision = [&] { return outside_revision; };
            view.add_provider(std::move(reader));
            EvaluationProvider tie;
            tie.id = "tie";
            tie.evaluate = [](const Document&, Time, OverrideSink& sink) { sink.set("b", "x", 5.0); };
            view.add_provider(std::move(tie));
            check(std::get<double>(*view.get("a", "x")) == 2 && calls == 1, "first");
            const auto* driver = view.driver("a", "x");
            const auto* keying = view.keying();
            const auto revision = view.revision();
            for (int i = 0; i < 3; ++i) view.get("a", "x");
            check(calls == 1 && view.revision() == revision, "an unchanged provider revision evaluated again");
            outside = 3;
            ++outside_revision;
            check(view.revision() != revision && view.revision() != 0, "a provider revision did not advance the view");
            check(std::get<double>(*view.get("a", "x")) == 3 && calls == 2, "a stale value");
            check(view.driver("a", "x") == driver && view.keying() == keying, "pointers moved");
            check(view.driver("b", "x")->id == "tie" && std::get<double>(*view.get("b", "x")) == 5, "the tie moved");
            view.get("a", "x");
            check(calls == 2, "evaluated twice for one provider revision");
            check(view.time() == Time{} && document.revision() == document_revision, "side effects");
        }},
        {"a_throwing_provider_revision_contributes_nothing", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            bool broken = false;
            auto provider = constant("p", 0, 2);
            provider.revision = [&broken]() -> std::uint64_t {
                if (broken) throw std::runtime_error("lost");
                return 1;
            };
            view.add_provider(std::move(provider));
            check(std::get<double>(*view.get("a", "x")) == 2, "first");
            broken = true;
            for (int i = 0; i < 5; ++i)
                check(std::get<double>(*view.get("a", "x")) == 1 && !view.driver("a", "x"), "a failed provider drove");
            check(view.take_errors() == std::vector<std::string>{"p: lost"}, "errors not once");
            broken = false;
            check(std::get<double>(*view.get("a", "x")) == 2 && view.take_errors().empty(), "no recovery");
        }},
        {"a_no_op_apply_does_not_evaluate", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            int calls = 0;
            view.add_provider(constant("p", 0, 2, &calls));
            view.get("a", "x");
            const auto revision = view.revision();
            document.apply(Change().set("a", "x", 1.0));
            view.get("a", "x");
            check(calls == 1 && view.revision() == revision, "a no-op apply evaluated again");
        }},
        {"reference_overrides_are_refused", [] {
            // References are not animatable: an override could name a missing object past the document's check.
            Document document;
            document.apply(Change().create("b", "x").create("c", "x").create("a", "x", {{"r", Ref{"b"}}})
                    .create("d", "x", {{"r", Ref{"c"}}}));
            EvaluatedView view(document);
            EvaluationProvider retarget;
            retarget.id = "retarget";
            retarget.evaluate = [](const Document&, Time, OverrideSink& sink) {
                sink.set("a", "r", Ref{"c"});
                sink.set("d", "r", Ref{"missing"});
            };
            view.add_provider(std::move(retarget));
            check(std::get<Ref>(*view.get("a", "r")) == Ref{"b"} && !view.driver("a", "r"), "a Ref override");
            check(std::get<Ref>(*view.get("d", "r")) == Ref{"c"} && !view.driver("d", "r") &&
                    view.state("d", "r") == PropertyState::Stored && view.take_errors().empty(),
                    "a Ref override naming a missing object");
        }},
        {"a_steady_evaluation_allocates_nothing", [] {
            // IDs longer than any small-string buffer, so a copied ID would allocate.
            const auto id = [](int i) { return "object-with-a-long-name-" + std::to_string(i); };
            Document document;
            Change change;
            for (int i = 0; i < 1000; ++i) change.create(id(i), "cube", {{"a-long-property-name-x", 0.0}});
            document.apply(change);
            auto ids = std::make_shared<std::vector<std::string>>();
            for (int i = 0; i < 1000; ++i) ids->push_back(id(i));
            EvaluatedView view(document);
            EvaluationProvider provider;
            provider.id = "steady";
            provider.evaluate = [ids](const Document&, Time time, OverrideSink& sink) {
                for (const auto& object : *ids) sink.set(object, "a-long-property-name-x", double(time.flicks));
            };
            provider.revision = [] { return std::uint64_t(3); };
            view.add_provider(std::move(provider));
            view.get(id(0), "a-long-property-name-x");
            const auto before = allocations;
            for (std::int64_t time = 1; time <= 5; ++time) {
                view.set_time(Time{time});
                check(std::get<double>(*view.get((*ids)[999], "a-long-property-name-x")) == double(time), "value");
                view.state((*ids)[5], "a-long-property-name-x");
                view.driver((*ids)[6], "a-long-property-name-x");
            }
            check(allocations == before, "a steady evaluation allocated");
        }},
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
        {"a_provider_that_uses_its_view_is_refused", [] {
            // Last, because a regression recurses until the stack overflows.
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}).create("b", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            EvaluationProvider loop;
            loop.id = "loop";
            loop.evaluate = [&view](const Document&, Time, OverrideSink& sink) {
                sink.set("b", "x", 2.0);
                view.get("b", "x");
            };
            view.add_provider(std::move(loop));
            EvaluationProvider asks;
            asks.id = "asks";
            asks.order = 1;
            asks.evaluate = [](const Document&, Time, OverrideSink& sink) { sink.set("a", "x", 3.0); };
            asks.state = [&view](const Document&, Time, std::string_view, std::string_view, std::string_view) {
                return view.state("a", "x");
            };
            view.add_provider(std::move(asks));
            EvaluationProvider counter;
            counter.id = "counter";
            counter.evaluate = [](const Document&, Time, OverrideSink& sink) { sink.set("b", "x", 4.0); };
            counter.revision = [&view] { return view.revision(); };
            view.add_provider(std::move(counter));
            EvaluationProvider mover;
            mover.id = "mover";
            mover.evaluate = [&view](const Document&, Time, OverrideSink&) { view.set_time(Time{9}); };
            view.add_provider(std::move(mover));
            EvaluationProvider keys;
            keys.id = "keys";
            keys.evaluate = [&view](const Document&, Time, OverrideSink&) { view.keying(); };
            view.add_provider(std::move(keys));
            check(std::get<double>(*view.get("b", "x")) == 1 && !view.driver("b", "x"), "a re-entrant override");
            check(std::get<double>(*view.get("a", "x")) == 3, "the good provider lost its override");
            check(view.state("a", "x") == PropertyState::Animated && view.time() == Time{}, "state or time");
            const std::string message = "EvaluatedView used from one of its providers";
            auto errors = view.take_errors();
            std::sort(errors.begin(), errors.end());
            check(errors == std::vector<std::string>{"asks: " + message, "counter: " + message, "keys: " + message,
                    "loop: " + message, "mover: " + message}, "errors");
        }},
        {"two_views_never_share_a_revision", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView first(document), second(document);
            std::vector<std::uint64_t> firsts{first.revision()}, seconds{second.revision()};
            const auto note = [&] {
                check(first.revision() != 0 && second.revision() != 0, "a revision was 0");
                if (first.revision() != firsts.back()) firsts.push_back(first.revision());
                if (second.revision() != seconds.back()) seconds.push_back(second.revision());
            };
            for (int i = 1; i <= 4; ++i) {
                first.set_time(Time{i});
                second.set_time(Time{i});
                note();
                document.apply(Change().set("a", "x", i + 0.5));
                note();
                first.add_provider(constant("p" + std::to_string(i), i, i));
                second.add_provider(constant("p" + std::to_string(i), i, i));
                note();
                check(first.remove_provider("p" + std::to_string(i)) && second.remove_provider("p" + std::to_string(i)),
                    "a provider was not removed");
                note();
            }
            check(firsts.size() == 17 && seconds.size() == 17, "a change did not advance a revision");
            std::sort(firsts.begin(), firsts.end());
            std::sort(seconds.begin(), seconds.end());
            const bool shared = std::any_of(firsts.begin(), firsts.end(), [&](std::uint64_t revision) {
                return std::binary_search(seconds.begin(), seconds.end(), revision);
            });
            check(!shared && std::adjacent_find(firsts.begin(), firsts.end()) == firsts.end(),
                    "two views reported the same revision, or one repeated its own");
        }},
        {"a_view_at_reused_storage_starts_at_a_new_revision", [] {
            Document document;
            alignas(EvaluatedView) unsigned char storage[sizeof(EvaluatedView)];
            auto* view = new (storage) EvaluatedView(document);
            const auto revision = view->revision();
            view->~EvaluatedView();
            view = new (storage) EvaluatedView(document);
            const auto again = view->revision();
            view->~EvaluatedView();
            check(revision != 0 && again != 0 && again != revision,
                    "a view constructed where another was destroyed reported its revision");
        }},
    });
}
