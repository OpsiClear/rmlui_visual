#pragma once

#include <rmlui_visual/actions.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/context_keys.hpp>
#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/object_types.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/refusal_queue.hpp>
#include <rmlui_visual/selection.hpp>
#include <rmlui_visual/translate.hpp>
#include <rmlui_visual/transport.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto timeline_module_id = "timeline";
inline constexpr auto key_property_operator = "animation.key_property";
inline constexpr auto animated_transform_operator = "animation.set_transform";
inline constexpr auto animated_color_operator = "animation.set_color";
inline constexpr auto add_sequence_operator = "sequence.add";
inline constexpr auto set_sequence_range_operator = "sequence.set_range";
inline constexpr auto set_sequence_rate_operator = "sequence.set_rate";
inline constexpr auto add_track_operator = "track.add";
inline constexpr auto set_track_mute_operator = "track.set_mute";
inline constexpr auto add_clip_operator = "clip.add";
inline constexpr auto set_clip_range_operator = "clip.set_range";
inline constexpr auto move_clips_operator = "clip.move";
inline constexpr auto split_clip_operator = "clip.split";
inline constexpr auto insert_key_operator = "key.insert";
inline constexpr auto set_key_time_operator = "key.set_time";
inline constexpr auto move_keys_operator = "key.move";
inline constexpr auto set_key_value_operator = "key.set_value";
inline constexpr auto set_key_interpolation_operator = "key.set_interpolation";
inline constexpr auto set_key_handles_operator = "key.set_handles";
inline constexpr auto delete_timeline_items_operator = "timeline.delete";
// The menu surface of the timeline's items, which the host opens as a menu bar menu.
inline constexpr auto timeline_context_surface = "timeline.context";
inline constexpr auto constant_interpolation_action = "timeline.interpolation.constant";
inline constexpr auto linear_interpolation_action = "timeline.interpolation.linear";
inline constexpr auto bezier_interpolation_action = "timeline.interpolation.bezier";
inline constexpr auto insert_key_here_action = "timeline.insert_key";
inline constexpr auto play_pause_action = "timeline.play_pause";
inline constexpr auto stop_action = "timeline.stop";
inline constexpr auto loop_action = "timeline.loop";
inline constexpr auto next_frame_action = "timeline.next_frame";
inline constexpr auto previous_frame_action = "timeline.previous_frame";
inline constexpr auto first_frame_action = "timeline.first_frame";
inline constexpr auto last_frame_action = "timeline.last_frame";
inline constexpr auto next_key_action = "timeline.next_key";
inline constexpr auto previous_key_action = "timeline.previous_key";
inline constexpr auto key_transform_action = "timeline.key_transform";
inline constexpr auto key_color_action = "timeline.key_color";
inline constexpr auto timeline_playing_key = "timeline.playing";
inline constexpr auto timeline_loop_key = "timeline.loop";
inline constexpr auto timeline_focus_key = "timeline.focus";
inline constexpr auto timeline_has_sequence_key = "timeline.hasSequence";

// A property row's label: "Transform" and "Color" through translate, else the property's name with its first letter in
// upper case.
std::string timeline_property_label(std::string_view property, const Translate* translate = nullptr);

// The key strip's fields for a key. Empty for an ID that is not a key, and for a key without a valid time or whose
// clip has no valid range.
std::vector<PropertyField> key_fields(const Document& document, std::string_view key,
    const Translate* translate = nullptr);
// What the key strip names a key by. Empty for an ID that is not a key or a key without a channel.
std::string key_caption(const Document& document, std::string_view key, const Translate* translate = nullptr);
// Commits one control of key_fields() to the key alone.
OperatorResult commit_key_field(OperatorRegistry& operators, const Document& document, std::string_view key,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr);
// Changes one Bezier handle property, keeping the other three as they are at the time of the commit.
OperatorResult commit_key_handle(OperatorRegistry& operators, const Document& document, std::string_view key,
    std::string_view property, const DocumentValue& value, const ActionContext& context = {});

struct TimelineHost {
    const Document* document = nullptr;
    OperatorRegistry* operators = nullptr;
    Selection* object_selection = nullptr;
    ObjectTypes* types = nullptr;
    EvaluatedView* evaluated = nullptr;
    ActionRegistry* actions = nullptr;
    ContextKeyService* keys = nullptr;
    const Translate* translate = nullptr;
    // Seconds on a monotonic clock, read only while playing. Empty: std::chrono::steady_clock.
    std::function<double()> clock = {};
    std::function<void(const Document&, const DocumentChange&)> on_document_changed = {};
};

// Headless controller owning the current sequence's AnimationIndex, EvaluatedView provider, Transport,
// timeline Selection, animation/timeline operators, and transport/key actions.
class TimelineController {
    struct Command {
        std::function<void()> invoke;
        std::function<ActionStatus()> status;
    };

    TimelineHost host_;
    ObjectTypes* registered_types_ = nullptr;
    EvaluatedView* view_ = nullptr;
    std::unique_ptr<EvaluatedView> fallback_view_;
    std::shared_ptr<AnimationIndex> index_;
    std::string provider_;
    std::vector<std::string> operators_, actions_;
    std::size_t subscription_ = 0;
    RefusalQueue refusals_;
    Selection selection_;
    Transport transport_;
    std::map<std::string, Command, std::less<>> commands_;
    bool attached_ = false, published_ = false, focused_ = false;
    const std::string none_;

    std::string text(std::string_view english) const;
    double now() const;
    void show();
    void follow(bool pause);
    void restart();
    void seek_for_edit(Time time);
    ActionStatus transport_status(bool needs_exact_rate) const;
    bool keyable_selection() const;
    void key_selection(const char* property);
    void seek_key(bool forward);
    void add_actions();

public:
    TimelineController() = default;
    ~TimelineController();
    TimelineController(const TimelineController&) = delete;
    TimelineController& operator=(const TimelineController&) = delete;

    void attach(TimelineHost host);
    void detach();
    bool attached() const { return attached_; }

    // Advances playback while playing (without calling publish or consuming pushed refusals).
    void advance();
    void publish();
    bool take_pushed_refusal();
    // Runs advance(), publish(), and returns take_pushed_refusal() || transport().playing().
    bool tick();

    const std::string& sequence() const;
    void choose_sequence(const std::string& sequence);
    const std::shared_ptr<AnimationIndex>& index() const { return index_; }
    Selection& selection() { return selection_; }
    const Selection& selection() const { return selection_; }
    const Transport& transport() const { return transport_; }
    bool seek(Time time, bool snap = true);
    bool set_playing(bool playing);
    void set_loop(bool loop);
    void set_focused(bool focused);
    bool focused() const { return focused_; }
    bool run_action(std::string_view id);
    ActionStatus action_status(std::string_view id) const;
    std::optional<OperatorResult> take_refusal();
    void report(OperatorResult result);
};

} // namespace rmlui_visual
