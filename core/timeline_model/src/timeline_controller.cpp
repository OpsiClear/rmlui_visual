#include <rmlui_visual/timeline_model.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/animation_edits.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/scene_model.hpp>

#include "timeline_operators.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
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

constexpr TypeEntry timeline_types[] = {{sequence_type, message("Sequence"), true},
    {track_type, message("Track"), false}, {clip_type, message("Clip"), false},
    {channel_type, message("Channel"), false}, {key_type, message("Key"), false}};

constexpr const char* published_keys[] = {timeline_playing_key, timeline_loop_key, timeline_focus_key,
    timeline_has_sequence_key};

constexpr auto no_sequence_reason = message("Add a sequence first.");
constexpr auto inexact_rate_reason = message("A frame rate must give whole flicks per frame.");
constexpr auto select_object_reason = message("Select an object to key.");
constexpr std::int64_t fallback_first_frame = 1, fallback_frames = 250;
constexpr FrameRate fallback_rate{24, 1};

Time first_frame_time() {
    return *frame_time(fallback_first_frame, fallback_rate);
}

std::string first_sequence(const Document& document) {
    for (const auto& root : document.roots())
        if (document.type(root) == sequence_type) return root;
    return {};
}

bool root_sequence(const Document& document, const std::string& id) {
    return document.contains(id) && document.type(id) == sequence_type && document.parent(id).empty();
}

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

} // namespace

TimelineController::~TimelineController() { detach(); }

std::string TimelineController::text(std::string_view english) const {
    return host_.translate && *host_.translate ? (*host_.translate)(english) : std::string(english);
}

double TimelineController::now() const { return host_.clock ? host_.clock() : steady_seconds(); }

void TimelineController::show() {
    if (view_->time() != transport_.playhead()) view_->set_time(transport_.playhead());
}

void TimelineController::follow(bool pause) {
    if (pause) transport_.pause();
    transport_.set_range(sequence_range(*host_.document, index_->sequence()));
    show();
    publish();
}

void TimelineController::restart() {
    const bool loop = transport_.loop();
    transport_ = Transport(first_frame_time());
    transport_.set_loop(loop);
    transport_.set_range(sequence_range(*host_.document, index_->sequence()));
    transport_.stop();
    show();
    publish();
}

void TimelineController::seek_for_edit(Time time) {
    if (transport_.playing() || !transport_.range()) return;
    if (transport_.playhead() != time) transport_.seek(time, false);
    show();
}

ActionStatus TimelineController::transport_status(bool needs_exact_rate) const {
    if (index_->sequence().empty() || !transport_.range()) return disabled(text(no_sequence_reason));
    if (needs_exact_rate && !transport_.exact_range()) return disabled(text(inexact_rate_reason));
    return {};
}

bool TimelineController::keyable_selection() const {
    const auto& document = *host_.document;
    for (const auto& id : host_.object_selection->objects())
        if (document.contains(id) && (!host_.types || host_.types->spatial(document.type(id)))) return true;
    return false;
}

void TimelineController::key_selection(const char* property) {
    auto& operators = *host_.operators;
    const auto time = transport_.playhead();
    const auto result = run_guarded(operators, [&] {
        return operators.run(key_property_operator, {{"property", std::string(property)}, {"time", time}});
    }, host_.translate);
    if (result) refusals_.applied();
    else refusals_.push(result);
}

void TimelineController::seek_key(bool forward) {
    const auto found = adjacent_key_time(*host_.document, index_->sequence(), transport_.playhead(), forward);
    if (found) transport_.seek(*found, false);
    show();
}

void TimelineController::add_actions() {
    const auto category = text(message("Timeline"));
    auto* registry = host_.actions;
    const auto add = [&](const char* id, const char* title, const char* shortcut, int order,
            std::function<void()> invoke, std::function<ActionStatus()> status) {
        commands_[id] = {invoke, status};
        if (!registry) return;
        registry->add({id, text(title), category, shortcut, "", {{"palette", 4, order}}}, std::move(invoke),
            std::move(status));
        actions_.push_back(id);
    };
    const auto moved = [this](bool (Transport::*move)()) {
        return [this, move] {
            (transport_.*move)();
            show();
        };
    };
    add(play_pause_action, message("Play/Pause"), "Space", 0, [this] {
        if (transport_.playing()) transport_.pause();
        else transport_.play(now());
        show();
        publish();
    }, [this] { return transport_.playing() ? ActionStatus() : transport_status(true); });
    add(stop_action, message("Stop"), "", 1, [this] {
        transport_.stop();
        show();
        publish();
    }, [this] { return transport_status(false); });
    add(loop_action, message("Loop Playback"), "", 2, [this] {
        transport_.set_loop(!transport_.loop());
        publish();
    }, [this] {
        auto status = transport_status(false);
        status.checked = transport_.loop();
        return status;
    });
    add(next_frame_action, message("Next Frame"), "Right", 3, [this] {
        transport_.step(1);
        show();
    }, [this] { return transport_status(true); });
    add(previous_frame_action, message("Previous Frame"), "Left", 4, [this] {
        transport_.step(-1);
        show();
    }, [this] { return transport_status(true); });
    add(first_frame_action, message("First Frame"), "Home", 5, moved(&Transport::first),
        [this] { return transport_status(true); });
    add(last_frame_action, message("Last Frame"), "End", 6, moved(&Transport::last),
        [this] { return transport_status(true); });
    add(next_key_action, message("Next Key"), "Up", 7, [this] { seek_key(true); },
        [this] { return transport_status(false); });
    add(previous_key_action, message("Previous Key"), "Down", 8, [this] { seek_key(false); },
        [this] { return transport_status(false); });
    const auto keyable = [this] {
        return keyable_selection() ? ActionStatus() : disabled(text(select_object_reason));
    };
    add(key_transform_action, message("Key Transform"), "I", 9, [this] { key_selection(object_transform_property); },
        keyable);
    add(key_color_action, message("Key Color"), "", 10, [this] { key_selection(object_color_property); }, keyable);
}

void TimelineController::attach(TimelineHost host) {
    if (attached_) throw std::logic_error("Module is already attached: timeline");
    if (!host.document || !host.operators || !host.object_selection)
        throw std::invalid_argument("TimelineController requires document, operators, and object_selection");
    if (!host.types) throw std::invalid_argument("The timeline needs a type registry");
    if (host.evaluated && &host.evaluated->document() != host.document)
        throw std::logic_error("The evaluated view reads another document");

    host_ = std::move(host);
    std::size_t added_types = 0;
    try {
        for (const auto& entry : timeline_types) {
            host_.types->add(entry.type, {text(entry.label), entry.shown, false});
            ++added_types;
        }
        registered_types_ = host_.types;
        // The index subscribes before the controller's listener, so a pick of another sequence follows the index's
        // own update of the change, and the listener never reads the index.
        index_ = std::make_shared<AnimationIndex>(*host_.document, first_sequence(*host_.document));
        auto provider = animation_provider(index_);
        provider.commit_operator = [](std::string_view property) {
            if (property == object_transform_property) return std::string(animated_transform_operator);
            if (property == object_color_property) return std::string(animated_color_operator);
            return std::string();
        };
        provider.key_operator = key_property_operator;
        provider_ = provider.id;
        auto* view = host_.evaluated;
        if (!view) {
            fallback_view_ = std::make_unique<EvaluatedView>(*host_.document);
            view = fallback_view_.get();
        }
        view->add_provider(std::move(provider));
        view_ = view;
        operators_ = add_timeline_operators(
            {*host_.document, *host_.operators, *host_.object_selection, host_.types, host_.translate},
            index_, selection_, [this](Time time) { seek_for_edit(time); });
        add_actions();
        subscription_ = host_.document->subscribe([this](const DocumentChange& change) {
            const auto& document = *host_.document;
            const auto current = index_->sequence();
            if (picks_again(document, change, current)) index_->set_sequence(first_sequence(document));
            if (change.replaced) selection_.clear();
            else selection_.prune(document, change);
            if (!change.replaced && !index_->sequence().empty() && index_->sequence() != current) selection_.clear();
            if (change.replaced) restart();
            else if (index_->sequence() != current) follow(true);
            else if (touches(change, current)) follow(false);
            if (host_.on_document_changed) host_.on_document_changed(document, change);
        });
    } catch (...) {
        if (subscription_) host_.document->unsubscribe(subscription_);
        subscription_ = 0;
        commands_.clear();
        if (host_.actions)
            for (const auto& id : actions_) host_.actions->remove(id);
        actions_.clear();
        for (const auto& id : operators_) host_.operators->remove(id);
        operators_.clear();
        if (view_) view_->remove_provider(provider_);
        view_ = nullptr;
        fallback_view_.reset();
        index_.reset();
        for (std::size_t i = 0; i < added_types; ++i) host_.types->remove(timeline_types[i].type);
        registered_types_ = nullptr;
        host_ = {};
        throw;
    }
    transport_ = Transport(first_frame_time());
    transport_.set_range(sequence_range(*host_.document, index_->sequence()));
    show();
    publish();
    attached_ = true;
}

void TimelineController::detach() {
    if (!attached_) return;
    host_.document->unsubscribe(subscription_);
    subscription_ = 0;
    commands_.clear();
    focused_ = false;
    if (host_.actions)
        for (const auto& id : actions_) host_.actions->remove(id);
    actions_.clear();
    if (host_.keys && published_)
        for (const auto* key : published_keys) host_.keys->remove(key);
    published_ = false;
    for (const auto& id : operators_) host_.operators->remove(id);
    operators_.clear();
    view_->remove_provider(provider_);
    view_ = nullptr;
    fallback_view_.reset();
    index_.reset();
    if (registered_types_)
        for (const auto& entry : timeline_types) registered_types_->remove(entry.type);
    registered_types_ = nullptr;
    refusals_.clear();
    selection_.clear();
    transport_ = Transport(first_frame_time());
    host_ = {};
    attached_ = false;
}

void TimelineController::publish() {
    if (!host_.keys) return;
    auto& keys = *host_.keys;
    keys.set(timeline_playing_key, transport_.playing());
    keys.set(timeline_loop_key, transport_.loop());
    keys.set(timeline_focus_key, focused_);
    keys.set(timeline_has_sequence_key, !index_->sequence().empty());
    published_ = true;
}

void TimelineController::advance() {
    if (!attached_ || !transport_.playing()) return;
    const auto before = transport_.playhead();
    transport_.advance(now());
    if (transport_.playhead() != before) show();
}

bool TimelineController::take_pushed_refusal() { return refusals_.take_pushed(); }

bool TimelineController::tick() {
    if (!attached_) return false;
    advance();
    publish();
    return refusals_.take_pushed() || transport_.playing();
}

const std::string& TimelineController::sequence() const { return index_ ? index_->sequence() : none_; }

void TimelineController::choose_sequence(const std::string& sequence) {
    if (!attached_ || sequence == index_->sequence() || !root_sequence(*host_.document, sequence)) return;
    index_->set_sequence(sequence);
    selection_.clear();
    follow(true);
}

bool TimelineController::seek(Time time, bool snap) {
    if (!attached_) return false;
    const bool moved = transport_.seek(time, snap);
    show();
    publish();
    return moved;
}

bool TimelineController::set_playing(bool playing) {
    if (!attached_) return false;
    if (playing) transport_.play(now());
    else transport_.pause();
    show();
    publish();
    return transport_.playing() == playing;
}

void TimelineController::set_loop(bool loop) {
    if (!attached_) return;
    transport_.set_loop(loop);
    publish();
}

void TimelineController::set_focused(bool focused) {
    if (focused_ == focused) return;
    focused_ = focused;
    if (attached_ && host_.keys) host_.keys->set(timeline_focus_key, focused_);
}

bool TimelineController::run_action(std::string_view id) {
    const auto found = commands_.find(id);
    if (found == commands_.end() || !found->second.status().enabled) return false;
    found->second.invoke();
    return true;
}

ActionStatus TimelineController::action_status(std::string_view id) const {
    const auto found = commands_.find(id);
    return found == commands_.end() ? disabled(std::string()) : found->second.status();
}

std::optional<OperatorResult> TimelineController::take_refusal() { return refusals_.take(); }

void TimelineController::report(OperatorResult result) {
    if (result) refusals_.applied();
    else refusals_.push(std::move(result));
}

} // namespace rmlui_visual
