#include "timeline_view_helpers.hpp"

#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace timeline_view_detail;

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

void TimelineView::drop_menu() {
    menu_request_.reset();
    menu_target_.reset();
}

std::optional<TimelineMenuRequest> TimelineView::take_menu_request() { return std::exchange(menu_request_, {}); }

} // namespace rmlui_visual
