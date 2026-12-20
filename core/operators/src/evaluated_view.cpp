#include <rmlui_visual/evaluated_view.hpp>

#include <algorithm>
#include <atomic>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

constexpr const char* unknown_exception = "an exception that is not a std::exception";

// One counter for every view, so two views never report the same revision, even one built where another was
// destroyed, and comparing a view's address and revision tells exactly whether it changed.
std::atomic<std::uint64_t> view_revisions{0};

std::uint64_t next_revision() { return ++view_revisions; }

// Marks the view busy while a provider function runs, so a call back into the view throws instead of recursing.
class Busy {
    bool& flag_;

public:
    explicit Busy(bool& flag) : flag_(flag) { flag_ = true; }
    ~Busy() { flag_ = false; }
    Busy(const Busy&) = delete;
    Busy& operator=(const Busy&) = delete;
};

std::uint64_t pair_hash(std::string_view object, std::string_view property) {
    const std::uint64_t first = std::hash<std::string_view>{}(object);
    return first ^ (std::hash<std::string_view>{}(property) + 0x9e3779b97f4a7c15ull + (first << 6) + (first >> 2));
}

}

// Writes into the view's reused staging buffer, so a steady evaluation allocates nothing.
class EvaluatedView::Staging : public OverrideSink {
    const EvaluatedView& view_;
    std::size_t provider_;

public:
    Staging(const EvaluatedView& view, std::size_t provider) : view_(view), provider_(provider) {}

    void set(std::string_view object, std::string_view property, DocumentValue value) override {
        if (view_.staged_count_ == view_.staged_.size()) view_.staged_.emplace_back();
        auto& staged = view_.staged_[view_.staged_count_++];
        if (staged.object != object || staged.property != property) {
            staged.object.assign(object.data(), object.size());
            staged.property.assign(property.data(), property.size());
            staged.checked = false;
        }
        staged.value = std::move(value);
        staged.provider = provider_;
    }
};

EvaluatedView::EvaluatedView(const Document& document)
        : document_(document), revision_(next_revision()), seen_document_(document.revision()) {}

const Document& EvaluatedView::document() const { return document_; }

void EvaluatedView::guard() const {
    if (busy_) throw std::logic_error("EvaluatedView used from one of its providers");
}

void EvaluatedView::add_provider(EvaluationProvider provider) {
    guard();
    if (provider.id.empty()) throw std::invalid_argument("Empty provider ID");
    for (const auto& existing : providers_)
        if (existing.id == provider.id) throw std::invalid_argument("Duplicate provider: " + provider.id);
    if (!provider.evaluate) throw std::invalid_argument("A provider needs an evaluate function: " + provider.id);
    providers_.push_back(std::move(provider));
    provider_revisions_.emplace_back();
    ordered_.push_back(providers_.size() - 1);
    std::stable_sort(ordered_.begin(), ordered_.end(),
            [this](std::size_t a, std::size_t b) { return providers_[a].order < providers_[b].order; });
    revision_ = next_revision();
}

std::unique_ptr<EvaluatedView> EvaluatedView::bound_to(const Document& document) const {
    guard();
    auto view = std::make_unique<EvaluatedView>(document);
    for (const auto index : ordered_) {
        const auto& provider = providers_[index];
        view->add_provider(provider.bind ? provider.bind(document) : provider);
    }
    view->set_time(time_);
    return view;
}

bool EvaluatedView::remove_provider(std::string_view id) {
    guard();
    const auto found = std::find_if(providers_.begin(), providers_.end(),
            [id](const EvaluationProvider& provider) { return provider.id == id; });
    if (found == providers_.end()) return false;
    const auto index = std::size_t(found - providers_.begin());
    providers_.erase(found);
    provider_revisions_.erase(provider_revisions_.begin() + std::ptrdiff_t(index));
    ordered_.erase(std::find(ordered_.begin(), ordered_.end(), index));
    for (auto& position : ordered_)
        if (position > index) --position;
    revision_ = next_revision();
    return true;
}

void EvaluatedView::set_time(Time time) {
    guard();
    if (time == time_) return;
    time_ = time;
    revision_ = next_revision();
}

Time EvaluatedView::time() const { return time_; }

std::uint64_t EvaluatedView::revision() const {
    guard();
    // The document's and the providers' revisions are folded in lazily, so the view needs no listener and no
    // listener order can hand a reader a stale value.
    bool changed = document_.revision() != seen_document_;
    seen_document_ = document_.revision();
    for (std::size_t i = 0; i < providers_.size(); ++i) {
        if (!providers_[i].revision) continue;
        auto& seen = provider_revisions_[i];
        std::optional<std::uint64_t> value;
        try {
            Busy busy(busy_);
            value = providers_[i].revision();
        } catch (const std::exception& error) {
            if (!seen.failed) report(providers_[i], error.what());
        } catch (...) {
            if (!seen.failed) report(providers_[i], unknown_exception);
        }
        // A provider's first answer needs no advance, because adding it advanced the revision.
        if (value) {
            if (seen.known && (seen.failed || seen.value != *value)) changed = true;
            seen = {*value, true, false};
        } else {
            if (seen.known && !seen.failed) changed = true;
            seen.known = seen.failed = true;
        }
    }
    if (changed) revision_ = next_revision();
    return revision_;
}

void EvaluatedView::report(const EvaluationProvider& provider, std::string message) const {
    message = provider.id + ": " + message;
    if (std::find(errors_.begin(), errors_.end(), message) == errors_.end()) errors_.push_back(std::move(message));
}

void EvaluatedView::evaluate() const {
    const auto now = revision();
    if (evaluated_ == now) return;
    std::size_t high_water = staged_count_;
    staged_count_ = 0;
    state_failed_.assign(providers_.size(), false);
    for (const auto index : ordered_) {
        const auto& provider = providers_[index];
        if (provider_revisions_[index].failed) continue;
        const auto start = staged_count_;
        Staging staging(*this, index);
        try {
            Busy busy(busy_);
            provider.evaluate(document_, time_, staging);
            high_water = std::max(high_water, staged_count_);
        } catch (const std::exception& error) {
            high_water = std::max(high_water, staged_count_);
            staged_count_ = start;
            report(provider, error.what());
        } catch (...) {
            high_water = std::max(high_water, staged_count_);
            staged_count_ = start;
            report(provider, unknown_exception);
        }
    }
    for (std::size_t i = staged_count_; i < std::min(high_water, staged_.size()); ++i) {
        staged_[i].value = false;
        staged_[i].checked = false;
    }
    if (staged_.size() > staged_count_ * 4 + 256) {
        staged_.resize(staged_count_);
        staged_.shrink_to_fit();
    }
    this->index();
    evaluated_ = now;
}

void EvaluatedView::index() const {
    // A power of two at least twice the staged count keeps probes short. A table far larger than needed is
    // replaced, so one large evaluation does not make every later one clear it.
    std::size_t size = 16;
    while (size < staged_count_ * 2) size *= 2;
    if (slots_.size() < size || slots_.size() > size * 8) slots_ = std::vector<Slot>(size);
    else std::fill(slots_.begin(), slots_.end(), Slot{});
    const auto mask = slots_.size() - 1;
    const auto document_revision = document_.revision();
    for (std::size_t i = 0; i < staged_count_; ++i) {
        auto& staged = staged_[i];
        const auto type = staged.value.index();
        if (!staged.checked || staged.checked_at != document_revision || staged.checked_type != type) {
            const auto* stored = document_.get(staged.object, staged.property);
            staged.valid = stored && stored->index() == type && !std::holds_alternative<Ref>(staged.value);
            staged.checked = true;
            staged.checked_type = type;
            staged.checked_at = document_revision;
        }
        if (!staged.valid) continue;
        const auto hash = pair_hash(staged.object, staged.property);
        const auto tag = std::uint32_t(hash >> 32);
        auto slot = hash & mask;
        while (slots_[slot].entry) {
            if (slots_[slot].hash == tag) {
                const auto& other = staged_[slots_[slot].entry - 1];
                if (other.object == staged.object && other.property == staged.property) break;
            }
            slot = (slot + 1) & mask;
        }
        slots_[slot] = {std::uint32_t(i + 1), tag};
    }
}

const EvaluatedView::Staged* EvaluatedView::find(std::string_view object, std::string_view property) const {
    evaluate();
    const auto hash = pair_hash(object, property);
    const auto tag = std::uint32_t(hash >> 32);
    const auto mask = slots_.size() - 1;
    for (auto slot = hash & mask; slots_[slot].entry; slot = (slot + 1) & mask) {
        if (slots_[slot].hash != tag) continue;
        const auto& staged = staged_[slots_[slot].entry - 1];
        if (staged.object == object && staged.property == property) return &staged;
    }
    return nullptr;
}

const DocumentValue* EvaluatedView::get(std::string_view object, std::string_view property) const {
    guard();
    if (const auto* found = find(object, property)) return &found->value;
    return document_.get(object, property);
}

PropertyState EvaluatedView::state(std::string_view object, std::string_view property,
        std::string_view component) const {
    guard();
    const auto* found = find(object, property);
    if (!found) return PropertyState::Stored;
    const auto& provider = providers_[found->provider];
    if (!provider.state) return PropertyState::Animated;
    try {
        Busy busy(busy_);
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
    guard();
    const auto* found = find(object, property);
    return found ? &providers_[found->provider] : nullptr;
}

const EvaluationProvider* EvaluatedView::keying() const {
    guard();
    for (auto index = ordered_.rbegin(); index != ordered_.rend(); ++index)
        if (!providers_[*index].key_operator.empty()) return &providers_[*index];
    return nullptr;
}

std::vector<std::string> EvaluatedView::take_errors() { return std::exchange(errors_, {}); }

}
