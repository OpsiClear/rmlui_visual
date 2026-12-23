#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

enum class CollectionState { Ready, Loading, Empty, Error };
enum class CollectionNavigation { None, Previous, Next, First, Last, Left, Right };
// Stacked gives title and detail one line each. Wrapped lets both grow to fit.
enum class CollectionRowLayout { Inline, Stacked, Wrapped };

struct CollectionProgress {
    std::uint64_t completed = 0, total = 0;
    bool measured() const { return total && completed <= total; }
    bool operator==(const CollectionProgress& other) const { return completed == other.completed && total == other.total; }
};

struct CollectionRow {
    std::string id;
    std::string title;
    std::string detail;
    std::string parent;
    std::size_t depth = 0;
    std::optional<bool> expanded;
    std::optional<std::uint32_t> color;
    std::optional<CollectionProgress> progress;
    std::string badge;
    std::string disabled_reason;
    CollectionRowLayout layout = CollectionRowLayout::Inline;
    std::string icon;  // An optional "$(name)" in the swatch's place, tinted with color if given.
    std::string icon_label;  // What the icon means, for screen readers and the row's tooltip.
    bool separated = false;  // Starts a new part of the list: a line and a little space above it, unless it is first.

    bool operator==(const CollectionRow& other) const {
        return id == other.id && title == other.title && detail == other.detail &&
            parent == other.parent && depth == other.depth && expanded == other.expanded && color == other.color &&
            progress == other.progress && badge == other.badge && disabled_reason == other.disabled_reason &&
            layout == other.layout && icon == other.icon && icon_label == other.icon_label &&
            separated == other.separated;
    }
};

// Axis IDs are unique and colon-free. Key views are borrowed only during reset;
// display is called once per distinct key, at its first source index.
struct CollectionFacet {
    std::string id, label;
    std::function<std::string_view(std::size_t)> key;
    std::function<std::string(std::size_t)> display;
};

struct CollectionFacetGroup {
    std::string id, label;
    std::vector<std::size_t> indices;
};

struct CollectionFacetChoice {
    std::string id, title, category, detail;
    bool checked = false;
};

// Filter one value per axis and group matching source indices in first-appearance order.
// Reset starts on the first axis; clearing the filters retains the current grouping.
class CollectionFacets {
public:
    void reset(std::size_t size, std::vector<CollectionFacet> facets);
    const std::vector<CollectionFacetGroup>& groups() const { return groups_; }
    // Titles, categories and counts are in the selected language.
    const std::vector<CollectionFacetChoice>& choices() const;
    CollectionRow control() const;
    bool apply(std::string_view id);
    void clear();

private:
    struct Value {
        std::string id, label;
        std::size_t matches = 0;
        std::optional<std::size_t> choice;
    };
    struct Axis {
        std::string id, label;
        std::vector<std::uint32_t> codes;
        std::vector<Value> values;
        std::optional<std::size_t> selected;
        std::size_t group_choice = 0;
    };

    void refine();
    void name_choices() const;
    void regroup();

    std::vector<Axis> axes_;
    std::size_t grouping_ = 0;
    std::vector<std::uint8_t> misses_;
    std::vector<CollectionFacetGroup> groups_;
    mutable std::vector<CollectionFacetChoice> choices_;
    mutable std::uint64_t language_ = 0;
};

struct CollectionEmptyAction {
    std::string id, label;
    bool enabled = true;
    bool operator==(const CollectionEmptyAction& other) const {
        return id == other.id && label == other.label && enabled == other.enabled;
    }
};

struct CollectionThumbnail {
    std::string row;
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;

    bool operator==(const CollectionThumbnail& other) const {
        return row == other.row && width == other.width && height == other.height && rgba == other.rgba;
    }
};

struct CollectionGallery {
    std::string title, filter_hint, section, details_title;
    // An empty key spans the details pane. Search pairs are public row ID/terms, not captions.
    std::vector<std::pair<std::string, std::string>> details;
    std::vector<CollectionThumbnail> thumbnails;
    std::vector<std::pair<std::string, std::string>> search;

    bool operator==(const CollectionGallery& other) const {
        return title == other.title && filter_hint == other.filter_hint && section == other.section &&
            details_title == other.details_title && details == other.details && thumbnails == other.thumbnails &&
            search == other.search;
    }
};

// A provider publishes display data on the UI thread. IDs identify the
// collection and the items independently of their captions or order.
struct CollectionSnapshot {
    std::string id;
    std::string label;
    CollectionState state = CollectionState::Empty;
    std::string message;
    std::vector<CollectionRow> rows;
    bool tree = false, filtering = false, multiple = false;
    std::string scope;
    bool row_actions = false;
    std::optional<CollectionEmptyAction> empty_action;
    std::vector<std::string> selected_ids;
    std::string primary_id;
    std::optional<CollectionGallery> gallery;
    std::string activity_badge;
    bool activity_badge_alert = false;
    // Report double-click and Enter as Activate instead of Select. Click and Space still select.
    bool row_activation = false;
};

enum class CollectionAction { Select, ToggleBranch, ShowActions, ActivateEmpty, Activate };

struct CollectionInteraction {
    CollectionAction action = CollectionAction::Select;
    std::string row;
    bool ctrl = false, shift = false;
    std::string scope;
};

// Receives provider rows in sibling order, with parents identified by ID.
// Projection includes the ancestors of a match and keeps collapse state while filtering.
class CollectionTree {
public:
    explicit CollectionTree(std::string id, bool row_actions = false, bool row_activation = false);
    void replace(std::vector<CollectionRow>);
    bool toggle(std::string_view id);
    std::shared_ptr<const CollectionSnapshot> snapshot(std::string_view filter, std::string_view label,
        std::string_view empty_message, std::string_view no_matches, bool multiple = false, std::string_view scope = {});

private:
    std::string id_, filter_, empty_, no_matches_;
    std::vector<CollectionRow> rows_;
    std::vector<std::size_t> parents_, order_;
    std::vector<bool> branches_;
    bool row_actions_, row_activation_;
    bool filtering_ = false;
    std::set<std::string, std::less<>> collapsed_;
    std::shared_ptr<const CollectionSnapshot> snapshot_;
};

struct CollectionViewport {
    // Snapshot indices of the viewport and its overscan, excluding a retained cursor.
    std::size_t first = 0, end = 0, rendered_rows = 0;
};

// An empty row identifies the state message. Use the mount name passed at placement.
inline std::string collection_control_id(std::string_view collection, std::string_view row = {},
        std::string_view mount = {}) {
    std::string id = mount.empty() ? "collection:" : "collection[" + std::string(mount) + "]:";
    id += collection;
    if (!row.empty()) { id += ':'; id += row; }
    return id;
}

inline std::string collection_disclosure_id(std::string_view collection, std::string_view row,
        std::string_view mount = {}) {
    return "disclosure:" + collection_control_id(collection, row, mount);
}

inline std::string collection_empty_action_id(std::string_view collection, std::string_view mount = {}) {
    return "empty-action:" + collection_control_id(collection, {}, mount);
}

}
