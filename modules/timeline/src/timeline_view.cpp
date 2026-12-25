#include "timeline_view_helpers.hpp"

#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace timeline_view_detail;

TimelineView::TimelineView(ModuleContext& context, TimelineViewHost& host) : context_(context), host_(host) {
    build();
}

TimelineView::~TimelineView() {
    // The module that owns the view may be going too, so the view tells it nothing.
    rows_.reset();
    ruler_.reset();
    // The host may have destroyed the content document, and the pane's listeners with it.
    if (auto* pane = panes_.element(pane_id)) {
        pane->RemoveEventListener("click", this);
        pane->RemoveEventListener("change", this);
        pane->RemoveEventListener("mousescroll", this);
        if (auto* headers = pane->GetElementById("timeline-headers")) headers->RemoveEventListener("keydown", this);
        if (auto* strip = pane->GetElementById("timeline-strip")) {
            strip->RemoveEventListener("change", this);
            strip->RemoveEventListener("blur", this, true);
            strip->RemoveEventListener("keydown", this, true);
        }
    }
    panes_.clear();
}

void TimelineView::set_row_metrics(TimelineRowMetrics metrics) {
    if (!(metrics.track_dp > 0.f) || !(metrics.row_dp > 0.f)) return;
    if (metrics.track_dp == row_metrics_.track_dp && metrics.row_dp == row_metrics_.row_dp) return;
    row_metrics_ = metrics;
    header_geometry_dirty_ = true;
    scene_dirty_ = true;
    if (pane_ && placed_) lay_out();
}

bool TimelineView::alive() {
    if (pane_ && panes_.element(pane_id) == pane_) return true;
    if (!pane_) return false;
    pane_ = toolbar_ = empty_ = body_ = corner_ = headers_ = header_rows_ = ruler_box_ = rows_box_ = readout_ =
        picker_ = play_ = loop_ = strip_ = strip_caption_ = strip_fields_ = nullptr;
    buttons_.clear();
    strip_choice_ = {};
    strip_key_.clear();
    strip_playhead_key_.clear();
    strip_form_.clear();
    strip_caption_text_.clear();
    strip_shown_.clear();
    strip_refused_.clear();
    strip_visible_ = false;
    strip_dirty_ = true;
    placed_ = false;
    commands_.clear();
    destroy_canvases();
    return false;
}

std::string TimelineView::text(std::string_view english) const {
    return translated(context_.translate, english);
}

void TimelineView::build() {
    if (!context_.content) return;
    std::string markup = "<div id=\"timeline-toolbar\" class=\"timeline-toolbar\">";
    markup += icon_button("timeline-first", "first", {}, first_frame_glyph);
    markup += icon_button("timeline-previous", "previous", {}, previous_frame_glyph);
    markup += icon_button("timeline-play", "play", {}, play_glyph);
    markup += icon_button("timeline-next", "next", {}, next_frame_glyph);
    markup += icon_button("timeline-last", "last", {}, last_frame_glyph);
    markup += icon_button("timeline-loop", "loop", {}, loop_glyph);
    markup += "<span id=\"timeline-frame\" class=\"timeline-frame\"></span>";
    markup += "<select id=\"timeline-sequence\" class=\"timeline-sequence\" data-command=\"sequence\">"
        "</select>";
    markup += icon_button("timeline-new-sequence", "add-sequence", {}, add_glyph);
    markup += text_button("timeline-add-track", "add-track", {});
    markup += text_button("timeline-add-clip", "add-clip", {});
    markup += "</div><div id=\"timeline-empty\" class=\"timeline-empty\"><span class=\"timeline-empty-text\">"
        "</span>" + text_button("timeline-add-sequence", "add-sequence", {}) + "</div>";
    markup += "<div id=\"timeline-body\" class=\"timeline-body\"><div id=\"timeline-corner\" class=\"timeline-corner\">"
        "</div><div id=\"timeline-headers\" class=\"timeline-headers\"><div id=\"timeline-header-rows\" "
        "class=\"timeline-header-rows\"></div></div><div id=\"timeline-ruler-box\" class=\"timeline-ruler\"></div>"
        "<div id=\"timeline-rows-box\" class=\"timeline-rows\"></div></div>";
    markup += "<div id=\"timeline-strip\" class=\"timeline-strip\"><span id=\"timeline-strip-caption\" "
        "class=\"timeline-strip-caption\"></span><div id=\"timeline-strip-fields\" class=\"timeline-strip-fields\">"
        "</div></div>";
    pane_ = panes_.create(pane_id, *context_.content, markup, PaneOverflow::Auto);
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
    strip_ = find("timeline-strip");
    strip_caption_ = find("timeline-strip-caption");
    strip_fields_ = find("timeline-strip-fields");
    set_shown(*strip_, false);
    const std::pair<const char*, const char*> actions[] = {{"timeline-first", first_frame_action},
        {"timeline-previous", previous_frame_action}, {"timeline-play", play_pause_action},
        {"timeline-next", next_frame_action}, {"timeline-last", last_frame_action}, {"timeline-loop", loop_action}};
    for (const auto& [id, action] : actions) {
        ActionButton button;
        button.element = find(id);
        button.action = action;
        buttons_.push_back(std::move(button));
    }
    translate_controls();
    pane_->AddEventListener("click", this);
    pane_->AddEventListener("change", this);
    pane_->AddEventListener("mousescroll", this);
    headers_->AddEventListener("keydown", this);
    // A field's blur reaches only the field, and a text field's keys stop there, so the strip hears both on the way
    // down.
    strip_->AddEventListener("change", this);
    strip_->AddEventListener("blur", this, true);
    strip_->AddEventListener("keydown", this, true);
}

void TimelineView::translate_controls() {
    language_ = language_revision();
    const auto name = [&](Rml::Element* element, std::string_view english, bool tooltip) {
        const auto label = text(english);
        element->SetAttribute("aria-label", label);
        if (tooltip) element->SetAttribute("title", label);
        return label;
    };
    const auto caption = [&](const char* id, std::string_view english) {
        pane_->GetElementById(id)->SetInnerRML(escaped(text(english)));
    };
    // In the order build() registers the buttons.
    constexpr const char* actions[] = {message("First Frame"), message("Previous Frame"), message("Play"),
        message("Next Frame"), message("Last Frame"), message("Loop Playback")};
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        auto& button = buttons_[i];
        button.label = name(button.element, actions[i], true);
        button.shown_title = button.label;
    }
    // The next sync names the play button for the transport's state.
    shown_playing_.reset();
    name(readout_, message("Frame"), false);
    name(picker_, message("Sequence"), false);
    name(pane_->GetElementById("timeline-new-sequence"), message("Add Sequence"), true);
    caption("timeline-add-track", message("Add Track"));
    caption("timeline-add-clip", message("Add Clip"));
    caption("timeline-add-sequence", message("Add Sequence"));
    empty_->GetFirstChild()->SetInnerRML(escaped(text(message("No sequence yet."))));
    scene_dirty_ = strip_dirty_ = true;
    header_signature_.clear();
    strip_form_.clear();
    strip_playhead_key_.clear();
}

void TimelineView::create_canvases() {
    ++canvas_generation_;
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
    focus_box_.reset();
    focus_item_.clear();
    if (std::exchange(focus_pending_, false)) focus();
}

void TimelineView::destroy_canvases() {
    ++canvas_generation_;
    marquee_ = {};
    // The main layers were built without the dragged items, and the next canvases get them back.
    if (drag_.active) scene_dirty_ = true;
    drag_ = {};
    pointer_.reset();
    resize_cursor_ = false;
    rows_.reset();
    ruler_.reset();
    navigation_ = {};
    focus_signature_.clear();
    drop_menu();
    if (std::exchange(focused_, false)) host_.set_focused(false);
}

void TimelineView::place(const Rect& bounds) {
    if (!alive()) return;
    if (!panes_.place(pane_id, bounds, context_.frame ? context_.frame->framebuffer_scale : 1.f)) return;
    panes_.set_visible(pane_id, true);
    placed_ = true;
    bounds_ = bounds;
    if (!rows_) create_canvases();
    if (language_ != language_revision()) translate_controls();
    // Undo or redo can change the focus target before the host snapshots its context keys.
    sync_empty_state();
    lay_out();
}

void TimelineView::measure() {
    // The rows canvas fills the pane below the toolbar and the ruler, right of the header column. Its size is known
    // here, from the pane's bounds, before the content's layout has placed the canvas.
    const float scale = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    const double width = bounds_.width * scale / ratio_, height = bounds_.height * scale / ratio_;
    const float toolbar = design_metric(*pane_, "--size-header");
    const float row_scale = std::max(1.f, design_metric(*pane_, "--line-row") / row_metrics_.row_dp);
    const float ruler_dp = std::max(timeline_ruler_height, design_metric(*pane_, "--size-row"));
    const double available = height - toolbar - ruler_dp;
    const auto overflows = [&](double strip) { return (row_metrics_.track_dp * row_scale + strip - available) * ratio_ > 0.5; };
    double strip = strip_visible_ ? toolbar : 0;
    const bool editing = strip_visible_ && !strip_shown_.empty();
    if (editing) {
        // Keep a handle pair's four coordinates together on a second line before breaking individual fields.
        // The canvas needs that line's height before RmlUi runs flex layout, including on the first edit.
        const float tab = design_metric(*pane_, "--size-editor-tab");
        const float gap = design_metric(*pane_, "--space-3");
        const float caption = 2 * tab;
        const float choice = tab + design_metric(*pane_, "--size-tab-min");
        const float pair = 2 * tab + gap;
        const float parameters = pair + gap + choice;
        const bool bezier = strip_shown_.size() > key_parameters;
        const float handles = 2 * pair + gap;
        const float group = bezier ? std::max(parameters, handles) : parameters;
        const float pitch = design_metric(*pane_, "--size-control") + design_metric(*pane_, "--space-2");
        strip_->SetClass("editing", true);
        set_px(*strip_caption_, Rml::PropertyId::FlexBasis, caption * ratio_);
        set_px(*strip_fields_, Rml::PropertyId::FlexBasis, group * ratio_);
        set_px(*strip_fields_->GetChild(2), Rml::PropertyId::FlexBasis, choice * ratio_);
        if (bezier) set_px(*strip_fields_->GetLastChild(), Rml::PropertyId::FlexBasis, handles * ratio_);
        const auto strip_height = [&](double room) {
            room -= 2 * gap;
            int extra = 0;
            if (room >= caption + gap + group) room -= caption + gap;
            else ++extra;
            if (room < parameters) extra += room >= pair ? 1 : 2;
            if (bezier && room < parameters + gap + handles)
                extra += room >= handles ? 1 : room >= pair ? 2 : 4;
            return toolbar + static_cast<float>(extra) * pitch;
        };
        strip = strip_height(width);
        if (overflows(strip)) strip = strip_height(width - design_metric(*pane_, "--size-scrollbar"));
        set_px(*strip_, Rml::PropertyId::Height, static_cast<float>(strip) * ratio_);
    } else if (strip_->IsClassSet("editing")) {
        strip_->SetClass("editing", false);
        strip_->RemoveProperty(Rml::PropertyId::Height);
        strip_caption_->RemoveProperty(Rml::PropertyId::FlexBasis);
        strip_fields_->RemoveProperty(Rml::PropertyId::FlexBasis);
    }
    // The pane scrolls rather than letting its two fixed bars squeeze the canvases out of existence.
    // Match RmlUi's half-pixel overflow threshold so the very first fit excludes the scrollbar.
    const double scrollbar = overflows(strip) ? design_metric(*pane_, "--size-scrollbar") : 0;
    const double header_dp = std::min<double>(timeline_header_width, std::max(0.0, width * 0.45));
    rows_size_ = {std::max(0.0, width - header_dp - scrollbar),
        std::max(double(row_metrics_.track_dp * row_scale), available - strip)};
}

void TimelineView::hide() {
    if (!alive()) return;
    // The strip's queued drafts and a focused one commit as a blur would, in the next tick; the rest of the queued
    // input goes. Only an edit is held, judged while the strip still shows what it showed.
    for (auto& command : std::exchange(commands_, {})) {
        if (command.name != "strip") continue;
        const auto shown = strip_shown_.find(command.row);
        if (command.target == strip_key_ && shown != strip_shown_.end() && shown->second != command.value)
            held_drafts_.push_back(std::move(command));
    }
    if (auto draft = focused_draft()) held_drafts_.push_back(std::move(*draft));
    panes_.set_visible(pane_id, false);
    placed_ = false;
    destroy_canvases();
}

bool TimelineView::focus() {
    if (!alive()) return false;
    if (!rows_ || !rows_->element()) {
        focus_pending_ = true;
        return true;
    }
    const bool has_rows = !host_.current_sequence().empty();
    auto* target = has_rows ? rows_->element() : empty_->GetElementById("timeline-add-sequence");
    if (!target || !target->Focus()) return false;
    // A canvas event can arrive a tick later. Publish the new keyboard owner in this frame.
    if (focused_ != has_rows) host_.set_focused(has_rows);
    focused_ = has_rows;
    return true;
}

void TimelineView::lay_out() {
    auto* context = pane_->GetContext();
    const float ratio = context ? context->GetDensityIndependentPixelRatio() : 1.f;
    if (ratio_ != ratio) header_geometry_dirty_ = true;
    ratio_ = ratio;
    const float row_scale = std::max(1.f, design_metric(*pane_, "--line-row") / row_metrics_.row_dp);
    if (view_.scale_y != row_scale) {
        view_.scale_y = row_scale;
        header_geometry_dirty_ = true;
    }
    const float scale = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    const double width = bounds_.width * scale / ratio_;
    const float header_dp = std::min(timeline_header_width, std::max(0.f, static_cast<float>(width * 0.45)));
    const float ruler_dp = std::max(timeline_ruler_height, design_metric(*pane_, "--size-row"));
    const float column = header_dp * ratio_, ruler = ruler_dp * ratio_;
    set_px(*body_, Rml::PropertyId::MinHeight, (ruler_dp + row_metrics_.track_dp * row_scale) * ratio_);
    set_px(*corner_, Rml::PropertyId::Width, column);
    set_px(*corner_, Rml::PropertyId::Height, ruler);
    set_px(*headers_, Rml::PropertyId::Top, ruler);
    set_px(*headers_, Rml::PropertyId::Width, column);
    set_px(*ruler_box_, Rml::PropertyId::Left, column);
    set_px(*ruler_box_, Rml::PropertyId::Height, ruler);
    set_px(*rows_box_, Rml::PropertyId::Left, column);
    set_px(*rows_box_, Rml::PropertyId::Top, ruler);
    if (header_geometry_dirty_) {
        const auto& rows = layers_.rows().rows;
        const int count = header_rows_->GetNumChildren();
        for (int i = 0; i < count && i < static_cast<int>(rows.size()); ++i) {
            auto* row = header_rows_->GetChild(i);
            set_px(*row, Rml::PropertyId::Top, static_cast<float>(rows[static_cast<std::size_t>(i)].top * view_.scale_y) * ratio_);
            set_px(*row, Rml::PropertyId::Height, static_cast<float>(rows[static_cast<std::size_t>(i)].height * view_.scale_y) * ratio_);
        }
        header_geometry_dirty_ = false;
    }
    set_px(*header_rows_, Rml::PropertyId::Top, -static_cast<float>(view_.origin.y * view_.scale_y) * ratio_);
    measure();
}

void TimelineView::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    if (strip_ && event.GetCurrentElement() == strip_) return strip_event(event);
    if (event.GetType() == "keydown") {
        // Delete on a focused header row deletes the timeline selection, as on the rows canvas.
        if (event.GetParameter<int>("key_identifier", 0) != Rml::Input::KI_DELETE) return;
        Command queued;
        queued.name = "delete";
        commands_.push_back(std::move(queued));
        event.StopPropagation();
        return;
    }
    if (event.GetType() == "mousescroll") {
        // A wheel over the header column pans the rows, which the column follows.
        for (auto* element = event.GetTargetElement(); element && element != pane_; element = element->GetParentNode())
            if (element == headers_) {
                Command queued;
                queued.name = "wheel";
                queued.wheel = event.GetParameter<float>("wheel_delta_y", 0.f);
                queued.ctrl = event.GetParameter<bool>("ctrl_key", false);
                commands_.push_back(std::move(queued));
                event.StopPropagation();
                return;
            }
        return;
    }
    const bool change = event.GetType() == "change";
    for (auto* element = event.GetTargetElement(); element && element != pane_; element = element->GetParentNode()) {
        const auto command = element->GetAttribute<Rml::String>("data-command", "");
        if (command.empty()) continue;
        if (change != (command == "sequence") || element->HasAttribute("disabled")) return;
        Command queued;
        queued.name = command;
        if (queued.at_playhead()) queued.target = strip_playhead_key_;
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
    if (command.name == "wheel") {
        if (!command.ctrl) view_.origin.y += command.wheel * navigation_.wheel_step / view_.scale_y;
        return;
    }
    if (command.name == "delete") {
        run(delete_timeline_items_operator, {}, false);
        return;
    }
    if (command.name == "strip") {
        // The next sync shows the document's values again, so a field left with a refused draft gets its value back.
        strip_dirty_ = true;
        const auto shown = strip_shown_.find(command.row);
        // Only an edit commits: the strip's own text can be older than the document, as right after an undo.
        if (command.target != strip_key_ || shown == strip_shown_.end() || shown->second == command.value) return;
        commit_strip(command.target, command.row, command.value);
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
        // The last selected track of the current sequence, else the top one, its last track.
        std::string track;
        for (const auto& id : host_.timeline_selection().objects())
            if (document.contains(id) && document.type(id) == track_type && document.parent(id) == sequence)
                track = id;
        if (track.empty())
            for (const auto& child : document.children(sequence))
                if (document.type(child) == track_type) track = child;
        const auto& range = host_.playback().range();
        if (track.empty() || !range) {
            OperatorResult refused;
            refused.reason = text(message("Add a track first."));
            host_.report(std::move(refused));
            return;
        }
        // From the playhead to the range's end, including a remainder shorter than a frame.
        const auto start = host_.playback().playhead();
        const auto duration = range->start + range->duration - start;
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

void TimelineView::choose(const std::vector<std::string>& candidates, bool shift, bool ctrl) {
    // An item's members come from the scene of the last sync, which a run earlier in the same tick can have outdated.
    const auto& document = context_.document;
    std::vector<std::string> members;
    members.reserve(candidates.size());
    for (const auto& id : candidates)
        if (document.contains(id)) members.push_back(id);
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
    if (has_exact_rate(transport) && !alt) {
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
        // Without a focused item, End takes the last item and every other key the first.
        const auto end = canvas.neighbor(from, key == CanvasKey::End ? CanvasKey::End : CanvasKey::Home);
        if (end) from = *end;
        if (canvas.focus_item(from)) reveal(from);
        return;
    }
    if (const auto next = canvas.neighbor(from, key); next && canvas.focus_item(*next)) reveal(*next);
}

std::optional<TimelineView::ContentBox> TimelineView::item_box(std::string_view id) const {
    const auto& scene = layers_.scene();
    for (const auto* layer : {&scene.clips, &scene.keys, &scene.clips_outside, &scene.outside}) {
        if (!*layer) continue;
        for (const auto& item : **layer) {
            if (item.id != id || item.points.empty()) continue;
            ContentBox box{item.points[0].x, item.points[0].y, item.points[0].x, item.points[0].y};
            for (const auto& point : item.points) {
                box.left = std::min(box.left, point.x);
                box.right = std::max(box.right, point.x);
                box.top = std::min(box.top, point.y);
                box.bottom = std::max(box.bottom, point.y);
            }
            if (item.shape == CanvasShape::Marker) {
                const double half_x = item.size_dp / 2 / view_.scale_x, half_y = item.size_dp / 2 / view_.scale_y;
                box = {box.left - half_x, box.top - half_y, box.right + half_x, box.bottom + half_y};
            }
            return box;
        }
    }
    return {};
}

void TimelineView::reveal(std::string_view id) {
    // Pans just enough that the whole item and its highlight show, with a unit to spare for pixel snapping, so the
    // highlight and the published focus stay on screen.
    auto box = item_box(id);
    if (!box) return;
    const double margin_x = (focus_inset + 1) / view_.scale_x, margin_y = (focus_inset + 1) / view_.scale_y;
    *box = {box->left - margin_x, box->top - margin_y, box->right + margin_x, box->bottom + margin_y};
    const double width = rows_size_.x / view_.scale_x, height = rows_size_.y / view_.scale_y;
    if (box->left < view_.origin.x) view_.origin.x = box->left;
    else if (box->right > view_.origin.x + width) view_.origin.x = box->right - width;
    if (box->top < view_.origin.y) view_.origin.y = box->top;
    else if (box->bottom > view_.origin.y + height) view_.origin.y = box->bottom - height;
}

void TimelineView::apply_input() {
    input_applied_ = true;
    input_committed_ = input_skipped_ = false;
    for (const auto& held : std::exchange(held_drafts_, {})) {
        if (!context_.document.contains(held.target)) continue;
        commit_strip(held.target, held.row, held.value);
        input_committed_ = true;
    }
    if (!alive() || !rows_ || !placed_) {
        commands_.clear();
        input_skipped_ = true;
        return;
    }
    const auto generation = canvas_generation_;
    if (!pushed_rows_) {
        sync();
        if (canvas_generation_ != generation) return;
    }
    // A seek or selection can still be in a canvas queue. Resolve it before acting on the key the strip showed.
    const auto commands = std::exchange(commands_, {});
    const Command* quick = nullptr;
    for (const auto& command : commands) {
        if (command.at_playhead()) {
            if (!quick) quick = &command;
            continue;
        }
        apply(command);
        if (canvas_generation_ != generation) return;
    }
    for (const auto& event : ruler_->take_events()) {
        ruler_event(event);
        if (canvas_generation_ != generation) return;
    }
    for (const auto& event : rows_->take_events()) {
        rows_event(event);
        if (canvas_generation_ != generation) return;
    }
    if (!quick || quick->target.empty() || sequence_ != host_.current_sequence() || scene_dirty_ ||
            strip_scene_ != scene_updates_ || strip_revision_ != context_.document.revision() ||
            strip_selection_ != host_.timeline_selection().revision() ||
            quick->target != layers_.single_key_at(host_.playback().playhead()))
        return;
    if (quick->name == "edit-key") {
        host_.timeline_selection().select(quick->target);
        sync_strip(true);
    } else {
        run(delete_timeline_items_operator, {{"item", quick->target}}, false);
    }
}

bool TimelineView::tick() {
    if (!input_applied_) apply_input();
    input_applied_ = false;
    const bool committed = input_committed_;
    if (input_skipped_) return committed;
    if (!rows_) return true;
    sync();
    // Every size the sync reads comes from this frame's bounds, and the host updates its content after the tick, so
    // this frame draws all that the tick changed and needs no other. A menu raised in this tick asks for one frame,
    // so a host that takes requests before its ticks, in its dispatch, opens the menu in the next frame.
    const bool raised = menu_requests_ != asked_menu_requests_;
    asked_menu_requests_ = menu_requests_;
    return raised || committed;
}

void TimelineView::describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const {
    if (!rows_ || !placed_) return;
    rows_->describe_accessibility(frame, "", framebuffer_scale);
}

bool TimelineView::handle_accessibility(const AccessibilityRequest& request) {
    if (!rows_ || !placed_) return false;
    const auto prefix = std::string("host/canvas/") + timeline_canvas_id + "/item/";
    if (request.id.compare(0, prefix.size(), prefix) != 0) return rows_->handle_accessibility(request);
    sync_scene();
    const auto& members = layers_.scene().members;
    const auto found = members.find(request.id.substr(prefix.size()));
    if (found == members.end()) return true;
    if (!rows_->handle_accessibility(request)) return false;
    // The members come from the last sync, so the request goes through the document as it is now, as a click does.
    switch (request.action) {
    case AccessibleAction::Select: choose(found->second, false, false); break;
    case AccessibleAction::AddSelection: choose(found->second, true, false); break;
    case AccessibleAction::RemoveSelection: remove_from_selection(found->second); break;
    default: break;
    }
    return true;
}

} // namespace rmlui_visual
