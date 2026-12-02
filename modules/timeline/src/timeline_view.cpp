#include "timeline_view.hpp"

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/icon_names.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Property.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr auto pane_id = "timeline";

// The transport's glyphs. A glyph missing from the embedded subset falls back here, in one place.
constexpr auto first_frame_glyph = "$(skip_previous)";
constexpr auto previous_frame_glyph = "$(chevron_left)";
constexpr auto play_glyph = "$(play_arrow)";
constexpr auto pause_glyph = "$(pause)";
constexpr auto next_frame_glyph = "$(chevron_right)";
constexpr auto last_frame_glyph = "$(skip_next)";
constexpr auto loop_glyph = "$(repeat)";
constexpr auto expanded_glyph = "$(expand_more)";
constexpr auto collapsed_glyph = "$(chevron_right)";
constexpr auto muted_glyph = "$(visibility_off)";
constexpr auto unmuted_glyph = "$(visibility)";
constexpr auto add_glyph = "$(add)";

constexpr auto focus_layer = "focus";
constexpr auto marquee_layer = "marquee";
constexpr int focus_order = 5, marquee_order = 6;
constexpr float focus_inset = 2;   // dp
constexpr FrameRate fallback_rate{24, 1};

std::string escaped(std::string_view text) {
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

// One "$(name)" glyph as an icon span, which the theme sheet's icon rule draws; other text as a label.
std::string glyph(std::string_view token) {
    const auto segments = parse_icon_label(token);
    if (segments.size() != 1 || segments.front().icon.empty()) return escaped(token);
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string hex;
    for (auto value = static_cast<unsigned>(*icon_codepoint(segments.front().icon)); value; value >>= 4)
        hex.insert(hex.begin(), digits[value & 15]);
    return "<span class=\"icon\" aria-hidden=\"true\">&#x" + hex + ";</span>";
}

std::string icon_button(const char* id, const char* command, const std::string& label, const char* icon) {
    return std::string("<button id=\"") + id + "\" class=\"timeline-button\" data-command=\"" + command +
        "\" title=\"" + escaped(label) + "\" aria-label=\"" + escaped(label) + "\">" + glyph(icon) + "</button>";
}

std::string text_button(const char* id, const char* command, const std::string& label) {
    return std::string("<button id=\"") + id + "\" class=\"timeline-text-button\" data-command=\"" + command + "\">" +
        escaped(label) + "</button>";
}

void set_px(Rml::Element& element, Rml::PropertyId id, float px) {
    const auto* current = element.GetLocalProperty(id);
    if (current && current->unit == Rml::Unit::PX && current->Get<float>() == px) return;
    element.SetProperty(id, Rml::Property(px, Rml::Unit::PX));
}

// The callers track what they showed, so this sets the inline display without reading it back.
void set_shown(Rml::Element& element, bool shown) {
    if (shown) element.RemoveProperty(Rml::PropertyId::Display);
    else element.SetProperty("display", "none");
}

template <typename Value>
const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

// The rate the scene draws frames at: the range's, or 24 fps when its parts are not both positive.
FrameRate view_rate(const Transport& transport) {
    const auto& range = transport.range();
    return range && range->rate.numerator > 0 && range->rate.denominator > 0 ? range->rate : fallback_rate;
}

bool same_view(const CanvasView& a, const CanvasView& b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.scale_x == b.scale_x && a.scale_y == b.scale_y;
}

bool moves_focus(CanvasKey key) {
    switch (key) {
    case CanvasKey::Left: case CanvasKey::Right: case CanvasKey::Up: case CanvasKey::Down: case CanvasKey::Home:
    case CanvasKey::End: return true;
    default: return false;
    }
}

const char* transport_key_action(CanvasKey key) {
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

const char* command_action(std::string_view command) {
    if (command == "first") return first_frame_action;
    if (command == "previous") return previous_frame_action;
    if (command == "play") return play_pause_action;
    if (command == "next") return next_frame_action;
    if (command == "last") return last_frame_action;
    if (command == "loop") return loop_action;
    return nullptr;
}

std::string frame_readout(const Transport& transport) {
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
bool stale_press(const CanvasEvent& event, bool& stale) {
    if (event.type == CanvasEventType::Down) stale = false;
    return stale && (event.type == CanvasEventType::Drag || event.type == CanvasEventType::Up ||
        event.type == CanvasEventType::Click);
}

bool timeline_item_type(std::string_view type) { return type == track_type || type == clip_type || type == key_type; }

}

TimelineView::TimelineView(ModuleContext& context, TimelineViewHost& host) : context_(context), host_(host) {
    build();
}

TimelineView::~TimelineView() {
    // The module that owns the view may be going too, so the view tells it nothing.
    rows_.reset();
    ruler_.reset();
    if (pane_) {
        pane_->RemoveEventListener("click", this);
        pane_->RemoveEventListener("change", this);
    }
    panes_.clear();
}

std::string TimelineView::text(std::string_view english) const {
    const auto* translate = context_.translate;
    return translate && *translate ? (*translate)(english) : std::string(english);
}

void TimelineView::build() {
    if (!context_.content) return;
    std::string markup = "<div id=\"timeline-toolbar\" class=\"timeline-toolbar\">";
    markup += icon_button("timeline-first", "first", text("First Frame"), first_frame_glyph);
    markup += icon_button("timeline-previous", "previous", text("Previous Frame"), previous_frame_glyph);
    markup += icon_button("timeline-play", "play", text("Play"), play_glyph);
    markup += icon_button("timeline-next", "next", text("Next Frame"), next_frame_glyph);
    markup += icon_button("timeline-last", "last", text("Last Frame"), last_frame_glyph);
    markup += icon_button("timeline-loop", "loop", text("Loop Playback"), loop_glyph);
    markup += "<span id=\"timeline-frame\" class=\"timeline-frame\" aria-label=\"" + escaped(text("Frame")) +
        "\"></span>";
    markup += "<select id=\"timeline-sequence\" class=\"timeline-sequence\" data-command=\"sequence\" aria-label=\"" +
        escaped(text("Sequence")) + "\"></select>";
    markup += icon_button("timeline-new-sequence", "add-sequence", text("Add Sequence"), add_glyph);
    markup += text_button("timeline-add-track", "add-track", text("Add Track"));
    markup += text_button("timeline-add-clip", "add-clip", text("Add Clip"));
    markup += "</div><div id=\"timeline-empty\" class=\"timeline-empty\"><span class=\"timeline-empty-text\">" +
        escaped(text("No sequence yet.")) + "</span>" +
        text_button("timeline-add-sequence", "add-sequence", text("Add Sequence")) + "</div>";
    markup += "<div id=\"timeline-body\" class=\"timeline-body\"><div id=\"timeline-corner\" class=\"timeline-corner\">"
        "</div><div id=\"timeline-headers\" class=\"timeline-headers\"><div id=\"timeline-header-rows\" "
        "class=\"timeline-header-rows\"></div></div><div id=\"timeline-ruler-box\" class=\"timeline-ruler\"></div>"
        "<div id=\"timeline-rows-box\" class=\"timeline-rows\"></div></div>";
    pane_ = panes_.create(pane_id, *context_.content, markup);
    if (!pane_) return;
    pane_->SetClass("timeline", true);
    panes_.set_visible(pane_id, false);
    const auto find = [this](const char* id) { return pane_->GetElementById(id); };
    toolbar_ = find("timeline-toolbar");
    empty_ = find("timeline-empty");
    body_ = find("timeline-body");
    corner_ = find("timeline-corner");
    headers_ = find("timeline-headers");
    header_rows_ = find("timeline-header-rows");
    ruler_box_ = find("timeline-ruler-box");
    rows_box_ = find("timeline-rows-box");
    readout_ = find("timeline-frame");
    picker_ = find("timeline-sequence");
    play_ = find("timeline-play");
    loop_ = find("timeline-loop");
    pane_->AddEventListener("click", this);
    pane_->AddEventListener("change", this);
}

void TimelineView::create_canvases() {
    ruler_ = std::make_unique<Canvas>(*ruler_box_, timeline_ruler_id);
    rows_ = std::make_unique<Canvas>(*rows_box_, timeline_canvas_id);
    for (auto* canvas : {ruler_.get(), rows_.get()}) {
        canvas->element()->SetProperty("width", "100%");
        canvas->element()->SetProperty("height", "100%");
    }
    // The rows canvas is the timeline's one keyboard focus target: the ruler takes neither Tab nor a press's focus.
    ruler_->element()->SetProperty("tab-index", "none");
    ruler_->element()->SetProperty("focus", "none");
    navigation_ = {};
    navigation_.drag_pans = false;
    rows_->set_view(view_);
    pushed_rows_ = pushed_clips_ = pushed_clips_outside_ = pushed_keys_ = pushed_outside_ = pushed_ruler_ =
        pushed_playhead_ = pushed_playhead_ruler_ = nullptr;
    selection_dirty_ = true;
    focus_signature_.clear();
    if (std::exchange(focus_pending_, false)) rows_->element()->Focus();
}

void TimelineView::destroy_canvases() {
    marquee_ = {};
    rows_.reset();
    ruler_.reset();
    navigation_ = {};
    focus_signature_.clear();
    if (std::exchange(focused_, false)) host_.set_focused(false);
}

void TimelineView::place(const Rect& bounds) {
    if (!pane_) return;
    if (!panes_.place(pane_id, bounds, context_.frame ? context_.frame->framebuffer_scale : 1.f)) return;
    panes_.set_visible(pane_id, true);
    placed_ = true;
    bounds_ = bounds;
    if (!rows_) create_canvases();
    lay_out();
}

void TimelineView::hide() {
    if (!pane_) return;
    panes_.set_visible(pane_id, false);
    placed_ = false;
    commands_.clear();
    destroy_canvases();
}

bool TimelineView::focus() {
    if (rows_ && rows_->element()) return rows_->element()->Focus();
    focus_pending_ = true;
    return true;
}

void TimelineView::lay_out() {
    auto* context = pane_->GetContext();
    ratio_ = context ? context->GetDensityIndependentPixelRatio() : 1.f;
    const float column = timeline_header_width * ratio_, ruler = timeline_ruler_height * ratio_;
    set_px(*corner_, Rml::PropertyId::Width, column);
    set_px(*corner_, Rml::PropertyId::Height, ruler);
    set_px(*headers_, Rml::PropertyId::Top, ruler);
    set_px(*headers_, Rml::PropertyId::Width, column);
    set_px(*ruler_box_, Rml::PropertyId::Left, column);
    set_px(*ruler_box_, Rml::PropertyId::Height, ruler);
    set_px(*rows_box_, Rml::PropertyId::Left, column);
    set_px(*rows_box_, Rml::PropertyId::Top, ruler);
    const auto& rows = layers_.rows().rows;
    const int count = header_rows_->GetNumChildren();
    for (int i = 0; i < count && i < static_cast<int>(rows.size()); ++i) {
        auto* row = header_rows_->GetChild(i);
        set_px(*row, Rml::PropertyId::Top, static_cast<float>(rows[static_cast<std::size_t>(i)].top) * ratio_);
        set_px(*row, Rml::PropertyId::Height, static_cast<float>(rows[static_cast<std::size_t>(i)].height) * ratio_);
    }
    set_px(*header_rows_, Rml::PropertyId::Top, -static_cast<float>(view_.origin.y) * ratio_);
}

void TimelineView::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const bool change = event.GetType() == "change";
    for (auto* element = event.GetTargetElement(); element && element != pane_; element = element->GetParentNode()) {
        const auto command = element->GetAttribute<Rml::String>("data-command", "");
        if (command.empty()) continue;
        if (change != (command == "sequence") || element->HasAttribute("disabled")) return;
        Command queued;
        queued.name = command;
        queued.row = element->GetAttribute<Rml::String>("data-row", "");
        if (change) queued.value = event.GetParameter<Rml::String>("value", "");
        queued.shift = event.GetParameter<bool>("shift_key", false);
        queued.ctrl = event.GetParameter<bool>("ctrl_key", false);
        commands_.push_back(std::move(queued));
        return;
    }
}

OperatorResult TimelineView::run(std::string_view id, const OperatorParams& params, bool select_created) {
    auto& operators = context_.operators;
    auto result = run_guarded(operators, [&] { return operators.run(id, params); }, context_.translate);
    if (result && select_created) {
        std::vector<std::string> created;
        for (const auto& object : result.created)
            if (context_.document.contains(object) && timeline_item_type(context_.document.type(object)))
                created.push_back(object);
        if (!created.empty()) host_.timeline_selection().replace(std::move(created));
    }
    host_.report(result);
    return result;
}

void TimelineView::apply(const Command& command) {
    const auto& document = context_.document;
    const auto& sequence = host_.current_sequence();
    if (const auto* action = command_action(command.name)) {
        host_.run_action(action);
        return;
    }
    if (command.name == "sequence") {
        host_.choose_sequence(command.value);
        picker_dirty_ = true;
        return;
    }
    if (command.name == "add-sequence") {
        // The new sequence becomes current first, which clears the timeline selection, and then holds what it made.
        const auto result = run(add_sequence_operator, {}, false);
        std::vector<std::string> created;
        for (const auto& object : result.created) {
            if (!document.contains(object)) continue;
            if (document.type(object) == sequence_type) host_.choose_sequence(object);
            else if (timeline_item_type(document.type(object))) created.push_back(object);
        }
        if (!created.empty()) host_.timeline_selection().replace(std::move(created));
        return;
    }
    if (sequence.empty()) return;
    if (command.name == "add-track") {
        run(add_track_operator, {{"sequence", sequence}}, true);
        return;
    }
    if (command.name == "add-clip") {
        // The last selected track of the current sequence, else its first track.
        std::string track;
        for (const auto& id : host_.timeline_selection().objects())
            if (document.contains(id) && document.type(id) == track_type && document.parent(id) == sequence)
                track = id;
        if (track.empty())
            for (const auto& child : document.children(sequence))
                if (document.type(child) == track_type) {
                    track = child;
                    break;
                }
        const auto& range = host_.playback().range();
        if (track.empty() || !range) {
            OperatorResult refused;
            refused.reason = text("Add a track first.");
            host_.report(std::move(refused));
            return;
        }
        // From the playhead to the range's end, and at least one frame long.
        const auto start = host_.playback().playhead();
        auto duration = range->start + range->duration - start;
        const auto frame = time_at(1, view_rate(host_.playback()));
        if (frame && duration < *frame) duration = *frame;
        run(add_clip_operator, {{"track", track}, {"start", start}, {"duration", duration}}, true);
        return;
    }
    const auto& rows = layers_.rows().rows;
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const TimelineRow& r) { return r.id == command.row; });
    if (row == rows.end()) return;
    if (command.name == "toggle") {
        if (!collapsed_.erase(row->id)) collapsed_.insert(row->id);
        scene_dirty_ = true;
        return;
    }
    if (command.name == "mute" && row->kind == TimelineRowKind::Track) {
        const auto* mute = stored<bool>(document, row->track, mute_property);
        run(set_track_mute_operator, {{"track", row->track}, {"mute", !(mute && *mute)}}, false);
        return;
    }
    if (command.name == "row") {
        if (row->kind == TimelineRowKind::Track) choose({row->track}, command.shift, command.ctrl);
        else if (document.contains(row->object)) context_.selection.select(row->object);
    }
}

void TimelineView::remove_from_selection(const std::vector<std::string>& members) {
    auto& selection = host_.timeline_selection();
    const std::unordered_set<std::string_view> gone(members.begin(), members.end());
    std::vector<std::string> kept;
    kept.reserve(selection.size());
    for (const auto& id : selection.objects())
        if (!gone.count(id)) kept.push_back(id);
    const std::string primary(selection.primary());
    selection.replace(std::move(kept), gone.count(primary) ? std::string() : primary);
}

void TimelineView::choose(const std::vector<std::string>& members, bool shift, bool ctrl) {
    auto& selection = host_.timeline_selection();
    if (ctrl) {
        const bool all = !members.empty() && std::all_of(members.begin(), members.end(),
            [&](const std::string& id) { return selection.contains(id); });
        if (all) remove_from_selection(members);
        else selection.add_all(members);
    } else if (shift) {
        selection.add_all(members);
    } else {
        selection.replace(members);
    }
}

void TimelineView::choose_item(const std::string& item, bool shift, bool ctrl) {
    const auto& members = layers_.scene().members;
    const auto found = members.find(item);
    if (found != members.end()) choose(found->second, shift, ctrl);
}

void TimelineView::seek_at(double frame, bool alt) {
    const auto& transport = host_.playback();
    const auto& range = transport.range();
    if (!range || !std::isfinite(frame)) return;
    const auto rate = view_rate(transport);
    const double first = frame_at(range->start, rate), last = frame_at(range->start + range->duration, rate);
    frame = std::min(std::max(frame, first), last);
    if (exact(rate) && !alt) {
        if (const auto time = frame_time(static_cast<std::int64_t>(std::llround(frame)), rate))
            return host_.seek(*time, true);
    }
    if (const auto time = time_at(frame, rate)) host_.seek(*time, false);
}

void TimelineView::move_item_focus(CanvasKey key) {
    auto& canvas = *rows_;
    std::string from(canvas.focused_item());
    if (from.empty()) {
        const auto& scene = layers_.scene();
        for (const auto* layer : {&scene.clips, &scene.keys, &scene.clips_outside, &scene.outside}) {
            for (const auto& item : **layer)
                if (!item.accessible_name.empty()) {
                    from = item.id;
                    break;
                }
            if (!from.empty()) break;
        }
        if (from.empty()) return;
        const auto first = canvas.neighbor(from, CanvasKey::Home);
        canvas.focus_item(first ? *first : from);
        return;
    }
    if (const auto next = canvas.neighbor(from, key)) canvas.focus_item(*next);
}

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
    if (event.ctrl && moves_focus(event.key)) return move_item_focus(event.key);
    if (const auto* action = transport_key_action(event.key)) {
        host_.run_action(action);
        return;
    }
    if (event.key == CanvasKey::Delete) {
        run(delete_timeline_items_operator, {}, false);
    } else if (event.key == CanvasKey::Escape) {
        if (marquee_.active) cancel_marquee();
        else host_.timeline_selection().clear();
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
        if (event.left) cancel_marquee();
        return;
    }
    if (stale_press(event, rows_stale_)) return;
    if (navigate_canvas(*rows_, navigation_, event)) {
        view_ = rows_->view();
        return;
    }
    switch (event.type) {
    case CanvasEventType::Down:
        cancel_marquee();
        if (event.button == 0 && event.item.empty()) {
            marquee_.start = marquee_.end = event.content;
            marquee_.shift = event.shift;
            marquee_.ctrl = event.ctrl;
            marquee_.armed = true;
        }
        break;
    case CanvasEventType::Drag:
        if (!marquee_.armed) break;
        marquee_.end = rows_->view().to_content(event.view);
        marquee_.active = true;
        show_marquee();
        break;
    case CanvasEventType::Up:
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
        if (event.button != 0) break;
        if (layers_.scene().members.count(event.item)) choose_item(event.item, event.shift, event.ctrl);
        else if (!event.shift && !event.ctrl) host_.timeline_selection().clear();
        break;
    case CanvasEventType::Activate: choose_item(event.item, event.shift, event.ctrl); break;
    case CanvasEventType::Key: key(event); break;
    default: break;
    }
}

void TimelineView::document_changed(const Document& document, const DocumentChange& change) {
    if (change.replaced) {
        collapsed_.clear();
        commands_.clear();
        cancel_marquee();
        // Queued input names items of the old document. Only keyboard focus carries over.
        for (auto* canvas : {rows_.get(), ruler_.get()}) {
            if (!canvas) continue;
            for (const auto& event : canvas->take_events())
                if (canvas == rows_.get() && event.type == CanvasEventType::Focus) {
                    if (focused_ != !event.left) host_.set_focused(!event.left);
                    focused_ = !event.left;
                }
        }
        view_.origin = {0, 0};
        rows_stale_ = ruler_stale_ = true;
        fit_pending_ = scene_dirty_ = picker_dirty_ = selection_dirty_ = true;
        return;
    }
    if (!scene_dirty_ && layers_.affected_by(document, change)) scene_dirty_ = true;
    if (picker_dirty_) return;
    for (const auto& touched : change.changes) {
        const bool listed = picker_signature_.find("\n" + touched.id + "\t") != std::string::npos;
        const bool named = std::find(touched.properties.begin(), touched.properties.end(), object_name_property) !=
            touched.properties.end();
        const bool root_sequence = document.contains(touched.id) && document.type(touched.id) == sequence_type &&
            document.parent(touched.id).empty();
        if ((listed && (touched.removed || touched.moved || named)) ||
                (root_sequence && (touched.created || touched.moved))) {
            picker_dirty_ = true;
            return;
        }
    }
}

void TimelineView::push(Canvas& canvas, std::string_view name, int order, const CanvasLayer& layer,
        CanvasLayer& pushed) {
    if (!layer || layer == pushed) return;
    canvas.set_layer(name, order, layer);
    pushed = layer;
    ++layer_pushes_;
}

void TimelineView::sync_headers() {
    const auto& document = context_.document;
    std::string signature;
    for (const auto& row : layers_.rows().rows) {
        const auto* mute = row.kind == TimelineRowKind::Track ? stored<bool>(document, row.track, mute_property) :
            nullptr;
        signature += row.id + '\t' + row.label + '\t' + char('0' + static_cast<int>(row.kind)) +
            (row.expandable ? (row.expanded ? 'e' : 'c') : '-') + (mute && *mute ? 'm' : '-') + '\n';
    }
    if (signature == header_signature_) return;
    header_signature_ = std::move(signature);
    std::string markup;
    for (const auto& row : layers_.rows().rows) {
        const auto id = escaped(row.id);
        const char* kind = row.kind == TimelineRowKind::Track ? "track" :
            row.kind == TimelineRowKind::Object ? "object" : "property";
        markup += std::string("<div class=\"timeline-row timeline-row-") + kind +
            "\" data-command=\"row\" data-row=\"" + id + "\">";
        if (row.expandable) {
            const auto label = escaped(text(row.expanded ? "Collapse" : "Expand"));
            markup += "<button class=\"timeline-disclosure\" data-command=\"toggle\" data-row=\"" + id + "\" title=\"" +
                label + "\" aria-label=\"" + label + "\" aria-expanded=\"" + (row.expanded ? "true" : "false") +
                "\">" + glyph(row.expanded ? expanded_glyph : collapsed_glyph) + "</button>";
        } else {
            markup += "<span class=\"timeline-disclosure\"></span>";
        }
        markup += "<span class=\"timeline-row-label\">" + escaped(row.label) + "</span>";
        if (row.kind == TimelineRowKind::Track) {
            const auto* mute = stored<bool>(document, row.track, mute_property);
            const bool muted = mute && *mute;
            const auto label = escaped(text("Mute Track"));
            markup += std::string("<button class=\"timeline-mute") + (muted ? " checked" : "") +
                "\" data-command=\"mute\" data-row=\"" + id + "\" title=\"" + label + "\" aria-label=\"" + label +
                "\" aria-pressed=\"" + (muted ? "true" : "false") + "\">" + glyph(muted ? muted_glyph : unmuted_glyph) +
                "</button>";
        }
        markup += "</div>";
    }
    header_rows_->SetInnerRML(markup);
    ++header_builds_;
    lay_out();
}

void TimelineView::sync_picker() {
    picker_dirty_ = false;
    const auto& document = context_.document;
    std::string signature = "\n";
    std::vector<std::pair<std::string, std::string>> sequences;
    for (const auto& root : document.roots()) {
        if (document.type(root) != sequence_type) continue;
        const auto* name = stored<std::string>(document, root, object_name_property);
        sequences.emplace_back(root, name && !name->empty() ? *name : root);
        signature += root + '\t' + sequences.back().second + '\n';
    }
    auto* select = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(picker_);
    if (!select) return;
    updating_ = true;
    if (signature != picker_signature_) {
        select->RemoveAll();
        for (const auto& [id, name] : sequences) select->Add(escaped(name), id);
        picker_signature_ = std::move(signature);
    }
    if (select->GetValue() != host_.current_sequence()) select->SetValue(host_.current_sequence());
    updating_ = false;
}

void TimelineView::sync_toolbar() {
    const auto& transport = host_.playback();
    const bool empty = host_.current_sequence().empty();
    if (shown_empty_ != empty) {
        set_shown(*toolbar_, !empty);
        set_shown(*body_, !empty);
        set_shown(*empty_, empty);
        shown_empty_ = empty;
    }
    if (shown_playing_ != transport.playing()) {
        const bool playing = transport.playing();
        const auto label = text(playing ? "Pause" : "Play");
        play_->SetInnerRML(glyph(playing ? pause_glyph : play_glyph));
        play_->SetAttribute("title", label);
        play_->SetAttribute("aria-label", label);
        shown_playing_ = playing;
    }
    if (shown_loop_ != transport.loop()) {
        loop_->SetClass("checked", transport.loop());
        loop_->SetAttribute("aria-pressed", transport.loop() ? "true" : "false");
        shown_loop_ = transport.loop();
    }
    auto readout = frame_readout(transport);
    if (readout != readout_text_) {
        readout_->SetInnerRML(escaped(readout));
        readout_text_ = std::move(readout);
    }
}

void TimelineView::sync_focus() {
    auto& canvas = *rows_;
    const std::string item = focused_ ? std::string(canvas.focused_item()) : std::string();
    const auto bounds = item.empty() ? std::nullopt : canvas.item_bounds(item);
    std::string signature;
    if (bounds) {
        char buffer[128];
        std::snprintf(buffer, sizeof buffer, "\t%.9g\t%.9g\t%.9g\t%.9g", bounds->x, bounds->y, bounds->width,
            bounds->height);
        signature = item + buffer;
    }
    if (signature == focus_signature_) return;
    focus_signature_ = signature;
    if (!bounds) {
        canvas.remove_layer(focus_layer);
        return;
    }
    const auto& view = canvas.view();
    CanvasItem highlight;
    highlight.id = "focus";
    highlight.shape = CanvasShape::Rect;
    highlight.points = {view.to_content({bounds->x - focus_inset, bounds->y - focus_inset}),
        view.to_content({bounds->x + bounds->width + focus_inset, bounds->y + bounds->height + focus_inset})};
    highlight.style.stroke = "focusBorder";
    highlight.hit_testable = false;
    canvas.set_layer(focus_layer, focus_order,
        std::make_shared<const std::vector<CanvasItem>>(std::vector<CanvasItem>{std::move(highlight)}));
}

void TimelineView::clamp_view() {
    const double height = rows_ ? rows_->view_size().y : 0;
    const double limit = std::max(0.0, layers_.rows().height - height);
    view_.origin.y = std::min(std::max(view_.origin.y, 0.0), limit);
}

void TimelineView::sync() {
    const auto& document = context_.document;
    const auto& sequence = host_.current_sequence();
    if (sequence != sequence_) {
        sequence_ = sequence;
        view_.origin.y = 0;
        fit_pending_ = scene_dirty_ = picker_dirty_ = true;
        cancel_marquee();
    }
    if (scene_dirty_) {
        layers_.update(document, sequence_, collapsed_, {}, context_.translate);
        scene_dirty_ = false;
        selection_dirty_ = true;
        sync_headers();
    }
    auto& rows = *rows_;
    auto& ruler = *ruler_;
    const auto& scene = layers_.scene();
    push(rows, timeline_rows_layer, timeline_rows_order, scene.rows, pushed_rows_);
    push(rows, timeline_clips_layer, timeline_clips_order, scene.clips, pushed_clips_);
    push(rows, timeline_clips_outside_layer, timeline_clips_outside_order, scene.clips_outside,
        pushed_clips_outside_);
    push(rows, timeline_keys_layer, timeline_keys_order, scene.keys, pushed_keys_);
    push(rows, timeline_outside_layer, timeline_outside_order, scene.outside, pushed_outside_);
    if (picker_dirty_) sync_picker();
    const auto& selection = host_.timeline_selection();
    if (selection_dirty_ || selection.revision() != selection_revision_) {
        rows.set_selection(scene.selected_items(selection));
        selection_revision_ = selection.revision();
        selection_dirty_ = false;
    }
    const auto& transport = host_.playback();
    const auto rate = view_rate(transport);
    if (fit_pending_ && transport.range() && rows.view_size().x > 0) {
        const auto& range = *transport.range();
        const double first = frame_at(range.start, rate), last = frame_at(range.start + range.duration, rate);
        if (last > first) {
            view_.scale_x = std::min(std::max(rows.view_size().x / (last - first), canvas_min_scale),
                canvas_max_scale);
            view_.origin.x = first;
        }
        fit_pending_ = false;
    }
    clamp_view();
    if (!same_view(rows.view(), view_)) rows.set_view(view_);
    const CanvasView ruler_view{{view_.origin.x, 0}, view_.scale_x, 1};
    if (!same_view(ruler.view(), ruler_view)) ruler.set_view(ruler_view);
    TimeAxis axis;
    axis.first_frame = view_.origin.x;
    axis.frames_per_dp = 1 / view_.scale_x;
    axis.width = static_cast<float>(ruler.view_size().x);
    layers_.set_ruler(axis, static_cast<double>(rate.numerator) / static_cast<double>(rate.denominator));
    push(ruler, timeline_ruler_layer, timeline_ruler_order, layers_.ruler(), pushed_ruler_);
    const double frame = frame_at(transport.playhead(), rate);
    if (std::isfinite(frame)) {
        layers_.set_playhead(frame, std::max(layers_.rows().height, view_.origin.y + rows.view_size().y));
        push(rows, timeline_playhead_layer, timeline_playhead_order, layers_.playhead(), pushed_playhead_);
        push(ruler, timeline_playhead_layer, timeline_playhead_order, layers_.playhead(), pushed_playhead_ruler_);
    }
    if (auto* context = pane_->GetContext(); context && context->GetDensityIndependentPixelRatio() != ratio_)
        lay_out();
    set_px(*header_rows_, Rml::PropertyId::Top, -static_cast<float>(view_.origin.y) * ratio_);
    sync_toolbar();
    sync_focus();
}

TimelineView::Shown TimelineView::shown() const {
    Shown now;
    now.builds = layers_.builds();
    now.selection = selection_revision_;
    now.layer_pushes = layer_pushes_;
    now.header_builds = header_builds_;
    now.rows = view_;
    if (ruler_) now.ruler = ruler_->view();
    now.playhead = host_.playback().playhead();
    now.sequence = sequence_;
    now.focused_item = focus_signature_;
    now.readout = readout_text_;
    now.focused = focused_;
    now.playing = host_.playback().playing();
    now.loop = host_.playback().loop();
    now.empty = shown_empty_.value_or(true);
    now.marquee = marquee_.active;
    now.ratio = ratio_;
    now.bounds = bounds_;
    return now;
}

bool TimelineView::tick() {
    if (!rows_ || !placed_) {
        commands_.clear();
        return false;
    }
    for (const auto& command : std::exchange(commands_, {})) apply(command);
    // A command can hide the pane through a listener, which destroys the canvases.
    if (rows_)
        for (const auto& event : ruler_->take_events()) ruler_event(event);
    if (rows_)
        for (const auto& event : rows_->take_events()) rows_event(event);
    if (!rows_) return true;
    sync();
    auto now = shown();
    const auto& was = shown_;
    const bool changed = !(now.builds.rows == was.builds.rows && now.builds.clips == was.builds.clips &&
        now.builds.clips_outside == was.builds.clips_outside && now.builds.keys == was.builds.keys &&
        now.builds.outside == was.builds.outside && now.builds.ruler == was.builds.ruler &&
        now.builds.playhead == was.builds.playhead && now.selection == was.selection &&
        now.layer_pushes == was.layer_pushes && now.header_builds == was.header_builds &&
        same_view(now.rows, was.rows) && same_view(now.ruler, was.ruler) && now.playhead == was.playhead &&
        now.sequence == was.sequence && now.focused_item == was.focused_item && now.readout == was.readout &&
        now.focused == was.focused && now.playing == was.playing && now.loop == was.loop &&
        now.empty == was.empty && now.marquee == was.marquee && now.ratio == was.ratio &&
        now.bounds.x == was.bounds.x && now.bounds.y == was.bounds.y && now.bounds.width == was.bounds.width &&
        now.bounds.height == was.bounds.height);
    shown_ = std::move(now);
    return changed;
}

void TimelineView::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    if (!rows_ || !placed_) return;
    rows_->describe_accessibility(frame, "", framebuffer_scale);
}

bool TimelineView::handle_accessibility(const AccessibilityRequest& request) {
    if (!rows_ || !placed_) return false;
    if (!rows_->handle_accessibility(request)) return false;
    const auto prefix = std::string("host/canvas/") + timeline_canvas_id + "/item/";
    if (request.id.compare(0, prefix.size(), prefix) != 0) return true;
    const auto& members = layers_.scene().members;
    const auto found = members.find(request.id.substr(prefix.size()));
    if (found == members.end()) return true;
    auto& selection = host_.timeline_selection();
    switch (request.action) {
    case AccessibleAction::Select: selection.replace(found->second); break;
    case AccessibleAction::AddSelection: selection.add_all(found->second); break;
    case AccessibleAction::RemoveSelection: remove_from_selection(found->second); break;
    default: break;
    }
    return true;
}

}
