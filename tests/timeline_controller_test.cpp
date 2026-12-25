#include "timeline_test_harness.hpp"
#include <chrono>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace {

using namespace rmlui_visual;
using namespace rmlui_visual::timeline_test;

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

std::vector<TestCase> suite_cases() {
    return {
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
        {"properties_commits_two_driven_cubes_in_one_step", properties_commits_two_driven_cubes_in_one_step},
        {"a_drag_over_driven_and_undriven_cubes_is_one_step", a_drag_over_driven_and_undriven_cubes_is_one_step},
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
        {"a_driven_edit_records_while_playing_and_seeks_when_paused", a_driven_edit_records_while_playing_and_seeks_when_paused},
        {"a_commit_outside_the_range_shows_the_playhead", a_commit_outside_the_range_shows_the_playhead},
        {"a_new_document_shows_the_playhead", a_new_document_shows_the_playhead},
        {"a_commit_without_a_sequence_moves_nothing", a_commit_without_a_sequence_moves_nothing},
        {"a_refused_commit_does_not_pause", a_refused_commit_does_not_pause},
        {"new_keys_are_bezier_with_flat_handles", new_keys_are_bezier_with_flat_handles},
        {"new_sequences_cover_frames_1_to_250", new_sequences_cover_frames_1_to_250},
        {"key_actions_do_not_pause", key_actions_do_not_pause},
        {"a_properties_commit_keys_the_shown_frame_while_playing", a_properties_commit_keys_the_shown_frame_while_playing},
        {"key_actions_read_the_selection", key_actions_read_the_selection},
        {"key_steps_work_at_any_frame_rate", key_steps_work_at_any_frame_rate},
        {"next_and_previous_key_seek", next_and_previous_key_seek},
        {"seeking_while_playing_continues_from_the_new_frame", seeking_while_playing_continues_from_the_new_frame},
        {"transport_actions_and_their_states", transport_actions_and_their_states},
        {"playback_follows_the_sequence", playback_follows_the_sequence},
        {"host_transport_methods_drive_timeline", host_transport_methods_drive_timeline},
    };
}

} // namespace

int main() {
    return run_cases("timeline_controller_test", suite_cases());
}
