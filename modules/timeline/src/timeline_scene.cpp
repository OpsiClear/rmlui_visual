#include <rmlui_visual/timeline_scene.hpp>
#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/scene.hpp>

#include "timeline_preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr float clip_inset = 2;          // dp
constexpr float clip_radius = 2;         // dp
constexpr float label_size = 11;         // dp
constexpr float ruler_tick_spacing = 16; // dp
constexpr float ruler_label_width = 80;  // dp
constexpr float ruler_label_gap = 3;     // dp
constexpr float ruler_minor_top = 16;    // dp
constexpr float ruler_label_bottom = 16; // dp
constexpr FrameRate fallback_rate{24, 1};
// What a sequence without a valid range plays: frames 1 to 250 at 24 fps, what a new sequence covers.
constexpr std::int64_t fallback_first_frame = 1, fallback_frames = 250;

constexpr auto clip_color = "charts.blue";
constexpr auto muted_color = "disabledForeground";
constexpr auto key_color = "charts.yellow";
constexpr auto summary_color = "charts.orange";
constexpr auto selected_color = "list.activeSelectionBackground";
constexpr auto selected_stroke_color = "focusBorder";
constexpr auto label_color = "charts.foreground";
constexpr auto muted_label_color = "descriptionForeground";
constexpr auto selected_label_color = "list.activeSelectionForeground";
constexpr auto separator_color = "panel.border";
constexpr auto tick_color = "editorRuler.foreground";
constexpr auto ruler_label_color = "descriptionForeground";
constexpr auto playhead_color = "focusBorder";

template <typename Value>
const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

std::string name_of(const Document& document, const std::string& id) {
    const auto* name = document.contains(id) ? stored<std::string>(document, id, "name") : nullptr;
    return name && !name->empty() ? *name : id;
}

std::string translated(const Translate* translate, std::string_view english) {
    return translate && *translate ? (*translate)(english) : std::string(english);
}


// Fills every {frame} field of a translated pattern in one pass.
std::string with_frame(std::string_view pattern, std::string_view frame) {
    constexpr std::string_view field = "{frame}";
    std::string text;
    for (std::size_t at = 0; at < pattern.size();) {
        if (pattern.compare(at, field.size(), field) == 0) {
            text += frame;
            at += field.size();
        } else {
            text += pattern[at++];
        }
    }
    return text;
}

// A document ID as one part of a row or item ID: '%' becomes "%25" and '/' "%2F", so parts joined with '/' never
// run into each other.
std::string id_part(std::string_view id) {
    std::string out;
    out.reserve(id.size());
    for (const char c : id) {
        if (c == '%') out += "%25";
        else if (c == '/') out += "%2F";
        else out += c;
    }
    return out;
}

bool animation_track(const Document& document, const std::string& track) {
    const auto* kind = stored<std::string>(document, track, kind_property);
    return !kind || *kind == animation_track_kind;
}

// The clip's window in sequence time and its offset, or nothing for a clip the animation index leaves out.
struct ClipWindow {
    Time start, end, offset;
};

std::optional<ClipWindow> clip_window(const Document& document, const std::string& clip) {
    const auto* start = stored<Time>(document, clip, start_property);
    const auto* duration = stored<Time>(document, clip, duration_property);
    if (!start || !duration || duration->flicks <= 0) return std::nullopt;
    const auto* offset = stored<Time>(document, clip, offset_property);
    const ClipWindow window{*start, *start + *duration, offset ? *offset : Time{}};
    if (!within_time_limit(*start) || !within_time_limit(*duration) || !within_time_limit(window.end) ||
            !within_time_limit(window.offset))
        return std::nullopt;
    return window;
}

bool finite_or_absent(const Document& document, const std::string& key, std::string_view property) {
    const auto* value = document.get(key, property);
    if (!value) return true;
    const auto* number = std::get_if<double>(value);
    return !number || std::isfinite(*number);
}

// The key's content time, or nothing for a key the animation index leaves out.
std::optional<Time> key_time(const Document& document, const std::string& key) {
    const auto* time = stored<Time>(document, key, time_property);
    const auto* value = stored<double>(document, key, value_property);
    if (!time || !value || !within_time_limit(*time) || !std::isfinite(*value)) return std::nullopt;
    if (!finite_or_absent(document, key, left_value_property) || !finite_or_absent(document, key, right_value_property))
        return std::nullopt;
    return *time;
}

struct Channel {
    const std::string* target = nullptr;
    const std::string* property = nullptr;
};

std::optional<Channel> channel_of(const Document& document, const std::string& channel) {
    const auto* target = stored<Ref>(document, channel, target_property);
    const auto* property = stored<std::string>(document, channel, channel_property_property);
    if (!target || target->id.empty() || !property || property->empty()) return std::nullopt;
    return Channel{&target->id, property};
}

template <typename Visit>
void each_child(const Document& document, const std::string& parent, const char* type, Visit visit) {
    for (const auto& child : document.children(parent))
        if (document.type(child) == type) visit(child);
}

bool is_sequence(const Document& document, std::string_view sequence) {
    return !sequence.empty() && document.contains(sequence) && document.type(sequence) == sequence_type;
}

// The sequence's rate, or 24 fps without a valid one, and its range widened by its duration on each side.
struct SequenceSpan {
    FrameRate rate = fallback_rate;
    Time low, high;
};

SequenceSpan sequence_span(const Document& document, const std::string& sequence) {
    SequenceSpan span;
    const auto* numerator = stored<std::int64_t>(document, sequence, frame_rate_numerator_property);
    const auto* denominator = stored<std::int64_t>(document, sequence, frame_rate_denominator_property);
    if (numerator && denominator && *numerator > 0 && *denominator > 0) span.rate = {*numerator, *denominator};
    const auto* start = stored<Time>(document, sequence, start_property);
    const auto* duration = stored<Time>(document, sequence, duration_property);
    const bool valid = start && duration && duration->flicks > 0 && within_time_limit(*start) &&
        within_time_limit(*duration) && within_time_limit(*start + *duration);
    if (!valid) span.rate = fallback_rate;
    const Time from = valid ? *start : *frame_time(fallback_first_frame, fallback_rate);
    const Time length = valid ? *duration : *frame_time(fallback_frames, fallback_rate);
    span.low = from - length;
    span.high = from + length + length;
    return span;
}

// The smallest float survives the scales and float densities in double precision; snapping supplies the pixel.
double hairline_end(double at) {
    return std::max(at + static_cast<double>(std::numeric_limits<float>::denorm_min()),
        std::nextafter(at, std::numeric_limits<double>::infinity()));
}

CanvasItem item_of(std::string id, CanvasShape shape, std::vector<CanvasPoint> points, std::string fill) {
    CanvasItem item;
    item.id = std::move(id);
    item.shape = shape;
    // Share the ruler's physical columns without changing frame times or hit targets at the first key.
    item.pixel_snap = true;
    item.points = std::move(points);
    item.style.fill = std::move(fill);
    return item;
}

CanvasLayer layer_of(std::vector<CanvasItem> items) {
    return std::make_shared<const std::vector<CanvasItem>>(std::move(items));
}

std::string without_negative_zero(std::string text) {
    return text == "-0" ? "0" : text;
}

// A frame for an accessible name: whole, or with up to three decimals.
std::string frame_text(double frame) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.3f", frame);
    std::string text = buffer;
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return without_negative_zero(std::move(text));
}

// A tick's frame as an ID part: the shortest text that reads back as the same double.
std::string frame_key(double frame) {
    char buffer[64];
    for (int digits = 15; digits <= 17; ++digits) {
        std::snprintf(buffer, sizeof buffer, "%.*g", digits, frame);
        if (std::strtod(buffer, nullptr) == frame) break;
    }
    return without_negative_zero(buffer);
}

std::string rounded_frame(double frame) {
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.0f", std::round(frame));
    return without_negative_zero(buffer);
}

bool same_points(const std::vector<CanvasPoint>& a, const std::vector<CanvasPoint>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y) return false;
    return true;
}

bool same_item(const CanvasItem& a, const CanvasItem& b) {
    return a.id == b.id && a.shape == b.shape && a.pixel_snap == b.pixel_snap &&
        same_points(a.points, b.points) && a.style.fill == b.style.fill &&
        a.style.stroke == b.style.stroke && a.style.selected_fill == b.style.selected_fill &&
        a.style.selected_stroke == b.style.selected_stroke && a.style.stroke_dp == b.style.stroke_dp &&
        a.radius_dp == b.radius_dp && a.size_dp == b.size_dp && a.text_inset_dp == b.text_inset_dp && a.text == b.text &&
        a.accessible_name == b.accessible_name && a.hit_testable == b.hit_testable && a.widget == b.widget;
}

// Keeps the held layer when the new one draws the same items, and counts a replacement.
void keep_or_replace(CanvasLayer& held, CanvasLayer fresh, std::size_t& builds) {
    if (held && std::equal(held->begin(), held->end(), fresh->begin(), fresh->end(), same_item)) return;
    held = std::move(fresh);
    ++builds;
}

}

std::vector<std::string> TimelineScene::selected_items(const Selection& selection) const {
    std::vector<std::string> out;
    if (selection.empty()) return out;
    for (const auto& [item, objects] : members) {
        if (objects.empty() || !std::all_of(objects.begin(), objects.end(),
                [&](const std::string& object) { return selection.contains(object); })) continue;
        // A key can select both a property and a summary. Unrelated selections need no storage.
        if (out.empty()) out.reserve(std::min(members.size(), 2 * selection.size()));
        out.push_back(item);
    }
    return out;
}

TimelineRows timeline_rows(const Document& document, std::string_view sequence,
        const std::unordered_set<std::string>& collapsed, const Translate* translate) {
    TimelineRows out;
    if (!is_sequence(document, sequence)) return out;
    const std::string id(sequence);
    struct Target {
        std::string object;
        std::vector<std::string> properties;
        std::unordered_set<std::string_view> seen;
    };
    double top = 0;
    const auto add = [&](TimelineRow row) {
        row.top = top;
        top += row.height;
        out.rows.push_back(std::move(row));
    };
    // The later track, which wins where tracks meet, goes on top, as in Blender and Resolve.
    std::vector<std::string> tracks;
    each_child(document, id, track_type, [&](const std::string& track) { tracks.push_back(track); });
    for (auto at = tracks.rbegin(); at != tracks.rend(); ++at) {
        const auto& track = *at;
        std::vector<Target> targets;
        std::unordered_map<std::string, std::size_t> found;
        if (animation_track(document, track))
            each_child(document, track, clip_type, [&](const std::string& clip) {
                if (!clip_window(document, clip)) return;
                each_child(document, clip, channel_type, [&](const std::string& channel) {
                    const auto parts = channel_of(document, channel);
                    if (!parts) return;
                    const auto [at, added] = found.emplace(*parts->target, targets.size());
                    if (added) targets.push_back({*parts->target, {}, {}});
                    auto& target = targets[at->second];
                    if (target.seen.insert(*parts->property).second) target.properties.push_back(*parts->property);
                });
            });
        TimelineRow row;
        row.id = "track/" + id_part(track);
        row.kind = TimelineRowKind::Track;
        row.track = track;
        row.label = name_of(document, track);
        row.height = timeline_track_height;
        row.expandable = !targets.empty();
        row.expanded = !collapsed.count(row.id);
        const bool open = row.expanded;
        add(std::move(row));
        if (!open) continue;
        for (const auto& target : targets) {
            TimelineRow object;
            object.id = "object/" + id_part(track) + "/" + id_part(target.object);
            object.kind = TimelineRowKind::Object;
            object.track = track;
            object.object = target.object;
            object.label = name_of(document, target.object);
            object.height = timeline_row_height;
            object.expandable = true;
            object.expanded = !collapsed.count(object.id);
            const bool shown = object.expanded;
            add(std::move(object));
            if (!shown) continue;
            for (const auto& property : target.properties) {
                TimelineRow row;
                row.id = "property/" + id_part(track) + "/" + id_part(target.object) + "/" + id_part(property);
                row.kind = TimelineRowKind::Property;
                row.track = track;
                row.object = target.object;
                row.property = property;
                row.label = timeline_property_label(property, translate);
                row.height = timeline_row_height;
                add(std::move(row));
            }
        }
    }
    out.height = top;
    return out;
}

namespace {

TimelineScene build_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
        const std::unordered_set<std::string>& left_out, const Translate* translate, std::string_view trim_clip,
        std::unordered_map<std::int64_t, std::string>* single_keys = nullptr) {
    TimelineScene scene;
    std::vector<CanvasItem> separators, clips, far_clips, keys, outside;
    if (!is_sequence(document, sequence)) {
        scene.rows = layer_of({});
        scene.clips = layer_of({});
        scene.clips_outside = layer_of({});
        scene.keys = layer_of({});
        scene.outside = layer_of({});
        return scene;
    }
    const std::string id(sequence);
    const auto span = sequence_span(document, id);
    const auto x = [&](Time time) { return frame_at(time, span.rate); };
    const double left = x(span.low), right = x(span.high);
    const auto key_name = translated(translate, "Key at frame {frame}");
    const auto summary_name = translated(translate, "Keys at frame {frame}");
    std::unordered_map<std::string_view, std::size_t> row_at;
    for (std::size_t i = 0; i < rows.rows.size(); ++i) row_at.emplace(rows.rows[i].id, i);
    const auto find_row = [&](const std::string& row) -> const std::size_t* {
        const auto found = row_at.find(row);
        return found == row_at.end() ? nullptr : &found->second;
    };
    struct Entry {
        std::size_t row;
        std::int64_t flicks;
        const std::string* key;
        bool muted;
    };
    std::vector<Entry> entries;
    const auto visit_track = [&](const std::string& track) {
        if (!animation_track(document, track)) return;
        const auto* mute = stored<bool>(document, track, mute_property);
        const bool muted = mute && *mute;
        const auto track_part = id_part(track);
        const auto* track_row = find_row("track/" + track_part);
        each_child(document, track, clip_type, [&](const std::string& clip) {
            if (!trim_clip.empty() && clip != trim_clip) return;
            const auto window = clip_window(document, clip);
            if (!window) return;
            if (left_out.count(clip)) return;
            const auto clip_id = "clip/" + id_part(clip);
            if (track_row) {
                const auto& row = rows.rows[*track_row];
                const std::vector<CanvasPoint> box{{x(window->start), row.top + clip_inset},
                    {x(window->end), row.top + row.height - clip_inset}};
                auto rect = item_of(clip_id, CanvasShape::RoundedRect, box, muted ? muted_color : clip_color);
                rect.radius_dp = clip_radius;
                rect.style.selected_fill = selected_color;
                rect.style.selected_stroke = selected_stroke_color;
                rect.accessible_name = name_of(document, clip);
                auto label = item_of("label/" + id_part(clip), CanvasShape::Text, box,
                    muted ? muted_label_color : label_color);
                scene.labels[clip_id] = label.id;
                label.text = rect.accessible_name;
                label.size_dp = label_size;
                label.text_inset_dp = timeline_clip_edge + clip_inset;
                label.style.selected_fill = selected_label_color;
                label.hit_testable = false;
                auto& layer = window->end <= span.low || window->start > span.high ? far_clips : clips;
                layer.push_back(std::move(rect));
                layer.push_back(std::move(label));
                scene.members[clip_id] = {clip};
            }
            each_child(document, clip, channel_type, [&](const std::string& channel) {
                const auto parts = channel_of(document, channel);
                if (!parts) return;
                const auto object_part = track_part + "/" + id_part(*parts->target);
                const auto* object_row = find_row("object/" + object_part);
                const auto* property_row = object_row ?
                    find_row("property/" + object_part + "/" + id_part(*parts->property)) : nullptr;
                if (!object_row && (!single_keys || muted)) return;
                for (const auto& key : document.children(channel)) {
                    if (document.type(key) != key_type || left_out.count(key)) continue;
                    const auto time = key_time(document, key);
                    if (!time) continue;
                    const Time at = window->start + *time - window->offset;
                    if (clip == trim_clip) {
                        if (!within_time_limit(at)) continue;
                    } else if (at < window->start || at >= window->end) continue;
                    // Count the key once, not its diamonds. An empty ID keeps a third key ambiguous too.
                    if (single_keys && !muted) {
                        const auto [found, added] = single_keys->try_emplace(at.flicks, key);
                        if (!added) found->second.clear();
                    }
                    if (property_row) entries.push_back({*property_row, at.flicks, &key, muted});
                    if (object_row) entries.push_back({*object_row, at.flicks, &key, muted});
                }
            });
        });
    };
    // Clips go in the rows' order, the later track on top, so the accessibility order follows the picture.
    std::vector<std::string> tracks;
    each_child(document, id, track_type, [&](const std::string& track) { tracks.push_back(track); });
    for (auto at = tracks.rbegin(); at != tracks.rend(); ++at) visit_track(*at);
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.row != b.row ? a.row < b.row : a.flicks < b.flicks;
    });
    for (std::size_t begin = 0; begin < entries.size();) {
        auto end = begin + 1;
        while (end < entries.size() && entries[end].row == entries[begin].row &&
                entries[end].flicks == entries[begin].flicks)
            ++end;
        const auto& first = entries[begin];
        const auto& row = rows.rows[first.row];
        const bool property = row.kind == TimelineRowKind::Property;
        auto item_id = (property ? "keys/" : "summary/") + row.id + "/" + std::to_string(first.flicks);
        const Time at{first.flicks};
        const double frame = x(at);
        auto marker = item_of(item_id, CanvasShape::Marker, {{frame, row.top + row.height / 2}},
            first.muted ? muted_color : property ? key_color : summary_color);
        marker.size_dp = timeline_key_size;
        marker.style.selected_fill = selected_color;
        marker.style.selected_stroke = selected_stroke_color;
        marker.accessible_name = with_frame(property ? key_name : summary_name, frame_text(frame));
        auto& members = scene.members[item_id];
        members.reserve(end - begin);
        for (auto k = begin; k < end; ++k) members.push_back(*entries[k].key);
        (at < span.low || at > span.high ? outside : keys).push_back(std::move(marker));
        begin = end;
    }
    for (const auto& row : rows.rows) {
        const double bottom = row.top + row.height;
        auto line = item_of("separator/" + row.id, CanvasShape::Rect, {{left, bottom - canvas_min_scale},
            {right, bottom}}, separator_color);
        line.hit_testable = false;
        separators.push_back(std::move(line));
    }
    scene.rows = layer_of(std::move(separators));
    scene.clips = layer_of(std::move(clips));
    scene.clips_outside = layer_of(std::move(far_clips));
    scene.keys = layer_of(std::move(keys));
    scene.outside = layer_of(std::move(outside));
    return scene;
}

}

TimelineScene timeline_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
        const std::unordered_set<std::string>& left_out, const Translate* translate) {
    return build_scene(document, sequence, rows, left_out, translate, {});
}

TimelineScene timeline_trim_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
        const std::string& clip, const Translate* translate) {
    return build_scene(document, sequence, rows, {}, translate, clip);
}

CanvasLayer ruler_layer(const TimeAxis& axis, double frames_per_second) {
    if (!(axis.width >= 0)) return layer_of({});
    const double gap = ruler_label_gap * axis.frames_per_dp, reach = ruler_label_width * axis.frames_per_dp;
    auto wide = axis;
    wide.first_frame -= reach;
    wide.width += 2 * ruler_label_width;
    const auto ticks = wide.ticks(ruler_tick_spacing, frames_per_second);
    std::vector<CanvasItem> items;
    items.reserve(2 * ticks.size());
    std::optional<double> next_major;
    std::vector<std::optional<double>> next(ticks.size());
    for (std::size_t i = ticks.size(); i-- > 0;) {
        next[i] = next_major;
        if (ticks[i].major) next_major = ticks[i].frame;
    }
    for (std::size_t i = 0; i < ticks.size(); ++i) {
        const auto& tick = ticks[i];
        const auto key = frame_key(tick.frame);
        auto line = item_of("ruler.tick/" + key, CanvasShape::Rect, {{tick.frame, tick.major ? 0 : ruler_minor_top},
            {hairline_end(tick.frame), timeline_ruler_height}}, tick_color);
        line.hit_testable = false;
        items.push_back(std::move(line));
        if (!tick.major) continue;
        const double from = tick.frame + gap, to = next[i] ? std::min(tick.frame + reach, *next[i] - gap) :
            tick.frame + reach;
        if (!(to > from)) continue;
        auto label = item_of("ruler.label/" + key, CanvasShape::Text, {{from, 0}, {to, ruler_label_bottom}},
            ruler_label_color);
        label.text = rounded_frame(tick.frame);
        label.size_dp = label_size;
        label.hit_testable = false;
        items.push_back(std::move(label));
    }
    return layer_of(std::move(items));
}

CanvasLayer playhead_layer(double frame, double height) {
    if (!std::isfinite(frame)) throw std::invalid_argument("Invalid playhead frame");
    if (!std::isfinite(height) || height < 0) throw std::invalid_argument("Invalid playhead height");
    auto line = item_of("playhead", CanvasShape::Rect, {{frame, 0}, {hairline_end(frame), height}}, playhead_color);
    line.hit_testable = false;
    return layer_of({std::move(line)});
}

void TimelineLayers::update(const Document& document, std::string_view sequence,
        const std::unordered_set<std::string>& collapsed, const std::unordered_set<std::string>& left_out,
        const Translate* translate) {
    rows_ = timeline_rows(document, sequence, collapsed, translate);
    single_keys_.clear();
    auto scene = build_scene(document, sequence, rows_, left_out, translate, {},
        left_out.empty() ? &single_keys_ : nullptr);
    keep_or_replace(scene_.rows, std::move(scene.rows), builds_.rows);
    keep_or_replace(scene_.clips, std::move(scene.clips), builds_.clips);
    keep_or_replace(scene_.clips_outside, std::move(scene.clips_outside), builds_.clips_outside);
    keep_or_replace(scene_.keys, std::move(scene.keys), builds_.keys);
    keep_or_replace(scene_.outside, std::move(scene.outside), builds_.outside);
    scene_.members = std::move(scene.members);
    scene_.labels = std::move(scene.labels);
    sequence_ = std::string(sequence);
    descendants_.clear();
    targets_.clear();
    placed_keys_.clear();
    if (!is_sequence(document, sequence_)) return;
    std::vector<std::string> pending{sequence_};
    while (!pending.empty()) {
        const auto parent = std::move(pending.back());
        pending.pop_back();
        for (const auto& child : document.children(parent)) {
            descendants_.insert(child);
            pending.push_back(child);
            if (document.type(child) == key_type && key_time(document, child)) placed_keys_.insert(child);
            if (document.type(child) != channel_type) continue;
            if (const auto* target = stored<Ref>(document, child, target_property)) targets_.insert(target->id);
        }
    }
}

bool TimelineLayers::affected_by(const Document& document, const DocumentChange& change) const {
    if (change.replaced) return true;
    // The scene reads a key's time and whether its values are finite, so an edit of its values, handles or
    // interpolation that leaves the key placed as it was, or unplaced, draws nothing new.
    const auto value_only = [&](const ObjectChange& touched) {
        if (touched.created || touched.removed || touched.moved || !document.contains(touched.id) ||
                document.type(touched.id) != key_type)
            return false;
        for (const auto& property : touched.properties)
            if (property != value_property && property != left_value_property && property != right_value_property &&
                    property != left_time_property && property != right_time_property &&
                    property != interpolation_property)
                return false;
        return key_time(document, touched.id).has_value() == (placed_keys_.count(touched.id) > 0);
    };
    for (const auto& touched : change.changes) {
        if (touched.id == sequence_ || descendants_.count(touched.id)) {
            if (value_only(touched)) continue;
            return true;
        }
        if (targets_.count(touched.id) && (touched.created || touched.removed ||
                std::find(touched.properties.begin(), touched.properties.end(), "name") != touched.properties.end()))
            return true;
        if ((touched.created || touched.moved) && !sequence_.empty() && document.contains(touched.id) &&
                document.contains(sequence_) && document.is_ancestor(sequence_, touched.id))
            return true;
    }
    return false;
}

std::string_view TimelineLayers::single_key_at(Time time) const {
    const auto found = single_keys_.find(time.flicks);
    return found == single_keys_.end() ? std::string_view() : std::string_view(found->second);
}

void TimelineLayers::set_ruler(const TimeAxis& axis, double frames_per_second) {
    if (ruler_ && axis.first_frame == axis_.first_frame && axis.frames_per_dp == axis_.frames_per_dp &&
            axis.left == axis_.left && axis.width == axis_.width && frames_per_second == frames_per_second_)
        return;
    axis_ = axis;
    frames_per_second_ = frames_per_second;
    ruler_ = ruler_layer(axis, frames_per_second);
    ++builds_.ruler;
}

void TimelineLayers::set_playhead(double frame, double height) {
    if (playhead_ && frame == frame_ && height == height_) return;
    playhead_ = playhead_layer(frame, height);
    frame_ = frame;
    height_ = height;
    ++builds_.playhead;
}

}
