#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/translate.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace rmlui_visual {

inline constexpr auto cube_object_type = "cube";
inline constexpr auto object_name_property = "name";            // std::string
inline constexpr auto object_transform_property = "transform";  // Transform
inline constexpr auto object_color_property = "color";          // DocumentColor
inline constexpr auto add_object_operator = "object.add";
inline constexpr auto delete_object_operator = "object.delete";
inline constexpr auto set_transform_operator = "object.set_transform";
inline constexpr auto rename_object_operator = "object.rename";
inline constexpr auto set_parent_operator = "object.set_parent";
inline constexpr auto clear_parent_operator = "object.clear_parent";
inline constexpr auto set_color_operator = "object.set_color";
// The color object.add gives a new cube. A renderer draws an object without a color property in this color too.
inline constexpr DocumentColor default_object_color{0.78, 0.78, 0.78, 1};
inline constexpr auto select_all_action = "selection.all";
inline constexpr auto clear_selection_action = "selection.clear";
inline constexpr auto selection_count_key = "scene.selectionCount";   // double

// A 4x4 affine matrix in column-major order: element (row, column) is at index column * 4 + row, and elements 12,
// 13 and 14 hold the translation. It maps column vectors, so a world point is the matrix times a local one.
using Matrix4 = std::array<double, 16>;
inline constexpr Matrix4 identity_matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// The transform's matrix: it scales, then rotates about X, then Y, then Z (Rz * Ry * Rx), then translates.
Matrix4 transform_matrix(const Transform& transform);
// The product a * b, which applies b first.
Matrix4 matrix_product(const Matrix4& a, const Matrix4& b);
// Transforms are relative to the parent, so an object's world matrix is its parent's world matrix times its own
// transform's matrix, with each transform as the view shows it. An object without a transform property counts as
// the identity, as does an unknown ID.
Matrix4 object_world_matrix(const EvaluatedView& view, std::string_view object);
// The world matrix of the object's parent: the identity for a root or an unknown ID.
Matrix4 parent_world_matrix(const EvaluatedView& view, std::string_view object);

// World matrices cached until the view's revision changes, each computed once from its parent's. A time change
// advances the revision as a document change does, so neither leaves a stale matrix. It is bound to one view for life,
// which must outlive it, so a consumer builds a new one when the context's view changes.
class WorldMatrices {
    const EvaluatedView& view_;
    mutable std::uint64_t revision_ = 0;
    mutable std::unordered_map<std::string, Matrix4> cache_;

public:
    explicit WorldMatrices(const EvaluatedView& view);
    // The identity for an unknown ID. Valid until the view's revision changes.
    const Matrix4& world(std::string_view object) const;
    Matrix4 parent_world(std::string_view object) const;
};

struct SceneHost {
    const Document* document = nullptr;
    OperatorRegistry* operators = nullptr;
    Selection* selection = nullptr;
    ActionRegistry* actions = nullptr;
    ObjectTypes* types = nullptr;
    std::function<ObjectTypes*()> resolve_types = {};
    ContextKeyService* keys = nullptr;
    const Translate* translate = nullptr;
};

// Headless controller registering object operators, selection actions, selection pruning, and selection count key.
class SceneController {
    SceneHost host_;
    ObjectTypes* registered_types_ = nullptr;
    std::size_t subscription_ = 0;
    std::optional<std::size_t> published_count_;
    bool attached_ = false;

    ObjectTypes* current_types() const;

public:
    SceneController() = default;
    ~SceneController();
    SceneController(const SceneController&) = delete;
    SceneController& operator=(const SceneController&) = delete;

    void attach(SceneHost host);
    void detach();
    bool attached() const { return attached_; }
    bool tick();
};

} // namespace rmlui_visual
