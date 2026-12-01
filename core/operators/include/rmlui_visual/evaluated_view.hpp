#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Collects one provider's overrides. A later set of the same object and property wins.
class OverrideSink {
public:
    virtual ~OverrideSink() = default;
    virtual void set(std::string_view object, std::string_view property, DocumentValue value) = 0;
};

// Keyed: a key sits at this time.
enum class PropertyState { Stored, Animated, Keyed };

// A provider is a function of the document and the time. One that reads anything else is removed and added again
// when that changes, which advances the view's revision. Its functions must not call the view.
struct EvaluationProvider {
    std::string id;
    // A higher order applies later and wins: animation 100, graphs 200.
    int order = 0;
    std::function<void(const Document&, Time, OverrideSink&)> evaluate;
    std::function<PropertyState(const Document&, Time, std::string_view object, std::string_view property,
        std::string_view component)> state;                                // empty: Animated where it overrides
    std::function<std::string(std::string_view property)> commit_operator;  // empty or "": edits refused
    std::string key_operator;
};

// The document's values with the providers' overrides at one time laid over them, computed on demand and never
// written to the document. An override counts only where the document stores the property with a value of the same
// type, so a reader's std::get_if sees the type the document holds; other overrides are ignored. Use it from the
// UI thread only.
class EvaluatedView {
    struct Entry {
        DocumentValue value;
        std::size_t provider = 0;
    };
    using Table = std::map<std::string, std::map<std::string, Entry, std::less<>>, std::less<>>;

    const Document& document_;
    std::vector<EvaluationProvider> providers_;
    // Indices into providers_, sorted by order, then by insertion.
    std::vector<std::size_t> ordered_;
    Time time_;
    mutable std::uint64_t revision_ = 1, seen_document_ = 0, evaluated_ = 0;
    mutable Table table_;
    mutable std::vector<std::string> errors_;
    // The providers whose state function threw in this evaluation, so each reports once.
    mutable std::vector<bool> state_failed_;

    void evaluate() const;
    const Entry* entry(std::string_view object, std::string_view property) const;
    void report(const EvaluationProvider& provider, std::string message) const;

public:
    // The document outlives the view. The view does not subscribe to it.
    explicit EvaluatedView(const Document& document);
    const Document& document() const;
    // Throws std::invalid_argument: "Empty provider ID", "Duplicate provider: " + id,
    // "A provider needs an evaluate function: " + id.
    void add_provider(EvaluationProvider provider);
    bool remove_provider(std::string_view id);
    void set_time(Time time);                          // a different time advances the revision
    Time time() const;
    // The override of the provider with the highest order (then the latest added) that set the pair, else the
    // stored value; null when neither exists. Valid until the next revision.
    const DocumentValue* get(std::string_view object, std::string_view property) const;
    // Stored for an undriven pair. Else the driver's state function, or Animated when it has none or it throws.
    PropertyState state(std::string_view object, std::string_view property, std::string_view component = {}) const;
    // The provider whose override get() returns. It and keying() stay valid until a provider is added or removed.
    const EvaluationProvider* driver(std::string_view object, std::string_view property) const;
    const EvaluationProvider* keying() const;          // the last provider, by order, with a key_operator
    // Advances on a document change, a different time and an added or removed provider.
    std::uint64_t revision() const;
    // Messages of providers that threw, once each, for the host's log. A provider that throws contributes nothing
    // for that revision, and a message already waiting is not added again.
    std::vector<std::string> take_errors();
};

}
