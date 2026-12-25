#pragma once

#include "timeline_view.hpp"

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline.hpp>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual::timeline_view_detail {

inline constexpr auto pane_id = "timeline";

inline constexpr auto first_frame_glyph = "$(skip_previous)";
inline constexpr auto previous_frame_glyph = "$(chevron_left)";
inline constexpr auto play_glyph = "$(play_arrow)";
inline constexpr auto pause_glyph = "$(pause)";
inline constexpr auto next_frame_glyph = "$(chevron_right)";
inline constexpr auto last_frame_glyph = "$(skip_next)";
inline constexpr auto loop_glyph = "$(repeat)";
inline constexpr auto expanded_glyph = "$(expand_more)";
inline constexpr auto collapsed_glyph = "$(chevron_right)";
inline constexpr auto muted_glyph = "$(visibility_off)";
inline constexpr auto unmuted_glyph = "$(visibility)";
inline constexpr auto add_glyph = "$(add)";
inline constexpr auto edit_glyph = "$(edit)";
inline constexpr auto delete_glyph = "$(delete)";

inline constexpr auto focus_layer = "focus";
inline constexpr auto marquee_layer = "marquee";
inline constexpr auto drag_layer = "drag";
inline constexpr int drag_order = 4, focus_order = 5, marquee_order = 6;
inline constexpr auto drag_prefix = "drag/";
// A bound beyond any delta between times within time_limit, for a drag that nothing stops.
inline constexpr Time unbounded{4 * time_limit};
inline constexpr float focus_inset = 2;   // density-independent units
inline constexpr FrameRate fallback_rate{24, 1};

// key_fields lists the key's time, value and interpolation before the optional Bezier handles.
inline constexpr std::size_t key_parameters = 3;
inline constexpr const char* handle_labels[] = {message("In time"), message("In value"), message("Out time"),
    message("Out value")};

inline std::string escaped(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c; break;
        }
    }
    return out;
}

inline std::string icon_button(const char* id, const char* command, const std::string& label, const char* icon) {
    return std::string("<button id=\"") + id + "\" class=\"timeline-button has-icon\" data-command=\"" + command +
        "\" title=\"" + escaped(label) + "\" aria-label=\"" + escaped(label) + "\">" + glyph_markup(icon) + "</button>";
}

inline std::string text_button(const char* id, const char* command, const std::string& label) {
    return std::string("<button id=\"") + id + "\" class=\"timeline-text-button\" data-command=\"" + command + "\">" +
        escaped(label) + "</button>";
}

inline void set_px(Rml::Element& element, Rml::PropertyId id, float px) {
    const auto* current = element.GetLocalProperty(id);
    if (current && current->unit == Rml::Unit::PX && current->Get<float>() == px) return;
    element.SetProperty(id, Rml::Property(px, Rml::Unit::PX));
}

// The callers track what they showed, so this sets the inline display without reading it back.
inline void set_shown(Rml::Element& element, bool shown) {
    if (shown) element.RemoveProperty(Rml::PropertyId::Display);
    else element.SetProperty("display", "none");
}

// Fills a translated pattern's field, such as {label}.
inline std::string filled(std::string pattern, std::string_view field, std::string_view value) {
    const auto at = pattern.find(field);
    if (at != std::string::npos) pattern.replace(at, field.size(), value);
    return pattern;
}

inline std::string with_label(std::string pattern, std::string_view label) {
    return filled(std::move(pattern), "{label}", label);
}

template <typename Value>
inline const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

inline std::string_view object_label(const Document& document, std::string_view id) {
    const auto* name = stored<std::string>(document, id, object_name_property);
    return name && !name->empty() ? std::string_view(*name) : id;
}

// The rate the scene draws frames at: the range's, or 24 fps when its parts are not both positive.
inline FrameRate view_rate(const Transport& transport) {
    const auto& range = transport.range();
    return range && range->rate.numerator > 0 && range->rate.denominator > 0 ? range->rate : fallback_rate;
}

inline bool has_exact_rate(const Transport& transport) {
    return transport.range() && exact(transport.range()->rate);
}

inline bool same_view(const CanvasView& a, const CanvasView& b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.scale_x == b.scale_x && a.scale_y == b.scale_y;
}

inline bool moves_focus(CanvasKey key) {
    switch (key) {
    case CanvasKey::Left: case CanvasKey::Right: case CanvasKey::Up: case CanvasKey::Down: case CanvasKey::Home:
    case CanvasKey::End: return true;
    default: return false;
    }
}

inline const char* transport_key_action(CanvasKey key) {
    switch (key) {
    case CanvasKey::Space: return play_pause_action;
    case CanvasKey::Left: return previous_frame_action;
    case CanvasKey::Right: return next_frame_action;
    case CanvasKey::Home: return first_frame_action;
    case CanvasKey::End: return last_frame_action;
    case CanvasKey::Up: return next_key_action;
    case CanvasKey::Down: return previous_key_action;
    default: return nullptr;
    }
}

inline const char* command_action(std::string_view command) {
    if (command == "first") return first_frame_action;
    if (command == "previous") return previous_frame_action;
    if (command == "play") return play_pause_action;
    if (command == "next") return next_frame_action;
    if (command == "last") return last_frame_action;
    if (command == "loop") return loop_action;
    return nullptr;
}

inline std::string frame_readout(const Transport& transport) {
    const auto rate = view_rate(transport);
    char buffer[64];
    if (exact(rate)) {
        const auto frame = frame_floor(transport.playhead(), rate);
        std::snprintf(buffer, sizeof buffer, "%lld", static_cast<long long>(frame ? *frame : 0));
    } else {
        std::snprintf(buffer, sizeof buffer, "%.3f", frame_at(transport.playhead(), rate));
    }
    return buffer;
}

// Whether the event belongs to a press that a replace interrupted; a Down starts a fresh press.
inline bool stale_press(const CanvasEvent& event, bool& stale) {
    if (event.type == CanvasEventType::Down) stale = false;
    return stale && (event.type == CanvasEventType::Drag || event.type == CanvasEventType::Up ||
        event.type == CanvasEventType::Click);
}

inline bool timeline_item_type(std::string_view type) {
    return type == track_type || type == clip_type || type == key_type;
}

// A clip's window in sequence time and its offset, or nothing for a clip the scene does not draw.
struct ClipSpan {
    Time start, end, offset;
};

inline std::optional<ClipSpan> clip_span(const Document& document, std::string_view clip) {
    if (clip.empty() || !document.contains(clip)) return std::nullopt;
    const auto* start = stored<Time>(document, clip, start_property);
    const auto* duration = stored<Time>(document, clip, duration_property);
    if (!start || !duration || duration->flicks <= 0 || !within_time_limit(*start) || !within_time_limit(*duration))
        return std::nullopt;
    const auto* offset = stored<Time>(document, clip, offset_property);
    const ClipSpan span{*start, *start + *duration, offset ? *offset : Time{}};
    if (!within_time_limit(span.end) || !within_time_limit(span.offset)) return std::nullopt;
    return span;
}

inline std::string_view clip_of_key(const Document& document, std::string_view key) {
    if (!document.contains(key)) return {};
    const auto channel = document.parent(key);
    return channel.empty() ? std::string_view() : document.parent(channel);
}

// A key's sequence time, with its clip's window, or nothing for a key the scene does not draw where it lies.
inline std::optional<std::pair<Time, ClipSpan>> key_place(const Document& document, std::string_view key) {
    const auto span = clip_span(document, clip_of_key(document, key));
    const auto* time = span ? stored<Time>(document, key, time_property) : nullptr;
    if (!time || !within_time_limit(*time)) return std::nullopt;
    return std::make_pair(span->start + *time - span->offset, *span);
}

// The components that an object or property row animates: those of its track's channels that target the row's object,
// and for a property row that animate its property, each once, in the order their first channel comes.
inline std::vector<TimelineMenuTarget::Component> row_components(const Document& document, const TimelineRow& row,
        std::vector<std::string>& channels) {
    std::vector<TimelineMenuTarget::Component> found;
    if (row.kind == TimelineRowKind::Track || !document.contains(row.track)) return found;
    for (const auto& clip : document.children(row.track)) {
        if (document.type(clip) != clip_type || !clip_span(document, clip)) continue;
        for (const auto& channel : document.children(clip)) {
            if (document.type(channel) != channel_type) continue;
            const auto* target = stored<Ref>(document, channel, target_property);
            const auto* property = stored<std::string>(document, channel, channel_property_property);
            if (!target || target->id != row.object || !property || property->empty() ||
                    (row.kind == TimelineRowKind::Property && *property != row.property))
                continue;
            channels.push_back(channel);
            const auto* component = stored<std::string>(document, channel, component_property);
            TimelineMenuTarget::Component entry{row.object, *property, component ? *component : std::string()};
            const auto same = [&](const TimelineMenuTarget::Component& other) {
                return other.property == entry.property && other.component == entry.component;
            };
            if (std::none_of(found.begin(), found.end(), same)) found.push_back(std::move(entry));
        }
    }
    return found;
}

inline Rml::ElementFormControl* form_control(Rml::Element* element) {
    return dynamic_cast<Rml::ElementFormControl*>(element);
}

// Shows a draft in a control, keeping a caret or a selected range where the text allows, and a selection of the whole
// text whole.
inline void show_draft(Rml::ElementFormControl& control, const std::string& draft) {
    const auto before = control.GetValue();
    if (before == draft) return;
    auto* input = dynamic_cast<Rml::ElementFormControlInput*>(&control);
    int start = 0, end = 0;
    if (input) input->GetSelection(&start, &end, nullptr);
    control.SetValue(draft);
    if (!input) return;
    const auto length = static_cast<int>(Rml::StringUtilities::LengthUTF8(before));
    const auto now = static_cast<int>(Rml::StringUtilities::LengthUTF8(draft));
    if (length > 0 && start == 0 && end == length) input->SetSelectionRange(0, now);
    else input->SetSelectionRange(std::min(start, now), std::min(end, now));
}

} // namespace rmlui_visual::timeline_view_detail
