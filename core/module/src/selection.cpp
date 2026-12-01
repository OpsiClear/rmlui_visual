#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/document.hpp>

#include <algorithm>
#include <atomic>
#include <utility>

namespace rmlui_visual {

namespace {

// One counter for every selection, so a revision never repeats across copies.
std::atomic<std::uint64_t> selection_revisions{0};

}

Selection::Selection(Selection&& other)
        : order_(std::move(other.order_)), position_(std::move(other.position_)), primary_(std::move(other.primary_)),
        revision_(std::exchange(other.revision_, 0)) {
    other.order_.clear();
    other.position_.clear();
    other.primary_.clear();
}

Selection& Selection::operator=(Selection&& other) {
    if (this == &other) return *this;
    order_ = std::move(other.order_);
    position_ = std::move(other.position_);
    primary_ = std::move(other.primary_);
    revision_ = std::exchange(other.revision_, 0);
    other.order_.clear();
    other.position_.clear();
    other.primary_.clear();
    return *this;
}

void Selection::changed() { revision_ = ++selection_revisions; }

void Selection::reindex(std::size_t from) {
    for (auto index = from; index < order_.size(); ++index) position_[order_[index]] = index;
}

bool Selection::contains(std::string_view id) const { return position_.find(std::string(id)) != position_.end(); }

void Selection::select(std::string id) {
    if (id.empty()) return clear();
    if (order_.size() == 1 && order_.front() == id && primary_ == id) return;
    order_.assign(1, id);
    position_.clear();
    position_.emplace(id, 0);
    primary_ = std::move(id);
    changed();
}

void Selection::toggle(std::string id) {
    if (id.empty()) return;
    const auto found = position_.find(id);
    if (found == position_.end()) return add(std::move(id));
    const auto index = found->second;
    position_.erase(found);
    order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(index));
    reindex(index);
    if (primary_ == id) primary_ = order_.empty() ? std::string() : order_.back();
    changed();
}

void Selection::add(std::string id) {
    if (id.empty()) return;
    const auto found = position_.find(id);
    if (found != position_.end()) {
        if (found->second + 1 == order_.size() && primary_ == id) return;
        const auto index = found->second;
        order_.erase(order_.begin() + static_cast<std::ptrdiff_t>(index));
        reindex(index);
    }
    position_[id] = order_.size();
    order_.push_back(id);
    primary_ = std::move(id);
    changed();
}

void Selection::replace(std::vector<std::string> ids, std::string primary) {
    std::vector<std::string> order;
    std::unordered_map<std::string, std::size_t> position;
    order.reserve(ids.size());
    position.reserve(ids.size());
    for (auto& id : ids) {
        if (id.empty() || position.count(id)) continue;
        position.emplace(id, order.size());
        order.push_back(std::move(id));
    }
    if (primary.empty() || !position.count(primary)) primary = order.empty() ? std::string() : order.back();
    if (order == order_ && primary == primary_) return;
    order_ = std::move(order);
    position_ = std::move(position);
    primary_ = std::move(primary);
    changed();
}

void Selection::add_all(const std::vector<std::string>& ids, std::string primary) {
    // Each ID lands where its last add() would put it, after the members it does not name.
    std::unordered_map<std::string_view, std::size_t> last;
    for (std::size_t index = 0; index < ids.size(); ++index)
        if (!ids[index].empty()) last[ids[index]] = index;
    if (last.empty() && (primary.empty() || !contains(primary))) return;
    std::vector<std::string> order;
    order.reserve(order_.size() + last.size());
    for (const auto& id : order_)
        if (!last.count(id)) order.push_back(id);
    std::string final_id;
    for (std::size_t index = 0; index < ids.size(); ++index) {
        const auto found = last.find(ids[index]);
        if (found == last.end() || found->second != index) continue;
        order.push_back(ids[index]);
        final_id = ids[index];
    }
    std::unordered_map<std::string, std::size_t> position;
    position.reserve(order.size());
    for (std::size_t index = 0; index < order.size(); ++index) position.emplace(order[index], index);
    if (primary.empty() || !position.count(primary)) primary = final_id.empty() ? primary_ : std::move(final_id);
    if (order == order_ && primary == primary_) return;
    order_ = std::move(order);
    position_ = std::move(position);
    primary_ = std::move(primary);
    changed();
}

void Selection::clear() {
    if (order_.empty() && primary_.empty()) return;
    order_.clear();
    position_.clear();
    primary_.clear();
    changed();
}

bool Selection::prune(const Document& document) {
    std::size_t kept = 0;
    for (auto& id : order_) {
        if (!document.contains(id)) continue;
        if (&order_[kept] != &id) order_[kept] = std::move(id);
        ++kept;
    }
    bool pruned = kept != order_.size();
    if (pruned) {
        order_.resize(kept);
        position_.clear();
        reindex(0);
    }
    if (primary_.empty() ? !order_.empty() : !position_.count(primary_)) {
        primary_ = order_.empty() ? std::string() : order_.back();
        pruned = true;
    }
    if (pruned) changed();
    return pruned;
}

bool Selection::prune(const Document& document, const DocumentChange& change) {
    if (change.replaced) return prune(document);
    // Members are never empty, so an emptied entry marks one that goes, and the order compacts once from the first.
    auto first = order_.size();
    for (const auto& object : change.changes) {
        if (!object.removed || (object.created && document.contains(object.id))) continue;
        const auto found = position_.find(object.id);
        if (found == position_.end()) continue;
        first = std::min(first, found->second);
        order_[found->second].clear();
        position_.erase(found);
    }
    bool pruned = first != order_.size();
    if (pruned) {
        order_.erase(std::remove_if(order_.begin() + static_cast<std::ptrdiff_t>(first), order_.end(),
            [](const std::string& id) { return id.empty(); }), order_.end());
        reindex(first);
    }
    if (primary_.empty() ? !order_.empty() : !position_.count(primary_)) {
        primary_ = order_.empty() ? std::string() : order_.back();
        pruned = true;
    }
    if (pruned) changed();
    return pruned;
}

bool Selection::operator==(const Selection& other) const {
    return order_ == other.order_ && primary_ == other.primary_;
}

bool Selection::operator!=(const Selection& other) const { return !(*this == other); }

}
