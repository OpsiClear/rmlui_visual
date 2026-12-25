#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/timeline_stylesheet.hpp>
#include <rmlui_visual/transport.hpp>

#include "check.hpp"
#ifdef RMLUI_VISUAL_TIMELINE_TEST_VIEW
#include "canvas_harness.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace rmlui_visual::timeline_test {


inline Time frame(std::int64_t number) { return Time{number * (flicks_per_second / 24)}; }

inline void check_that(bool condition, const std::string& message) { check(condition, message.c_str()); }

// The transport and key actions the module registers, in their palette order.
inline std::vector<std::string> transport_action_ids() {
    return {play_pause_action, stop_action, loop_action, next_frame_action, previous_frame_action, first_frame_action,
        last_frame_action, next_key_action, previous_key_action, key_transform_action, key_color_action};
}

// The actions the module adds to the timeline's menu beside timeline.delete.
inline std::vector<std::string> menu_action_ids() {
    return {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action,
        insert_key_here_action};
}

// Every operator the module registers, sorted as OperatorRegistry::list() sorts them.
inline std::vector<std::string> timeline_operator_ids() {
    std::vector<std::string> ids{key_property_operator, animated_transform_operator, animated_color_operator,
        add_sequence_operator, set_sequence_range_operator, set_sequence_rate_operator, add_track_operator,
        set_track_mute_operator, add_clip_operator, set_clip_range_operator, move_clips_operator, split_clip_operator,
        insert_key_operator, set_key_time_operator, move_keys_operator, set_key_value_operator,
        set_key_interpolation_operator, set_key_handles_operator, delete_timeline_items_operator};
    std::sort(ids.begin(), ids.end());
    return ids;
}

// Every object with its type, parent, children and properties, in pre-order.
using Snapshot = std::vector<std::tuple<std::string, std::string, std::string, std::vector<std::string>, Properties>>;

inline Snapshot snapshot(const Document& document) {
    Snapshot objects;
    for (const auto& id : document.preorder())
        objects.emplace_back(id, std::string(document.type(id)), std::string(document.parent(id)),
            document.children(id), document.properties(id));
    return objects;
}

struct Fixture {
    // The module's clock: seconds that a test sets, and how often the module read them.
    double now = 0;
    int clock_reads = 0;
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService context_keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, context_keys};
    Selection selection;
    ObjectTypes types;
    EvaluatedView view{document};
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;
    TimelineModule timeline{TimelineOptions{[this] {
        ++clock_reads;
        return now;
    }}};
    // When the fixture's playback started at frame 0, for play_to().
    double started = 0;

    explicit Fixture(bool lend_view = true, const Translate* translate = nullptr, Rml::Element* content = nullptr,
            const Frame* frame = nullptr) {
        context.content = content;
        context.frame = frame;
        context.types = &types;
        context.evaluated = lend_view ? &view : nullptr;
        context.translate = translate;
        context.actions = &actions;
        context.keys = &context_keys;
        actions.use_context_keys(&context_keys);
        scene.attach(context);
        timeline.attach(context);
    }
    ~Fixture() {
        timeline.detach(context);
        scene.detach(context);
    }

    // cube-1 to cube-N as roots, with no undo steps.
    void add(int count) {
        for (int i = 0; i < count; ++i) operators.run(add_object_operator);
        undo.clear();
    }
    OperatorResult key(std::string_view object, std::string_view component, Time time,
            std::string_view property = object_transform_property) {
        OperatorParams params{{"property", std::string(property)}, {"time", time}};
        if (!object.empty()) params["object"] = std::string(object);
        if (!component.empty()) params["component"] = std::string(component);
        return operators.run(key_property_operator, params);
    }
    OperatorResult commit(std::string_view object, const Transform& transform, Time time, std::int64_t gesture = 0) {
        OperatorParams params{{"object", std::string(object)}, {"transform", transform}, {"time", time}};
        if (gesture) params["gesture"] = gesture;
        return operators.run(animated_transform_operator, params);
    }
    // The transform the lent view shows at the time, leaving the view's time as it was.
    Transform shown(std::string_view object, Time time) {
        const auto before = view.time();
        view.set_time(time);
        const auto* value = view.get(object, object_transform_property);
        const auto transform = value ? std::get<Transform>(*value) : Transform{};
        view.set_time(before);
        return transform;
    }
    double shown_x(std::int64_t number) { return shown("cube-1", frame(number)).translation.x; }
    Transform stored(std::string_view property, std::string_view object = "cube-1") const {
        const auto* value = document.get(object, property);
        return value ? std::get<Transform>(*value) : Transform{};
    }
    // cube-1 with its x translation keyed at two frames, with no undo steps and the playhead at the start. The keys go
    // into the first sequence, made when there is none, whose range becomes 240 frames from frame 0, so frames count
    // from the start; a new sequence covers frames 1 to 250 (new_sequences_cover_frames_1_to_250).
    void add_cube_keyed_at(std::pair<std::int64_t, double> first, std::pair<std::int64_t, double> second) {
        add(1);
        if (!sequences()) document.apply(add_sequence(document).change);
        const auto sequence = this->first(sequence_type);
        document.apply(Change().set(sequence, start_property, Time{}).set(sequence, duration_property, frame(240)));
        Transform start;
        start.translation.x = first.second;
        check(bool(operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", start}})),
            "the cube was not moved");
        check(bool(key("cube-1", "translation.x", frame(first.first))), "the first key was refused");
        auto moved = shown("cube-1", frame(second.first));
        moved.translation.x = second.second;
        // The commit seeks the playhead to its time; Stop takes it back.
        check(bool(commit("cube-1", moved, frame(second.first))) && actions.invoke(stop_action),
            "the second key was refused");
        // New keys are Bezier with flat handles (new_keys_are_bezier_with_flat_handles); these become linear keys
        // without handles, so the values between them are exact fractions.
        Change linear;
        for (const auto& key : all(key_type)) {
            linear.set(key, interpolation_property, std::string("linear"));
            for (const char* handle : {left_time_property, right_time_property, left_value_property,
                    right_value_property})
                if (document.get(key, handle)) linear.unset(key, handle);
        }
        document.apply(linear);
        undo.clear();
    }
    std::size_t count(std::string_view type) const {
        std::size_t found = 0;
        for (const auto& id : document.preorder())
            if (document.type(id) == type) ++found;
        return found;
    }
    std::size_t key_count() const { return count(key_type); }
    std::size_t sequences() const {
        std::size_t found = 0;
        for (const auto& root : document.roots())
            if (document.type(root) == sequence_type) ++found;
        return found;
    }
    // Undoes every step and redoes them, which restores the document exactly.
    std::size_t undo_steps() {
        std::size_t steps = 0;
        while (undo.undo()) ++steps;
        for (std::size_t i = 0; i < steps; ++i) undo.redo();
        return steps;
    }
    std::vector<std::string> operator_ids() const {
        std::vector<std::string> ids;
        for (const auto& described : operators.list()) ids.push_back(described.id);
        return ids;
    }
    // The objects of the type, in pre-order.
    std::vector<std::string> all(std::string_view type) const {
        std::vector<std::string> found;
        for (const auto& id : document.preorder())
            if (document.type(id) == type) found.push_back(id);
        return found;
    }
    std::string first(std::string_view type) const {
        const auto found = all(type);
        return found.empty() ? std::string() : found.front();
    }
    std::vector<std::string> keys() const { return all(key_type); }
    // A stored number, or zero when the object or the property is missing.
    double stored_number(std::string_view id, std::string_view property) const {
        const auto* value = document.contains(id) ? document.get(id, property) : nullptr;
        return value ? std::get<double>(*value) : 0;
    }
    // A stored time, or zero when the object or the property is missing.
    Time stored_time(std::string_view id, std::string_view property) const {
        const auto* value = document.contains(id) ? document.get(id, property) : nullptr;
        return value ? std::get<Time>(*value) : Time{};
    }
    // The first key whose content time is the frame.
    std::string key_at(std::int64_t number) const {
        for (const auto& key : keys()) {
            const auto* time = document.get(key, time_property);
            if (time && std::get<Time>(*time) == Time{number * (flicks_per_second / 24)}) return key;
        }
        return {};
    }
    std::vector<double> key_values() const {
        std::vector<double> values;
        for (const auto& key : keys()) values.push_back(std::get<double>(*document.get(key, value_property)));
        return values;
    }
    // The document as a project file, which holds every object, property and child order exactly.
    std::string bytes() const { return write_project(document); }
    std::vector<std::string> placed(std::string_view surface) const {
        std::vector<std::string> ids;
        for (const auto& action : actions.actions_at(surface)) ids.push_back(action.definition.id);
        return ids;
    }
    // Plays from frame 0 when paused, then moves the clock half a frame past the frame and ticks.
    void play_to(std::int64_t number) {
        if (!timeline.transport().playing()) {
            check(timeline.transport().playhead() == Time{} && actions.invoke(play_pause_action), "play");
            started = now;
        }
        now = started + (double(number) + 0.5) / 24;
        check(timeline.tick(context) && timeline.transport().playhead() == frame(number) &&
            view.time() == frame(number), "playback did not reach the frame");
    }
};

inline std::string first_of(const Document& document, std::string_view type) {
    for (const auto& id : document.preorder())
        if (document.type(id) == type) return id;
    return {};
}

struct Keyed : Fixture {
    std::string sequence, track, clip, channel, first_key, second_key;
    explicit Keyed(const Translate* translate = nullptr) : Fixture(true, translate) {
        add_cube_keyed_at({0, 1}, {48, 5});
        sequence = first(sequence_type);
        track = first(track_type);
        clip = first(clip_type);
        channel = first(channel_type);
        for (const auto& key : keys())
            (std::get<Time>(*document.get(key, time_property)) == frame(0) ? first_key : second_key) = key;
        check(all(channel_type).size() == 1 && !first_key.empty() && !second_key.empty(), "the keyed fixture");
    }
};

inline std::vector<std::string> field_ids(const std::vector<PropertyField>& fields) {
    std::vector<std::string> ids;
    for (const auto& field : fields) ids.push_back(field.id);
    return ids;
}

inline const PropertyField& field_of(const std::vector<PropertyField>& fields, std::string_view id) {
    for (const auto& field : fields)
        if (field.id == id) return field;
    throw std::runtime_error("no field " + std::string(id));
}

inline constexpr FrameRate film{24, 1}, ntsc{24000, 1001};

inline std::tuple<ContextValue, ContextValue, ContextValue, ContextValue> published(const Fixture& f) {
    const auto get = [&](const char* key) { return f.context_keys.get(key).value_or(ContextValue(std::string("-"))); };
    return {get(timeline_playing_key), get(timeline_loop_key), get(timeline_focus_key),
        get(timeline_has_sequence_key)};
}

struct SceneDocument {
    Document document;

    SceneDocument() {
        Change change;
        for (const auto* cube : {"cube-1", "cube-2"})
            change.create(cube, cube_object_type, {{object_name_property, std::string(cube == std::string("cube-1") ?
                "Cube 1" : "Cube 2")}, {object_transform_property, Transform{}},
                {object_color_property, default_object_color}});
        change.create("seq", sequence_type, {{object_name_property, std::string("Sequence 1")},
            {frame_rate_numerator_property, std::int64_t(24)}, {frame_rate_denominator_property, std::int64_t(1)},
            {start_property, Time{}}, {duration_property, frame(240)}});
        document.apply(change);
        track("track-1", "Track 1");
    }
    void track(const std::string& id, const std::string& name, bool mute = false) {
        document.apply(Change().create_child("seq", id, track_type, {{object_name_property, name},
            {kind_property, std::string(animation_track_kind)}, {mute_property, mute}}));
    }
    void clip(const std::string& track, const std::string& id, Time start, Time duration, Time offset = {}) {
        document.apply(Change().create_child(track, id, clip_type, {{object_name_property, "Clip " + id},
            {start_property, start}, {duration_property, duration}, {offset_property, offset}}));
    }
    void channel(const std::string& clip, const std::string& id, const std::string& target,
            const std::string& property, const std::string& component) {
        document.apply(Change().create_child(clip, id, channel_type, {{target_property, Ref{target}},
            {channel_property_property, property}, {component_property, component}}));
    }
    void key(const std::string& channel, const std::string& id, Time time, double value = 0) {
        document.apply(Change().create_child(channel, id, key_type, {{time_property, time}, {value_property, value}}));
    }
};

inline const std::vector<std::pair<const char*, const CanvasLayer*>> scene_layers(const TimelineScene& scene) {
    return {{"rows", &scene.rows}, {"clips", &scene.clips}, {"clips.outside", &scene.clips_outside},
        {"keys", &scene.keys}, {"keys.outside", &scene.outside}};
}

inline const CanvasItem* find_item(const CanvasLayer& layer, std::string_view id) {
    for (const auto& item : *layer)
        if (item.id == id) return &item;
    return nullptr;
}

// The name of the layer that holds the item, or empty.
inline std::string layer_of(const TimelineScene& scene, std::string_view id) {
    std::string found;
    for (const auto& [name, layer] : scene_layers(scene))
        if (find_item(*layer, id)) found += name;
    return found;
}

inline const CanvasItem& item_in(const TimelineScene& scene, std::string_view id) {
    for (const auto& [name, layer] : scene_layers(scene))
        if (const auto* item = find_item(*layer, id)) return *item;
    throw std::runtime_error("no item " + std::string(id));
}

inline std::vector<std::string> sorted(std::vector<std::string> ids) {
    std::sort(ids.begin(), ids.end());
    return ids;
}

inline std::vector<std::string> members_of(const TimelineScene& scene, const std::string& item) {
    const auto found = scene.members.find(item);
    return found == scene.members.end() ? std::vector<std::string>{} : sorted(found->second);
}

inline std::string at(std::int64_t number) { return std::to_string(frame(number).flicks); }

inline Time stored_time(const Document& document, std::string_view id, std::string_view property) {
    return std::get<Time>(*document.get(id, property));
}

// A key's sequence time: its clip's start plus its content time minus the clip's offset.
inline Time sequence_time(const Document& document, const std::string& key) {
    const std::string clip(document.parent(document.parent(key)));
    return stored_time(document, clip, start_property) + stored_time(document, key, time_property) -
        stored_time(document, clip, offset_property);
}


#ifdef RMLUI_VISUAL_TIMELINE_TEST_VIEW

// The view's harness draws on OpenGL, or on Dawn when the test runs with --dawn.
#ifdef RMLUI_VISUAL_CANVAS_DAWN
inline GpuDevice* dawn_gpu = nullptr;
#endif

// Reuses one CanvasHarness (GLFW window, RmlUi context, font database, and timeline stylesheet) across all view tests
// in a suite executable. reset() clears the content document, focus/pointer state, theme, size, dp ratio, and log
// between cases so each test starts from a clean slate without paying window/context/font init cost on every case.
struct ViewSuite {
    std::unique_ptr<CanvasHarness> harness;
    std::string default_theme_sheet;
    int window_width = 0;
    int window_height = 0;
    int current_width = 0;
    int current_height = 0;
    float current_ratio = 1;

    ~ViewSuite() { release(); }

    void release() {
        harness.reset();
        default_theme_sheet.clear();
        window_width = window_height = 0;
        current_width = current_height = 0;
        current_ratio = 1;
    }

    CanvasHarness* reset(float ratio = 1, int width = 1000, int height = 700) {
        if (!harness || width > window_width || height > window_height) {
            release();
            window_width = std::max(width, 1084);
            window_height = std::max(height, 840);
#ifdef RMLUI_VISUAL_CANVAS_DAWN
            if (dawn_gpu)
                harness = std::make_unique<CanvasHarness>(ratio, window_width, window_height, *dawn_gpu);
            else
#endif
                harness = std::make_unique<CanvasHarness>(ratio, window_width, window_height);
            harness->add_content_sheet(timeline_stylesheet);
            default_theme_sheet = harness->workbench().theme_stylesheet();
            current_width = window_width;
            current_height = window_height;
            current_ratio = ratio;
        }
        auto& body = harness->body();
        while (auto* child = body.GetFirstChild()) body.RemoveChild(child);
        body.SetAttribute("class", "");
        auto& context = harness->context();
        if (auto* focused = context.GetFocusElement()) focused->Blur();
        context.ProcessMouseMove(-10, -10, 0);
        context.ProcessMouseButtonUp(0, 0);
        context.ProcessMouseButtonUp(1, 0);
        // Tests may mutate size, dp_ratio, or theme directly on CanvasHarness; always reset unconditionally.
        harness->set_size(width, height);
        current_width = width;
        harness->set_dp_ratio(ratio);
        current_ratio = ratio;
        current_height = height;
        harness->set_theme(BuiltinTheme::Dark2026);
        context.Update();
        harness->log.clear();
        return harness.get();
    }
};

inline ViewSuite& view_suite() {
    static ViewSuite suite;
    return suite;
}

// A content element filling the suite's content document, which module panes mount under, with the timeline's
// sheet after the theme sheet.
struct ViewHost {
    CanvasHarness* h = nullptr;
    Rml::Element* content = nullptr;

    explicit ViewHost(float ratio) : h(view_suite().reset(ratio, 1000, ratio > 1 ? 840 : 700)) {
        auto element = h->body().GetOwnerDocument()->CreateElement("div");
        content = h->body().AppendChild(std::move(element));
        for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"},
                {"left", "0px"}, {"top", "0px"}, {"width", "100%"}, {"height", "100%"}})
            content->SetProperty(name, value);
    }
    ~ViewHost() {
        if (h && content) h->body().RemoveChild(content);
        content = nullptr;
        h = nullptr;
    }
    ViewHost(const ViewHost&) = delete;
    ViewHost& operator=(const ViewHost&) = delete;
};


// The module attached with a content element and a controller presenting the panel, frame by frame.
struct ViewFixture : ViewHost, Fixture {
    // Whether the timeline's last tick asked for another frame.
    bool requested = false;

    explicit ViewFixture(float ratio = 1, const Translate* translate = nullptr)
            : ViewHost(ratio), Fixture(true, translate, content, &h->workbench_frame()) {
        settle();
    }

    // One frame, as a host draws it: the controller places the panel, the modules tick, the content draws.
    // between runs after the controller placed the panel and before the modules tick.
    void draw(const std::function<void()>& between = {}) {
        h->frame([this, &between] {
            views.present(h->workbench(), h->workbench_frame(), {});
            views.dispatch(h->workbench());
            if (between) between();
            scene.tick(context);
            requested = timeline.tick(context);
        });
    }
    // Draws until the timeline asks for no further frame.
    void settle() {
        for (int i = 0; i < 8; ++i) {
            draw();
            if (!requested) return;
        }
        check(false, "the timeline kept asking for frames");
    }
    Time frame(std::int64_t number) const { return Time{number * (flicks_per_second / 24)}; }
    Canvas& rows() {
        check(timeline.canvas() != nullptr, "the rows canvas is not shown");
        return *timeline.canvas();
    }
    Canvas& ruler() {
        check(timeline.ruler() != nullptr, "the ruler canvas is not shown");
        return *timeline.ruler();
    }
    float ratio() { return h->context().GetDensityIndependentPixelRatio(); }
    // A frame's x in the rows canvas's view.
    double x_of(std::int64_t number) {
        const auto& view = rows().view();
        return (double(number) - view.origin.x) * view.scale_x;
    }
    Rml::Element* element(const char* id) { return h->body().GetOwnerDocument()->GetElementById(id); }
    // Moves the pointer to a view point of a canvas, in the content context's pixels.
    void move_to(Canvas& canvas, CanvasPoint point, int modifiers = 0) {
        const auto offset = canvas.element()->GetAbsoluteOffset(Rml::BoxArea::Content);
        h->context().ProcessMouseMove(static_cast<int>(std::lround(offset.x + point.x * ratio())),
            static_cast<int>(std::lround(offset.y + point.y * ratio())), modifiers);
    }
    void click_at(Canvas& canvas, CanvasPoint point, int modifiers = 0) {
        move_to(canvas, point, modifiers);
        h->context().ProcessMouseButtonDown(0, modifiers);
        h->context().ProcessMouseButtonUp(0, modifiers);
        settle();
    }
    CanvasPoint centre(std::string_view item) {
        const auto bounds = rows().item_bounds(item);
        check_that(bool(bounds), "no item " + std::string(item));
        return {bounds->x + bounds->width / 2, bounds->y + bounds->height / 2};
    }
    void click_item(std::string_view item, int modifiers = 0) { click_at(rows(), centre(item), modifiers); }
    void ruler_click(std::int64_t number) { click_at(ruler(), {x_of(number), timeline_ruler_height / 2}); }
    void key_press(Rml::Input::KeyIdentifier key, int modifiers = 0) {
        h->context().ProcessKeyDown(key, modifiers);
        h->context().ProcessKeyUp(key, modifiers);
        draw();
        if (!timeline.transport().playing()) settle();
    }
    void wheel(Canvas& canvas, CanvasPoint point, float lines, int modifiers = 0) {
        move_to(canvas, point, modifiers);
        h->context().ProcessMouseWheel(Rml::Vector2f{0, lines}, modifiers);
        settle();
    }
    // The first visible element under the content that matches.
    Rml::Element* find(const std::function<bool(Rml::Element&)>& matches, Rml::Element* from = nullptr) {
        auto* element = from ? from : content;
        if (element->IsVisible(true) && matches(*element)) return element;
        for (int i = 0; i < element->GetNumChildren(); ++i)
            if (auto* found = find(matches, element->GetChild(i))) return found;
        return nullptr;
    }
    bool shows_text(const std::string& text) {
        return find([&](Rml::Element& e) { return e.GetNumChildren() <= 1 && e.GetInnerRML() == text; });
    }
    Rml::Element* button(const std::string& label) {
        return find([&](Rml::Element& e) {
            return e.GetTagName() == "button" && (e.GetAttribute<Rml::String>("aria-label", "") == label ||
                e.GetInnerRML() == label);
        });
    }
    void click_element(Rml::Element& target, int modifiers = 0) {
        const auto offset = target.GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = target.GetBox().GetSize(Rml::BoxArea::Border);
        h->context().ProcessMouseMove(static_cast<int>(offset.x + size.x / 2), static_cast<int>(offset.y + size.y / 2),
            modifiers);
        h->context().ProcessMouseButtonDown(0, modifiers);
        h->context().ProcessMouseButtonUp(0, modifiers);
        settle();
    }
    void click_text(const std::string& text) {
        auto* found = find([&](Rml::Element& e) { return e.GetNumChildren() <= 1 && e.GetInnerRML() == text; });
        check_that(found != nullptr, "no element shows " + text);
        click_element(*found);
    }
    void click_button(const std::string& label) {
        auto* found = button(label);
        check_that(found != nullptr, "no button " + label);
        click_element(*found);
    }
    std::string clip() const { return first(clip_type); }
    // cube-1 keyed at frames 0 and 48 in the first sequence (add_cube_keyed_at()), with nothing selected in the
    // timeline.
    void keyed() {
        // The sequence comes with the keys, so the frames fit its range of 240 frames from frame 0.
        add_cube_keyed_at({0, 0}, {48, 4});
        timeline.selection().clear();
        settle();
    }
    // The header label of cube-1's row: its name, or its ID without one.
    std::string cube_label() const {
        const auto* name = document.get("cube-1", object_name_property);
        return name && !std::get<std::string>(*name).empty() ? std::get<std::string>(*name) : "cube-1";
    }
    // The diamond of cube-1's transform row at a frame, on the track that holds the clip.
    std::string diamond(std::int64_t number) {
        return "keys/property/" + std::string(document.parent(clip())) + "/cube-1/transform/" +
            std::to_string(frame(number).flicks);
    }
    // The keys of cube-1 at a frame.
    std::vector<std::string> keys_at(const std::string& item) {
        std::vector<std::string> found;
        const auto flicks = item.substr(item.rfind('/') + 1);
        for (const auto& key : keys()) {
            const auto* time = document.get(key, time_property);
            if (time && std::to_string(std::get<Time>(*time).flicks) == flicks) found.push_back(key);
        }
        return found;
    }
    std::vector<std::string> selected() const {
        auto ids = timeline.selection().objects();
        std::sort(ids.begin(), ids.end());
        return ids;
    }
    void focus_rows() {
        rows().element()->Focus();
        settle();
    }
    // Presses at the first view point of the rows canvas and moves through the others, drawing a frame after each
    // move, then releases at the last one unless told not to.
    void drag_through(const std::vector<CanvasPoint>& points, int modifiers = 0, bool release = true) {
        move_to(rows(), points.front(), modifiers);
        h->context().ProcessMouseButtonDown(0, modifiers);
        for (std::size_t i = 1; i < points.size(); ++i) {
            move_to(rows(), points[i], modifiers);
            draw();
        }
        if (!release) return;
        h->context().ProcessMouseButtonUp(0, modifiers);
        settle();
    }
    // A press at the point dragged right by a number of frames, in three moves.
    void drag_by(CanvasPoint from, double frames, int modifiers = 0, bool release = true) {
        const double dx = frames * rows().view().scale_x;
        drag_through({from, {from.x + dx / 3, from.y}, {from.x + 2 * dx / 3, from.y}, {from.x + dx, from.y}},
            modifiers, release);
    }
    void drag_diamond(std::int64_t from, std::int64_t to) { drag_by(centre(diamond(from)), double(to - from)); }
    std::string cursor() {
        const auto* property = rows().element()->GetLocalProperty(Rml::PropertyId::Cursor);
        return property ? property->Get<Rml::String>() : std::string();
    }
};

inline bool near_px(double a, double b, double ratio) { return std::abs(a - b) <= 1 / ratio + 1e-6; }

inline void each_harness(const std::function<void(float)>& run) {
    run(1);
    run(2);
}

// Replaces the fixture's document with one of the given keys in one clip, 20 per cube, and one key at time_limit in
// a clip of its own, and draws it.
inline void show_keys(ViewFixture& f, int keys) {
    SceneDocument s;
    constexpr int per_channel = 20;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys / per_channel; ++c) {
        const auto cube = "c-" + std::to_string(c);
        change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
        const auto channel = cube + "-x";
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        for (int k = 0; k < per_channel; ++k)
            change.create_child(channel, channel + "-" + std::to_string(k), key_type,
                {{time_property, frame(k * 3)}, {value_property, double(k)}});
    }
    s.document.apply(change);
    // One key at the time limit, in its own clip.
    const Time second{flicks_per_second};
    s.clip("track-1", "far", Time{time_limit} - second, second);
    s.channel("far", "f", "cube-1", object_transform_property, "translation.x");
    s.key("f", "f-1", second - Time{1});
    f.document.replace(std::move(s.document));
    f.settle();
    check(f.rows().item_bounds("keys/property/track-1/c-0/transform/" + std::to_string(frame(3).flicks)) &&
        f.timeline.canvas() != nullptr, "the diamond to hit");
}

inline std::array<std::uint8_t, 4> left_border(ViewFixture& f, Rml::Element& element) {
    const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return f.h->pixel(static_cast<int>(offset.x), static_cast<int>(offset.y + size.y / 2));
}

inline bool same_rgb(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

inline bool near_rgb(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    for (int i = 0; i < 3; ++i)
        if (std::abs(int(a[i]) - int(b[i])) > 2) return false;
    return true;
}

// A color drawn with its alpha over an opaque background.
inline std::array<std::uint8_t, 4> over(const std::array<std::uint8_t, 4>& color, const std::array<std::uint8_t, 4>& below) {
    std::array<std::uint8_t, 4> out{0, 0, 0, 255};
    for (int i = 0; i < 3; ++i)
        out[i] = static_cast<std::uint8_t>(std::lround((color[i] * color[3] + below[i] * (255 - color[3])) / 255.0));
    return out;
}

// A document whose one diamond stands for the given number of keys: as many channels of cube-1's translation.x, each
// with one key at frame 10, in one clip.
inline void show_one_diamond(ViewFixture& f, int keys) {
    SceneDocument s;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys; ++c) {
        const auto channel = "ch-" + std::to_string(c);
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{"cube-1"}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        change.create_child(channel, channel + "-k", key_type, {{time_property, frame(10)}, {value_property, 1.0}});
    }
    s.document.apply(change);
    f.document.replace(std::move(s.document));
    f.settle();
}

// cube-1's x keyed in clip-1, [0, 48) with keys k1 and k2 at frames 0 and 24, and in clip-2, from the given frame to
// 100 with k3 at content frame 10, both on track-1 of "seq", replacing the fixture's document.
inline void show_two_clips(ViewFixture& f, std::int64_t second = 60) {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(48));
    s.channel("clip-1", "x1", "cube-1", object_transform_property, "translation.x");
    s.key("x1", "k1", frame(0), 0);
    s.key("x1", "k2", frame(24), 1);
    s.clip("track-1", "clip-2", frame(second), frame(100 - second));
    s.channel("clip-2", "x2", "cube-1", object_transform_property, "translation.x");
    s.key("x2", "k3", frame(10), 2);
    f.document.replace(std::move(s.document));
    f.settle();
}

// The keys of cubes c-0, c-1, ..., 20 each at frames 0, 3, ..., 57 of translation.x in clip-1, [0, 240), with the
// first `selected` of them selected, or all of them.
inline void show_selected_keys(ViewFixture& f, int keys, int selected = -1) {
    SceneDocument s;
    constexpr int per_channel = 20;
    Change change;
    change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    for (int c = 0; c < keys / per_channel; ++c) {
        const auto cube = "c-" + std::to_string(c);
        change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
        const auto channel = cube + "-x";
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        for (int k = 0; k < per_channel; ++k)
            change.create_child(channel, channel + "-" + std::to_string(k), key_type,
                {{time_property, frame(k * 3)}, {value_property, double(k)}});
    }
    s.document.apply(change);
    f.document.replace(std::move(s.document));
    auto chosen = f.keys();
    if (selected >= 0) chosen.resize(static_cast<std::size_t>(selected));
    f.timeline.selection().add_all(chosen);
    f.settle();
}

inline Rml::ElementFormControl* form_control(ViewFixture& f, const char* id) {
    return dynamic_cast<Rml::ElementFormControl*>(f.element(id));
}

// The anchor a view rectangle of the rows canvas gives, in logical coordinates.
inline Rect anchor_of(ViewFixture& f, const Rect& view) {
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const float scale = f.context.frame->framebuffer_scale, ratio = f.ratio();
    return {(offset.x + view.x * ratio) / scale, (offset.y + view.y * ratio) / scale, view.width * ratio / scale,
        view.height * ratio / scale};
}

inline bool near_rect(const Rect& a, const Rect& b) {
    return std::abs(a.x - b.x) <= 0.01f && std::abs(a.y - b.y) <= 0.01f && std::abs(a.width - b.width) <= 0.01f &&
        std::abs(a.height - b.height) <= 0.01f;
}

inline std::vector<std::string> menu_ids(const ActionRegistry& actions, const ActionContext& context) {
    std::vector<std::string> ids;
    for (const auto& target : actions.capture_actions(timeline_context_surface, context)) ids.emplace_back(target.id());
    return ids;
}

inline bool invoke_from_menu(ViewFixture& f, std::string_view id, const ActionContext& context) {
    for (const auto& target : f.actions.capture_actions(timeline_context_surface, context))
        if (target.id() == id) return f.actions.invoke(target);
    return false;
}


// Runs view cases on OpenGL, or with --dawn through DawnBackend (exiting 77 without a Vulkan adapter).
inline int run_view_cases(const char* name, int argc, char** argv, std::vector<TestCase> cases) {
    if (argc > 1 && std::string_view(argv[1]) == "--dawn") {
#ifdef RMLUI_VISUAL_CANVAS_DAWN
        std::unique_ptr<GpuDevice> gpu;
        try {
            gpu = std::make_unique<GpuDevice>();
        } catch (const GpuUnavailable& error) {
            std::cout << name << " --dawn: skipped: " << error.what() << '\n';
            return 77;
        }
        dawn_gpu = gpu.get();
        // Each case fails on a device error it raised, which Dawn reports without stopping the case, whether or not
        // the case failed otherwise; errors left from an earlier case are that case's and are dropped first.
        for (auto& view_case : cases)
            view_case.run = [run = std::move(view_case.run)] {
                dawn_gpu->take_errors();
                std::string failure;
                try {
                    run();
                } catch (const std::exception& error) {
                    failure = error.what();
                }
                const auto errors = dawn_gpu->take_errors();
                if (!errors.empty()) failure += (failure.empty() ? "" : "; ") + ("Device error: " + errors.front());
                if (!failure.empty()) throw std::runtime_error(failure);
            };
        const auto dawn_name = std::string(name) + " --dawn";
        const int result = run_cases(dawn_name.c_str(), cases);
        view_suite().release();
        dawn_gpu = nullptr;
        return result;
#else
        std::cerr << name << ": built without Dawn\n";
        return 1;
#endif
    }
    const int result = run_cases(name, cases);
    view_suite().release();
    return result;
}

#endif // RMLUI_VISUAL_TIMELINE_TEST_VIEW

} // namespace rmlui_visual::timeline_test

