#include <rmlui_visual/timeline.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/refusal_queue.hpp>
#include <rmlui_visual/scene.hpp>

#include "timeline_operators.hpp"
#include "timeline_view.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

struct TypeEntry {
    const char* type;
    const char* label;
    bool shown;
};

constexpr TypeEntry timeline_types[] = {{sequence_type, "Sequence", true}, {track_type, "Track", false},
    {clip_type, "Clip", false}, {channel_type, "Channel", false}, {key_type, "Key", false}};

constexpr const char* published_keys[] = {timeline_playing_key, timeline_loop_key, timeline_focus_key,
    timeline_has_sequence_key};

constexpr auto no_sequence_reason = "Add a sequence first.";
constexpr auto inexact_rate_reason = "A frame rate must give whole flicks per frame.";
constexpr auto select_object_reason = "Select an object to key.";
constexpr auto no_row_reason = "Open the menu on an object or property row.";
// What a sequence without a valid range plays: frames 1 to 250 at 24 fps, what a new sequence covers (Blender's
// defaults). Without a sequence the playhead rests on its first frame, so the first key lands on the frame shown.
constexpr std::int64_t fallback_first_frame = 1, fallback_frames = 250;
constexpr FrameRate fallback_rate{24, 1};

Time first_frame_time() {
    return *frame_time(fallback_first_frame, fallback_rate);
}

// The first root of type "sequence" in document order, or empty. Costs the roots before it.
std::string first_sequence(const Document& document) {
    for (const auto& root : document.roots())
        if (document.type(root) == sequence_type) return root;
    return {};
}

bool root_sequence(const Document& document, const std::string& id) {
    return document.contains(id) && document.type(id) == sequence_type && document.parent(id).empty();
}

// Whether the current sequence must be chosen again: on a replace, when it is gone or left the roots, or, without
// one, when the change creates or moves a root sequence. It reads only what the change touched.
bool picks_again(const Document& document, const DocumentChange& change, const std::string& current) {
    if (change.replaced) return true;
    for (const auto& touched : change.changes) {
        if (current.empty()) {
            if ((touched.created || touched.moved) && root_sequence(document, touched.id)) return true;
        } else if (touched.id == current && (touched.removed || touched.moved) && !root_sequence(document, current)) {
            return true;
        }
    }
    return false;
}

bool touches(const DocumentChange& change, const std::string& object) {
    if (object.empty()) return false;
    for (const auto& touched : change.changes)
        if (touched.id == object) return true;
    return false;
}

template <typename Value>
const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

// The sequence's range, or nothing without a sequence. A sequence without a valid start and duration plays the
// fallback frames from frame 1, and one without both rate parts plays at the fallback rate.
std::optional<SequenceRange> sequence_range(const Document& document, const std::string& sequence) {
    if (sequence.empty() || !document.contains(sequence)) return std::nullopt;
    SequenceRange range;
    const auto* numerator = stored<std::int64_t>(document, sequence, frame_rate_numerator_property);
    const auto* denominator = stored<std::int64_t>(document, sequence, frame_rate_denominator_property);
    range.rate = numerator && denominator ? FrameRate{*numerator, *denominator} : fallback_rate;
    const auto* start = stored<Time>(document, sequence, start_property);
    const auto* duration = stored<Time>(document, sequence, duration_property);
    const bool valid = start && duration && duration->flicks > 0 && within_time_limit(*start) &&
        within_time_limit(*duration) && within_time_limit(*start + *duration);
    range.start = valid ? *start : first_frame_time();
    range.duration = valid ? *duration : *frame_time(fallback_frames, fallback_rate);
    if (!valid) range.rate = fallback_rate;
    return range;
}

ActionStatus disabled(std::string reason) {
    ActionStatus status;
    status.enabled = false;
    status.disabled_reason = std::move(reason);
    return status;
}

double steady_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}

struct TimelineModule::Impl final : TimelineViewHost {
    struct Command {
        std::function<void()> invoke;
        std::function<ActionStatus()> status;
    };

    TimelineOptions options;
    ModuleContext* context = nullptr;
    // The registry attach added the types to, and the view it added the provider to.
    ObjectTypes* types = nullptr;
    EvaluatedView* view = nullptr;
    // The module's own view when the host lends none.
    std::unique_ptr<EvaluatedView> fallback;
    std::shared_ptr<AnimationIndex> index;
    std::string provider;
    std::vector<std::string> operators, actions;
    std::size_t subscription = 0;
    RefusalQueue refusals;
    Selection selection;
    Transport transport;
    // The transport and key actions by ID, which the view's keys and buttons run too.
    std::map<std::string, Command, std::less<>> commands;
    std::unique_ptr<TimelineView> pane;
    // The menu's actions, run in the next tick.
    std::vector<std::function<void()>> menu_runs;
    bool published = false, focused = false, view_registered = false;
    const std::string none;

    std::string text(std::string_view english) const {
        const auto* translate = context ? context->translate : nullptr;
        return translate && *translate ? (*translate)(english) : std::string(english);
    }

    double now() const { return options.clock ? options.clock() : steady_seconds(); }

    void publish() {
        if (!context || !context->keys) return;
        auto& keys = *context->keys;
        keys.set(timeline_playing_key, transport.playing());
        keys.set(timeline_loop_key, transport.loop());
        keys.set(timeline_focus_key, focused);
        keys.set(timeline_has_sequence_key, !index->sequence().empty());
        published = true;
    }

    // The one place the module sets the view's time: to the playhead, when the two differ.
    void show() {
        if (view->time() != transport.playhead()) view->set_time(transport.playhead());
    }

    // Follows the current sequence's range after a change; a new current sequence pauses first. The one playhead
    // stays where it is when the new range holds it, and the view shows it.
    void follow(bool pause) {
        if (pause) transport.pause();
        transport.set_range(sequence_range(context->document, index->sequence()));
        show();
        publish();
    }

    // A replaced document starts paused at its first sequence's start, or at frame 1 without a sequence.
    void restart() {
        const bool loop = transport.loop();
        transport = Transport(first_frame_time());
        transport.set_loop(loop);
        transport.set_range(sequence_range(context->document, index->sequence()));
        transport.stop();
        show();
        publish();
    }

    // The run of a commit operator, before it builds its change. An edit never pauses, as in Blender: while playing
    // the playhead plays on and the run keys its own time, which a recording drag takes from the view at each move.
    // Paused, the frame shown is the frame keyed, as far as the range lets the playhead go. The change keys the run's
    // own time either way. Without a sequence there is no playhead to move, so the run changes neither it nor the view.
    void seek_for_edit(Time time) {
        if (transport.playing() || !transport.range()) return;
        if (transport.playhead() != time) transport.seek(time, false);
        show();
    }

    ActionStatus transport_status(bool needs_exact_rate) const {
        if (index->sequence().empty() || !transport.range()) return disabled(text(no_sequence_reason));
        if (needs_exact_rate && !exact(transport.range()->rate)) return disabled(text(inexact_rate_reason));
        return {};
    }

    // Whether the selection holds an object to key, read as the selection is now.
    bool keyable_selection() const {
        const auto& document = context->document;
        for (const auto& id : context->selection.objects())
            if (document.contains(id) && (!context->types || context->types->spatial(document.type(id)))) return true;
        return false;
    }

    void key_selection(const char* property) {
        auto& operators = context->operators;
        const auto time = transport.playhead();
        const auto result = run_guarded(operators, [&] {
            return operators.run(key_property_operator, {{"property", std::string(property)}, {"time", time}});
        }, context->translate);
        if (result) refusals.applied();
        else refusals.push(result);
    }

    void seek_key(bool forward) {
        const auto found = adjacent_key_time(context->document, index->sequence(), transport.playhead(), forward);
        if (found) transport.seek(*found, false);
        show();
    }

    void add_actions(ActionRegistry* registry) {
        const auto category = text("Timeline");
        const auto add = [&](const char* id, const char* title, const char* shortcut, int order,
                std::function<void()> invoke, std::function<ActionStatus()> status) {
            commands[id] = {invoke, status};
            if (!registry) return;
            registry->add({id, text(title), category, shortcut, "", {{"palette", 4, order}}}, std::move(invoke),
                std::move(status));
            actions.push_back(id);
        };
        const auto moved = [this](bool (Transport::*move)()) {
            return [this, move] {
                (transport.*move)();
                show();
            };
        };
        add(play_pause_action, "Play/Pause", "Space", 0, [this] {
            if (transport.playing()) transport.pause();
            else transport.play(now());
            show();
            publish();
        }, [this] { return transport.playing() ? ActionStatus() : transport_status(true); });
        add(stop_action, "Stop", "", 1, [this] {
            transport.stop();
            show();
            publish();
        }, [this] { return transport_status(false); });
        add(loop_action, "Loop Playback", "", 2, [this] {
            transport.set_loop(!transport.loop());
            publish();
        }, [this] {
            auto status = transport_status(false);
            status.checked = transport.loop();
            return status;
        });
        add(next_frame_action, "Next Frame", "Right", 3, [this] {
            transport.step(1);
            show();
        }, [this] { return transport_status(true); });
        add(previous_frame_action, "Previous Frame", "Left", 4, [this] {
            transport.step(-1);
            show();
        }, [this] { return transport_status(true); });
        add(first_frame_action, "First Frame", "Home", 5, moved(&Transport::first),
            [this] { return transport_status(true); });
        add(last_frame_action, "Last Frame", "End", 6, moved(&Transport::last),
            [this] { return transport_status(true); });
        // Finding a key reads the sequence's clips and keys, so it runs only when the action does. A key time needs no
        // frame grid, so the key steps work at any rate.
        add(next_key_action, "Next Key", "Up", 7, [this] { seek_key(true); },
            [this] { return transport_status(false); });
        add(previous_key_action, "Previous Key", "Down", 8, [this] { seek_key(false); },
            [this] { return transport_status(false); });
        const auto keyable = [this] {
            return keyable_selection() ? ActionStatus() : disabled(text(select_object_reason));
        };
        add(key_transform_action, "Key Transform", "I", 9, [this] { key_selection(object_transform_property); },
            keyable);
        add(key_color_action, "Key Color", "", 10, [this] { key_selection(object_color_property); }, keyable);
        if (registry) add_menu_actions(*registry, category);
    }

    void add_menu_actions(ActionRegistry& registry, const std::string& category) {
        const auto add = [&](const char* id, const char* title, int group, int order, ActionRegistry::Handler invoke,
                ActionRegistry::Availability status) {
            registry.add_contextual({id, text(title), category, "", "", {{timeline_context_surface, group, order}}},
                std::move(invoke), std::move(status));
            actions.push_back(id);
        };
        const std::pair<const char*, const char*> interpolations[] = {{"constant", "Constant Interpolation"},
            {"linear", "Linear Interpolation"}, {"bezier", "Bezier Interpolation"}};
        const char* ids[] = {constant_interpolation_action, linear_interpolation_action, bezier_interpolation_action};
        for (int i = 0; i < 3; ++i) {
            const std::string name = interpolations[i].first;
            add(ids[i], interpolations[i].second, 0, i, [this, name](const ActionContext& run) {
                menu_runs.push_back([this, name, run] { set_interpolation(name, run); });
            }, [this, name](const ActionContext& run) {
                const auto polled = context->operators.poll(set_key_interpolation_operator,
                    {{"interpolation", name}}, run);
                auto status = polled ? ActionStatus() : disabled(polled.reason);
                status.checked = shared_interpolation(run) == name;
                return status;
            });
        }
        add(insert_key_here_action, "Insert Key Here", 2, 0, [this](const ActionContext& run) {
            const auto* target = menu_target(run);
            if (!target) return;
            menu_runs.push_back([this, target = *target] { insert_keys(target); });
        }, [this](const ActionContext& run) {
            const auto* target = menu_target(run);
            if (!target) return disabled(text(no_row_reason));
            for (const auto& params : key_runs(*target)) {
                const auto polled = context->operators.poll(key_property_operator, params);
                if (!polled) return disabled(polled.reason);
            }
            return ActionStatus();
        });
    }

    // The interpolation every key a run with the context acts on has, as key.set_interpolation chooses them: the
    // context item alone while the selection does not hold it, else the selected keys. Empty when they differ or there
    // is none.
    std::string shared_interpolation(const ActionContext& run) const {
        const auto& document = context->document;
        const auto of = [&](const std::string& key) -> std::string {
            const auto* value = document.get(key, interpolation_property);
            const auto* name = value ? std::get_if<std::string>(value) : nullptr;
            const auto interpolation = name ? parse_interpolation(*name).value_or(Interpolation::Linear) :
                Interpolation::Linear;
            return interpolation == Interpolation::Constant ? "constant" :
                interpolation == Interpolation::Bezier ? "bezier" : "linear";
        };
        const auto is_key = [&](const std::string& id) {
            return document.contains(id) && document.type(id) == key_type;
        };
        if (!run.item.empty() && !selection.contains(run.item)) return is_key(run.item) ? of(run.item) : std::string();
        std::string shared;
        for (const auto& id : selection.objects()) {
            if (!is_key(id)) continue;
            const auto name = of(id);
            if (shared.empty()) shared = name;
            else if (shared != name) return {};
        }
        return shared;
    }

    // The target of the last menu request, when the run comes from that menu and its row animates something.
    const TimelineMenuTarget* menu_target(const ActionContext& run) const {
        const auto* target = pane ? pane->menu_target() : nullptr;
        return target && target->context == run && !target->components.empty() ? target : nullptr;
    }

    static std::vector<OperatorParams> key_runs(const TimelineMenuTarget& target) {
        std::vector<OperatorParams> runs;
        for (const auto& component : target.components) {
            OperatorParams params{{"object", component.object}, {"property", component.property},
                {"time", target.time}};
            if (!component.component.empty()) params["component"] = component.component;
            runs.push_back(std::move(params));
        }
        return runs;
    }

    void set_interpolation(const std::string& name, const ActionContext& run) {
        auto& operators = context->operators;
        report(run_guarded(operators, [&] {
            return operators.run(set_key_interpolation_operator, {{"interpolation", name}}, run);
        }, context->translate));
    }

    // Every run is polled before the first one, so the step never holds part of the keys; the keys the runs create are
    // then selected.
    void insert_keys(const TimelineMenuTarget& target) {
        auto& operators = context->operators;
        const auto runs = key_runs(target);
        for (const auto& params : runs) {
            auto polled = operators.poll(key_property_operator, params);
            if (!polled) return report(std::move(polled));
        }
        std::vector<std::string> created;
        OperatorResult last;
        {
            std::optional<OperatorGroup> group;
            if (runs.size() > 1) group.emplace(operators, text("Insert Key Here"));
            for (const auto& params : runs) {
                last = run_guarded(operators, [&] { return operators.run(key_property_operator, params); },
                    context->translate);
                if (!last) break;
                for (const auto& id : last.created)
                    if (context->document.contains(id) && context->document.type(id) == key_type) created.push_back(id);
            }
        }
        if (!created.empty()) selection.replace(std::move(created));
        report(std::move(last));
    }

    const std::string& current_sequence() const override { return index ? index->sequence() : none; }

    void choose_sequence(const std::string& sequence) override {
        if (!context || sequence == index->sequence() || !root_sequence(context->document, sequence)) return;
        index->set_sequence(sequence);
        selection.clear();
        follow(true);
    }

    const Transport& playback() const override { return transport; }

    void seek(Time time, bool snap) override {
        transport.seek(time, snap);
        show();
    }

    bool run_action(std::string_view id) override {
        const auto found = commands.find(id);
        if (found == commands.end() || !found->second.status().enabled) return false;
        found->second.invoke();
        return true;
    }

    ActionStatus action_status(std::string_view id) const override {
        const auto found = commands.find(id);
        return found == commands.end() ? disabled(std::string()) : found->second.status();
    }

    Selection& timeline_selection() override { return selection; }

    void report(OperatorResult result) override {
        if (result) refusals.applied();
        else refusals.push(std::move(result));
    }

    void set_focused(bool now) override {
        if (focused == now) return;
        focused = now;
        if (context && context->keys) context->keys->set(timeline_focus_key, focused);
    }

    void add_view(ModuleContext& host) {
        pane = std::make_unique<TimelineView>(host, *this);
        ViewPaneDescriptor descriptor;
        descriptor.id = timeline_view;
        descriptor.title = text("Timeline");
        descriptor.default_area = ViewArea::Panel;
        descriptor.on_layout = [this](const Rect& bounds) {
            if (pane) pane->place(bounds);
        };
        descriptor.on_visibility_changed = [this](bool visible) {
            if (!visible && pane) pane->hide();
        };
        descriptor.on_focus = [this] { return pane && pane->focus(); };
        host.views.register_view(std::move(descriptor));
        view_registered = true;
    }

    void remove_view(ModuleContext& host) {
        // Every pending draft commits as a blur would, while the operators are still registered: the focused one, the
        // ones a blur or Enter queued and the ones a hide held.
        if (pane) pane->commit_draft();
        // A registration that threw leaves another owner's view of that ID alone.
        if (std::exchange(view_registered, false)) {
            host.views.unregister_view(timeline_view);
            host.layout.remove_container(timeline_view);
        }
        pane.reset();
    }
};

TimelineModule::TimelineModule(TimelineOptions options) : impl_(std::make_unique<Impl>()) {
    impl_->options = std::move(options);
}

TimelineModule::~TimelineModule() = default;

std::string_view TimelineModule::id() const { return timeline_module_id; }

void TimelineModule::attach(ModuleContext& context) {
    auto& impl = *impl_;
    if (impl.context) throw std::logic_error("Module is already attached: timeline");
    // Without a registry the scene's operators and Properties would take the timeline's objects for scene objects.
    if (!context.types) throw std::invalid_argument("The timeline needs a type registry");
    if (context.evaluated && &context.evaluated->document() != &context.document)
        throw std::logic_error("The evaluated view reads another document");
    const auto text = [&context](std::string_view english) {
        return context.translate && *context.translate ? (*context.translate)(english) : std::string(english);
    };
    std::size_t added_types = 0;
    try {
        for (const auto& entry : timeline_types) {
            context.types->add(entry.type, {text(entry.label), entry.shown, false});
            ++added_types;
        }
        // The index subscribes before the module's listener, so a pick of another sequence follows the index's own
        // update of the change, and the listener never reads the index.
        impl.index = std::make_shared<AnimationIndex>(context.document, first_sequence(context.document));
        auto provider = animation_provider(impl.index);
        provider.commit_operator = [](std::string_view property) {
            if (property == object_transform_property) return std::string(animated_transform_operator);
            if (property == object_color_property) return std::string(animated_color_operator);
            return std::string();
        };
        provider.key_operator = key_property_operator;
        impl.provider = provider.id;
        auto* view = context.evaluated;
        if (!view) {
            impl.fallback = std::make_unique<EvaluatedView>(context.document);
            view = impl.fallback.get();
        }
        view->add_provider(std::move(provider));
        impl.view = view;
        impl.operators = add_timeline_operators(context, impl.index, impl.selection,
            [&impl](Time time) { impl.seek_for_edit(time); });
        // The actions and keys read the context through the module from here on.
        impl.context = &context;
        impl.add_actions(context.actions);
        impl.subscription = context.document.subscribe([&impl, &document = context.document](
                const DocumentChange& change) {
            const auto current = impl.index->sequence();
            if (picks_again(document, change, current)) impl.index->set_sequence(first_sequence(document));
            if (change.replaced) {
                impl.selection.clear();
                impl.menu_runs.clear();
            } else {
                impl.selection.prune(document, change);
            }
            if (!change.replaced && !impl.index->sequence().empty() && impl.index->sequence() != current)
                impl.selection.clear();
            if (change.replaced) impl.restart();
            else if (impl.index->sequence() != current) impl.follow(true);
            else if (touches(change, current)) impl.follow(false);
            if (impl.pane) impl.pane->document_changed(document, change);
        });
        if (context.content) impl.add_view(context);
    } catch (...) {
        impl.remove_view(context);
        if (impl.subscription) context.document.unsubscribe(impl.subscription);
        impl.subscription = 0;
        impl.commands.clear();
        if (context.actions)
            for (const auto& id : impl.actions) context.actions->remove(id);
        impl.actions.clear();
        impl.context = nullptr;
        for (const auto& id : impl.operators) context.operators.remove(id);
        impl.operators.clear();
        if (impl.view) impl.view->remove_provider(impl.provider);
        impl.view = nullptr;
        impl.fallback.reset();
        impl.index.reset();
        for (std::size_t i = 0; i < added_types; ++i) context.types->remove(timeline_types[i].type);
        throw;
    }
    impl.types = context.types;
    impl.transport = Transport(first_frame_time());
    impl.transport.set_range(sequence_range(context.document, impl.index->sequence()));
    impl.show();
    impl.publish();
}

void TimelineModule::detach(ModuleContext& context) {
    auto& impl = *impl_;
    if (!impl.context) return;
    impl.remove_view(context);
    context.document.unsubscribe(impl.subscription);
    impl.subscription = 0;
    impl.commands.clear();
    impl.focused = false;
    if (context.actions)
        for (const auto& id : impl.actions) context.actions->remove(id);
    impl.actions.clear();
    if (context.keys && impl.published)
        for (const auto* key : published_keys) context.keys->remove(key);
    impl.published = false;
    for (const auto& id : impl.operators) context.operators.remove(id);
    impl.operators.clear();
    impl.view->remove_provider(impl.provider);
    impl.view = nullptr;
    impl.fallback.reset();
    impl.index.reset();
    if (impl.types)
        for (const auto& entry : timeline_types) impl.types->remove(entry.type);
    impl.types = nullptr;
    impl.refusals.clear();
    impl.menu_runs.clear();
    impl.selection.clear();
    impl.transport = Transport(first_frame_time());
    impl.context = nullptr;
}

bool TimelineModule::tick(ModuleContext&) {
    auto& impl = *impl_;
    if (!impl.context) return false;
    // A run that replaces the document drops the runs queued after it.
    const bool ran = !impl.menu_runs.empty();
    while (!impl.menu_runs.empty()) {
        auto run = std::move(impl.menu_runs.front());
        impl.menu_runs.erase(impl.menu_runs.begin());
        run();
    }
    // The pane's input applies before the clock advances, so a pause typed or clicked while a frame showed stops on
    // that frame, as Play/Pause run between frames does.
    if (impl.pane) impl.pane->apply_input();
    if (impl.transport.playing()) {
        const auto before = impl.transport.playhead();
        impl.transport.advance(impl.now());
        // One time per frame shown: a display faster than the sequence's rate leaves the view alone between frames.
        if (impl.transport.playhead() != before) impl.show();
    }
    const bool shown_changed = impl.pane && impl.pane->tick();
    impl.publish();
    return impl.refusals.take_pushed() || impl.transport.playing() || shown_changed || ran;
}

const std::string& TimelineModule::sequence() const {
    return impl_->index ? impl_->index->sequence() : impl_->none;
}

Selection& TimelineModule::selection() { return impl_->selection; }

const Selection& TimelineModule::selection() const { return impl_->selection; }

const Transport& TimelineModule::transport() const { return impl_->transport; }

bool TimelineModule::seek(Time time, bool snap) {
    if (!impl_->context) return false;
    const bool moved = impl_->transport.seek(time, snap);
    impl_->show();
    impl_->publish();
    return moved;
}

bool TimelineModule::set_playing(bool playing) {
    if (!impl_->context) return false;
    if (playing) impl_->transport.play(impl_->now());
    else impl_->transport.pause();
    impl_->show();
    impl_->publish();
    return impl_->transport.playing() == playing;
}

void TimelineModule::set_loop(bool loop) {
    if (!impl_->context) return;
    impl_->transport.set_loop(loop);
    impl_->publish();
}

std::optional<OperatorResult> TimelineModule::take_refusal() { return impl_->refusals.take(); }

std::string TimelineModule::commit_draft() { return impl_->pane ? impl_->pane->commit_draft() : std::string(); }

std::optional<TimelineMenuRequest> TimelineModule::take_menu_request() {
    return impl_->pane ? impl_->pane->take_menu_request() : std::nullopt;
}

void TimelineModule::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    if (impl_->pane) impl_->pane->describe_accessibility(frame, framebuffer_scale);
}

bool TimelineModule::handle_accessibility(const AccessibilityRequest& request) {
    return impl_->pane && impl_->pane->handle_accessibility(request);
}

Canvas* TimelineModule::canvas() { return impl_->pane ? impl_->pane->canvas() : nullptr; }

Canvas* TimelineModule::ruler() { return impl_->pane ? impl_->pane->ruler() : nullptr; }

}
