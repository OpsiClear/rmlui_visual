#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/test_scene_renderer.hpp>

#include "viewport_math.hpp"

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
        view->on_pointer([this](const ViewportPointer& pointer) { point(pointer); });
        // A replaced document ends the drag in progress, and one still inside the click slop, so no later event
        // moves an object of the new document that reuses an ID.
        subscription_ = context.document.subscribe([this](const DocumentChange& change) {
            if (!view_) return;
            view_->invalidate();
            if (!change.replaced) return;
            starts_.clear();
            view_->end_object_drag();
        });
        renderer_ = std::move(renderer);
        view_ = std::move(view);
    }
    view_gesture_ = 0;
    starts_.clear();
    seen_revision_ = context.document.revision();
    seen_selection_ = context.selection;
    context_ = &context;
}

void ViewportModule::detach(ModuleContext&) {
    if (!context_) return;
    if (view_) context_->document.unsubscribe(subscription_);
    // The view releases its texture registration and draws with the renderer, so it goes first.
    view_.reset();
    renderer_.reset();
    starts_.clear();
    context_ = nullptr;
}

bool ViewportModule::tick(ModuleContext& context) {
    if (!context_ || !view_) return false;
    const auto revision = context.document.revision();
    if (revision != seen_revision_ || context.selection != seen_selection_) {
        seen_revision_ = revision;
        seen_selection_ = context.selection;
        view_->invalidate();
    }
    return view_->needs_render();
}

ViewportView* ViewportModule::view() { return view_.get(); }

const TestSceneRenderer* ViewportModule::renderer() const { return renderer_.get(); }

void ViewportModule::set_clear_color(const std::array<double, 4>& color) {
    if (color == clear_color_) return;
    clear_color_ = color;
    if (renderer_) renderer_->set_clear_color(color);
    if (view_) view_->invalidate();
}

void ViewportModule::point(const ViewportPointer& pointer) {
    auto& selection = context_->selection;
    const auto& camera = view_->camera();
    const int width = view_->texture_width(), height = view_->texture_height();
    if (pointer.kind == ViewportPointer::Kind::Box) {
        const auto boxed = renderer_->pick_rect(camera, width, height, pointer.box);
        if (!pointer.shift) selection.clear();
        for (const auto& object : boxed) selection.add(object);
    } else if (const auto hit = renderer_->pick(camera, width, height, pointer.x, pointer.y)) {
        if (pointer.ctrl) selection.toggle(*hit);
        else if (pointer.shift) selection.add(*hit);
        else selection.select(*hit);
    } else if (!pointer.ctrl && !pointer.shift) {
        selection.clear();
    }
    view_->invalidate();
}

void ViewportModule::drag_object(const Vec3& offset, std::int64_t gesture, bool finished) {
    const auto& document = context_->document;
    const auto& selection = context_->selection;
    if (gesture != view_gesture_) {
        view_gesture_ = gesture;
        gesture_ = next_gesture_++;
        starts_.clear();
        // The view measures the offset on the plane through the camera's target. World units per pixel grow with
        // the depth in front of the eye, so the primary follows the pointer on the plane through it.
        const auto& camera = view_->camera();
        const auto eye = camera.eye();
        const auto at = object_world_matrix(document, selection.primary);
        const auto back = camera_axes(camera).back;
        const double depth = back.x * (eye.x - at[12]) + back.y * (eye.y - at[13]) + back.z * (eye.z - at[14]);
        depth_scale_ = std::max(depth, viewport_near_plane) / camera.distance;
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
    const Vec3 moved_by{offset.x * depth_scale_, offset.y * depth_scale_, offset.z * depth_scale_};
    for (const auto& start : starts_) {
        const auto& m = start.to_parent;
        auto moved = start.transform;
        auto& at = moved.translation;
        const auto& d = moved_by;
        at = {at.x + m[0] * d.x + m[1] * d.y + m[2] * d.z, at.y + m[3] * d.x + m[4] * d.y + m[5] * d.z,
            at.z + m[6] * d.x + m[7] * d.y + m[8] * d.z};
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
