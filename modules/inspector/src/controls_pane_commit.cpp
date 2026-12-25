#include "controls_pane.hpp"
#include "controls_pane_helpers.hpp"

#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <variant>

namespace rmlui_visual {

using namespace inspector_detail;

void InspectorModule::ControlsPane::record_result(const std::string& control_key, const std::string& committed_draft,
        OperatorResult result) {
    dirty_ = true;
    if (placed_) placed_commit_ = true;
    if (result) {
        if (!control_key.empty()) shown_[control_key] = committed_draft;
        refusals_.applied();
    } else {
        refusals_.push(std::move(result));
    }
}

void InspectorModule::ControlsPane::commit_control(Rml::Element& target, std::optional<std::string> explicit_draft) {
    const std::string id = target.GetAttribute<Rml::String>("data-gui-id", "");
    const std::string kind = target.GetAttribute<Rml::String>("data-gui-kind", "");
    if (id.empty() || kind.empty()) return;

    const std::string elem_id = target.GetId();
    auto* form = dynamic_cast<Rml::ElementFormControl*>(&target);
    const std::string draft = explicit_draft.has_value() ? *explicit_draft : (form ? form->GetValue() : Rml::String());

    if (auto entry = editable_data_.find(id); entry != editable_data_.end()) {
        const auto node_copy = entry->second;
        if (node_copy.disabled) return;
        if (kind == "range-endpoint" || kind == "range-gamma") {
            if (shown_[elem_id] == draft) return;
            auto next = node_copy.vec3_value;
            const double value = finite_draft(draft);
            const int axis = target.GetAttribute<int>("data-gui-axis", 0);
            if (axis == 0) next.x = std::isfinite(value) ? std::min(value, next.y) : value;
            else if (axis == 1) next.y = std::isfinite(value) ? std::max(value, next.x) : value;
            else next.z = value;
            auto result = commit_gui_range_slider(context_.operators, context_.document, id, next.x, next.y,
                next.z, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    if (const auto* stored = context_.document.get(id, "range"))
                        if (const auto* v = std::get_if<Vec3>(stored)) refreshed->second.vec3_value = *v;
            }
            record_result(elem_id, draft, std::move(result));
        } else if (kind == "channel-visible" || kind == "channel-value") {
            auto channels = node_copy.channels;
            const auto index = static_cast<std::size_t>(target.GetAttribute<int>("data-channel", -1));
            if (index >= channels.size()) return;
            const bool visible = target.HasAttribute("checked");
            const auto committed = kind == "channel-visible" ? (visible ? "1" : "0") : draft;
            if (shown_[elem_id] == committed) return;
            if (kind == "channel-visible") channels[index].visible = visible;
            else {
                const auto axis = static_cast<std::size_t>(target.GetAttribute<int>("data-gui-axis", -1));
                if (axis >= channel_values.size()) return;
                channels[index].*channel_values[axis] = finite_draft(draft);
            }
            const auto raw = serialize_gui_channels(channels);
            auto result = commit_gui_channel_list(context_.operators, context_.document, id, raw, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    refreshed->second.channels = parse_gui_channels(raw).value_or(std::move(channels));
            }
            record_result(elem_id, committed, std::move(result));
        } else if (kind == "file-path") {
            if (shown_[elem_id] == draft) return;
            auto result = commit_gui_file_picker(context_.operators, context_.document, id, draft, context_.translate);
            if (result) {
                if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                    refreshed->second.text_value = draft;
            }
            record_result(elem_id, draft, std::move(result));
        } else if (kind == "file-browse") {
            const auto handler = file_picker_handler_;
            const auto key = control_id_for(id);
            auto* path_input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key));
            if (!handler) {
                if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(path_input)) {
                    input->Focus();
                    input->Select();
                }
                return;
            }
            const FilePickerRequest request{id, path_input ? path_input->GetValue() : node_copy.text_value,
                node_copy.file_mode, node_copy.file_filters};
            try {
                if (auto path = handler(request)) {
                    auto result = commit_gui_file_picker(context_.operators, context_.document, id, *path,
                        context_.translate);
                    if (result) {
                        if (const auto refreshed = editable_data_.find(id); refreshed != editable_data_.end())
                            refreshed->second.text_value = *path;
                    }
                    record_result("", "", std::move(result));
                }
            } catch (const std::exception& error) {
                OperatorResult result;
                result.reason = localize("The file picker could not open.");
                result.error = error.what();
                record_result("", "", std::move(result));
            }
        }
        return;
    }

    if (kind == "button") {
        auto res = click_gui_button(context_.operators, view(), id, context_.translate);
        record_result("", "", std::move(res));
        return;
    }
    if (kind == "checkbox") {
        const bool checked = target.HasAttribute("checked");
        const std::string flag = checked ? "1" : "0";
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == flag) return;
        auto res = commit_gui_checkbox(context_.operators, context_.document, id, checked, context_.translate);
        record_result(elem_id, flag, std::move(res));
        return;
    }
    if (kind == "slider" || kind == "slider-value") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        const auto target_ref = target.GetObserverPtr();
        auto result = commit_gui_slider(context_.operators, context_.document, id, finite_draft(draft), context_.translate);
        std::string committed = draft;
        if (result) {
            if (const auto* stored = context_.document.get(id, "value")) {
                if (const auto* d = std::get_if<double>(stored)) committed = format_real_draft(*d);
                else if (const auto* i = std::get_if<std::int64_t>(stored))
                    committed = format_real_draft(static_cast<double>(*i));
            }
            if (kind == "slider-value" && committed != draft) {
                updating_ = true;
                if (auto* live_form = dynamic_cast<Rml::ElementFormControl*>(target_ref.get()))
                    live_form->SetValue(committed);
                updating_ = false;
            }
        }
        record_result(elem_id, committed, std::move(result));
        return;
    }
    if (kind == "dropdown") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_dropdown(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "number") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_number(context_.operators, view(), id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "vec3") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        const std::size_t axis = static_cast<std::size_t>(std::max(0, target.GetAttribute<int>("data-gui-axis", 0)));
        auto res = commit_gui_vector3_component(context_.operators, view(), id, axis, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "text") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_text(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
    if (kind == "color") {
        if (const auto it = shown_.find(elem_id); it != shown_.end() && it->second == draft) return;
        auto res = commit_gui_color(context_.operators, context_.document, id, draft, context_.translate);
        record_result(elem_id, draft, std::move(res));
        return;
    }
}

void InspectorModule::ControlsPane::ProcessEvent(Rml::Event& event) {
    if (updating_) return;
    const auto& type = event.GetType();
    auto* target = event.GetTargetElement();
    if (!target) return;

    if (type == "mousedown" && event.GetParameter<int>("button", -1) == 0) {
        for (auto* el = target; el && el != element_; el = el->GetParentNode()) {
            if (el->GetAttribute<Rml::String>("data-gui-kind", "") != "range-endpoint") continue;
            if (!el->HasAttribute("disabled")) active_range_ = el->GetObserverPtr();
            break;
        }
        return;
    }
    if ((type == "mouseup" && event.GetParameter<int>("button", -1) == 0) || type == "dragend") {
        auto range = std::exchange(active_range_, {});
        if (range) {
            commit_control(*range.get());
            dirty_ = true;
        }
        return;
    }

    if (type == "click") {
        for (auto* el = target; el && el != element_; el = el->GetParentNode()) {
            const std::string kind = el->GetAttribute<Rml::String>("data-gui-kind", "");
            if (kind.empty()) continue;
            if (el->HasAttribute("disabled")) return;
            if (kind == "folder-toggle") {
                const std::string id = el->GetAttribute<Rml::String>("data-gui-id", "");
                if (id.empty()) return;
                const bool currently_collapsed =
                    folder_bodies_.count(id) && folder_bodies_[id] && folder_bodies_[id]->IsClassSet("collapsed");
                const bool next_expanded = currently_collapsed;
                folder_expanded_[id] = next_expanded;
                if (auto* body = folder_bodies_[id]) body->SetClass("collapsed", !next_expanded);
                if (auto* arrow = el->GetFirstChild(); arrow && arrow->GetFirstChild()) {
                    if (auto* doc = el->GetOwnerDocument()) {
                        while (auto* c = arrow->GetFirstChild()) arrow->RemoveChild(c);
                        arrow->AppendChild(doc->CreateTextNode(next_expanded ? "v" : ">"));
                    }
                }
                structure_signature_ = build_structure_signature(project_gui_tree(view(), stream_overrides_),
                    folder_expanded_);
                dirty_ = true;
                return;
            }
            if (kind == "button" || kind == "file-browse") {
                commit_control(*el);
                return;
            }
            return;
        }
        return;
    }

    if (type == "blur" && active_range_.get() == target) {
        auto range = std::exchange(active_range_, {});
        if (range) {
            commit_control(*range.get());
            dirty_ = true;
        }
        return;
    }

    const std::string kind = target->GetAttribute<Rml::String>("data-gui-kind", "");
    if (kind.empty() || target->HasAttribute("disabled")) return;
    if (kind == "range-endpoint" || kind == "channel-visible") {
        if (type == "change") {
            const auto val_str = event.GetParameter<Rml::String>("value", "");
            if (kind == "range-endpoint" && active_range_.get() == target) {
                const std::string id = target->GetAttribute<Rml::String>("data-gui-id", "");
                const int axis = target->GetAttribute<int>("data-gui-axis", 0);
                if (auto it = editable_data_.find(id); it != editable_data_.end() && axis < 2) {
                    double v = finite_draft(val_str);
                    if (std::isfinite(v)) {
                        if (axis == 0) v = std::min(v, it->second.vec3_value.y);
                        else v = std::max(v, it->second.vec3_value.x);
                        const auto clamped = format_real_draft(v);
                        if (auto* form = dynamic_cast<Rml::ElementFormControl*>(target)) {
                            if (form->GetValue() != clamped) {
                                updating_ = true;
                                form->SetValue(clamped);
                                updating_ = false;
                            }
                        }
                        if (auto* readout = element_->GetElementById(target->GetId() + "-readout")) {
                            while (auto* c = readout->GetFirstChild()) readout->RemoveChild(c);
                            if (auto* doc = readout->GetOwnerDocument())
                                readout->AppendChild(doc->CreateTextNode(clamped));
                        }
                    }
                }
                return;
            }
            commit_control(*target, kind == "range-endpoint" ? std::optional(val_str) : std::nullopt);
        }
        return;
    }
    if (kind == "checkbox" || kind == "slider" || kind == "dropdown") {
        if (type == "change") {
            const auto explicit_val = (kind == "slider" || kind == "dropdown")
                ? std::optional<std::string>(event.GetParameter<Rml::String>("value", ""))
                : std::nullopt;
            commit_control(*target, explicit_val);
        }
        return;
    }
    const bool enter = type == "change" && event.GetParameter<bool>("linebreak", false);
    if (type != "blur" && !enter) return;
    auto* form = dynamic_cast<Rml::ElementFormControl*>(target);
    if (!form) return;
    commit_control(*target, enter ? event.GetParameter<Rml::String>("value", "") : form->GetValue());
}

} // namespace rmlui_visual
