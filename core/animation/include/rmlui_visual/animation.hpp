#pragma once

#include <rmlui_visual/document.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr const char* sequence_type = "sequence";
inline constexpr const char* track_type = "track";
inline constexpr const char* clip_type = "clip";
inline constexpr const char* channel_type = "channel";
inline constexpr const char* key_type = "key";

inline constexpr const char* frame_rate_numerator_property = "frame_rate_numerator";
inline constexpr const char* frame_rate_denominator_property = "frame_rate_denominator";
inline constexpr const char* start_property = "start";
inline constexpr const char* duration_property = "duration";
inline constexpr const char* offset_property = "offset";
inline constexpr const char* kind_property = "kind";
inline constexpr const char* mute_property = "mute";
inline constexpr const char* target_property = "target";
inline constexpr const char* channel_property_property = "property";
inline constexpr const char* component_property = "component";
inline constexpr const char* time_property = "time";
inline constexpr const char* value_property = "value";
inline constexpr const char* interpolation_property = "interpolation";
inline constexpr const char* left_time_property = "left_time";
inline constexpr const char* right_time_property = "right_time";
inline constexpr const char* left_value_property = "left_value";
inline constexpr const char* right_value_property = "right_value";

inline constexpr const char* animation_track_kind = "animation";

// Frames per second as numerator / denominator, such as 24000 / 1001 for 23.976.
struct FrameRate {
    std::int64_t numerator = 24, denominator = 1;
};

// True when both parts are positive and one frame is a whole number of flicks, which holds for 24, 25, 30, 60 and
// their 1001 variants. Only an exact rate has frame times, so frames never drift from the flick grid.
bool exact(FrameRate rate);
// The time of a frame, exactly frame times the flicks of one frame, or nothing for an inexact rate or a time beyond
// time_limit. Frame 0 starts at time 0, and negative frames lie before it.
std::optional<Time> frame_time(std::int64_t frame, FrameRate rate);
// The fractional frame at a time, for any int64 time and any rate with positive parts; NaN for another rate. A time on
// a frame gives that frame exactly. The floor is the frame that holds the time, also before zero (one flick before
// zero is in frame -1), for frames within 2^53 of zero: where the nearest double would reach the next frame, the
// result is the largest double below it. Converting the result to an integer is the caller's risk: frame_floor is the
// integer query.
double frame_at(Time time, FrameRate rate);
// The frame that holds the time, floor(time * numerator / (denominator * flicks_per_second)) in exact integers, so
// one flick before zero is frame -1. It holds for any int64 time and for inexact rates too. Nothing for a rate whose
// parts are not both positive, or for a frame outside int64.
std::optional<std::int64_t> frame_floor(Time time, FrameRate rate);

// The components a value can animate: "" for a double; x, y, z for a Vec3; translation.x .. scale.z for a
// Transform; r, g, b, a for a DocumentColor. Empty for any other type.
std::vector<std::string> components(const DocumentValue& value);
// The component's number, or nothing when the address is not one of components(value).
std::optional<double> component_value(const DocumentValue& value, std::string_view component);
// False, leaving the value as it was, when the component does not fit the value's type. Other components never change.
bool set_component(DocumentValue& value, std::string_view component, double number);

}
