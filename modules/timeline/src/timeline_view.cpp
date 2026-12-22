#include "timeline_view.hpp"

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/design_tokens.hpp>
#include <rmlui_visual/icons.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/scene.hpp>
#include <rmlui_visual/timeline.hpp>

#include "timeline_preview.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace rmlui_visual {

namespace {

constexpr auto pane_id = "timeline";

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
constexpr auto edit_glyph = "$(edit)";
constexpr auto delete_glyph = "$(delete)";

constexpr auto focus_layer = "focus";
constexpr auto marquee_layer = "marquee";
constexpr auto drag_layer = "drag";
constexpr int drag_order = 4, focus_order = 5, marquee_order = 6;
constexpr auto drag_prefix = "drag/";
// A bound beyond any delta between times within time_limit, for a drag that nothing stops.
constexpr Time unbounded{4 * time_limit};
constexpr float focus_inset = 2;   // dp
constexpr FrameRate fallback_rate{24, 1};

// key_fields lists the key's time, value and interpolation before the optional Bezier handles.
constexpr std::size_t key_parameters = 3;
constexpr const char* handle_labels[] = {message("In time"), message("In value"), message("Out time"),
    message("Out value")};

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

std::string icon_button(const char* id, const char* command, const std::string& label, const char* icon) {
    return std::string("<button id=\"") + id + "\" class=\"timeline-button has-icon\" data-command=\"" + command +
        "\" title=\"" + escaped(label) + "\" aria-label=\"" + escaped(label) + "\">" + glyph_markup(icon) + "</button>";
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

// Fills a translated pattern's field, such as {label}.
std::string filled(std::string pattern, std::string_view field, std::string_view value) {
    const auto at = pattern.find(field);
    if (at != std::string::npos) pattern.replace(at, field.size(), value);
    return pattern;
}

std::string with_label(std::string pattern, std::string_view label) {
    return filled(std::move(pattern), "{label}", label);
}

template <typename Value>
const Value* stored(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

std::string_view object_label(const Document& document, std::string_view id) {
    const auto* name = stored<std::string>(document, id, object_name_property);
    return name && !name->empty() ? std::string_view(*name) : id;
}

// The rate the scene draws frames at: the range's, or 24 fps when its parts are not both positive.
FrameRate view_rate(const Transport& transport) {
    const auto& range = transport.range();
    return range && range->rate.numerator > 0 && range->rate.denominator > 0 ? range->rate : fallback_rate;
}

bool has_exact_rate(const Transport& transport) {
    return transport.range() && exact(transport.range()->rate);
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

// A clip's window in sequence time and its offset, or nothing for a clip the scene does not draw.
struct ClipSpan {
    Time start, end, offset;
};

std::optional<ClipSpan> clip_span(const Document& document, std::string_view clip) {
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

std::string_view clip_of_key(const Document& document, std::string_view key) {
    if (!document.contains(key)) return {};
    const auto channel = document.parent(key);
    return channel.empty() ? std::string_view() : document.parent(channel);
}

// A key's sequence time, with its clip's window, or nothing for a key the scene does not draw where it lies.
std::optional<std::pair<Time, ClipSpan>> key_place(const Document& document, std::string_view key) {
    const auto span = clip_span(document, clip_of_key(document, key));
    const auto* time = span ? stored<Time>(document, key, time_property) : nullptr;
    if (!time || !within_time_limit(*time)) return std::nullopt;
    return std::make_pair(span->start + *time - span->offset, *span);
}

// The components that an object or property row animates: those of its track's channels that target the row's object,
// and for a property row that animate its property, each once, in the order their first channel comes.
std::vector<TimelineMenuTarget::Component> row_components(const Document& document, const TimelineRow& row,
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

Rml::ElementFormControl* form_control(Rml::Element* element) { return dynamic_cast<Rml::ElementFormControl*>(element); }

// Shows a draft in a control, keeping a caret or a selected range where the text allows, and a selection of the whole
// text whole.
void show_draft(Rml::ElementFormControl& control, const std::string& draft) {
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

}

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
    const float row_scale = std::max(1.f, design_metric(*pane_, "--line-row") / timeline_row_height);
    const float ruler_dp = std::max(timeline_ruler_height, design_metric(*pane_, "--size-row"));
    const double available = height - toolbar - ruler_dp;
    const auto overflows = [&](double strip) { return (timeline_track_height * row_scale + strip - available) * ratio_ > 0.5; };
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
        std::max(double(timeline_track_height * row_scale), available - strip)};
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
    const float row_scale = std::max(1.f, design_metric(*pane_, "--line-row") / timeline_row_height);
    if (view_.scale_y != row_scale) {
        view_.scale_y = row_scale;
        header_geometry_dirty_ = true;
    }
    const float scale = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    const double width = bounds_.width * scale / ratio_;
    const float header_dp = std::min(timeline_header_width, std::max(0.f, static_cast<float>(width * 0.45)));
    const float ruler_dp = std::max(timeline_ruler_height, design_metric(*pane_, "--size-row"));
    const float column = header_dp * ratio_, ruler = ruler_dp * ratio_;
    set_px(*body_, Rml::PropertyId::MinHeight, (ruler_dp + timeline_track_height * row_scale) * ratio_);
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
    // Pans just enough that the whole item and its highlight show, with a dp to spare for pixel snapping, so the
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

void TimelineView::document_changed(const Document& document, const DocumentChange& change) {
    if (change.replaced) {
        collapsed_.clear();
        commands_.clear();
        cancel_marquee();
        end_drag();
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
        drop_menu();
        held_drafts_.clear();
        // The strip's fields show the old document and their drafts go without a commit; a blur of the field that
        // goes is not heard.
        if (strip_ && strip_visible_) {
            updating_ = true;
            strip_fields_->SetInnerRML("");
            updating_ = false;
            set_shown(*strip_, false);
            strip_visible_ = false;
            if (pane_) measure();
        }
        show_strip_caption({}, {});
        strip_choice_ = {};
        strip_key_.clear();
        strip_playhead_key_.clear();
        strip_form_.clear();
        strip_shown_.clear();
        strip_refused_.clear();
        strip_dirty_ = true;
        // A new document can draw an item under a focused item's ID, which must not inherit the focus.
        if (rows_) rows_->clear_item_focus();
        fit_pending_ = scene_dirty_ = picker_dirty_ = selection_dirty_ = true;
        return;
    }
    if (menu_target_)
        for (const auto& touched : change.changes) {
            if (!touched.removed || document.contains(touched.id)) continue;
            const auto& watched = menu_target_->watched;
            if (std::find(watched.begin(), watched.end(), touched.id) == watched.end()) continue;
            drop_menu();
            break;
        }
    if ((drag_.active || !scene_dirty_) && layers_.affected_by(document, change)) {
        // A change under a drag can move or remove what it drags, so the drag ends without a commit, and says so.
        if (drag_.active) {
            end_drag();
            OperatorResult cancelled;
            cancelled.reason = text(message("The drag was cancelled because the timeline changed."));
            host_.report(std::move(cancelled));
        }
        scene_dirty_ = true;
    }
    if (picker_dirty_) return;
    for (const auto& touched : change.changes) {
        const bool listed = picker_sequences_.count(touched.id) != 0;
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
}

void TimelineView::sync_headers() {
    const auto& document = context_.document;
    std::vector<std::string> signature;
    for (const auto& row : layers_.rows().rows) {
        const auto* mute = row.kind == TimelineRowKind::Track ? stored<bool>(document, row.track, mute_property) :
            nullptr;
        signature.push_back(row.id);
        signature.push_back(row.label);
        signature.push_back(std::string{char('0' + static_cast<int>(row.kind)),
            row.expandable ? (row.expanded ? 'e' : 'c') : '-', mute && *mute ? 'm' : '-'});
    }
    if (signature == header_signature_) return;
    std::string focus_cmd, focus_row;
    if (auto* context = pane_->GetContext()) {
        auto* el = context->GetFocusElement();
        bool in_headers = false;
        for (auto* walk = el; walk; walk = walk->GetParentNode()) {
            if (walk == header_rows_) { in_headers = true; break; }
        }
        if (in_headers && el) {
            focus_cmd = el->GetAttribute<Rml::String>("data-command", "");
            focus_row = el->GetAttribute<Rml::String>("data-row", "");
        }
    }
    header_signature_ = std::move(signature);
    std::string markup;
    for (const auto& row : layers_.rows().rows) {
        const auto id = escaped(row.id);
        const char* kind = row.kind == TimelineRowKind::Track ? "track" :
            row.kind == TimelineRowKind::Object ? "object" : "property";
        markup += std::string("<div class=\"timeline-row timeline-row-") + kind +
            "\" data-command=\"row\" data-row=\"" + id + "\">";
        if (row.expandable) {
            const auto pattern = text(row.expanded ? message("Collapse {label}") : message("Expand {label}"));
            const auto label = escaped(with_label(pattern, row.label));
            markup += "<button class=\"timeline-disclosure has-icon\" data-command=\"toggle\" data-row=\"" + id +
                "\" title=\"" + label + "\" aria-label=\"" + label + "\" aria-expanded=\"" +
                (row.expanded ? "true" : "false") + "\">" +
                glyph_markup(row.expanded ? expanded_glyph : collapsed_glyph) + "</button>";
        } else {
            markup += "<span class=\"timeline-disclosure\"></span>";
        }
        // The label is the row's Tab stop: Enter or Space selects as a click on the row does, and Delete deletes.
        const auto label = escaped(row.label);
        markup += "<button class=\"timeline-row-label\" data-command=\"row\" data-row=\"" + id + "\" aria-label=\"" +
            label + "\">" + label + "</button>";
        if (row.kind == TimelineRowKind::Track) {
            const auto* mute = stored<bool>(document, row.track, mute_property);
            const bool muted = mute && *mute;
            const auto label = escaped(text(message("Mute Track")));
            markup += std::string("<button class=\"timeline-mute has-icon") + (muted ? " checked" : "") +
                "\" data-command=\"mute\" data-row=\"" + id + "\" title=\"" + label + "\" aria-label=\"" + label +
                "\" aria-pressed=\"" + (muted ? "true" : "false") + "\">" +
                glyph_markup(muted ? muted_glyph : unmuted_glyph) + "</button>";
        }
        markup += "</div>";
    }
    header_rows_->SetInnerRML(markup);
    header_geometry_dirty_ = true;
    lay_out();
    if (!focus_row.empty()) {
        Rml::Element* exact = nullptr;
        Rml::Element* fallback = nullptr;
        const int row_count = header_rows_->GetNumChildren();
        for (int i = 0; i < row_count && !exact; ++i) {
            auto* row = header_rows_->GetChild(i);
            const int child_count = row->GetNumChildren();
            for (int j = 0; j < child_count; ++j) {
                auto* btn = row->GetChild(j);
                if (btn->GetTagName() != "button") continue;
                if (btn->GetAttribute<Rml::String>("data-row", "") != focus_row) continue;
                const auto cmd = btn->GetAttribute<Rml::String>("data-command", "");
                if (cmd == focus_cmd) { exact = btn; break; }
                if (cmd == "row" && !fallback) fallback = btn;
            }
        }
        if (exact) exact->Focus(true);
        else if (fallback) fallback->Focus(true);
        else focus();
    }
}

void TimelineView::sync_picker() {
    picker_dirty_ = false;
    const auto& document = context_.document;
    std::vector<std::pair<std::string, std::string>> sequences;
    for (const auto& root : document.roots()) {
        if (document.type(root) != sequence_type) continue;
        sequences.emplace_back(root, object_label(document, root));
    }
    auto* select = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(picker_);
    if (!select) return;
    updating_ = true;
    if (sequences != picker_options_) {
        select->RemoveAll();
        picker_sequences_.clear();
        for (const auto& [id, name] : sequences) {
            select->Add(escaped(name), id);
            picker_sequences_.insert(id);
        }
        picker_options_ = std::move(sequences);
    }
    if (select->GetValue() != host_.current_sequence()) select->SetValue(host_.current_sequence());
    updating_ = false;
}

void TimelineView::sync_empty_state() {
    const bool empty = host_.current_sequence().empty();
    if (shown_empty_ == empty) return;
    set_shown(*toolbar_, !empty);
    set_shown(*body_, !empty);
    set_shown(*empty_, empty);
    shown_empty_ = empty;
    auto* focused = pane_->GetContext()->GetFocusElement();
    const auto descendant = [](const Rml::Element* element, const Rml::Element* root) {
        for (; element; element = element->GetParentNode()) if (element == root) return true;
        return false;
    };
    if (focused && (empty ? descendant(focused, pane_) && !descendant(focused, empty_) : descendant(focused, empty_))) focus();
}

void TimelineView::sync_toolbar() {
    // Input can create a sequence after placement.
    sync_empty_state();
    const auto& transport = host_.playback();
    if (shown_playing_ != transport.playing()) {
        const bool playing = transport.playing();
        auto& play = *std::find_if(buttons_.begin(), buttons_.end(),
            [](const ActionButton& button) { return std::string_view(button.action) == play_pause_action; });
        play.label = text(playing ? message("Pause") : message("Play"));
        play_->SetInnerRML(glyph_markup(playing ? pause_glyph : play_glyph));
        play_->SetAttribute("aria-label", play.label);
        shown_playing_ = playing;
    }
    // A disabled action's button says why in its tooltip, and takes no clicks.
    for (auto& button : buttons_) {
        const auto status = host_.action_status(button.action);
        if (button.shown_enabled != status.enabled) {
            button.element->SetPseudoClass("disabled", !status.enabled);
            if (status.enabled) button.element->RemoveAttribute("disabled");
            else button.element->SetAttribute("disabled", "disabled");
            button.element->SetAttribute("aria-disabled", status.enabled ? "false" : "true");
            button.shown_enabled = status.enabled;
        }
        const auto title = status.enabled ? std::string_view(button.label) : localize(status.disabled_reason);
        if (title != button.shown_title) {
            button.shown_title = title;
            button.element->SetAttribute("title", button.shown_title);
        }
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
    const auto item = focused_ ? canvas.focused_item() : std::string_view();
    const auto& builds = layers_.builds();
    const auto layers = builds.clips + builds.clips_outside + builds.keys + builds.outside;
    // The box comes from the item's own points, so it never waits for the canvas's layout; it is found again only
    // when the item, the scale or the item layers changed.
    if (item != focus_item_ || view_.scale_x != focus_scale_x_ || view_.scale_y != focus_scale_y_ ||
            layers != focus_layers_) {
        focus_item_ = std::string(item);
        focus_scale_x_ = view_.scale_x;
        focus_scale_y_ = view_.scale_y;
        focus_layers_ = layers;
        focus_box_ = item.empty() ? std::nullopt : item_box(item);
    }
    auto box = focus_box_;
    if (box) {
        const double inset_x = focus_inset / view_.scale_x, inset_y = focus_inset / view_.scale_y;
        box->left -= inset_x;
        box->right += inset_x;
        box->top -= inset_y;
        box->bottom += inset_y;
    }
    std::string signature;
    if (box) {
        char buffer[128];
        std::snprintf(buffer, sizeof buffer, "\t%.17g\t%.17g\t%.17g\t%.17g", box->left, box->top,
            box->right, box->bottom);
        signature = focus_item_ + buffer;
    }
    if (signature == focus_signature_) return;
    focus_signature_ = signature;
    if (!box) {
        canvas.remove_layer(focus_layer);
        return;
    }
    CanvasItem highlight;
    highlight.id = "focus";
    highlight.shape = CanvasShape::Rect;
    highlight.points = {{box->left, box->top}, {box->right, box->bottom}};
    highlight.style.stroke = "focusBorder";
    highlight.hit_testable = false;
    canvas.set_layer(focus_layer, focus_order,
        std::make_shared<const std::vector<CanvasItem>>(std::vector<CanvasItem>{std::move(highlight)}));
}

void TimelineView::clamp_view() {
    const double limit = std::max(0.0, layers_.rows().height - rows_size_.y / view_.scale_y);
    view_.origin.y = std::min(std::max(view_.origin.y, 0.0), limit);
}

void TimelineView::sync_scene() {
    const auto& document = context_.document;
    const auto& sequence = host_.current_sequence();
    if (sequence != sequence_) {
        sequence_ = sequence;
        view_.origin.y = 0;
        fit_pending_ = scene_dirty_ = picker_dirty_ = true;
        cancel_marquee();
        end_drag();
    }
    if (drag_.active && host_.timeline_selection().revision() != drag_.selection) end_drag();
    if (!scene_dirty_) return;
    layers_.update(document, sequence_, collapsed_, drag_.left_out, context_.translate);
    ++scene_updates_;
    scene_dirty_ = false;
    selection_dirty_ = true;
    sync_headers();
}

void TimelineView::sync() {
    // A dp ratio that changed after the pane was placed changes the measured size, which the fit, the clamp and the
    // ruler below read in this frame.
    if (auto* context = pane_->GetContext(); context && context->GetDensityIndependentPixelRatio() != ratio_)
        lay_out();
    sync_scene();
    auto& rows = *rows_;
    auto& ruler = *ruler_;
    // sync_strip() commits a focused draft when the timeline selection changed without a blur, which changes the
    // document after the layers were pushed, so a second pass shows the commit in this frame.
    for (int pass = 0; pass < 2; ++pass) {
        sync_scene();
        const auto& scene = layers_.scene();
        // Items keep their IDs when they cross the outside boundary, so release every changed source first.
        const auto release = [&](const char* name, const CanvasLayer& layer, const CanvasLayer& pushed) {
            if (layer != pushed) rows.remove_layer(name);
        };
        release(timeline_clips_layer, scene.clips, pushed_clips_);
        release(timeline_clips_outside_layer, scene.clips_outside, pushed_clips_outside_);
        release(timeline_keys_layer, scene.keys, pushed_keys_);
        release(timeline_outside_layer, scene.outside, pushed_outside_);
        push(rows, timeline_rows_layer, timeline_rows_order, scene.rows, pushed_rows_);
        push(rows, timeline_clips_layer, timeline_clips_order, scene.clips, pushed_clips_);
        push(rows, timeline_clips_outside_layer, timeline_clips_outside_order, scene.clips_outside,
            pushed_clips_outside_);
        push(rows, timeline_keys_layer, timeline_keys_order, scene.keys, pushed_keys_);
        push(rows, timeline_outside_layer, timeline_outside_order, scene.outside, pushed_outside_);
        if (picker_dirty_) sync_picker();
        const auto& selection = host_.timeline_selection();
        if (selection_dirty_ || selection.revision() != selection_revision_) {
            auto selected = scene.selected_items(selection);
            // Non-interactive labels follow the fill without becoming selection targets.
            for (std::size_t i = 0, count = selected.size(); i < count; ++i)
                if (selected[i].compare(0, 5, "clip/") == 0) selected.push_back(scene.labels.at(selected[i]));
            rows.set_selection(selected);
            selection_revision_ = selection.revision();
            selection_dirty_ = false;
        }
        // The strip comes before the fit and the clamp, which read the rows' height that it takes from.
        sync_strip();
        if (!scene_dirty_) break;
    }
    const auto& transport = host_.playback();
    const auto rate = view_rate(transport);
    if (fit_pending_ && transport.range() && rows_size_.x > 0) {
        const auto& range = *transport.range();
        const double first = frame_at(range.start, rate), last = frame_at(range.start + range.duration, rate);
        if (last > first) {
            view_.scale_x = std::min(std::max(rows_size_.x / (last - first), canvas_min_scale),
                canvas_max_scale);
            view_.origin.x = first;
        }
        fit_pending_ = false;
    }
    clamp_view();
    if (!same_view(rows.view(), view_)) rows.set_view(view_);
    const float ruler_dp = std::max(timeline_ruler_height, design_metric(*pane_, "--size-row"));
    const CanvasView ruler_view{{view_.origin.x, 0}, view_.scale_x, ruler_dp / timeline_ruler_height};
    if (!same_view(ruler.view(), ruler_view)) ruler.set_view(ruler_view);
    TimeAxis axis;
    axis.first_frame = view_.origin.x;
    axis.frames_per_dp = 1 / view_.scale_x;
    axis.width = static_cast<float>(rows_size_.x);
    layers_.set_ruler(axis, static_cast<double>(rate.numerator) / static_cast<double>(rate.denominator));
    push(ruler, timeline_ruler_layer, timeline_ruler_order, layers_.ruler(), pushed_ruler_);
    const double frame = frame_at(transport.playhead(), rate);
    if (std::isfinite(frame)) {
        layers_.set_playhead(frame, std::max(layers_.rows().height, view_.origin.y + rows_size_.y / view_.scale_y));
        push(rows, timeline_playhead_layer, timeline_playhead_order, layers_.playhead(), pushed_playhead_);
        push(ruler, timeline_playhead_layer, timeline_playhead_order, layers_.playhead(), pushed_playhead_ruler_);
    }
    set_px(*header_rows_, Rml::PropertyId::Top, -static_cast<float>(view_.origin.y * view_.scale_y) * ratio_);
    // A view or a clip that moves under a still pointer queues no Move, so the cursor is chosen again here; a press
    // keeps the cursor it began with.
    const auto& builds = layers_.builds();
    if (pointer_ && !drag_.armed && (!same_view(cursor_view_, view_) ||
            builds.clips + builds.clips_outside != cursor_layers_))
        update_cursor(rows.hit(*pointer_).value_or(std::string()));
    sync_toolbar();
    sync_focus();
}

void TimelineView::raise_menu(const std::string& item, CanvasPoint content, const Rect& box, bool with_row) {
    const auto& document = context_.document;
    auto& selection = host_.timeline_selection();
    TimelineMenuRequest request;
    request.surface = timeline_context_surface;
    request.context.view = timeline_view;
    TimelineMenuTarget target;
    // The item is selected alone first, unless the selection holds all of it.
    const auto& members = layers_.scene().members;
    if (const auto found = members.find(item); found != members.end()) {
        std::vector<std::string> present;
        for (const auto& id : found->second)
            if (document.contains(id)) present.push_back(id);
        const auto selected = [&](const std::string& id) { return selection.contains(id); };
        if (!present.empty()) {
            if (!std::all_of(present.begin(), present.end(), selected)) selection.replace(present);
            request.context.item = present.front();
            target.watched = present;
        }
    }
    // The content context's pixels over the framebuffer scale, which are the window's logical coordinates when the
    // content context's origin is the window's.
    const float scale = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    if (auto* element = rows_ ? rows_->element() : nullptr) {
        const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Content);
        request.anchor = {(offset.x + box.x * ratio_) / scale, (offset.y + box.y * ratio_) / scale,
            box.width * ratio_ / scale, box.height * ratio_ / scale};
    }
    // Insert Key Here keys what the row under the point animates, at the whole frame nearest it, or at the time under
    // it when the rate has no whole frames.
    target.context = request.context;
    const auto& rows = layers_.rows().rows;
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const TimelineRow& candidate) {
        return content.y >= candidate.top && content.y < candidate.top + candidate.height;
    });
    const auto rate = view_rate(host_.playback());
    std::optional<Time> time;
    if (has_exact_rate(host_.playback()) && std::isfinite(content.x) && std::abs(content.x) < 9e15)
        time = frame_time(static_cast<std::int64_t>(std::llround(content.x)), rate);
    else
        time = time_at(content.x, rate);
    if (with_row && row != rows.end() && time) {
        target.components = row_components(document, *row, target.watched);
        target.time = *time;
    }
    menu_target_ = std::move(target);
    menu_request_ = std::move(request);
    ++menu_requests_;
}

void TimelineView::keyboard_menu() {
    auto& canvas = *rows_;
    const std::string item(canvas.focused_item());
    if (const auto bounds = item.empty() ? std::nullopt : canvas.item_bounds(item)) {
        const CanvasPoint centre{bounds->x + bounds->width / 2, bounds->y + bounds->height / 2};
        return raise_menu(item, canvas.view().to_content(centre), *bounds, true);
    }
    // Without a focused item the menu is for empty space at the playhead, on no row.
    const double frame = frame_at(host_.playback().playhead(), view_rate(host_.playback()));
    if (!std::isfinite(frame)) return;
    const auto x = static_cast<float>((frame - view_.origin.x) * view_.scale_x);
    raise_menu({}, {frame, view_.origin.y}, {x, 0, 0, 0}, false);
}

std::optional<TimelineView::Command> TimelineView::focused_draft() const {
    auto* control = form_control(focused_strip_control());
    if (!control || strip_key_.empty()) return std::nullopt;
    const auto shown = strip_shown_.find(control->GetId());
    if (shown == strip_shown_.end() || shown->second == control->GetValue()) return std::nullopt;
    Command draft;
    draft.name = "strip";
    draft.row = shown->first;
    draft.value = control->GetValue();
    draft.target = strip_key_;
    return draft;
}

void TimelineView::commit_focused_draft() {
    const auto draft = focused_draft();
    if (!draft || !context_.document.contains(draft->target)) return;
    commit_strip(draft->target, draft->row, draft->value);
}

void TimelineView::drop_menu() {
    menu_request_.reset();
    menu_target_.reset();
}

std::optional<TimelineMenuRequest> TimelineView::take_menu_request() { return std::exchange(menu_request_, {}); }

TimelineView::StripChoice TimelineView::strip_choice() const {
    const auto& document = context_.document;
    const auto& selection = host_.timeline_selection();
    const auto is_key = [&](std::string_view id) { return document.contains(id) && document.type(id) == key_type; };
    // The primary when it is a key, else the last key chosen.
    StripChoice choice;
    choice.key = selection.primary();
    if (!is_key(choice.key)) {
        const auto& objects = selection.objects();
        const auto last = std::find_if(objects.rbegin(), objects.rend(), is_key);
        if (last == objects.rend()) return {};
        choice.key = *last;
    }
    // The first selected key of the diamond of its property row; a key no diamond shows stands for itself.
    for (const auto& [item, keys] : layers_.scene().members) {
        if (item.compare(0, 5, "keys/") != 0 || std::find(keys.begin(), keys.end(), choice.key) == keys.end())
            continue;
        const auto first = std::find_if(keys.begin(), keys.end(), [&](const std::string& key) {
            return selection.contains(key);
        });
        choice.key = *first;
        choice.index = static_cast<std::size_t>(first - keys.begin()) + 1;
        choice.count = keys.size();
        break;
    }
    return choice;
}

void TimelineView::show_strip_caption(const std::string& caption, const std::string& label) {
    if (!strip_) return;
    if (caption != strip_caption_text_) {
        strip_caption_text_ = caption;
        strip_caption_->SetInnerRML(escaped(caption));
        strip_caption_->SetAttribute("title", caption);
    }
    const auto* shown = strip_->GetAttribute("aria-label");
    if (shown ? shown->GetReference<Rml::String>() == label : label.empty()) return;
    if (label.empty()) strip_->RemoveAttribute("aria-label");
    else strip_->SetAttribute("aria-label", label);
}

Rml::Element* TimelineView::focused_strip_control() const {
    auto* context = strip_ ? strip_->GetContext() : nullptr;
    auto* focused = context ? context->GetFocusElement() : nullptr;
    for (auto* parent = focused ? focused->GetParentNode() : nullptr; parent; parent = parent->GetParentNode())
        if (parent == strip_) return focused;
    return nullptr;
}

OperatorResult TimelineView::commit_strip(const std::string& key, const std::string& control, const std::string& draft,
        bool report) {
    auto& operators = context_.operators;
    auto result = run_guarded(operators, [&] {
        return commit_key_field(operators, context_.document, key, control, draft, context_.translate);
    }, context_.translate);
    if (result) {
        const auto shown = strip_shown_.find(control);
        if (shown != strip_shown_.end() && key == strip_key_) shown->second = draft;
    } else if (key == strip_key_) {
        // A refused draft is not kept: the field shows the key's value again, with the refusal to say why.
        strip_refused_.insert(control);
    }
    if (result || report) host_.report(result);
    return result;
}

std::string TimelineView::commit_draft() {
    std::string refusal;
    const auto commit = [&](const Command& draft, bool edited) {
        if (!context_.document.contains(draft.target)) return;
        // The next sync shows the document's values again, as after a commit in a tick.
        strip_dirty_ = true;
        if (!edited) {
            const auto shown = strip_shown_.find(draft.row);
            if (draft.target != strip_key_ || shown == strip_shown_.end() || shown->second == draft.value) return;
        }
        const auto result = commit_strip(draft.target, draft.row, draft.value, false);
        if (!result && refusal.empty()) refusal = result.reason;
    };
    for (const auto& held : std::exchange(held_drafts_, {})) commit(held, true);
    std::vector<Command> rest;
    for (auto& command : std::exchange(commands_, {})) {
        if (command.name == "strip") commit(command, false);
        else rest.push_back(std::move(command));
    }
    commands_.insert(commands_.begin(), std::make_move_iterator(rest.begin()), std::make_move_iterator(rest.end()));
    if (const auto draft = focused_draft()) commit(*draft, false);
    return refusal;
}

void TimelineView::build_strip(const std::vector<PropertyField>& fields, bool keep_focus, bool edit_value) {
    // A rebuild for the same key, when the interpolation adds or removes the handles, keeps the focused field. A
    // focused field that goes, as when its key goes, gives keyboard focus to the rows canvas, so it stays in the
    // timeline.
    std::string focused_id;
    const bool had_focus = focused_strip_control() != nullptr;
    if (auto* focused = keep_focus ? form_control(focused_strip_control()) : nullptr) focused_id = focused->GetId();
    updating_ = true;
    if (!strip_playhead_key_.empty()) {
        strip_fields_->SetInnerRML(
            icon_button("timeline-edit-key", "edit-key", text(message("Edit key at playhead")), edit_glyph) +
            icon_button("timeline-delete-key", "delete-key", text(message("Delete key at playhead")), delete_glyph));
    } else {
        std::string markup;
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (i == key_parameters) markup += "<div class=\"timeline-strip-handles\">";
            markup += property_field_markup(fields[i]);
        }
        if (fields.size() > key_parameters) markup += "</div>";
        strip_fields_->SetInnerRML(markup);
    }
    const bool measure_fields = !fields.empty() || !strip_shown_.empty();
    strip_shown_.clear();
    strip_refused_.clear();
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& field = fields[i];
        if (auto* control = form_control(strip_->GetElementById(field.id))) {
            if (i >= key_parameters) {
                auto* label = control->GetParentNode()->GetFirstChild();
                label->SetInnerRML(escaped(text(handle_labels[i - key_parameters])));
                label->SetAttribute("title", field.label);
            }
            control->SetAttribute("aria-label", field.label);
            control->SetAttribute("title", field.label);
            if (control->GetValue() != field.draft) control->SetValue(field.draft);
            strip_shown_[field.id] = control->GetValue();
        }
    }
    if (measure_fields) measure();
    bool refocused = false;
    if (edit_value) {
        if (auto* value = dynamic_cast<Rml::ElementFormControlInput*>(strip_->GetElementById("timeline-key-value"))) {
            refocused = value->Focus();
            if (refocused) value->Select();
        }
    } else if (!focused_id.empty()) {
        if (auto* again = strip_->GetElementById(focused_id)) refocused = again->Focus();
    }
    updating_ = false;
    if (had_focus && !refocused) focus();
}

void TimelineView::refresh_strip(const std::vector<PropertyField>& fields) {
    auto* focused = focused_strip_control();
    updating_ = true;
    for (const auto& field : fields) {
        auto* control = form_control(strip_->GetElementById(field.id));
        auto& shown = strip_shown_[field.id];
        // A focused field with an edit keeps it, unless its commit was refused; without one it follows the values and
        // keeps its caret.
        const bool refused = strip_refused_.erase(field.id) > 0;
        if (!control || (control == focused && control->GetValue() != shown && !refused)) continue;
        if (control->GetValue() != field.draft) show_draft(*control, field.draft);
        shown = control->GetValue();
    }
    updating_ = false;
}

void TimelineView::sync_strip(bool edit_value) {
    const auto& document = context_.document;
    const auto& selection = host_.timeline_selection();
    // The strip keeps its row while the pane has a sequence, so selecting a key moves no row under the pointer.
    const bool visible = !host_.current_sequence().empty();
    const bool shown_changed = visible != strip_visible_;
    if (shown_changed) {
        strip_visible_ = visible;
        set_shown(*strip_, visible);
        measure();
    }
    auto choice = strip_choice_;
    const bool scene_changed = scene_updates_ != strip_scene_;
    const bool selection_changed = selection.revision() != strip_selection_;
    if (selection_changed || scene_changed) {
        choice = strip_choice();
        strip_selection_ = selection.revision();
        strip_scene_ = scene_updates_;
    }
    const auto& key = choice.key;
    const auto quick = key.empty() ? layers_.single_key_at(host_.playback().playhead()) : std::string_view();
    // Replace the buttons with their target so a press cannot finish on a different key.
    const bool buttons_changed = quick != strip_playhead_key_ || (scene_changed && !quick.empty());
    if (!buttons_changed && !selection_changed && key == strip_key_ && choice.index == strip_choice_.index &&
            choice.count == strip_choice_.count && document.revision() == strip_revision_ && !strip_dirty_ &&
            !shown_changed)
        return;
    if (buttons_changed) strip_playhead_key_ = quick;
    // A focused draft typed for the key the strip showed commits to it before the strip shows another key, as leaving
    // the field would, unless that key is gone.
    if (key != strip_key_) commit_focused_draft();
    const auto fields = key.empty() ? std::vector<PropertyField>() : key_fields(document, key, context_.translate);
    std::string form = key;
    for (const auto& field : fields) form += '\n' + field.id;
    if (fields.empty()) form.clear();
    if (form != strip_form_ || buttons_changed) build_strip(fields, key == strip_key_, edit_value);
    else refresh_strip(fields);
    auto caption = fields.empty() ? std::string() : key_caption(document, key, context_.translate);
    auto index = choice.index, count = choice.count;
    if (visible && key.empty() && !selection.empty()) {
        // Clip names are local to a track. Use the primary clip, or the last one chosen, in selection order.
        const auto& sequence = host_.current_sequence();
        std::string_view clip, track;
        for (const auto& id : selection.objects()) {
            if (!document.contains(id) || document.type(id) != clip_type) continue;
            const auto parent = document.parent(id);
            if (parent.empty() || document.parent(parent) != sequence) continue;
            ++count;
            if (clip != selection.primary()) {
                clip = id;
                track = parent;
                index = count;
            }
        }
        if (!clip.empty()) {
            caption = object_label(document, track);
            caption += " · ";
            caption += object_label(document, clip);
        }
    }
    if (!caption.empty() && count > 1)
        caption += " · " + filled(filled(text(message("{index} of {count}")), "{index}", std::to_string(index)),
            "{count}", std::to_string(count));
    if (!caption.empty()) {
        const auto* pattern = key.empty() ? message("Clip: {caption}") : message("Key: {caption}");
        show_strip_caption(caption, filled(text(pattern), "{caption}", caption));
    } else if (visible) {
        const auto status = text(strip_playhead_key_.empty() ? message("No key selected.") : message("Key at playhead"));
        show_strip_caption(status, status);
    } else show_strip_caption({}, {});
    strip_choice_ = std::move(choice);
    strip_key_ = fields.empty() ? std::string() : strip_choice_.key;
    strip_form_ = std::move(form);
    strip_revision_ = document.revision();
    strip_dirty_ = false;
}

void TimelineView::strip_event(Rml::Event& event) {
    auto* control = form_control(event.GetTargetElement());
    if (!control || control->GetId().empty() || strip_key_.empty()) return;
    const auto& type = event.GetType();
    const std::string id = control->GetId();
    const bool choice = control->GetTagName() == "select";
    if (type == "keydown") {
        if (choice || event.GetParameter<int>("key_identifier", 0) != Rml::Input::KI_ESCAPE) return;
        // Escape takes the draft back, as in every field, and leaves the selection alone.
        const auto shown = strip_shown_.find(id);
        if (shown != strip_shown_.end() && control->GetValue() != shown->second) {
            updating_ = true;
            control->SetValue(shown->second);
            updating_ = false;
        }
        event.StopPropagation();
        return;
    }
    if (type == "change" && !choice && !event.GetParameter<bool>("linebreak", false)) return;
    if (type != "change" && type != "blur") return;
    Command queued;
    queued.name = "strip";
    queued.row = id;
    queued.value = control->GetValue();
    queued.target = strip_key_;
    commands_.push_back(std::move(queued));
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

}
