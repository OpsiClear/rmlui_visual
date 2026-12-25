#include "timeline_view_helpers.hpp"

#include <rmlui_visual/parameter_prompt.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace timeline_view_detail;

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

} // namespace rmlui_visual
