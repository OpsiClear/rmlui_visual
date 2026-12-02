#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/inspector.hpp>
#include <rmlui_visual/scene.hpp>

#include "check.hpp"
#include "cost.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using namespace rmlui_visual;

Time frame(std::int64_t number) { return Time{number * (flicks_per_second / 24)}; }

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
    Document document;
    UndoStack undo{document};
    ActionRegistry actions;
    OperatorRegistry operators{document, undo, actions};
    ContextKeyService keys;
    ViewLayout layout{{}};
    WorkbenchController views{layout, actions, keys};
    Selection selection;
    ObjectTypes types;
    EvaluatedView view{document};
    ModuleContext context{operators, document, selection, views, layout};
    SceneModule scene;
    TimelineModule timeline;

    explicit Fixture(bool lend_view = true, const Translate* translate = nullptr) {
        context.types = &types;
        context.evaluated = lend_view ? &view : nullptr;
        context.translate = translate;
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
    // cube-1 with its x translation keyed at two frames, with no undo steps.
    void add_cube_keyed_at(std::pair<std::int64_t, double> first, std::pair<std::int64_t, double> second) {
        add(1);
        Transform start;
        start.translation.x = first.second;
        check(bool(operators.run(set_transform_operator, {{"object", std::string("cube-1")}, {"transform", start}})),
            "the cube was not moved");
        check(bool(key("cube-1", "translation.x", frame(first.first))), "the first key was refused");
        auto moved = shown("cube-1", frame(second.first));
        moved.translation.x = second.second;
        check(bool(commit("cube-1", moved, frame(second.first))), "the second key was refused");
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
    check(bool(f.operators.run("animation.key_property", {{"property", std::string("transform")},
        {"time", Time{0}}})) && f.sequences() == 1 && f.undo_steps() == 1, "one sequence in one step");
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

    // Without a registry every type is keyed, as before.
    f.timeline.detach(f.context);
    f.scene.detach(f.context);
    f.context.types = nullptr;
    f.scene.attach(f.context);
    f.timeline.attach(f.context);
    const auto keys = f.key_count();
    check(f.key(first_of(f.document, sequence_type), "", frame(0), "missing").reason ==
        "T:The property cannot be animated.", "without a registry a sequence was refused as a timeline item");
    check(bool(f.key(first_of(f.document, key_type), "", frame(2), value_property)) && f.key_count() == keys + 1,
        "without a registry a key's value was not keyed");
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

    // A root sequence before the first becomes current, and the provider reads it.
    Change earlier;
    earlier.create("sequence-a", sequence_type, {{"name", std::string("A")}}, 0);
    f.document.apply(earlier);
    check(f.timeline.sequence() == "sequence-a" && !f.view.driver("cube-1", object_transform_property),
        "the earlier sequence is not current");
    // A sequence under another object is not a root, and a later root sequence changes nothing.
    Change nested;
    nested.create_child("cube-1", "sequence-n", sequence_type).create("sequence-z", sequence_type);
    f.document.apply(nested);
    check(f.timeline.sequence() == "sequence-a", "a nested or later sequence became current");
    // Moving the current one away re-picks.
    Change moved;
    moved.move("sequence-a", "", 2);
    f.document.apply(moved);
    check(f.timeline.sequence() == first && f.view.driver("cube-1", object_transform_property),
        "moving the current sequence back did not re-pick");
    Change removed;
    removed.remove(first);
    f.document.apply(removed);
    check(f.timeline.sequence() == "sequence-a", "removing the current sequence did not fall back");
    Change all;
    all.remove("sequence-a").remove("sequence-z");
    f.document.apply(all);
    check(f.timeline.sequence().empty(), "a sequence is current without a root sequence");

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
    const auto listeners = f.document.listener_count();
    for (int round = 0; round < 2; ++round) {
        const auto revision = f.types.revision();
        f.timeline.attach(f.context);
        check(f.types.revision() != revision && f.operator_ids().size() == operators.size() + 3 &&
            f.document.listener_count() > listeners, "attach registered nothing");
        f.timeline.detach(f.context);
        check(f.operator_ids() == operators && f.document.listener_count() == listeners &&
            !f.view.remove_provider("animation") && !f.view.keying(), "detach left an operator, listener or provider");
        for (const char* type : {"sequence", "track", "clip", "channel", "key"})
            check(!f.types.find(type), "detach left a type");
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
    f.timeline.attach(f.context);
    check(f.view.keying() && f.operator_ids().size() == operators.size() + 3, "attach after a failure");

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

}

int main() {
    return run_cases("timeline_test", {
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
    });
}
