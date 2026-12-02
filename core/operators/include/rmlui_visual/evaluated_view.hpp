#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

// Collects one provider's overrides. Each set takes the whole value of the property: a provider that drives one
// component, such as a transform's x translation, builds the whole value from the stored one. A later set of the same
// object and property wins.
class OverrideSink {
public:
    virtual ~OverrideSink() = default;
    virtual void set(std::string_view object, std::string_view property, DocumentValue value) = 0;
};

// Keyed: a key sits at this time.
enum class PropertyState { Stored, Animated, Keyed };

// A provider is a function of the document, the time and its own revision. Its functions must not use the view they
// are registered with: such a call throws std::logic_error, and the provider contributes nothing.
struct EvaluationProvider {
    std::string id;
    // A higher order applies later and wins: animation 100, graphs 200. Order resolves conflicts and does not compose
    // them: a later provider's whole value replaces an earlier one's.
    int order = 0;
    std::function<void(const Document&, Time, OverrideSink&)> evaluate;
    std::function<PropertyState(const Document&, Time, std::string_view object, std::string_view property,
        std::string_view component)> state;                                // empty: Animated where it overrides
    // Consumers call it directly to edit a driven property, and guard it, because it may throw.
    std::function<std::string(std::string_view property)> commit_operator;  // empty or "": edits refused
    std::string key_operator;
    // Changes whenever something outside the document and the time changes what evaluate() sets. Empty: the
    // provider depends on the document and the time only. The view calls it on every read, so it must be O(1) and
    // should not throw: a throw drops the provider's overrides until it answers again, and a callback that keeps
    // throwing costs a throw per read.
    std::function<std::uint64_t()> revision;
    // The provider for another document, normally a copy of this one, that evaluates it as this provider evaluates
    // its own; EvaluatedView::bound_to() uses it. Empty: evaluate() reads only the document it is given, so the
    // provider serves another document as it is.
    std::function<EvaluationProvider(const Document&)> bind;
};

// The document's values with the providers' overrides at one time laid over them, computed on demand and never
// written to the document. An override counts only where the document stores the property with a value of the same
// type, so a reader's std::get_if sees the type the document holds. Other overrides are ignored, as is every Ref
// override, because references are not animatable and the document checks their targets. A property the document
// does not store cannot be driven, even when readers assume a default for it.
// The view reads the document by reference and does not subscribe to it. It must not outlive the document. A view
// over a document that is later moved from, or passed as the source of replace(), is stale and must be discarded.
// Use it from the UI thread only.
class EvaluatedView {
    struct Staged {
        std::string object, property;
        DocumentValue value;
        std::size_t provider = 0;
        // The type rule's verdict for this object, property and value type at document revision checked_at. A set
        // with another object or property clears checked, so a time change alone skips the document lookups.
        bool checked = false, valid = false;
        std::size_t checked_type = 0;
        std::uint64_t checked_at = 0;
    };
    struct ProviderRevision {
        std::uint64_t value = 0;
        bool known = false, failed = false;
    };
    // An open-addressing slot: a staged_ position plus one (0 marks an empty slot) and the pair's hash, which spares
    // most probes a visit to the staged override.
    struct Slot {
        std::uint32_t entry = 0, hash = 0;
    };
    class Staging;

    const Document& document_;
    std::vector<EvaluationProvider> providers_;
    // Indices into providers_, sorted by order, then by insertion.
    std::vector<std::size_t> ordered_;
    Time time_;
    mutable std::uint64_t revision_ = 0, seen_document_ = 0, evaluated_ = 0;
    // Beside providers_: each provider's revision when the view last asked.
    mutable std::vector<ProviderRevision> provider_revisions_;
    // The overrides of the last evaluation in the order they were set, reused by the next one, and the index to the
    // last valid override of each pair.
    mutable std::vector<Staged> staged_;
    mutable std::size_t staged_count_ = 0;
    mutable std::vector<Slot> slots_;
    mutable std::vector<std::string> errors_;
    // The providers whose state function threw in this evaluation, so each reports once.
    mutable std::vector<bool> state_failed_;
    mutable bool busy_ = false;

    void guard() const;
    void evaluate() const;
    void index() const;
    const Staged* find(std::string_view object, std::string_view property) const;
    void report(const EvaluationProvider& provider, std::string message) const;

public:
    explicit EvaluatedView(const Document& document);
    EvaluatedView(Document&&) = delete;
    // A copy would report its source's revision, and a moved-from view the moved-to one's, so a view neither copies nor
    // moves.
    EvaluatedView(const EvaluatedView&) = delete;
    EvaluatedView& operator=(const EvaluatedView&) = delete;
    EvaluatedView(EvaluatedView&&) = delete;
    EvaluatedView& operator=(EvaluatedView&&) = delete;
    const Document& document() const;
    // Throws std::invalid_argument: "Empty provider ID", "Duplicate provider: " + id,
    // "A provider needs an evaluate function: " + id.
    void add_provider(EvaluationProvider provider);
    bool remove_provider(std::string_view id);
    // A view of another document at this view's time, with every provider of this view bound to it through its bind,
    // or as it is without one, in the same order. A reader that needs values as they stood earlier, such as a drag
    // that records from the animation it began with, passes a copy of the document taken then; the document must
    // outlive the view. Costs what each bind costs, such as indexing the copy.
    std::unique_ptr<EvaluatedView> bound_to(const Document& document) const;
    void set_time(Time time);                          // a different time advances the revision
    Time time() const;
    // The override of the provider with the highest order (then the latest added) that set the pair, else the
    // stored value; null when neither exists. Valid until the next revision.
    const DocumentValue* get(std::string_view object, std::string_view property) const;
    // Stored for an undriven pair. Else the driver's state function, or Animated when it has none or it throws. An
    // empty component asks about the whole property.
    PropertyState state(std::string_view object, std::string_view property, std::string_view component = {}) const;
    // The provider whose override get() returns. It and keying() stay valid until a provider is added or removed.
    const EvaluationProvider* driver(std::string_view object, std::string_view property) const;
    const EvaluationProvider* keying() const;          // the last provider, by order, with a key_operator
    // Never 0. Advances on a document change, a different time, an added or removed provider and a change of a
    // provider's revision. Revisions come from one counter for every view, so no two views ever report the same one,
    // and a consumer that compares a view's address and revision with the ones it stored sees every change, even when
    // a new view took the address of a destroyed one.
    std::uint64_t revision() const;
    // Messages of providers that threw, once each, for the host's log. A provider that throws contributes nothing
    // for that revision, and a message already waiting is not added again.
    std::vector<std::string> take_errors();
};

}
