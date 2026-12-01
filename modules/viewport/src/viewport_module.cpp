#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/test_scene_renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>

namespace rmlui_visual {
namespace {

constexpr auto view_id = "viewport";
// Below this determinant a parent's linear part counts as singular, as in the renderer.
constexpr double singular_determinant = 1e-12;

// The inverse of the column-major matrix's upper 3x3, row-major, or nothing when it is singular.
std::optional<std::array<double, 9>> inverse_linear(const Matrix4& matrix) {
    const auto at = [&](int row, int column) { return matrix[column * 4 + row]; };
    std::array<double, 9> inverse{};
    // The adjugate is the transposed cofactor matrix.
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int r0 = (column + 1) % 3, r1 = (column + 2) % 3, c0 = (row + 1) % 3, c1 = (row + 2) % 3;
            inverse[row * 3 + column] = at(r0, c0) * at(r1, c1) - at(r0, c1) * at(r1, c0);
        }
    }
    const double determinant = at(0, 0) * inverse[0] + at(0, 1) * inverse[3] + at(0, 2) * inverse[6];
    if (!(std::abs(determinant) >= singular_determinant)) return {};
    for (auto& value : inverse) value /= determinant;
    return inverse;
}

}

ViewportModule::ViewportModule() = default;
ViewportModule::~ViewportModule() = default;

std::string_view ViewportModule::id() const { return "viewport"; }

void ViewportModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: viewport");
    if (context.gpu && context.renderer && context.content) {
        auto renderer = std::make_unique<TestSceneRenderer>(*context.gpu, context.document, context.selection,
            clear_color_);
        auto view = std::make_unique<ViewportView>(*context.gpu, *context.renderer, *renderer);
        view->mount(*context.content, view_id);
        view->on_object_drag([this](const Vec3& offset, std::int64_t gesture, bool finished) {
            drag_object(offset, gesture, finished);
        });
        renderer_ = std::move(renderer);
        view_ = std::move(view);
    }
    view_gesture_ = 0;
    starts_.clear();
    context_ = &context;
}

void ViewportModule::detach(ModuleContext&) {
    if (!context_) return;
    // The view releases its texture registration and draws with the renderer, so it goes first.
    view_.reset();
    renderer_.reset();
    starts_.clear();
    context_ = nullptr;
}

ViewportView* ViewportModule::view() { return view_.get(); }

void ViewportModule::set_clear_color(const std::array<double, 4>& color) {
    clear_color_ = color;
    if (renderer_) renderer_->set_clear_color(color);
}

void ViewportModule::drag_object(const Vec3& offset, std::int64_t gesture, bool finished) {
    const auto& document = context_->document;
    const auto& selection = context_->selection;
    if (gesture != view_gesture_) {
        view_gesture_ = gesture;
        gesture_ = next_gesture_++;
        starts_.clear();
        // The drag starts from the primary, so it moves nothing without one. Transforms are relative to the parent,
        // so an object whose ancestor is selected moves with it and is not moved again.
        if (!selection.primary.empty()) {
            for (const auto& object : selection.objects) {
                if (std::any_of(selection.objects.begin(), selection.objects.end(),
                        [&](const std::string& other) { return document.is_ancestor(other, object); }))
                    continue;
                const auto* value = document.get(object, object_transform_property);
                const auto* transform = value ? std::get_if<Transform>(value) : nullptr;
                const auto to_parent = inverse_linear(parent_world_matrix(document, object));
                if (transform && to_parent) starts_.push_back({object, *transform, *to_parent});
            }
        }
    }
    // An object that disappears leaves the drag, so a new object that reuses its ID stays put.
    starts_.erase(std::remove_if(starts_.begin(), starts_.end(),
        [&](const DragStart& start) { return !document.contains(start.object); }), starts_.end());
    // Every commit of one drag shares the merge key, so the drag is one undo step however many objects it moves.
    for (const auto& start : starts_) {
        const auto& m = start.to_parent;
        auto moved = start.transform;
        auto& at = moved.translation;
        at = {at.x + m[0] * offset.x + m[1] * offset.y + m[2] * offset.z,
            at.y + m[3] * offset.x + m[4] * offset.y + m[5] * offset.z,
            at.z + m[6] * offset.x + m[7] * offset.y + m[8] * offset.z};
        const auto* current = document.get(start.object, object_transform_property);
        const auto* now = current ? std::get_if<Transform>(current) : nullptr;
        // An unchanged transform would only add an empty undo step.
        if (!now || *now != moved)
            context_->operators.run(set_transform_operator,
                {{"object", start.object}, {"transform", moved}, {"gesture", gesture_}});
    }
    if (finished) {
        view_gesture_ = 0;
        starts_.clear();
    }
}

}
