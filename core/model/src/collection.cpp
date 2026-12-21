#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/search_text.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {

CollectionTree::CollectionTree(std::string id, bool row_actions, bool row_activation)
    : id_(std::move(id)), row_actions_(row_actions), row_activation_(row_activation) {
    if (id_.empty() || id_.find(':') != std::string::npos)
        throw std::invalid_argument("A collection requires a nonempty ID without a colon");
}

void CollectionTree::replace(std::vector<CollectionRow> rows) {
    const auto root = rows.size();
    std::unordered_map<std::string_view, std::size_t> index;
    index.reserve(root);
    for (std::size_t i = 0; i < root; ++i)
        if (rows[i].id.empty() || !index.emplace(rows[i].id, i).second)
            throw std::invalid_argument("Collection row IDs must be nonempty and unique");

    std::vector<std::vector<std::size_t>> children(root + 1);
    std::vector<std::size_t> parents(root, root), order, pending;
    std::vector<bool> branches(root, false);
    for (std::size_t i = 0; i < root; ++i) {
        if (!rows[i].parent.empty()) {
            const auto parent = index.find(rows[i].parent);
            if (parent == index.end()) throw std::invalid_argument("Collection parent is missing");
            parents[i] = parent->second;
            branches[parent->second] = true;
        }
        children[parents[i]].push_back(i);
    }
    order.reserve(root);
    pending.assign(children[root].rbegin(), children[root].rend());
    while (!pending.empty()) {
        const auto node = pending.back();
        pending.pop_back();
        order.push_back(node);
        pending.insert(pending.end(), children[node].rbegin(), children[node].rend());
    }
    if (order.size() != root) throw std::invalid_argument("Collection hierarchy contains a cycle");
    for (auto at = collapsed_.begin(); at != collapsed_.end();) {
        const auto found = index.find(*at);
        if (found == index.end() || !branches[found->second]) at = collapsed_.erase(at);
        else ++at;
    }
    rows_ = std::move(rows);
    parents_ = std::move(parents);
    order_ = std::move(order);
    branches_ = std::move(branches);
    snapshot_.reset();
}

bool CollectionTree::toggle(std::string_view id) {
    if (filtering_) return false;
    const auto found = std::find_if(rows_.begin(), rows_.end(), [&](const auto& row) { return row.id == id; });
    if (found == rows_.end() || !branches_[static_cast<std::size_t>(found - rows_.begin())]) return false;
    const auto at = collapsed_.find(id);
    if (at == collapsed_.end()) collapsed_.emplace(id);
    else collapsed_.erase(at);
    snapshot_.reset();
    return true;
}

std::shared_ptr<const CollectionSnapshot> CollectionTree::snapshot(std::string_view filter, std::string_view label,
        std::string_view empty_message, std::string_view no_matches, bool multiple, std::string_view scope) {
    if (snapshot_ && filter_ == filter && snapshot_->label == label && empty_ == empty_message &&
            no_matches_ == no_matches && snapshot_->multiple == multiple && snapshot_->scope == scope) return snapshot_;
    filter_ = filter;
    empty_ = empty_message;
    no_matches_ = no_matches;
    const auto text = fold_search_text(filter_);
    const auto query = search_words(text);
    const auto root = rows_.size();
    std::vector<bool> included(root, query.empty()), branches(root, false), open(root);
    if (query.empty()) branches = branches_;
    else {
        for (auto i = order_.rbegin(); i != order_.rend(); ++i) {
            const auto& row = rows_[*i];
            if (!branches[*i]) {
                const auto searchable = fold_search_text(row.title) + " " + fold_search_text(row.detail);
                included[*i] = std::all_of(query.begin(), query.end(), [&](std::string_view term) {
                    return searchable.find(term) != std::string::npos;
                });
            } else included[*i] = true;
            if (included[*i] && parents_[*i] != root) branches[parents_[*i]] = true;
        }
    }

    auto result = std::make_shared<CollectionSnapshot>();
    result->id = id_;
    result->label = label;
    result->tree = true;
    result->filtering = !query.empty();
    result->multiple = multiple;
    result->scope = scope;
    result->row_actions = row_actions_ && !result->scope.empty();
    result->row_activation = row_activation_;
    std::vector<std::size_t> depths(root);
    if (query.empty() && collapsed_.empty()) result->rows.reserve(root);
    for (const auto i : order_) {
        const auto parent = parents_[i];
        if (!included[i] || (parent != root && !open[parent])) continue;
        auto& row = result->rows.emplace_back(rows_[i]);
        row.depth = depths[i] = parent == root ? 0 : depths[parent] + 1;
        open[i] = branches[i] && (result->filtering || !collapsed_.count(row.id));
        row.expanded = branches[i] ? std::optional<bool>(open[i]) : std::nullopt;
    }
    result->state = result->rows.empty() ? CollectionState::Empty : CollectionState::Ready;
    if (result->rows.empty()) result->message = root && result->filtering ? no_matches_ : empty_;
    snapshot_ = result;
    filtering_ = result->filtering;
    return snapshot_;
}

}
