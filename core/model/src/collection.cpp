#include <rmlui_visual/collection.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/search_text.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {

void CollectionFacets::reset(std::size_t size, std::vector<CollectionFacet> facets) {
    if (size && facets.empty()) throw std::invalid_argument("A nonempty collection requires a facet");
    std::vector<Axis> axes;
    axes.reserve(facets.size());
    for (auto& facet : facets) {
        if (facet.id.empty() || facet.id.find(':') != std::string::npos ||
                std::any_of(axes.begin(), axes.end(), [&](const Axis& axis) { return axis.id == facet.id; }))
            throw std::invalid_argument("Collection facet IDs must be nonempty, unique and without a colon");
        if (!facet.key || !facet.display) throw std::invalid_argument("A collection facet requires key and display");

        auto& axis = axes.emplace_back();
        axis.id = std::move(facet.id);
        axis.label = std::move(facet.label);
        axis.codes.reserve(size);
        std::unordered_map<std::string_view, std::size_t> codes;
        for (std::size_t i = 0; i < size; ++i) {
            const auto key = facet.key(i);
            const auto [at, added] = codes.try_emplace(key, axis.values.size());
            if (added) {
                if (at->second > std::numeric_limits<std::uint32_t>::max())
                    throw std::length_error("Too many distinct collection facet values");
                auto& value = axis.values.emplace_back();
                value.id = axis.id + ':';
                value.id += key;
                value.label = facet.display(i);
            }
            axis.codes.push_back(static_cast<std::uint32_t>(at->second));
        }
    }
    axes_ = std::move(axes);
    grouping_ = 0;
    refine();
}

void CollectionFacets::refine() {
    misses_.clear();
    for (const auto& axis : axes_) {
        if (!axis.selected) continue;
        if (misses_.empty()) misses_.resize(axis.codes.size());
        for (std::size_t i = 0; i < axis.codes.size(); ++i)
            if (axis.codes[i] != *axis.selected && misses_[i] < 2) ++misses_[i];
    }

    choices_.clear();
    if (!misses_.empty()) choices_.push_back({"facet:clear"});
    for (std::size_t i = 0; i < axes_.size(); ++i) {
        auto& axis = axes_[i];
        axis.group_choice = choices_.size();
        choices_.push_back({"facet:group:" + axis.id, {}, {}, {}, i == grouping_});
    }
    for (auto& axis : axes_) {
        for (auto& value : axis.values) {
            value.matches = 0;
            value.choice.reset();
        }
        std::size_t available = 0;
        for (std::size_t i = 0; i < axis.codes.size(); ++i) {
            const auto code = axis.codes[i];
            // A row failing just one filter still counts toward alternatives on that axis.
            if (!misses_.empty() && misses_[i] &&
                    !(misses_[i] == 1 && axis.selected && *axis.selected != code)) continue;
            if (++axis.values[code].matches == 1) ++available;
        }
        if (!axis.selected && available < 2) continue;
        for (std::size_t i = 0; i < axis.values.size(); ++i) {
            auto& value = axis.values[i];
            const bool checked = axis.selected == i;
            if (!value.matches && !checked) continue;
            value.choice = choices_.size();
            choices_.push_back({"facet:filter:" + value.id, value.label, {}, {}, checked});
        }
    }
    name_choices();
    regroup();
}

void CollectionFacets::name_choices() const {
    language_ = language_revision();
    if (!misses_.empty()) choices_.front().title = localize("Clear filters");
    for (const auto& axis : axes_) {
        const auto label = localize(axis.label);
        choices_[axis.group_choice].title = localize("Group by {facet}", {{"facet", label}});
        const auto category = localize("Filter by {facet}", {{"facet", label}});
        for (const auto& value : axis.values) {
            if (!value.choice) continue;
            auto& choice = choices_[*value.choice];
            choice.category = category;
            choice.detail = value.matches == 1 ? std::string(localize("1 match")) :
                localize("{count} matches", {{"count", std::to_string(value.matches)}});
        }
    }
}

const std::vector<CollectionFacetChoice>& CollectionFacets::choices() const {
    if (language_ != language_revision()) name_choices();
    return choices_;
}

void CollectionFacets::regroup() {
    groups_.clear();
    if (axes_.empty()) return;
    const auto& axis = axes_[grouping_];
    const auto size = axis.codes.size();
    std::vector<std::size_t> slots(axis.values.size(), size);
    for (std::size_t i = 0; i < size; ++i) {
        if (!misses_.empty() && misses_[i]) continue;
        const auto code = axis.codes[i];
        auto& slot = slots[code];
        if (slot == size) {
            const auto& value = axis.values[code];
            slot = groups_.size();
            groups_.push_back({value.id, value.label, {}});
            groups_.back().indices.reserve(value.matches);
        }
        groups_[slot].indices.push_back(i);
    }
}

CollectionRow CollectionFacets::control() const {
    CollectionRow row{"facet:control", std::string(localize("Filter & group…"))};
    for (const auto& axis : axes_) {
        if (!axis.selected) continue;
        const auto& value = axis.values[*axis.selected];
        if (row.badge.empty()) row.badge = std::to_string(value.matches) + "/" + std::to_string(axis.codes.size());
        else row.detail += " \xc2\xb7 ";
        row.detail += value.label;
    }
    return row;
}

bool CollectionFacets::apply(std::string_view id) {
    if (!misses_.empty() && id == "facet:clear") {
        clear();
        return true;
    }
    for (std::size_t i = 0; i < axes_.size(); ++i) {
        auto& axis = axes_[i];
        if (choices_[axis.group_choice].id == id) {
            if (grouping_ == i) return true;
            choices_[axes_[grouping_].group_choice].checked = false;
            grouping_ = i;
            choices_[axis.group_choice].checked = true;
            regroup();
            return true;
        }
        for (std::size_t j = 0; j < axis.values.size(); ++j) {
            const auto& value = axis.values[j];
            if (!value.choice || choices_[*value.choice].id != id) continue;
            if (axis.selected == j) axis.selected.reset();
            else axis.selected = j;
            refine();
            return true;
        }
    }
    return false;
}

void CollectionFacets::clear() {
    if (misses_.empty()) return;
    for (auto& axis : axes_) axis.selected.reset();
    refine();
}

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
