#include <rmlui_visual/viewport.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/scene_renderer.hpp>

#include "viewport_tools.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {
namespace {

// The serial of a new drag's commits. The merge key of object.set_transform holds no object ID, so the serials are
// unique across every view and every module in the process.
std::int64_t next_gesture() {
    static std::atomic<std::int64_t> next{1};
    return next++;
}

std::optional<std::array<double, 9>> drag_space(const EvaluatedView& view, std::string_view id, ViewportTool tool) {
    auto inverse = inverse_linear(parent_world_matrix(view, id));
    // Distances include the parent's scale. An axis-angle vector only changes basis, never angular speed.
    if (inverse && tool == ViewportTool::Rotate) {
        const auto parent = viewport_detail::world_rotation(view, view.document().parent(id), nullptr, true);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col) (*inverse)[row * 3 + col] = parent[col][row];
    }
    return inverse;
}

}

ViewportModule::ViewportModule() = default;
ViewportModule::ViewportModule(std::function<bool(std::string_view)> use_default_shortcut)
    : use_default_shortcut_(std::move(use_default_shortcut)) {}
ViewportModule::~ViewportModule() = default;

std::string_view ViewportModule::id() const { return "viewport"; }

void ViewportModule::attach(ModuleContext& context) {
    if (context_) throw std::logic_error("Module is already attached: viewport");
    // Attached from here on, so a detach after a failure below removes what was registered.
    context_ = &context;
    end_drag();
    const auto& view = evaluated_view(context, fallback_view_);
    view_ = &view;
    seen_revision_ = view.revision();
    seen_selection_revision_ = context.selection.revision();
    seen_stream_revision_ = 0;
    if (!context.gpu || !context.renderer || !context.content) return;
    renderer_ = std::make_unique<SceneRenderer>(*context.gpu, view, context.selection, clear_color_);
    // A replaced document ends the drag in progress in every view, and one still inside the click slop, so no later
    // event moves an object of the new document that reuses an ID.
    subscription_ = context.document.subscribe([this](const DocumentChange& change) {
        for (const auto& entry : views_) entry.view->invalidate();
        for (const auto& object : change.changes)
            if (object.removed)
                for (auto& start : starts_)
                    if (start.object == object.id) start.retired = true;
        if (!change.replaced) return;
        end_drag();
        for (const auto& entry : views_) entry.view->end_object_drag();
    });
    add_view(viewport_view, ViewportCamera{});
    if (context.actions) register_actions(*context.actions);
}

void ViewportModule::detach(ModuleContext&) {
    if (!context_) return;
    if (context_->actions) unregister_actions(*context_->actions);
    for (auto entry = views_.rbegin(); entry != views_.rend(); ++entry) context_->views.unregister_view(entry->id);
    if (renderer_) context_->document.unsubscribe(subscription_);
    // A view releases its texture registration and draws with the renderer, so the views go first, copies first.
    while (!views_.empty()) views_.pop_back();
    renderer_.reset();
    view_ = nullptr;
    fallback_view_.reset();
    end_drag();
    refusals_.clear();
    seen_stream_revision_ = 0;
    context_ = nullptr;
}

const EvaluatedView& ViewportModule::bound_view() {
    const auto& view = evaluated_view(*context_, fallback_view_);
    if (&view == view_) return view;
    view_ = &view;
    if (renderer_) renderer_->use_view(view);
    for (const auto& entry : views_) entry.view->invalidate();
    return view;
}

void ViewportModule::end_drag() {
    drag_view_ = nullptr;
    view_gesture_ = 0;
    starts_.clear();
    drag_values_.reset();
    drag_document_.reset();
}

ViewportView& ViewportModule::add_view(std::string id, const ViewportCamera& camera) {
    auto& context = *context_;
    auto view = std::make_unique<ViewportView>(*context.gpu, *context.renderer, *renderer_);
    view->mount(*context.content, id);
    view->camera() = camera;
    auto* raw = view.get();
    install_tools(*view);
    view->on_object_drag([this, raw](const Vec3& offset, std::int64_t gesture, bool finished) {
        drag_object(*raw, offset, gesture, finished);
    });
    view->on_object_drag_cancel([this, raw](std::int64_t gesture) { cancel_drag(*raw, gesture); });
    view->on_pointer([this, raw](const ViewportPointer& pointer) { point(*raw, pointer); });
    const bool copy = !views_.empty();
    const auto text = [&](std::string_view english) {
        return context.translate && *context.translate ? (*context.translate)(english) : std::string(english);
    };
    ViewPaneDescriptor descriptor;
    descriptor.id = id;
    descriptor.title = text("Viewport");
    descriptor.default_area = ViewArea::Editor;
    // The host may lend another view between frames, so a view that renders reads the current one.
    descriptor.on_layout = [this, raw](const Rect& bounds) {
        if (context_) bound_view();
        raw->place(bounds, context_ && context_->frame ? context_->frame->framebuffer_scale : 1.f);
    };
    descriptor.on_visibility_changed = [raw](bool visible) {
        if (!visible) raw->hide();
    };
    // The controller focuses a view after a tab click or a split, and a copy before its first layout.
    descriptor.on_focus = [raw] {
        raw->focus();
        return true;
    };
    descriptor.duplicate = [this, raw] { return duplicate(*raw); };
    if (copy) descriptor.on_close = [this, raw] { close(*raw); };
    // The module owns a view only once it is registered, so a failed registration leaves nothing to unregister.
    context.views.register_view(std::move(descriptor));
    views_.push_back({std::move(id), std::move(view)});
    return *raw;
}

std::optional<std::string> ViewportModule::duplicate(ViewportView& source) {
    if (!context_ || !renderer_) return {};
    std::string id;
    for (int n = 2; id.empty(); ++n) {
        auto candidate = std::string(viewport_view) + "." + std::to_string(n);
        if (std::none_of(views_.begin(), views_.end(), [&](const View& entry) { return entry.id == candidate; }))
            id = std::move(candidate);
    }
    // The controller asks from its dispatch, which an exception must not cross, so a copy that fails is a refusal.
    std::string error;
    try {
        add_view(id, source.camera());
        return id;
    } catch (const std::exception& caught) {
        error = *caught.what() ? caught.what() : "An exception without a message";
    } catch (...) {
        error = "An exception that is not a std::exception";
    }
    const auto* translate = context_->translate;
    OperatorResult refused;
    refused.reason = translate && *translate ? (*translate)("The view could not be copied.") :
        std::string("The view could not be copied.");
    refused.error = std::move(error);
    refusals_.push(std::move(refused));
    return {};
}

void ViewportModule::close(const ViewportView& view) {
    const auto found = std::find_if(views_.begin(), views_.end(),
        [&](const View& entry) { return entry.view.get() == &view; });
    if (found == views_.end()) return;
    if (drag_view_ == &view) end_drag();
    // The view goes after its registration, and its destructor releases its texture registration and its pane.
    const auto closing = std::move(*found);
    views_.erase(found);
    if (context_) context_->views.unregister_view(closing.id);
}

bool ViewportModule::tick(ModuleContext& context) {
    if (!context_) return false;
    if (views_.empty()) return refusals_.take_pushed();
    // A drag that records keys every frame the time moves to under a still pointer, as playback moves it.
    if (drag_view_ && drag_values_) {
        const auto now = bound_view().time();
        if (std::any_of(starts_.begin(), starts_.end(),
                [now](const DragStart& start) { return start.driven && start.sent_time != now; }))
            move_objects(*drag_view_, drag_offset_, false);
    }
    // A view other than the last one invalidates the views, and its revision differs from every other view's.
    const auto revision = bound_view().revision();
    if (revision != seen_revision_ || context.selection.revision() != seen_selection_revision_) {
        seen_revision_ = revision;
        seen_selection_revision_ = context.selection.revision();
        for (const auto& entry : views_) entry.view->invalidate();
    }
    const bool refused = refusals_.take_pushed();
    return refused || std::any_of(views_.begin(), views_.end(),
        [](const View& entry) { return entry.view->shown() && entry.view->needs_render(); });
}

ViewportView* ViewportModule::view() { return views_.empty() ? nullptr : views_.front().view.get(); }

ViewportView* ViewportModule::find_view(std::string_view id) {
    const auto found = std::find_if(views_.begin(), views_.end(), [id](const View& view) { return view.id == id; });
    return found == views_.end() ? nullptr : found->view.get();
}

std::vector<std::uint8_t> ViewportModule::capture(std::string_view id, bool include_selection) {
    auto* current = find_view(id);
    if (!current || !current->shown() || current->needs_render() || seen_revision_ != bound_view().revision() ||
            seen_selection_revision_ != context_->selection.revision())
        throw std::invalid_argument("Capture requires a current visible viewport");
    return renderer_->capture(*context_->gpu, *current, include_selection);
}

std::optional<OperatorResult> ViewportModule::take_refusal() { return refusals_.take(); }

std::vector<ViewportView*> ViewportModule::views() {
    std::vector<ViewportView*> out;
    for (const auto& entry : views_) out.push_back(entry.view.get());
    return out;
}

const SceneRenderer* ViewportModule::renderer() const { return renderer_.get(); }

void ViewportModule::set_clear_color(const std::array<double, 4>& color) {
    if (color == clear_color_) return;
    clear_color_ = color;
    if (renderer_) renderer_->set_clear_color(color);
    for (const auto& entry : views_) entry.view->invalidate();
}

void ViewportModule::set_stream_overrides(const std::map<std::string, Properties, std::less<>>* overrides,
        std::uint64_t revision) {
    if (renderer_) renderer_->set_stream_overrides(overrides, revision);
    if (revision == seen_stream_revision_) return;
    seen_stream_revision_ = revision;
    for (const auto& entry : views_) entry.view->invalidate();
}

void ViewportModule::point(ViewportView& view, const ViewportPointer& pointer) {
    bound_view();
    auto& selection = context_->selection;
    const auto& camera = view.camera();
    const int width = view.texture_width(), height = view.texture_height();
    const auto revision = selection.revision();
    if (pointer.kind == ViewportPointer::Kind::Box) {
        auto boxed = renderer_->pick_rect(camera, width, height, pointer.box);
        if (pointer.shift) selection.add_all(boxed);
        else selection.replace(std::move(boxed));
    } else if (const auto hit = renderer_->pick(camera, width, height, pointer.x, pointer.y)) {
        if (pointer.ctrl) selection.toggle(*hit);
        else if (pointer.shift) selection.add(*hit);
        else selection.select(*hit);
    } else if (!pointer.ctrl && !pointer.shift) {
        selection.clear();
    }
    // The picture shows only the selection, so a pick that leaves it unchanged needs no render.
    if (selection.revision() == revision) return;
    for (const auto& entry : views_) entry.view->invalidate();
}

void ViewportModule::drag_object(ViewportView& view, const Vec3& offset, std::int64_t gesture, bool finished,
        ViewportTool tool) {
    auto& operators = context_->operators;
    const auto& document = context_->document;
    const auto& selection = context_->selection;
    const auto& shown = bound_view();
    const auto text = [this](std::string_view english) {
        const auto* translate = context_->translate;
        return translate && *translate ? (*translate)(english) : std::string(english);
    };
    // A refused or failed commit ends the drag, so its later moves neither commit nor fail again.
    const auto refuse = [&](OperatorResult refused) {
        refusals_.push(std::move(refused));
        end_drag();
        view.end_object_drag();
    };
    if (&view != drag_view_ || gesture != view_gesture_) {
        drag_view_ = &view;
        view_gesture_ = gesture;
        gesture_ = next_gesture();
        starts_.clear();
        drag_time_ = shown.time();
        drag_tool_ = tool;
        // Only objects of spatial types have a place in the scene, as the scene's operators read the registry; without
        // one every object has.
        const ObjectTypes* types = context_->types;
        const auto spatial = [&](std::string_view object) {
            return !types || (document.contains(object) && types->spatial(document.type(object)));
        };
        // The primary, or else the last spatial member in selection order, as Properties chooses its values.
        std::string_view reference = selection.primary();
        if (tool == ViewportTool::Select && !spatial(reference)) {
            reference = {};
            const auto& objects = selection.objects();
            for (auto at = objects.rbegin(); at != objects.rend() && reference.empty(); ++at)
                if (spatial(*at)) reference = *at;
        }
        // The view measures the offset on the plane through the camera's target. World units per pixel grow with
        // the depth in front of the eye, so the reference follows the pointer on the plane through it.
        depth_scale_ = 1;
        if (tool == ViewportTool::Select) {
            const auto& camera = view.camera();
            const auto eye = camera.eye();
            const auto at = object_world_matrix(shown, reference);
            const auto back = camera_axes(camera).back;
            const double depth = back.x * (eye.x - at[12]) + back.y * (eye.y - at[13]) + back.z * (eye.z - at[14]);
            depth_scale_ = std::max(depth, viewport_near_plane) / camera.distance;
        }
        // The drag starts from the reference, so it moves nothing without one. Transforms are relative to the parent,
        // so an object whose editable ancestor moves with it is not moved again. A walk up from each object finds
        // a moving ancestor at a cost of the selection times the depth.
        std::unordered_set<std::string> moving;
        const auto carried = [&](const std::string& object) {
            if (!document.contains(object)) return false;
            for (auto at = document.parent(object); !at.empty(); at = document.parent(at))
                if (moving.count(std::string(at))) return true;
            return false;
        };
        bool left_out = false;
        const auto include = [&](std::string_view object) {
            if (!spatial(object)) return;
            const auto* value = shown.get(object, object_transform_property);
            const auto* transform = value ? std::get_if<Transform>(value) : nullptr;
            const auto to_parent = drag_space(shown, object, tool);
            if ((value && !transform) || !to_parent) return;
            DragStart start{std::string(object), transform ? *transform : Transform{}, *to_parent, set_transform_operator};
            if (const auto* driver = shown.driver(object, object_transform_property)) {
                // A provider's commit_operator may throw, and the drag runs inside RmlUi's event dispatch.
                auto asked = run_guarded(operators, [&] {
                    start.commit = driver->commit_operator ? driver->commit_operator(object_transform_property) :
                        std::string();
                    OperatorResult answered;
                    answered.done = true;
                    return answered;
                }, context_->translate);
                if (!asked) {
                    refusals_.push(std::move(asked));
                    return;
                }
                if (start.commit.empty()) {
                    left_out = true;
                    return;
                }
                start.driven = true;
                start.sent = start.transform;
                start.sent_time = drag_time_;
            }
            starts_.push_back(std::move(start));
        };
        if (!reference.empty()) {
            if (tool != ViewportTool::Select) include(reference);
            else for (const auto& object : selection.objects()) include(object);
        }
        if (starts_.size() > 1) {
            for (const auto& start : starts_) moving.insert(start.object);
            starts_.erase(std::remove_if(starts_.begin(), starts_.end(),
                [&](const DragStart& start) { return carried(start.object); }), starts_.end());
        }
        if (left_out) {
            OperatorResult refused;
            refused.reason = text("The property is animated. Edit its keys instead.");
            refusals_.push(std::move(refused));
        }
        // The values as they stood when the drag began, which give a move at another time its base, before the
        // drag's own keys change the live view. Binding a provider may throw, inside RmlUi's event dispatch.
        if (std::any_of(starts_.begin(), starts_.end(), [](const DragStart& start) { return start.driven; })) {
            auto bound = run_guarded(operators, [&] {
                drag_document_ = std::make_unique<Document>(document);
                drag_values_ = shown.bound_to(*drag_document_);
                OperatorResult made;
                made.done = true;
                return made;
            }, context_->translate);
            if (!bound) return refuse(std::move(bound));
        }
    }
    move_objects(view, offset, finished);
}

void ViewportModule::move_objects(ViewportView& view, const Vec3& offset, bool finished) {
    auto& operators = context_->operators;
    const auto& document = context_->document;
    const auto& shown = bound_view();
    const auto refuse = [&](OperatorResult refused) {
        refusals_.push(std::move(refused));
        end_drag();
        view.end_object_drag();
    };
    drag_offset_ = offset;
    const auto now = shown.time();
    // An object that disappears leaves the drag, so a new object that reuses its ID stays put.
    starts_.erase(std::remove_if(starts_.begin(), starts_.end(),
        [&](const DragStart& start) { return start.retired || !document.contains(start.object); }), starts_.end());
    struct Run {
        std::string id;
        OperatorParams params;
        // The drag's entry for the object, and the pose the run sends.
        std::size_t start = 0;
        Transform moved;
    };
    std::vector<Run> runs;
    const Vec3 moved_by{offset.x * depth_scale_, offset.y * depth_scale_, offset.z * depth_scale_};
    for (std::size_t index = 0; index < starts_.size(); ++index) {
        const auto& start = starts_[index];
        // A driven object's base at another time comes from the values the drag began with, never from the live
        // view, which holds the drag's own earlier keys and would count the offset twice.
        auto moved = start.transform;
        auto m = start.to_parent;
        if (start.driven && now != drag_time_ && drag_values_) {
            drag_values_->set_time(now);
            const auto* value = drag_values_->get(start.object, object_transform_property);
            if (const auto* transform = value ? std::get_if<Transform>(value) : nullptr) moved = *transform;
            if (const auto to_parent = drag_space(*drag_values_, start.object, drag_tool_))
                m = *to_parent;
        } else if (!start.driven && now != drag_time_) {
            // A stored transform keeps its base, but an animated parent stands elsewhere at another time, so the
            // offset goes into the parent's space as the live view shows it now.
            if (const auto to_parent = drag_space(shown, start.object, drag_tool_)) m = *to_parent;
        }
        const auto& d = moved_by;
        if (drag_tool_ == ViewportTool::Scale) {
            moved.scale.x *= 1 + d.x;
            moved.scale.y *= 1 + d.y;
            moved.scale.z *= 1 + d.z;
        } else {
            const Vec3 local{m[0] * d.x + m[1] * d.y + m[2] * d.z, m[3] * d.x + m[4] * d.y + m[5] * d.z,
                m[6] * d.x + m[7] * d.y + m[8] * d.z};
            if (drag_tool_ == ViewportTool::Rotate) viewport_detail::rotate_transform(moved, local);
            else {
                auto& at = moved.translation;
                at = {at.x + local.x, at.y + local.y, at.z + local.z};
            }
        }
        // An unchanged transform would only add an empty undo step. A stored one is compared with the document's, and
        // a driven one with the pose and time this drag last sent.
        if (start.driven) {
            if (moved == start.sent && now == start.sent_time) continue;
        } else {
            const auto* current = shown.get(start.object, object_transform_property);
            const auto* stored = current ? std::get_if<Transform>(current) : nullptr;
            if ((stored && *stored == moved) || (!current && moved == Transform{})) continue;
        }
        Run run{start.commit, {{"object", start.object}, {"transform", moved}}, index, moved};
        if (start.driven) {
            run.params.emplace("time", now);
            const auto described = operators.describe(run.id);
            const bool gestures = described && (!described->declared || std::any_of(described->parameters.begin(),
                described->parameters.end(), [](const OperatorParameter& parameter) {
                    return parameter.name == "gesture";
                }));
            if (gestures) run.params.emplace("gesture", gesture_);
        } else {
            run.params.emplace("gesture", gesture_);
        }
        runs.push_back(std::move(run));
    }
    if (!runs.empty()) {
        // All or none: a commit that the polls refuse stops the whole move.
        for (const auto& run : runs) {
            if (auto polled = operators.poll(run.id, run.params); !polled) return refuse(std::move(polled));
        }
        // Every move of one drag is a group with the drag's key, so the drag is one undo step however many objects
        // and operators it moves. The commits run inside RmlUi's event dispatch, which an exception must not cross.
        const auto described = operators.describe(runs.front().id);
        auto result = run_guarded(operators, [&] {
            const OperatorGroup group(operators, described ? described->title : runs.front().id,
                "viewport.drag:" + std::to_string(gesture_));
            OperatorResult ran;
            for (const auto& run : runs) {
                if (run.start >= starts_.size() || starts_[run.start].retired) continue;
                ran = operators.run(run.id, run.params);
                if (!ran) break;
            }
            return ran;
        }, context_->translate);
        if (!result) return refuse(std::move(result));
        // A listener may have ended the drag meanwhile.
        for (const auto& run : runs)
            if (run.start < starts_.size() && !starts_[run.start].retired) {
                starts_[run.start].sent = run.moved;
                starts_[run.start].sent_time = now;
            }
    }
    if (finished) end_drag();
}

void ViewportModule::cancel_drag(ViewportView& view, std::int64_t gesture) {
    if (&view != drag_view_ || gesture != view_gesture_) return;
    const auto key = "viewport.drag:" + std::to_string(gesture_);
    end_drag();
    // Everything the drag recorded is one step under its key, which goes without a trace when nothing came after it.
    auto& operators = context_->operators;
    auto taken = run_guarded(operators, [&] {
        operators.discard(key);
        OperatorResult done;
        done.done = true;
        return done;
    }, context_->translate);
    if (!taken) refusals_.push(std::move(taken));
    for (const auto& entry : views_) entry.view->invalidate();
}

}
