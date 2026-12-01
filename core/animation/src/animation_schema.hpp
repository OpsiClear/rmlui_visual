#pragma once

#include <rmlui_visual/animation.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

namespace rmlui_visual {

// What a new sequence, or a clip in a sequence without a valid range, starts with: 240 frames at 24 fps from 0.
inline constexpr FrameRate default_rate{24, 1};
inline constexpr std::int64_t default_frames = 240;

// The property's value when it holds that type, else null.
template <typename Value>
const Value* typed(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

template <typename Value>
Value typed_or(const Document& document, std::string_view id, std::string_view property, Value fallback) {
    const auto* value = typed<Value>(document, id, property);
    return value ? *value : fallback;
}

// A clip's window as the index reads it: start <= t < end, at content time t - start + offset.
struct Window {
    Time start, end, offset;
};

inline bool valid(const Window& window) {
    const auto duration = window.end - window.start;
    return duration.flicks > 0 && within_time_limit(window.start) && within_time_limit(duration) &&
            within_time_limit(window.offset) && within_time_limit(window.end);
}

// The window of a clip the index reads, or nothing for one it leaves out.
inline std::optional<Window> clip_window(const Document& document, std::string_view id) {
    const auto* start = typed<Time>(document, id, start_property);
    const auto* duration = typed<Time>(document, id, duration_property);
    if (!start || !duration || !within_time_limit(*start) || !within_time_limit(*duration)) return {};
    const Window window{*start, *start + *duration, typed_or(document, id, offset_property, Time{})};
    if (!valid(window)) return {};
    return window;
}

}
