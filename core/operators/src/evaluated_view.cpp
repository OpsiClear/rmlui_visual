#include <rmlui_visual/evaluated_view.hpp>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

// An OverrideSink that collects in call order, so a provider that throws halfway leaves the table untouched, and a
// later set of the same pair wins when the table takes them.
class Staging : public OverrideSink {
public:
    struct Override {
        std::string object, property;
        DocumentValue value;
    };
    std::vector<Override> values;

    void set(std::string_view object, std::string_view property, DocumentValue value) override {
        values.push_back({std::string(object), std::string(property), std::move(value)});
    }
};

constexpr const char* unknown_exception = "an exception that is not a std::exception";

}

EvaluatedView::EvaluatedView(const Document& document)
        : document_(document), seen_document_(document.revision()) {}

const Document& EvaluatedView::document() const { return document_; }

void EvaluatedView::add_provider(EvaluationProvider provider) {
    if (provider.id.empty()) throw std::invalid_argument("Empty provider ID");
    for (const auto& existing : providers_)
        if (existing.id == provider.id) throw std::invalid_argument("Duplicate provider: " + provider.id);
    if (!provider.evaluate) throw std::invalid_argument("A provider needs an evaluate function: " + provider.id);
    providers_.push_back(std::move(provider));
    ordered_.push_back(providers_.size() - 1);
    std::stable_sort(ordered_.begin(), ordered_.end(),
            [this](std::size_t a, std::size_t b) { return providers_[a].order < providers_[b].order; });
    ++revision_;
}

bool EvaluatedView::remove_provider(std::string_view id) {
    const auto found = std::find_if(providers_.begin(), providers_.end(),
            [id](const EvaluationProvider& provider) { return provider.id == id; });
    if (found == providers_.end()) return false;
    const auto index = std::size_t(found - providers_.begin());
    providers_.erase(found);
    ordered_.erase(std::find(ordered_.begin(), ordered_.end(), index));
    for (auto& position : ordered_)
        if (position > index) --position;
    ++revision_;
    return true;
}

void EvaluatedView::set_time(Time time) {
    if (time == time_) return;
    time_ = time;
    ++revision_;
}

Time EvaluatedView::time() const { return time_; }

std::uint64_t EvaluatedView::revision() const {
    // The document's revision is folded in lazily, so the view needs no listener and no listener order can hand a
    // reader a stale table.
    if (document_.revision() != seen_document_) {
        seen_document_ = document_.revision();
        ++revision_;
    }
    return revision_;
}

void EvaluatedView::report(const EvaluationProvider& provider, std::string message) const {
    message = provider.id + ": " + message;
    if (std::find(errors_.begin(), errors_.end(), message) == errors_.end()) errors_.push_back(std::move(message));
}

void EvaluatedView::evaluate() const {
    const auto now = revision();
    if (evaluated_ == now) return;
    table_.clear();
    state_failed_.assign(providers_.size(), false);
    for (const auto index : ordered_) {
        const auto& provider = providers_[index];
        Staging staging;
        try {
            provider.evaluate(document_, time_, staging);
        } catch (const std::exception& error) {
            report(provider, error.what());
            continue;
        } catch (...) {
            report(provider, unknown_exception);
            continue;
        }
        for (auto& value : staging.values) {
            const auto* stored = document_.get(value.object, value.property);
            if (!stored || stored->index() != value.value.index()) continue;
            auto row = table_.find(value.object);
            if (row == table_.end()) row = table_.emplace(std::move(value.object), Table::mapped_type{}).first;
            row->second.insert_or_assign(std::move(value.property), Entry{std::move(value.value), index});
        }
    }
    evaluated_ = now;
}

const EvaluatedView::Entry* EvaluatedView::entry(std::string_view object, std::string_view property) const {
    evaluate();
    const auto row = table_.find(object);
    if (row == table_.end()) return nullptr;
    const auto found = row->second.find(property);
    return found == row->second.end() ? nullptr : &found->second;
}

const DocumentValue* EvaluatedView::get(std::string_view object, std::string_view property) const {
    if (const auto* found = entry(object, property)) return &found->value;
    return document_.get(object, property);
}

PropertyState EvaluatedView::state(std::string_view object, std::string_view property,
        std::string_view component) const {
    const auto* found = entry(object, property);
    if (!found) return PropertyState::Stored;
    const auto& provider = providers_[found->provider];
    if (!provider.state) return PropertyState::Animated;
    try {
        return provider.state(document_, time_, object, property, component);
    } catch (const std::exception& error) {
        if (!state_failed_[found->provider]) report(provider, error.what());
    } catch (...) {
        if (!state_failed_[found->provider]) report(provider, unknown_exception);
    }
    state_failed_[found->provider] = true;
    return PropertyState::Animated;
}

const EvaluationProvider* EvaluatedView::driver(std::string_view object, std::string_view property) const {
    const auto* found = entry(object, property);
    return found ? &providers_[found->provider] : nullptr;
}

const EvaluationProvider* EvaluatedView::keying() const {
    for (auto index = ordered_.rbegin(); index != ordered_.rend(); ++index)
        if (!providers_[*index].key_operator.empty()) return &providers_[*index];
    return nullptr;
}

std::vector<std::string> EvaluatedView::take_errors() { return std::exchange(errors_, {}); }

}
