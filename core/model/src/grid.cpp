#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/grid.hpp>

#include "constrained_sizes.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

struct Grid::Node {
    bool is_leaf = true;
    std::string leaf_id;
    Orientation orientation = Orientation::Horizontal;
    std::vector<float> weights;
    std::vector<std::unique_ptr<Node>> children;

    bool same_shape(const Node& other, bool compare_sizes = false) const {
        if (is_leaf || other.is_leaf) return is_leaf && other.is_leaf && leaf_id == other.leaf_id;
        return orientation == other.orientation && children.size() == other.children.size() &&
            (!compare_sizes || weights == other.weights) &&
            std::equal(children.begin(), children.end(), other.children.begin(),
                [compare_sizes](const auto& a, const auto& b) { return a->same_shape(*b, compare_sizes); });
    }

    void set_sizes(const Node* saved) {
        if (is_leaf) return;
        if (saved) weights = saved->weights;
        else std::fill(weights.begin(), weights.end(), 1.f / static_cast<float>(weights.size()));
        for (std::size_t i = 0; i < children.size(); ++i)
            children[i]->set_sizes(saved ? saved->children[i].get() : nullptr);
    }

    std::unique_ptr<Node> clone() const {
        auto copy = std::make_unique<Node>();
        copy->is_leaf = is_leaf;
        copy->leaf_id = leaf_id;
        copy->orientation = orientation;
        copy->weights = weights;
        copy->children.reserve(children.size());
        for (const auto& child : children) copy->children.push_back(child->clone());
        return copy;
    }
};

namespace {

constexpr float sash_hit_width = static_cast<float>(design::sash_hit);

bool find_leaf(const Grid::Node* node, std::string_view id) {
    if (!node) return false;
    if (node->is_leaf) return node->leaf_id == id;
    for (const auto& child : node->children)
        if (find_leaf(child.get(), id)) return true;
    return false;
}

std::size_t count_leaves(const Grid::Node* node) {
    if (!node) return 0;
    if (node->is_leaf) return 1;
    std::size_t total = 0;
    for (const auto& child : node->children) total += count_leaves(child.get());
    return total;
}

void collect_leaves(const Grid::Node* node, std::vector<std::string>& out) {
    if (!node) return;
    if (node->is_leaf) {
        out.push_back(node->leaf_id);
        return;
    }
    for (const auto& child : node->children) collect_leaves(child.get(), out);
}

std::vector<float> branch_sizes(const std::vector<float>& weights, float available, float min_px = 0.f) {
    std::vector<detail::SizeConstraint> constraints;
    constraints.reserve(weights.size());
    for (const auto weight : weights)
        constraints.push_back({weight, std::max(0.f, min_px), std::numeric_limits<float>::max()});
    return detail::constrained_sizes(constraints, available);
}

void layout_node(const Grid::Node* node, Rect bounds, float scale, float min_leaf_size, std::string_view path,
        std::vector<GridLeaf>& leaves, std::vector<SashDescriptor>* sashes) {
    if (!node || bounds.width <= 0.f || bounds.height <= 0.f) return;
    if (node->is_leaf) {
        leaves.push_back({node->leaf_id, bounds});
        return;
    }
    const std::size_t count = node->children.size();
    if (count == 0) return;
    const bool horizontal = node->orientation == Orientation::Horizontal;
    const float total = horizontal ? bounds.width : bounds.height;
    const float gap = count > 1 ? std::min(sash_hit_width * scale, total / (2.f * static_cast<float>(count))) : 0.f;
    const float available = std::max(0.f, total - gap * static_cast<float>(count - 1));
    const auto sizes = branch_sizes(node->weights, available, min_leaf_size * scale);
    const float line = std::max(1.f, std::min(gap, scale));
    float cursor = horizontal ? bounds.x : bounds.y;
    for (std::size_t i = 0; i < count; ++i) {
        const float s = sizes[i];
        Rect child_rect = horizontal
            ? Rect{cursor, bounds.y, s, bounds.height}
            : Rect{bounds.x, cursor, bounds.width, s};
        const std::string child_path = std::string(path) + "." + std::to_string(i);
        layout_node(node->children[i].get(), child_rect, scale, min_leaf_size, child_path, leaves, sashes);
        cursor += s;
        if (i + 1 < count && gap > 0.f) {
            if (sashes) {
                Rect hit = horizontal
                    ? Rect{cursor, bounds.y, gap, bounds.height}
                    : Rect{bounds.x, cursor, bounds.width, gap};
                Rect visual = horizontal
                    ? Rect{cursor + (gap - line) * 0.5f, bounds.y, line, bounds.height}
                    : Rect{bounds.x, cursor + (gap - line) * 0.5f, bounds.width, line};
                sashes->push_back({
                    std::string(path) + ":" + std::to_string(i),
                    horizontal ? Orientation::Vertical : Orientation::Horizontal,
                    hit, visual, true
                });
            }
            cursor += gap;
        }
    }
}

bool split_node(std::unique_ptr<Grid::Node>& node, std::string_view target, Orientation orientation,
        bool after, std::string& new_leaf, float ratio) {
    if (!node) return false;
    if (node->is_leaf) {
        if (node->leaf_id != target) return false;
        auto existing = std::move(node);
        auto inserted = std::make_unique<Grid::Node>();
        inserted->is_leaf = true;
        inserted->leaf_id = std::move(new_leaf);
        auto branch = std::make_unique<Grid::Node>();
        branch->is_leaf = false;
        branch->orientation = orientation;
        const float r = std::clamp(ratio, 0.1f, 0.9f);
        if (after) {
            branch->children.push_back(std::move(existing));
            branch->children.push_back(std::move(inserted));
            branch->weights = {1.f - r, r};
        } else {
            branch->children.push_back(std::move(inserted));
            branch->children.push_back(std::move(existing));
            branch->weights = {r, 1.f - r};
        }
        node = std::move(branch);
        return true;
    }
    for (std::size_t i = 0; i < node->children.size(); ++i) {
        if (node->children[i]->is_leaf && node->children[i]->leaf_id == target && node->orientation == orientation) {
            auto inserted = std::make_unique<Grid::Node>();
            inserted->is_leaf = true;
            inserted->leaf_id = std::move(new_leaf);
            const float current_w = node->weights[i];
            const float r = std::clamp(ratio, 0.1f, 0.9f);
            node->weights[i] = current_w * (1.f - r);
            const std::size_t pos = i + (after ? 1 : 0);
            node->children.insert(node->children.begin() + static_cast<std::ptrdiff_t>(pos), std::move(inserted));
            node->weights.insert(node->weights.begin() + static_cast<std::ptrdiff_t>(pos), current_w * r);
            return true;
        }
        if (split_node(node->children[i], target, orientation, after, new_leaf, ratio)) return true;
    }
    return false;
}

Grid::Node* leaf_parent(Grid::Node* node, std::string_view leaf) {
    if (!node || node->is_leaf) return nullptr;
    for (auto& child : node->children) {
        if (child->is_leaf) {
            if (child->leaf_id == leaf) return node;
        } else if (auto* parent = leaf_parent(child.get(), leaf)) return parent;
    }
    return nullptr;
}

bool remove_node(std::unique_ptr<Grid::Node>& node, std::string_view leaf) {
    if (!node || node->is_leaf) return false;
    for (std::size_t i = 0; i < node->children.size(); ++i) {
        if (node->children[i]->is_leaf && node->children[i]->leaf_id == leaf) {
            node->children.erase(node->children.begin() + static_cast<std::ptrdiff_t>(i));
            node->weights.erase(node->weights.begin() + static_cast<std::ptrdiff_t>(i));
            if (node->children.size() == 1) node = std::move(node->children.front());
            return true;
        }
        if (remove_node(node->children[i], leaf)) {
            if (node->children.size() == 1) node = std::move(node->children.front());
            return true;
        }
    }
    return false;
}

bool modify_sash(Grid::Node* node, std::string_view path, std::string_view target_sash, Rect bounds,
        float scale, float delta, bool reset, float min_leaf_size) {
    if (!node || node->is_leaf) return false;
    const std::size_t count = node->children.size();
    const bool horizontal = node->orientation == Orientation::Horizontal;
    const float total = horizontal ? bounds.width : bounds.height;
    const float gap = count > 1 ? std::min(sash_hit_width * scale, total / (2.f * static_cast<float>(count))) : 0.f;
    const float available = std::max(0.f, total - gap * static_cast<float>(count - 1));
    const auto sizes = branch_sizes(node->weights, available, min_leaf_size * scale);

    for (std::size_t i = 0; i + 1 < count; ++i) {
        if (target_sash == std::string(path) + ":" + std::to_string(i)) {
            if (reset) {
                const float half = std::max(0.02f, node->weights[i] + node->weights[i + 1]) * 0.5f;
                node->weights[i] = half;
                node->weights[i + 1] = half;
                return true;
            }
            const float pair_total = sizes[i] + sizes[i + 1];
            const float min_px = std::max(1.f, min_leaf_size * scale);
            // A drag that cannot move the divider must not overwrite the proportions used after a window resize.
            if (pair_total <= 2 * min_px) return true;
            const float next_a = std::clamp(sizes[i] + delta, min_px, pair_total - min_px);
            if (next_a == sizes[i]) return true;
            const float next_b = pair_total - next_a;
            const float pair_w = std::max(0.02f, node->weights[i] + node->weights[i + 1]);
            node->weights[i] = pair_w * (next_a / (next_a + next_b));
            node->weights[i + 1] = pair_w - node->weights[i];
            return true;
        }
    }
    float cursor = horizontal ? bounds.x : bounds.y;
    for (std::size_t i = 0; i < count; ++i) {
        const float s = sizes[i];
        Rect child_rect = horizontal
            ? Rect{cursor, bounds.y, s, bounds.height}
            : Rect{bounds.x, cursor, bounds.width, s};
        const std::string child_path = std::string(path) + "." + std::to_string(i);
        if (modify_sash(node->children[i].get(), child_path, target_sash, child_rect, scale, delta, reset, min_leaf_size))
            return true;
        cursor += s + gap;
    }
    return false;
}

void write_token(std::ostream& out, std::string_view id) {
    constexpr char digits[] = "0123456789abcdef";
    out << ' ';
    for (const unsigned char b : id) out << digits[b >> 4] << digits[b & 15];
}

bool read_token(std::istream& in, std::string& id) {
    std::string hex;
    if (!(in >> hex) || hex.empty() || hex.size() % 2 != 0) return false;
    constexpr std::string_view digits = "0123456789abcdef";
    id.clear();
    id.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const auto hi = digits.find(hex[i]), lo = digits.find(hex[i + 1]);
        if (hi == std::string_view::npos || lo == std::string_view::npos) return false;
        id.push_back(static_cast<char>((hi << 4) | lo));
    }
    return !id.empty();
}

void serialize_node(std::ostream& out, const Grid::Node* node) {
    if (node->is_leaf) {
        out << " L";
        write_token(out, node->leaf_id);
        return;
    }
    out << " B " << (node->orientation == Orientation::Horizontal ? 'H' : 'V') << ' ' << node->children.size();
    for (std::size_t i = 0; i < node->children.size(); ++i) {
        out << ' ' << node->weights[i];
        serialize_node(out, node->children[i].get());
    }
}

std::unique_ptr<Grid::Node> parse_node(std::istream& in, std::set<std::string>& seen, int depth) {
    if (depth > 32) return nullptr;
    std::string kind;
    if (!(in >> kind)) return nullptr;
    if (kind == "L") {
        std::string id;
        if (!read_token(in, id) || !seen.insert(id).second) return nullptr;
        auto leaf = std::make_unique<Grid::Node>();
        leaf->is_leaf = true;
        leaf->leaf_id = std::move(id);
        return leaf;
    }
    if (kind != "B") return nullptr;
    char axis = 0;
    std::size_t count = 0;
    if (!(in >> axis >> count) || (axis != 'H' && axis != 'V') || count < 2 || count > 64) return nullptr;
    auto branch = std::make_unique<Grid::Node>();
    branch->is_leaf = false;
    branch->orientation = axis == 'H' ? Orientation::Horizontal : Orientation::Vertical;
    branch->weights.reserve(count);
    branch->children.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        float w = 0.f;
        if (!(in >> w) || !std::isfinite(w) || w <= 0.f || w > 10000.f) return nullptr;
        auto child = parse_node(in, seen, depth + 1);
        if (!child) return nullptr;
        branch->weights.push_back(w);
        branch->children.push_back(std::move(child));
    }
    return branch;
}

}

Grid::Grid(std::string initial_leaf) {
    if (initial_leaf.empty()) throw std::invalid_argument("Grid leaf ID cannot be empty");
    root_ = std::make_unique<Node>();
    root_->is_leaf = true;
    root_->leaf_id = std::move(initial_leaf);
}

Grid::~Grid() = default;
Grid::Grid(const Grid& other) : root_(other.root_ ? other.root_->clone() : nullptr) {}
Grid& Grid::operator=(const Grid& other) {
    if (this != &other) root_ = other.root_ ? other.root_->clone() : nullptr;
    return *this;
}
Grid::Grid(Grid&&) noexcept = default;
Grid& Grid::operator=(Grid&&) noexcept = default;

bool Grid::empty() const { return !root_; }
bool Grid::is_single_leaf(std::string_view id) const {
    return root_ && root_->is_leaf && root_->leaf_id == id;
}
bool Grid::is_equal_horizontal_pair(std::string_view left_id, std::string_view right_id,
        float epsilon) const {
    if (!root_ || root_->is_leaf || root_->orientation != Orientation::Horizontal ||
        root_->children.size() != 2) return false;
    const auto& left = *root_->children[0];
    const auto& right = *root_->children[1];
    const auto w0 = root_->weights[0], w1 = root_->weights[1];
    return left.is_leaf && left.leaf_id == left_id && right.is_leaf && right.leaf_id == right_id &&
        std::abs(w0 - w1) <= epsilon * (w0 + w1);
}
bool Grid::contains(std::string_view id) const { return find_leaf(root_.get(), id); }
std::size_t Grid::leaf_count() const { return count_leaves(root_.get()); }

std::vector<std::string> Grid::leaves() const {
    std::vector<std::string> out;
    collect_leaves(root_.get(), out);
    return out;
}

bool Grid::split(std::string_view target_leaf, SplitDirection direction, std::string new_leaf, float ratio) {
    if (new_leaf.empty() || contains(new_leaf) || !contains(target_leaf)) return false;
    const Orientation orientation = (direction == SplitDirection::Left || direction == SplitDirection::Right)
        ? Orientation::Horizontal : Orientation::Vertical;
    const bool after = (direction == SplitDirection::Right || direction == SplitDirection::Down);
    return split_node(root_, target_leaf, orientation, after, new_leaf, ratio);
}

bool Grid::move_leaf(std::string leaf, std::string_view target_leaf, SplitDirection direction) {
    if (leaf == target_leaf) return false;
    auto* parent = leaf_parent(root_.get(), leaf);
    if (!parent) return false;
    const auto orientation = direction == SplitDirection::Left || direction == SplitDirection::Right
        ? Orientation::Horizontal : Orientation::Vertical;
    const bool after = direction == SplitDirection::Right || direction == SplitDirection::Down;
    auto& children = parent->children;
    auto& weights = parent->weights;
    const auto find = [&](std::string_view id) {
        return std::find_if(children.begin(), children.end(), [&](const auto& child) {
            return child->is_leaf && child->leaf_id == id;
        });
    };
    const auto sibling = find(target_leaf);
    if (sibling == children.end())
        return contains(target_leaf) && remove(leaf) && split(target_leaf, direction, std::move(leaf));

    const auto from = find(leaf) - children.begin(), target = sibling - children.begin();
    if (children.size() == 2) parent->orientation = orientation;
    if (parent->orientation != orientation) {
        // Turn two columns into rows (or vice versa) without changing the other siblings' shares.
        const auto first = after ? target : from, second = after ? from : target;
        auto pair = std::make_unique<Node>();
        pair->is_leaf = false;
        pair->orientation = orientation;
        pair->weights = {weights[first], weights[second]};
        pair->children.push_back(std::move(children[first]));
        pair->children.push_back(std::move(children[second]));
        children[target] = std::move(pair);
        weights[target] += weights[from];
        children.erase(children.begin() + from);
        weights.erase(weights.begin() + from);
        return true;
    }
    const auto before = target + (after ? 1 : 0);
    if (from == before || from + 1 == before) return true;
    const auto reorder = [&](auto& list) {
        const auto at = list.begin() + from, to = list.begin() + before;
        if (at < to) std::rotate(at, at + 1, to);
        else std::rotate(to, at, at + 1);
    };
    reorder(children);
    reorder(weights);
    return true;
}

bool Grid::remove(std::string_view leaf_id) {
    if (!root_ || root_->is_leaf || !contains(leaf_id)) return false;
    return remove_node(root_, leaf_id);
}

bool Grid::reopen_leaf(std::string_view leaf_id, Grid saved) {
    if (!root_ || saved.leaf_count() != leaf_count() + 1) return false;
    auto remaining = saved;
    if (!remaining.remove(leaf_id) || !remaining.root_->same_shape(*root_, true)) return false;
    root_ = std::move(saved.root_);
    return true;
}

void Grid::reset(std::string initial_leaf) {
    if (initial_leaf.empty()) throw std::invalid_argument("Grid leaf ID cannot be empty");
    root_ = std::make_unique<Node>();
    root_->is_leaf = true;
    root_->leaf_id = std::move(initial_leaf);
}

std::vector<GridLeaf> Grid::layout(Rect bounds, float scale, std::vector<SashDescriptor>* sashes,
        std::string_view sash_prefix, float min_leaf_size) const {
    std::vector<GridLeaf> out;
    if (sashes) sashes->clear();
    if (!root_ || bounds.width <= 0.f || bounds.height <= 0.f || scale <= 0.f) return out;
    layout_node(root_.get(), bounds, scale, min_leaf_size, sash_prefix, out, sashes);
    return out;
}

namespace {

std::string_view extract_sash_prefix(std::string_view sash_id) {
    const auto colon = sash_id.rfind(':');
    if (colon == std::string_view::npos) return {};
    auto head = sash_id.substr(0, colon);
    while (!head.empty()) {
        const auto dot = head.rfind('.');
        if (dot == std::string_view::npos || dot + 1 >= head.size()) break;
        const auto seg = head.substr(dot + 1);
        const bool digits = std::all_of(seg.begin(), seg.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
        if (!digits) break;
        head = head.substr(0, dot);
    }
    return head;
}

}

bool Grid::resize_sash(std::string_view sash_id, float delta, Rect bounds, float scale, float min_leaf_size) {
    if (!root_ || !std::isfinite(delta) || bounds.width <= 0.f || bounds.height <= 0.f || scale <= 0.f) return false;
    const auto prefix = extract_sash_prefix(sash_id);
    return modify_sash(root_.get(), prefix, sash_id, bounds, scale, delta, false, min_leaf_size);
}

bool Grid::reset_sash(std::string_view sash_id) {
    if (!root_) return false;
    const auto prefix = extract_sash_prefix(sash_id);
    return modify_sash(root_.get(), prefix, sash_id, {0, 0, 1000, 1000}, 1.f, 0.f, true, 1.f);
}

void Grid::reset_sizes() {
    if (root_) root_->set_sizes(nullptr);
}

bool Grid::restore_sizes(const Grid& saved) {
    if (!root_ || !saved.root_ || !root_->same_shape(*saved.root_)) return false;
    root_->set_sizes(saved.root_.get());
    return true;
}

std::string Grid::neighbor(std::string_view leaf_id, SplitDirection direction, Rect bounds, float scale) const {
    const auto rects = layout(bounds, scale);
    const auto it = std::find_if(rects.begin(), rects.end(), [&](const auto& leaf) { return leaf.id == leaf_id; });
    if (it == rects.end()) return {};
    const auto& src = it->bounds;
    const float cx = src.x + src.width * 0.5f, cy = src.y + src.height * 0.5f;
    std::string best;
    float best_gap = std::numeric_limits<float>::max(), best_offset = best_gap;
    for (const auto& candidate : rects) {
        if (candidate.id == leaf_id) continue;
        const auto& b = candidate.bounds;
        const float tx = b.x + b.width * 0.5f, ty = b.y + b.height * 0.5f;
        // In a nested split, a diagonal leaf is not a neighbor along either axis.
        const bool horizontal = direction == SplitDirection::Left || direction == SplitDirection::Right;
        if (horizontal ? b.y >= src.y + src.height || b.y + b.height <= src.y
                       : b.x >= src.x + src.width || b.x + b.width <= src.x) continue;
        bool valid = false;
        float primary = 0.f, secondary = 0.f;
        switch (direction) {
        case SplitDirection::Left:
            valid = b.x + b.width <= src.x + 8.f * scale && tx < cx;
            primary = src.x - (b.x + b.width);
            secondary = std::abs(ty - cy);
            break;
        case SplitDirection::Right:
            valid = b.x >= src.x + src.width - 8.f * scale && tx > cx;
            primary = b.x - (src.x + src.width);
            secondary = std::abs(ty - cy);
            break;
        case SplitDirection::Up:
            valid = b.y + b.height <= src.y + 8.f * scale && ty < cy;
            primary = src.y - (b.y + b.height);
            secondary = std::abs(tx - cx);
            break;
        case SplitDirection::Down:
            valid = b.y >= src.y + src.height - 8.f * scale && ty > cy;
            primary = b.y - (src.y + src.height);
            secondary = std::abs(tx - cx);
            break;
        }
        if (!valid) continue;
        const float gap = std::max(0.f, primary);
        if (gap < best_gap || (gap == best_gap && secondary < best_offset)) {
            best_gap = gap;
            best_offset = secondary;
            best = candidate.id;
        }
    }
    return best;
}

std::string Grid::serialize() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "rmlui-visual-grid/1" << std::setprecision(std::numeric_limits<float>::max_digits10);
    if (root_) serialize_node(out, root_.get());
    return out.str();
}

bool Grid::restore(std::string_view text) {
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    std::string version;
    if (!(in >> version) || version != "rmlui-visual-grid/1") return false;
    std::set<std::string> seen;
    auto parsed = parse_node(in, seen, 0);
    std::string trailing;
    if (!parsed || (in >> trailing)) return false;
    root_ = std::move(parsed);
    return true;
}

}
