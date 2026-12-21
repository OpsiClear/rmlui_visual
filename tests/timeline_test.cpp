#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/project.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/timeline_stylesheet.hpp>
#include <rmlui_visual/transport.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using namespace rmlui_visual;

Time frame(std::int64_t number) { return Time{number * (flicks_per_second / 24)}; }

void check_that(bool condition, const std::string& message) { check(condition, message.c_str()); }

// The transport and key actions the module registers, in their palette order.
std::vector<std::string> transport_action_ids() {
    return {play_pause_action, stop_action, loop_action, next_frame_action, previous_frame_action, first_frame_action,
        last_frame_action, next_key_action, previous_key_action, key_transform_action, key_color_action};
}

// The actions the module adds to the timeline's menu beside timeline.delete.
std::vector<std::string> menu_action_ids() {
    return {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action,
        insert_key_here_action};
}

// Every operator the module registers, sorted as OperatorRegistry::list() sorts them.
std::vector<std::string> timeline_operator_ids() {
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

Snapshot snapshot(const Document& document) {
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

void attach_registers_types_and_the_provider() {
    Fixture f;
    const auto* sequence = f.types.find("sequence");
    check(sequence && sequence->outliner && !sequence->spatial && !f.types.shown("key") && !f.types.spatial("key"),
        "types");
    for (const char* type : {"track", "clip", "channel", "key"}) {
        const auto* info = f.types.find(type);
        check(info && !info->outliner && !info->spatial, "a hidden type is shown or spatial");
    }
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto* driver = f.view.driver("cube-1", object_transform_property);
    check(driver && driver->commit_operator("transform") == "animation.set_transform" &&
        driver->commit_operator("color") == "animation.set_color" && driver->commit_operator("name").empty() &&
        f.view.keying()->key_operator == "animation.key_property", "provider");
    check(f.timeline.id() == timeline_module_id && f.timeline.sequence() == f.document.roots().back(),
        "the module does not name its current sequence");
    f.timeline.detach(f.context);
    check(!f.types.find("sequence") && !f.view.driver("cube-1", object_transform_property), "detach left something");
    check(f.timeline.sequence().empty(), "a detached module names a sequence");
    f.timeline.attach(f.context);
    check(f.view.driver("cube-1", object_transform_property) && f.shown_x(24) == 2, "attach again");
    bool twice = false;
    try {
        f.timeline.attach(f.context);
    } catch (const std::logic_error&) {
        twice = true;
    }
    check(twice, "a second attach was accepted");
}

void driven_commits_key_through_the_timeline() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.view.set_time(frame(24));
    f.selection.select("cube-1");
    const auto steps = f.undo_steps();
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "1", nullptr, &f.types)),
        "the driven commit was refused");
    check(f.shown_x(24) == 1 && f.shown_x(48) == 4 && f.undo_steps() == steps + 1, "not one key at frame 24");
    check(f.undo.undo_label() == "Set Transform at Time", "the step is not named after the operator");
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-y", "3", nullptr, &f.types)) &&
        f.stored(object_transform_property).translation.y == 3 && f.key_count() == 3, "y was keyed, not stored");
    check(f.undo.undo() && f.undo.undo() && f.shown_x(24) == 2, "undo");
    check(f.stored(object_transform_property).translation.y == 0 && f.key_count() == 2, "undo was not exact");
}

void a_group_of_commits_never_stops_halfway() {
    {
        Fixture f;
        f.add(2);                                          // two plain cubes, no sequence
        OperatorGroup group(f.operators, "Move", "check.drag:1");
        for (const char* cube : {"cube-1", "cube-2"})
            check(bool(f.operators.run("animation.key_property", {{"object", std::string(cube)},
                {"property", std::string("transform")}, {"time", Time{0}}})), "a run was refused");
        check(f.sequences() == 1, "each run made a sequence");
    }
    {
        // Every run is polled before any runs, as the inspector and the viewport do, and the first run does not
        // change the second's answer.
        Fixture f;
        f.add(2);
        std::vector<OperatorParams> runs;
        for (const char* cube : {"cube-1", "cube-2"})
            runs.push_back({{"object", std::string(cube)}, {"property", std::string("transform")},
                {"component", std::string("translation.x")}, {"time", frame(10)}});
        for (const auto& run : runs) check(bool(f.operators.poll(key_property_operator, run)), "a poll was refused");
        {
            OperatorGroup group(f.operators, "Key");
            for (const auto& run : runs) {
                check(bool(f.operators.poll(key_property_operator, run)), "an earlier run changed a poll");
                check(bool(f.operators.run(key_property_operator, run)), "a polled run was refused");
            }
        }
        check(f.sequences() == 1 && f.key_count() == 2 && f.undo_steps() == 1, "the keys are not one step");

        // A group of commits over both driven cubes: each commit's poll reads only its own object, value and time.
        std::vector<OperatorParams> commits;
        for (const char* cube : {"cube-1", "cube-2"}) {
            auto moved = f.shown(cube, frame(20));
            moved.translation.x = 5;
            moved.translation.z = 2;
            commits.push_back({{"object", std::string(cube)}, {"transform", moved}, {"time", frame(20)}});
        }
        for (const auto& run : commits)
            check(bool(f.operators.poll(animated_transform_operator, run)), "a commit poll was refused");
        {
            OperatorGroup group(f.operators, "Move", "check.drag:2");
            for (const auto& run : commits) check(bool(f.operators.run(animated_transform_operator, run)), "a commit");
        }
        check(f.shown("cube-1", frame(20)).translation.x == 5 && f.shown("cube-2", frame(20)).translation.x == 5 &&
            f.stored(object_transform_property, "cube-2").translation.z == 2 && f.undo_steps() == 2,
            "the commits are not one step");
    }
}

void key_property_keys_the_selection_in_one_step() {
    Fixture f;
    f.add(2);
    f.selection.replace({"cube-1", "cube-2"});
    // At frame 1, where the new sequence starts and the playhead goes.
    check(bool(f.operators.run("animation.key_property", {{"property", std::string("transform")},
        {"time", frame(1)}})) && f.sequences() == 1 && f.undo_steps() == 1, "one sequence in one step");
    check(f.key_count() == 18 && f.count(channel_type) == 18, "every component of both cubes is not keyed");
    check(f.view.state("cube-1", object_transform_property) == PropertyState::Keyed &&
        f.view.state("cube-2", object_transform_property) == PropertyState::Keyed, "the cubes are not keyed");

    // Non-spatial members are skipped, and a selection without a spatial object is refused.
    const auto sequence = f.timeline.sequence();
    f.selection.replace({sequence, "cube-1"});
    check(bool(f.key("", "translation.y", frame(5))) && f.key_count() == 19, "the sequence was not skipped");
    f.selection.replace({sequence});
    const auto refused = f.key("", "translation.y", frame(6));
    check(!refused && refused.reason == "Select an object to key.", "a selection of no object was accepted");
    f.selection.clear();
    check(f.key("", "", frame(6)).reason == "Select an object to key.", "an empty selection was accepted");

    // A refusal of any member refuses the run.
    f.selection.replace({"cube-1", "cube-2"});
    const auto beyond = f.key("", "translation.x", Time{time_limit});
    check(!beyond && beyond.reason == "A time must lie within about 74 days of zero." && f.key_count() == 19,
        "a key at time_limit was accepted");
    check(f.key("", "w", frame(1)).reason == "The component does not fit the property.", "a wrong component");
    check(f.key("", "", frame(1), "missing").reason == "The property cannot be animated.", "a missing property");
}

// The first object of the type, in pre-order.
std::string first_of(const Document& document, std::string_view type) {
    for (const auto& id : document.preorder())
        if (document.type(id) == type) return id;
    return {};
}

void key_property_keys_scene_objects_only() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto before = snapshot(f.document);
    const std::pair<const char*, const char*> items[] = {{key_type, value_property}, {clip_type, start_property},
        {sequence_type, "name"}, {track_type, mute_property}, {channel_type, component_property}};
    for (const auto& [type, property] : items) {
        const auto item = first_of(f.document, type);
        const OperatorParams params{{"object", item}, {"property", std::string(property)}, {"time", Time{0}}};
        const auto polled = f.operators.poll(key_property_operator, params);
        const auto ran = f.operators.run(key_property_operator, params);
        check(!item.empty() && !polled && polled.reason == "T:Only scene objects can be keyed." && !ran &&
            ran.reason == polled.reason && snapshot(f.document) == before, "a timeline item was keyed");
    }
    // A key's value through a component, too.
    check(f.key(first_of(f.document, key_type), "", frame(1), value_property).reason ==
        "T:Only scene objects can be keyed.", "a key's value was keyed");

    // An object of an unregistered type is keyed as before.
    Transform stored;
    stored.translation.y = 2;
    f.document.apply(Change().create("thing-1", "thing", {{object_transform_property, stored}}));
    check(bool(f.key("thing-1", "translation.y", frame(0))) && f.shown("thing-1", frame(30)).translation.y == 2 &&
        f.view.state("thing-1", object_transform_property, "translation.y") == PropertyState::Keyed,
        "an object of an unregistered type was not keyed");

}

void commit_operators_declare_what_they_read() {
    Fixture f;
    struct Declared {
        const char* name;
        ParameterType type;
        bool required;
    };
    const std::vector<std::pair<const char*, std::vector<Declared>>> expected{
        {key_property_operator, {{"object", ParameterType::String, false}, {"property", ParameterType::String, true},
            {"component", ParameterType::String, false}, {"time", ParameterType::Time, true}}},
        {animated_transform_operator, {{"object", ParameterType::String, true},
            {"transform", ParameterType::Transform, true}, {"time", ParameterType::Time, true},
            {"gesture", ParameterType::Integer, false}}},
        {animated_color_operator, {{"object", ParameterType::String, true}, {"color", ParameterType::Color, true},
            {"time", ParameterType::Time, true}}},
    };
    const std::pair<const char*, const char*> titles[] = {{key_property_operator, "Key Property"},
        {animated_transform_operator, "Set Transform at Time"}, {animated_color_operator, "Set Color at Time"}};
    for (const auto& [id, title] : titles) {
        const auto described = f.operators.describe(id);
        check(described && described->declared && described->title == title && described->category == "Animation",
            "a timeline operator is not declared with its title and category");
        const auto action = f.actions.describe(id);
        check(action && action->definition.placements.empty(), "a commit operator has a placement");
    }
    for (const auto& [id, parameters] : expected) {
        const auto described = f.operators.describe(id);
        check(described->description.size() > 1 && described->description.back() == '.',
            "a timeline operator's description is not a sentence");
        check(described->parameters.size() == parameters.size(), "a timeline operator declares other parameters");
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& parameter = described->parameters[i];
            check(parameter.name == parameters[i].name && parameter.type == parameters[i].type &&
                parameter.required == parameters[i].required && !parameter.initial && parameter.choices.empty(),
                "a timeline operator parameter has the wrong name, type or required flag");
            check(parameter.description.size() > 1 && parameter.description.back() == '.',
                "a timeline operator parameter's description is not a sentence");
        }
    }

    // Each declared parameter changes what a run does, and an undeclared one is refused.
    f.add(2);
    check(!f.operators.run(key_property_operator, {{"object", std::string("cube-1")},
        {"property", std::string("transform")}, {"time", Time{0}}, {"value", 1.0}}), "an undeclared parameter");
    check(bool(f.key("cube-1", "scale.z", frame(3))) && f.key_count() == 1 &&
        f.view.state("cube-1", object_transform_property, "scale.z") == PropertyState::Animated &&
        f.view.state("cube-1", object_transform_property, "scale.y") == PropertyState::Stored,
        "component or object was not read");
    f.view.set_time(frame(3));
    check(f.view.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed, "time was not read");
    check(bool(f.key("cube-1", "", frame(4), object_color_property)) && f.key_count() == 5, "property was not read");
    auto moved = f.stored(object_transform_property, "cube-2");
    moved.translation.x = 1;
    check(bool(f.commit("cube-2", moved, frame(1), 7)), "a commit");
    moved.translation.x = 2;
    check(bool(f.commit("cube-2", moved, frame(2), 7)) && f.undo_steps() == 3, "gesture was not read");
    check(f.undo.undo() && f.stored(object_transform_property, "cube-2").translation.x == 0, "a merged undo");
    check(bool(f.commit("cube-2", moved, frame(2), 8)) && bool(f.commit("cube-2", Transform{}, frame(2))) &&
        f.undo_steps() == 4, "commits without a shared gesture merged");
    const auto color = DocumentColor{0.25, 0.5, 0.75, 1};
    check(bool(f.operators.run(animated_color_operator, {{"object", std::string("cube-2")}, {"color", color},
        {"time", frame(9)}})), "a color commit");
    const auto* stored = f.document.get("cube-2", object_color_property);
    check(stored && std::get<DocumentColor>(*stored) == color, "color was not read");
    check(f.undo.undo_label() == "Set Color at Time", "the color step is not named after the operator");
}

void commits_key_animated_components_and_store_the_rest() {
    Fixture f;
    f.add(1);
    check(bool(f.key("cube-1", "", frame(0), object_color_property)), "the color was not keyed");
    const auto steps = f.undo_steps();
    const auto before = snapshot(f.document);
    DocumentColor color{0.5, 0.78, 0.78, 1};
    check(bool(f.operators.run(animated_color_operator, {{"object", std::string("cube-1")}, {"color", color},
        {"time", frame(30)}})), "the color commit was refused");
    f.view.set_time(frame(30));
    const auto* shown = f.view.get("cube-1", object_color_property);
    check(shown && std::get<DocumentColor>(*shown) == color && f.key_count() == 5, "the red key is missing");
    check(f.undo_steps() == steps + 1 && f.undo.undo() && snapshot(f.document) == before, "undo was not exact");

    // Without a sequence, nothing is animated, so a commit writes the stored value at any time.
    Fixture plain;
    plain.add(1);
    Transform moved;
    moved.translation = {1, 2, 3};
    check(bool(plain.commit("cube-1", moved, frame(1000))) && plain.stored(object_transform_property) == moved &&
        plain.sequences() == 0 && plain.undo_steps() == 1, "an unanimated commit was not stored");
    check(bool(plain.commit("cube-1", moved, frame(5))) && plain.undo_steps() == 1, "an equal commit added a step");
}

void commits_show_exactly_the_committed_value() {
    Fixture f;
    f.add(1);
    check(bool(f.key("cube-1", "translation.x", frame(0))) && bool(f.key("cube-1", "rotation_degrees.y", frame(0))),
        "the keys were refused");
    f.undo.clear();
    const auto before = snapshot(f.document);
    std::mt19937 random(1);
    std::uniform_int_distribution<std::int64_t> frames(-60, 400);
    std::uniform_real_distribution<double> numbers(-10, 10);
    std::uniform_int_distribution<int> pick(0, 8);
    int commits = 0;
    for (int i = 0; i < 200; ++i) {
        const auto time = frame(frames(random));
        auto value = f.shown("cube-1", time);
        double* parts[] = {&value.translation.x, &value.translation.y, &value.translation.z,
            &value.rotation_degrees.x, &value.rotation_degrees.y, &value.rotation_degrees.z, &value.scale.x,
            &value.scale.y, &value.scale.z};
        const auto changes = 1 + pick(random) % 3;
        for (int c = 0; c < changes; ++c) *parts[pick(random)] = numbers(random);
        check(bool(f.commit("cube-1", value, time)), "a commit was refused");
        ++commits;
        check(f.shown("cube-1", time) == value, "the view does not show the committed value at its time");
    }
    check(f.undo_steps() == std::size_t(commits), "a commit was not one step");
    while (f.undo.undo()) {}
    check(snapshot(f.document) == before, "undo did not restore the document exactly");
}

void commits_refuse_with_reasons() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    // An object whose transform property holds another type.
    f.document.apply(Change().create("odd-1", cube_object_type, {{object_transform_property, Vec3{}}}));
    const auto before = snapshot(f.document);
    const auto refuses = [&](const OperatorResult& result, const std::string& reason) {
        return !result && result.reason == reason && snapshot(f.document) == before;
    };
    Transform moved = f.shown("cube-1", frame(10));
    moved.translation.x = 9;
    check(refuses(f.commit("cube-9", moved, frame(10)), "T:The object does not exist."), "a missing object");
    const auto sequence = f.timeline.sequence();
    check(refuses(f.commit(sequence, moved, frame(10)), "T:The property cannot be animated."), "a missing property");
    check(refuses(f.operators.run(animated_transform_operator, {{"object", std::string("cube-1")},
        {"transform", Vec3{1, 2, 3}}, {"time", frame(10)}}), "The parameter transform has the wrong type."),
        "a wrong-typed parameter");
    check(refuses(f.commit("odd-1", moved, frame(10)), "T:The component does not fit the property."),
        "a stored value of another type");
    auto bad = moved;
    bad.scale.y = std::numeric_limits<double>::quiet_NaN();
    check(refuses(f.commit("cube-1", bad, frame(10)), "T:A value must be a finite number."), "a NaN");
    bad.scale.y = std::numeric_limits<double>::infinity();
    check(refuses(f.commit("cube-1", bad, frame(10)), "T:A value must be a finite number."), "an infinity");
    check(refuses(f.operators.run(animated_color_operator, {{"object", std::string("cube-1")},
        {"color", DocumentColor{std::nan(""), 0, 0, 1}}, {"time", frame(1)}}), "T:A value must be a finite number."),
        "a NaN color");

    // A commit that keys at time_limit is refused, one that only stores is accepted there, and beyond it nothing is.
    const Time limit{time_limit};
    auto at_limit = f.shown("cube-1", limit);
    at_limit.translation.x = 7;
    check(refuses(f.commit("cube-1", at_limit, limit), "T:A time must lie within about 74 days of zero."),
        "a key at time_limit");
    at_limit = f.shown("cube-1", limit);
    at_limit.translation.y = 7;
    check(bool(f.commit("cube-1", at_limit, limit)) && f.stored(object_transform_property).translation.y == 7,
        "a stored commit at time_limit was refused");
    f.undo.undo();
    check(refuses(f.commit("cube-1", at_limit, Time{time_limit + 1}),
        "T:A time must lie within about 74 days of zero."),
        "a stored commit beyond time_limit");
    check(refuses(f.commit("cube-1", at_limit, Time{-time_limit - 1}),
        "T:A time must lie within about 74 days of zero."), "a stored commit before -time_limit");
    check(refuses(f.key("cube-1", "translation.x", limit), "T:A time must lie within about 74 days of zero."),
        "key_property at time_limit");
    check(refuses(f.key("cube-9", "", frame(1)), "T:The object does not exist."), "key_property on a missing object");
    check(refuses(f.key("", "", frame(1)), "T:Select an object to key."), "key_property without an object");
}

void the_timeline_follows_root_sequences() {
    Fixture f;
    check(f.timeline.sequence().empty(), "a document without a sequence has a current one");
    f.add(1);
    check(bool(f.key("cube-1", "translation.x", frame(0))), "the key");
    const auto first = f.timeline.sequence();
    check(!first.empty() && f.document.type(first) == sequence_type, "the created sequence is not current");

    // A root sequence before the current one leaves it current, as do a nested and a later one.
    Change earlier;
    earlier.create("sequence-a", sequence_type, {{"name", std::string("A")}}, 0);
    f.document.apply(earlier);
    check(f.timeline.sequence() == first && f.view.driver("cube-1", object_transform_property),
        "an earlier root sequence took the current one's place");
    Change nested;
    nested.create_child("cube-1", "sequence-n", sequence_type).create("sequence-z", sequence_type);
    f.document.apply(nested);
    check(f.timeline.sequence() == first, "a nested or later sequence became current");
    // Moving the current one among the roots keeps it; moving it under an object picks the first root sequence.
    Change moved;
    moved.move(first, "", 0);
    f.document.apply(moved);
    check(f.timeline.sequence() == first, "moving the current sequence among the roots re-picked");
    Change under;
    under.move(first, "cube-1", 0);
    f.document.apply(under);
    check(f.timeline.sequence() == "sequence-a" && !f.view.driver("cube-1", object_transform_property),
        "a current sequence that left the roots stayed current");
    Change back;
    back.move(first, "", 0);
    f.document.apply(back);
    check(f.timeline.sequence() == "sequence-a", "a root sequence moved back took the current one's place");
    Change removed;
    removed.remove("sequence-a");
    f.document.apply(removed);
    check(f.timeline.sequence() == first && f.view.driver("cube-1", object_transform_property),
        "removing the current sequence did not fall back to the first root sequence");
    Change all;
    all.remove(first).remove("sequence-z");
    f.document.apply(all);
    check(f.timeline.sequence().empty(), "a sequence is current without a root sequence");
    // Without a current sequence, a new root sequence becomes current.
    f.document.apply(Change().create("sequence-d", sequence_type));
    check(f.timeline.sequence() == "sequence-d", "a root sequence did not become current when there was none");

    // A replace picks the new document's first sequence.
    Document other;
    other.apply(Change().create("sequence-b", sequence_type).create("sequence-c", sequence_type));
    f.document.replace(std::move(other));
    check(f.timeline.sequence() == "sequence-b", "a replace did not pick the first sequence");
}

void replace_serves_nothing_of_the_old_document() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto old_sequence = f.timeline.sequence();
    Document plain;
    Transform stored;
    stored.translation.x = 11;
    plain.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, stored}}));
    f.document.replace(std::move(plain));
    check(f.timeline.sequence().empty() && !f.view.driver("cube-1", object_transform_property) &&
        f.shown_x(24) == 11, "the old document's animation still drives");
    check(f.view.keying() && f.view.keying()->key_operator == key_property_operator, "the provider went");

    // A new document whose sequence has the old ID is read from scratch.
    Document keyed;
    keyed.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, Transform{}}}));
    Transform value;
    value.translation.x = 7;
    auto edit = key_property(keyed, {"cube-1", object_transform_property, {"translation.x"}, value, frame(0),
        {}, Interpolation::Linear});
    check(edit.refusal.empty(), "the fixture's key");
    keyed.apply(edit.change);
    std::string renamed;
    for (const auto& root : keyed.roots())
        if (keyed.type(root) == sequence_type) renamed = root;
    f.document.replace(std::move(keyed));
    check(f.timeline.sequence() == renamed && f.shown_x(24) == 7, "the new document's sequence does not drive");
    check(renamed == old_sequence && f.shown_x(48) == 7, "the old keys were served");
    auto moved = f.shown("cube-1", frame(10));
    moved.translation.x = 3;
    check(bool(f.commit("cube-1", moved, frame(10))) && f.shown_x(10) == 3 && f.shown_x(0) == 7,
        "a commit after the replace");
}

void attach_and_detach_leave_nothing_behind() {
    Fixture f;
    f.timeline.detach(f.context);
    const auto operators = f.operator_ids();
    const auto palette = f.placed("palette"), menu = f.placed(timeline_context_surface);
    const auto listeners = f.document.listener_count();
    for (int round = 0; round < 2; ++round) {
        const auto revision = f.types.revision();
        f.timeline.attach(f.context);
        auto added = f.operator_ids();
        added.erase(std::remove_if(added.begin(), added.end(), [&](const std::string& id) {
            return std::find(operators.begin(), operators.end(), id) != operators.end();
        }), added.end());
        check(f.types.revision() != revision && added == timeline_operator_ids() &&
            f.document.listener_count() > listeners, "attach registered nothing");
        check(f.placed("palette").size() == palette.size() + 4 + transport_action_ids().size() &&
            f.placed(timeline_context_surface).size() == menu.size() + 1 + menu_action_ids().size(),
            "attach placed other actions");
        f.timeline.selection().replace({f.document.roots().empty() ? "x" : f.document.roots().front()});
        if (round == 1) {
            // Detach while playing.
            f.add(1);
            check(bool(f.key("cube-1", "translation.x", frame(0))) && f.actions.invoke(play_pause_action), "play");
        }
        const auto reads = f.clock_reads;
        f.timeline.detach(f.context);
        check(f.operator_ids() == operators && f.document.listener_count() == listeners &&
            !f.view.remove_provider("animation") && !f.view.keying(), "detach left an operator, listener or provider");
        check(f.placed("palette") == palette && f.placed(timeline_context_surface) == menu &&
            f.timeline.selection().empty(), "detach left a placement or a selected item");
        for (const char* type : {"sequence", "track", "clip", "channel", "key"})
            check(!f.types.find(type), "detach left a type");
        for (const auto& id : transport_action_ids()) check_that(!f.actions.describe(id), id + " stayed");
        for (const auto& id : menu_action_ids()) check_that(!f.actions.describe(id), id + " stayed");
        for (const char* key : {timeline_playing_key, timeline_loop_key, timeline_focus_key, timeline_has_sequence_key})
            check_that(!f.context_keys.get(key), std::string(key) + " stayed");
        check(!f.timeline.transport().playing() && !f.timeline.tick(f.context) && f.clock_reads == reads,
            "a detached module plays or reads its clock");
    }

    // A taken type or a taken provider fails the attach, which then leaves nothing registered.
    f.types.add("clip", {"Clip", false, false});
    auto revision = f.types.revision();
    bool threw = false;
    try {
        f.timeline.attach(f.context);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw && f.types.find("clip") && !f.types.find("sequence") && !f.types.find("track") &&
        f.operator_ids() == operators && f.document.listener_count() == listeners && !f.view.keying(),
        "a failed attach left something");
    check(f.types.revision() != revision, "the failed attach did not touch the registry");
    f.types.remove("clip");
    EvaluationProvider taken;
    taken.id = "animation";
    taken.evaluate = [](const Document&, Time, OverrideSink&) {};
    f.view.add_provider(taken);
    revision = f.types.revision();
    threw = false;
    try {
        f.timeline.attach(f.context);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw && !f.types.find("sequence") && f.operator_ids() == operators &&
        f.document.listener_count() == listeners, "a failed attach left something behind the provider");
    f.view.remove_provider("animation");
    // So does a taken action, the last one the module registers.
    f.actions.add({key_color_action, "Taken", "Other"}, [] {});
    threw = false;
    try {
        f.timeline.attach(f.context);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw && !f.types.find("sequence") && f.operator_ids() == operators && !f.view.keying() &&
        f.document.listener_count() == listeners && !f.actions.describe(play_pause_action) &&
        !f.context_keys.get(timeline_playing_key), "a failed attach left something behind the actions");
    f.actions.remove(key_color_action);
    f.timeline.attach(f.context);
    check(f.view.keying() && f.operator_ids().size() == operators.size() + timeline_operator_ids().size(),
        "attach after a failure");

    // A lent view of another document is refused before anything is registered.
    f.timeline.detach(f.context);
    Document other;
    EvaluatedView foreign(other);
    f.context.evaluated = &foreign;
    threw = false;
    try {
        f.timeline.attach(f.context);
    } catch (const std::logic_error&) {
        threw = true;
    }
    check(threw && !f.types.find("sequence") && f.operator_ids() == operators && !foreign.keying(),
        "a view of another document was accepted");
    f.context.evaluated = &f.view;

    // Without a registry the scene's operators and Properties would take the timeline's objects for scene objects, so
    // the timeline refuses to attach and registers nothing.
    f.context.types = nullptr;
    std::string message;
    try {
        f.timeline.attach(f.context);
    } catch (const std::invalid_argument& error) {
        message = error.what();
    }
    check_that(message == "The timeline needs a type registry", "attach without a registry: '" + message + "'");
    check(!f.types.find("sequence") && f.operator_ids() == operators && !f.view.keying() &&
        f.document.listener_count() == listeners && !f.actions.describe(play_pause_action) &&
        !f.context_keys.get(timeline_playing_key) && f.timeline.sequence().empty() && !f.timeline.tick(f.context),
        "an attach without a registry left something");
    f.context.types = &f.types;
}

void a_fallback_view_without_a_lent_one() {
    Fixture f(false);
    check(!f.view.keying(), "the provider went to a view that was not lent");
    f.add(1);
    check(bool(f.key("cube-1", "translation.x", frame(0))), "the key");
    auto moved = f.stored(object_transform_property);
    moved.translation.x = 6;
    check(bool(f.commit("cube-1", moved, frame(24))), "the commit");
    check(f.stored(object_transform_property).translation.x == 0 && f.key_count() == 2,
        "the commit did not key through the module's own index");
    moved.translation.y = 1;
    check(bool(f.commit("cube-1", moved, frame(24))) && f.stored(object_transform_property).translation.y == 1,
        "y was not stored");
    f.timeline.detach(f.context);
    check(f.operators.describe(animated_transform_operator) == std::nullopt, "detach left an operator");
}

void asking_for_the_commit_operator_changes_nothing() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    auto moved = f.shown("cube-1", frame(12));
    moved.translation.x = 9;
    const auto document = f.document.revision();
    const auto view = f.view.revision();
    const auto* driver = f.view.driver("cube-1", object_transform_property);
    for (int i = 0; i < 100; ++i) check(driver->commit_operator("transform") == animated_transform_operator, "lookup");
    check(bool(f.operators.poll(animated_transform_operator, {{"object", std::string("cube-1")},
        {"transform", moved}, {"time", frame(12)}})), "the poll");
    check(f.document.revision() == document && f.view.revision() == view && !f.undo.can_undo(),
        "asking or polling changed something");
}

void following_costs_the_change_not_the_document() {
    // The current sequence is the last root, so a fresh pick would walk every root.
    struct Sized {
        Fixture f;
        explicit Sized(int cubes) {
            Change change;
            for (int i = 0; i < cubes; ++i)
                change.create("cube-" + std::to_string(i + 1), cube_object_type, {{"name", std::string("C")}});
            change.create("sequence-1", sequence_type);
            f.document.apply(change);
            check(f.timeline.sequence() == "sequence-1", "the fixture's sequence");
        }
    };
    static constexpr int cubes = 1000, edits = 4000;
    Sized small(cubes), large(8 * cubes);
    const auto edit = [](Sized& sized) {
        return timed([] {}, [&sized] {
            for (int i = 0; i < edits; ++i)
                sized.f.document.apply(Change().set("cube-1", "name", std::string(i % 2 ? "A" : "B")));
        });
    };
    auto fastest_small = Seconds::max();
    const auto small_edits = edit(small);
    const bool constant = constant_cost([&] {
        const auto taken = small_edits();
        fastest_small = std::min(fastest_small, taken);
        return taken;
    }, edit(large));
    check(fastest_small.count() >= 0.002, "the small run is too short to time");
    check(constant, "following the sequences costs the document");
}

// Properties commits a field to every selected driven cube through its driver's commit operator, in one group.
void properties_commits_two_driven_cubes_in_one_step() {
    Fixture f;
    f.add(2);
    f.selection.replace({"cube-1", "cube-2"});
    check(bool(f.key("", "translation.x", frame(0))), "the keys");
    f.undo.clear();
    const auto before = snapshot(f.document);
    f.view.set_time(frame(12));
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "5", nullptr, &f.types)),
        "the multi-edit was refused");
    check(f.undo_steps() == 1 && f.undo.undo_label() == "Set Transform at Time", "the multi-edit is not one step");
    check(f.key_count() == 4 && f.shown("cube-1", frame(12)).translation.x == 5 &&
        f.shown("cube-2", frame(12)).translation.x == 5 && f.shown("cube-1", frame(0)).translation.x == 0 &&
        f.shown("cube-2", frame(0)).translation.x == 0, "each cube was not keyed exactly once at its time");
    check(f.stored(object_transform_property, "cube-1") == Transform{} &&
        f.stored(object_transform_property, "cube-2") == Transform{}, "a driven commit wrote a stored value");
    check(f.undo.undo() && snapshot(f.document) == before, "undo was not exact");
}

// A viewport drag over a driven and an undriven cube sends each move as a group with the drag's key: the undriven cube
// through object.set_transform, the driven one through its commit operator at the time the drag began.
void a_drag_over_driven_and_undriven_cubes_is_one_step() {
    Fixture f;
    f.add(2);
    check(bool(f.key("cube-1", "translation.x", frame(0))), "the key");
    f.undo.clear();
    const auto before = snapshot(f.document);
    constexpr std::int64_t gesture = 3;
    for (double x : {1.0, 2.0, 3.0}) {
        Transform moved;
        moved.translation.x = x;
        const std::vector<std::pair<const char*, OperatorParams>> runs{
            {animated_transform_operator, {{"object", std::string("cube-1")}, {"transform", moved},
                {"time", frame(24)}, {"gesture", gesture}}},
            {set_transform_operator, {{"object", std::string("cube-2")}, {"transform", moved}, {"gesture", gesture}}}};
        for (const auto& [id, params] : runs) check(bool(f.operators.poll(id, params)), "a move's poll was refused");
        OperatorGroup group(f.operators, "Set Transform at Time", "viewport.drag:3");
        for (const auto& [id, params] : runs) check(bool(f.operators.run(id, params)), "a move was refused");
    }
    check(f.undo_steps() == 1, "the drag is not one step");
    check(f.shown("cube-1", frame(24)).translation.x == 3 && f.shown("cube-1", frame(0)).translation.x == 0 &&
        f.key_count() == 2 && f.stored(object_transform_property, "cube-2").translation.x == 3,
        "the drag did not key the driven cube and store the undriven one");
    check(f.undo.undo() && snapshot(f.document) == before, "undo was not exact");
}

// A Properties multi-edit or a viewport drag commits every selected driven cube in one group, and the cubes' channels
// share one clip, so each run must cost its own channel, not the clip.
void a_group_of_commits_over_one_clip_costs_its_runs() {
    struct Sized {
        Fixture f;
        int cubes = 0, round = 0;
        explicit Sized(int count) : cubes(count) {
            f.add(cubes);
            std::vector<std::string> all;
            for (int i = 0; i < cubes; ++i) all.push_back("cube-" + std::to_string(i + 1));
            f.selection.replace(all);
            check(bool(f.key("", "", frame(0))) && f.count(clip_type) == 1 &&
                f.count(channel_type) == std::size_t(9 * cubes), "the cubes' channels do not share one clip");
            f.selection.clear();
            f.undo.clear();
        }
        // Every run is polled before the group runs them, as the inspector does.
        Seconds group() {
            if (f.undo.can_undo()) f.undo.undo();
            Transform moved;
            moved.translation.x = ++round;
            std::vector<OperatorParams> runs;
            for (int i = 0; i < cubes; ++i)
                runs.push_back({{"object", "cube-" + std::to_string(i + 1)}, {"transform", moved},
                    {"time", frame(10)}});
            const auto start = std::chrono::steady_clock::now();
            for (const auto& run : runs) check(bool(f.operators.poll(animated_transform_operator, run)), "a poll");
            {
                OperatorGroup steps(f.operators, "Move");
                for (const auto& run : runs) check(bool(f.operators.run(animated_transform_operator, run)), "a run");
            }
            const Seconds taken(std::chrono::steady_clock::now() - start);
            check(f.key_count() == std::size_t(10 * cubes), "a run did not key its cube");
            return taken;
        }
    };
    constexpr int cubes = 40;
    Sized small(cubes), large(8 * cubes);
    auto fastest_small = Seconds::max();
    const auto ratio = cost_ratio([&] {
        const auto taken = small.group();
        fastest_small = std::min(fastest_small, taken);
        return taken;
    }, [&] { return large.group(); }, linear_runs);
    check(fastest_small.count() >= 0.002, "the small run is too short to time");
    check(ratio < linear_bound, "a group of commits over one clip grows faster than its runs");
}


// cube-1's x keyed 1 at frame 0 and 5 at frame 48 in one channel, so the index shows 3 at frame 24; the stored x is 1.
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

void every_timeline_operator_is_one_undoable_step() {
    struct Case {
        const char* id;
        const char* title;
        std::function<OperatorParams(const Keyed&)> params;
        // What the index shows after the run, read through the lent view.
        std::function<bool(Keyed&)> shows;
        std::function<void(Keyed&)> prepare;
    };
    const std::vector<Case> cases{
        {add_sequence_operator, "Add Sequence", [](const Keyed&) { return OperatorParams(); },
            [](Keyed& f) { return f.sequences() == 2 && f.timeline.sequence() == f.sequence && f.shown_x(24) == 3; }},
        {set_sequence_range_operator, "Set Sequence Range", [](const Keyed&) {
                return OperatorParams{{"start", frame(-12)}, {"duration", frame(100)}};
            },
            [](Keyed& f) {
                return f.stored_time(f.sequence, start_property) == frame(-12) &&
                    f.stored_time(f.sequence, duration_property) == frame(100) && f.shown_x(24) == 3;
            }},
        {set_sequence_rate_operator, "Set Frame Rate", [](const Keyed&) {
                return OperatorParams{{"numerator", std::int64_t(25)}, {"denominator", std::int64_t(1)}};
            },
            [](Keyed& f) {
                return std::get<std::int64_t>(*f.document.get(f.sequence, frame_rate_numerator_property)) == 25 &&
                    f.shown_x(24) == 3;
            }},
        {add_track_operator, "Add Track", [](const Keyed& f) { return OperatorParams{{"sequence", f.sequence}}; },
            [](Keyed& f) {
                return f.count(track_type) == 2 && f.document.children(f.sequence).back() != f.track &&
                    f.shown_x(24) == 3;
            }},
        {set_track_mute_operator, "Mute Track", [](const Keyed& f) {
                return OperatorParams{{"track", f.track}, {"mute", true}};
            },
            [](Keyed& f) { return f.shown_x(24) == 1 && f.shown_x(48) == 1; }},
        {add_clip_operator, "Add Clip", [](const Keyed& f) {
                return OperatorParams{{"track", f.track}, {"start", frame(300)}, {"duration", frame(10)}};
            },
            [](Keyed& f) { return f.count(clip_type) == 2 && f.shown_x(305) == 1 && f.shown_x(24) == 3; }},
        {set_clip_range_operator, "Set Clip Range", [](const Keyed& f) {
                return OperatorParams{{"clip", f.clip}, {"start", frame(24)}, {"duration", frame(240)}};
            },
            [](Keyed& f) { return f.shown_x(12) == 1 && f.shown_x(48) == 3 && f.shown_x(72) == 5; }},
        {move_clips_operator, "Move Clips", [](const Keyed& f) {
                return OperatorParams{{"clip", f.clip}, {"delta", frame(24)}};
            },
            [](Keyed& f) { return f.shown_x(12) == 1 && f.shown_x(48) == 3 && f.shown_x(72) == 5; }},
        {split_clip_operator, "Split Clip", [](const Keyed& f) {
                return OperatorParams{{"clip", f.clip}, {"time", frame(24)}};
            },
            [](Keyed& f) {
                return f.count(clip_type) == 2 && f.shown_x(12) == 2 && f.shown_x(24) == 3 && f.shown_x(36) == 4 &&
                    f.shown_x(48) == 5;
            }},
        {insert_key_operator, "Insert Key", [](const Keyed& f) {
                return OperatorParams{{"channel", f.channel}, {"time", frame(24)}, {"value", 9.0}};
            },
            // A Bezier key by default: the linear first key reaches it straight, and its own segment eases into the
            // last key, whose zero left handle it filled: 7 at the middle, past the linear 8 a quarter of the way.
            [](Keyed& f) {
                return f.key_count() == 3 && f.shown_x(12) == 5 && f.shown_x(24) == 9 && f.shown_x(36) == 7 &&
                    f.shown_x(30) > 8 && f.shown_x(30) < 9;
            }},
        {set_key_time_operator, "Set Key Time", [](const Keyed& f) {
                return OperatorParams{{"key", f.second_key}, {"time", frame(24)}};
            },
            [](Keyed& f) { return f.shown_x(12) == 3 && f.shown_x(24) == 5; }},
        {move_keys_operator, "Move Keys", [](const Keyed& f) {
                return OperatorParams{{"key", f.second_key}, {"delta", Time{-frame(24).flicks}}};
            },
            [](Keyed& f) { return f.shown_x(12) == 3 && f.shown_x(24) == 5; }},
        {set_key_value_operator, "Set Key Value", [](const Keyed& f) {
                return OperatorParams{{"key", f.second_key}, {"value", 9.0}};
            },
            [](Keyed& f) { return f.shown_x(24) == 5 && f.shown_x(48) == 9; }},
        {set_key_interpolation_operator, "Set Interpolation", [](const Keyed& f) {
                return OperatorParams{{"key", f.first_key}, {"interpolation", std::string("constant")}};
            },
            [](Keyed& f) { return f.shown_x(24) == 1 && f.shown_x(47) == 1 && f.shown_x(48) == 5; }},
        // Bezier keys with flat third handles show 3 at the middle; a right handle pulled up lifts it.
        {set_key_handles_operator, "Set Key Handles", [](const Keyed& f) {
                return OperatorParams{{"key", f.first_key}, {"left_time", Time{}}, {"right_time", frame(16)},
                    {"left_value", 0.0}, {"right_value", 4.0}};
            },
            [](Keyed& f) { return f.shown_x(24) > 3 && f.shown_x(24) < 5 && f.shown_x(48) == 5; },
            [](Keyed& f) {
                f.document.apply(set_key_interpolation(f.document, {f.first_key}, Interpolation::Bezier).change);
                check(f.shown_x(24) == 3, "flat handles do not show 3 at the middle");
            }},
        {delete_timeline_items_operator, "Delete Timeline Items", [](const Keyed& f) {
                return OperatorParams{{"item", f.second_key}};
            },
            [](Keyed& f) { return f.key_count() == 1 && f.shown_x(48) == 1 && f.shown_x(0) == 1; }},
    };
    std::vector<std::string> covered{key_property_operator, animated_transform_operator, animated_color_operator};
    for (const auto& run : cases) {
        Keyed f;
        if (run.prepare) {
            run.prepare(f);
            f.undo.clear();
        }
        const auto before = f.bytes();
        const auto result = f.operators.run(run.id, run.params(f));
        check_that(bool(result), std::string(run.id) + " was refused: " + result.reason);
        check_that(f.undo_steps() == 1 && f.undo.undo_label() == run.title,
            std::string(run.id) + " is not one step with its title");
        check_that(run.shows(f), std::string(run.id) + " does not show its effect");
        const auto after = f.bytes();
        check_that(after != before, std::string(run.id) + " changed nothing");
        check_that(f.undo.undo() && f.bytes() == before, std::string(run.id) + " did not undo exactly");
        check_that(f.undo.redo() && f.bytes() == after && run.shows(f),
            std::string(run.id) + " did not redo exactly");
        covered.push_back(run.id);
    }
    std::sort(covered.begin(), covered.end());
    check(covered == timeline_operator_ids(), "an operator has no case");
}

void operators_act_on_the_timeline_selection() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.timeline.selection().replace(f.keys());
    check(bool(f.operators.run("key.set_value", {{"value", 7.0}})) && f.key_values() == std::vector<double>{7, 7},
        "set_value on the selection");
    f.timeline.selection().clear();
    check(f.operators.run("key.set_value", {{"value", 1.0}}).reason == "Select a key.", "empty selection");
    ActionContext item;
    item.item = f.keys()[0];
    check(bool(f.operators.run("key.set_value", {{"value", 2.0}}, item)) && f.key_values()[1] == 7, "context item");
    check(f.key_values()[0] == 2, "the context item was not set");

    // Each operator takes the members of its own type; a selected context item leaves the selection in charge.
    const auto clip = f.first(clip_type), track = f.first(track_type);
    f.timeline.selection().replace({clip, f.keys()[1], track});
    check(bool(f.operators.run(set_key_value_operator, {{"value", 3.0}}, item)) &&
        f.key_values() == std::vector<double>{3, 7}, "an unselected context item did not act alone");
    item.item = f.keys()[1];
    check(bool(f.operators.run(set_key_value_operator, {{"value", 5.0}}, item)) &&
        f.key_values() == std::vector<double>{3, 5}, "a selected context item did not leave the selection in charge");
    check(bool(f.operators.run(move_clips_operator, {{"delta", frame(10)}})) &&
        f.stored(object_transform_property).translation.x == 0 && f.shown_x(10) == 3 && f.shown_x(58) == 5,
        "Move Clips did not take the selected clip");
    check(bool(f.operators.run(set_track_mute_operator, {{"mute", true}})) && f.shown_x(58) == 0,
        "Mute Track did not take the selected track");
    f.timeline.selection().replace({clip});
    check(f.operators.run(set_track_mute_operator, {{"mute", false}}).reason == "Select a track." &&
        f.operators.run(set_key_time_operator, {{"time", frame(1)}}).reason == "Select a key." &&
        f.operators.run(split_clip_operator, {{"time", frame(5)}}).reason ==
            "The time must lie inside the clip.", "an operator took a member of another type");
    f.timeline.selection().replace(f.keys());
    check(f.operators.run(split_clip_operator, {{"time", frame(20)}}).reason == "Select a clip.", "keys alone");

    // The scene's selection is never read by a timeline operator.
    f.timeline.selection().clear();
    f.selection.replace({f.keys().front(), clip});
    check(f.operators.run(delete_timeline_items_operator).reason == "Select a key, clip or track.",
        "Delete read the object selection");
}

void set_key_time_keeps_the_keys_of_a_channel_apart() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Keyed f(&translate);
    const auto before = f.bytes();
    // By the drop rule only one of two keys of a channel at one time would survive, so the run is refused.
    f.timeline.selection().replace({f.first_key, f.second_key});
    const auto apart = "T:Two keys of one channel cannot move to one time.";
    const OperatorParams params{{"time", frame(24)}};
    const auto polled = f.operators.poll(set_key_time_operator, params);
    const auto ran = f.operators.run(set_key_time_operator, params);
    check(!polled && polled.reason == apart && !ran && ran.reason == apart, "two keys of one channel were aligned");
    check(f.bytes() == before && !f.undo.can_undo() && f.key_count() == 2, "a refused run changed the document");
    // The same run on one key, or on keys of different channels, is accepted.
    check(bool(f.operators.run(set_key_time_operator, {{"key", f.second_key}, {"time", frame(24)}})), "one key");
    f.undo.undo();
    check(bool(f.key("cube-1", "translation.y", frame(10))) && f.count(channel_type) == 2, "the y key");
    std::string y_key;
    for (const auto& key : f.keys())
        if (key != f.first_key && key != f.second_key) y_key = key;
    f.timeline.selection().replace({f.first_key, y_key});
    check(bool(f.operators.run(set_key_time_operator, {{"time", frame(5)}})) &&
        f.stored_time(f.first_key, time_property) == frame(5) && f.stored_time(y_key, time_property) == frame(5) &&
        f.key_count() == 3, "keys of different channels did not align");
}

std::vector<std::string> field_ids(const std::vector<PropertyField>& fields) {
    std::vector<std::string> ids;
    for (const auto& field : fields) ids.push_back(field.id);
    return ids;
}

const PropertyField& field_of(const std::vector<PropertyField>& fields, std::string_view id) {
    for (const auto& field : fields)
        if (field.id == id) return field;
    throw std::runtime_error("no field " + std::string(id));
}

void key_fields_show_and_commit() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto key = f.key_at(48);
    const auto fields = key_fields(f.document, key);
    check(fields.size() == 3 && fields[0].kind == PropertyKind::Time && fields[0].draft == "48" &&
        fields[0].frame_rate.numerator == 24, "fields");
    check(field_ids(fields) == std::vector<std::string>{"timeline-key-time", "timeline-key-value",
        "timeline-key-interpolation"} && fields[1].kind == PropertyKind::Real && fields[1].draft == "4" &&
        fields[2].kind == PropertyKind::Choice && fields[2].draft == "linear", "the fields' kinds and drafts");
    std::vector<std::string> choices;
    for (const auto& choice : fields[2].choices) choices.push_back(choice.value + "=" + choice.label);
    check(choices == std::vector<std::string>{"constant=Constant", "linear=Linear", "bezier=Bezier"}, "the choices");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "36")) && f.shown_x(36) == 4,
        "time");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-interpolation", "bezier")) &&
        key_fields(f.document, key).size() == 7, "bezier adds the handles");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-value", "x").reason == "Enter a finite number.",
        "draft");
    check(property_flicks_per_second == flicks_per_second, "the panel's flicks differ");
    // The flat handles a third of the segment before the key, mirrored after it, in frames relative to the key.
    auto bezier = key_fields(f.document, key);
    check(field_ids(bezier) == std::vector<std::string>{"timeline-key-time", "timeline-key-value",
        "timeline-key-interpolation", "timeline-key-left-time", "timeline-key-left-value", "timeline-key-right-time",
        "timeline-key-right-value"}, "the handle fields' order");
    check(field_of(bezier, "timeline-key-left-time").draft == "-12" &&
        field_of(bezier, "timeline-key-right-time").draft == "12" &&
        field_of(bezier, "timeline-key-left-value").draft == "0" &&
        field_of(bezier, "timeline-key-left-time").kind == PropertyKind::Time &&
        field_of(bezier, "timeline-key-right-value").kind == PropertyKind::Real, "the handle fields");
    // One handle number changes; the other three stay as stored.
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-right-value", "2")) &&
        bool(commit_key_field(f.operators, f.document, key, "timeline-key-left-time", "-6")), "the handles");
    check(f.stored_time(key, left_time_property) == Time{} - frame(6) &&
        f.stored_time(key, right_time_property) == frame(12) &&
        f.stored_number(key, right_value_property) == 2 && f.stored_number(key, left_value_property) == 0,
        "a handle commit changed another number");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-value", "5")) && f.shown_x(36) == 5,
        "value");
    // Leaving Bezier keeps the handles, which come back with it.
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-interpolation", "linear")) &&
        key_fields(f.document, key).size() == 3 &&
        bool(commit_key_field(f.operators, f.document, key, "timeline-key-interpolation", "bezier")) &&
        field_of(key_fields(f.document, key), "timeline-key-left-time").draft == "-6", "the handles were lost");
    check(f.undo_steps() == 7, "a commit is not one undo step");
    // Refusals: the field's message as a sentence, a missing key or field, and the operator's own reasons.
    check(commit_key_field(f.operators, f.document, "cube-1", "timeline-key-value", "1").reason ==
        "The key does not exist." && commit_key_field(f.operators, f.document, "nothing", "timeline-key-value",
        "1").reason == "The key does not exist.", "a key that does not exist");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-speed", "1").reason ==
        "The field does not exist.", "a field that does not exist");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-interpolation", "cubic").reason ==
        "Choose an available value.", "an unknown interpolation");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-time", "200000000").reason ==
        "A time must lie within about 74 days of zero.", "a time beyond the limit");
    check(f.undo_steps() == 7, "a refused commit changed the document");
    // A time dropped onto another key of the channel replaces it in one step, and the moved key stays.
    const auto first = f.key_at(0);
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "0")) && f.key_count() == 1 &&
        f.document.contains(key) && !f.document.contains(first) && f.undo_steps() == 8, "a drop onto a key");
    check(f.undo.undo() && f.key_count() == 2 && f.document.contains(first), "undo");
}

void a_strip_time_stays_inside_the_clip() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {24, 4});
    const auto clip = f.first(clip_type), key = f.key_at(24);
    check(bool(f.operators.run(set_clip_range_operator, {{"clip", clip}, {"start", Time{}},
        {"duration", frame(48)}})), "the clip's range");
    f.undo.clear();
    // A typed number never becomes another number: a time outside the clip's window is refused, not clamped.
    const auto before = f.bytes();
    const auto refused = commit_key_field(f.operators, f.document, key, "timeline-key-time", "60");
    check(!refused && refused.reason == "The time must lie inside the key's clip." && f.bytes() == before &&
        !f.undo.can_undo(), "a time after the clip");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-time", "48", &translate).reason ==
        "T:The time must lie inside the key's clip." && f.bytes() == before, "the clip's end");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-time", "-1").reason ==
        "The time must lie inside the key's clip." && f.bytes() == before, "a time before the clip");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "47")) &&
        f.stored_time(key, time_property) == frame(47), "the clip's last frame");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "0")) &&
        f.stored_time(key, time_property) == Time{} && f.key_count() == 1, "the clip's first frame");
    // The operator keeps its own rule: it moves a key wherever the builder allows.
    check(bool(f.operators.run(set_key_time_operator, {{"key", key}, {"time", frame(60)}})) &&
        f.stored_time(key, time_property) == frame(60), "key.set_time took the strip's rule");
}

void key_captions_name_the_component() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f;
    f.add(1);
    check(bool(f.key("cube-1", "translation.x", frame(0))) && bool(f.key("cube-1", "rotation_degrees.z", frame(0))) &&
        bool(f.key("cube-1", "", frame(0), object_color_property)), "the keys");
    const auto name = std::get<std::string>(*f.document.get("cube-1", object_name_property));
    std::vector<std::string> captions, translated;
    for (const auto& key : f.keys()) {
        captions.push_back(key_caption(f.document, key));
        translated.push_back(key_caption(f.document, key, &translate));
    }
    std::sort(captions.begin(), captions.end());
    for (const auto& expected : {name + " · Transform · Location X", name + " · Transform · Rotation Z",
            name + " · Color · Red", name + " · Color · Alpha"})
        check_that(std::binary_search(captions.begin(), captions.end(), expected), "no caption " + expected);
    check(std::find(translated.begin(), translated.end(), name + " · T:Transform · T:Location X") !=
        translated.end() && std::find(translated.begin(), translated.end(), name + " · T:Color · T:Green") !=
        translated.end(), "the caption's parts are not translated");
    check(key_caption(f.document, "cube-1").empty() && key_caption(f.document, "nothing").empty(),
        "a caption for something that is not a key");
}

void key_fields_read_sequence_time() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto key = f.key_at(48), clip = f.first(clip_type);
    const auto duration = f.stored_time(clip, duration_property);
    // The clip starts at frame 10 and its content at frame 4: content frame 48 shows at frame 54.
    check(bool(f.operators.run(set_clip_range_operator, {{"clip", clip}, {"start", frame(10)}, {"duration", duration},
        {"offset", frame(4)}})), "the clip's range");
    auto fields = key_fields(f.document, key, &translate);
    check(fields.size() == 3 && fields[0].draft == "54" && fields[0].label == "T:Time" &&
        fields[1].label == "T:Value" && fields[2].label == "T:Interpolation" && fields[2].choices[0].label ==
        "T:Constant", "a key's sequence time or the translated labels");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "60", &translate)) &&
        f.stored_time(key, time_property) == frame(54), "a typed sequence time");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-value", "x", &translate).reason ==
        "T:Enter a finite number.", "the field's sentence is translated");
    // A typed frame lands in its frame: at 11 fps, which only a hand-edited file holds, a frame is no whole number of
    // flicks.
    f.document.apply(Change().set(f.first(sequence_type), frame_rate_numerator_property, std::int64_t(11))
        .set(f.first(sequence_type), frame_rate_denominator_property, std::int64_t(1)));
    fields = key_fields(f.document, key);
    check(fields[0].frame_rate.numerator == 11 && fields[0].frame_rate.denominator == 1, "the field's rate");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "100")), "a frame at 11 fps");
    const auto sequence = f.stored_time(clip, start_property) + f.stored_time(key, time_property) -
        f.stored_time(clip, offset_property);
    check(frame_floor(sequence, {11, 1}) == 100 && key_fields(f.document, key)[0].draft == "100",
        "the typed frame did not land in its frame");
    // A key whose clip has no valid range, and other objects, have no fields.
    check(key_fields(f.document, clip).empty() && key_fields(f.document, "cube-1").empty() &&
        key_fields(f.document, "nothing").empty(), "fields for something that is not a key");
}

void interpolation_actions_check_the_current_one() {
    Keyed f;
    ActionContext menu;
    menu.view = timeline_view;
    menu.item = f.second_key;
    const auto checked = [&] {
        std::string out;
        for (const char* id : {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action})
            out += f.actions.status(id, menu).checked ? '1' : '0';
        return out;
    };
    // The context item alone, while the selection does not hold it.
    check_that(checked() == "010", "a linear key: " + checked());
    check(bool(f.operators.run(set_key_interpolation_operator, {{"key", f.second_key},
        {"interpolation", std::string("bezier")}})), "bezier");
    check_that(checked() == "001", "a bezier key: " + checked());
    // The selection, when it holds the item: mixed interpolations check none.
    f.timeline.selection().replace({f.first_key, f.second_key});
    check_that(checked() == "000", "mixed keys: " + checked());
    check(bool(f.operators.run(set_key_interpolation_operator, {{"key", f.first_key},
        {"interpolation", std::string("bezier")}})), "bezier again");
    check_that(checked() == "001", "two bezier keys: " + checked());
    // Without keys to act on nothing is checked.
    menu.item = f.clip;
    f.timeline.selection().clear();
    check_that(checked() == "000", "no keys: " + checked());
}

void a_context_item_of_another_type_selects_nothing() {
    Keyed f;
    // The selection holds a key, but an unselected context item of another type stands for nothing of the operator's
    // type, and the selection does not stand in for it.
    f.timeline.selection().replace({f.first_key, f.second_key});
    const auto values = f.key_values();
    ActionContext item;
    item.item = f.clip;
    check(f.operators.run(set_key_value_operator, {{"value", 2.0}}, item).reason == "Select a key." &&
        f.key_values() == values, "a clip as context item fell back to the selected keys");
    check(f.actions.status(set_key_value_operator, item).disabled_reason == "Select a key.", "the status");
    f.timeline.selection().replace({f.clip, f.track});
    item.item = f.second_key;
    check(f.operators.run(set_clip_range_operator, {{"start", Time{}}, {"duration", frame(1)}}, item).reason ==
        "Select a clip." && f.operators.run(set_track_mute_operator, {{"mute", true}}, item).reason ==
        "Select a track.", "a key as context item");
    for (const char* other : {"cube-1", "missing"}) {
        item.item = other;
        check_that(f.operators.run(delete_timeline_items_operator, {}, item).reason ==
            "Select a key, clip or track." && f.operators.run(set_key_value_operator, {{"value", 2.0}}, item).reason ==
            "Select a key.", std::string(other) + " as context item did not select nothing");
    }
    check(f.key_values() == values && !f.undo.can_undo(), "a refused run changed the document");
}

void delete_carries_selected_descendants() {
    Keyed f;
    const auto before = f.bytes();
    f.timeline.selection().replace({f.first_key, f.clip, f.second_key});
    check(bool(f.operators.run(delete_timeline_items_operator)), "Delete was refused");
    check(f.count(clip_type) == 0 && f.count(channel_type) == 0 && f.key_count() == 0 && f.count(track_type) == 1 &&
        f.undo_steps() == 1 && f.shown_x(24) == 1, "the clip was not removed once with its keys");
    check(f.undo.undo() && f.bytes() == before, "undo was not exact");

    // A channel left without keys goes, and its clip stays; an unselected context item acts alone.
    f.timeline.selection().replace({f.first_key, f.second_key});
    check(bool(f.operators.run(delete_timeline_items_operator)) && f.count(channel_type) == 0 &&
        f.count(clip_type) == 1 && f.undo_steps() == 1, "a channel without keys stayed");
    f.undo.undo();
    ActionContext item;
    item.item = f.track;
    check(bool(f.operators.run(delete_timeline_items_operator, {}, item)) && f.count(track_type) == 0 &&
        f.key_count() == 0 && f.sequences() == 1, "the context item did not act alone");
    f.undo.undo();
    check(f.bytes() == before, "undo was not exact");
}

void the_selection_prunes_and_clears_on_replace() {
    Keyed f;
    auto& selection = f.timeline.selection();
    selection.replace({f.first_key, f.second_key, f.clip});
    auto revision = selection.revision();
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", f.second_key}})), "Delete");
    check(selection.objects() == std::vector<std::string>{f.first_key, f.clip} && selection.revision() != revision,
        "a deleted key stayed selected");
    // A change that removes nothing leaves the selection, and its revision, alone.
    revision = selection.revision();
    check(bool(f.operators.run(set_key_value_operator, {{"value", 2.0}})) && selection.revision() == revision,
        "a value change touched the selection");
    // Undo brings the key back but not its selection, as a view would show it.
    check(f.undo.undo() && f.undo.undo() && f.key_count() == 2 && selection.size() == 2, "undo reselected");
    // The scene's Delete takes the cube with its channel, and so its keys leave the timeline selection.
    selection.replace({f.first_key, f.second_key, f.track});
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})) &&
        selection.objects() == std::vector<std::string>{f.track}, "a key removed with its target stayed selected");
    f.document.replace(Document());
    check(selection.empty(), "a replace left the selection");
    // A replace by a document that holds the same IDs still clears it.
    Keyed g;
    g.timeline.selection().replace({g.first_key, g.clip});
    g.document.replace(Document(g.document));
    check(g.timeline.selection().empty(), "a replace with the same IDs kept the selection");
}

void selections_stay_apart() {
    Keyed f;
    f.selection.replace({"cube-1"});
    f.timeline.selection().replace({f.first_key});
    const auto objects = f.selection.revision(), items = f.timeline.selection().revision();
    for (const auto& [id, params] : std::vector<std::pair<const char*, OperatorParams>>{
             {set_key_value_operator, {{"value", 2.0}}}, {move_keys_operator, {{"delta", frame(1)}}},
             {add_track_operator, {{"sequence", f.sequence}}}, {set_track_mute_operator, {{"track", f.track},
                 {"mute", true}}}, {add_sequence_operator, {}}})
        check_that(bool(f.operators.run(id, params)), std::string(id) + " was refused");
    check(f.selection.revision() == objects && f.selection.objects() == std::vector<std::string>{"cube-1"},
        "a timeline operator changed the object selection");
    check(f.timeline.selection().revision() == items, "a timeline operator selected what it made");
    check(bool(f.operators.run(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}})) &&
        bool(f.operators.run(add_object_operator)), "the scene's operators");
    f.actions.invoke(select_all_action);
    f.actions.invoke(clear_selection_action);
    check(f.timeline.selection().revision() == items && f.timeline.selection().objects() ==
        std::vector<std::string>{f.first_key}, "a scene action changed the timeline selection");
}

void timeline_operators_declare_what_they_read() {
    Fixture f;
    struct Declared {
        const char* name;
        ParameterType type;
        bool required;
        std::vector<std::string> choices = {};
        std::optional<DocumentValue> initial = {};
    };
    const std::vector<std::string> interpolations{"constant", "linear", "bezier"};
    const auto time = ParameterType::Time;
    const auto text = ParameterType::String;
    const auto real = ParameterType::Real;
    const std::vector<std::tuple<const char*, const char*, std::vector<Declared>, std::vector<ActionPlacement>>>
        expected{
            {add_sequence_operator, "Add Sequence", {{"name", text, false}}, {{"palette", 5, 0}}},
            {set_sequence_range_operator, "Set Sequence Range", {{"sequence", text, false}, {"start", time, true},
                {"duration", time, true}}, {}},
            {set_sequence_rate_operator, "Set Frame Rate", {{"sequence", text, false},
                {"numerator", ParameterType::Integer, true}, {"denominator", ParameterType::Integer, true}}, {}},
            {add_track_operator, "Add Track", {{"sequence", text, true}, {"name", text, false}}, {}},
            {set_track_mute_operator, "Mute Track", {{"track", text, false}, {"mute", ParameterType::Bool, true}},
                {}},
            {add_clip_operator, "Add Clip", {{"track", text, true}, {"start", time, true}, {"duration", time, true}},
                {}},
            {set_clip_range_operator, "Set Clip Range", {{"clip", text, false}, {"start", time, true},
                {"duration", time, true}, {"offset", time, false}, {"gesture", ParameterType::Integer, false}}, {}},
            {move_clips_operator, "Move Clips", {{"clip", text, false}, {"delta", time, true},
                {"gesture", ParameterType::Integer, false}}, {}},
            {split_clip_operator, "Split Clip", {{"clip", text, false}, {"time", time, true}}, {}},
            {insert_key_operator, "Insert Key", {{"channel", text, true}, {"time", time, true}, {"value", real, true},
                {"interpolation", text, false, interpolations, DocumentValue(std::string("bezier"))}}, {}},
            {set_key_time_operator, "Set Key Time", {{"key", text, false}, {"time", time, true},
                {"gesture", ParameterType::Integer, false}}, {}},
            {move_keys_operator, "Move Keys", {{"key", text, false}, {"delta", time, true},
                {"gesture", ParameterType::Integer, false}}, {}},
            {set_key_value_operator, "Set Key Value", {{"key", text, false}, {"value", real, true},
                {"gesture", ParameterType::Integer, false}}, {{"palette", 5, 1}}},
            {set_key_interpolation_operator, "Set Interpolation", {{"key", text, false},
                {"interpolation", text, true, interpolations}}, {{"palette", 5, 2}}},
            {set_key_handles_operator, "Set Key Handles", {{"key", text, false}, {"left_time", time, true},
                {"right_time", time, true}, {"left_value", real, true}, {"right_value", real, true}}, {}},
            {delete_timeline_items_operator, "Delete Timeline Items", {{"item", text, false}},
                {{"palette", 5, 3}, {timeline_context_surface, 1, 0}}},
        };
    for (const auto& [id, title, parameters, placements] : expected) {
        const std::string name(id);
        const auto described = f.operators.describe(id);
        check_that(described && described->declared && described->title == title &&
            described->category == "Timeline", name + " is not declared with its title and category");
        check_that(described->description.size() > 1 && described->description.back() == '.',
            name + "'s description is not a sentence");
        check_that(described->parameters.size() == parameters.size(), name + " declares other parameters");
        for (std::size_t i = 0; i < parameters.size(); ++i) {
            const auto& parameter = described->parameters[i];
            check_that(parameter.name == parameters[i].name && parameter.type == parameters[i].type &&
                parameter.required == parameters[i].required && parameter.choices == parameters[i].choices &&
                parameter.initial == parameters[i].initial, name + "'s parameter " + parameters[i].name +
                " has the wrong name, type, flag, choices or initial value");
            check_that(parameter.description.size() > 1 && parameter.description.back() == '.',
                name + "'s parameter " + parameter.name + " has no sentence");
        }
        const auto action = f.actions.describe(id);
        check_that(action && action->definition.placements.size() == placements.size(), name + "'s placements");
        for (std::size_t i = 0; i < placements.size(); ++i) {
            const auto& placed = action->definition.placements[i];
            check_that(placed.surface == placements[i].surface && placed.group == placements[i].group &&
                placed.order == placements[i].order, name + " is placed elsewhere");
        }
    }

    // The optional parameters change what a run does.
    Keyed k;
    check(bool(k.operators.run(add_sequence_operator, {{"name", std::string(" Intro ")}})) &&
        std::get<std::string>(*k.document.get(k.document.roots().back(), "name")) == "Intro", "the sequence's name");
    const auto other = k.document.roots().back();
    check(bool(k.operators.run(add_track_operator, {{"sequence", other}, {"name", std::string("Lights")}})) &&
        std::get<std::string>(*k.document.get(k.document.children(other).back(), "name")) == "Lights",
        "the track's sequence or name");
    check(bool(k.operators.run(set_sequence_range_operator, {{"sequence", other}, {"start", frame(5)},
        {"duration", frame(6)}})) && k.stored_time(other, start_property) == frame(5) &&
        k.stored_time(k.sequence, start_property) == Time{}, "the range's sequence");
    check(bool(k.operators.run(set_sequence_rate_operator, {{"sequence", other}, {"numerator", std::int64_t(30)},
        {"denominator", std::int64_t(1)}})) &&
        std::get<std::int64_t>(*k.document.get(k.sequence, frame_rate_numerator_property)) == 24,
        "the rate's sequence");
    check(bool(k.operators.run(set_clip_range_operator, {{"clip", k.clip}, {"start", Time{}}, {"duration", frame(240)},
        {"offset", frame(24)}})) && k.shown_x(0) == 3 && k.shown_x(24) == 5, "the clip's offset");
    check(bool(k.operators.run(insert_key_operator, {{"channel", k.channel}, {"time", frame(96)}, {"value", 9.0},
        {"interpolation", std::string("constant")}})), "the key's interpolation");
    const auto inserted = k.keys().back();
    check(std::get<std::string>(*k.document.get(inserted, interpolation_property)) == "constant", "a constant key");
    check(bool(k.operators.run(insert_key_operator, {{"channel", k.channel}, {"time", frame(120)}, {"value", 9.0}})) &&
        std::get<std::string>(*k.document.get(k.keys().back(), interpolation_property)) == "bezier",
        "a key without an interpolation is not Bezier");

    // A shared gesture merges the commits of a drag into one step; another gesture starts a new one.
    const auto steps = k.undo_steps();
    for (const auto& [id, params] : std::vector<std::pair<const char*, OperatorParams>>{
             {set_key_value_operator, {{"key", k.first_key}, {"value", 2.0}}},
             {set_key_time_operator, {{"key", k.first_key}, {"time", frame(2)}}},
             {move_keys_operator, {{"key", k.first_key}, {"delta", frame(1)}}},
             {set_clip_range_operator, {{"clip", k.clip}, {"start", frame(1)}, {"duration", frame(240)}}},
             {move_clips_operator, {{"clip", k.clip}, {"delta", frame(1)}}}}) {
        auto first = params, second = params;
        first["gesture"] = std::int64_t(4);
        second["gesture"] = std::int64_t(4);
        if (second.count("value")) second["value"] = 3.0;
        if (second.count("time")) second["time"] = frame(3);
        if (second.count("start")) second["start"] = frame(2);
        const auto before = k.undo_steps();
        check_that(bool(k.operators.run(id, first)) && bool(k.operators.run(id, second)) &&
            k.undo_steps() == before + 1, std::string(id) + " did not merge a gesture");
        second["gesture"] = std::int64_t(5);
        if (second.count("value")) second["value"] = 4.0;
        if (second.count("time")) second["time"] = frame(4);
        if (second.count("start")) second["start"] = frame(3);
        check_that(bool(k.operators.run(id, second)) && k.undo_steps() == before + 2,
            std::string(id) + " merged another gesture");
    }
    check(k.undo_steps() == steps + 10, "the gestures");
}

void timeline_operators_refuse_with_the_builders_reasons() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    {
        // Without a sequence, the sequence operators have nothing to act on.
        Fixture f(true, &translate);
        const auto refused = f.operators.run(set_sequence_range_operator, {{"start", Time{}}, {"duration", frame(1)}});
        check(!refused && refused.reason == "T:Add a sequence first." &&
            f.operators.run(set_sequence_rate_operator, {{"numerator", std::int64_t(24)},
                {"denominator", std::int64_t(1)}}).reason == "T:Add a sequence first.", "no sequence");
        check(f.actions.status(set_key_value_operator).disabled_reason == "T:Select a key." &&
            f.actions.status(set_key_interpolation_operator).disabled_reason == "T:Select a key." &&
            f.actions.status(delete_timeline_items_operator).disabled_reason == "T:Select a key, clip or track." &&
            f.actions.status(add_sequence_operator).enabled, "the palette's status");
    }
    Keyed f(&translate);
    const auto before = f.bytes();
    const auto beyond = "T:A time must lie within about 74 days of zero.";
    const Time far{time_limit + 1}, near{-time_limit - 1};
    std::vector<std::tuple<const char*, OperatorParams, std::string>> runs{
        {set_sequence_range_operator, {{"sequence", std::string("cube-1")}, {"start", Time{}}, {"duration", frame(1)}},
            "T:The sequence does not exist."},
        {set_sequence_range_operator, {{"start", Time{}}, {"duration", Time{}}},
            "T:A duration must be longer than zero."},
        {set_sequence_rate_operator, {{"numerator", std::int64_t(11)}, {"denominator", std::int64_t(1)}},
            "T:A frame rate must give whole flicks per frame."},
        {add_track_operator, {{"sequence", f.track}}, "T:The sequence does not exist."},
        {set_track_mute_operator, {{"track", f.clip}, {"mute", true}}, "T:The track does not exist."},
        {set_track_mute_operator, {{"mute", true}}, "T:Select a track."},
        {add_clip_operator, {{"track", f.sequence}, {"start", frame(300)}, {"duration", frame(1)}},
            "T:The track does not exist."},
        {set_clip_range_operator, {{"clip", f.first_key}, {"start", Time{}},
            {"duration", frame(1)}}, "T:The clip does not exist."},
        {set_clip_range_operator, {{"start", Time{}}, {"duration", frame(1)}}, "T:Select a clip."},
        {move_clips_operator, {{"delta", frame(1)}}, "T:Select a clip."},
        {split_clip_operator, {{"clip", f.clip}, {"time", Time{}}}, "T:The time must lie inside the clip."},
        {split_clip_operator, {{"time", frame(10)}}, "T:Select a clip."},
        {insert_key_operator, {{"channel", f.clip}, {"time", Time{}}, {"value", 1.0}},
            "T:The channel does not exist."},
        {insert_key_operator, {{"channel", f.channel}, {"time", Time{}}, {"value", std::nan("")}},
            "T:A value must be a finite number."},
        {set_key_time_operator, {{"key", f.clip}, {"time", Time{}}}, "T:The key does not exist."},
        {set_key_time_operator, {{"time", Time{}}}, "T:Select a key."},
        {move_keys_operator, {{"delta", Time{}}}, "T:Select a key."},
        {set_key_value_operator, {{"key", f.first_key}, {"value", std::numeric_limits<double>::infinity()}},
            "T:A value must be a finite number."},
        {set_key_interpolation_operator, {{"interpolation", std::string("linear")}}, "T:Select a key."},
        {set_key_handles_operator, {{"key", f.first_key}, {"left_time", frame(1)}, {"right_time", Time{}},
            {"left_value", 0.0}, {"right_value", 0.0}},
            "T:The left handle must lie before its key and the right handle after it."},
        {delete_timeline_items_operator, {{"item", std::string("cube-1")}}, "T:The item does not exist."},
        {delete_timeline_items_operator, {}, "T:Select a key, clip or track."},
    };
    // Every time a run takes, beyond time_limit on either side, is refused with the one sentence.
    for (const Time time : {far, near}) {
        runs.push_back({set_sequence_range_operator, {{"start", time}, {"duration", frame(1)}}, beyond});
        runs.push_back({set_sequence_range_operator, {{"start", Time{}}, {"duration", time}}, beyond});
        runs.push_back({add_clip_operator, {{"track", f.track}, {"start", time}, {"duration", frame(1)}}, beyond});
        runs.push_back({add_clip_operator, {{"track", f.track}, {"start", frame(400)}, {"duration", time}}, beyond});
        runs.push_back({set_clip_range_operator, {{"clip", f.clip}, {"start", time}, {"duration", frame(1)}}, beyond});
        runs.push_back({set_clip_range_operator, {{"clip", f.clip}, {"start", Time{}}, {"duration", time}}, beyond});
        runs.push_back({set_clip_range_operator, {{"clip", f.clip}, {"start", Time{}}, {"duration", frame(1)},
            {"offset", time}}, beyond});
        runs.push_back({move_clips_operator, {{"clip", f.clip}, {"delta", time}}, beyond});
        runs.push_back({split_clip_operator, {{"clip", f.clip}, {"time", time}}, beyond});
        runs.push_back({insert_key_operator, {{"channel", f.channel}, {"time", time}, {"value", 1.0}}, beyond});
        runs.push_back({set_key_time_operator, {{"key", f.first_key}, {"time", time}}, beyond});
        runs.push_back({move_keys_operator, {{"key", f.first_key}, {"delta", time}}, beyond});
        runs.push_back({set_key_handles_operator, {{"key", f.first_key}, {"left_time", time.flicks < 0 ? time : Time{}},
            {"right_time", time.flicks > 0 ? time : Time{}}, {"left_value", 0.0}, {"right_value", 0.0}}, beyond});
    }
    // time_limit itself is accepted.
    check(bool(f.operators.poll(set_key_time_operator, {{"key", f.first_key}, {"time", Time{time_limit}}})) &&
        bool(f.operators.poll(insert_key_operator, {{"channel", f.channel}, {"time", Time{-time_limit}},
            {"value", 1.0}})), "time_limit was refused");
    for (const auto& [id, params, reason] : runs) {
        const auto polled = f.operators.poll(id, params);
        const auto ran = f.operators.run(id, params);
        check_that(!polled && polled.reason == reason && !ran && ran.reason == reason,
            std::string(id) + " gave \"" + ran.reason + "\" instead of \"" + reason + "\"");
    }
    check(f.bytes() == before && !f.undo.can_undo(), "a refused run changed the document");
}

void polls_follow_the_selection_the_document_and_the_item() {
    Keyed f;
    const auto status = [&](const char* id, const ActionContext& context = {}) {
        return f.actions.status(id, context);
    };
    check(status(delete_timeline_items_operator).disabled_reason == "Select a key, clip or track.", "nothing");
    f.timeline.selection().replace({f.second_key});
    check(status(delete_timeline_items_operator).enabled, "a selected key");
    // Without a prompt the registry names the missing value once the poll finds a key.
    check(status(set_key_value_operator).disabled_reason == "The parameter value is required.", "the value");
    // A document change that removes the selected key, through the scene, is seen at once.
    check(bool(f.operators.run(delete_object_operator, {{"object", std::string("cube-1")}})), "the scene's Delete");
    check(status(delete_timeline_items_operator).disabled_reason == "Select a key, clip or track.",
        "a pruned selection still enabled Delete");
    f.undo.undo();
    ActionContext item;
    item.item = f.clip;
    check(status(delete_timeline_items_operator, item).enabled, "an unselected context item");
    item.item = "cube-1";
    check(status(delete_timeline_items_operator, item).disabled_reason == "Select a key, clip or track.",
        "a context item that is not a timeline item");
    check(status(delete_timeline_items_operator).disabled_reason == "Select a key, clip or track.", "item back");
    // A document change that removes nothing but makes an item a timeline item is seen too.
    f.timeline.selection().replace({"key-x"});
    check(status(delete_timeline_items_operator).disabled_reason == "Select a key, clip or track.",
        "an ID the document lacks");
    f.document.apply(Change().create_child(f.channel, "key-x", key_type, {{time_property, frame(2)},
        {value_property, 1.0}}));
    check(status(delete_timeline_items_operator).enabled, "a document change was not seen");
}

// One Move Clips run moves every selected clip of a track with one build, so its cost follows the clips.
void moving_clips_is_one_build() {
    struct Sized {
        Fixture f;
        std::int64_t sign = 1;
        explicit Sized(int clips) {
            Change change;
            change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type);
            std::vector<std::string> ids;
            for (int i = 0; i < clips; ++i) {
                ids.push_back("clip-" + std::to_string(i));
                change.create_child("track-1", ids.back(), clip_type, {{start_property, frame(2 * i)},
                    {duration_property, frame(1)}});
            }
            f.document.apply(change);
            f.timeline.selection().replace(ids);
        }
        Seconds run() {
            const auto steps = f.undo_steps();
            const auto start = std::chrono::steady_clock::now();
            check(bool(f.operators.run(move_clips_operator, {{"delta", frame(sign)}})), "a move was refused");
            const Seconds taken(std::chrono::steady_clock::now() - start);
            check(f.undo_steps() == steps + 1, "a move is not one step");
            sign = -sign;
            return taken;
        }
    };
    constexpr int clips = 2000;
    Sized small(clips), large(8 * clips);
    auto fastest_small = Seconds::max();
    const auto ratio = cost_ratio([&] {
        const auto taken = small.run();
        fastest_small = std::min(fastest_small, taken);
        return taken;
    }, [&] { return large.run(); }, linear_runs);
    check(fastest_small.count() >= 0.002, "the small run is too short to time");
    check(ratio < linear_bound, "moving clips grows faster than the clips");
    const auto moved = small.sign < 0 ? frame(1) : Time{};
    check(std::get<Time>(*small.f.document.get("clip-0", start_property)) == moved &&
        std::get<Time>(*small.f.document.get("clip-1999", start_property)) == frame(3998) + moved,
        "the clips did not move");
}

void repeated_polls_are_memoized() {
    Fixture f;
    Change change;
    change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
        .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}})
        .create_child("clip-1", "channel-1", channel_type, {{target_property, Ref{"sequence-1"}},
            {channel_property_property, std::string("transform")}});
    std::vector<std::string> keys;
    for (int i = 0; i < 10000; ++i) {
        keys.push_back("key-" + std::to_string(i));
        change.create_child("channel-1", keys.back(), key_type, {{time_property, Time{i}}, {value_property, 1.0}});
    }
    f.document.apply(change);
    // Each run starts from a new selection revision, so its first poll computes.
    const auto renew = [&] {
        f.timeline.selection().clear();
        f.timeline.selection().replace(keys);
    };
    const auto one = timed(renew, [&] { f.actions.status(delete_timeline_items_operator); });
    const auto many = timed(renew, [&] {
        for (int i = 0; i < 1000; ++i) f.actions.status(delete_timeline_items_operator);
    });
    check(cost_ratio(one, many) < 4, "a thousand polls cost more than a few computations");
}

// Polls with parameters are remembered too, one per set of parameters: the menu's three interpolation statuses, asked
// each frame the menu shows, over 3,000 selected keys of 1,000 channels.
void polls_with_parameters_are_memoized() {
    Fixture f;
    Change change;
    change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
        .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}}, {duration_property, frame(240)}});
    std::vector<std::string> keys;
    for (int c = 0; c < 1000; ++c) {
        const auto channel = "channel-" + std::to_string(c);
        change.create_child("clip-1", channel, channel_type, {{target_property, Ref{"sequence-1"}},
            {channel_property_property, std::string("transform")}});
        for (int k = 0; k < 3; ++k) {
            keys.push_back(channel + "-" + std::to_string(k));
            change.create_child(channel, keys.back(), key_type, {{time_property, frame(k)}, {value_property, 1.0}});
        }
    }
    f.document.apply(change);
    const auto renew = [&] {
        f.timeline.selection().clear();
        f.timeline.selection().replace(keys);
    };
    const auto interpolations = [&](int rounds) {
        for (int i = 0; i < rounds; ++i)
            for (const char* name : {"constant", "linear", "bezier"})
                check(bool(f.operators.poll(set_key_interpolation_operator, {{"interpolation", std::string(name)}})),
                    "an interpolation poll refused");
    };
    const auto three = timed(renew, [&] { interpolations(1); });
    const auto thousand = timed(renew, [&] { interpolations(1000); });
    check(cost_ratio(three, thousand) < 4, "a thousand rounds of polls cost more than a few computations");
}


constexpr FrameRate film{24, 1}, ntsc{24000, 1001};

SequenceRange frames_at(std::int64_t count, Time start = {}) { return {start, frame(count), film}; }

void playback_follows_the_clock_on_whole_frames() {
    Transport transport;
    transport.set_range(SequenceRange{Time{0}, *frame_time(240, {24, 1}), {24, 1}});
    check(transport.play(100), "play");
    check(transport.advance(100 + 1.5 / 24) && transport.playhead() == *frame_time(1, {24, 1}), "1.5 frames");
    check(transport.advance(100 + 10 + 2.5 / 24) && transport.playhead() == *frame_time(2, {24, 1}), "the loop");
    transport.set_loop(false);
    transport.play(0);
    check(!transport.advance(1000) && transport.playhead() == *frame_time(239, {24, 1}), "stop on the last frame");
    check(transport.play(1000) && transport.playhead() == Time{0}, "play from the last frame restarts");
}

void disabling_loop_finishes_the_current_pass() {
    for (const double remainder : {0.0, 0.01}) {
        Transport transport;
        transport.set_range(frames_at(24));
        check(transport.play(0) && transport.advance(1.25 + remainder), "wrap the loop");
        transport.set_loop(false);
        check(transport.advance(1.25 + remainder) && transport.playhead() == frame(6),
            "disabling the loop stopped or moved playback at an unchanged clock");
        check(transport.advance(1.5) && transport.playhead() == frame(12), "the current pass did not continue");
        check(!transport.advance(2) && transport.playhead() == frame(23), "the current pass did not finish");
    }
}

void stepping_clamps_and_stop_returns() {
    Transport transport;
    check(!transport.step(1) && !transport.first() && !transport.last() && !transport.seek(frame(3)) &&
        !transport.play(0) && transport.playhead() == Time{}, "a transport without a range moved");
    transport.set_range(frames_at(240));
    check(transport.step(-1) && transport.playhead() == Time{}, "a step before the first frame");
    check(transport.step(1) && transport.playhead() == frame(1), "a step");
    check(transport.last() && transport.playhead() == frame(239), "the last frame");
    constexpr auto most = std::numeric_limits<std::int64_t>::max(), least = std::numeric_limits<std::int64_t>::min();
    check(transport.step(1) && transport.step(most) && transport.playhead() == frame(239), "a step past the end");
    check(transport.step(least) && transport.playhead() == Time{}, "the largest step back");
    check(transport.seek(frame(10) + Time{5}) && transport.playhead() == frame(10), "a seek snaps to its frame");
    check(transport.seek(frame(10) + Time{5}, false) && transport.playhead() == frame(10) + Time{5}, "unsnapped");
    check(transport.step(-1) && transport.playhead() == frame(10), "a step back from inside a frame");
    transport.seek(frame(10) + Time{5}, false);
    check(transport.step(1) && transport.playhead() == frame(11), "a step from inside a frame");
    check(transport.seek(Time{time_limit + 10}) && transport.playhead() == frame(239) && !transport.seek(Time{most}),
        "a seek past the end does not clamp to the last frame");
    check(transport.seek(Time{least}) && transport.playhead() == Time{} && !transport.seek(Time{}), "a seek before");
    check(transport.last() && transport.first() && transport.playhead() == Time{}, "the first frame");
    transport.seek(frame(50));
    check(transport.play(0) && transport.playing() && transport.play(5) && transport.playing(), "play");
    transport.stop();
    check(!transport.playing() && transport.playhead() == Time{}, "stop did not pause at the start");
    // A range that starts inside a frame: its first frame starts at the range's start.
    transport.set_range(SequenceRange{Time{100}, frame(10), film});
    check(transport.playhead() == Time{100}, "a playhead outside a new range did not move to its start");
    check(transport.step(1) && transport.playhead() == frame(1) && transport.step(-1) &&
        transport.playhead() == Time{100}, "steps beside a start inside a frame");
    check(transport.last() && transport.playhead() == frame(10) && transport.seek(Time{50}) &&
        transport.playhead() == Time{100}, "the last frame of a shifted range");
}

void inexact_rates_disable_stepping() {
    Transport transport;
    // 705,600,000 flicks are not a whole number of elevenths.
    transport.set_range(SequenceRange{Time{0}, Time{flicks_per_second}, {11, 1}});
    check(!transport.play(0) && !transport.step(1) && transport.seek(Time{12345}) &&
        transport.playhead() == Time{12345}, "an inexact rate stepped or snapped");
    check(!transport.first() && !transport.last() && !transport.playing() && transport.playhead() == Time{12345},
        "an inexact rate went to the first or last frame");
    // A new range with an inexact rate pauses playback; seeks still clamp.
    transport.set_range(frames_at(24));
    check(transport.play(0), "play");
    transport.set_range(SequenceRange{Time{0}, Time{flicks_per_second}, {11, 1}});
    check(!transport.playing() && !transport.advance(10), "an inexact rate kept playing");
    check(transport.seek(Time{flicks_per_second}) && transport.playhead() == Time{flicks_per_second - 1}, "clamp");
}

void playback_is_exact_after_hours() {
    Transport transport;
    const auto hours = [](std::int64_t count) { return Time{count * 3600 * flicks_per_second}; };
    transport.set_range(SequenceRange{Time{}, hours(11), ntsc});
    // The clock's epoch is arbitrary.
    double now = 5000.25;
    check(transport.play(now), "play");
    const double begin = now;
    Time last = transport.playhead();
    const auto advance = [&](double to) {
        now = to;
        check(transport.advance(now), "playback stopped");
        check(transport.playhead() >= last, "the playhead moved backward");
        last = transport.playhead();
    };
    // A display at about 60 Hz, a stall of three seconds and a clock that does not move.
    while (now < begin + 1800) advance(now + 0.0167);
    advance(now + 3);
    for (int i = 0; i < 5; ++i) advance(now);
    while (now < begin + 3599) advance(now + 0.0167);
    advance(begin + 3600);
    check(transport.playhead() == *frame_time(86313, ntsc), "an hour at 24000/1001 is not frame 86313");
    advance(begin + 36000);
    check(transport.playhead() == *frame_time(863136, ntsc), "ten hours at 24000/1001 are not frame 863136");
    // Ten hours of loops land on the frame the remainder holds, here in a range that starts before zero.
    Transport looped;
    looped.set_range(frames_at(24, frame(-12)));
    check(looped.seek(frame(6)) && looped.play(0.25), "play the loop");
    check(looped.advance(0.25 + 1 + 0.5 / 24) && looped.playhead() == frame(6), "one loop");
    check(looped.advance(0.25 + 36000 + 2.5 / 24) && looped.playhead() == frame(8), "ten hours of loops");
}

void a_backward_clock_never_moves_the_playhead_back() {
    Transport transport;
    transport.set_range(SequenceRange{Time{}, Time{3600 * flicks_per_second}, ntsc});
    check(transport.play(100), "play");
    check(transport.advance(110) && transport.playhead() == *frame_time(239, ntsc), "ten seconds");
    check(transport.advance(105) && transport.advance(105) && transport.playhead() == *frame_time(239, ntsc),
        "a clock that ran backward moved the playhead");
    // Playback goes on from where the playhead is, a second later.
    check(transport.advance(106) && transport.playhead() == *frame_time(262, ntsc), "after the clock ran back");
    const auto held = transport.playhead();
    check(transport.advance(std::nan("")) && transport.advance(std::numeric_limits<double>::infinity()) &&
        transport.advance(-std::numeric_limits<double>::infinity()) && transport.playhead() == held,
        "a time that is not finite moved the playhead");
    // A clock far ahead neither overflows nor leaves the range.
    check(transport.advance(1e300) && transport.playhead() < Time{3600 * flicks_per_second} &&
        transport.playhead() >= Time{}, "a clock far ahead left the range");
    transport.set_loop(false);
    check(!transport.advance(2e300) && transport.playhead() == *frame_time(86313, ntsc), "the last frame");
}

void ranges_at_the_edges() {
    Transport transport;
    for (const auto& range : {SequenceRange{Time{}, Time{}, film}, SequenceRange{frame(5), Time{-1}, film},
             SequenceRange{Time{time_limit + 1}, frame(1), film}, SequenceRange{Time{}, Time{time_limit + 1}, film},
             SequenceRange{Time{time_limit}, frame(1), film}, SequenceRange{Time{-time_limit - 1}, frame(1), film}}) {
        transport.set_range(range);
        check(!transport.range() && !transport.play(0) && !transport.seek(frame(1)) && !transport.step(1),
            "an empty, inverted or unreachable range was taken");
    }
    // None pauses and keeps the playhead.
    transport.set_range(frames_at(240));
    transport.seek(frame(10));
    check(transport.play(0), "play");
    transport.set_range(std::nullopt);
    check(!transport.playing() && transport.playhead() == frame(10) && !transport.advance(5), "none kept playing");
    // The last frame of a range is the one that holds its last flick, never before its start.
    const auto last_of = [](const SequenceRange& range) {
        return std::max(range.start, *frame_time(*frame_floor(range.start + range.duration - Time{1}, film), film));
    };
    // A range ending at time_limit plays and loops without overflowing.
    const SequenceRange top{Time{time_limit} - frame(10), frame(10), film};
    transport.set_range(top);
    check(transport.playhead() == top.start && transport.last() && transport.playhead() == last_of(top), "the top");
    check(transport.play(0) && transport.advance(1e12) && transport.playhead() >= top.start &&
        transport.playhead() <= last_of(top), "a loop at time_limit");
    transport.set_loop(false);
    check(!transport.advance(2e12) && transport.playhead() == last_of(top), "the end at time_limit");
    const SequenceRange bottom{Time{-time_limit}, frame(10), film};
    transport.set_range(bottom);
    check(transport.playhead() == bottom.start && transport.play(0) && !transport.advance(1e9) &&
        transport.playhead() == last_of(bottom), "the range at -time_limit");
    // A new range that holds the playhead keeps it and keeps playing, anchored again.
    transport.set_loop(true);
    transport.set_range(frames_at(240));
    check(transport.play(0) && transport.advance(10.5 / 24) && transport.playhead() == frame(10), "frame 10");
    transport.set_range(frames_at(480));
    check(transport.playing() && transport.playhead() == frame(10), "a longer range moved the playhead");
    check(transport.advance(10.5 / 24) && transport.playhead() == frame(10) &&
        transport.advance(12.5 / 24) && transport.playhead() == frame(12), "playback after a new range");
    transport.set_range(frames_at(5));
    check(transport.playing() && transport.playhead() == Time{}, "a range without the playhead did not move it");
}

// The context keys the module publishes: playing, loop, focus and whether it has a sequence.
std::tuple<ContextValue, ContextValue, ContextValue, ContextValue> published(const Fixture& f) {
    const auto get = [&](const char* key) { return f.context_keys.get(key).value_or(ContextValue(std::string("-"))); };
    return {get(timeline_playing_key), get(timeline_loop_key), get(timeline_focus_key),
        get(timeline_has_sequence_key)};
}

void ticks_ask_for_frames_only_while_playing() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto reads = f.clock_reads;
    for (int i = 0; i < 10; ++i) check(!f.timeline.tick(f.context), "a paused tick asked for a frame");
    check(f.clock_reads == reads, "a paused tick read the clock");
    check(f.actions.invoke(play_pause_action) && f.context_keys.get(timeline_playing_key) == ContextValue(true),
        "play");
    f.now = 1.0;
    check(f.timeline.tick(f.context) && f.view.time() == frame(24), "one second is frame 24");
    // A display at 120 Hz shows each frame of 24 fps five times: the view's time changes once per frame.
    int changes = 0;
    auto revision = f.view.revision();
    for (int i = 1; i <= 120; ++i) {
        f.now = 1.0 + i / 120.0;
        check(f.timeline.tick(f.context), "a playing tick did not ask for a frame");
        changes += f.view.revision() != revision;
        revision = f.view.revision();
    }
    check(changes == 24 && f.view.time() == frame(48), "the view's time changed more than once a frame");
    check(f.actions.invoke(play_pause_action) && !f.timeline.tick(f.context), "paused but asking");
    const auto paused = f.clock_reads;
    for (int i = 0; i < 10; ++i) f.timeline.tick(f.context);
    check(f.clock_reads == paused && f.context_keys.get(timeline_playing_key) == ContextValue(false) &&
        f.view.revision() == revision, "a paused tick read the clock or changed the view");
}

void playback_runs_with_the_view_hidden() {
    Fixture f;
    // No content element is lent, so no pane mounts, and the panel is collapsed.
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(12);
    const auto* shown = f.view.get("cube-1", object_transform_property);
    check(shown && std::get<Transform>(*shown).translation.x == 1, "the view does not show frame 12");
}

void asking_for_the_commit_operator_never_pauses() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);
    const auto* driver = f.view.driver("cube-1", object_transform_property);
    for (int i = 0; i < 100; ++i) check(driver->commit_operator("transform") == "animation.set_transform", "name");
    Transform moved = f.shown("cube-1", frame(30));
    moved.translation.x = 9;
    const OperatorParams params{{"object", std::string("cube-1")}, {"transform", moved}, {"time", frame(30)}};
    check(bool(f.operators.poll("animation.set_transform", params)), "the poll refused");
    check(f.timeline.transport().playing(), "asking for the operator or polling it paused playback");
}

// An edit during playback does not pause, as in Blender: each commit keys its own time, the playhead plays on and the
// view keeps showing it. A drag that records while playing commits at the time of each move, one undo step for the
// gesture. Paused, a commit at another time seeks the playhead there without snapping, so the frame shown is the frame
// keyed.
void a_driven_edit_records_while_playing_and_seeks_when_paused() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);
    Transform moved = f.shown("cube-1", frame(30));
    moved.translation.x = 9;
    check(bool(f.operators.run("animation.set_transform", {{"object", std::string("cube-1")}, {"transform", moved},
        {"time", frame(30)}, {"gesture", std::int64_t(1)}})), "the commit was refused");
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == frame(30) &&
        f.view.time() == frame(30) && f.shown_x(30) == 9, "the commit paused, or did not key the frame shown");
    check(f.context_keys.get(timeline_playing_key) == ContextValue(true), "the playing key changed");
    // The drag's next move comes at a later frame and keys there, in the same step; playback goes on.
    f.play_to(33);
    moved = f.shown("cube-1", frame(33));
    moved.translation.x = 10;
    check(bool(f.operators.run("animation.set_transform", {{"object", std::string("cube-1")}, {"transform", moved},
        {"time", frame(33)}, {"gesture", std::int64_t(1)}})) && f.timeline.transport().playing() &&
        f.view.time() == frame(33), "the second move paused or moved the view");
    f.play_to(36);
    check(f.shown_x(30) == 9 && f.shown_x(33) == 10 && f.shown_x(0) == 0 && f.shown_x(48) == 4, "the keys");
    // A commit at a time other than the playhead keys that time and leaves the playhead playing where it is.
    moved = f.shown("cube-1", frame(20));
    moved.translation.x = -1;
    check(bool(f.commit("cube-1", moved, frame(20))) && f.timeline.transport().playing() &&
        f.timeline.transport().playhead() == frame(36) && f.view.time() == frame(36) && f.shown_x(20) == -1,
        "a commit at another time moved the playhead while playing");
    // The color commit does not pause either.
    check(bool(f.key("cube-1", "", frame(0), object_color_property)), "the color key");
    check(bool(f.operators.run(animated_color_operator, {{"object", std::string("cube-1")},
        {"color", DocumentColor{0.5, 0.25, 0, 1}}, {"time", frame(36)}})) && f.timeline.transport().playing() &&
        f.timeline.transport().playhead() == frame(36), "a color commit paused");
    check(f.timeline.tick(f.context), "playback stopped asking for frames");
    // Counting steps undoes and redoes them, after which a gesture starts a new step, so the count comes at the end.
    check(f.undo_steps() == 4, "the drag was not one step, or a commit added none");
    // Paused, a commit at a time between frames seeks there without snapping.
    check(f.actions.invoke(play_pause_action) && !f.timeline.transport().playing(), "pause");
    const auto between = frame(40) + Time{7};
    moved = f.shown("cube-1", between);
    moved.translation.x = 3;
    check(bool(f.operators.run(animated_transform_operator, {{"object", std::string("cube-1")}, {"transform", moved},
        {"time", between}})) && !f.timeline.transport().playing() && f.timeline.transport().playhead() == between &&
        f.view.time() == between, "a paused commit did not seek unsnapped to its time");
    check(bool(f.operators.run(animated_color_operator, {{"object", std::string("cube-1")},
        {"color", DocumentColor{0.25, 0.25, 0, 1}}, {"time", frame(20)}})) && !f.timeline.transport().playing() &&
        f.timeline.transport().playhead() == frame(20) && f.view.time() == frame(20),
        "a paused color commit did not seek to its time");
}

// The view shows the playhead, which the range holds: paused, a commit beyond the range keys its own time and shows
// the range's last flick.
void a_commit_outside_the_range_shows_the_playhead() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto last_flick = frame(240) - Time{1};
    // An unchanged value records nothing, so the view's revision moves only with its time: once, to the clamped time.
    f.play_to(30);
    check(f.actions.invoke(play_pause_action) && !f.timeline.transport().playing(), "pause");
    const auto unchanged = f.shown("cube-1", frame(300));
    auto revision = f.view.revision();
    check(bool(f.commit("cube-1", unchanged, frame(300))) && !f.undo.can_undo(), "unchanged");
    check(!f.timeline.transport().playing() && f.timeline.transport().playhead() == last_flick &&
        f.view.time() == last_flick && f.view.revision() == revision + 1,
        "the view did not move once to the playhead");
    // A changed value keys the committed time; the playhead and the view stay at the range's last flick.
    auto moved = f.shown("cube-1", frame(300));
    moved.translation.x = 7;
    revision = f.view.revision();
    check(bool(f.commit("cube-1", moved, frame(300))) && f.undo_steps() == 1, "the commit");
    std::size_t at_300 = 0;
    for (const auto& key : f.keys()) at_300 += std::get<Time>(*f.document.get(key, time_property)) == frame(300);
    check(at_300 == 1 && f.shown_x(300) == 7 && f.timeline.transport().range()->duration == frame(240),
        "the key is not at the committed time");
    check(f.timeline.transport().playhead() == last_flick && f.view.time() == last_flick, "the view left the playhead");
    // Before the range the playhead and the view go to its start.
    moved = f.shown("cube-1", frame(-10));
    moved.translation.x = -3;
    check(bool(f.commit("cube-1", moved, frame(-10))) && f.timeline.transport().playhead() == Time{} &&
        f.view.time() == Time{} && f.shown_x(-10) == -3, "a commit before the range");
}

// Without a sequence there is no playhead to move: a commit writes the stored value and the view keeps its time.
// A new document starts the playhead at frame 1, where a new sequence starts (frames 1 to 250 at 24 fps, as in
// Blender), and the view with it, so a key and a later edit at the view's time agree.
void a_new_document_shows_the_playhead() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    check(f.actions.invoke(next_key_action) && f.view.time() == frame(48), "the view at frame 48");
    f.view.set_time(frame(100));
    f.document.replace(Document());
    check(f.timeline.transport().playhead() == frame(1) && f.view.time() == frame(1), "New left the view elsewhere");
    f.add(1);
    f.selection.replace({"cube-1"});
    check(f.actions.invoke(key_transform_action) && f.sequences() == 1 &&
        f.timeline.transport().playhead() == frame(1) && f.view.time() == frame(1), "the key action");
    const auto sequence = f.timeline.sequence();
    check(f.stored_time(sequence, start_property) == frame(1) && f.stored_time(sequence, duration_property) ==
        frame(250), "the new sequence does not cover frames 1 to 250");
    for (const auto& key : f.keys())
        check(std::get<Time>(*f.document.get(key, time_property)) == Time{}, "a key off the clip's first frame");
    // An edit at the view's time, as Properties sends it, keys frame 1 and grows no clip.
    auto moved = f.shown("cube-1", f.view.time());
    moved.translation.x = 3;
    check(bool(f.commit("cube-1", moved, f.view.time())) && f.key_count() == 9 && f.shown_x(1) == 3 &&
        f.stored_time(f.first(clip_type), start_property) == frame(1) &&
        f.stored_time(f.first(clip_type), duration_property) == frame(250), "the edit did not key frame 1");

    // Attached to an empty document, the module puts the view at the playhead.
    Fixture g;
    g.timeline.detach(g.context);
    g.view.set_time(frame(100));
    g.timeline.attach(g.context);
    check(g.timeline.transport().playhead() == frame(1) && g.view.time() == frame(1), "attach left the view elsewhere");
}

void a_commit_without_a_sequence_moves_nothing() {
    Fixture f;
    f.add(1);
    f.view.set_time(frame(12));
    Transform moved;
    moved.translation.x = 5;
    check(bool(f.commit("cube-1", moved, frame(20))) && f.stored(object_transform_property).translation.x == 5 &&
        f.sequences() == 0, "the stored write");
    check(!f.timeline.transport().playing() && f.timeline.transport().playhead() == frame(1) &&
        f.view.time() == frame(12), "a commit without a sequence moved the playhead or the view");
}

void a_refused_commit_does_not_pause() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);
    check(f.operators.run("animation.set_transform", {{"object", std::string("cube-1")},
        {"transform", f.shown("cube-1", frame(30))}, {"time", Time{time_limit + 1}}}).reason ==
        "A time must lie within about 74 days of zero.", "the time was not refused");
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == frame(30), "a refusal paused");
}

void key_actions_do_not_pause() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.add(1);
    f.selection.replace({"cube-1"});
    f.play_to(30);
    const auto keys = f.key_count();
    check(f.actions.invoke(key_transform_action), "Key Transform");
    check(f.timeline.transport().playing() && f.key_count() == keys + 9 && f.undo_steps() == 1 &&
        f.view.state("cube-1", object_transform_property, "translation.x") == PropertyState::Keyed &&
        f.view.state("cube-1", object_transform_property, "scale.z") == PropertyState::Keyed,
        "the key action paused or did not key frame 30");
    check(f.actions.invoke(key_color_action) && f.timeline.transport().playing() && f.key_count() == keys + 13,
        "Key Color paused or did not key four components");
    // Neither does the key operator, a key operator or an undriven edit.
    check(bool(f.key("cube-1", "translation.y", frame(31))) && f.timeline.transport().playing(), "key_property");
    check(bool(f.operators.run(set_key_value_operator, {{"key", f.keys().front()}, {"value", 2.0}})) &&
        bool(f.operators.run(move_keys_operator, {{"key", f.keys().front()}, {"delta", frame(1)}})) &&
        f.timeline.transport().playing(), "a key operator paused playback");
    Transform moved;
    moved.translation.y = 5;
    check(bool(f.operators.run(set_transform_operator, {{"object", std::string("cube-2")}, {"transform", moved}})) &&
        f.timeline.transport().playing(), "an undriven edit paused playback");
    f.play_to(40);
}

void a_properties_commit_keys_the_shown_frame_while_playing() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.selection.replace({"cube-1"});
    f.play_to(30);
    // The inspector asks each driver for its commit operator whenever it builds the fields.
    for (int i = 0; i < 10; ++i) check(!property_fields(f.view, f.selection, nullptr, &f.types).empty(), "fields");
    check(f.timeline.transport().playing(), "building the fields paused playback");
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "9", nullptr, &f.types)),
        "the commit was refused");
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == frame(30) &&
        f.view.time() == frame(30), "the commit paused or moved the playhead");
    check(f.shown_x(30) == 9 && f.shown_x(0) == 0 && f.shown_x(48) == 4 && f.undo_steps() == 1, "the key");
}

void key_actions_read_the_selection() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    f.add(2);
    for (const char* id : {key_transform_action, key_color_action})
        check(f.actions.status(id).disabled_reason == "T:Select an object to key.", "nothing selected");
    // Selected without a tick in between, as a click and an I in one frame.
    f.selection.replace({"cube-1"});
    check(f.actions.status(key_transform_action).enabled && f.actions.status(key_color_action).enabled, "selected");
    check(f.actions.invoke(key_transform_action) && f.key_count() == 9 && f.sequences() == 1 &&
        f.undo_steps() == 1 && f.undo.undo_label() == "T:Key Property", "Key Transform did not key nine components");
    check(f.actions.invoke(last_frame_action) && f.actions.invoke(key_color_action) && f.key_count() == 13,
        "Key Color did not key four components");
    // The last frame is frame 250 of the new sequence; the clip starts at frame 1, so its content time is frame 249.
    check(f.timeline.transport().playhead() == frame(250), "the last frame of a new sequence");
    std::size_t at_last = 0;
    for (const auto& key : f.keys()) at_last += std::get<Time>(*f.document.get(key, time_property)) == frame(249);
    check(at_last == 4, "the color keys are not at the playhead");
    // A selection without a spatial object, or of objects that are gone, has nothing to key.
    f.selection.replace({f.timeline.sequence(), "missing"});
    check(f.actions.status(key_transform_action).disabled_reason == "T:Select an object to key." &&
        !f.actions.invoke(key_color_action), "a sequence was keyed");
    f.selection.replace({f.timeline.sequence(), "cube-2"});
    check(f.actions.invoke(key_transform_action) && f.key_count() == 22, "the spatial member was not keyed");
}

// A new sequence covers frames 1 to 250 at 24 fps, Blender's defaults, whether Add Sequence or a first key makes it,
// and the transport plays exactly those frames.
void new_sequences_cover_frames_1_to_250() {
    Fixture f;
    check(bool(f.operators.run(add_sequence_operator)) && f.sequences() == 1, "Add Sequence");
    const auto sequence = f.timeline.sequence();
    check(f.stored_time(sequence, start_property) == frame(1) && f.stored_time(sequence, duration_property) ==
        frame(250), "Add Sequence did not cover frames 1 to 250");
    const auto& transport = f.timeline.transport();
    check(transport.playhead() == frame(1) && f.view.time() == frame(1) && f.actions.invoke(last_frame_action) &&
        transport.playhead() == frame(250) && f.actions.invoke(first_frame_action) && transport.playhead() == frame(1),
        "the transport does not play frames 1 to 250");
    f.document.replace(Document());
    f.add(1);
    f.selection.replace({"cube-1"});
    check(f.actions.invoke(key_transform_action) && f.sequences() == 1, "the first key");
    const auto keyed = f.timeline.sequence();
    check(f.stored_time(keyed, start_property) == frame(1) && f.stored_time(keyed, duration_property) == frame(250) &&
        transport.range() && transport.range()->start == frame(1) && transport.range()->duration == frame(250),
        "the first key's sequence does not cover frames 1 to 250");
    // Playback of the default range loops from frame 250 to frame 1.
    check(f.actions.invoke(play_pause_action) && transport.playing(), "play");
    const double started = f.now;
    f.now = started + (249 + 0.5) / 24;
    check(f.timeline.tick(f.context) && transport.playhead() == frame(250) && f.view.time() == frame(250),
        "playback did not reach frame 250");
    f.now += 1.0 / 24;
    check(f.timeline.tick(f.context) && transport.playhead() == frame(1) && f.view.time() == frame(1),
        "playback did not loop from frame 250 to frame 1");
}

// Keys that the key actions and the timeline's operators create are Bezier with flat handles a third of each
// neighbouring segment long, as Blender keys; key.insert's "interpolation" still chooses another.
void new_keys_are_bezier_with_flat_handles() {
    Fixture f;
    f.add(1);
    f.selection.replace({"cube-1"});
    check(f.actions.invoke(key_transform_action) && f.key_count() == 9, "Key Transform did not key");
    for (const auto& key : f.keys())
        check(std::get<std::string>(*f.document.get(key, interpolation_property)) == "bezier" &&
            !f.document.get(key, left_time_property) && !f.document.get(key, right_time_property),
            "a lone key is not Bezier without handles");
    std::string first;
    for (const auto& key : f.keys())
        if (std::get<std::string>(*f.document.get(f.document.parent(key), component_property)) == "translation.x")
            first = key;
    const std::string channel(f.document.parent(first));
    // The key action keyed frame 1, where a new sequence starts; 48 frames later the thirds are 16 frames.
    check(bool(f.key("cube-1", "translation.x", frame(49))), "the second key was refused");
    const auto handle = [&](const std::string& key, const char* property) {
        const auto* value = f.document.get(key, property);
        return value ? std::get<Time>(*value) : Time{};
    };
    std::string second;
    for (const auto& key : f.document.children(channel))
        if (key != first) second = key;
    check(std::get<std::string>(*f.document.get(second, interpolation_property)) == "bezier" &&
        handle(second, left_time_property) == Time{-frame(16).flicks} &&
        handle(second, right_time_property) == frame(16) && handle(first, right_time_property) == frame(16),
        "the second key and its neighbour do not have flat third handles");
    // key.insert takes a content time: 24 lies halfway between the keys at content times 0 and 48.
    check(bool(f.operators.run(insert_key_operator, {{"channel", channel}, {"time", frame(24)},
        {"value", 2.0}})), "key.insert was refused");
    std::string third;
    for (const auto& key : f.document.children(channel))
        if (key != first && key != second) third = key;
    check(std::get<std::string>(*f.document.get(third, interpolation_property)) == "bezier" &&
        handle(third, left_time_property) == Time{-frame(8).flicks} && handle(third, right_time_property) == frame(8),
        "key.insert did not make a Bezier key with flat third handles");
    check(bool(f.operators.run(insert_key_operator, {{"channel", channel}, {"time", frame(96)},
        {"value", 2.0}, {"interpolation", std::string("linear")}})) &&
        std::get<std::string>(*f.document.get(f.document.children(channel).back(), interpolation_property)) ==
        "linear", "key.insert's interpolation does not choose");
}

// Key steps seek to a key's exact time and need no frame grid, so they work at a rate that is not exact.
void key_steps_work_at_any_frame_rate() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    check(bool(f.operators.run(insert_key_operator, {{"channel", f.first(channel_type)}, {"time", frame(20) + Time{9}},
        {"value", 1.0}})), "the key between frames");
    f.document.apply(Change().set(f.timeline.sequence(), frame_rate_numerator_property, std::int64_t(11)));
    check(f.timeline.transport().range() && !exact(f.timeline.transport().range()->rate), "the inexact rate");
    check(f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(20) + Time{9} &&
        f.view.time() == frame(20) + Time{9}, "Next Key at an inexact rate");
    check(f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(48) &&
        f.actions.invoke(previous_key_action) && f.timeline.transport().playhead() == frame(20) + Time{9} &&
        f.actions.invoke(previous_key_action) && f.timeline.transport().playhead() == Time{}, "the key steps");
    for (const char* id : {play_pause_action, next_frame_action, previous_frame_action, first_frame_action,
             last_frame_action})
        check_that(!f.actions.invoke(id) && f.actions.status(id).disabled_reason ==
            "T:A frame rate must give whole flicks per frame.", std::string(id) + " ran at an inexact rate");
    // A key beyond the range's end, in a clip that reaches past it, takes Next Key to the range's last flick.
    check(bool(f.operators.run(set_clip_range_operator, {{"clip", f.first(clip_type)}, {"start", Time{}},
        {"duration", frame(400)}})), "the longer clip");
    check(bool(f.operators.run(insert_key_operator, {{"channel", f.first(channel_type)}, {"time", frame(300)},
        {"value", 2.0}})), "the key beyond the range");
    check(f.actions.invoke(next_key_action) && f.actions.invoke(next_key_action) &&
        f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(240) - Time{1} &&
        f.view.time() == frame(240) - Time{1}, "Next Key beyond the range did not stop at its last flick");
}

void next_and_previous_key_seek() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    check(f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(48) &&
        f.view.time() == frame(48), "Next Key");
    check(f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(48), "past the last key");
    check(f.actions.invoke(previous_key_action) && f.timeline.transport().playhead() == Time{} &&
        f.view.time() == Time{}, "Previous Key");
    // A key between frames is reached exactly, and Next Key moves on from it.
    check(bool(f.operators.run(insert_key_operator, {{"channel", f.first(channel_type)}, {"time", frame(20) + Time{9}},
        {"value", 1.0}})), "the key between frames");
    check(f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(20) + Time{9} &&
        f.actions.invoke(next_key_action) && f.timeline.transport().playhead() == frame(48), "between frames");
    check(f.actions.invoke(previous_frame_action) && f.timeline.transport().playhead() == frame(47) &&
        f.actions.invoke(next_frame_action) && f.actions.invoke(first_frame_action) &&
        f.timeline.transport().playhead() == Time{} && f.actions.invoke(last_frame_action) &&
        f.view.time() == frame(239), "the frame actions");
    check(f.undo_steps() == 1, "a seek added an undo step");
}

void seeking_while_playing_continues_from_the_new_frame() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);
    const auto revision = f.document.revision();
    check(f.actions.invoke(next_frame_action) && f.timeline.transport().playhead() == frame(31) &&
        f.view.time() == frame(31) && f.timeline.transport().playing(), "Next Frame while playing");
    check(f.timeline.tick(f.context) && f.timeline.transport().playhead() == frame(31), "the tick after a seek");
    f.now += 1.0 / 24;
    check(f.timeline.tick(f.context) && f.timeline.transport().playhead() == frame(32), "a frame after the seek");
    check(f.actions.invoke(first_frame_action) && f.timeline.tick(f.context) && f.view.time() == Time{}, "First");
    f.now += 1.5 / 24;
    check(f.timeline.tick(f.context) && f.view.time() == frame(1), "a frame after First Frame");
    check(f.actions.invoke(stop_action) && !f.timeline.transport().playing() && f.view.time() == Time{}, "Stop");
    // Without a loop, playback stops on the last frame, and Play from there starts at the first.
    check(f.actions.invoke(loop_action) && !f.timeline.transport().loop() &&
        f.context_keys.get(timeline_loop_key) == ContextValue(false), "Loop Playback");
    check(f.actions.invoke(play_pause_action), "play");
    f.now += 100;
    check(!f.timeline.tick(f.context) && f.view.time() == frame(239) &&
        f.context_keys.get(timeline_playing_key) == ContextValue(false), "playback did not stop on the last frame");
    check(f.actions.invoke(play_pause_action) && f.view.time() == Time{} && f.timeline.transport().playing(),
        "Play on the last frame did not start at the first");
    check(f.document.revision() == revision && f.undo_steps() == 0, "the playhead reached the document or undo");
}

void transport_actions_and_their_states() {
    const Translate translate = [](std::string_view english) { return "T:" + std::string(english); };
    Fixture f(true, &translate);
    struct Expected {
        const char* id;
        const char* title;
        const char* shortcut;
    };
    const std::vector<Expected> expected{{play_pause_action, "Play/Pause", "Space"}, {stop_action, "Stop", ""},
        {loop_action, "Loop Playback", ""}, {next_frame_action, "Next Frame", "Right"},
        {previous_frame_action, "Previous Frame", "Left"}, {first_frame_action, "First Frame", "Home"},
        {last_frame_action, "Last Frame", "End"}, {next_key_action, "Next Key", "Up"},
        {previous_key_action, "Previous Key", "Down"}, {key_transform_action, "Key Transform", "I"},
        {key_color_action, "Key Color", ""}};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto described = f.actions.describe(expected[i].id);
        check_that(described && described->definition.title == "T:" + std::string(expected[i].title) &&
            described->definition.category == "T:Timeline" && described->definition.shortcut == expected[i].shortcut &&
            described->definition.when.empty() && described->definition.enablement.empty() &&
            described->definition.placements.size() == 1 && described->definition.placements[0].surface == "palette" &&
            described->definition.placements[0].group == 4 && described->definition.placements[0].order == int(i),
            std::string(expected[i].id) + " is not declared as the table says");
    }
    const auto no_sequence = "T:Add a sequence first.";
    for (std::size_t i = 0; i < 9; ++i)
        check_that(f.actions.status(expected[i].id).disabled_reason == no_sequence,
            std::string(expected[i].id) + " is enabled without a sequence");
    check(published(f) == std::make_tuple(ContextValue(false), ContextValue(true), ContextValue(false),
        ContextValue(false)), "the keys without a sequence");
    f.add(1);
    check(bool(f.key("cube-1", "translation.x", frame(0))), "the key");
    check(published(f) == std::make_tuple(ContextValue(false), ContextValue(true), ContextValue(false),
        ContextValue(true)), "the keys with a sequence");
    for (std::size_t i = 0; i < 9; ++i)
        check_that(f.actions.status(expected[i].id).enabled, std::string(expected[i].id) + " is disabled");
    check(f.actions.status(loop_action).checked && f.actions.invoke(loop_action) &&
        !f.actions.status(loop_action).checked && f.context_keys.get(timeline_loop_key) == ContextValue(false),
        "Loop Playback is not checked by the loop");
    // An inexact rate disables what steps by frames; Stop, Loop and the key steps stay.
    f.document.apply(Change().set(f.timeline.sequence(), frame_rate_numerator_property, std::int64_t(11)));
    for (const char* id : {play_pause_action, next_frame_action, previous_frame_action, first_frame_action,
             last_frame_action})
        check_that(f.actions.status(id).disabled_reason == "T:A frame rate must give whole flicks per frame.",
            std::string(id) + " is enabled at an inexact rate");
    check(f.actions.status(stop_action).enabled && f.actions.status(loop_action).enabled &&
        f.actions.status(next_key_action).enabled && f.actions.status(previous_key_action).enabled,
        "Stop, Loop and the key steps");
    check(!f.timeline.tick(f.context), "a tick at an inexact rate");
}

void playback_follows_the_sequence() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto sequence = f.timeline.sequence();
    f.play_to(30);
    // A range that holds the playhead keeps it and plays on from it.
    check(bool(f.operators.run(set_sequence_range_operator, {{"start", frame(-24)}, {"duration", frame(120)}})) &&
        f.timeline.transport().playing() && f.view.time() == frame(30), "a range edit");
    check(f.timeline.tick(f.context) && f.view.time() == frame(30), "the tick after a range edit");
    f.now += 2.0 / 24;
    check(f.timeline.tick(f.context) && f.view.time() == frame(32), "playback after a range edit");
    // A range without the playhead moves it to the start, still playing.
    check(bool(f.operators.run(set_sequence_range_operator, {{"start", frame(40)}, {"duration", frame(10)}})) &&
        f.timeline.transport().playing() && f.view.time() == frame(40), "a range without the playhead");
    // A rate change keeps the playhead's time.
    check(bool(f.operators.run(set_sequence_rate_operator, {{"numerator", std::int64_t(30)},
        {"denominator", std::int64_t(1)}})) && f.timeline.transport().range()->rate.numerator == 30 &&
        f.view.time() == frame(40), "a rate change");
    // Deleting the sequence while playing stops playback; nothing names it.
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", sequence}})) &&
        !f.timeline.transport().playing() && !f.timeline.transport().range() &&
        f.context_keys.get(timeline_has_sequence_key) == ContextValue(false), "a deleted sequence kept playing");
    const auto reads = f.clock_reads;
    check(!f.timeline.tick(f.context) && f.clock_reads == reads &&
        f.actions.status(play_pause_action).disabled_reason == "Add a sequence first.", "after the delete");
    check(f.undo.undo() && f.timeline.sequence() == sequence && f.timeline.transport().range() &&
        !f.timeline.transport().playing(), "undo did not bring the sequence back paused");
    // New or Open while playing: the new document's first sequence at its start, paused.
    check(f.actions.invoke(play_pause_action) && f.timeline.transport().playing(), "play");
    Document other;
    other.apply(Change().create("sequence-b", sequence_type, {{start_property, frame(5)},
        {duration_property, frame(10)}, {frame_rate_numerator_property, std::int64_t(24)},
        {frame_rate_denominator_property, std::int64_t(1)}}).create("sequence-c", sequence_type,
        {{start_property, frame(100)}, {duration_property, frame(10)}}));
    f.document.replace(std::move(other));
    check(!f.timeline.transport().playing() && f.timeline.sequence() == "sequence-b" &&
        f.timeline.transport().playhead() == frame(5) && f.view.time() == frame(5) &&
        f.context_keys.get(timeline_playing_key) == ContextValue(false), "Open did not show the start, paused");
    check(f.actions.invoke(play_pause_action), "play the opened sequence");
    f.document.replace(Document());
    check(!f.timeline.transport().playing() && !f.timeline.transport().range() && f.timeline.sequence().empty() &&
        !f.timeline.tick(f.context), "New kept playing");
    // A sequence without a valid range plays what a new sequence covers: frames 1 to 250 at 24 fps.
    f.document.apply(Change().create("sequence-d", sequence_type, {{duration_property, Time{-5}}}));
    check(f.timeline.transport().range() && f.timeline.transport().range()->duration == frame(250) &&
        f.timeline.transport().range()->start == frame(1), "a sequence without a valid range");
}

// The transport's polls and ticks read the sequence, never its keys, so a palette and playback cost the same with
// any number of keys.
void transport_polls_and_ticks_cost_no_keys() {
    struct Sized {
        Fixture f;
        explicit Sized(int keys) {
            Change change;
            change.create("sequence-1", sequence_type).create_child("sequence-1", "track-1", track_type)
                .create_child("track-1", "clip-1", clip_type, {{start_property, Time{}},
                    {duration_property, frame(240)}})
                .create("cube-1", cube_object_type, {{object_transform_property, Transform{}}})
                .create_child("clip-1", "channel-1", channel_type, {{target_property, Ref{"cube-1"}},
                    {channel_property_property, std::string("transform")},
                    {component_property, std::string("translation.x")}});
            for (int i = 0; i < keys; ++i)
                change.create_child("channel-1", "key-" + std::to_string(i), key_type, {{time_property, Time{i}},
                    {value_property, 1.0}});
            f.document.apply(change);
            check(f.actions.invoke(play_pause_action), "play");
        }
        // Twenty thousand ticks reach the timing floor; two hundred polls of each key step stay few, so a poll that
        // read the keys would cost two hundred reads of them and fail the ratio within seconds instead of hanging.
        void run() {
            for (int i = 0; i < 20000; ++i) {
                f.now += 1.0 / 240;
                check(f.timeline.tick(f.context), "a tick");
                if (i % 100 == 0)
                    check(f.actions.status(next_key_action).enabled && f.actions.status(previous_key_action).enabled,
                        "a poll");
            }
        }
    };
    constexpr int keys = 4000;
    Sized small(keys), large(8 * keys);
    const auto run_small = timed([] {}, [&] { small.run(); }), run_large = timed([] {}, [&] { large.run(); });
    const auto ratio = cost_ratio(run_small, run_large, constant_runs);
    check_that(ratio < constant_bound, "polls or ticks grow with the keys: " + std::to_string(ratio));
}

// A document with cube-1 and cube-2 and the sequence "seq" at 24 fps over frames 0 to 240, holding track-1.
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

const std::vector<std::pair<const char*, const CanvasLayer*>> scene_layers(const TimelineScene& scene) {
    return {{"rows", &scene.rows}, {"clips", &scene.clips}, {"clips.outside", &scene.clips_outside},
        {"keys", &scene.keys}, {"keys.outside", &scene.outside}};
}

const CanvasItem* find_item(const CanvasLayer& layer, std::string_view id) {
    for (const auto& item : *layer)
        if (item.id == id) return &item;
    return nullptr;
}

// The name of the layer that holds the item, or empty.
std::string layer_of(const TimelineScene& scene, std::string_view id) {
    std::string found;
    for (const auto& [name, layer] : scene_layers(scene))
        if (find_item(*layer, id)) found += name;
    return found;
}

const CanvasItem& item_in(const TimelineScene& scene, std::string_view id) {
    for (const auto& [name, layer] : scene_layers(scene))
        if (const auto* item = find_item(*layer, id)) return *item;
    throw std::runtime_error("no item " + std::string(id));
}

std::vector<std::string> sorted(std::vector<std::string> ids) {
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<std::string> members_of(const TimelineScene& scene, const std::string& item) {
    const auto found = scene.members.find(item);
    return found == scene.members.end() ? std::vector<std::string>{} : sorted(found->second);
}

std::string at(std::int64_t number) { return std::to_string(frame(number).flicks); }

void rows_follow_tracks_objects_and_properties() {
    SceneDocument s;
    s.track("track-2", "Track 2");
    s.clip("track-1", "clip-1", frame(0), frame(120));
    s.clip("track-1", "clip-2", frame(120), frame(120));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-1", frame(12));
    s.channel("clip-2", "red", "cube-1", object_color_property, "r");
    s.key("red", "red-1", frame(6));
    const auto rows = timeline_rows(s.document, "seq", {});
    // The later track, which wins where tracks meet, is on top, as in Blender and Resolve; each track's rows stay
    // under it.
    const std::vector<std::string> ids{"track/track-2", "track/track-1", "object/track-1/cube-1",
        "property/track-1/cube-1/transform", "property/track-1/cube-1/color"};
    check(rows.rows.size() == ids.size(), "five rows");
    const std::vector<TimelineRowKind> kinds{TimelineRowKind::Track, TimelineRowKind::Track, TimelineRowKind::Object,
        TimelineRowKind::Property, TimelineRowKind::Property};
    const std::vector<std::string> labels{"Track 2", "Track 1", "Cube 1", "Transform", "Color"};
    const std::vector<double> tops{0, 28, 56, 76, 96}, heights{28, 28, 20, 20, 20};
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto& row = rows.rows[i];
        check_that(row.id == ids[i], "row " + std::to_string(i) + " is " + row.id);
        check(row.kind == kinds[i] && row.label == labels[i], "a row's kind and label");
        check(row.top == tops[i] && row.height == heights[i], "a row's place");
        check(row.expanded, "rows start expanded");
    }
    check(rows.rows[1].track == "track-1" && rows.rows[2].object == "cube-1" && rows.rows[4].property == "color",
        "rows name their track, object and property");
    check(!rows.rows[0].expandable && rows.rows[1].expandable && rows.rows[2].expandable && !rows.rows[3].expandable,
        "rows with rows under them expand");
    check(rows.height == 116, "the rows' height");
    const auto collapsed = timeline_rows(s.document, "seq", {"object/track-1/cube-1"});
    check(collapsed.rows.size() == 3 && collapsed.rows[0].id == "track/track-2" &&
        collapsed.rows[2].id == "object/track-1/cube-1", "the object hides its properties");
    check(collapsed.rows[2].expandable && !collapsed.rows[2].expanded, "a collapsed row still expands");
    check(collapsed.height == rows.height - 40, "collapsing shrinks the height by the hidden rows");
    const auto track = timeline_rows(s.document, "seq", {"track/track-1"});
    check(track.rows.size() == 2 && track.rows[1].top == 28 && track.rows[1].id == "track/track-1" &&
        track.height == 56, "a collapsed track hides its rows");
    check(timeline_rows(s.document, "nothing", {}).rows.empty() && timeline_rows(s.document, "", {}).height == 0,
        "no sequence, no rows");
}

void diamonds_stand_for_keys_at_one_time() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-24", frame(24));
    s.key("y", "y-24", frame(24));
    s.key("x", "x-48", frame(48));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto scene = timeline_scene(s.document, "seq", rows);
    const auto id = "keys/property/track-1/cube-1/transform/" + at(24);
    check(layer_of(scene, id) == "keys", "the diamond is in the keys layer");
    const auto& diamond = item_in(scene, id);
    check(diamond.shape == CanvasShape::Marker && diamond.points.size() == 1, "a diamond is a marker");
    check(diamond.points[0].x == 24 && diamond.points[0].y == 58, "the diamond sits at its frame on its row");
    check(diamond.size_dp == timeline_key_size, "the diamond's size");
    check(diamond.accessible_name == "Key at frame 24", "the diamond's name");
    check(diamond.style.fill == "charts.yellow" && diamond.style.selected_fill == "list.activeSelectionBackground" &&
        diamond.style.selected_stroke == "focusBorder", "the diamond's colors");
    check(members_of(scene, id) == std::vector<std::string>{"x-24", "y-24"}, "the diamond stands for both keys");
    const auto summary = "summary/object/track-1/cube-1/" + at(24);
    check(layer_of(scene, summary) == "keys" && item_in(scene, summary).points[0].y == 38,
        "a summary on the object row");
    check(item_in(scene, summary).style.fill == "charts.orange", "the summary's color");
    check(members_of(scene, summary) == std::vector<std::string>{"x-24", "y-24"}, "the summary's keys");
    const auto later = "keys/property/track-1/cube-1/transform/" + at(48);
    check(members_of(scene, later) == std::vector<std::string>{"x-48"}, "one key alone");
    check(members_of(scene, "clip/clip-1") == std::vector<std::string>{"clip-1"}, "a clip stands for itself");
    const auto& clip = item_in(scene, "clip/clip-1");
    check(clip.shape == CanvasShape::RoundedRect && clip.accessible_name == "Clip clip-1", "the clip's item");
    check(clip.points[0].x == 0 && clip.points[1].x == 240, "the clip spans its frames");
    check(clip.style.fill == "charts.blue" && clip.style.selected_fill == "list.activeSelectionBackground" &&
        clip.style.selected_stroke == "focusBorder", "the clip's colors");
    const auto& label = item_in(scene, "label/clip-1");
    check(label.shape == CanvasShape::Text && label.text == "Clip clip-1" && !label.hit_testable, "the clip's label");
    check(label.text_inset_dp > timeline_clip_edge, "the clip name clears the trim handles");
    for (const auto& row : rows.rows)
        check(layer_of(scene, "separator/" + row.id) == "rows", "every row has a separator");
    Selection selection;
    selection.select("x-24");
    auto selected = sorted(scene.selected_items(selection));
    check(selected.empty(), "one of two keys selects no diamond");
    selection.add("y-24");
    selection.add("clip-1");
    selected = sorted(scene.selected_items(selection));
    check(selected == sorted({id, summary, "clip/clip-1"}), "both keys select the diamond and the summary");
    // A diamond keeps its ID while its set keeps its time.
    s.document.apply(Change().set("y-24", value_property, 5.0));
    const auto again = timeline_scene(s.document, "seq", rows);
    check(members_of(again, id) == std::vector<std::string>{"x-24", "y-24"}, "a value edit keeps the diamond");
}

void keys_show_only_inside_their_clip() {
    SceneDocument s;
    // As a split leaves them: both halves hold every key, and the right half continues the content time.
    s.clip("track-1", "left", frame(0), frame(48));
    s.clip("track-1", "right", frame(48), frame(48), frame(48));
    s.channel("left", "lx", "cube-1", object_transform_property, "translation.x");
    s.channel("right", "rx", "cube-1", object_transform_property, "translation.x");
    for (const auto* channel : {"lx", "rx"}) {
        s.key(channel, std::string(channel) + "-12", frame(12));
        s.key(channel, std::string(channel) + "-60", frame(60));
    }
    auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    const auto row = std::string("keys/property/track-1/cube-1/transform/");
    check(members_of(scene, row + at(12)) == std::vector<std::string>{"lx-12"}, "the left half draws its key");
    check(members_of(scene, row + at(60)) == std::vector<std::string>{"rx-60"}, "the right half draws its key");
    // A moved half draws its keys at their new sequence times, and still none outside its window.
    s.document.apply(Change().set("right", start_property, frame(100)));
    scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(members_of(scene, row + at(112)) == std::vector<std::string>{"rx-60"}, "a moved key");
    check(item_in(scene, row + at(112)).points[0].x == 112, "drawn at its sequence frame");
    check(members_of(scene, row + at(60)).empty() && members_of(scene, row + at(64)).empty(),
        "no key outside its clip");
    std::size_t diamonds = 0;
    for (const auto& item : *scene.keys) diamonds += item.id.rfind("keys/", 0) == 0;
    check(diamonds == 2, "two diamonds");
}

void muted_tracks_and_far_keys() {
    SceneDocument s;
    s.track("track-2", "Muted", true);
    // Content time equals sequence time in clip-1.
    s.clip("track-1", "clip-1", frame(-240), frame(722), frame(-240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-first", frame(-240));
    s.key("x", "x-last", frame(480));
    s.key("x", "x-past", frame(481));
    s.clip("track-2", "clip-2", frame(0), frame(240));
    s.channel("clip-2", "m", "cube-1", object_transform_property, "translation.x");
    s.key("m", "m-24", frame(24));
    const Time second{flicks_per_second};
    s.clip("track-1", "far", Time{time_limit} - second, second);
    s.channel("far", "f", "cube-2", object_transform_property, "translation.x");
    s.key("f", "f-1", second - Time{1});
    const auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(item_in(scene, "clip/clip-1").style.fill == "charts.blue", "a clip");
    check(item_in(scene, "clip/clip-2").style.fill == "disabledForeground", "a muted track's clip");
    const auto& label = item_in(scene, "label/clip-1").style;
    const auto& muted_label = item_in(scene, "label/clip-2").style;
    check(label.fill != muted_label.fill && !label.selected_fill.empty() &&
        label.selected_fill == muted_label.selected_fill, "clip name ink follows the muted and selected fills");
    const auto muted = "keys/property/track-2/cube-1/transform/" + at(24);
    check(item_in(scene, muted).style.fill == "disabledForeground", "a muted track's key");
    check(item_in(scene, "summary/object/track-2/cube-1/" + at(24)).style.fill == "disabledForeground",
        "a muted track's summary");
    check(item_in(scene, muted).style.selected_fill == "list.activeSelectionBackground", "a muted key selects");
    const auto row = std::string("keys/property/track-1/cube-1/transform/");
    check(layer_of(scene, row + at(-240)) == "keys" && layer_of(scene, row + at(480)) == "keys",
        "keys at the widened range's edges stay in the keys layer");
    check(layer_of(scene, row + at(481)) == "keys.outside", "a key past it goes outside");
    const auto far = "keys/property/track-1/cube-2/transform/" + std::to_string(time_limit - 1);
    check(layer_of(scene, far) == "keys.outside", "a far key lands in the outside layer only");
    check(layer_of(scene, "summary/object/track-1/cube-2/" + std::to_string(time_limit - 1)) == "keys.outside",
        "and its summary");
    check(item_in(scene, far).points[0].x == frame_at(Time{time_limit - 1}, FrameRate{24, 1}), "at its frame");
    check(scene.outside->size() == 4, "the outside layer holds only the far keys");
    check(layer_of(scene, "clip/far") == "clips.outside" && layer_of(scene, "label/far") == "clips.outside",
        "a far clip and its label go to the outside clips layer");
    check(layer_of(scene, "clip/clip-1") == "clips", "a clip reaching past the range stays");
    check(scene.clips_outside->size() == 2, "the outside clips layer holds only the far clip");
    for (const auto& item : *scene.rows)
        check(item.points[0].x == -240 && item.points[1].x == 480, "a separator spans the widened range only");
}

void left_out_items_are_not_drawn() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(120));
    s.clip("track-1", "clip-2", frame(120), frame(120));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.channel("clip-2", "x2", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("y", "y-24", frame(24));
    s.key("x2", "x-150", frame(30));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(24);
    const auto summary = "summary/object/track-1/cube-1/" + at(24);
    {
        const std::string left = "clip-1";
        const auto scene = timeline_scene(s.document, "seq", rows, {left});
        for (const auto& id : {std::string("clip/clip-1"), std::string("label/clip-1"), diamond, summary}) {
            check_that(layer_of(scene, id).empty(), id + " is drawn while " + left + " is left out");
            check_that(!scene.members.count(id), id + " has members while left out");
        }
        check(!layer_of(scene, "clip/clip-2").empty() && !layer_of(scene, "label/clip-2").empty(), "the other clip");
        check(members_of(scene, "keys/property/track-1/cube-1/transform/" + at(150)) ==
            std::vector<std::string>{"x-150"}, "the other clip's key");
    }
    auto scene = timeline_scene(s.document, "seq", rows, {"x-24"});
    check(members_of(scene, diamond) == std::vector<std::string>{"y-24"}, "a left-out key leaves its diamond");
    check(members_of(scene, summary) == std::vector<std::string>{"y-24"}, "and its summary");
    scene = timeline_scene(s.document, "seq", rows, {"x-24", "y-24"});
    check(layer_of(scene, diamond).empty() && !scene.members.count(diamond), "a diamond left with no keys");
    check(layer_of(scene, summary).empty(), "and its summary");
    // left_out holds document IDs only: an item ID leaves nothing out.
    scene = timeline_scene(s.document, "seq", rows, {"clip/clip-1", diamond});
    check(layer_of(scene, "clip/clip-1") == "clips" && layer_of(scene, diamond) == "keys", "item IDs are not left out");
}

void property_row_construction_scales_with_channels() {
    const auto trial = [](int properties) {
        SceneDocument s;
        s.clip("track-1", "clip", Time{}, frame(240));
        Change change;
        for (int i = 0; i < properties; ++i)
            change.create_child("clip", "ch-" + std::to_string(i), channel_type, {{target_property, Ref{"cube-1"}},
                {channel_property_property, "property-" + std::to_string(i)}});
        s.document.apply(change);
        auto document = std::make_shared<Document>(std::move(s.document));
        const auto rows = timeline_rows(*document, "seq", {});
        check(rows.rows.size() == static_cast<std::size_t>(properties + 2), "one row per distinct property");
        for (int i = 0; i < properties; ++i)
            check(rows.rows[static_cast<std::size_t>(i + 2)].property == "property-" + std::to_string(i),
                "property rows lost first-channel order");
        return timed([] {}, [document] {
            for (int repeat = 0; repeat < 32; ++repeat) timeline_rows(*document, "seq", {});
        });
    };
    const auto small = trial(512), large = trial(4096);
    const auto ratio = cost_ratio(small, large, linear_runs);
    check_that(ratio < linear_bound, "property row construction is not linear: " + std::to_string(ratio));
}

void scene_cost_follows_the_keys() {
    struct Sized {
        SceneDocument s;
        TimelineRows rows;
        std::vector<std::string> ids;
        TimelineScene scene;

        explicit Sized(int keys) {
            constexpr int per_channel = 20;
            Change change;
            change.create_child("track-1", "clip-1", clip_type, {{start_property, Time{}},
                {duration_property, frame(240)}});
            ids.reserve(keys + 1);
            for (int c = 0; c < keys / (2 * per_channel); ++c) {
                const auto cube = "c-" + std::to_string(c);
                change.create(cube, cube_object_type, {{object_transform_property, Transform{}}});
                for (const auto* component : {"translation.x", "translation.y"}) {
                    const auto channel = cube + "-" + component;
                    change.create_child("clip-1", channel, channel_type, {{target_property, Ref{cube}},
                        {channel_property_property, std::string(object_transform_property)},
                        {component_property, std::string(component)}});
                    for (int k = 0; k < per_channel; ++k) {
                        ids.push_back(channel + "-" + std::to_string(k));
                        change.create_child(channel, ids.back(), key_type, {{time_property, frame(k * 3)},
                            {value_property, double(k)}});
                    }
                }
            }
            s.document.apply(change);
            // One far key in its own clip.
            const Time second{flicks_per_second};
            s.clip("track-1", "far", Time{time_limit} - second, second);
            s.channel("far", "f", "cube-1", object_transform_property, "translation.x");
            s.key("f", "f-1", second - Time{1});
            ids.push_back("f-1");
            s.clip("track-1", "far-before", Time{-time_limit}, second);
            rows = timeline_rows(s.document, "seq", {});
            scene = timeline_scene(s.document, "seq", rows);
        }
        void build() { scene = timeline_scene(s.document, "seq", rows); }
    };
    constexpr int keys = 1000, growth = 8, builds = 4;
    Sized small(keys), large(growth * keys);
    check(large.scene.members.size() > 7 * small.scene.members.size(), "the large scene holds eight times the items");
    for (const auto* far : {"clip/far", "clip/far-before"})
        check(layer_of(small.scene, far) == "clips.outside", "far clips go to the outside clips layer");
    const auto build_small = timed([] {}, [&] { for (int i = 0; i < builds; ++i) small.build(); });
    const auto build_large = timed([] {}, [&] { for (int i = 0; i < builds; ++i) large.build(); });
    auto ratio = cost_ratio(build_small, build_large, linear_runs);
    check_that(ratio < linear_bound, "building the scene grows faster than the keys: " + std::to_string(ratio));

    // Map the same 32,000 keys in eight independent selections or one. Reusing a single small selection would
    // keep its index hot throughout the batch. Replicate only the IDs and membership, not the document or layers.
    struct Mapping {
        TimelineScene scene;
        Selection all;
        std::size_t diamonds;

        Seconds select() const {
            const auto start = std::chrono::steady_clock::now();
            const auto items = scene.selected_items(all);
            const auto elapsed = std::chrono::steady_clock::now() - start;
            check(items.size() > 1 && items.size() == diamonds, "all diamonds and no clips are selected");
            return elapsed;
        }
    };
    const auto selection_batch = [&](int groups) -> Trial {
        const int copies = 4 * growth / groups;
        std::vector<Mapping> batch(groups);
        for (int group = 0; group < groups; ++group) {
            auto& mapping = batch[group];
            mapping.diamonds = copies * (small.scene.keys->size() + small.scene.outside->size());
            mapping.scene.members.reserve(copies * small.scene.members.size());
            std::vector<std::string> ids;
            ids.reserve(copies * small.ids.size());
            for (int i = 0; i < copies; ++i) {
                const auto prefix = std::to_string(group * copies + i) + "/";
                for (const auto& id : small.ids) ids.push_back(prefix + id);
                for (const auto& [item, objects] : small.scene.members) {
                    auto& members = mapping.scene.members[prefix + item];
                    members.reserve(objects.size());
                    for (const auto& object : objects) members.push_back(prefix + object);
                }
            }
            mapping.all.replace(std::move(ids));
        }
        return [batch = std::move(batch)] {
            for (const auto& mapping : batch) mapping.select();
            Seconds elapsed{};
            for (const auto& mapping : batch) elapsed += mapping.select();
            return elapsed;
        };
    };
    ratio = growth * cost_ratio(selection_batch(growth), selection_batch(1), linear_runs);
    check_that(ratio < linear_bound, "mapping a selection grows faster than the keys: " + std::to_string(ratio));
}

void the_ruler_labels_frames_and_keeps_tick_ids() {
    TimeAxis axis;
    axis.frames_per_dp = 0.25;
    axis.width = 400;
    const auto ruler = ruler_layer(axis, 24);
    // 4 dp per frame: 5-frame ticks, majors every 10 frames.
    const auto* tick = find_item(ruler, "ruler.tick/5");
    check(tick && tick->shape == CanvasShape::Rect && tick->points[0].x == 5, "a tick at frame 5");
    check(tick->style.fill == "editorRuler.foreground" && !tick->hit_testable, "a tick's look");
    check(!find_item(ruler, "ruler.label/5"), "a minor tick has no label");
    const auto* label = find_item(ruler, "ruler.label/10");
    check(label && label->shape == CanvasShape::Text && label->text == "10", "a major tick's label");
    check(label->style.fill == "descriptionForeground" && !label->hit_testable, "a label's look");
    for (const auto& item : *ruler) check(item.points[1].y <= timeline_ruler_height, "within the ruler's height");
    // A pan keeps the IDs of the ticks still in view.
    auto panned = axis;
    panned.scroll(7);
    const auto moved = ruler_layer(panned, 24);
    for (const auto* id : {"ruler.tick/5", "ruler.tick/50", "ruler.label/10", "ruler.label/50"}) {
        const auto* before = find_item(ruler, id);
        const auto* after = find_item(moved, id);
        check_that(before && after && before->points.size() == after->points.size() &&
            std::equal(before->points.begin(), before->points.end(), after->points.begin(),
                [](CanvasPoint a, CanvasPoint b) { return a.x == b.x && a.y == b.y; }),
            std::string(id) + " moved or changed its ID");
    }
    // A label reaching into the view from a major tick left of it is drawn, so it does not pop in.
    auto left = axis;
    left.first_frame = 12;
    check(find_item(ruler_layer(left, 24), "ruler.label/10") != nullptr, "a label entering the view");
    // At 24000/1001 a seconds tick lies between frames: its label is the rounded frame, the tick stays exact.
    TimeAxis seconds;
    seconds.width = 400;
    const double ntsc = 24000.0 / 1001;
    const auto ticks = seconds.ticks(16, ntsc);
    check(ticks.size() > 5 && ticks[5].major && ticks[5].index == 5, "seconds ticks");
    const auto fractional = ruler_layer(seconds, ntsc);
    std::size_t labels = 0;
    for (const auto& item : *fractional) {
        if (item.shape != CanvasShape::Text) continue;
        ++labels;
        if (item.text != "120") continue;
        check(item.points[0].x > ticks[5].frame && item.points[0].x - ticks[5].frame < 4,
            "the label sits by its tick");
    }
    check(labels > 0, "labels at 23.976");
    bool exact = false;
    for (const auto& item : *fractional)
        exact = exact || (item.shape == CanvasShape::Rect && item.points[0].x == ticks[5].frame);
    check(exact, "the tick stays at its exact frame");
    check(ruler_layer(TimeAxis{0, 1, 0, -1}, 24)->empty(), "no ticks, no items");
}

void scene_items_use_theme_colors_and_one_text_size() {
    SceneDocument s;
    s.track("track-2", "Muted", true);
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.clip("track-2", "clip-2", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-2", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-1", frame(1));
    s.key("y", "y-1", frame(1));
    const auto scene = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    TimeAxis axis;
    axis.width = 800;
    std::vector<const CanvasItem*> items;
    for (const auto& [name, layer] : scene_layers(scene))
        for (const auto& item : **layer) items.push_back(&item);
    for (const auto& item : *ruler_layer(axis, 24)) items.push_back(&item);
    const auto playhead = playhead_layer(12, 300);
    for (const auto& item : *playhead) items.push_back(&item);
    float size = 0;
    for (const auto* item : items) {
        for (const auto& color : {item->style.fill, item->style.stroke, item->style.selected_fill,
                 item->style.selected_stroke})
            check_that(color.empty() || vscode_color_registry().contains(color), "unknown color " + color);
        if (item->shape != CanvasShape::Text) continue;
        check(size == 0 || item->size_dp == size, "one text size");
        size = item->size_dp;
    }
    check(size > 0, "the scene has text");
    check(playhead->size() == 1 && (*playhead)[0].id == "playhead", "one playhead");
    const auto& line = (*playhead)[0];
    check(line.points[0].x == 12 && line.points[0].y == 0 && line.points[1].y == 300, "the playhead's place");
    check(line.style.fill == "focusBorder" && !line.hit_testable, "the playhead's look");
}

void layers_rebuild_what_changed() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-48", frame(48));
    DocumentChange last;
    const auto token = s.document.subscribe([&](const DocumentChange& change) { last = change; });
    TimelineLayers layers;
    TimeAxis axis;
    axis.width = 400;
    layers.update(s.document, "seq", {});
    layers.set_ruler(axis, 24);
    layers.set_playhead(0, 200);
    using Builds = TimelineLayers::Builds;
    const auto same = [](const Builds& a, const Builds& b) {
        return a.rows == b.rows && a.clips == b.clips && a.clips_outside == b.clips_outside && a.keys == b.keys &&
            a.outside == b.outside && a.ruler == b.ruler && a.playhead == b.playhead;
    };
    auto expected = layers.builds();
    check(expected.rows == 1 && expected.clips == 1 && expected.clips_outside == 1 && expected.keys == 1 &&
        expected.outside == 1 &&
        expected.ruler == 1 && expected.playhead == 1, "each layer built once");
    const auto keys = layers.scene().keys;
    // A playhead move rebuilds the playhead alone, and the same frame nothing.
    layers.set_playhead(12, 200);
    ++expected.playhead;
    check(same(layers.builds(), expected), "a playhead move rebuilds only the playhead");
    check((*layers.playhead())[0].points[0].x == 12, "the playhead moved");
    layers.set_playhead(12, 200);
    check(same(layers.builds(), expected), "an unchanged playhead");
    // A selection change rebuilds nothing: selected looks come from the canvas's selection.
    Selection selection;
    selection.add_all({"x-24", "x-48", "clip-1"});
    check(layers.scene().selected_items(selection).size() == 5, "the selected items");
    selection.clear();
    check(layers.scene().selected_items(selection).empty() && same(layers.builds(), expected),
        "a selection change rebuilds no layer");
    // A stored edit of the cube touches nothing the timeline draws.
    Transform moved;
    moved.translation.x = 3;
    s.document.apply(Change().set("cube-1", object_transform_property, moved));
    check(!layers.affected_by(s.document, last), "a stored edit leaves the timeline alone");
    // A key's new time changes the keys layer only.
    s.document.apply(Change().set("x-48", time_property, frame(60)));
    check(layers.affected_by(s.document, last), "a key edit affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.keys;
    check(same(layers.builds(), expected), "a key edit rebuilds only the keys layer");
    check(layers.scene().keys != keys, "the keys layer is new");
    // A value edit draws the same items, so it affects nothing the timeline draws.
    s.document.apply(Change().set("x-48", value_property, 2.0));
    check(!layers.affected_by(s.document, last), "a value edit affects the timeline");
    layers.update(s.document, "seq", {});
    check(same(layers.builds(), expected), "an unchanged layer keeps its pointer");
    // Muting changes the clips' and the keys' colors.
    s.document.apply(Change().set("track-1", mute_property, true));
    check(layers.affected_by(s.document, last), "a mute affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.clips;
    ++expected.keys;
    check(same(layers.builds(), expected), "a mute rebuilds the clips and the keys");
    // A renamed target changes a row's label, which no layer draws.
    s.document.apply(Change().set("cube-1", object_name_property, std::string("Renamed")));
    check(layers.affected_by(s.document, last), "a rename of a target affects the rows");
    layers.update(s.document, "seq", {});
    check(same(layers.builds(), expected) && layers.rows().rows[1].label == "Renamed", "a rename relabels a row");
    // A new channel adds rows.
    s.channel("clip-1", "c2", "cube-2", object_transform_property, "translation.x");
    check(layers.affected_by(s.document, last), "a new channel affects the timeline");
    layers.update(s.document, "seq", {});
    ++expected.rows;
    check(same(layers.builds(), expected), "new rows rebuild the rows layer");
    // The ruler follows its axis only.
    layers.set_ruler(axis, 24);
    check(same(layers.builds(), expected), "an unchanged axis");
    axis.scroll(3);
    layers.set_ruler(axis, 24);
    ++expected.ruler;
    check(same(layers.builds(), expected), "a pan rebuilds only the ruler");
    s.document.unsubscribe(token);
}

// Each drawn clip names its label's item, its own ID escaped, so a reader never splits or guesses an ID.
void clips_name_their_labels() {
    SceneDocument s;
    s.clip("track-1", "a/b%c", frame(0), frame(10));
    s.clip("track-1", "plain", frame(20), frame(10));
    const auto rows = timeline_rows(s.document, "seq", {});
    const auto scene = timeline_scene(s.document, "seq", rows, {"plain"});
    const auto label = scene.labels.find("clip/a%2Fb%25c");
    check(label != scene.labels.end() && label->second == "label/a%2Fb%25c", "the escaped clip's label");
    check(find_item(scene.clips, label->second) && find_item(scene.clips, label->second)->shape == CanvasShape::Text,
        "the label item is not in the clips layer");
    check(scene.labels.size() == 1 && !scene.labels.count("clip/plain"), "a left-out clip names a label");
}

// The scene reads a key's time and whether its values are finite, so an edit of a key's value, handles or
// interpolation that keeps them finite affects nothing it draws, and every other edit under the sequence does: a value
// that becomes non-finite or finite again, a time, a key created, removed or moved to another channel, and an edit of
// its channel, clip or track.
void value_edits_leave_the_scene_alone() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "y", "cube-1", object_transform_property, "translation.y");
    s.key("x", "x-24", frame(24));
    s.key("x", "x-48", frame(48));
    DocumentChange last;
    const auto token = s.document.subscribe([&](const DocumentChange& change) { last = change; });
    TimelineLayers layers;
    layers.update(s.document, "seq", {});
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(frame(48).flicks);
    check(find_item(layers.scene().keys, diamond) != nullptr, "the diamond at frame 48");
    const auto apply = [&](const Change& change) {
        s.document.apply(change);
        return layers.affected_by(s.document, last);
    };
    const auto refresh = [&] { layers.update(s.document, "seq", {}); };
    const double infinity = std::numeric_limits<double>::infinity();
    check(!apply(Change().set("x-48", value_property, 7.0)) &&
        !apply(Change().set("x-48", interpolation_property, std::string("bezier"))) &&
        !apply(Change().set("x-48", left_time_property, Time{-frame(4).flicks})
            .set("x-48", right_time_property, frame(4)).set("x-48", left_value_property, 1.0)
            .set("x-48", right_value_property, -1.0)) &&
        !apply(Change().unset("x-48", interpolation_property)), "a finite value edit affected the scene");
    check(apply(Change().set("x-48", value_property, std::nan(""))), "a value that became NaN did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key with a NaN value is drawn");
    check(!apply(Change().set("x-48", value_property, infinity)), "a key that stayed non-finite affected it");
    check(apply(Change().set("x-48", value_property, 3.0)), "a value that became finite again did not affect it");
    refresh();
    check(find_item(layers.scene().keys, diamond) != nullptr, "the key that became finite is not drawn");
    check(apply(Change().set("x-48", right_value_property, infinity)), "a non-finite handle value did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key with a non-finite handle value is drawn");
    check(apply(Change().unset("x-48", right_value_property)), "a finite handle value again did not affect it");
    refresh();
    check(apply(Change().unset("x-48", value_property)), "a removed value did not affect it");
    refresh();
    check(!find_item(layers.scene().keys, diamond), "a key without a value is drawn");
    check(apply(Change().set("x-48", value_property, 1.0)), "a value set again did not affect it");
    refresh();
    check(apply(Change().set("x-48", time_property, frame(60))), "a key's time did not affect it");
    refresh();
    check(apply(Change().set("x-48", time_property, frame(48)).set("x-48", value_property, 5.0)),
        "a time and a value together did not affect it");
    refresh();
    check(apply(Change().create_child("x", "x-96", key_type, {{time_property, frame(96)}, {value_property, 1.0}})),
        "a new key did not affect it");
    refresh();
    check(apply(Change().remove("x-96")), "a removed key did not affect it");
    refresh();
    check(apply(Change().move("x-48", "y")), "a key moved to another channel did not affect it");
    refresh();
    check(apply(Change().set("y", component_property, std::string("translation.z"))), "a channel edit");
    refresh();
    check(apply(Change().set("clip-1", start_property, frame(1))), "a clip edit did not affect it");
    refresh();
    check(apply(Change().set("track-1", mute_property, true)), "a track edit did not affect it");
    refresh();
    check(!apply(Change().set("x-24", value_property, 9.0)), "a value edit after the others affected the scene");
    s.document.unsubscribe(token);
}

void scene_ids_escape_document_ids() {
    SceneDocument s;
    Change change;
    for (const auto* object : {"b/c", "c", "x%2Fy", "x/y"})
        change.create(object, cube_object_type, {{object_transform_property, Transform{}}});
    s.document.apply(change);
    // Joined raw, track "a" with object "b/c" and track "a/b" with object "c" give one row ID, and so do the objects
    // "x%2Fy" and "x/y" once a slash is written as %2F.
    s.track("a", "A");
    s.track("a/b", "A B");
    s.clip("a", "clip/a", frame(0), frame(240));
    s.clip("a/b", "clip-ab", frame(0), frame(240));
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip/a", "ch-a", "b/c", "p", "");
    s.channel("clip-ab", "ch-ab", "c", "p", "");
    s.channel("clip-1", "ch-pct", "x%2Fy", "p", "");
    s.channel("clip-1", "ch-slash", "x/y", "p", "");
    s.key("ch-a", "key-a", frame(24));
    s.key("ch-ab", "key-ab", frame(24));
    s.key("ch-pct", "key-pct", frame(24));
    s.key("ch-slash", "key-slash", frame(24));
    const auto rows = timeline_rows(s.document, "seq", {});
    check(rows.rows.size() == 11, "eleven rows");
    std::unordered_set<std::string> row_ids;
    for (const auto& row : rows.rows) check_that(row_ids.insert(row.id).second, "duplicate row ID " + row.id);
    const auto scene = timeline_scene(s.document, "seq", rows);
    // Canvas::set_layer() refuses an item ID that any layer of the canvas already holds.
    std::unordered_set<std::string> item_ids;
    for (const auto& [name, layer] : scene_layers(scene))
        for (const auto& item : **layer) check_that(item_ids.insert(item.id).second, "duplicate item ID " + item.id);
    const std::vector<std::tuple<std::string, std::string, std::string>> expected{{"a", "b/c", "key-a"},
        {"a/b", "c", "key-ab"}, {"track-1", "x%2Fy", "key-pct"}, {"track-1", "x/y", "key-slash"}};
    for (const auto& [track, object, key] : expected) {
        std::size_t found = 0;
        for (const auto& row : rows.rows) {
            if (row.track != track || row.object != object) continue;
            const auto& prefix = row.kind == TimelineRowKind::Property ? "keys/" : "summary/";
            const auto id = prefix + row.id + "/" + at(24);
            check_that(members_of(scene, id) == std::vector<std::string>{key}, key + " is not alone on its row");
            check_that(item_in(scene, id).points[0].y == row.top + row.height / 2, key + " is not on its row");
            ++found;
        }
        check_that(found == 2, key + " has no object and property row");
    }
    check(members_of(scene, "clip/" + std::string("clip%2Fa")) == std::vector<std::string>{"clip/a"},
        "a clip ID with a slash is escaped");
}

void host_transport_methods_drive_timeline() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    check(f.timeline.seek(frame(12), false) && f.timeline.transport().playhead() == frame(12) &&
        f.view.time() == frame(12), "host seek");
    f.timeline.set_loop(false);
    check(!f.timeline.transport().loop() && f.context_keys.get(timeline_loop_key) == ContextValue(false),
        "host set_loop");
    check(f.timeline.set_playing(true) && f.timeline.transport().playing() &&
        f.context_keys.get(timeline_playing_key) == ContextValue(true), "host play");
    f.now += 2.0 / 24;
    check(f.timeline.tick(f.context) && f.view.time() == frame(14), "playback after host play");
    check(f.timeline.set_playing(false) && !f.timeline.transport().playing() &&
        f.context_keys.get(timeline_playing_key) == ContextValue(false), "host pause");
}

void scene_text_goes_through_translate() {
    SceneDocument s;
    s.clip("track-1", "clip-1", frame(0), frame(240));
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.channel("clip-1", "r", "cube-1", object_color_property, "r");
    s.channel("clip-1", "p", "cube-1", "pressure", "");
    s.key("x", "x-24", frame(24));
    std::vector<std::string> asked;
    const Translate translate = [&](std::string_view english) {
        asked.emplace_back(english);
        if (english == "Transform") return std::string("Transformation");
        if (english == "Color") return std::string("Farbe");
        if (english == "Key at frame {frame}") return std::string("Bild {frame}: Schlüssel");
        if (english == "Keys at frame {frame}") return std::string("Bild {frame}: Schlüssel (alle)");
        return "?" + std::string(english);
    };
    const auto rows = timeline_rows(s.document, "seq", {}, &translate);
    std::vector<std::string> labels;
    for (const auto& row : rows.rows) labels.push_back(row.label);
    check(labels == std::vector<std::string>{"Track 1", "Cube 1", "Transformation", "Farbe", "Pressure"},
        "property labels are translated, an unknown property's is not");
    check(std::find(asked.begin(), asked.end(), "Pressure") == asked.end() &&
        std::find(asked.begin(), asked.end(), "Track 1") == asked.end(), "names and unknown properties stay");
    const auto scene = timeline_scene(s.document, "seq", rows, {}, &translate);
    check(item_in(scene, "keys/property/track-1/cube-1/transform/" + at(24)).accessible_name ==
        "Bild 24: Schlüssel", "a diamond's name is one translated sentence");
    check(item_in(scene, "summary/object/track-1/cube-1/" + at(24)).accessible_name ==
        "Bild 24: Schlüssel (alle)", "a summary's name is one translated sentence");
    const auto plain = timeline_scene(s.document, "seq", timeline_rows(s.document, "seq", {}));
    check(item_in(plain, "summary/object/track-1/cube-1/" + at(24)).accessible_name == "Keys at frame 24",
        "the English source");
}



// The view's harness draws on OpenGL, or on Dawn when the test runs with --dawn.
#ifdef RMLUI_VISUAL_CANVAS_DAWN
GpuDevice* dawn_gpu = nullptr;
#endif

std::unique_ptr<CanvasHarness> view_harness(float ratio, int width = 1000, int height = 700) {
#ifdef RMLUI_VISUAL_CANVAS_DAWN
    if (dawn_gpu) return std::make_unique<CanvasHarness>(ratio, width, height, *dawn_gpu);
#endif
    return std::make_unique<CanvasHarness>(ratio, width, height);
}

// A content element filling the harness's content document, which module panes mount under, with the timeline's
// sheet after the theme sheet.
struct ViewHost {
    std::unique_ptr<CanvasHarness> h;
    Rml::Element* content = nullptr;

    explicit ViewHost(float ratio) : h(view_harness(ratio)) {
        h->add_content_sheet(timeline_stylesheet);
        auto element = h->body().GetOwnerDocument()->CreateElement("div");
        content = h->body().AppendChild(std::move(element));
        for (const auto& [name, value] : {std::pair<const char*, const char*>{"position", "absolute"},
                {"left", "0px"}, {"top", "0px"}, {"width", "100%"}, {"height", "100%"}})
            content->SetProperty(name, value);
    }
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

bool near_px(double a, double b, double ratio) { return std::abs(a - b) <= 1 / ratio + 1e-6; }

void each_harness(const std::function<void(float)>& run) {
    run(1);
    run(2);
}

void the_view_draws_rows_and_follows_the_playhead() {
    each_harness([](float ratio) {
        ViewFixture f(ratio);
        check(f.shows_text("No sequence yet."), "the empty state");
        check(f.timeline.canvas() && f.timeline.ruler(), "the canvases are not shown with the panel");
        f.click_button("Add Sequence");
        check(!f.timeline.sequence().empty() && f.sequences() == 1 && !f.shows_text("No sequence yet."),
            "Add Sequence did not make a current sequence");
        check(f.timeline.selection().size() == 1 && f.document.type(f.timeline.selection().objects()[0]) == track_type,
            "Add Sequence did not select what it created");
        f.add_cube_keyed_at({0, 0}, {48, 4});
        f.settle();
        check(f.timeline.canvas()->item_bounds("clip/" + f.clip()).has_value(), "no clip item");
        check(f.shows_text("Track 1") && f.shows_text(f.cube_label()) && f.shows_text("Transform"), "the header rows");
        f.ruler_click(24);
        check(f.timeline.transport().playhead() == f.frame(24) && f.view.time() == f.frame(24), "a ruler click");
        check(near_px(f.timeline.canvas()->item_bounds("playhead")->x, f.x_of(24), f.ratio()), "the playhead");
        check(near_px(f.ruler().item_bounds("playhead")->x, f.x_of(24), f.ratio()), "the ruler's playhead");
        check(f.shows_text("24"), "the frame readout");
        // A drag on the ruler seeks as it goes, and Alt leaves the time unsnapped.
        f.move_to(f.ruler(), {f.x_of(10), 4});
        f.h->context().ProcessMouseButtonDown(0, 0);
        // Exercise both sides of the snap threshold on the actual device grid.
        // At 2x a short pane's scrollbar can leave just 2.096 pixels per frame.
        const auto half = (f.x_of(30) + 0.5 * f.rows().view().scale_x) * ratio;
        f.move_to(f.ruler(), {std::ceil(half) / ratio, 4});
        f.settle();
        check(f.timeline.transport().playhead() == f.frame(31), "a ruler drag failed to round up");
        f.move_to(f.ruler(), {(std::ceil(half) - 1) / ratio, 4});
        f.settle();
        check(f.timeline.transport().playhead() == f.frame(30), "a ruler drag did not seek to the frame");
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        f.click_at(f.ruler(), {f.x_of(12) + 0.5 * f.rows().view().scale_x, 4}, Rml::Input::KM_ALT);
        const auto at = frame_at(f.timeline.transport().playhead(), {24, 1});
        check(at > 12.2 && at < 12.8, "an Alt click snapped");
    });
}

void items_can_cross_the_outside_layers() {
    ViewFixture f;
    f.keyed();
    const auto clip = f.clip();
    const auto sequence = f.first(sequence_type);
    f.document.apply(Change().set(clip, start_property, f.frame(600)));
    f.settle();
    f.focus_rows();
    check(f.rows().focus_item("clip/" + clip), "focus the outside clip");
    f.timeline.selection().select(clip);
    for (const auto duration : {400, 240, 400}) {
        check(bool(f.operators.run(set_sequence_range_operator,
            {{"start", Time{}}, {"duration", f.frame(duration)}})), "change the sequence range");
        f.settle();
        const auto scene = timeline_scene(f.document, sequence, timeline_rows(f.document, sequence, {}));
        const auto expected = duration == 400 ? "clips" : "clips.outside";
        check(layer_of(scene, "clip/" + clip) == expected, "the clip crossed its layer boundary");
        check(f.rows().focused_item() == "clip/" + clip && f.timeline.selection().contains(clip),
            "crossing layers lost item focus or selection");
        check(f.rows().item_bounds("label/" + clip).has_value(), "crossing layers lost the label");
        check(f.rows().item_bounds(f.diamond(600)).has_value(), "crossing layers lost the key");
    }
    check(f.undo.undo(), "undo the range change");
    f.settle();
}

void hiding_during_input_discards_the_remaining_events() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    const auto clip = f.clip();
    f.timeline.selection().select(clip);
    int hidden = 0;
    const auto listener = f.document.subscribe([&](const DocumentChange&) {
        if (!f.document.contains(clip)) {
            ++hidden;
            f.views.unregister_view(timeline_view);
        }
    });
    f.move_to(f.rows(), {30, 10});
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, 1}, 0);
    f.draw();
    f.document.unsubscribe(listener);
    check(hidden == 1 && !f.document.contains(clip) && !f.timeline.canvas(),
        "deletion did not hide the canvas exactly once");
}

void selection_uses_live_item_members() {
    ViewFixture f;
    f.keyed();
    check(bool(f.key("cube-1", "translation.y", f.frame(48))), "key the second component");
    f.settle();
    const auto item = f.diamond(48);
    const auto keys = f.keys_at(item);
    check(keys.size() == 2, "the diamond has two keys");
    f.move_to(f.rows(), f.centre(item));
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.document.apply(Change().set(keys.back(), time_property, f.frame(49)));
    f.draw();
    check(f.selected() == std::vector<std::string>{keys.front()}, "the click selected a key that left the diamond");
    const auto clip = f.clip();
    const std::string track(f.document.parent(clip));
    f.timeline.selection().select(track);
    f.document.apply(Change().remove(clip));
    for (const auto action : {AccessibleAction::Select, AccessibleAction::AddSelection}) {
        f.timeline.handle_accessibility({action, "host/canvas/timeline/item/clip/" + clip, ""});
        check(f.selected() == std::vector<std::string>{track}, "a vanished item's request changed selection");
        check(f.rows().focused_item() != "clip/" + clip, "a vanished item received focus");
    }
}

void item_navigation_before_the_first_tick() {
    for (const bool populated : {true, false}) {
        ViewFixture f;
        if (populated) f.keyed();
        f.timeline.detach(f.context);
        f.timeline.attach(f.context);
        f.draw([&] {
            f.rows().element()->Focus();
            f.h->context().ProcessKeyDown(Rml::Input::KI_END, Rml::Input::KM_CTRL);
            f.h->context().ProcessKeyUp(Rml::Input::KI_END, Rml::Input::KM_CTRL);
        });
        const std::string focused(f.rows().focused_item());
        if (populated) {
            check(!focused.empty(), "first-tick navigation did not focus an item");
            check(f.rows().neighbor(focused, CanvasKey::End).value_or(focused) == focused,
                "first-tick navigation did not focus the last item");
        } else {
            check(focused.empty(), "an empty document acquired item focus");
        }
    }
}

void enter_uses_focus_set_earlier_in_the_batch() {
    for (const bool prior_focus : {false, true}) {
        ViewFixture f;
        f.keyed();
        f.focus_rows();
        if (prior_focus) check(f.rows().focus_item("clip/" + f.clip()), "focus the first clip");
        for (const auto key : {Rml::Input::KI_END, Rml::Input::KI_RETURN}) {
            const int modifiers = key == Rml::Input::KI_END ? Rml::Input::KM_CTRL : 0;
            f.h->context().ProcessKeyDown(key, modifiers);
            f.h->context().ProcessKeyUp(key, modifiers);
        }
        f.draw();
        const std::string focused(f.rows().focused_item());
        const auto scene = timeline_scene(f.document, f.timeline.sequence(),
            timeline_rows(f.document, f.timeline.sequence(), {}));
        check(!focused.empty() && f.selected() == members_of(scene, focused),
            "Enter did not select the item focused earlier in the batch");
        f.timeline.selection().clear();
        check(f.timeline.handle_accessibility({AccessibleAction::Invoke,
            "host/canvas/timeline/item/clip/" + f.clip(), ""}), "invoke the clip");
        f.settle();
        check(f.selected() == std::vector<std::string>{f.clip()}, "Invoke lost its explicit target");
    }
}

void inexact_rate_trims_preserve_one_frame() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "clip-1", Time{}, Time{flicks_per_second});
    s.document.apply(Change().set("seq", frame_rate_numerator_property, std::int64_t(11)));
    f.document.replace(std::move(s.document));
    f.settle();
    for (const bool start : {true, false}) {
        const auto box = *f.rows().item_bounds("clip/clip-1");
        f.drag_by({start ? box.x + 2 : box.x + box.width - 2, box.y + box.height / 2}, start ? 20 : -20);
        check(f.stored_time("clip-1", duration_property) == Time{64145455}, "a trim kept less than one frame");
        check(f.undo.undo(), "undo the trim");
        f.settle();
    }
}

void add_clip_uses_the_remaining_flicks() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "existing", Time{1}, Time{1});
    s.document.apply(Change().set("seq", duration_property, Time{1}));
    f.document.replace(std::move(s.document));
    f.settle();
    f.click_button("Add Clip");
    const std::string created(f.timeline.selection().primary());
    check(!created.empty() && created != "existing" && f.document.parent(created) == "track-1" &&
        f.stored_time(created, start_property) == Time{} && f.stored_time(created, duration_property) == Time{1} &&
        f.count(track_type) == 1 && !f.timeline.take_refusal(), "Add Clip did not use the remaining flicks");
}

void invalid_range_uses_the_complete_default() {
    Fixture f;
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}}, {duration_property, Time{}},
        {frame_rate_numerator_property, std::int64_t(30)}, {frame_rate_denominator_property, std::int64_t(1)}})
        .create_child("seq", "track", track_type));
    const auto& range = f.timeline.transport().range();
    check(range && range->rate.numerator == 24 && range->rate.denominator == 1 && range->start == frame(1) &&
        range->duration == frame(250), "the fallback retained the stored rate");
    check(f.actions.invoke(last_frame_action) && f.timeline.transport().playhead() == frame(250),
        "the fallback's last frame");
    const auto scene = timeline_scene(f.document, "seq", timeline_rows(f.document, "seq", {}));
    check(scene.rows->size() == 1 && scene.rows->front().points[0].x == -249 &&
        scene.rows->front().points[1].x == 501, "the scene and transport disagree on the fallback rate");
}

void picker_and_headers_distinguish_delimiters_in_names() {
    bool picker_updated = false, header_updated = false;
    {
        ViewFixture f;
        f.document.apply(Change().create("a", sequence_type, {{object_name_property, std::string("A\nb\tB")}}));
        f.settle();
        f.document.apply(Change().set("a", object_name_property, std::string("A"))
            .create("b", sequence_type, {{object_name_property, std::string("B")}}));
        f.settle();
        auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
        picker_updated = picker && picker->GetNumOptions() == 2;
        picker->SetValue("b");
        f.settle();
        picker_updated = picker_updated && f.timeline.sequence() == "b";
    }
    {
        ViewFixture f;
        f.document.apply(Change().create("seq", sequence_type)
            .create_child("seq", "a\tb", track_type, {{object_name_property, std::string("C")}}));
        f.settle();
        f.document.apply(Change().remove("a\tb")
            .create_child("seq", "a", track_type, {{object_name_property, std::string("b\tC")}}));
        f.settle();
        f.click_button("Mute Track");
        const auto* mute = f.document.get("a", mute_property);
        header_updated = mute && std::get<bool>(*mute);
    }
    check(picker_updated, "delimiter-bearing names retained obsolete picker options");
    check(header_updated, "delimiter-bearing names retained an obsolete header target");
}

void extending_a_trim_previews_newly_visible_keys() {
    for (const bool start : {false, true}) {
        ViewFixture f;
        SceneDocument s;
        s.clip("track-1", "clip-1", frame(20), frame(20));
        s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
        s.key("x", "retained", frame(start ? -5 : 24));
        f.document.replace(std::move(s.document));
        f.settle();
        const auto item = f.diamond(start ? 15 : 44);
        const auto summary = "summary/object/track-1/cube-1/" + std::to_string(frame(start ? 15 : 44).flicks);
        check(!f.rows().item_bounds(item), "the retained key was already visible");
        const auto revision = f.document.revision();
        const auto clip = *f.rows().item_bounds("clip/clip-1");
        f.drag_by({start ? clip.x + 2 : clip.x + clip.width - 2, clip.y + clip.height / 2}, start ? -10 : 10,
            0, false);
        const auto preview = f.rows().item_bounds("drag/" + item);
        check(preview && f.rows().item_bounds("drag/" + summary) && f.document.revision() == revision,
            "the trim preview omitted the newly visible key or summary");
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        const auto committed = f.rows().item_bounds(item);
        check(committed && f.rows().item_bounds(summary) && near_px(preview->x, committed->x, f.ratio()),
            "the committed trim differs from its preview");
    }
}

void clip_focus_padding_stays_in_dp_after_zoom() {
    each_harness([](float ratio) {
        ViewFixture f(ratio);
        f.keyed();
        f.focus_rows();
        const auto item = "clip/" + f.clip();
        check(f.rows().focus_item(item), "focus the clip");
        f.settle();
        const auto padding_is_two = [&] {
            const auto box = f.rows().item_bounds(item), focus = f.rows().item_bounds("focus");
            return box && focus && near_px(box->x - focus->x, 2, ratio) &&
                near_px(focus->x + focus->width - box->x - box->width, 2, ratio);
        };
        check(padding_is_two(), "the initial clip focus padding");
        const double scale = f.rows().view().scale_x;
        f.wheel(f.rows(), {0, 10}, -8, Rml::Input::KM_CTRL);
        check(f.rows().view().scale_x > scale, "the rows did not receive the zoom");
        check(padding_is_two(), "zoom scaled the clip focus padding");
    });
}

void fitted_ruler_and_playhead_keep_every_column() {
    constexpr int width = 1084;
    constexpr double first = 1, scale = width / 250.0;
    auto h = view_harness(1, width, 64);
    Canvas canvas(h->body(), "hairlines");
    // The harness document shrinks to its content, so a percentage width on an empty canvas would resolve to zero.
    canvas.element()->SetProperty("position", "absolute");
    canvas.element()->SetProperty("left", "0px");
    canvas.element()->SetProperty("top", "0px");
    canvas.element()->SetProperty("width", std::to_string(width) + "px");
    canvas.element()->SetProperty("height", "64px");
    canvas.element()->SetProperty("background-color", "var(--vscode-editor-background)");
    canvas.set_view({{first, 0}, scale, 1});
    canvas.set_layer("ruler", 0, ruler_layer({first, 1 / scale, 0, width}, 24));
    // Frame 15 is a minor tick. End the playhead inside it so the same frame shows both hairlines separately.
    canvas.set_layer("playhead", 1, playhead_layer(15, 20));
    h->frame();
    const auto size = canvas.view_size();
    check_that(size.x == width && size.y == 64, "fitted canvas expected 1084x64, observed " +
        std::to_string(size.x) + "x" + std::to_string(size.y));
    const auto pixels = h->pixels();
    const auto at = [&](int x, int y) { return pixels.data() + (y * h->workbench_frame().width + x) * 4; };
    const auto rgba = [](const std::uint8_t* p) {
        return std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," +
            std::to_string(p[3]);
    };
    const auto tick = h->theme_color("editorRuler.foreground"), background = h->theme_color("editor.background");
    std::array<bool, width> ticks{};
    // The scene rounds each frame independently of its four-pixel translation for the origin at frame 1.
    const auto base = std::lround(-first * scale);
    for (int f = 5; f <= 250; f += 5) ticks[static_cast<std::size_t>(std::lround(f * scale) + base)] = true;
    for (int x = 0; x < width; ++x) {
        const auto* ruler = at(x, 22);
        const auto& expected = ticks[static_cast<std::size_t>(x)] ? tick : background;
        if (!std::equal(expected.begin(), expected.end(), ruler))
            check_that(false, "fitted ruler x=" + std::to_string(x) + " expected " + rgba(expected.data()) +
                " observed " + rgba(ruler));
        const bool playhead = !std::equal(ruler, ruler + 4, at(x, 18));
        if (playhead != (x == 61))
            check_that(false, "fitted playhead x=" + std::to_string(x) + " expected " +
                (x == 61 ? "playhead" : "ruler") + " observed " + rgba(at(x, 18)));
    }
}

void hairlines_stay_one_device_pixel_at_maximum_zoom() {
    auto h = view_harness(2);
    Canvas canvas(h->body(), "hairlines");
    canvas.element()->SetProperty("position", "absolute");
    canvas.element()->SetProperty("left", "0px");
    canvas.element()->SetProperty("top", "0px");
    canvas.element()->SetProperty("width", "400px");
    canvas.element()->SetProperty("height", "300px");
    canvas.set_view({{-100 / canvas_max_scale, 0}, canvas_max_scale, 1});
    h->frame();
    check(canvas.view_size().y >= 100, "the hairline canvas has no layout");
    std::vector<std::array<std::uint8_t, 4>> baseline;
    for (const int y : {100, 44})
        for (int x = 198; x < 204; ++x) baseline.push_back(h->pixel(x, y));
    canvas.set_layer("playhead", 1, playhead_layer(0, 100));
    h->frame();
    int columns = 0;
    for (int x = 198; x < 204; ++x) columns += h->pixel(x, 100) != baseline[static_cast<std::size_t>(x - 198)];
    check_that(columns == 1, "maximum-zoom playhead pixel columns: " + std::to_string(columns));
    canvas.remove_layer("playhead");
    TimeAxis axis;
    axis.first_frame = -100 / canvas_max_scale;
    axis.frames_per_dp = 1 / canvas_max_scale;
    axis.width = 200;
    canvas.set_layer("ruler", 0, ruler_layer(axis, 24));
    h->frame();
    columns = 0;
    for (int x = 198; x < 204; ++x)
        columns += h->pixel(x, 44) != baseline[static_cast<std::size_t>(6 + x - 198)];
    check_that(columns == 1, "maximum-zoom ruler tick pixel columns: " + std::to_string(columns));
}

void invalid_stored_rates_use_unsnapped_input() {
    ViewFixture f;
    f.keyed();
    f.document.apply(Change().set(f.timeline.sequence(), frame_rate_numerator_property, std::int64_t(0)));
    f.settle();
    f.wheel(f.rows(), {0, 10}, -6, Rml::Input::KM_CTRL);
    const auto& view = f.rows().view();
    f.click_at(f.ruler(), {(10.25 - view.origin.x) * view.scale_x, timeline_ruler_height / 2});
    check(std::abs(frame_at(f.timeline.transport().playhead(), film) - 10.25) < 0.1,
        "a ruler seek snapped at an invalid stored rate");
    const auto key = f.key_at(48);
    f.drag_by(f.centre(f.diamond(48)), 2.25);
    check(std::abs(frame_at(f.stored_time(key, time_property), film) - 50.25) < 0.1,
        "a key drag snapped at an invalid stored rate");
}

void clicks_boxes_and_escape_select() {
    ViewFixture f;
    f.keyed();
    const auto first = f.keys_at(f.diamond(0)), second = f.keys_at(f.diamond(48));
    check(first.size() == 1 && second.size() == 1, "the fixture's diamonds");
    f.click_item(f.diamond(48));
    check(f.selected() == second, "a click did not select the diamond's keys alone");
    check(f.rows().item_bounds(f.diamond(48)).has_value(), "the diamond went");
    f.click_item(f.diamond(0), Rml::Input::KM_SHIFT);
    check(f.selected() == sorted({first[0], second[0]}), "Shift did not add");
    f.click_item(f.diamond(48), Rml::Input::KM_CTRL);
    check(f.selected() == first, "Ctrl did not toggle");
    f.click_item("clip/" + f.clip());
    check(f.selected() == std::vector<std::string>{f.clip()}, "a clip click");
    // An empty place of a property row: past the last key, below the track row.
    const auto row = f.centre(f.diamond(48));
    f.click_at(f.rows(), {f.x_of(100), row.y});
    check(f.timeline.selection().empty(), "a click on empty space did not clear");
    // A box from empty space over both diamonds selects their keys, and draws the marquee meanwhile.
    f.move_to(f.rows(), {f.x_of(100), row.y - 3});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.rows(), {f.x_of(0) + 1, row.y + 3});
    f.settle();
    check(f.rows().item_bounds("marquee").has_value(), "no marquee while boxing");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.selected() == sorted({first[0], second[0]}) && !f.rows().item_bounds("marquee"),
        "the box did not select both diamonds");
    f.key_press(Rml::Input::KI_ESCAPE);
    check(f.timeline.selection().empty(), "Escape did not clear the selection");
    // Escape during a box cancels it and keeps the selection.
    f.click_item(f.diamond(0));
    f.move_to(f.rows(), {f.x_of(100), row.y - 3});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.rows(), {f.x_of(40), row.y + 3});
    f.settle();
    f.key_press(Rml::Input::KI_ESCAPE);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.selected() == first && !f.rows().item_bounds("marquee"), "Escape did not cancel the box");
}

void navigation_keeps_the_ruler_in_step() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.add(12);
    for (int i = 1; i <= 12; ++i)
        check(bool(f.key("cube-" + std::to_string(i), "translation.x", f.frame(i))), "a key");
    f.settle();
    const auto before = f.rows().view();
    const CanvasPoint pointer{300, before.to_view({0, timeline_track_height + timeline_row_height / 2}).y};
    const double under = before.to_content(pointer).x;
    f.wheel(f.rows(), pointer, -2, Rml::Input::KM_CTRL);
    const auto zoomed = f.rows().view();
    check(zoomed.scale_x > before.scale_x && std::abs(zoomed.to_content(pointer).x - under) < 1e-6 &&
        zoomed.scale_y == before.scale_y && zoomed.origin.y == before.origin.y,
        "Ctrl+wheel did not zoom only x about the pointer");
    check(f.ruler().view().origin.x == zoomed.origin.x && f.ruler().view().scale_x == zoomed.scale_x,
        "the ruler is not in step with the rows");
    // The origin is in content units; the canvas height is in view dp.
    f.wheel(f.rows(), pointer, 40);
    const double rows_height = timeline_track_height + 12 * 2 * timeline_row_height;
    const double limit = rows_height - f.rows().view_size().y / zoomed.scale_y;
    check(limit > 0 && f.rows().view().origin.y == limit, "a wheel did not pan y to its clamp");
    check(f.ruler().view().origin.y == 0, "the ruler scrolled vertically");
    const auto* top = f.element("timeline-header-rows")->GetLocalProperty(Rml::PropertyId::Top);
    check(top && top->Get<float>() == -static_cast<float>(limit * zoomed.scale_y) * f.ratio(),
        "the header rows did not follow the rows");
    f.wheel(f.rows(), pointer, -80);
    check(f.rows().view().origin.y == 0, "a wheel did not clamp at the top");
    // A wheel over the ruler zooms the rows.
    f.wheel(f.ruler(), {300, 10}, 2, Rml::Input::KM_CTRL);
    check(f.rows().view().scale_x < zoomed.scale_x && f.ruler().view().scale_x == f.rows().view().scale_x &&
        f.rows().view().scale_y == before.scale_y && f.rows().view().origin.y == 0, "Ctrl+wheel over the ruler");
}

// The view of a new sequence fits its frames: frame 1 at the left edge and frame 251 at the right, with the ruler's
// ticks on the step's multiples from there.
void a_default_sequence_shows_frames_1_to_250() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.settle();
    const auto width = f.rows().view_size().x;
    check(width > 0 && f.rows().view().origin.x == 1 && std::abs(f.rows().view().scale_x - width / 250) < 1e-9 &&
        f.ruler().view().origin.x == 1, "the frames shown are not 1 to 250");
    const auto playhead = f.rows().item_bounds("playhead");
    check(playhead && std::abs(playhead->x + playhead->width / 2 - f.x_of(1)) <= 2 && f.x_of(1) == 0,
        "the playhead is not at frame 1 on the left edge");
    // The first tick the ruler shows inside the pane is the step's first multiple after frame 1.
    check(!f.ruler().item_bounds("ruler.tick/1").has_value() && (f.ruler().item_bounds("ruler.tick/5").has_value() ||
        f.ruler().item_bounds("ruler.tick/10").has_value()), "the ruler's ticks are not on the step's multiples");
}

// The later track wins where tracks meet and is drawn on top, as in Blender and Resolve: Add Track's track and the
// track Add Clip makes over a full one appear above the others, the upper track's clip drives the value, and the
// accessibility order and keyboard navigation run from the top.
void later_tracks_draw_on_top() {
    ViewFixture f;
    f.keyed();
    const auto first_track = f.first(track_type);
    const auto top_of = [&](const std::string& track) {
        for (const auto& row : timeline_rows(f.document, f.timeline.sequence(), {}).rows)
            if (row.id == "track/" + track) return row.top;
        return -1.0;
    };
    f.click_button("Add Track");
    const auto added = f.document.children(f.timeline.sequence()).back();
    check(added != first_track && top_of(added) == 0 && top_of(first_track) == timeline_track_height,
        "Add Track's track is not on top");
    // A clip on the new track that drives cube-1's x wins over the first track's keys.
    f.click_button("Add Clip");
    const auto upper_clip = f.document.children(added).back();
    f.document.apply(Change().create_child(upper_clip, "upper-x", channel_type, {{target_property, Ref{"cube-1"}},
        {channel_property_property, std::string(object_transform_property)},
        {component_property, std::string("translation.x")}}).create_child("upper-x", "upper-key", key_type,
        {{time_property, Time{}}, {value_property, 9.0}}));
    f.undo.clear();
    f.settle();
    check(f.shown_x(24) == 9, "the upper track's clip does not win");
    // Add Clip on the full upper track makes a track above it.
    f.timeline.selection().replace({added});
    f.click_button("Add Clip");
    const auto tracks = f.document.children(f.timeline.sequence());
    check(tracks.size() == 3 && top_of(tracks[2]) == 0 && top_of(added) == timeline_track_height &&
        top_of(first_track) > top_of(added), "Add Clip's new track is not above the full one");
    f.settle();
    // The clips' accessibility order and Ctrl+Home follow the picture, from the top.
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    std::vector<std::string> clips;
    for (const auto& control : frame.controls) {
        const std::string prefix = "host/canvas/timeline/item/clip/";
        if (control.id.compare(0, prefix.size(), prefix) == 0) clips.push_back(control.id.substr(prefix.size()));
    }
    // The pane shows the upper rows; whatever it publishes comes in the order of the picture.
    const std::vector<std::string> from_top{f.document.children(tracks[2]).back(), upper_clip,
        f.document.children(first_track).back()};
    check(clips.size() >= 2 && clips.size() <= 3 && std::equal(clips.begin(), clips.end(), from_top.begin()),
        "the clips are not published from the top");
    f.focus_rows();
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    check(f.rows().focused_item() == "clip/" + clips[0], "Ctrl+Home did not take the top clip");
    // With no track selected, Add Clip takes the top track; it is full, so the clip goes on a track above it.
    f.timeline.selection().clear();
    f.click_button("Add Clip");
    const auto now = f.document.children(f.timeline.sequence());
    check(now.size() == 4 && now[2] == tracks[2] && top_of(now[3]) == 0, "Add Clip did not take the top track");
}

void keys_drive_the_transport_while_focused() {
    ViewFixture f;
    f.keyed();
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus before focus");
    // Keys do nothing before the canvas has focus.
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == Time{}, "a key reached the timeline without focus");
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "timeline.focus while focused");
    f.key_press(Rml::Input::KI_SPACE);
    check(f.timeline.transport().playing(), "Space did not play");
    f.key_press(Rml::Input::KI_SPACE);
    check(!f.timeline.transport().playing(), "Space did not pause");
    f.key_press(Rml::Input::KI_HOME);
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == f.frame(1), "Right did not step");
    f.key_press(Rml::Input::KI_LEFT);
    check(f.timeline.transport().playhead() == f.frame(0), "Left did not step back");
    f.key_press(Rml::Input::KI_END);
    check(f.timeline.transport().playhead() == f.frame(239), "End");
    f.key_press(Rml::Input::KI_HOME);
    check(f.timeline.transport().playhead() == f.frame(0), "Home");
    // Shift with Right or Left jumps to the last or first frame, as in Blender; Home and End stay, as in Resolve.
    f.key_press(Rml::Input::KI_RIGHT);
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    check(f.timeline.transport().playhead() == f.frame(239), "Shift+Right did not go to the last frame");
    f.key_press(Rml::Input::KI_LEFT);
    f.key_press(Rml::Input::KI_LEFT, Rml::Input::KM_SHIFT);
    check(f.timeline.transport().playhead() == f.frame(0) && f.rows().focused_item().empty(),
        "Shift+Left did not go to the first frame, or moved item focus");
    f.key_press(Rml::Input::KI_UP);
    check(f.timeline.transport().playhead() == f.frame(48), "Up did not go to the next key");
    f.key_press(Rml::Input::KI_DOWN);
    check(f.timeline.transport().playhead() == f.frame(0), "Down did not go to the previous key");
    // Ctrl with an arrow moves item focus, which the module highlights, and Enter selects the focused item.
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    const std::string focused(f.rows().focused_item());
    check(!focused.empty() && f.rows().item_bounds("focus").has_value(), "Ctrl+Right did not focus an item");
    f.key_press(Rml::Input::KI_DOWN, Rml::Input::KM_CTRL);
    const std::string next(f.rows().focused_item());
    check(!next.empty() && next != focused, "Ctrl+Down did not move item focus");
    check(f.timeline.transport().playhead() == f.frame(0), "Ctrl+Down moved the playhead");
    f.key_press(Rml::Input::KI_RETURN);
    const auto chosen = f.timeline.selection().objects();
    check(!chosen.empty(), "Enter did not select the focused item");
    const auto keys_before = f.key_count();
    f.key_press(Rml::Input::KI_DELETE);
    check(f.timeline.selection().empty() && !f.timeline.take_refusal() && f.key_count() < keys_before,
        "Delete did not delete the selection");
    for (const auto& id : chosen) check_that(!f.document.contains(id), "Delete left " + id);
    f.rows().element()->Blur();
    f.settle();
    check(!f.context_keys.truthy(timeline_focus_key) && !f.rows().item_bounds("focus"),
        "timeline.focus after a blur");
}

void accessibility_changes_the_timeline_selection() {
    ViewFixture f;
    f.keyed();
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    const auto item = "host/canvas/timeline/item/" + f.diamond(48);
    const auto published = [&](const std::string& id) {
        return std::any_of(frame.controls.begin(), frame.controls.end(),
            [&](const AccessibleControl& control) { return control.id == id; });
    };
    check(published("host/canvas/timeline") && !published("host/canvas/timeline-ruler") && published(item),
        "the rows canvas publishes its controls and the ruler none");
    check(f.timeline.handle_accessibility({AccessibleAction::AddSelection, item, ""}), "AddSelection was refused");
    f.settle();
    check(f.selected() == f.keys_at(f.diamond(48)) && f.rows().focused_item() == f.diamond(48),
        "AddSelection did not add the diamond's keys");
    const auto clip = "host/canvas/timeline/item/clip/" + f.clip();
    check(f.timeline.handle_accessibility({AccessibleAction::AddSelection, clip, ""}), "AddSelection on a clip");
    check(f.timeline.selection().size() == 2, "AddSelection did not add");
    check(f.timeline.handle_accessibility({AccessibleAction::RemoveSelection, item, ""}), "RemoveSelection");
    check(f.selected() == std::vector<std::string>{f.clip()}, "RemoveSelection did not remove the keys");
    check(f.timeline.handle_accessibility({AccessibleAction::Select, item, ""}), "Select");
    check(f.selected() == f.keys_at(f.diamond(48)), "Select did not replace the selection");
    check(!f.timeline.handle_accessibility({AccessibleAction::Select, "host/canvas/other/item/x", ""}),
        "another canvas's request was taken");
    f.timeline.selection().clear();
    check(f.timeline.handle_accessibility({AccessibleAction::Invoke, item, ""}), "Invoke");
    f.settle();
    check(f.selected() == f.keys_at(f.diamond(48)), "Invoke did not activate the diamond");
}

// A request that comes after a change and before the next sync maps the item through the document as it is, so
// Select and AddSelection never select a deleted key.
void accessibility_never_selects_deleted_keys() {
    ViewFixture f;
    f.keyed();
    const auto item = "host/canvas/timeline/item/" + f.diamond(48);
    const auto gone = f.keys_at(f.diamond(48));
    check(gone.size() == 1, "the diamond's key");
    f.document.apply(Change().remove(gone.front()));
    for (const auto action : {AccessibleAction::Select, AccessibleAction::AddSelection}) {
        f.timeline.selection().clear();
        check(f.timeline.handle_accessibility({action, item, ""}), "the request was refused");
        check(!f.timeline.selection().contains(gone.front()), "a request selected a deleted key");
    }
}

void header_rows_mute_collapse_and_select_objects() {
    ViewFixture f;
    f.keyed();
    const auto track = std::string(f.document.parent(f.clip()));
    f.click_button("Mute Track");
    const auto* muted = f.document.get(track, mute_property);
    check(muted && std::get<bool>(*muted), "the mute toggle did not mute the track");
    check(f.button("Mute Track") && f.button("Mute Track")->IsClassSet("checked"),
        "the mute toggle does not show the mute");
    f.click_text(f.cube_label());
    check(f.selection.objects() == std::vector<std::string>{"cube-1"} && f.timeline.selection().empty(),
        "an object row's header did not select its object");
    f.click_text("Track 1");
    check(f.selected() == std::vector<std::string>{track}, "a track row's header did not select its track");
    const auto shown = f.rows().item_bounds(f.diamond(48)).has_value();
    f.click_button("Collapse Track 1");
    check(shown && !f.rows().item_bounds(f.diamond(48)) && !f.shows_text(f.cube_label()) && f.button("Expand Track 1"),
        "Collapse did not hide the rows below the track");
    f.click_button("Expand Track 1");
    check(f.rows().item_bounds(f.diamond(48)).has_value() && f.shows_text(f.cube_label()), "Expand");
    // The view's Add Track and Add Clip select what they create.
    f.click_button("Add Track");
    const auto tracks = f.all(track_type);
    check(tracks.size() == 2 && f.selected() == std::vector<std::string>{tracks.back()}, "Add Track");
    f.click_button("Add Clip");
    const auto clips = f.all(clip_type);
    check(clips.size() == 2 && f.document.parent(clips.back()) == tracks.back() &&
        f.selected() == std::vector<std::string>{clips.back()}, "Add Clip did not add to the selected track");
}

void the_picker_chooses_the_sequence() {
    ViewFixture f;
    f.document.apply(Change().create("seq-a", sequence_type, {{object_name_property, std::string("A")}})
        .create("seq-b", sequence_type, {{object_name_property, std::string("B")}}));
    f.settle();
    check(f.timeline.sequence() == "seq-a", "the first root sequence is not current");
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker && picker->GetNumOptions() == 2 && picker->GetValue() == "seq-a", "the picker's options");
    picker->SetValue("seq-b");
    f.settle();
    check(f.timeline.sequence() == "seq-b", "the picker did not choose the second sequence");
    // A new root sequence, by an operator or a change, leaves the choice alone.
    check(bool(f.operators.run(add_sequence_operator)) && f.timeline.sequence() == "seq-b",
        "a new root sequence took the chosen one's place");
    f.settle();
    check(picker->GetNumOptions() == 3 && picker->GetValue() == "seq-b", "the picker did not list the new sequence");
    f.document.apply(Change().remove("seq-b"));
    f.settle();
    check(f.timeline.sequence() == "seq-a" && picker->GetValue() == "seq-a" && picker->GetNumOptions() == 2,
        "deleting the chosen sequence did not fall back to the first");
    // The toolbar's Add Sequence makes its sequence current and selects its track.
    f.click_button("Add Sequence");
    const auto added = f.timeline.sequence();
    check(added != "seq-a" && f.document.parent(added).empty() && picker->GetValue() == added &&
        f.timeline.selection().size() == 1 && f.document.parent(f.timeline.selection().objects()[0]) == added,
        "Add Sequence did not make its sequence current");
}

void replace_resets_the_timeline() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    f.click_button("Collapse Track 1");
    check(!f.timeline.selection().empty() && f.button("Expand Track 1"), "the fixture's state");
    f.focus_rows();
    f.key_press(Rml::Input::KI_RIGHT, Rml::Input::KM_CTRL);
    check(f.actions.invoke(play_pause_action) && f.timeline.transport().playing(), "play");
    // A press on the clip that the replace interrupts.
    f.move_to(f.rows(), f.centre("clip/" + f.clip()));
    f.h->context().ProcessMouseButtonDown(0, 0);
    const auto old_clip = f.clip();
    // The new document reuses the old track's ID, so a collapse kept by mistake would show.
    const std::string track(f.document.parent(old_clip));
    Document other;
    other.apply(Change().create("cube-9", cube_object_type, {{object_transform_property, Transform{}}})
        .create("other-1", sequence_type, {{start_property, f.frame(10)}, {duration_property, f.frame(100)},
            {frame_rate_numerator_property, std::int64_t(24)}, {frame_rate_denominator_property, std::int64_t(1)}})
        .create("other-2", sequence_type)
        .create_child("other-1", track, track_type, {{object_name_property, std::string("Track 9")},
            {kind_property, std::string(animation_track_kind)}})
        .create_child(track, "clip-9", clip_type, {{start_property, f.frame(10)},
            {duration_property, f.frame(50)}})
        .create_child("clip-9", "channel-9", channel_type, {{target_property, Ref{"cube-9"}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}})
        .create_child("channel-9", "key-9", key_type, {{time_property, f.frame(5)}, {value_property, 1.0}}));
    f.document.replace(std::move(other));
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.sequence() == "other-1" && f.timeline.transport().playhead() == f.frame(10) &&
        !f.timeline.transport().playing() && f.view.time() == f.frame(10), "the new document's start");
    check(f.timeline.selection().empty() && !f.timeline.take_refusal(), "the timeline selection");
    check(!f.button("Expand Track 9") && f.shows_text("cube-9"), "the rows are not expanded");
    check(!f.rows().item_bounds("clip/" + old_clip) && f.rows().item_bounds("clip/clip-9") &&
        f.rows().focused_item().empty() && !f.rows().item_bounds("focus"), "an item of the old document");
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker->GetNumOptions() == 2 && picker->GetValue() == "other-1", "the picker after a replace");
}

void the_view_idles_and_follows_layout_and_theme() {
    ViewFixture f;
    f.keyed();
    f.draw();
    check(!f.requested && f.rows().stats().tiles_built == 0 && f.rows().stats().items_built == 0 &&
        f.ruler().stats().tiles_built == 0,
        "an unchanged, paused timeline asked for a frame or built tiles");
    check(f.actions.invoke(play_pause_action), "play");
    for (int i = 1; i <= 3; ++i) {
        f.now = i / 24.0 + 0.01;
        f.draw();
        check(f.requested, "a playing timeline did not ask for the next frame");
    }
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    // The pane follows the theme: its background is the theme's panel background.
    const auto toolbar = f.element("timeline-toolbar");
    const auto at = toolbar->GetAbsoluteOffset(Rml::BoxArea::Border) +
        Rml::Vector2f{toolbar->GetBox().GetSize(Rml::BoxArea::Border).x - 4, 4};
    for (const auto theme : {BuiltinTheme::Light2026, BuiltinTheme::Dark2026}) {
        f.h->set_theme(theme);
        f.settle();
        const auto pixel = f.h->pixel(static_cast<int>(at.x), static_cast<int>(at.y));
        const auto expected = f.h->theme_color("panel.background");
        check(pixel[0] == expected[0] && pixel[1] == expected[1] && pixel[2] == expected[2],
            "the pane's background does not follow the theme");
    }
    // A dp ratio change places the header column and the canvases again.
    f.h->set_dp_ratio(2);
    f.settle();
    const auto rows_left = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content).x -
        f.element("timeline-body")->GetAbsoluteOffset(Rml::BoxArea::Content).x;
    check(std::abs(rows_left - 2 * timeline_header_width) < 1, "the header column did not follow the dp ratio");
    // A closed panel takes the canvases; reopened, the view is where it was.
    const auto view = f.rows().view();
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.timeline.canvas() && !f.timeline.ruler(), "the canvases outlived the hidden panel");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.timeline.canvas() && f.rows().view().scale_x == view.scale_x && f.rows().item_bounds(f.diamond(48)),
        "the reopened panel");
    // Detached with the pane shown, the module leaves nothing in the content document.
    f.timeline.detach(f.context);
    f.settle();
    check(!f.element("timeline-toolbar") && !f.timeline.canvas() && !f.layout.has_view(timeline_view),
        "detach left the pane");
    f.timeline.attach(f.context);
    f.settle();
    check(f.timeline.canvas() && f.rows().item_bounds(f.diamond(48)), "attach again");
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

// Replaces the fixture's document with one of the given keys in one clip, 20 per cube, and one key at time_limit in
// a clip of its own, and draws it.
void show_keys(ViewFixture& f, int keys) {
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

void a_far_key_keeps_hits_cheap() {
    ViewFixture f;
    const auto point = [&f] {
        return f.centre("keys/property/track-1/c-0/transform/" + std::to_string(frame(3).flicks));
    };
    constexpr int keys = 2000, hits = 20000;
    const auto hit = [&] {
        const auto at = point();
        std::size_t found = 0;
        for (int i = 0; i < hits; ++i) found += f.rows().hit(at).has_value();
        check(found == hits, "a hit missed the diamond");
    };
    const auto small = timed([&] { show_keys(f, keys); }, hit);
    const auto large = timed([&] { show_keys(f, 8 * keys); }, hit);
    const auto ratio = cost_ratio(small, large, constant_runs);
    check_that(ratio < constant_bound, "a hit grows with the keys: " + std::to_string(ratio));
}

void unchanged_timeline_placement_costs_no_rows() {
    ViewFixture f;
    const auto show = [&](int tracks) {
        SceneDocument s;
        Change change;
        for (int i = 1; i < tracks; ++i) change.create_child("seq", "track-" + std::to_string(i + 1), track_type);
        s.document.apply(change);
        f.document.replace(std::move(s.document));
        f.settle();
        check(f.element("timeline-header-rows")->GetNumChildren() == tracks, "the placement's row count");
    };
    const auto place = [&] {
        for (int i = 0; i < 10000; ++i) f.views.present(f.h->workbench(), f.h->workbench_frame(), {});
    };
    const auto small = timed([&] { show(128); }, place), large = timed([&] { show(1024); }, place);
    const auto ratio = cost_ratio(small, large, constant_runs);
    check_that(ratio < constant_bound, "unchanged placement grows with the rows: " + std::to_string(ratio));
}

// An open, unchanged timeline's tick reads nothing that grows with the keys: no scene, no selection mapping.
void an_idle_tick_costs_no_keys() {
    ViewFixture f;
    constexpr int keys = 2000, ticks = 4000;
    const auto show = [&f](int count) {
        show_keys(f, count);
        f.timeline.selection().add_all(f.keys());
        f.settle();
    };
    const auto idle = [&] {
        for (int i = 0; i < ticks; ++i) check(!f.timeline.tick(f.context), "an idle tick asked for a frame");
    };
    const auto small = timed([&] { show(keys); }, idle), large = timed([&] { show(8 * keys); }, idle);
    const auto ratio = cost_ratio(small, large, constant_runs);
    check_that(ratio < constant_bound, "an idle tick grows with the keys: " + std::to_string(ratio));
}

void an_inexact_rate_draws_and_seeks_unsnapped() {
    ViewFixture f;
    constexpr FrameRate rate{11, 1};
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, Time{10 * flicks_per_second}}, {frame_rate_numerator_property, rate.numerator},
        {frame_rate_denominator_property, rate.denominator}}));
    f.settle();
    check(!exact(rate) && f.timeline.sequence() == "seq", "the fixture's rate is exact");
    f.click_at(f.ruler(), {f.x_of(5) + 0.5 * f.rows().view().scale_x, 4});
    const auto at = frame_at(f.timeline.transport().playhead(), rate);
    check(at > 5.2 && at < 5.8, "a ruler click at an inexact rate snapped");
    char readout[64];
    std::snprintf(readout, sizeof readout, "%.3f", at);
    check_that(f.shows_text(readout), std::string("the readout does not show ") + readout);
    const auto playhead = f.timeline.transport().playhead();
    f.focus_rows();
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == playhead && !f.timeline.transport().playing(),
        "a frame step ran at an inexact rate");
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

// Keyboard focus has one target: a press on the ruler seeks and hands focus to the rows canvas, and Tab skips the
// ruler.
void the_rows_canvas_keeps_keyboard_focus() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.ruler_click(24);
    check(f.timeline.transport().playhead() == f.frame(24) && f.context_keys.truthy(timeline_focus_key),
        "a ruler click took keyboard focus from the rows");
    check(f.h->context().GetFocusElement() == f.rows().element(), "the rows canvas lost keyboard focus");
    f.key_press(Rml::Input::KI_SPACE);
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(24),
        "Space after a ruler click did not play from the frame");
    f.key_press(Rml::Input::KI_SPACE);
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == f.frame(25) && f.context_keys.truthy(timeline_focus_key),
        "Right after a ruler click did not step");
    // Without prior focus too, a ruler press gives the rows canvas focus.
    f.rows().element()->Blur();
    f.settle();
    f.ruler_click(30);
    check(f.context_keys.truthy(timeline_focus_key), "a ruler click did not focus the rows");
    // Tab from the last header button reaches the rows canvas, not the ruler.
    Rml::Element* last = nullptr;
    f.find([&](Rml::Element& e) {
        if (e.GetTagName() == "button" && e.GetParentNode() && e.GetParentNode()->IsClassSet("timeline-row"))
            last = &e;
        return false;
    });
    check(last != nullptr, "no header button");
    last->Focus();
    f.settle();
    f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
    f.settle();
    check(f.h->context().GetFocusElement() == f.rows().element(), "Tab from the header did not reach the rows");
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    check(std::none_of(frame.controls.begin(), frame.controls.end(),
        [](const AccessibleControl& control) { return control.id.rfind("host/canvas/timeline-ruler", 0) == 0; }),
        "the ruler publishes controls");
}

// The pixel at the middle of an element's left border.
std::array<std::uint8_t, 4> left_border(ViewFixture& f, Rml::Element& element) {
    const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return f.h->pixel(static_cast<int>(offset.x), static_cast<int>(offset.y + size.y / 2));
}

bool same_rgb(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

bool near_rgb(const std::array<std::uint8_t, 4>& a, const std::array<std::uint8_t, 4>& b) {
    for (int i = 0; i < 3; ++i)
        if (std::abs(int(a[i]) - int(b[i])) > 2) return false;
    return true;
}

// A color drawn with its alpha over an opaque background.
std::array<std::uint8_t, 4> over(const std::array<std::uint8_t, 4>& color, const std::array<std::uint8_t, 4>& below) {
    std::array<std::uint8_t, 4> out{0, 0, 0, 255};
    for (int i = 0; i < 3; ++i)
        out[i] = static_cast<std::uint8_t>(std::lround((color[i] * color[3] + below[i] * (255 - color[3])) / 255.0));
    return out;
}

void high_contrast_and_keyboard_focus_show() {
    ViewFixture f;
    f.keyed();
    f.h->set_theme(BuiltinTheme::HighContrastDark);
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.settle();
    auto* loop = f.element("timeline-loop");
    check(f.timeline.transport().loop() && loop->IsClassSet("checked"), "the loop button is not checked");
    const auto outline = f.h->theme_color("contrastActiveBorder");
    check(outline[3] != 0, "the theme has no contrastActiveBorder");
    const auto checked = left_border(f, *loop);
    check(same_rgb(checked, outline), "the checked loop button has no contrast outline");
    check(f.actions.invoke(loop_action), "loop off");
    f.settle();
    check(!same_rgb(left_border(f, *loop), checked), "the unchecked loop button looks checked");
    // Hover outlines a button.
    auto* play = f.element("timeline-play");
    const auto at = play->GetAbsoluteOffset(Rml::BoxArea::Border) + play->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.settle();
    check(same_rgb(left_border(f, *play), outline), "a hovered button has no contrast outline");
    f.h->context().ProcessMouseMove(1, 1, 0);
    // Keyboard focus outlines a toolbar button in focusBorder, in any theme.
    f.h->set_theme(BuiltinTheme::Dark2026);
    f.element("timeline-previous")->Focus();
    f.settle();
    f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, Rml::Input::KM_SHIFT);
    f.settle();
    auto* first = f.element("timeline-first");
    check(f.h->context().GetFocusElement() == first, "Shift+Tab did not focus the first button");
    check(near_rgb(left_border(f, *first), over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"))),
        "a focused button has no focus outline");
    // Keyboard focus outlines checked buttons too: the Loop button, on by default, and a muted track's mute button.
    check(f.actions.invoke(loop_action), "loop on");
    f.settle();
    check(loop->IsClassSet("checked"), "the loop button is not checked again");
    f.click_button("Mute Track");
    auto* mute = f.button("Mute Track");
    check(mute && mute->IsClassSet("checked"), "the mute button is not checked");
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::HighContrastDark}) {
        f.h->set_theme(theme);
        f.h->context().ProcessMouseMove(1, 1, 0);
        f.settle();
        const auto ring = over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"));
        f.element("timeline-last")->Focus();
        f.settle();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        check(f.h->context().GetFocusElement() == loop, "Tab did not reach the loop button");
        check(near_rgb(left_border(f, *loop), ring), "a focused checked button has no focus outline");
        f.button("Track 1")->Focus();
        f.settle();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        check(f.h->context().GetFocusElement() == mute, "Tab did not reach the mute button");
        check(near_rgb(left_border(f, *mute), ring), "a focused muted track's button has no focus outline");
    }
    check(f.h->log.empty(), "RmlUi logged an error or a warning");
}

// A header row's label is a Tab stop named by the row: Tab reaches the second track's row, Enter selects the track as a
// click does, and Delete deletes it in one undo step. Its focus ring is focusBorder, also under high contrast, and the
// arrows that step the playhead on the rows canvas do nothing there.
void header_rows_take_the_keyboard() {
    ViewFixture f;
    f.keyed();
    f.click_button("Add Track");
    const auto tracks = f.all(track_type);
    check(tracks.size() == 2, "Add Track");
    const auto& first = tracks.front();
    f.timeline.selection().clear();
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.settle();
    auto* row = f.button("Track 1");
    check(row && row->GetAttribute<Rml::String>("aria-label", "") == "Track 1" &&
        row->GetAttribute<Rml::String>("data-command", "") == "row", "the track row has no named Tab stop");
    // Track 2, added last, is the top row, so Track 1's row is the second.
    auto* top = f.find([](Rml::Element& e) { return e.GetTagName() == "button" && e.GetParentNode() &&
        e.GetParentNode()->IsClassSet("timeline-row"); });
    check(top && top != row, "the top row's first button");
    top->Focus();
    f.settle();
    for (int tabs = 0; tabs < 8 && f.h->context().GetFocusElement() != row; ++tabs) {
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
    }
    check(f.h->context().GetFocusElement() == row, "Tab did not reach the second track's row");
    for (const auto theme : {BuiltinTheme::Dark2026, BuiltinTheme::HighContrastDark}) {
        f.h->set_theme(theme);
        f.settle();
        const auto ring = over(f.h->theme_color("focusBorder"), f.h->theme_color("panel.background"));
        check(near_rgb(left_border(f, *row), ring), "a focused header row has no focus outline");
    }
    // Under the pointer, whose hover outlines a button in contrastActiveBorder, the focus ring still shows.
    const auto at = row->GetAbsoluteOffset(Rml::BoxArea::Border) + row->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.settle();
    check(row->IsPseudoClassSet("hover") && same_rgb(left_border(f, *row), f.h->theme_color("focusBorder")),
        "a hovered focused header row has no focus outline");
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.h->set_theme(BuiltinTheme::Dark2026);
    const auto playhead = f.timeline.transport().playhead();
    f.key_press(Rml::Input::KI_RIGHT);
    check(f.timeline.transport().playhead() == playhead && f.h->context().GetFocusElement() == row,
        "an arrow on a header row moved the playhead or the focus");
    f.key_press(Rml::Input::KI_RETURN);
    check(f.selected() == std::vector<std::string>{first}, "Enter on the row did not select its track");
    const auto steps = f.undo_steps();
    f.key_press(Rml::Input::KI_DELETE);
    check(!f.document.contains(first) && f.document.contains(tracks.back()), "Delete did not delete the track");
    check(f.undo_steps() == steps + 1 && f.undo.undo() && f.document.contains(first),
        "the track did not go in one undo step");
    check_that(f.h->log.empty(), "RmlUi logged: " + (f.h->log.empty() ? std::string() : f.h->log.front()));
}

// A strip field focused without the keyboard, as by a click, shows focusBorder, as Properties' fields do, and the
// strip's select draws dropdown.border, as VS Code's dropdowns do.
void strip_fields_show_focus_and_dropdown_borders() {
    ViewFixture f;
    f.keyed();
    f.h->context().ProcessMouseMove(1, 1, 0);
    f.click_item(f.diamond(48));
    auto* value = f.element("timeline-key-value");
    auto* interpolation = f.element("timeline-key-interpolation");
    check(value && interpolation, "the strip shows no value or interpolation");
    const auto base = f.h->theme_color("panel.background");
    // The left border's pixel: RmlUi rounds a fractional offset to the nearest pixel.
    const auto border = [&f](Rml::Element& element) {
        const auto offset = element.GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
        return f.h->pixel(static_cast<int>(std::lround(offset.x)), static_cast<int>(offset.y + size.y / 2));
    };
    check(near_rgb(border(*interpolation), over(f.h->theme_color("dropdown.border"), base)),
        "the strip's select does not draw dropdown.border");
    // RmlUi marks a focused text field focus-visible however it took focus, a select only from the keyboard.
    for (auto* field : {value, interpolation}) {
        check(field->Focus(), "a strip field took no focus");
        f.settle();
        check(f.h->context().GetFocusElement() == field &&
            (field == value || !field->IsPseudoClassSet("focus-visible")) &&
            near_rgb(border(*field), over(f.h->theme_color("focusBorder"), base)),
            "a strip field focused without the keyboard has no focus border");
    }
    check_that(f.h->log.empty(), "RmlUi logged: " + (f.h->log.empty() ? std::string() : f.h->log.front()));
}

// A document whose one diamond stands for the given number of keys: as many channels of cube-1's translation.x, each
// with one key at frame 10, in one clip.
void show_one_diamond(ViewFixture& f, int keys) {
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

void ctrl_deselecting_a_large_diamond_is_linear() {
    ViewFixture f;
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(frame(10).flicks);
    const auto select = [&](int keys) {
        show_one_diamond(f, keys);
        f.click_item(diamond);
        check_that(f.timeline.selection().size() == static_cast<std::size_t>(keys), "the diamond's keys");
    };
    // Ctrl takes the keys out, then puts them back, twice.
    const auto toggle = [&] {
        for (int i = 0; i < 2; ++i) {
            f.click_item(diamond, Rml::Input::KM_CTRL);
            check(f.timeline.selection().empty(), "Ctrl did not deselect the diamond");
            f.click_item(diamond, Rml::Input::KM_CTRL);
        }
    };
    constexpr int keys = 4000;
    const auto small = timed([&] { select(keys); }, toggle), large = timed([&] { select(8 * keys); }, toggle);
    const auto ratio = cost_ratio(small, large, linear_runs);
    check_that(ratio < linear_bound, "a Ctrl toggle grows faster than the keys: " + std::to_string(ratio));
    // An accessibility RemoveSelection takes the same path.
    select(keys);
    check(f.timeline.handle_accessibility({AccessibleAction::RemoveSelection, "host/canvas/timeline/item/" + diamond,
        ""}) && f.timeline.selection().empty(), "RemoveSelection did not remove the diamond's keys");
}

void a_batch_never_selects_deleted_keys() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    const auto keys = f.keys_at(f.diamond(48));
    f.focus_rows();
    // Delete and a click on the same diamond reach one tick: the click maps the diamond of the scene before the delete.
    const auto at = f.centre(f.diamond(48));
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_DELETE, 0);
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(!keys.empty() && !f.document.contains(keys[0]), "Delete did not delete the keys");
    for (const auto& id : f.timeline.selection().objects())
        check_that(f.document.contains(id), "a deleted key is selected: " + id);
}

void the_first_shown_frame_is_fitted_and_resizes_follow() {
    ViewFixture f;
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(bool(f.operators.run(add_sequence_operator)) && !f.timeline.canvas(), "a sequence while hidden");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.draw();
    const auto width = f.rows().view_size().x;
    check(width > 0 && std::abs(f.rows().view().scale_x - width / 250) < 1e-9, "the first shown frame is not fitted");
    check(f.ruler().item_bounds("ruler.label/0").has_value() && f.ruler().item_bounds("ruler.tick/0").has_value(),
        "the first shown frame has no ruler");
    f.settle();
    // A narrower pane takes the ruler's ticks past its new edge in the same frame.
    // The frames start at the range's first frame, frame 1 of a new sequence. Ticks every 5 or 10 frames both lie on
    // multiples of 10.
    const double scale = f.rows().view().scale_x, reach = 80 / scale, step = 10, origin = f.rows().view().origin.x;
    const double old_last = origin + width / scale + reach;
    f.h->set_size(800, 700);
    f.draw();
    const auto narrower = f.rows().view_size().x;
    const double new_last = origin + narrower / scale + reach;
    check(narrower < width - 100, "the pane did not narrow");
    const double gone = std::ceil((new_last + step) / step) * step;
    check(gone < old_last - step, "the fixture's tick choice");
    char id[64];
    std::snprintf(id, sizeof id, "ruler.tick/%.0f", gone);
    check_that(!f.ruler().item_bounds(id), std::string("the ruler kept its old width: ") + id);
    // A dp ratio that changes after the pane was placed, before the tick, halves the width in dp in that frame too.
    f.settle();
    check_that(f.ruler().item_bounds(id).has_value() == false && f.ruler().item_bounds("ruler.tick/0").has_value(),
        "the fixture's ruler");
    const double half_last = origin + narrower / 2 / scale + reach;
    const double halved = std::ceil((half_last + step) / step) * step;
    std::snprintf(id, sizeof id, "ruler.tick/%.0f", halved);
    check_that(f.ruler().item_bounds(id).has_value(), std::string("the fixture's tick choice: ") + id);
    f.draw([&f] { f.h->set_dp_ratio(2); });
    check_that(!f.ruler().item_bounds(id), std::string("the ruler kept its width over a ratio change: ") + id);
}

void item_focus_ends_and_reveals() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string last(f.rows().focused_item());
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    const std::string first(f.rows().focused_item());
    check(!last.empty() && !first.empty() && first != last, "Ctrl+End and Ctrl+Home");
    check(f.rows().neighbor(first, CanvasKey::End).value_or(last) == last &&
        f.rows().neighbor(last, CanvasKey::Home).value_or(first) == first,
        "the first Ctrl+End did not focus the last item");
    // Moving item focus to an item out of view pans just enough to show it.
    f.wheel(f.rows(), {300, 30}, -6, Rml::Input::KM_CTRL);
    f.wheel(f.rows(), {300, 30}, -30, Rml::Input::KM_SHIFT);
    auto bounds = f.rows().item_bounds(last);
    check(bounds && (bounds->x + bounds->width < 0 || bounds->x > f.rows().view_size().x), "the last item is in view");
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    check(f.rows().focused_item() == last, "Ctrl+End");
    bounds = f.rows().item_bounds(last);
    check(bounds && bounds->x >= -1e-3 && bounds->x + bounds->width <= f.rows().view_size().x + 1e-3,
        "moving item focus did not reveal the item");
    const auto highlight = f.rows().item_bounds("focus");
    check(highlight && highlight->x <= bounds->x && highlight->x + highlight->width >= bounds->x + bounds->width,
        "the highlight does not surround the revealed item");
}

void item_focus_resets_on_a_replace() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_HOME, Rml::Input::KM_CTRL);
    const std::string focused(f.rows().focused_item());
    check(focused == "clip/" + f.clip(), "the fixture's focused item");
    // The new document holds an item of the same ID.
    Document other;
    other.apply(Change().create("cube-1", cube_object_type, {{object_transform_property, Transform{}}})
        .create("seq", sequence_type, {{start_property, Time{}}, {duration_property, f.frame(240)}})
        .create_child("seq", std::string(f.document.parent(f.clip())), track_type,
            {{kind_property, std::string(animation_track_kind)}})
        .create_child(std::string(f.document.parent(f.clip())), f.clip(), clip_type,
            {{start_property, Time{}}, {duration_property, f.frame(20)}}));
    f.document.replace(std::move(other));
    f.settle();
    check(f.rows().item_bounds(focused).has_value(), "the new document lacks the reused item");
    check(f.rows().focused_item().empty() && !f.rows().item_bounds("focus"), "item focus outlived the replace");
}

void the_header_column_wheels_the_rows() {
    ViewFixture f;
    f.click_button("Add Sequence");
    f.add(12);
    for (int i = 1; i <= 12; ++i)
        check(bool(f.key("cube-" + std::to_string(i), "translation.x", f.frame(i))), "a key");
    f.settle();
    auto* headers = f.element("timeline-headers");
    const auto at = headers->GetAbsoluteOffset(Rml::BoxArea::Border) +
        headers->GetBox().GetSize(Rml::BoxArea::Border) / 2.f;
    const auto before = f.rows().view();
    f.h->context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0);
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, 2}, 0);
    f.settle();
    check(f.rows().view().origin.y == before.origin.y + 80 / before.scale_y,
        "a wheel over the header column did not pan the rows by 80 dp");
}

void disclosures_name_their_rows() {
    ViewFixture f;
    f.keyed();
    check(f.button("Collapse Track 1") && f.button("Collapse " + f.cube_label()), "the disclosure names");
    f.click_button("Collapse Track 1");
    check(f.button("Expand Track 1") && !f.button("Collapse Track 1"), "the collapsed disclosure's name");
}

void toolbar_buttons_show_disabled_actions() {
    ViewFixture f;
    constexpr FrameRate rate{11, 1};
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, Time{10 * flicks_per_second}}, {frame_rate_numerator_property, rate.numerator},
        {frame_rate_denominator_property, rate.denominator}}));
    f.settle();
    const std::string reason = "A frame rate must give whole flicks per frame.";
    for (const char* id : {"timeline-play", "timeline-first", "timeline-previous", "timeline-next", "timeline-last"}) {
        auto* button = f.element(id);
        check_that(button->HasAttribute("disabled") && button->GetAttribute<Rml::String>("title", "") == reason,
            std::string("not disabled with its reason: ") + id);
    }
    check(!f.element("timeline-loop")->HasAttribute("disabled"), "Loop is disabled");
    f.click_button("Play");
    check(!f.timeline.transport().playing(), "a disabled Play played");
    // Tab passes over the disabled buttons: from the rows canvas, the last stop, it wraps to Loop.
    const auto tab_from_rows = [&f] {
        f.focus_rows();
        f.h->context().ProcessKeyDown(Rml::Input::KI_TAB, 0);
        f.settle();
        return f.h->context().GetFocusElement();
    };
    check(tab_from_rows() == f.element("timeline-loop"), "Tab stopped on a disabled button");
    // An exact rate enables them again.
    check(bool(f.operators.run(set_sequence_rate_operator, {{"numerator", std::int64_t(24)},
        {"denominator", std::int64_t(1)}})), "the rate");
    f.settle();
    check(!f.element("timeline-play")->HasAttribute("disabled") &&
        f.element("timeline-play")->GetAttribute<Rml::String>("title", "") == "Play", "Play stayed disabled");
    check(tab_from_rows() == f.element("timeline-first"), "Tab skips a re-enabled button");
}

void playback_and_seeks_at_the_edges() {
    ViewFixture f;
    f.keyed();
    // A ruler drag while playing seeks on every Drag, and playback goes on from there.
    check(f.actions.invoke(play_pause_action), "play");
    f.move_to(f.ruler(), {f.x_of(10), 4});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.move_to(f.ruler(), {f.x_of(20), 4});
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(20), "the first drag did not seek");
    f.move_to(f.ruler(), {f.x_of(30), 4});
    f.draw();
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(30) &&
        f.view.time() == f.frame(30), "a drag while playing");
    f.h->context().ProcessMouseButtonUp(0, 0);
    // The seek anchors playback again at the next tick, which has the clock.
    f.draw();
    f.now += 1.0 / 24 + 0.001;
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(31), "playback did not go on from the drag");
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    // Seeks outside the range stop at its ends, and the view shows the playhead.
    f.wheel(f.rows(), {300, 30}, -4, Rml::Input::KM_SHIFT);
    check(f.x_of(-10) > 0, "frame -10 is not in view");
    f.ruler_click(-10);
    check(f.timeline.transport().playhead() == Time{} && f.view.time() == Time{}, "a seek before the range");
    check(near_px(f.rows().item_bounds("playhead")->x, f.x_of(0), f.ratio()), "the playhead after a clamped seek");
    // During playback only the playhead layer is built again.
    check(f.actions.invoke(play_pause_action), "play again");
    const auto started = f.now;
    for (int i = 1; i <= 3; ++i) {
        f.now = started + i / 24.0 + 0.001;
        f.draw();
        const auto& stats = f.rows().stats();
        check(stats.tiles_built > 0 && stats.items_built <= stats.tiles_built,
            "playback rebuilt more than the playhead");
    }
    check(f.actions.invoke(play_pause_action), "pause again");
    f.settle();
    // A hover asks for no frame.
    f.move_to(f.rows(), {200, 10});
    f.draw();
    f.move_to(f.rows(), {220, 12});
    f.draw();
    check(!f.requested, "a hover asked for a frame");
}

void focus_ends_with_hide_and_detach() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "focus");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus after the panel hid");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    f.focus_rows();
    check(f.context_keys.truthy(timeline_focus_key), "focus again");
    f.timeline.detach(f.context);
    check(!f.context_keys.truthy(timeline_focus_key), "timeline.focus after detach");
    f.timeline.attach(f.context);
    f.settle();
}

void the_highlight_follows_pans_and_zooms() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    // A diamond, whose size is fixed in dp, so its content extent changes with the zoom.
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string item(f.rows().focused_item());
    check(item.rfind("keys/", 0) == 0 || item.rfind("summary/", 0) == 0, "the focused item is not a diamond");
    const auto surrounds = [&] {
        const auto a = f.rows().item_bounds("focus"), b = f.rows().item_bounds(item);
        return a && b && a->x <= b->x && a->y <= b->y && a->x + a->width >= b->x + b->width &&
            a->y + a->height >= b->y + b->height;
    };
    check(surrounds(), "the highlight");
    f.wheel(f.rows(), {300, 10}, 3, Rml::Input::KM_CTRL);
    check(surrounds(), "the highlight after a zoom out");
    f.wheel(f.rows(), {300, 10}, -6, Rml::Input::KM_CTRL);
    check(surrounds(), "the highlight after a zoom in");
    f.wheel(f.rows(), {300, 10}, 1, Rml::Input::KM_SHIFT);
    check(surrounds(), "the highlight after a pan");
}

void headers_pickers_and_hidden_state() {
    ViewFixture f;
    f.keyed();
    // A property row's header selects its object.
    f.click_text("Transform");
    check(f.selection.objects() == std::vector<std::string>{"cube-1"}, "a property row's header");
    // Renaming the sequence renames its option.
    check(bool(f.operators.run(rename_object_operator, {{"object", f.timeline.sequence()},
        {"name", std::string("Shot")}})), "rename");
    f.settle();
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    check(picker->GetOption(0) && picker->GetOption(0)->GetInnerRML() == "Shot", "the option's label");
    // Collapse state and the selected look survive a hide.
    f.click_item("clip/" + f.clip());
    f.click_button("Collapse Track 1");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.button("Expand Track 1") != nullptr, "the collapse did not survive a hide");
    AccessibilityFrame frame;
    f.timeline.describe_accessibility(frame, 1);
    const auto clip = std::find_if(frame.controls.begin(), frame.controls.end(), [&](const AccessibleControl& c) {
        return c.id == "host/canvas/timeline/item/clip/" + f.clip();
    });
    check(clip != frame.controls.end() && clip->selected == true, "the selected look did not survive a hide");
}

// Add Clip needs a track; on a full track it adds a track right after it, as Blender's NLA does, and selects both.
void add_clip_refuses_without_a_track_and_stacks_on_a_full_one() {
    ViewFixture f;
    f.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, f.frame(240)}}));
    f.settle();
    f.click_button("Add Clip");
    auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "Add a track first.", "Add Clip without a track");
    f.click_button("Add Track");
    f.click_button("Add Clip");
    check(f.all(clip_type).size() == 1 && !f.timeline.take_refusal(), "Add Clip");
    const auto first = f.all(track_type).front();
    f.click_button("Add Clip");
    const auto tracks = f.document.children("seq");
    const auto clips = f.all(clip_type);
    check(!f.timeline.take_refusal() && clips.size() == 2 && tracks.size() == 2 && tracks[0] == first &&
        f.document.parent(clips.back()) == tracks[1], "an Add Clip on a full track");
    std::vector<std::string> made{tracks[1], clips.back()};
    std::sort(made.begin(), made.end());
    check(f.selected() == made, "Add Clip did not select the track and clip it made");
    // Counting steps undoes and redoes them, which prunes the selection, so it comes last.
    check(f.undo_steps() == 3, "Add Clip on a full track was not one step");
}

void undo_restores_a_deleted_chosen_sequence() {
    ViewFixture f;
    f.document.apply(Change().create("seq-a", sequence_type).create("seq-b", sequence_type));
    f.settle();
    auto* picker = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(f.element("timeline-sequence"));
    picker->SetValue("seq-b");
    f.settle();
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", std::string("seq-b")}})) &&
        f.timeline.sequence() == "seq-a", "deleting the chosen sequence");
    f.settle();
    check(f.undo.undo() && f.document.contains("seq-b"), "undo");
    f.settle();
    check(f.timeline.sequence() == "seq-a" && picker->GetNumOptions() == 2 && picker->GetValue() == "seq-a",
        "undo changed the current sequence or the picker");
}

Time stored_time(const Document& document, std::string_view id, std::string_view property) {
    return std::get<Time>(*document.get(id, property));
}

// A key's sequence time: its clip's start plus its content time minus the clip's offset.
Time sequence_time(const Document& document, const std::string& key) {
    const std::string clip(document.parent(document.parent(key)));
    return stored_time(document, clip, start_property) + stored_time(document, key, time_property) -
        stored_time(document, clip, offset_property);
}

// cube-1's x keyed in clip-1, [0, 48) with keys k1 and k2 at frames 0 and 24, and in clip-2, from the given frame to
// 100 with k3 at content frame 10, both on track-1 of "seq", replacing the fixture's document.
void show_two_clips(ViewFixture& f, std::int64_t second = 60) {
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
void show_selected_keys(ViewFixture& f, int keys, int selected = -1) {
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

void a_key_drag_is_one_step() {
    ViewFixture f;
    f.keyed();
    // A drag on an unselected diamond selects it alone first.
    f.click_item(f.diamond(0));
    const auto steps = f.undo_steps();
    f.drag_diamond(48, 60);
    check(f.undo_steps() == steps + 1 && f.shown_x(60) == 4 && f.shown_x(48) < 4, "not one step to frame 60");
    check(f.selected() == f.keys_at(f.diamond(60)) && f.rows().item_bounds(f.diamond(60)) &&
        f.rows().item_bounds(f.diamond(0)) && !f.rows().item_bounds(f.diamond(48)),
        "the drag did not select the dragged diamond alone or moved another");
    check(f.undo.undo() && f.shown_x(48) == 4, "undo");
    f.settle();
    // A drag on a selected diamond moves every selected key by the same time.
    f.click_item(f.diamond(0));
    f.click_item(f.diamond(48), Rml::Input::KM_SHIFT);
    f.drag_diamond(48, 52);
    check(f.undo_steps() == steps + 1 && f.rows().item_bounds(f.diamond(4)) && f.rows().item_bounds(f.diamond(52)) &&
        f.selected().size() == 2, "a selected diamond did not drag the selection");
}

void a_drag_previews_without_changing_the_document() {
    ViewFixture f;
    f.keyed();
    const auto revision = f.document.revision();
    const auto at = f.centre(f.diamond(48));
    const double step = 4 * f.rows().view().scale_x;
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    // The first Drag selects the diamond and takes it out of the main layers.
    f.move_to(f.rows(), {at.x + step, at.y});
    f.draw();
    check(f.selected() == f.keys_at(f.diamond(48)) && f.rows().item_bounds("drag/" + f.diamond(48)),
        "the first Drag");
    // Later Drags build only the drag layer: the key's diamond and its object's summary diamond.
    for (int i = 2; i <= 3; ++i) {
        f.move_to(f.rows(), {at.x + i * step, at.y});
        f.draw();
        const auto& stats = f.rows().stats();
        check_that(stats.items_built > 0 && stats.items_built <= 2,
            "a Drag built more than the drag layer: " + std::to_string(stats.items_built));
    }
    check(f.document.revision() == revision, "the document changed before the release");
    const auto preview = f.rows().item_bounds("drag/" + f.diamond(48));
    check(preview && !f.rows().item_bounds(f.diamond(48)), "the drag layer does not hold the diamond alone");
    check(near_px(preview->x + preview->width / 2, f.x_of(60), f.ratio()), "the preview is not at frame 60");
    f.draw();
    check(!f.requested, "a still drag asked for a frame");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.document.revision() != revision && f.rows().item_bounds(f.diamond(60)) &&
        !f.rows().item_bounds("drag/" + f.diamond(48)), "the release did not commit and restore the layers");
    // During playback a drag goes on, without pausing.
    check(f.actions.invoke(play_pause_action), "play");
    const auto from = f.centre(f.diamond(60));
    f.move_to(f.rows(), from);
    f.h->context().ProcessMouseButtonDown(0, 0);
    for (int i = 1; i <= 3; ++i) {
        f.now += 1.0 / 24 + 0.001;
        f.move_to(f.rows(), {from.x - 2 * i * f.rows().view().scale_x, from.y});
        f.draw();
        check(f.requested && f.timeline.transport().playing(), "a drag paused playback");
    }
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.timeline.transport().playing() && f.rows().item_bounds(f.diamond(54)), "a drag while playing");
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
}

void clip_moves_and_trims_snap_and_clamp() {
    ViewFixture f;
    show_two_clips(f);
    const auto& d = f.document;
    const auto bounds = [&f](const char* clip) { return *f.rows().item_bounds(std::string("clip/") + clip); };
    const auto times = [&d] {
        return std::vector<Time>{sequence_time(d, "k1"), sequence_time(d, "k2"), sequence_time(d, "k3")};
    };
    const auto undo = [&f] {
        check(f.undo.undo(), "undo");
        f.settle();
    };
    // A body drag by 20 frames stops where clip-1 meets clip-2, and carries its keys.
    f.drag_by(f.centre("clip/clip-1"), 20);
    check(stored_time(d, "clip-1", start_property) == frame(12) &&
        stored_time(d, "clip-1", duration_property) == frame(48) && f.undo_steps() == 1, "the body drag");
    check(sequence_time(d, "k1") == frame(12) && sequence_time(d, "k2") == frame(36), "the keys did not follow");
    undo();
    // A left-edge trim to frame 10 moves the start and the offset, so every key keeps its sequence time.
    const auto before = times();
    auto box = bounds("clip-1");
    f.drag_by({box.x + 2, box.y + box.height / 2}, 10);
    check(stored_time(d, "clip-1", start_property) == frame(10) &&
        stored_time(d, "clip-1", duration_property) == frame(38) &&
        stored_time(d, "clip-1", offset_property) == frame(10) && times() == before && f.undo_steps() == 1,
        "the left-edge trim");
    undo();
    // A key stays inside its clip: k2 dragged toward frame 70 stops on clip-1's last frame.
    f.drag_diamond(24, 70);
    check(sequence_time(d, "k2") == frame(47), "a key left its clip");
    undo();
    // A right edge released 4 dp past the playhead lands on it, and with Alt on the pointer's fractional frame.
    f.ruler_click(30);
    const double scale = f.rows().view().scale_x;
    for (const int modifiers : {0, int(Rml::Input::KM_ALT)}) {
        box = bounds("clip-1");
        const CanvasPoint edge{box.x + box.width - 2, box.y + box.height / 2};
        f.drag_by(edge, (f.x_of(30) + 4 - (edge.x + 2)) / scale, modifiers);
        const double end = frame_at(stored_time(d, "clip-1", duration_property), {24, 1});
        if (!modifiers) check_that(end == 30, "a right edge near the playhead did not snap: " + std::to_string(end));
        else check_that(std::abs(end - (30 + 4 / scale)) < 0.35 && end != std::round(end),
            "an Alt drag snapped: " + std::to_string(end));
        undo();
    }
    // Two adjacent selected clips move right by one frame in one step.
    show_two_clips(f, 48);
    f.ruler_click(200);
    f.click_item("clip/clip-1");
    f.click_item("clip/clip-2", Rml::Input::KM_SHIFT);
    const auto from = f.centre("clip/clip-1");
    f.drag_through({from, {from.x + 3 * scale, from.y}, {from.x + scale, from.y}});
    check(stored_time(d, "clip-1", start_property) == frame(1) &&
        stored_time(d, "clip-2", start_property) == frame(49) && f.undo_steps() == 1, "two adjacent clips");
}

void interrupted_drags_change_nothing() {
    ViewFixture f;
    f.keyed();
    for (const std::string kind : {"key", "clip"}) {
        for (const std::string interruption : {"Escape", "blur", "hide", "replace", "detach"}) {
            const auto what = kind + " drag, " + interruption + ": ";
            const auto item = kind == "key" ? f.diamond(48) : "clip/" + f.clip();
            const auto bytes = f.bytes();
            const auto steps = f.undo_steps();
            f.drag_by(f.centre(item), 12, 0, false);
            check_that(f.rows().item_bounds("drag/" + item) && !f.rows().item_bounds(item), what + "no preview");
            if (kind == "clip")
                check_that(f.rows().item_bounds("drag/label/" + f.clip()) && !f.rows().item_bounds("label/" + f.clip()),
                    what + "the label did not move to the drag layer");
            if (interruption == "Escape") {
                f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
                f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
                f.draw();
            } else if (interruption == "blur") {
                f.rows().element()->Blur();
                f.draw();
            } else if (interruption == "hide") {
                f.layout.set_collapsed(ViewArea::Panel, true);
                f.settle();
            } else if (interruption == "replace") {
                Document copy(f.document);
                f.document.replace(std::move(copy));
                f.draw();
            } else {
                f.timeline.detach(f.context);
                f.timeline.attach(f.context);
                f.draw();
            }
            f.h->context().ProcessMouseButtonUp(0, 0);
            f.settle();
            if (interruption == "hide") {
                f.layout.set_collapsed(ViewArea::Panel, false);
                f.settle();
            }
            check_that(f.bytes() == bytes && (interruption == "replace" || f.undo_steps() == steps) &&
                !f.timeline.take_refusal(), what + "the document changed");
            check_that(f.rows().item_bounds(item) && !f.rows().item_bounds("drag/" + item),
                what + "the items did not come back");
            if (interruption == "Escape")
                check_that(!f.timeline.selection().empty(), what + "Escape cleared the selection");
        }
    }
    // A drag that would move a key beyond time_limit refuses once at the release and changes nothing.
    SceneDocument s;
    s.clip("track-1", "far", Time{}, frame(240), Time{time_limit} - frame(100));
    s.channel("far", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "k", Time{time_limit} - frame(5), 1);
    f.document.replace(std::move(s.document));
    f.settle();
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(95);
    const auto bytes = f.bytes();
    f.drag_by(f.centre(diamond), 10);
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "A time must lie within about 74 days of zero." && !f.timeline.take_refusal(),
        "the drag beyond time_limit was not refused once");
    check(f.bytes() == bytes && f.undo_steps() == 0 && f.rows().item_bounds(diamond) &&
        !f.rows().item_bounds("drag/" + diamond), "a refused drag changed something");
}

// The release commits the set the drag showed: a selection that changed during the drag, by the keyboard or an
// accessibility request, ends it without a commit. Here the drag holds k1 and k2, and the change selects k3.
void a_selection_change_ends_a_drag() {
    ViewFixture f;
    show_two_clips(f);
    const auto k3 = f.diamond(70);
    for (const std::string how : {"keyboard", "accessibility"}) {
        f.click_item(f.diamond(0));
        f.click_item(f.diamond(24), Rml::Input::KM_SHIFT);
        const auto bytes = f.bytes();
        const auto steps = f.undo_steps();
        const auto from = f.centre(f.diamond(24));
        f.drag_by(from, 6, 0, false);
        check_that(f.rows().item_bounds("drag/" + f.diamond(24)) && f.rows().item_bounds(k3),
            how + ": the fixture's drag");
        if (how == "keyboard") {
            // Ctrl+End focuses the last item, k3's diamond, and Enter selects it.
            f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
            f.key_press(Rml::Input::KI_RETURN);
        } else {
            check(f.timeline.handle_accessibility({AccessibleAction::Select, "host/canvas/timeline/item/" + k3, ""}),
                "Select during the drag");
            f.draw();
        }
        check_that(f.selected() == std::vector<std::string>{"k3"}, how + ": k3 is not selected");
        f.move_to(f.rows(), {from.x + 8 * f.rows().view().scale_x, from.y});
        f.draw();
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        check_that(f.bytes() == bytes && f.undo_steps() == steps && !f.timeline.take_refusal(),
            how + ": a drag committed after the selection changed");
        check_that(f.rows().item_bounds(f.diamond(24)) && !f.rows().item_bounds("drag/" + f.diamond(24)),
            how + ": the items did not come back");
    }
}

void a_drag_of_many_keys_commits_once() {
    ViewFixture f;
    constexpr int keys = 1000;
    const auto diamond = "keys/property/track-1/c-0/transform/" + at(3);
    const auto press = [&f, &diamond](int count) {
        show_selected_keys(f, count);
        f.drag_by(f.centre(diamond), 5, 0, false);
    };
    const auto release = [&f] {
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
    };
    press(keys);
    check(f.rows().item_bounds("drag/" + diamond).has_value(), "no preview of many keys");
    release();
    check(f.undo_steps() == 1, "many keys moved in more than one step");
    for (int c = 0; c < keys / 20; ++c)
        for (int k = 0; k < 20; ++k)
            check(stored_time(f.document, "c-" + std::to_string(c) + "-x-" + std::to_string(k), time_property) ==
                frame(k * 3 + 5), "a key did not move by 5 frames");
    const auto small = timed([&] { press(keys); }, release), large = timed([&] { press(8 * keys); }, release);
    const auto ratio = cost_ratio(small, large, linear_runs);
    check_that(ratio < linear_bound, "a release grows faster than the keys: " + std::to_string(ratio));
}

// A box over one diamond of many keys selects them, and Ctrl takes them out and puts them back, in time linear in the
// keys.
void a_marquee_over_many_keys_is_linear() {
    ViewFixture f;
    const auto diamond = "keys/property/track-1/cube-1/transform/" + at(10);
    const auto box = [&f, &diamond](int modifiers) {
        const auto centre = f.centre(diamond);
        f.drag_through({{f.x_of(30), centre.y - 3}, {f.x_of(20), centre.y + 3}, {f.x_of(5), centre.y + 3}},
            modifiers);
    };
    const auto show = [&](int keys) {
        show_one_diamond(f, keys);
        box(0);
        check_that(f.timeline.selection().size() == static_cast<std::size_t>(keys), "the box missed keys");
    };
    const auto toggle = [&] {
        for (int i = 0; i < 2; ++i) {
            box(Rml::Input::KM_CTRL);
            check(f.timeline.selection().empty(), "a Ctrl box did not take the keys out");
            box(Rml::Input::KM_CTRL);
        }
    };
    constexpr int keys = 2000;
    const auto small = timed([&] { show(keys); }, toggle), large = timed([&] { show(8 * keys); }, toggle);
    const auto ratio = cost_ratio(small, large, linear_runs);
    check_that(ratio < linear_bound, "a box grows faster than the keys: " + std::to_string(ratio));
}

// While playback moves the playhead, a still pointer keeps the delta it shows, and the release commits that one.
void the_release_commits_the_shown_delta() {
    ViewFixture f;
    f.keyed();
    f.ruler_click(30);
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.drag_through({from, {from.x - 6 * scale, from.y}, {f.x_of(30), from.y}}, 0, false);
    const auto preview = f.rows().item_bounds("drag/" + f.diamond(48));
    check(preview && near_px(preview->x + preview->width / 2, f.x_of(30), f.ratio()), "the key did not snap to 30");
    check(f.actions.invoke(play_pause_action), "play");
    f.now += 1.0 / 24 + 0.001;
    f.draw();
    check(f.timeline.transport().playhead() == f.frame(31), "playback did not reach frame 31");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.actions.invoke(play_pause_action), "pause");
    f.settle();
    check(f.rows().item_bounds(f.diamond(30)) && !f.rows().item_bounds(f.diamond(31)),
        "the release did not commit the delta it showed");
}

// Clips that overlap, as a hand-edited file may hold them: a [0, 10), b [20, 40) and c [30, 50) on track-1. Dragged
// left, c stops at a's end instead of sliding over it, and the release, where c still overlaps b, is refused once.
void overlapping_clips_stop_a_drag_and_refuse_once() {
    ViewFixture f;
    SceneDocument s;
    s.clip("track-1", "a", frame(0), frame(10));
    s.clip("track-1", "b", frame(20), frame(20));
    s.clip("track-1", "c", frame(30), frame(20));
    f.document.replace(std::move(s.document));
    f.settle();
    const auto bytes = f.bytes();
    f.drag_by(f.centre("clip/c"), -40, 0, false);
    const auto preview = f.rows().item_bounds("drag/clip/c");
    check_that(preview && near_px(preview->x, f.x_of(10), f.ratio()),
        "the drag did not stop at a's end: " + std::to_string(preview ? preview->x : -1) + " for " +
        std::to_string(f.x_of(10)));
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "Clips on one track cannot overlap." && !f.timeline.take_refusal(),
        "the overlap was not refused once");
    check(f.bytes() == bytes && f.undo_steps() == 0 && f.rows().item_bounds("clip/c") &&
        !f.rows().item_bounds("drag/clip/c"), "a refused clip drag changed something");
}

// A refusal that the tick's input queues asks for one frame, so a host that waits for events shows it, and the frame
// after it asks for none: a refused clip drag's release and Add Clip without a track.
void a_refused_release_asks_for_a_frame() {
    {
        ViewFixture f;
        SceneDocument s;
        s.clip("track-1", "a", frame(0), frame(10));
        s.clip("track-1", "b", frame(20), frame(20));
        s.clip("track-1", "c", frame(30), frame(20));
        f.document.replace(std::move(s.document));
        f.settle();
        f.drag_by(f.centre("clip/c"), -40, 0, false);
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.draw();
        check(f.requested, "a refused release asked for no frame");
        const auto refused = f.timeline.take_refusal();
        check(refused && refused->reason == "Clips on one track cannot overlap.", "the release was not refused");
        f.draw();
        check(!f.requested, "the frame after the refusal asked for another");
    }
    ViewFixture g;
    g.document.apply(Change().create("seq", sequence_type, {{start_property, Time{}},
        {duration_property, g.frame(240)}}));
    g.settle();
    auto* add = g.button("Add Clip");
    check(add != nullptr, "no Add Clip button");
    const auto offset = add->GetAbsoluteOffset(Rml::BoxArea::Border);
    g.h->context().ProcessMouseMove(static_cast<int>(offset.x + 2), static_cast<int>(offset.y + 2), 0);
    g.h->context().ProcessMouseButtonDown(0, 0);
    g.h->context().ProcessMouseButtonUp(0, 0);
    g.draw();
    check(g.requested, "Add Clip without a track asked for no frame");
    g.draw();
    check(!g.requested && g.timeline.take_refusal() && !g.timeline.take_refusal(),
        "Add Clip without a track was not refused once, or asked for a second frame");
}

// A change to what the timeline draws ends a drag without a commit and says so once.
void a_change_during_a_drag_cancels_it_once() {
    ViewFixture f;
    f.keyed();
    const auto first = f.keys_at(f.diamond(0)).front();
    check(bool(f.operators.run(set_key_time_operator, {{"key", first}, {"time", f.frame(2)}})), "a step to undo");
    f.settle();
    for (const std::string how : {"undo", "edit"}) {
        const auto steps = f.undo_steps();
        const auto from = f.centre(f.diamond(48));
        f.drag_by(from, 6, 0, false);
        check_that(f.rows().item_bounds("drag/" + f.diamond(48)).has_value(), how + ": no preview");
        if (how == "undo") check(f.undo.undo(), "undo during the drag");
        else check(bool(f.operators.run(set_key_time_operator, {{"key", first}, {"time", f.frame(4)}})), "an edit");
        const auto bytes = f.bytes();
        f.draw();
        f.move_to(f.rows(), {from.x + 12 * f.rows().view().scale_x, from.y});
        f.draw();
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        check_that(f.bytes() == bytes && f.undo_steps() == (how == "undo" ? steps - 1 : steps + 1),
            how + ": the drag committed after the change");
        const auto refused = f.timeline.take_refusal();
        check_that(refused && refused->reason == "The drag was cancelled because the timeline changed." &&
            !f.timeline.take_refusal(), how + ": the cancel was not reported once");
        check_that(f.rows().item_bounds(f.diamond(48)) && !f.rows().item_bounds("drag/" + f.diamond(48)),
            how + ": the items did not come back");
    }
    // A value edit changes nothing the timeline draws, so the drag goes on and commits on its release.
    const auto steps = f.undo_steps();
    const auto from = f.centre(f.diamond(48));
    f.drag_by(from, 6, 0, false);
    check(bool(f.operators.run(set_key_value_operator, {{"key", first}, {"value", 3.0}})), "a value edit");
    f.draw();
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(!f.timeline.take_refusal() && f.rows().item_bounds(f.diamond(54)) && f.undo_steps() == steps + 2,
        "a value edit during a drag cancelled it");
}

// Escape on a press that has not moved yet clears the selection and disarms the press.
void escape_disarms_an_unmoved_press() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(0));
    const auto bytes = f.bytes();
    const auto steps = f.undo_steps();
    const auto at = f.centre(f.diamond(48));
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.draw();
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
    f.draw();
    check(f.timeline.selection().empty(), "Escape did not clear the selection");
    f.move_to(f.rows(), {at.x + 12 * f.rows().view().scale_x, at.y});
    f.draw();
    check(!f.rows().item_bounds("drag/" + f.diamond(48)) && f.timeline.selection().empty(),
        "a move after Escape started a drag");
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.bytes() == bytes && f.undo_steps() == steps, "the disarmed press changed the document");
    // Released where it began, the escaped press selects nothing either.
    f.move_to(f.rows(), at);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.draw();
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessKeyUp(Rml::Input::KI_ESCAPE, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.selection().empty(), "the escaped press clicked");
}

void a_key_dropped_onto_another_replaces_it_until_undo() {
    ViewFixture f;
    f.keyed();
    f.drag_diamond(48, 0);
    check(f.key_count() == 1 && f.shown_x(0) == 4 && !f.rows().item_bounds(f.diamond(48)),
        "the dropped key did not replace the key at frame 0");
    check(f.undo.undo(), "undo");
    f.settle();
    check(f.key_count() == 2 && f.shown_x(0) == 0 && f.shown_x(48) == 4 && f.rows().item_bounds(f.diamond(0)) &&
        f.rows().item_bounds(f.diamond(48)), "undo did not restore the replaced key");
}

// k2 in clip-1, [0, 48), and k3 in clip-2, [60, 100), dragged together stop at the tighter of their windows.
void keys_of_several_clips_stop_at_the_tightest_window() {
    ViewFixture f;
    show_two_clips(f);
    const auto& d = f.document;
    for (const auto& [frames, k2, k3] : {std::tuple<int, int, int>{40, 47, 93}, {-30, 14, 60}}) {
        f.click_item(f.diamond(24));
        f.click_item(f.diamond(70), Rml::Input::KM_SHIFT);
        f.drag_by(f.centre(f.diamond(24)), frames);
        check_that(sequence_time(d, "k2") == frame(k2) && sequence_time(d, "k3") == frame(k3) && f.undo_steps() == 1,
            "a drag by " + std::to_string(frames) + " did not stop at the tightest window");
        check(f.undo.undo(), "undo");
        f.settle();
    }
}

// At 11 fps nothing snaps, and a key stops on its clip's last flick.
void an_inexact_rate_drags_unsnapped() {
    ViewFixture f;
    SceneDocument s;
    const Time second{flicks_per_second};
    s.document.apply(Change().set("seq", frame_rate_numerator_property, std::int64_t(11))
        .set("seq", duration_property, second * 10));
    s.clip("track-1", "clip-1", Time{}, second * 10);
    s.channel("clip-1", "x", "cube-1", object_transform_property, "translation.x");
    s.key("x", "k", second);
    f.document.replace(std::move(s.document));
    f.settle();
    const auto diamond = "keys/property/track-1/cube-1/transform/" + std::to_string(second.flicks);
    constexpr FrameRate rate{11, 1};
    f.drag_by(f.centre(diamond), 2.5);
    const auto moved = stored_time(f.document, "k", time_property);
    // No time of an 11 fps frame is a whole number of flicks times 11 / flicks_per_second.
    check_that(std::abs(frame_at(moved, rate) - 13.5) < 0.35 && (moved.flicks * 11) % flicks_per_second != 0,
        "an 11 fps drag snapped: " + std::to_string(frame_at(moved, rate)));
    check(f.undo.undo(), "undo");
    f.settle();
    f.drag_by(f.centre(diamond), 200);
    check(stored_time(f.document, "k", time_property) == second * 10 - Time{1},
        "the key did not stop on the last flick");
}

// A Down, its Drags and its Up that reach one tick commit as a drag drawn frame by frame does.
void a_drag_in_one_batch_commits() {
    ViewFixture f;
    f.keyed();
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.move_to(f.rows(), from);
    f.h->context().ProcessMouseButtonDown(0, 0);
    for (int i = 1; i <= 3; ++i) f.move_to(f.rows(), {from.x + 4 * i * scale, from.y});
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.undo_steps() == 1 && f.rows().item_bounds(f.diamond(60)) && !f.rows().item_bounds("drag/" + f.diamond(48)),
        "a drag in one batch");
}

// Another button pressed and released during a drag changes nothing about it.
void a_second_button_leaves_a_drag_alone() {
    ViewFixture f;
    f.keyed();
    const auto from = f.centre(f.diamond(48));
    const double scale = f.rows().view().scale_x;
    f.drag_through({from, {from.x + 3 * scale, from.y}, {from.x + 6 * scale, from.y}}, 0, false);
    f.h->context().ProcessMouseButtonDown(1, 0);
    f.draw();
    f.h->context().ProcessMouseButtonUp(1, 0);
    f.draw();
    check(f.rows().item_bounds("drag/" + f.diamond(48)).has_value() && !f.timeline.take_menu_request(),
        "the second button ended the drag or raised a menu");
    f.move_to(f.rows(), {from.x + 12 * scale, from.y});
    f.draw();
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.undo_steps() == 1 && f.rows().item_bounds(f.diamond(60)) && !f.timeline.take_refusal(),
        "the drag did not commit after a second button");
}

void a_zoom_under_a_still_pointer_chooses_the_cursor_again() {
    ViewFixture f;
    f.keyed();
    const auto box = *f.rows().item_bounds("clip/" + f.clip());
    const CanvasPoint edge{box.x + 2, box.y + box.height / 2};
    f.move_to(f.rows(), edge);
    f.draw();
    check(f.cursor() == "ew-resize", "the fixture's cursor");
    const double scale = f.rows().view().scale_x;
    f.wheel(f.rows(), edge, -6, Rml::Input::KM_CTRL);
    check(f.rows().view().scale_x > 2 * scale && f.cursor().empty(), "a zoom under a still pointer kept the cursor");
}

// Each move of a drag costs the dragged items, not the scene: 1,000 dragged keys among 1,000 and among 8,000.
void a_preview_costs_the_dragged_keys() {
    ViewFixture f;
    constexpr int dragged = 1000, moves = 20;
    const auto diamond = "keys/property/track-1/c-0/transform/" + at(3);
    bool held = false;
    CanvasPoint from;
    const auto release = [&] {
        if (!held) return;
        f.h->context().ProcessMouseButtonUp(0, 0);
        f.settle();
        held = false;
    };
    const auto press = [&](int keys) {
        release();
        show_selected_keys(f, keys, dragged);
        from = f.centre(diamond);
        f.drag_through({from, {from.x + 6, from.y}}, 0, false);
        check(f.rows().item_bounds("drag/" + diamond).has_value(), "no preview");
        held = true;
    };
    bool moved = false;
    const auto move = [&] {
        for (int i = 2; i < 2 + moves; ++i) {
            f.move_to(f.rows(), {from.x + i * f.rows().view().scale_x, from.y});
            f.timeline.tick(f.context);
        }
        const auto preview = f.rows().item_bounds("drag/" + diamond);
        moved = moved || (preview && preview->x + preview->width / 2 > from.x + 10 * f.rows().view().scale_x);
    };
    const auto small = timed([&] { press(dragged); }, move), large = timed([&] { press(8 * dragged); }, move);
    const auto ratio = cost_ratio(small, large, constant_runs);
    release();
    check(moved, "the moves did not move the preview");
    check_that(ratio < constant_bound, "a drag's move grows with the scene: " + std::to_string(ratio));
}

void edges_set_the_resize_cursor() {
    ViewFixture f;
    f.keyed();
    const auto box = *f.rows().item_bounds("clip/" + f.clip());
    const double middle = box.y + box.height / 2;
    f.move_to(f.rows(), {box.x + 2, middle});
    f.draw();
    check(f.cursor() == "ew-resize", "a left edge did not set the resize cursor");
    f.move_to(f.rows(), {box.x + box.width / 2, middle});
    f.draw();
    check(f.cursor().empty(), "the body did not clear the cursor");
    f.move_to(f.rows(), {box.x + box.width - 2, middle});
    f.draw();
    check(f.cursor() == "ew-resize", "a right edge did not set the resize cursor");
    // A pan under the still pointer takes the edge away, and the cursor with it.
    f.wheel(f.rows(), {box.x + box.width - 2, middle}, 2, Rml::Input::KM_SHIFT);
    check(f.cursor().empty(), "a pan under a still pointer kept the resize cursor");
    f.move_to(f.rows(), {box.x + 2, middle});
    f.draw();
    f.h->context().ProcessMouseMove(-10, -10, 0);
    f.draw();
    check(f.cursor().empty(), "leaving the canvas kept the resize cursor");
}

Rml::ElementFormControl* form_control(ViewFixture& f, const char* id) {
    return dynamic_cast<Rml::ElementFormControl*>(f.element(id));
}

void the_strip_edits_or_deletes_one_key_at_the_playhead() {
    ViewFixture f;
    f.keyed();
    const auto first = f.key_at(0), second = f.key_at(48), clip = f.clip();
    const auto height = f.rows().view_size().y;
    f.click_button("Collapse Track 1");
    f.click_button("Edit key at playhead");
    auto* value = form_control(f, "timeline-key-value");
    check(value && f.h->context().GetFocusElement() == value && f.timeline.selection().primary() == first &&
        !f.button("Delete key at playhead") && f.rows().view_size().y == height,
        "Edit did not open the collapsed key's value in place");
    value->SetValue("7");
    f.timeline.selection().replace({std::string(f.document.parent(clip)), clip});
    f.settle();
    check(f.stored_number(first, value_property) == 7, "leaving the quick edit lost its draft");
    const auto before = f.bytes();
    f.click_button("Delete key at playhead");
    check(!f.document.contains(first) && f.document.contains(second) && f.timeline.selection().contains(clip) &&
        !f.button("Edit key at playhead") && !f.button("Delete key at playhead"),
        "Delete took more than the playhead key or left its buttons behind");
    check(f.undo.undo() && f.bytes() == before, "undo did not restore the playhead key in one step");
}

void playhead_buttons_never_guess_or_retarget() {
    ViewFixture f;
    f.keyed();
    const auto queue_delete = [&] {
        auto* button = f.button("Delete key at playhead");
        check(button != nullptr, "no quick Delete for a lone key");
        button->Click();
    };
    const auto no_buttons = [&] { return !f.button("Edit key at playhead") && !f.button("Delete key at playhead"); };
    const auto sequence = f.timeline.sequence();
    f.document.apply(Change().create("other", sequence_type, {{start_property, Time{}},
        {duration_property, f.frame(240)}}));
    f.settle();
    auto* picker = form_control(f, "timeline-sequence");
    queue_delete();
    picker->SetValue("other");
    f.settle();
    check(f.timeline.sequence() == "other" && no_buttons() && f.key_count() == 2 && !f.undo.can_undo(),
        "a queued Delete acted on the old sequence");
    picker->SetValue(sequence);
    f.settle();
    queue_delete();
    f.move_to(f.ruler(), {f.x_of(48), 4});
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.settle();
    check(f.timeline.transport().playhead() == f.frame(48) && f.key_count() == 2 && !f.undo.can_undo(),
        "a queued Delete survived a seek to a different key");
    queue_delete();
    const auto track = std::string(f.document.parent(f.clip()));
    f.document.apply(Change().set(track, mute_property, true));
    f.settle();
    check(no_buttons() && f.key_count() == 2 && !f.undo.can_undo(), "a muted key was still a quick target");
    f.click_button("Mute Track");
    check(f.timeline.seek(Time{1}, false), "seek one flick past a key");
    f.settle();
    check(no_buttons(), "the strip rounded to a nearby key");
    check(bool(f.key("cube-1", "translation.y", Time{})), "add a second component");
    f.timeline.seek(Time{});
    f.settle();
    check(f.key_count() == 3 && no_buttons() && f.element("timeline-strip-caption")->GetInnerRML() == "No key selected.",
        "the strip guessed a key in a compound diamond");
}

void the_key_strip_shows_and_commits() {
    ViewFixture f;
    f.keyed();
    check(!f.element("timeline-key-time") && f.element("timeline-strip-caption")->GetInnerRML() == "Key at playhead" &&
        f.element("timeline-strip")->GetAttribute<Rml::String>("aria-label", "") == "Key at playhead" &&
        f.element("timeline-strip")->IsVisible(), "the strip did not identify the editable playhead key");
    // The strip keeps its row while the pane has a sequence, so selecting a key moves no row.
    const double rows_height = f.rows().view_size().y;
    f.click_item(f.diamond(48));
    auto* time = form_control(f, "timeline-key-time");
    auto* value = form_control(f, "timeline-key-value");
    auto* interpolation = form_control(f, "timeline-key-interpolation");
    check(time && value && interpolation && time->GetValue() == "48" && value->GetValue() == "4" &&
        interpolation->GetValue() == "linear" && !f.element("timeline-key-left-time"), "the strip's fields");
    check(f.rows().view_size().y == rows_height, "selecting a key resized the rows");
    check(f.shows_text("Time") && f.shows_text("Value") && f.shows_text("Interpolation"), "the fields' labels");
    const auto key = f.timeline.selection().objects().front();
    // Enter commits the time, which moves the key; the strip follows it in place.
    time->Focus();
    time->SetValue("36");
    f.settle();
    check(f.undo_steps() == 0, "typing committed");
    f.h->context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    f.settle();
    check(f.shown_x(36) == 4 && f.undo_steps() == 1 && f.selected() == std::vector<std::string>{key},
        "Enter did not commit the time");
    check(form_control(f, "timeline-key-time") == time && time->GetValue() == "36", "the strip was built again");
    // Escape reverts the draft and keeps the selection; keys typed in a field never reach the rows.
    time->SetValue("12");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(time->GetValue() == "36" && f.undo_steps() == 1 && f.selected() == std::vector<std::string>{key},
        "Escape did not revert the draft alone");
    f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
    f.h->context().ProcessKeyDown(Rml::Input::KI_DELETE, 0);
    f.settle();
    check(!f.timeline.transport().playing() && f.document.contains(key) &&
        !f.context_keys.truthy(timeline_focus_key), "a key typed in a field reached the rows");
    // Shift with an arrow selects text in a field; it never jumps the playhead to an end.
    const auto playhead = f.timeline.transport().playhead();
    f.h->context().ProcessKeyDown(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    f.h->context().ProcessKeyDown(Rml::Input::KI_LEFT, Rml::Input::KM_SHIFT);
    f.h->context().ProcessKeyDown(Rml::Input::KI_RIGHT, Rml::Input::KM_SHIFT);
    f.settle();
    check(f.timeline.transport().playhead() == playhead && f.undo_steps() == 1,
        "Shift with an arrow typed in a field moved the playhead");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(time->GetValue() == "36", "Escape did not take back what Delete typed");
    // A blur commits the value.
    value->Focus();
    value->SetValue("6");
    f.focus_rows();
    check(f.shown_x(36) == 6 && f.undo_steps() == 2 && form_control(f, "timeline-key-value") == value,
        "a blur did not commit the value");
    // Values follow undo in place; a focused field with an edit keeps it, and the playhead moving changes nothing.
    check(f.undo.undo() && (f.settle(), value->GetValue() == "4") && form_control(f, "timeline-key-value") == value,
        "the strip did not follow undo in place");
    check(f.undo.redo(), "redo");
    f.settle();
    value->Focus();
    value->SetValue("9");
    f.settle();
    check(f.actions.invoke(play_pause_action), "play");
    for (int i = 1; i <= 3; ++i) {
        f.now += 1.0 / 24;
        f.draw();
    }
    check(f.actions.invoke(play_pause_action) && f.undo.undo(), "pause and undo");
    f.settle();
    check(value->GetValue() == "9" && f.undo_steps() == 1, "a focused edit was replaced");
    f.h->context().ProcessKeyDown(Rml::Input::KI_ESCAPE, 0);
    f.settle();
    check(value->GetValue() == "4" && f.undo.redo(), "Escape did not show the value");
    f.settle();
    // A choice commits at once and builds the handles' fields.
    interpolation->SetValue("bezier");
    f.settle();
    auto* left = form_control(f, "timeline-key-left-time");
    check(left && left->GetValue() == "-12" && f.undo_steps() == 3 && form_control(f, "timeline-key-right-value"),
        "a choice did not commit or show the handles");
    check(left->GetAttribute<Rml::String>("aria-label", "") == "Left Handle Time",
        "the compact handle caption lost its accessible name");
    auto* strip = f.element("timeline-strip");
    const auto edge = strip->GetAbsoluteOffset(Rml::BoxArea::Border).x + strip->GetBox().GetSize(Rml::BoxArea::Border).x;
    for (const char* id : {"timeline-key-time", "timeline-key-value", "timeline-key-interpolation",
            "timeline-key-left-time", "timeline-key-left-value", "timeline-key-right-time", "timeline-key-right-value"}) {
        auto* control = f.element(id);
        const auto size = control->GetBox().GetSize(Rml::BoxArea::Border);
        check(size.x >= 2 * size.y && control->GetAbsoluteOffset(Rml::BoxArea::Border).x + size.x <= edge,
            "the Bezier strip squeezed a control or let it escape the pane");
    }
    // A clip selected shows its name instead of fields; a replace drops a draft without a commit.
    f.click_item("clip/" + f.clip());
    check(!f.element("timeline-key-time") && f.rows().view_size().y == rows_height &&
        f.element("timeline-strip-caption")->GetInnerRML() == "Track 1 · Clip 1", "the strip did not show the clip");
    f.click_item(f.diamond(36));
    value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("7");
    Document other;
    f.document.replace(std::move(other));
    f.settle();
    check(!f.element("timeline-key-value") && f.document.size() == 0 && !f.timeline.take_refusal(),
        "a replace did not drop the draft");
}

// commit_draft() commits the key strip's pending draft at once, as leaving the field would in the next tick: a focused
// field's edit, or a draft that a blur queued. It returns a refusal's sentence instead of queuing it, and nothing for a
// draft whose key is gone or when nothing is pending.
void commit_draft_commits_the_strip_now() {
    ViewFixture f;
    f.keyed();
    check(f.timeline.commit_draft().empty() && f.undo_steps() == 0, "nothing pending committed something");
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    check(value != nullptr, "the strip shows no value");
    value->Focus();
    value->SetValue("7");
    check(f.timeline.commit_draft().empty() && f.shown_x(48) == 7 && f.undo_steps() == 1,
        "a focused draft did not commit at once");
    f.settle();
    check(f.undo_steps() == 1 && value->GetValue() == "7" && !f.timeline.take_refusal(),
        "the next tick committed the draft again");
    // A draft that a blur queued commits too.
    value->Focus();
    value->SetValue("8");
    f.rows().element()->Focus();
    check(f.timeline.commit_draft().empty() && f.shown_x(48) == 8 && f.undo_steps() == 2,
        "a draft that a blur queued did not commit at once");
    f.settle();
    check(f.undo_steps() == 2, "the queued draft committed again");
    // A refused draft gives its sentence, changes nothing and queues no refusal; the field then shows the value again.
    value->Focus();
    value->SetValue("abc");
    check(f.timeline.commit_draft() == "Enter a finite number." && f.shown_x(48) == 8 && f.undo_steps() == 2 &&
        !f.timeline.take_refusal(), "a refused draft did not give its sentence alone");
    f.settle();
    check(value->GetValue() == "8" && f.undo_steps() == 2 && !f.timeline.take_refusal(),
        "the refused field did not show the key's value again");
    // A draft whose key is gone commits nothing.
    const auto key = f.timeline.selection().objects().front();
    value->Focus();
    value->SetValue("9");
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})) && !f.document.contains(key),
        "the key was not deleted");
    check(f.timeline.commit_draft().empty() && f.undo_steps() == 3 && !f.timeline.take_refusal(),
        "a draft whose key is gone committed or refused");
}

// A focused strip draft commits in the tick's own sync when the timeline selection changes without a blur, as an
// accessibility Select does through the canvas or a host through selection(). The tick that commits it shows the moved
// key at its new frame in its own layers and asks for no other frame, and the next frame still shows it.
void a_draft_committed_in_the_sync_shows_at_once() {
    for (const bool routed : {true, false}) {
        ViewFixture f;
        f.keyed();
        f.click_item(f.diamond(48));
        auto* time = form_control(f, "timeline-key-time");
        check(time != nullptr, "the strip shows no time");
        time->Focus();
        time->SetValue("36");
        f.settle();
        check(f.undo_steps() == 0 && !f.rows().item_bounds(f.diamond(36)), "typing committed");
        const auto other = f.keys_at(f.diamond(0));
        if (routed) {
            const auto request = std::string("host/canvas/") + timeline_canvas_id + "/item/" + f.diamond(0);
            check(f.timeline.handle_accessibility({AccessibleAction::Select, request, ""}), "Select was not handled");
        } else {
            f.timeline.selection().replace(other);
        }
        f.draw();
        check(f.undo_steps() == 1, "the draft did not commit when the strip showed another key");
        const auto moved = f.rows().item_bounds(f.diamond(36));
        check(moved && std::abs(moved->x + moved->width / 2 - f.x_of(36)) < 1 && !f.requested, routed ?
            "the tick that committed the draft after a routed Select did not show the moved key in its own layers" :
            "the tick that committed the draft after a host's selection change did not show the moved key in its own "
            "layers");
        f.settle();
        check(f.rows().item_bounds(f.diamond(36)).has_value() && f.shown_x(36) == 4,
            "the next frame did not show the moved key");
    }
}

// A pause from the pane's input, Space on the rows or the toolbar's Pause, stops on the frame shown when it was given,
// even when the clock passed the next frame before the tick that applies it, as Play/Pause from the palette does.
void a_pause_from_input_stops_on_the_frame_shown() {
    for (const bool key : {true, false}) {
        ViewFixture f;
        f.keyed();
        f.focus_rows();
        f.now = 0;
        f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
        f.h->context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
        f.draw();
        check(f.timeline.transport().playing(), "Space did not play");
        for (int number = 1; number <= 4; ++number) {
            f.now = (number + .5) / 24;
            f.draw();
        }
        check(f.timeline.transport().playhead() == f.frame(4), "playback did not show frame 4");
        f.now = 5.5 / 24;
        if (key) {
            f.h->context().ProcessKeyDown(Rml::Input::KI_SPACE, 0);
            f.h->context().ProcessKeyUp(Rml::Input::KI_SPACE, 0);
        } else {
            auto* pause = f.element("timeline-play");
            check(pause != nullptr, "no Pause button");
            const auto offset = pause->GetAbsoluteOffset(Rml::BoxArea::Border);
            const auto size = pause->GetBox().GetSize(Rml::BoxArea::Border);
            f.h->context().ProcessMouseMove(static_cast<int>(offset.x + size.x / 2),
                static_cast<int>(offset.y + size.y / 2), 0);
            f.h->context().ProcessMouseButtonDown(0, 0);
            f.h->context().ProcessMouseButtonUp(0, 0);
        }
        f.draw();
        check(!f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(4) &&
            f.view.time() == f.frame(4), key ? "Space paused after the frame shown" :
            "the toolbar's Pause paused after the frame shown");
    }
}

// The frame whose tick applies a change draws it, so a click, a zoom or a time step asks for no second frame; a right
// click asks for one, for a host that takes the menu request before its ticks.
// A value edit of a shown key leaves the scene as it is, while the strip, the strip's key and the diamond's accessible
// name follow the document; a value that becomes non-finite takes the diamond away and a finite one brings it back.
void a_value_edit_keeps_the_view_current() {
    ViewFixture f;
    f.keyed();
    const auto diamond = f.diamond(48);
    const auto key = f.keys_at(diamond).front();
    f.click_item(diamond);
    const auto name = [&] {
        AccessibilityFrame frame;
        f.timeline.describe_accessibility(frame, 1);
        for (const auto& control : frame.controls)
            if (control.id == "host/canvas/timeline/item/" + diamond) return control.name;
        return std::string();
    };
    const auto value = [&] {
        auto* field = f.element("timeline-key-value");
        auto* control = dynamic_cast<Rml::ElementFormControl*>(field);
        return control ? std::string(control->GetValue()) : std::string();
    };
    const auto named = name();
    check(f.selected() == std::vector<std::string>{key} && value() == "4" && !named.empty(),
        "the strip does not show the clicked key");
    for (int i = 1; i <= 3; ++i) {
        check(bool(f.operators.run(set_key_value_operator, {{"key", key}, {"value", double(10 * i)},
            {"gesture", std::int64_t(7)}})), "the value edit was refused");
        f.draw();
        check(!f.requested && value() == std::to_string(10 * i) && name() == named &&
            f.selected() == std::vector<std::string>{key} && f.rows().item_bounds(diamond).has_value(),
            "a value edit left the strip, the selection or the diamond behind");
    }
    f.document.apply(Change().set(key, value_property, std::nan("")));
    f.settle();
    check(!f.rows().item_bounds(diamond), "a key with a NaN value is still drawn");
    f.document.apply(Change().set(key, value_property, 2.0));
    f.settle();
    check(f.rows().item_bounds(diamond).has_value() && name() == named, "the key that became finite is not drawn");
}

// A recording drag commits a value edit at each move: drags of 50 gesture commits that edit one key's value cost the
// same beside 2,000 and 16,000 other keys, whose scene the commits never build again. A run holds four drags, to pass
// the 2 ms floor.
void value_edits_cost_no_scene() {
    ViewFixture f;
    const auto show = [&f](int others) {
        SceneDocument s;
        s.clip("track-1", "clip-1", frame(0), frame(240));
        s.channel("clip-1", "m", "cube-1", object_transform_property, "translation.x");
        s.key("m", "m-0", frame(0), 0);
        s.key("m", "m-48", frame(48), 4);
        // The other keys lie far beyond the range, so no frame draws them.
        Change change;
        change.create_child("track-1", "far", clip_type, {{start_property, frame(100000)},
            {duration_property, frame(others + 1)}});
        change.create_child("far", "o", channel_type, {{target_property, Ref{"cube-2"}},
            {channel_property_property, std::string(object_transform_property)},
            {component_property, std::string("translation.x")}});
        for (int k = 0; k < others; ++k)
            change.create_child("o", "o-" + std::to_string(k), key_type, {{time_property, frame(k)},
                {value_property, double(k)}});
        s.document.apply(change);
        f.document.replace(std::move(s.document));
        f.settle();
        // The index builds itself again on its first read after the replace, which is not what a commit costs.
        f.shown("cube-1", frame(0));
    };
    std::int64_t gesture = 0;
    const auto commits = [&] {
        for (int drag = 0; drag < 4; ++drag) {
            ++gesture;
            for (int i = 1; i <= 50; ++i) {
                Transform moved;
                moved.translation.x = double(i);
                check(bool(f.commit("cube-1", moved, frame(0), gesture)), "a commit was refused");
                check(!f.timeline.tick(f.context), "a commit asked for another frame");
            }
        }
    };
    const auto small = timed([&] { show(2000); }, commits), large = timed([&] { show(16000); }, commits);
    const auto ratio = cost_ratio(small, large, constant_runs);
    check_that(ratio < constant_bound, "a value edit grows with the other keys: " + std::to_string(ratio));
}

void a_change_asks_for_no_second_frame() {
    ViewFixture f;
    f.keyed();
    const auto clip = f.centre("clip/" + f.clip());
    f.move_to(f.rows(), clip);
    f.h->context().ProcessMouseButtonDown(0, 0);
    f.h->context().ProcessMouseButtonUp(0, 0);
    f.draw();
    check(f.selected() == std::vector<std::string>{f.clip()} && !f.requested, "a click asked for a second frame");
    const double scale = f.rows().view().scale_x;
    f.h->context().ProcessMouseWheel(Rml::Vector2f{0, -2}, Rml::Input::KM_CTRL);
    f.draw();
    check(f.rows().view().scale_x > scale && !f.requested, "a zoom asked for a second frame");
    check(f.actions.invoke(next_frame_action), "Next Frame");
    f.draw();
    check(!f.requested, "a time step asked for a second frame");
    f.h->context().ProcessMouseButtonDown(1, 0);
    f.h->context().ProcessMouseButtonUp(1, 0);
    f.draw();
    check(f.requested, "a right click asked for no frame");
    f.draw();
    check(!f.requested && f.timeline.take_menu_request(), "the raised menu asked again, or was not raised");
}

void the_strip_names_its_key() {
    ViewFixture f;
    f.keyed();
    // The transform row's diamond at frame 48 stands for x, y and z.
    check(bool(f.key("cube-1", "translation.y", f.frame(48))) && bool(f.key("cube-1", "translation.z", f.frame(48))),
        "the y and z keys");
    f.settle();
    const auto keys = f.keys_at(f.diamond(48));
    check(keys.size() == 3, "the diamond does not hold three keys");
    const auto name = f.cube_label();
    const auto caption = [&f] {
        auto* element = f.element("timeline-strip-caption");
        return element ? element->GetInnerRML() : std::string("none");
    };
    const auto label = [&f] {
        auto* strip = f.element("timeline-strip");
        return strip ? strip->GetAttribute<Rml::String>("aria-label", "") : std::string();
    };
    f.click_item(f.diamond(48));
    check_that(caption() == name + " · Transform · Location X · 1 of 3", "the caption: " + caption());
    check_that(label() == "Key: " + name + " · Transform · Location X · 1 of 3", "the strip's name: " + label());
    // The caption follows the selection: the y key alone, then the diamond at frame 0, which holds one key.
    std::string y_key;
    for (const auto& key : keys)
        if (std::get<std::string>(*f.document.get(f.document.parent(key), component_property)) == "translation.y")
            y_key = key;
    f.timeline.selection().replace({y_key});
    f.settle();
    check_that(caption() == name + " · Transform · Location Y · 2 of 3", "the caption of y: " + caption());
    // Scroll the property row into view after the Bezier handles take a second line in this short panel.
    f.wheel(f.rows(), {f.x_of(24), f.rows().view_size().y / 2}, 1);
    f.click_item(f.diamond(0));
    check_that(caption() == name + " · Transform · Location X", "the caption of a lone key: " + caption());
    // A refused time leaves the field showing the key's time, focused or not.
    auto* time = form_control(f, "timeline-key-time");
    time->Focus();
    time->SetValue("500");
    f.h->context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
    f.settle();
    const auto refused = f.timeline.take_refusal();
    check(refused && refused->reason == "The time must lie inside the key's clip." && time->GetValue() == "0" &&
        f.undo_steps() == 2, "a time outside the clip was not refused, or the field kept it");
}

void the_strip_distinguishes_clips_on_different_tracks() {
    ViewFixture f;
    f.keyed();
    const auto first = f.clip();
    f.click_button("Add Track");
    const auto track = f.document.children(f.timeline.sequence()).back();
    f.click_button("Add Clip");
    const auto second = f.document.children(track).back();
    const auto expect = [&](const std::string& caption) {
        f.settle();
        check_that(f.element("timeline-strip-caption")->GetInnerRML() == caption &&
            f.element("timeline-strip")->GetAttribute<Rml::String>("aria-label", "") == "Clip: " + caption,
            "the strip did not identify " + caption);
    };
    expect("Track 2 · Clip 1");
    check(f.button("Edit key at playhead") && f.button("Delete key at playhead"),
        "the selected clip hid the lone playhead key's actions");
    f.timeline.selection().select(first);
    expect("Track 1 · Clip 1");
    f.timeline.selection().replace({first, track, second}, first);
    expect("Track 1 · Clip 1 · 1 of 2");
    f.timeline.selection().replace({first, track, second}, second);
    expect("Track 2 · Clip 1 · 2 of 2");
    f.document.apply(Change().set(track, object_name_property, std::string("Overlays"))
        .set(second, object_name_property, std::string("Intro")));
    expect("Overlays · Intro · 2 of 2");
    f.timeline.selection().replace({f.key_at(0), second}, second);
    f.settle();
    check(f.element("timeline-key-value") && !f.button("Delete key at playhead"),
        "a primary clip displaced the selected key's fields");
}

// The anchor a view rectangle of the rows canvas gives, in logical coordinates.
Rect anchor_of(ViewFixture& f, const Rect& view) {
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const float scale = f.context.frame->framebuffer_scale, ratio = f.ratio();
    return {(offset.x + view.x * ratio) / scale, (offset.y + view.y * ratio) / scale, view.width * ratio / scale,
        view.height * ratio / scale};
}

bool near_rect(const Rect& a, const Rect& b) {
    return std::abs(a.x - b.x) <= 0.01f && std::abs(a.y - b.y) <= 0.01f && std::abs(a.width - b.width) <= 0.01f &&
        std::abs(a.height - b.height) <= 0.01f;
}

void the_menu_key_raises_the_menu() {
    ViewFixture f;
    f.keyed();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const std::string item(f.rows().focused_item());
    const auto bounds = f.rows().item_bounds(item);
    check(item.rfind("keys/", 0) == 0 && bounds, "the focused item is not a diamond");
    const auto keys = f.keys_at(item);
    // The Menu key selects the focused item by the right click's rule and anchors the menu at it.
    f.key_press(Rml::Input::KI_APPS);
    auto request = f.timeline.take_menu_request();
    check(request && request->context.item == keys.front() && f.selected() == keys &&
        near_rect(request->anchor, anchor_of(f, *bounds)), "the Menu key");
    // Shift+F10 does the same; F10 alone does nothing.
    f.timeline.selection().clear();
    f.key_press(Rml::Input::KI_F10);
    check(!f.timeline.take_menu_request() && f.timeline.selection().empty(), "F10 alone raised a menu");
    f.key_press(Rml::Input::KI_F10, Rml::Input::KM_SHIFT);
    request = f.timeline.take_menu_request();
    check(request && request->context.item == keys.front() && f.selected() == keys, "Shift+F10");
    // Without a focused item the menu is for the playhead's time on empty space, where no row is keyed.
    f.ruler_click(24);
    f.focus_rows();
    f.rows().clear_item_focus();
    f.settle();
    const auto selected = f.selected();
    f.key_press(Rml::Input::KI_APPS);
    request = f.timeline.take_menu_request();
    check(request && request->context.item.empty() && f.selected() == selected &&
        std::abs(request->anchor.x - anchor_of(f, {float(f.x_of(24)), 0, 0, 0}).x) <= 0.01f &&
        !f.actions.status(insert_key_here_action, request->context).enabled, "the Menu key without a focused item");
}

void a_menu_anchor_follows_the_framebuffer_scale() {
    Frame doubled;
    ViewFixture f;
    f.keyed();
    doubled = f.h->workbench_frame();
    doubled.framebuffer_scale = 2;
    f.context.frame = &doubled;
    f.settle();
    f.focus_rows();
    f.key_press(Rml::Input::KI_END, Rml::Input::KM_CTRL);
    const auto bounds = f.rows().item_bounds(f.rows().focused_item());
    f.key_press(Rml::Input::KI_APPS);
    const auto request = f.timeline.take_menu_request();
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    check(bounds && request && std::abs(request->anchor.x - (offset.x + bounds->x * f.ratio()) / 2) <= 0.01f &&
        std::abs(request->anchor.width - bounds->width * f.ratio() / 2) <= 0.01f, "the anchor at a scale of 2");
    f.context.frame = &f.h->workbench_frame();
    f.settle();
}

void a_focused_draft_commits_before_a_hide_or_detach() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    const auto type_value = [&f](const char* draft) {
        f.click_item(f.diamond(48));
        auto* value = form_control(f, "timeline-key-value");
        value->Focus();
        value->SetValue(draft);
    };
    type_value("6");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(f.stored_number(key, value_property) == 6 && f.undo_steps() == 1, "a hide dropped the draft");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    type_value("7");
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 7 && f.undo_steps() == 2, "detach dropped the draft");
    f.timeline.attach(f.context);
    f.settle();
    // A draft for a key that is gone commits nothing.
    type_value("8");
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})), "delete");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(!f.timeline.take_refusal() && f.undo_steps() == 3, "a draft for a deleted key");
}

// A draft that a blur queued and the next tick has not committed yet survives a hide and detach, and so does one a
// hide held when detach comes before the tick: each commits once.
void queued_and_held_drafts_survive_a_hide_and_detach() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    const auto blurred = [&f](const char* draft) {
        f.click_item(f.diamond(48));
        auto* value = form_control(f, "timeline-key-value");
        value->Focus();
        value->SetValue(draft);
        f.rows().element()->Focus();
    };
    // A blur queues the draft; the hide comes in the same frame, before the tick.
    blurred("6");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.settle();
    check(f.stored_number(key, value_property) == 6 && f.undo_steps() == 1, "a hide dropped a queued draft");
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    // Detach before the tick that would commit a queued draft.
    blurred("7");
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 7 && f.undo_steps() == 2, "detach dropped a queued draft");
    f.timeline.attach(f.context);
    f.settle();
    // A hide holds a focused draft for the next tick, and detach comes first.
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("8");
    f.layout.set_collapsed(ViewArea::Panel, true);
    f.h->frame([&f] {
        f.views.present(f.h->workbench(), f.h->workbench_frame(), {});
        f.views.dispatch(f.h->workbench());
    });
    f.timeline.detach(f.context);
    check(f.stored_number(key, value_property) == 8 && f.undo_steps() == 3, "detach dropped a held draft");
    f.timeline.attach(f.context);
    f.layout.set_collapsed(ViewArea::Panel, false);
    f.settle();
    check(f.undo_steps() == 3 && !f.timeline.take_refusal(), "a draft committed twice, or was refused");
}

// When the key whose field has focus goes, as an undo of its creation takes it, the strip's fields go and keyboard
// focus moves to the rows canvas instead of leaving the timeline.
void a_field_that_goes_gives_focus_to_the_rows() {
    ViewFixture f;
    f.keyed();
    const auto key = f.key_at(48);
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    check(value && value->Focus(), "the value field took no focus");
    f.settle();
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", key}})), "delete");
    f.settle();
    check(!f.element("timeline-key-value") && f.h->context().GetFocusElement() == f.rows().element() &&
        f.context_keys.truthy(timeline_focus_key), "the rows canvas did not take the focus of a field that went");
    // An undo that takes the key the strip shows does the same.
    const auto channel = std::string(f.document.parent(f.key_at(0)));
    check(bool(f.operators.run(insert_key_operator, {{"channel", channel}, {"time", f.frame(30)}, {"value", 2.0}})),
        "Insert Key");
    f.settle();
    f.click_item(f.diamond(30));
    auto* again = form_control(f, "timeline-key-value");
    check(again && again->Focus(), "the value field took no focus again");
    f.settle();
    check(f.undo.undo() && !f.key_at(30).size(), "undo of Insert Key");
    f.settle();
    check(f.h->context().GetFocusElement() == f.rows().element() && f.context_keys.truthy(timeline_focus_key),
        "an undo that took the key took the focus out of the timeline");
}

void a_draft_commits_to_the_key_it_was_typed_for() {
    ViewFixture f;
    f.keyed();
    const auto first = f.key_at(0), second = f.key_at(48);
    f.click_item(f.diamond(48));
    auto* value = form_control(f, "timeline-key-value");
    value->Focus();
    value->SetValue("6");
    // The click moves focus first, so the draft goes to the key at 48 before the strip shows the key at 0.
    f.click_item(f.diamond(0));
    check(f.stored_number(second, value_property) == 6 && f.stored_number(first, value_property) == 0 &&
        form_control(f, "timeline-key-value")->GetValue() == "0" && f.undo_steps() == 1, "the draft went elsewhere");
}

void strip_fields_are_tab_stops() {
    ViewFixture f;
    f.keyed();
    f.click_item(f.diamond(48));
    const auto focused = [&f] {
        auto* element = f.h->context().GetFocusElement();
        return element ? element->GetId() : std::string();
    };
    form_control(f, "timeline-key-time")->Focus();
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-value", "Tab from Time: " + focused());
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-interpolation", "Tab from Value: " + focused());
    // A disabled field is no Tab stop.
    form_control(f, "timeline-key-value")->SetAttribute("disabled", "disabled");
    f.draw();
    form_control(f, "timeline-key-time")->Focus();
    f.key_press(Rml::Input::KI_TAB);
    check_that(focused() == "timeline-key-interpolation", "Tab past a disabled field: " + focused());
}

void a_menu_request_follows_document_changes() {
    ViewFixture f;
    f.keyed();
    const auto right_click = [&f](CanvasPoint point) {
        f.move_to(f.rows(), point);
        f.h->context().ProcessMouseButtonDown(1, 0);
        f.h->context().ProcessMouseButtonUp(1, 0);
        f.settle();
    };
    const auto row_y = f.centre(f.diamond(48)).y;
    // A change elsewhere keeps the request.
    right_click({f.x_of(30), row_y});
    check(bool(f.operators.run(rename_object_operator, {{"object", std::string("cube-1")},
        {"name", std::string("Renamed")}})), "rename");
    f.settle();
    check(f.timeline.take_menu_request().has_value(), "an unrelated change dropped the request");
    // Deleting the row's channel drops it, and Insert Key Here with it.
    right_click({f.x_of(30), row_y});
    const auto context = f.timeline.take_menu_request();
    right_click({f.x_of(30), row_y});
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", f.first(channel_type)}})), "delete");
    f.settle();
    check(!f.timeline.take_menu_request() && context &&
        !f.actions.status(insert_key_here_action, context->context).enabled, "a deleted channel kept the request");
    // So does deleting the item the menu was raised on.
    check(f.undo.undo(), "undo");
    f.settle();
    right_click(f.centre("clip/" + f.clip()));
    check(bool(f.operators.run(delete_timeline_items_operator, {{"item", f.clip()}})), "delete the clip");
    f.settle();
    check(!f.timeline.take_menu_request(), "a deleted item kept the request");
}

std::vector<std::string> menu_ids(const ActionRegistry& actions, const ActionContext& context) {
    std::vector<std::string> ids;
    for (const auto& target : actions.capture_actions(timeline_context_surface, context)) ids.emplace_back(target.id());
    return ids;
}

bool invoke_from_menu(ViewFixture& f, std::string_view id, const ActionContext& context) {
    for (const auto& target : f.actions.capture_actions(timeline_context_surface, context))
        if (target.id() == id) return f.actions.invoke(target);
    return false;
}

void a_right_click_raises_the_context_menu() {
    ViewFixture f;
    // The pointer alternates between the clip and the property row as the handle fields appear and disappear.
    f.layout.extent(ViewArea::Panel).resize(300, static_cast<float>(f.h->workbench_frame().height));
    f.keyed();
    const auto right_click = [&f](CanvasPoint point) {
        f.move_to(f.rows(), point);
        f.h->context().ProcessMouseButtonDown(1, 0);
        f.h->context().ProcessMouseButtonUp(1, 0);
        f.draw();
        const bool asked = f.requested;
        f.settle();
        return asked;
    };
    check(!f.timeline.take_menu_request(), "a request before a right click");
    const auto diamond = f.centre(f.diamond(48));
    const auto keys = f.keys_at(f.diamond(48));
    check(right_click(diamond), "a right click asked for no frame");
    auto request = f.timeline.take_menu_request();
    check(request && request->surface == timeline_context_surface && request->context.view == timeline_view &&
        request->context.item == keys.front() && f.selected() == keys, "a right click on an unselected diamond");
    check(!f.timeline.take_menu_request(), "a request is taken once");
    const auto offset = f.rows().element()->GetAbsoluteOffset(Rml::BoxArea::Content);
    const float scale = f.h->workbench_frame().framebuffer_scale;
    check(std::abs(request->anchor.x - (offset.x + diamond.x * f.ratio()) / scale) <= 1 &&
        std::abs(request->anchor.y - (offset.y + diamond.y * f.ratio()) / scale) <= 1 &&
        request->anchor.width == 0 && request->anchor.height == 0, "the anchor is not the pointer");
    check(menu_ids(f.actions, request->context) == std::vector<std::string>{constant_interpolation_action,
        linear_interpolation_action, bezier_interpolation_action, delete_timeline_items_operator,
        insert_key_here_action}, "the menu's actions");
    // An action of the menu runs in the next tick, on the item and the selection.
    check(invoke_from_menu(f, bezier_interpolation_action, request->context), "Bezier Interpolation");
    f.settle();
    check(std::get<std::string>(*f.document.get(keys.front(), interpolation_property)) == "bezier" &&
        f.undo_steps() == 1, "Bezier Interpolation did not run once");
    // A right click on a selected item keeps the selection.
    f.click_item(f.diamond(0));
    f.click_item(f.diamond(48), Rml::Input::KM_SHIFT);
    const auto both = f.selected();
    right_click(diamond);
    request = f.timeline.take_menu_request();
    check(request && f.selected() == both && both.size() == 2, "a right click on a selected item changed it");
    // A clip is the item over it, where Insert Key Here has no row to key.
    right_click(f.centre("clip/" + f.clip()));
    request = f.timeline.take_menu_request();
    check(request && request->context.item == f.clip() && f.selected() == std::vector<std::string>{f.clip()},
        "a right click on a clip");
    const auto refusal = f.actions.status(insert_key_here_action, request->context);
    check(!refusal.enabled && refusal.disabled_reason == "Open the menu on an object or property row.",
        "Insert Key Here on a track row");
    // Over empty space of the property row at frame 30 the item is empty and the selection stays; Insert Key Here keys
    // the row's property there in one step and selects the new key.
    right_click({f.x_of(30), diamond.y});
    request = f.timeline.take_menu_request();
    check(request && request->context.item.empty() && f.selected() == std::vector<std::string>{f.clip()},
        "a right click on empty space");
    check(!f.actions.status(insert_key_here_action, {}).enabled, "Insert Key Here outside its menu");
    const auto count = f.key_count();
    const double shown = f.shown_x(30);
    check(invoke_from_menu(f, insert_key_here_action, request->context), "Insert Key Here");
    f.settle();
    // Undo removes the new key, which leaves the selection, so the selection is read first.
    check(f.key_count() == count + 1 && !f.key_at(30).empty() && f.shown_x(30) == shown &&
        f.selected() == std::vector<std::string>{f.key_at(30)} && f.undo_steps() == 2,
        "Insert Key Here did not key the row in one step");
    // A replace drops a request not taken and a run of the menu not yet applied.
    right_click(diamond);
    request = f.timeline.take_menu_request();
    right_click(diamond);
    check(request && invoke_from_menu(f, linear_interpolation_action, request->context), "Linear Interpolation");
    f.document.replace(Document());
    f.settle();
    check(!f.timeline.take_menu_request() && !f.timeline.take_refusal() && f.document.size() == 0,
        "a replace kept a request or a run");
}

std::vector<TestCase> view_cases() {
    return {
        {"items_can_cross_the_outside_layers", items_can_cross_the_outside_layers},
        {"hiding_during_input_discards_the_remaining_events", hiding_during_input_discards_the_remaining_events},
        {"selection_uses_live_item_members", selection_uses_live_item_members},
        {"item_navigation_before_the_first_tick", item_navigation_before_the_first_tick},
        {"enter_uses_focus_set_earlier_in_the_batch", enter_uses_focus_set_earlier_in_the_batch},
        {"inexact_rate_trims_preserve_one_frame", inexact_rate_trims_preserve_one_frame},
        {"add_clip_uses_the_remaining_flicks", add_clip_uses_the_remaining_flicks},
        {"invalid_range_uses_the_complete_default", invalid_range_uses_the_complete_default},
        {"picker_and_headers_distinguish_delimiters_in_names", picker_and_headers_distinguish_delimiters_in_names},
        {"extending_a_trim_previews_newly_visible_keys", extending_a_trim_previews_newly_visible_keys},
        {"clip_focus_padding_stays_in_dp_after_zoom", clip_focus_padding_stays_in_dp_after_zoom},
        {"fitted_ruler_and_playhead_keep_every_column", fitted_ruler_and_playhead_keep_every_column},
        {"hairlines_stay_one_device_pixel_at_maximum_zoom", hairlines_stay_one_device_pixel_at_maximum_zoom},
        {"invalid_stored_rates_use_unsnapped_input", invalid_stored_rates_use_unsnapped_input},
        {"the_view_draws_rows_and_follows_the_playhead", the_view_draws_rows_and_follows_the_playhead},
        {"clicks_boxes_and_escape_select", clicks_boxes_and_escape_select},
        {"navigation_keeps_the_ruler_in_step", navigation_keeps_the_ruler_in_step},
        {"keys_drive_the_transport_while_focused", keys_drive_the_transport_while_focused},
        {"a_default_sequence_shows_frames_1_to_250", a_default_sequence_shows_frames_1_to_250},
        {"later_tracks_draw_on_top", later_tracks_draw_on_top},
        {"accessibility_changes_the_timeline_selection", accessibility_changes_the_timeline_selection},
        {"accessibility_never_selects_deleted_keys", accessibility_never_selects_deleted_keys},
        {"header_rows_mute_collapse_and_select_objects", header_rows_mute_collapse_and_select_objects},
        {"header_rows_take_the_keyboard", header_rows_take_the_keyboard},
        {"strip_fields_show_focus_and_dropdown_borders", strip_fields_show_focus_and_dropdown_borders},
        {"the_picker_chooses_the_sequence", the_picker_chooses_the_sequence},
        {"replace_resets_the_timeline", replace_resets_the_timeline},
        {"the_view_idles_and_follows_layout_and_theme", the_view_idles_and_follows_layout_and_theme},
        {"a_far_key_keeps_hits_cheap", a_far_key_keeps_hits_cheap},
        {"an_idle_tick_costs_no_keys", an_idle_tick_costs_no_keys},
        {"unchanged_timeline_placement_costs_no_rows", unchanged_timeline_placement_costs_no_rows},
        {"an_inexact_rate_draws_and_seeks_unsnapped", an_inexact_rate_draws_and_seeks_unsnapped},
        {"the_rows_canvas_keeps_keyboard_focus", the_rows_canvas_keeps_keyboard_focus},
        {"high_contrast_and_keyboard_focus_show", high_contrast_and_keyboard_focus_show},
        {"ctrl_deselecting_a_large_diamond_is_linear", ctrl_deselecting_a_large_diamond_is_linear},
        {"a_batch_never_selects_deleted_keys", a_batch_never_selects_deleted_keys},
        {"the_first_shown_frame_is_fitted_and_resizes_follow", the_first_shown_frame_is_fitted_and_resizes_follow},
        {"item_focus_ends_and_reveals", item_focus_ends_and_reveals},
        {"item_focus_resets_on_a_replace", item_focus_resets_on_a_replace},
        {"the_header_column_wheels_the_rows", the_header_column_wheels_the_rows},
        {"disclosures_name_their_rows", disclosures_name_their_rows},
        {"toolbar_buttons_show_disabled_actions", toolbar_buttons_show_disabled_actions},
        {"playback_and_seeks_at_the_edges", playback_and_seeks_at_the_edges},
        {"focus_ends_with_hide_and_detach", focus_ends_with_hide_and_detach},
        {"the_highlight_follows_pans_and_zooms", the_highlight_follows_pans_and_zooms},
        {"headers_pickers_and_hidden_state", headers_pickers_and_hidden_state},
        {"add_clip_refuses_without_a_track_and_stacks_on_a_full_one",
            add_clip_refuses_without_a_track_and_stacks_on_a_full_one},
        {"undo_restores_a_deleted_chosen_sequence", undo_restores_a_deleted_chosen_sequence},
        {"a_key_drag_is_one_step", a_key_drag_is_one_step},
        {"a_drag_previews_without_changing_the_document", a_drag_previews_without_changing_the_document},
        {"clip_moves_and_trims_snap_and_clamp", clip_moves_and_trims_snap_and_clamp},
        {"interrupted_drags_change_nothing", interrupted_drags_change_nothing},
        {"a_drag_of_many_keys_commits_once", a_drag_of_many_keys_commits_once},
        {"a_selection_change_ends_a_drag", a_selection_change_ends_a_drag},
        {"the_release_commits_the_shown_delta", the_release_commits_the_shown_delta},
        {"overlapping_clips_stop_a_drag_and_refuse_once", overlapping_clips_stop_a_drag_and_refuse_once},
        {"a_refused_release_asks_for_a_frame", a_refused_release_asks_for_a_frame},
        {"a_value_edit_keeps_the_view_current", a_value_edit_keeps_the_view_current},
        {"value_edits_cost_no_scene", value_edits_cost_no_scene},
        {"a_change_during_a_drag_cancels_it_once", a_change_during_a_drag_cancels_it_once},
        {"escape_disarms_an_unmoved_press", escape_disarms_an_unmoved_press},
        {"a_key_dropped_onto_another_replaces_it_until_undo", a_key_dropped_onto_another_replaces_it_until_undo},
        {"keys_of_several_clips_stop_at_the_tightest_window", keys_of_several_clips_stop_at_the_tightest_window},
        {"an_inexact_rate_drags_unsnapped", an_inexact_rate_drags_unsnapped},
        {"a_drag_in_one_batch_commits", a_drag_in_one_batch_commits},
        {"a_second_button_leaves_a_drag_alone", a_second_button_leaves_a_drag_alone},
        {"a_zoom_under_a_still_pointer_chooses_the_cursor_again",
            a_zoom_under_a_still_pointer_chooses_the_cursor_again},
        {"a_preview_costs_the_dragged_keys", a_preview_costs_the_dragged_keys},
        {"a_marquee_over_many_keys_is_linear", a_marquee_over_many_keys_is_linear},
        {"edges_set_the_resize_cursor", edges_set_the_resize_cursor},
        {"the_strip_edits_or_deletes_one_key_at_the_playhead", the_strip_edits_or_deletes_one_key_at_the_playhead},
        {"playhead_buttons_never_guess_or_retarget", playhead_buttons_never_guess_or_retarget},
        {"the_key_strip_shows_and_commits", the_key_strip_shows_and_commits},
        {"commit_draft_commits_the_strip_now", commit_draft_commits_the_strip_now},
        {"a_draft_committed_in_the_sync_shows_at_once", a_draft_committed_in_the_sync_shows_at_once},
        {"a_pause_from_input_stops_on_the_frame_shown", a_pause_from_input_stops_on_the_frame_shown},
        {"a_change_asks_for_no_second_frame", a_change_asks_for_no_second_frame},
        {"the_strip_names_its_key", the_strip_names_its_key},
        {"the_strip_distinguishes_clips_on_different_tracks", the_strip_distinguishes_clips_on_different_tracks},
        {"the_menu_key_raises_the_menu", the_menu_key_raises_the_menu},
        {"a_menu_anchor_follows_the_framebuffer_scale", a_menu_anchor_follows_the_framebuffer_scale},
        {"a_focused_draft_commits_before_a_hide_or_detach", a_focused_draft_commits_before_a_hide_or_detach},
        {"queued_and_held_drafts_survive_a_hide_and_detach", queued_and_held_drafts_survive_a_hide_and_detach},
        {"a_field_that_goes_gives_focus_to_the_rows", a_field_that_goes_gives_focus_to_the_rows},
        {"a_draft_commits_to_the_key_it_was_typed_for", a_draft_commits_to_the_key_it_was_typed_for},
        {"strip_fields_are_tab_stops", strip_fields_are_tab_stops},
        {"a_menu_request_follows_document_changes", a_menu_request_follows_document_changes},
        {"a_right_click_raises_the_context_menu", a_right_click_raises_the_context_menu},
    };
}

}

// With --dawn, the view's cases draw through DawnBackend instead; that run exits 77 without a Vulkan adapter.
int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--dawn") {
#ifdef RMLUI_VISUAL_CANVAS_DAWN
        std::unique_ptr<GpuDevice> gpu;
        try {
            gpu = std::make_unique<GpuDevice>();
        } catch (const GpuUnavailable& error) {
            std::cout << "timeline_test --dawn: skipped: " << error.what() << '\n';
            return 77;
        }
        dawn_gpu = gpu.get();
        // Each case fails on a device error it raised, which Dawn reports without stopping the case, whether or not
        // the case failed otherwise; errors left from an earlier case are that case's and are dropped first.
        auto cases = view_cases();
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
        const int result = run_cases("timeline_test --dawn", cases);
        dawn_gpu = nullptr;
        return result;
#else
        std::cerr << "timeline_test: built without Dawn\n";
        return 1;
#endif
    }
    auto cases = std::vector<TestCase>{
        {"attach_registers_types_and_the_provider", attach_registers_types_and_the_provider},
        {"driven_commits_key_through_the_timeline", driven_commits_key_through_the_timeline},
        {"a_group_of_commits_never_stops_halfway", a_group_of_commits_never_stops_halfway},
        {"key_property_keys_the_selection_in_one_step", key_property_keys_the_selection_in_one_step},
        {"key_property_keys_scene_objects_only", key_property_keys_scene_objects_only},
        {"commit_operators_declare_what_they_read", commit_operators_declare_what_they_read},
        {"commits_key_animated_components_and_store_the_rest", commits_key_animated_components_and_store_the_rest},
        {"commits_show_exactly_the_committed_value", commits_show_exactly_the_committed_value},
        {"commits_refuse_with_reasons", commits_refuse_with_reasons},
        {"the_timeline_follows_root_sequences", the_timeline_follows_root_sequences},
        {"replace_serves_nothing_of_the_old_document", replace_serves_nothing_of_the_old_document},
        {"attach_and_detach_leave_nothing_behind", attach_and_detach_leave_nothing_behind},
        {"a_fallback_view_without_a_lent_one", a_fallback_view_without_a_lent_one},
        {"asking_for_the_commit_operator_changes_nothing", asking_for_the_commit_operator_changes_nothing},
        {"following_costs_the_change_not_the_document", following_costs_the_change_not_the_document},
        {"properties_commits_two_driven_cubes_in_one_step", properties_commits_two_driven_cubes_in_one_step},
        {"a_drag_over_driven_and_undriven_cubes_is_one_step", a_drag_over_driven_and_undriven_cubes_is_one_step},
        {"a_group_of_commits_over_one_clip_costs_its_runs", a_group_of_commits_over_one_clip_costs_its_runs},
        {"every_timeline_operator_is_one_undoable_step", every_timeline_operator_is_one_undoable_step},
        {"operators_act_on_the_timeline_selection", operators_act_on_the_timeline_selection},
        {"set_key_time_keeps_the_keys_of_a_channel_apart", set_key_time_keeps_the_keys_of_a_channel_apart},
        {"key_fields_show_and_commit", key_fields_show_and_commit},
        {"key_fields_read_sequence_time", key_fields_read_sequence_time},
        {"a_strip_time_stays_inside_the_clip", a_strip_time_stays_inside_the_clip},
        {"key_captions_name_the_component", key_captions_name_the_component},
        {"interpolation_actions_check_the_current_one", interpolation_actions_check_the_current_one},
        {"a_context_item_of_another_type_selects_nothing", a_context_item_of_another_type_selects_nothing},
        {"delete_carries_selected_descendants", delete_carries_selected_descendants},
        {"the_selection_prunes_and_clears_on_replace", the_selection_prunes_and_clears_on_replace},
        {"selections_stay_apart", selections_stay_apart},
        {"timeline_operators_declare_what_they_read", timeline_operators_declare_what_they_read},
        {"timeline_operators_refuse_with_the_builders_reasons", timeline_operators_refuse_with_the_builders_reasons},
        {"polls_follow_the_selection_the_document_and_the_item", polls_follow_the_selection_the_document_and_the_item},
        {"moving_clips_is_one_build", moving_clips_is_one_build},
        {"repeated_polls_are_memoized", repeated_polls_are_memoized},
        {"polls_with_parameters_are_memoized", polls_with_parameters_are_memoized},
        {"playback_follows_the_clock_on_whole_frames", playback_follows_the_clock_on_whole_frames},
        {"stepping_clamps_and_stop_returns", stepping_clamps_and_stop_returns},
        {"disabling_loop_finishes_the_current_pass", disabling_loop_finishes_the_current_pass},
        {"inexact_rates_disable_stepping", inexact_rates_disable_stepping},
        {"playback_is_exact_after_hours", playback_is_exact_after_hours},
        {"a_backward_clock_never_moves_the_playhead_back", a_backward_clock_never_moves_the_playhead_back},
        {"ranges_at_the_edges", ranges_at_the_edges},
        {"ticks_ask_for_frames_only_while_playing", ticks_ask_for_frames_only_while_playing},
        {"playback_runs_with_the_view_hidden", playback_runs_with_the_view_hidden},
        {"asking_for_the_commit_operator_never_pauses", asking_for_the_commit_operator_never_pauses},
        {"a_driven_edit_records_while_playing_and_seeks_when_paused",
            a_driven_edit_records_while_playing_and_seeks_when_paused},
        {"a_commit_outside_the_range_shows_the_playhead", a_commit_outside_the_range_shows_the_playhead},
        {"a_new_document_shows_the_playhead", a_new_document_shows_the_playhead},
        {"a_commit_without_a_sequence_moves_nothing", a_commit_without_a_sequence_moves_nothing},
        {"a_refused_commit_does_not_pause", a_refused_commit_does_not_pause},
        {"new_keys_are_bezier_with_flat_handles", new_keys_are_bezier_with_flat_handles},
        {"new_sequences_cover_frames_1_to_250", new_sequences_cover_frames_1_to_250},
        {"key_actions_do_not_pause", key_actions_do_not_pause},
        {"a_properties_commit_keys_the_shown_frame_while_playing",
            a_properties_commit_keys_the_shown_frame_while_playing},
        {"key_actions_read_the_selection", key_actions_read_the_selection},
        {"key_steps_work_at_any_frame_rate", key_steps_work_at_any_frame_rate},
        {"next_and_previous_key_seek", next_and_previous_key_seek},
        {"seeking_while_playing_continues_from_the_new_frame", seeking_while_playing_continues_from_the_new_frame},
        {"transport_actions_and_their_states", transport_actions_and_their_states},
        {"playback_follows_the_sequence", playback_follows_the_sequence},
        {"transport_polls_and_ticks_cost_no_keys", transport_polls_and_ticks_cost_no_keys},
        {"rows_follow_tracks_objects_and_properties", rows_follow_tracks_objects_and_properties},
        {"diamonds_stand_for_keys_at_one_time", diamonds_stand_for_keys_at_one_time},
        {"keys_show_only_inside_their_clip", keys_show_only_inside_their_clip},
        {"muted_tracks_and_far_keys", muted_tracks_and_far_keys},
        {"left_out_items_are_not_drawn", left_out_items_are_not_drawn},
        {"scene_cost_follows_the_keys", scene_cost_follows_the_keys},
        {"property_row_construction_scales_with_channels", property_row_construction_scales_with_channels},
        {"the_ruler_labels_frames_and_keeps_tick_ids", the_ruler_labels_frames_and_keeps_tick_ids},
        {"scene_items_use_theme_colors_and_one_text_size", scene_items_use_theme_colors_and_one_text_size},
        {"layers_rebuild_what_changed", layers_rebuild_what_changed},
        {"value_edits_leave_the_scene_alone", value_edits_leave_the_scene_alone},
        {"scene_ids_escape_document_ids", scene_ids_escape_document_ids},
        {"clips_name_their_labels", clips_name_their_labels},
        {"scene_text_goes_through_translate", scene_text_goes_through_translate},
        {"host_transport_methods_drive_timeline", host_transport_methods_drive_timeline},
    };
    for (auto& view_case : view_cases()) cases.push_back(std::move(view_case));
    return run_cases("timeline_test", cases);
}
