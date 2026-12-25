#include "timeline_view_helpers.hpp"

#include "timeline_preview.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace timeline_view_detail;

void TimelineView::cancel_marquee() {
    if (marquee_.active && rows_) rows_->remove_layer(marquee_layer);
    marquee_ = {};
}

void TimelineView::show_marquee() {
    CanvasItem item;
    item.id = "marquee";
    item.shape = CanvasShape::Rect;
    item.points = {marquee_.start, marquee_.end};
    item.style.fill = "editor.inactiveSelectionBackground";
    item.style.stroke = "focusBorder";
    item.hit_testable = false;
    rows_->set_layer(marquee_layer, marquee_order,
        std::make_shared<const std::vector<CanvasItem>>(std::vector<CanvasItem>{std::move(item)}));
}

void TimelineView::key(const CanvasEvent& event) {
    if (event.key == CanvasKey::Enter) {
        choose_item(std::string(rows_->focused_item()), event.shift, event.ctrl);
        return;
    }
    if (event.key == CanvasKey::Menu || (event.key == CanvasKey::F10 && event.shift && !event.ctrl && !event.alt))
        return keyboard_menu();
    if (event.ctrl && moves_focus(event.key)) return move_item_focus(event.key);
    // Shift with Left or Right jumps to the first or last frame, as in Blender; Home and End do too, as in Resolve.
    if (event.shift && !event.alt && (event.key == CanvasKey::Left || event.key == CanvasKey::Right)) {
        return host_.run_shortcut(event.key == CanvasKey::Left ? first_frame_action : last_frame_action);
    }
    if (const auto* action = transport_key_action(event.key)) return host_.run_shortcut(action);
    if (event.key == CanvasKey::Delete) {
        run(delete_timeline_items_operator, {}, false);
    } else if (event.key == CanvasKey::Escape) {
        // Escape ends the press in progress: an armed one too, which a later move would otherwise start.
        press_escaped_ = drag_.armed || marquee_.armed;
        if (drag_.active) {
            end_drag();
        } else if (marquee_.active) {
            cancel_marquee();
        } else {
            drag_ = {};
            cancel_marquee();
            host_.timeline_selection().clear();
        }
    }
}

std::optional<TimelineView::DragKind> TimelineView::clip_edge(std::string_view item, CanvasPoint view) const {
    const auto& members = layers_.scene().members;
    const auto found = members.find(std::string(item));
    if (found == members.end() || found->second.size() != 1) return std::nullopt;
    const auto& document = context_.document;
    const auto& clip = found->second.front();
    if (!document.contains(clip) || document.type(clip) != clip_type) return std::nullopt;
    const auto bounds = rows_->item_bounds(item);
    if (!bounds) return std::nullopt;
    const double left = view.x - bounds->x, right = bounds->x + bounds->width - view.x;
    if (std::min(left, right) > timeline_clip_edge) return std::nullopt;
    return left <= right ? DragKind::Start : DragKind::End;
}

void TimelineView::update_cursor(const std::string& item) {
    set_resize_cursor(pointer_ && !item.empty() && clip_edge(item, *pointer_).has_value());
    cursor_view_ = view_;
    const auto& builds = layers_.builds();
    cursor_layers_ = builds.clips + builds.clips_outside;
}

void TimelineView::set_resize_cursor(bool resize) {
    if (resize == resize_cursor_ || !rows_ || !rows_->element()) return;
    if (resize) rows_->element()->SetProperty("cursor", "ew-resize");
    else rows_->element()->RemoveProperty(Rml::PropertyId::Cursor);
    resize_cursor_ = resize;
}

void TimelineView::arm_drag(const CanvasEvent& event) {
    const auto& members = layers_.scene().members;
    const auto found = members.find(event.item);
    if (found == members.end() || found->second.empty()) return;
    const auto& document = context_.document;
    const auto& first = found->second.front();
    if (!document.contains(first)) return;
    drag_ = {};
    if (document.type(first) == clip_type) {
        drag_.clip = first;
        drag_.kind = clip_edge(event.item, event.view).value_or(DragKind::Clips);
    } else if (document.type(first) == key_type) {
        drag_.kind = DragKind::Keys;
    } else {
        return;
    }
    drag_.item = event.item;
    drag_.down = event.content;
    drag_.armed = true;
}

bool TimelineView::start_drag() {
    const auto& document = context_.document;
    auto& selection = host_.timeline_selection();
    // A drag on an item that is not wholly selected selects it alone first.
    std::vector<std::string> members;
    const auto& scene_members = layers_.scene().members;
    if (const auto found = scene_members.find(drag_.item); found != scene_members.end())
        for (const auto& id : found->second)
            if (document.contains(id)) members.push_back(id);
    if (members.empty()) {
        drag_ = {};
        return false;
    }
    if (!std::all_of(members.begin(), members.end(), [&](const std::string& id) { return selection.contains(id); }))
        selection.replace(members);
    const bool keys = drag_.kind == DragKind::Keys, body = drag_.kind == DragKind::Clips;
    if (keys || body) {
        const char* type = keys ? key_type : clip_type;
        for (const auto& id : selection.objects())
            if (document.contains(id) && document.type(id) == type) drag_.left_out.insert(id);
    } else {
        drag_.left_out.insert(drag_.clip);
    }
    drag_.low = Time{} - unbounded;
    drag_.high = unbounded;
    const auto rate = view_rate(host_.playback());
    if (keys) {
        const auto pressed = key_place(document, members.front());
        if (!pressed) {
            drag_ = {};
            return false;
        }
        drag_.anchors = {pressed->first};
        // Every dragged key stays inside its clip's window.
        for (const auto& key : drag_.left_out) {
            const auto place = key_place(document, key);
            if (!place || place->first < place->second.start || place->first >= place->second.end) continue;
            drag_.low = std::max(drag_.low, place->second.start - place->first);
            drag_.high = std::min(drag_.high, place->second.end - Time{1} - place->first);
        }
    } else {
        const auto pressed = clip_span(document, drag_.clip);
        if (!pressed) {
            drag_ = {};
            return false;
        }
        drag_.start = pressed->start;
        drag_.end = pressed->end;
        drag_.offset = pressed->offset;
        drag_.anchors = drag_.kind == DragKind::Clips ? std::vector<Time>{pressed->start, pressed->end} :
            std::vector<Time>{drag_.kind == DragKind::Start ? pressed->start : pressed->end};
    }
    // The edges of the clips that stay, which a drag snaps to, and per track the starts and the ends of the clips
    // that stay, which stop a dragged clip, those that overlap it included.
    struct Edges {
        std::vector<Time> starts, ends;
    };
    std::unordered_map<std::string, Edges> stays;
    for (const auto& track : document.children(host_.current_sequence())) {
        if (document.type(track) != track_type) continue;
        for (const auto& clip : document.children(track)) {
            if (document.type(clip) != clip_type || drag_.left_out.count(clip)) continue;
            const auto span = clip_span(document, clip);
            if (!span) continue;
            drag_.edges.push_back(span->start);
            drag_.edges.push_back(span->end);
            if (keys) continue;
            auto& edges = stays[track];
            edges.starts.push_back(span->start);
            edges.ends.push_back(span->end);
        }
    }
    std::sort(drag_.edges.begin(), drag_.edges.end());
    for (auto& [track, edges] : stays) {
        std::sort(edges.starts.begin(), edges.starts.end());
        std::sort(edges.ends.begin(), edges.ends.end());
    }
    if (!keys) {
        // How far a dragged clip moves before it meets a clip that stays: the nearest end at or before its start,
        // and the nearest start at or after its end, on its track.
        const auto gaps = [&](const std::string& clip, const ClipSpan& span) {
            std::pair<Time, Time> gap{Time{} - unbounded, unbounded};
            const auto found = stays.find(std::string(document.parent(clip)));
            if (found == stays.end()) return gap;
            const auto& [starts, ends] = found->second;
            const auto next = std::lower_bound(starts.begin(), starts.end(), span.end);
            if (next != starts.end()) gap.second = *next - span.end;
            const auto previous = std::upper_bound(ends.begin(), ends.end(), span.start);
            if (previous != ends.begin()) gap.first = *std::prev(previous) - span.start;
            return gap;
        };
        if (body) {
            for (const auto& clip : drag_.left_out)
                if (const auto span = clip_span(document, clip)) {
                    const auto gap = gaps(clip, *span);
                    drag_.low = std::max(drag_.low, gap.first);
                    drag_.high = std::min(drag_.high, gap.second);
                }
        } else {
            // A trimmed clip keeps at least a frame, or its own length when shorter.
            const auto frame = time_at(1, rate);
            auto minimum = frame.value_or(drag_.end - drag_.start);
            if (frame && frame_floor(*frame, rate).value_or(0) < 1) minimum = minimum + Time{1};
            const auto shortest = std::min(minimum, drag_.end - drag_.start);
            const auto gap = gaps(drag_.clip, {drag_.start, drag_.end, drag_.offset});
            if (drag_.kind == DragKind::Start) {
                drag_.low = gap.first;
                drag_.high = drag_.end - shortest - drag_.start;
            } else {
                drag_.low = drag_.start + shortest - drag_.end;
                drag_.high = gap.second;
            }
        }
    }
    if (drag_.low > drag_.high) drag_.low = drag_.high = Time{};
    drag_.selection = selection.revision();
    collect_drag_items();
    drag_.active = true;
    scene_dirty_ = true;
    return true;
}

void TimelineView::collect_drag_items() {
    const auto& document = context_.document;
    std::optional<TimelineScene> trimmed;
    if (drag_.kind == DragKind::Start || drag_.kind == DragKind::End)
        trimmed = timeline_trim_scene(document, host_.current_sequence(), layers_.rows(), drag_.clip,
            context_.translate);
    const auto& scene = trimmed ? *trimmed : layers_.scene();
    const bool keys = drag_.kind == DragKind::Keys;
    const auto add = [this](const CanvasItem& item, Time at, bool diamond) {
        DragItem entry;
        entry.item = item;
        entry.item.id = drag_prefix + item.id;
        // Dragged items are selected, and draw as such.
        if (!item.style.selected_fill.empty()) entry.item.style.fill = item.style.selected_fill;
        if (!item.style.selected_stroke.empty()) entry.item.style.stroke = item.style.selected_stroke;
        entry.item.accessible_name.clear();
        entry.item.hit_testable = false;
        entry.item.widget = false;
        entry.at = at;
        entry.diamond = diamond;
        drag_.items.push_back(std::move(entry));
    };
    if (!keys) {
        // The dragged clips, then their labels, which the scene names.
        std::unordered_set<std::string> labels;
        for (const auto* layer : {&scene.clips, &scene.clips_outside})
            for (const auto& item : **layer) {
                const auto found = scene.members.find(item.id);
                if (found == scene.members.end() || found->second.size() != 1 ||
                        !drag_.left_out.count(found->second.front()))
                    continue;
                add(item, {}, false);
                if (const auto label = scene.labels.find(item.id); label != scene.labels.end())
                    labels.insert(label->second);
            }
        for (const auto* layer : {&scene.clips, &scene.clips_outside})
            for (const auto& item : **layer)
                if (labels.count(item.id)) add(item, {}, false);
    }
    // The diamonds of the dragged keys, or of the keys of the dragged clips, which move with them.
    const auto dragged = [&](const std::string& key) {
        return keys ? drag_.left_out.count(key) > 0 :
            drag_.left_out.count(std::string(clip_of_key(document, key))) > 0;
    };
    for (const auto* layer : {&scene.keys, &scene.outside})
        for (const auto& item : **layer) {
            const auto found = scene.members.find(item.id);
            if (found == scene.members.end()) continue;
            const auto key = std::find_if(found->second.begin(), found->second.end(), dragged);
            if (key == found->second.end()) continue;
            if (const auto place = key_place(document, *key)) add(item, place->first, true);
        }
}

Time TimelineView::drag_delta(const CanvasEvent& event) const {
    const auto rate = view_rate(host_.playback());
    const double moved = event.content.x - drag_.down.x;
    const bool snap = !event.alt && has_exact_rate(host_.playback());
    std::optional<Time> delta;
    if (!snap) {
        delta = time_at(moved, rate);
    } else {
        // The nearest of the playhead and the clips' edges within the snap distance of an anchor, else a whole frame
        // for the first anchor.
        double best = timeline_snap_distance;
        const auto consider = [&](Time anchor, Time target, double frame) {
            const double distance = std::abs(frame_at(target, rate) - frame) * view_.scale_x;
            if (distance <= best) {
                best = distance;
                delta = target - anchor;
            }
        };
        const auto& edges = drag_.edges;
        for (const auto anchor : drag_.anchors) {
            const double frame = frame_at(anchor, rate) + moved;
            const auto time = time_at(frame, rate);
            if (!time) continue;
            consider(anchor, host_.playback().playhead(), frame);
            const auto next = std::lower_bound(edges.begin(), edges.end(), *time);
            if (next != edges.end()) consider(anchor, *next, frame);
            if (next != edges.begin()) consider(anchor, *std::prev(next), frame);
        }
        if (!delta && !drag_.anchors.empty()) {
            const auto anchor = drag_.anchors.front();
            const double frame = std::round(frame_at(anchor, rate) + moved);
            if (std::abs(frame) < 9e15)
                if (const auto time = frame_time(static_cast<std::int64_t>(frame), rate)) delta = *time - anchor;
        }
    }
    if (!delta) return drag_.delta;
    auto clamped = std::min(std::max(*delta, drag_.low), drag_.high);
    // A delta that a bound stopped keeps the anchor on a whole frame when one lies within the bounds.
    if (snap && clamped != *delta && !drag_.anchors.empty()) {
        const auto anchor = drag_.anchors.front();
        const auto bound = anchor + clamped;
        if (const auto floor = frame_floor(bound, rate)) {
            auto whole = frame_time(*floor, rate);
            if (whole && *whole < bound && clamped == drag_.low) whole = frame_time(*floor + 1, rate);
            if (whole && *whole - anchor >= drag_.low && *whole - anchor <= drag_.high) clamped = *whole - anchor;
        }
    }
    return clamped;
}

void TimelineView::show_drag() {
    const auto rate = view_rate(host_.playback());
    const double shift = frame_at(drag_.delta, rate);
    const auto start = drag_.start + drag_.delta, end = drag_.end + drag_.delta;
    std::vector<CanvasItem> items;
    items.reserve(drag_.items.size());
    for (const auto& entry : drag_.items) {
        auto item = entry.item;
        switch (drag_.kind) {
        case DragKind::Keys:
        case DragKind::Clips:
            if (entry.diamond) item.points[0].x = frame_at(entry.at + drag_.delta, rate);
            else
                for (auto& point : item.points) point.x += shift;
            break;
        // A trim keeps every key at its sequence time, and shows those its clip still holds.
        case DragKind::Start:
            if (entry.diamond && (entry.at < start || entry.at >= drag_.end)) continue;
            if (!entry.diamond) item.points[0].x = frame_at(start, rate);
            break;
        case DragKind::End:
            if (entry.diamond && (entry.at < drag_.start || entry.at >= end)) continue;
            if (!entry.diamond) item.points[1].x = frame_at(end, rate);
            break;
        }
        items.push_back(std::move(item));
    }
    rows_->set_layer(drag_layer, drag_order, std::make_shared<const std::vector<CanvasItem>>(std::move(items)));
}

void TimelineView::end_drag() {
    if (drag_.active) {
        if (rows_) rows_->remove_layer(drag_layer);
        scene_dirty_ = true;
    }
    drag_ = {};
}

void TimelineView::commit_drag(const CanvasEvent& event) {
    // The release commits the delta the drag layer shows; a release elsewhere shows its own delta first.
    if (event.view.x != drag_.last.x || event.view.y != drag_.last.y) {
        const auto moved = drag_delta(event);
        if (moved != drag_.delta) {
            drag_.delta = moved;
            show_drag();
        }
    }
    const auto delta = drag_.delta;
    const auto kind = drag_.kind;
    const auto clip = drag_.clip;
    const auto start = drag_.start, end = drag_.end, offset = drag_.offset;
    // The drag ends first, so the change it commits finds no drag to interrupt.
    end_drag();
    if (delta == Time{}) return;
    switch (kind) {
    case DragKind::Keys: run(move_keys_operator, {{"delta", delta}}, false); break;
    case DragKind::Clips: run(move_clips_operator, {{"delta", delta}}, false); break;
    case DragKind::Start:
        run(set_clip_range_operator, {{"clip", clip}, {"start", start + delta}, {"duration", end - start - delta},
            {"offset", offset + delta}}, false);
        break;
    case DragKind::End:
        run(set_clip_range_operator, {{"clip", clip}, {"start", start}, {"duration", end + delta - start}}, false);
        break;
    }
}

void TimelineView::ruler_event(const CanvasEvent& event) {
    if (stale_press(event, ruler_stale_)) return;
    switch (event.type) {
    case CanvasEventType::Wheel:
        if (navigate_canvas(*rows_, navigation_, event)) view_ = rows_->view();
        break;
    case CanvasEventType::Down:
        if (event.button != 0) break;
        seek_at(event.content.x, event.alt);
        // The press moved RmlUi's focus off the rows canvas, which keeps the timeline's keys.
        if (rows_->element()) rows_->element()->Focus();
        break;
    case CanvasEventType::Drag: seek_at(event.content.x, event.alt); break;
    default: break;
    }
}

void TimelineView::rows_event(const CanvasEvent& event) {
    if (event.type == CanvasEventType::Focus) {
        // An accessibility request that moves item focus reports a gain while the element keeps its focus.
        if (focused_ != !event.left) host_.set_focused(!event.left);
        focused_ = !event.left;
        if (event.left) {
            cancel_marquee();
            end_drag();
        }
        return;
    }
    if (stale_press(event, rows_stale_)) return;
    sync_scene();
    if (navigate_canvas(*rows_, navigation_, event)) {
        view_ = rows_->view();
        return;
    }
    switch (event.type) {
    case CanvasEventType::Move:
        if (event.left) pointer_.reset();
        else pointer_ = event.view;
        update_cursor(event.left ? std::string() : event.item);
        break;
    case CanvasEventType::Down:
        cancel_marquee();
        end_drag();
        press_escaped_ = false;
        if (event.button != 0) break;
        if (event.item.empty()) {
            marquee_.start = marquee_.end = event.content;
            marquee_.shift = event.shift;
            marquee_.ctrl = event.ctrl;
            marquee_.armed = true;
        } else {
            arm_drag(event);
        }
        break;
    case CanvasEventType::Drag:
        pointer_ = event.view;
        if (drag_.armed) {
            if (drag_.active && host_.timeline_selection().revision() != drag_.selection) {
                end_drag();
                break;
            }
            const bool first = !drag_.active;
            if (first && !start_drag()) break;
            const auto delta = drag_delta(event);
            drag_.last = event.view;
            if (first || delta != drag_.delta) {
                drag_.delta = delta;
                show_drag();
            }
            break;
        }
        if (!marquee_.armed) break;
        marquee_.end = rows_->view().to_content(event.view);
        marquee_.active = true;
        show_marquee();
        break;
    case CanvasEventType::Up:
        pointer_ = event.view;
        if (drag_.armed) {
            if (drag_.active && !event.cancelled && host_.timeline_selection().revision() == drag_.selection)
                commit_drag(event);
            else end_drag();
            break;
        }
        if (marquee_.active && !event.cancelled) {
            const auto a = rows_->view().to_view(marquee_.start), b = rows_->view().to_view(marquee_.end);
            const Rect box{static_cast<float>(std::min(a.x, b.x)), static_cast<float>(std::min(a.y, b.y)),
                static_cast<float>(std::abs(b.x - a.x)), static_cast<float>(std::abs(b.y - a.y))};
            const auto& members = layers_.scene().members;
            std::vector<std::string> chosen;
            for (const auto& item : rows_->hit_rect(box)) {
                const auto found = members.find(item);
                if (found != members.end()) chosen.insert(chosen.end(), found->second.begin(), found->second.end());
            }
            choose(chosen, marquee_.shift, marquee_.ctrl);
        }
        if (marquee_.armed) cancel_marquee();
        break;
    case CanvasEventType::Click:
        if (press_escaped_) break;
        if (event.button == 1)
            raise_menu(event.item, event.content, {static_cast<float>(event.view.x), static_cast<float>(event.view.y),
                0, 0}, true);
        if (event.button != 0) break;
        if (layers_.scene().members.count(event.item)) choose_item(event.item, event.shift, event.ctrl);
        else if (!event.shift && !event.ctrl) host_.timeline_selection().clear();
        break;
    case CanvasEventType::Activate:
        choose_item(event.key == CanvasKey::Enter ? std::string(rows_->focused_item()) : event.item,
            event.shift, event.ctrl);
        break;
    case CanvasEventType::Key: key(event); break;
    default: break;
    }
}

} // namespace rmlui_visual
