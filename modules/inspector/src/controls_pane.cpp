#include "controls_pane.hpp"
#include "controls_pane_elements.hpp"
#include "controls_pane_helpers.hpp"

#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/parameter_prompt.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/scene_types.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rmlui_visual {

using namespace inspector_detail;

InspectorModule::ControlsPane::ControlsPane(ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback,
        const FilePickerHandler& picker)
    : context_(context), fallback_(fallback), file_picker_handler_(picker) {
    element_ = panes_.create(controls_pane_id, *context.content, {}, PaneOverflow::Auto);
    if (!element_) return;
    element_->SetClass("controls-pane", true);
    panes_.set_visible(controls_pane_id, false);
    element_->AddEventListener("click", this);
    element_->AddEventListener("change", this, true);
    element_->AddEventListener("blur", this, true);
    element_->AddEventListener("mousedown", this, true);
    element_->AddEventListener("dragend", this, true);
    if (auto* root = element_->GetContext()->GetRootElement()) {
        event_root_ = root->GetObserverPtr();
        root->AddEventListener("mouseup", this, true);
    }
}

InspectorModule::ControlsPane::~ControlsPane() { clear(); }

void InspectorModule::ControlsPane::clear() {
    if (event_root_) event_root_->RemoveEventListener("mouseup", this, true);
    event_root_ = {};
    active_range_ = {};
    layout_.clear();
    panes_.clear();
    element_ = nullptr;
    shown_.clear();
    color_swatches_.clear();
    plot_elements_.clear();
    image_elements_.clear();
    folder_toggles_.clear();
    folder_bodies_.clear();
    data_surfaces_.clear();
    editable_data_.clear();
    structure_signature_.clear();
    folder_expanded_.clear();
    built_ = placed_ = false;
    shown_view_ = asked_view_ = nullptr;
}

void InspectorModule::ControlsPane::hide() {
    if (active_range_) dirty_ = true;
    active_range_.reset();
    panes_.set_visible(controls_pane_id, false);
    placed_ = false;
}

void InspectorModule::ControlsPane::set_stream_overrides(const GuiStreamOverrides* overrides,
        std::uint64_t revision) {
    if (stream_overrides_ == overrides && stream_revision_ == revision) return;
    stream_overrides_ = overrides;
    stream_revision_ = revision;
    dirty_ = true;
}

const EvaluatedView& InspectorModule::ControlsPane::view() const { return evaluated_view(context_, fallback_); }

bool InspectorModule::ControlsPane::shows_view() const {
    const auto& current = view();
    return &current == shown_view_ && current.revision() == shown_revision_ &&
        types_revision(context_) == shown_types_ && stream_revision_ == shown_stream_revision_ &&
        language_revision() == shown_language_;
}

void InspectorModule::ControlsPane::remember_view() {
    const auto& current = view();
    shown_view_ = &current;
    shown_revision_ = current.revision();
    shown_types_ = types_revision(context_);
    shown_stream_revision_ = stream_revision_;
    shown_language_ = language_revision();
}

void InspectorModule::ControlsPane::follow_view() {
    if (!element_ || !placed_ || !built_ || shows_view()) return;
    refresh_values();
}

bool InspectorModule::ControlsPane::take_view_moved() {
    if (!placed_ || !built_ || shows_view()) return false;
    const auto& current = view();
    const auto revision = current.revision();
    const auto types = types_revision(context_);
    if (&current == asked_view_ && revision == asked_revision_ && types == asked_types_ &&
            stream_revision_ == asked_stream_revision_ && language_revision() == asked_language_)
        return false;
    asked_view_ = &current;
    asked_revision_ = revision;
    asked_types_ = types;
    asked_stream_revision_ = stream_revision_;
    asked_language_ = language_revision();
    return true;
}

void InspectorModule::ControlsPane::place(const Rect& box) {
    if (!element_) return;
    const float framebuffer = context_.frame ? context_.frame->framebuffer_scale : 1.f;
    panes_.place(controls_pane_id, box, framebuffer);
    panes_.set_visible(controls_pane_id, true);
    layout_.place(*element_, box.width * framebuffer, context_.frame ? context_.frame->scale * framebuffer : 1.f, false);
    placed_ = true;
    if (!built_) {
        rebuild(project_gui_tree(view(), stream_overrides_));
    } else if (dirty_ || !shows_view()) {
        refresh_values();
    }
    dirty_ = false;
}

void InspectorModule::ControlsPane::drop_drafts() {
    active_range_.reset();
    dirty_ = true;
    folder_expanded_.clear();
    if (element_ && built_) rebuild(project_gui_tree(view(), stream_overrides_));
}

void InspectorModule::ControlsPane::rebuild(const std::vector<GuiControlNode>& tree) {
    if (!element_) return;
    auto* doc = element_->GetOwnerDocument();
    if (!doc) return;

    static Rml::ElementInstancerGeneric<GuiPlotElement> plot_instancer;
    static Rml::ElementInstancerGeneric<GuiImageElement> image_instancer;
    static Rml::ElementInstancerGeneric<GuiDataSurface> data_instancer;

    active_range_.reset();

    updating_ = true;
    layout_.clear();
    while (auto* child = element_->GetFirstChild()) element_->RemoveChild(child);
    shown_.clear();
    color_swatches_.clear();
    plot_elements_.clear();
    image_elements_.clear();
    folder_toggles_.clear();
    folder_bodies_.clear();
    data_surfaces_.clear();
    editable_data_.clear();

    element_->SetClass("has-controls", !tree.empty());
    if (tree.empty()) {
        append_text_child(*doc, *element_, "div", "controls-empty", localize("No controls in this document.")).SetAttribute("role", "status");
        updating_ = false;
        structure_signature_ = build_structure_signature(tree, folder_expanded_);
        built_ = true;
        remember_view();
        return;
    }

    auto build_control = [&](auto& self, const GuiControlNode& node, Rml::Element& parent, int depth) -> void {
        if (node.type == gui_folder_type) {
            auto folder = doc->CreateElement("div");
            folder->SetId("gui-folder-" + node.id);
            folder->SetClass("gui-folder", true);

            const auto exp_it = folder_expanded_.find(node.id);
            const bool expanded = exp_it != folder_expanded_.end() ? exp_it->second : node.expand_by_default;

            auto header = doc->CreateElement("button");
            header->SetId("gui-folder-toggle-" + node.id);
            header->SetClass("gui-folder-header", true);
            header->SetAttribute("data-gui-id", node.id);
            header->SetAttribute("data-gui-kind", "folder-toggle");
            header->SetAttribute("title", node.hint.empty() ? node.label : node.hint);

            auto arrow = doc->CreateElement("span");
            arrow->SetClass("gui-folder-arrow", true);
            arrow->AppendChild(doc->CreateTextNode(expanded ? "v" : ">"));
            header->AppendChild(std::move(arrow));
            header->AppendChild(doc->CreateTextNode(node.label));
            folder_toggles_[node.id] = header.get();
            folder->AppendChild(std::move(header));

            auto body = doc->CreateElement("div");
            body->SetId("gui-folder-body-" + node.id);
            body->SetClass("gui-folder-body", true);
            if (!expanded) body->SetClass("collapsed", true);
            auto* body_ptr = body.get();
            folder_bodies_[node.id] = body_ptr;
            // The stylesheet stops indenting after the second folder.
            for (const auto& child : node.children) self(self, child, *body_ptr, std::min(2, depth + 1));
            folder->AppendChild(std::move(body));
            parent.AppendChild(std::move(folder));
            return;
        }

        Rml::ElementPtr row;
        const bool show_top_label = node.type != gui_button_type && node.type != gui_checkbox_type &&
            node.type != gui_markdown_type;
        append_labeled_row(*doc, node, row, show_top_label);
        auto* row_ptr = row.get();

        if (node.type == gui_button_type) {
            auto btn = doc->CreateElement("button");
            btn->SetId(control_id_for(node.id));
            btn->SetClass("gui-button", true);
            btn->SetAttribute("data-gui-id", node.id);
            btn->SetAttribute("data-gui-kind", "button");
            if (node.disabled) btn->SetAttribute("disabled", "disabled");
            btn->AppendChild(doc->CreateTextNode(node.label));
            row_ptr->AppendChild(std::move(btn));
        } else if (node.type == gui_checkbox_type) {
            auto check_row = doc->CreateElement("label");
            check_row->SetClass("gui-checkbox-row", true);
            const auto key = control_id_for(node.id);
            auto& input = append_checkbox(*check_row, node, key, "checkbox", node.label);
            set_checked(input, node.bool_value);
            append_text_child(*doc, *check_row, "span", "gui-label", node.label);
            shown_[key] = node.bool_value ? "1" : "0";
            row_ptr->AppendChild(std::move(check_row));
        } else if (node.type == gui_number_type) {
            const std::string draft = format_real_draft(node.real_value);
            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-number", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "number");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(draft);
            shown_[control_id_for(node.id)] = draft;
            row_ptr->AppendChild(std::move(input));
        } else if (node.type == gui_slider_type) {
            const double min_v = node.min_real.value_or(0.0);
            const double max_v = node.max_real.value_or(1.0);
            const std::string val_str = format_real_draft(node.real_value);
            auto srow = doc->CreateElement("div");
            srow->SetClass("gui-slider-row", true);
            const auto cid = control_id_for(node.id);
            auto& slider = append_data_input(*srow, node, cid, "slider", "range", "gui-slider", node.label);
            slider.SetAttribute("orientation", "horizontal");
            slider.SetAttribute("min", format_real_draft(min_v));
            slider.SetAttribute("max", format_real_draft(max_v));
            slider.SetAttribute("step", format_real_draft(node.step));
            slider.SetValue(val_str);
            shown_[cid] = val_str;
            const auto key = "gui-slider-val-" + node.id;
            const auto label = translated(context_.translate, message("{label} value"), {{"label", node.label}});
            auto& number = append_data_input(*srow, node, key, "slider-value", "text", "gui-number", label);
            set_text_control(number, key, val_str, nullptr);
            row_ptr->AppendChild(std::move(srow));
        } else if (node.type == gui_vector3_type) {
            auto vrow = doc->CreateElement("div");
            vrow->SetClass("gui-vec3", true);
            const std::array<double, 3> comps{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
            constexpr std::array<const char*, 3> axis_names{"X", "Y", "Z"};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                const std::string cid = control_id_for_axis(node.id, axis);
                const std::string draft = format_real_draft(comps[axis]);
                auto input = doc->CreateElement("input");
                input->SetId(cid);
                input->SetClass("gui-text", true);
                input->SetAttribute("type", "text");
                input->SetAttribute("data-gui-id", node.id);
                input->SetAttribute("data-gui-kind", "vec3");
                input->SetAttribute("data-gui-axis", std::to_string(axis));
                input->SetAttribute("aria-label",
                    node.label.empty() ? std::string(axis_names[axis]) : node.label + " " + axis_names[axis]);
                if (node.disabled) input->SetAttribute("disabled", "disabled");
                if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(draft);
                shown_[cid] = draft;
                vrow->AppendChild(std::move(input));
            }
            layout_.add(*vrow, false, depth);
            row_ptr->AppendChild(std::move(vrow));
        } else if (node.type == gui_text_type) {
            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-text", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "text");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(node.text_value);
            shown_[control_id_for(node.id)] = node.text_value;
            row_ptr->AppendChild(std::move(input));
        } else if (node.type == gui_dropdown_type) {
            auto select_el = doc->CreateElement("select");
            select_el->SetId(control_id_for(node.id));
            select_el->SetClass("gui-dropdown", true);
            select_el->SetAttribute("data-gui-id", node.id);
            select_el->SetAttribute("data-gui-kind", "dropdown");
            if (!node.label.empty()) select_el->SetAttribute("aria-label", node.label);
            if (node.disabled) select_el->SetAttribute("disabled", "disabled");
            std::string shown_value = node.text_value;
            if (auto* sel = dynamic_cast<Rml::ElementFormControlSelect*>(select_el.get())) {
                for (const auto& opt : dropdown_choices_for(node)) {
                    auto opt_el = doc->CreateElement("option");
                    opt_el->SetAttribute("value", opt);
                    opt_el->AppendChild(doc->CreateTextNode(opt));
                    sel->Add(std::move(opt_el));
                }
                sel->SetValue(node.text_value);
                shown_value = sel->GetValue();
            }
            shown_[control_id_for(node.id)] = std::move(shown_value);
            row_ptr->AppendChild(std::move(select_el));
        } else if (node.type == gui_color_type) {
            const std::string hex = format_color(node.color_value);
            auto crow = doc->CreateElement("div");
            crow->SetClass("gui-color-row", true);
            auto swatch = doc->CreateElement("div");
            swatch->SetId("gui-swatch-" + node.id);
            swatch->SetClass("gui-color-swatch", true);
            swatch->SetProperty("background-color", hex);
            color_swatches_[node.id] = hex;
            crow->AppendChild(std::move(swatch));

            auto input = doc->CreateElement("input");
            input->SetId(control_id_for(node.id));
            input->SetClass("gui-text", true);
            input->SetAttribute("type", "text");
            input->SetAttribute("data-gui-id", node.id);
            input->SetAttribute("data-gui-kind", "color");
            if (!node.label.empty()) input->SetAttribute("aria-label", node.label);
            if (node.disabled) input->SetAttribute("disabled", "disabled");
            if (auto* form = dynamic_cast<Rml::ElementFormControl*>(input.get())) form->SetValue(hex);
            shown_[control_id_for(node.id)] = hex;
            crow->AppendChild(std::move(input));
            row_ptr->AppendChild(std::move(crow));
        } else if (node.type == gui_markdown_type) {
            auto md = doc->CreateElement("div");
            md->SetId(control_id_for(node.id));
            md->SetClass("gui-markdown", true);
            for (const auto& line : parse_markdown_lines(node.markdown_content)) {
                if (line.kind == MarkdownLine::Kind::Blank) {
                    append_text_child(*doc, *md, "div", "gui-md-blank", "");
                } else if (line.kind == MarkdownLine::Kind::Heading12) {
                    append_text_child(*doc, *md, "div", "gui-md-h12", line.text);
                } else if (line.kind == MarkdownLine::Kind::Heading3) {
                    append_text_child(*doc, *md, "div", "gui-md-h3", line.text);
                } else if (line.kind == MarkdownLine::Kind::Bullet) {
                    append_text_child(*doc, *md, "div", "gui-md-bullet", "* " + line.text);
                } else {
                    append_text_child(*doc, *md, "div", "gui-md-p", line.text);
                }
            }
            row_ptr->AppendChild(std::move(md));
        } else if (node.type == gui_plot_type) {
            auto wrap = doc->CreateElement("div");
            wrap->SetId(control_id_for(node.id));
            wrap->SetClass("gui-plot-wrap", true);
            Rml::ElementPtr plot = plot_instancer.InstanceElement(wrap.get(), "gui-plot-canvas", {});
            plot->SetInstancer(&plot_instancer);
            plot->SetId("gui-plot-canvas-" + node.id);
            static_cast<GuiPlotElement&>(*plot).update_plot(node.blob_x, node.blob_y, node.series_labels,
                node.plot_height);
            plot_elements_[node.id] = plot.get();
            wrap->AppendChild(std::move(plot));
            std::string legend = node.series_labels;
            if (!node.x_label.empty() || !node.y_label.empty()) {
                if (!legend.empty()) legend += " | ";
                legend += node.x_label + (node.y_label.empty() ? "" : (" vs " + node.y_label));
            }
            if (!legend.empty()) append_text_child(*doc, *wrap, "div", "gui-plot-legend", legend);
            row_ptr->AppendChild(std::move(wrap));
        } else if (node.type == gui_range_slider_type || node.type == gui_scatter_type) {
            const bool scatter = node.type == gui_scatter_type;
            auto surface = data_instancer.InstanceElement(row_ptr, scatter ? "gui-scatter" : "gui-histogram", {});
            surface->SetInstancer(&data_instancer);
            surface->SetClass(scatter ? "gui-scatter" : "gui-histogram", true);
            surface->SetId(scatter ? control_id_for(node.id) : "gui-histogram-" + node.id);
            auto& data = static_cast<GuiDataSurface&>(*surface);
            data_surfaces_[node.id] = &data;
            if (scatter) {
                data.set_selection_handler([this, id = node.id](std::string ids) {
                    record_result("", "", commit_gui_scatter_selection(context_.operators, context_.document,
                        id, ids, context_.translate));
                });
            }
            row_ptr->AppendChild(std::move(surface));
            if (scatter) {
                const auto legend = node.x_label + (!node.x_label.empty() && !node.y_label.empty() ? " / " : "") +
                    node.y_label;
                if (!legend.empty()) append_text_child(*doc, *row_ptr, "div", "gui-plot-legend", legend);
            } else {
                const std::array<double, 3> values{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
                for (std::size_t axis = 0; axis < range_fields.size(); ++axis) {
                    auto wrapper = doc->CreateElement("div");
                    wrapper->SetClass("gui-data-field", true);
                    append_text_child(*doc, *wrapper, "span", "gui-data-label", localize(range_fields[axis]));
                    auto& input = append_data_input(*wrapper, node, control_id_for_axis(node.id, axis),
                        axis < 2 ? "range-endpoint" : "range-gamma", axis < 2 ? "range" : "text",
                        axis < 2 ? "gui-slider" : "gui-text", std::string(localize(range_fields[axis])));
                    input.SetAttribute("data-gui-axis", std::to_string(axis));
                    if (axis < 2) {
                        input.SetAttribute("orientation", "horizontal");
                        auto& readout = append_text_child(*doc, *wrapper, "span", "gui-hint",
                            format_real_draft(values[axis]));
                        readout.SetId(control_id_for_axis(node.id, axis) + "-readout");
                    }
                    row_ptr->AppendChild(std::move(wrapper));
                }
            }
        } else if (node.type == gui_channel_list_type) {
            for (std::size_t i = 0; i < node.channels.size(); ++i) {
                auto channel = doc->CreateElement("div");
                channel->SetClass("gui-channel", true);
                auto heading = doc->CreateElement("label");
                heading->SetClass("gui-checkbox-row", true);
                const auto key = channel_key(node.id, i);
                auto& check = append_checkbox(*heading, node, key + "-visible", "channel-visible", node.channels[i].name);
                check.SetAttribute("data-channel", std::to_string(i));
                auto swatch = doc->CreateElement("div");
                swatch->SetId(key + "-swatch");
                swatch->SetClass("gui-color-swatch", true);
                heading->AppendChild(std::move(swatch));
                append_text_child(*doc, *heading, "span", "gui-label", node.channels[i].name);
                channel->AppendChild(std::move(heading));
                auto fields = doc->CreateElement("div");
                fields->SetClass("gui-channel-fields", true);
                for (std::size_t j = 0; j < channel_fields.size(); ++j) {
                    auto field = doc->CreateElement("div");
                    append_text_child(*doc, *field, "span", "", localize(channel_fields[j]));
                    auto& input = append_data_input(*field, node, key + "-" + std::to_string(j),
                        "channel-value", "text", "gui-text", std::string(localize(channel_fields[j])));
                    input.SetAttribute("data-channel", std::to_string(i));
                    input.SetAttribute("data-channel-id", node.channels[i].id);
                    input.SetAttribute("data-gui-axis", std::to_string(j));
                    fields->AppendChild(std::move(field));
                }
                channel->AppendChild(std::move(fields));
                row_ptr->AppendChild(std::move(channel));
            }
        } else if (node.type == gui_file_picker_type) {
            auto field = doc->CreateElement("div");
            field->SetClass("gui-file-row", true);
            append_data_input(*field, node, control_id_for(node.id), "file-path", "text", "gui-text", node.label);
            auto button = doc->CreateElement("button");
            button->SetId(control_id_for(node.id) + "-browse");
            button->SetClass("gui-button", true);
            button->SetAttribute("data-gui-id", node.id);
            button->SetAttribute("data-gui-kind", "file-browse");
            button->AppendChild(doc->CreateTextNode(std::string(localize("Browse"))));
            field->AppendChild(std::move(button));
            row_ptr->AppendChild(std::move(field));
            if (!node.file_filters.empty())
                append_text_child(*doc, *row_ptr, "div", "gui-hint", node.file_filters);
        } else if (node.type == gui_image_type) {
            auto wrap = doc->CreateElement("div");
            wrap->SetId(control_id_for(node.id));
            wrap->SetClass("gui-image-wrap", true);
            Rml::ElementPtr img = image_instancer.InstanceElement(wrap.get(), "gui-image-canvas", {});
            img->SetInstancer(&image_instancer);
            img->SetId("gui-image-canvas-" + node.id);
            static_cast<GuiImageElement&>(*img).update_image(node.blob_data, node.image_max_height);
            image_elements_[node.id] = img.get();
            wrap->AppendChild(std::move(img));
            if (!node.caption.empty()) append_text_child(*doc, *wrap, "div", "gui-image-caption", node.caption);
            row_ptr->AppendChild(std::move(wrap));
        }

        if (!node.hint.empty()) append_text_child(*doc, *row_ptr, "div", "gui-hint", node.hint);
        parent.AppendChild(std::move(row));
    };

    for (const auto& root : tree) build_control(build_control, root, *element_, 0);
    for (const auto& root : tree) apply_node_values(root, nullptr);

    updating_ = false;
    structure_signature_ = build_structure_signature(tree, folder_expanded_);
    built_ = true;
    remember_view();
}

void InspectorModule::ControlsPane::rebuild_keeping_focus(const std::vector<GuiControlNode>& tree) {
    auto* context = element_ ? element_->GetContext() : nullptr;
    auto* focused = context ? context->GetFocusElement() : nullptr;
    auto inside = [this](Rml::Element* el) {
        for (; el; el = el->GetParentNode())
            if (el == element_) return true;
        return false;
    };
    if (!focused || focused == element_ || focused->GetId().empty() || !inside(focused)) return rebuild(tree);
    const std::string id = focused->GetId();
    const std::string kind = focused->GetAttribute<Rml::String>("data-gui-kind", "");
    const auto owner = focused->GetAttribute<Rml::String>("data-gui-id", "");
    const auto channel = focused->GetAttribute<Rml::String>("data-channel-id", "");
    const auto axis = focused->GetAttribute<Rml::String>("data-gui-axis", "");
    const bool text_kind = kind == "number" || kind == "vec3" || kind == "text" || kind == "color" ||
        kind == "slider-value" || kind == "range-gamma" || kind == "channel-value" || kind == "file-path";
    auto* control = text_kind ? dynamic_cast<Rml::ElementFormControl*>(focused) : nullptr;
    const auto value = control ? control->GetValue() : Rml::String();
    const auto shown = shown_.find(id);
    const bool edited = control && shown != shown_.end() && shown->second != value;
    int start = 0, end = 0;
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(control)) input->GetSelection(&start, &end, nullptr);
    rebuild(tree);
    auto* replacement = element_->GetElementById(id);
    if (kind == "channel-value") {
        replacement = nullptr;
        Rml::ElementList inputs;
        element_->GetElementsByTagName(inputs, "input");
        for (auto* input : inputs) {
            if (input->GetAttribute<Rml::String>("data-gui-id", "") == owner &&
                    input->GetAttribute<Rml::String>("data-channel-id", "") == channel &&
                    input->GetAttribute<Rml::String>("data-gui-axis", "") == axis) {
                replacement = input;
                break;
            }
        }
    }
    if (!replacement || replacement->HasAttribute("disabled") ||
            replacement->GetAttribute<Rml::String>("data-gui-kind", "") != kind) return;
    updating_ = true;
    auto* replaced = text_kind ? dynamic_cast<Rml::ElementFormControl*>(replacement) : nullptr;
    if (edited && replaced) replaced->SetValue(value);
    replacement->Focus();
    if (auto* input = dynamic_cast<Rml::ElementFormControlInput*>(replaced)) keep_selection(*input, value, start, end);
    updating_ = false;
}

void InspectorModule::ControlsPane::set_text_control(Rml::ElementFormControl& control, const std::string& key,
        const std::string& draft, Rml::Element* focused) {
    if (&control == focused && control.GetValue() != shown_[key]) return;
    auto* input = (&control == focused) ? dynamic_cast<Rml::ElementFormControlInput*>(&control) : nullptr;
    int start = 0, end = 0;
    Rml::String before;
    if (input) {
        input->GetSelection(&start, &end, nullptr);
        before = input->GetValue();
    }
    if (control.GetValue() != draft) control.SetValue(draft);
    shown_[key] = control.GetValue();
    if (input && input->GetValue() != before) keep_selection(*input, before, start, end);
}

void InspectorModule::ControlsPane::apply_node_values(const GuiControlNode& node, Rml::Element* focused) {
    if (node.type == gui_folder_type) {
        for (const auto& child : node.children) apply_node_values(child, focused);
        return;
    }
    if (node.type == gui_checkbox_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* el = element_->GetElementById(cid)) {
            if (node.bool_value) el->SetAttribute("checked", "checked");
            else el->RemoveAttribute("checked");
            shown_[cid] = node.bool_value ? "1" : "0";
        }
    } else if (node.type == gui_number_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, format_real_draft(node.real_value), focused);
    } else if (node.type == gui_slider_type) {
        const std::string cid = control_id_for(node.id);
        const std::string val_str = format_real_draft(node.real_value);
        if (auto* el = element_->GetElementById(cid)) {
            el->SetAttribute("min", format_real_draft(node.min_real.value_or(0.0)));
            el->SetAttribute("max", format_real_draft(node.max_real.value_or(1.0)));
            el->SetAttribute("step", format_real_draft(node.step));
            if (auto* control = dynamic_cast<Rml::ElementFormControl*>(el)) {
                if (control->GetValue() != val_str) control->SetValue(val_str);
            }
            shown_[cid] = val_str;
        }
        const auto key = "gui-slider-val-" + node.id;
        if (auto* number = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key)))
            set_text_control(*number, key, val_str, focused);
    } else if (node.type == gui_vector3_type) {
        const std::array<double, 3> comps{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const std::string cid = control_id_for_axis(node.id, axis);
            if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
                set_text_control(*control, cid, format_real_draft(comps[axis]), focused);
        }
    } else if (node.type == gui_text_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, node.text_value, focused);
    } else if (node.type == gui_dropdown_type) {
        const std::string cid = control_id_for(node.id);
        if (auto* sel = dynamic_cast<Rml::ElementFormControlSelect*>(element_->GetElementById(cid))) {
            if (sel->GetValue() != node.text_value) sel->SetValue(node.text_value);
            shown_[cid] = sel->GetValue();
        }
    } else if (node.type == gui_color_type) {
        const std::string cid = control_id_for(node.id);
        const std::string hex = format_color(node.color_value);
        if (auto* control = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(cid)))
            set_text_control(*control, cid, hex, focused);
        if (color_swatches_[node.id] != hex) {
            if (auto* swatch = element_->GetElementById("gui-swatch-" + node.id))
                swatch->SetProperty("background-color", hex);
            color_swatches_[node.id] = hex;
        }
    } else if (node.type == gui_plot_type) {
        if (const auto it = plot_elements_.find(node.id); it != plot_elements_.end() && it->second)
            static_cast<GuiPlotElement&>(*it->second).update_plot(
                node.blob_x, node.blob_y, node.series_labels, node.plot_height);
    } else if (node.type == gui_range_slider_type || node.type == gui_scatter_type) {
        if (const auto it = data_surfaces_.find(node.id); it != data_surfaces_.end())
            static_cast<GuiDataSurface&>(*it->second).update(node);
        if (node.type == gui_range_slider_type) {
            editable_data_.insert_or_assign(node.id, node);
            const std::array values{node.vec3_value.x, node.vec3_value.y, node.vec3_value.z};
            for (std::size_t axis = 0; axis < values.size(); ++axis) {
                const auto key = control_id_for_axis(node.id, axis);
                auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key));
                if (!input || active_range_.get() == input) continue;
                if (axis < 2) {
                    input->SetAttribute("min", format_real_draft(node.min_real.value_or(0.0)));
                    input->SetAttribute("max", format_real_draft(node.max_real.value_or(1.0)));
                    input->SetAttribute("step", format_real_draft(node.step));
                }
                set_text_control(*input, key, format_real_draft(values[axis]), axis == 2 ? focused : nullptr);
                if (axis < 2) {
                    if (auto* readout = element_->GetElementById(key + "-readout")) {
                        while (auto* c = readout->GetFirstChild()) readout->RemoveChild(c);
                        if (auto* doc = readout->GetOwnerDocument())
                            readout->AppendChild(doc->CreateTextNode(format_real_draft(values[axis])));
                    }
                }
            }
        }
    } else if (node.type == gui_channel_list_type) {
        editable_data_.insert_or_assign(node.id, node);
        for (std::size_t i = 0; i < node.channels.size(); ++i) {
            const auto& channel = node.channels[i];
            const auto key = channel_key(node.id, i);
            if (auto* check = element_->GetElementById(key + "-visible")) {
                set_checked(*check, channel.visible);
                shown_[key + "-visible"] = channel.visible ? "1" : "0";
            }
            if (auto* swatch = element_->GetElementById(key + "-swatch")) {
                if (auto color = parse_color(channel.color)) swatch->SetProperty("background-color", format_color(*color));
                else swatch->RemoveProperty("background-color");
            }
            for (std::size_t j = 0; j < channel_values.size(); ++j) {
                const auto field = key + "-" + std::to_string(j);
                if (auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(field)))
                    set_text_control(*input, field, format_real_draft(channel.*channel_values[j]), focused);
            }
        }
    } else if (node.type == gui_file_picker_type) {
        editable_data_.insert_or_assign(node.id, node);
        const auto key = control_id_for(node.id);
        if (auto* input = dynamic_cast<Rml::ElementFormControl*>(element_->GetElementById(key))) {
            input->SetAttribute("placeholder", node.placeholder);
            set_text_control(*input, key, node.text_value, focused);
        }
        if (auto* button = element_->GetElementById(key + "-browse")) {
            if (node.disabled) button->SetAttribute("disabled", "");
            else button->RemoveAttribute("disabled");
        }
    } else if (node.type == gui_image_type) {
        if (const auto it = image_elements_.find(node.id); it != image_elements_.end() && it->second)
            static_cast<GuiImageElement&>(*it->second).update_image(node.blob_data, node.image_max_height);
    }
}

void InspectorModule::ControlsPane::refresh_values() {
    if (!element_) return;
    const auto tree = project_gui_tree(view(), stream_overrides_);
    const std::string next_sig = build_structure_signature(tree, folder_expanded_);
    if (next_sig != structure_signature_ || shown_language_ != language_revision()) {
        if (active_range_) return;
        rebuild_keeping_focus(tree);
        return;
    }
    auto* focused = element_->GetContext() ? element_->GetContext()->GetFocusElement() : nullptr;
    updating_ = true;
    for (const auto& root : tree) apply_node_values(root, focused);
    updating_ = false;
    remember_view();
}

} // namespace rmlui_visual
