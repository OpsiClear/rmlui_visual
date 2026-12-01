#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/test_scene_renderer.hpp>

#include <algorithm>
#include <memory>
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
                if (const auto* transform = value ? std::get_if<Transform>(value) : nullptr)
                    starts_.emplace_back(object, *transform);
            }
        }
    }
    // An object that disappears leaves the drag, so a new object that reuses its ID stays put.
    starts_.erase(std::remove_if(starts_.begin(), starts_.end(),
        [&](const auto& start) { return !document.contains(start.first); }), starts_.end());
    // Every commit of one drag shares the merge key, so the drag is one undo step however many objects it moves.
    for (const auto& [object, start] : starts_) {
        auto moved = start;
        moved.translation = {moved.translation.x + offset.x, moved.translation.y + offset.y,
            moved.translation.z + offset.z};
        const auto* current = document.get(object, object_transform_property);
        const auto* now = current ? std::get_if<Transform>(current) : nullptr;
        // An unchanged transform would only add an empty undo step.
        if (!now || *now != moved)
            context_->operators.run(set_transform_operator,
                {{"object", object}, {"transform", moved}, {"gesture", gesture_}});
    }
    if (finished) {
        view_gesture_ = 0;
        starts_.clear();
    }
}

}
