#pragma once

#include <rmlui_visual/split_view.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

enum class SplitDirection { Left, Right, Up, Down };

struct GridLeaf {
    std::string id;
    Rect bounds;
};

// Recursive horizontal/vertical split tree (VS Code GridView equivalent).
class Grid {
public:
    struct Node;

private:
    std::unique_ptr<Node> root_;

public:
    explicit Grid(std::string initial_leaf = "0");
    ~Grid();
    Grid(const Grid&);
    Grid& operator=(const Grid&);
    Grid(Grid&&) noexcept;
    Grid& operator=(Grid&&) noexcept;

    bool empty() const;
    bool is_single_leaf(std::string_view id) const;
    bool is_equal_horizontal_pair(std::string_view left_id, std::string_view right_id,
        float epsilon = 1e-4f) const;
    bool contains(std::string_view id) const;
    std::size_t leaf_count() const;
    std::vector<std::string> leaves() const;

    bool split(std::string_view target_leaf, SplitDirection direction, std::string new_leaf, float ratio = 0.5f);
    // Move an existing leaf beside another. Reordering siblings and rotating a pair retain their weights.
    bool move_leaf(std::string leaf, std::string_view target_leaf, SplitDirection direction);
    bool remove(std::string_view leaf_id);
    // Reinsert one saved leaf only if removing it accounted for the entire layout change.
    bool reopen_leaf(std::string_view leaf_id, Grid saved);
    void reset(std::string initial_leaf = "0");

    std::vector<GridLeaf> layout(Rect bounds, float scale, std::vector<SashDescriptor>* sashes = nullptr,
        std::string_view sash_prefix = "grid", float min_leaf_size = 48.f) const;
    bool resize_sash(std::string_view sash_id, float delta, Rect bounds, float scale, float min_leaf_size = 48.f);
    bool reset_sash(std::string_view sash_id);
    void reset_sizes();
    // Only restore weights if every split still separates the same children.
    bool restore_sizes(const Grid& saved);
    std::string neighbor(std::string_view leaf_id, SplitDirection direction, Rect bounds, float scale) const;

    std::string serialize() const;
    bool restore(std::string_view text);
};

}
