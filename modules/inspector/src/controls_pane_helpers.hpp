#pragma once

#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/module.hpp>
#include <rmlui_visual/scene_types.hpp>

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/StringUtilities.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rmlui_visual::inspector_detail {

inline constexpr auto controls_pane_id = controls_view;
inline constexpr std::array<const char*, 5> chart_color_vars = {
    "--vscode-charts-blue",
    "--vscode-charts-orange",
    "--vscode-charts-green",
    "--vscode-charts-purple",
    "--vscode-charts-red",
};

inline constexpr std::array range_fields{message("Minimum"), message("Maximum"), message("Gamma")};
inline constexpr std::array channel_fields{message("Min"), message("Max"), message("Gamma"), message("Opacity")};
inline constexpr std::array channel_values{&GuiChannelEntry::min_val, &GuiChannelEntry::max_val,
    &GuiChannelEntry::gamma, &GuiChannelEntry::opacity};

inline std::uint64_t types_revision(const ModuleContext& context) {
    return context.types ? context.types->revision() : 0;
}

inline std::string format_real_draft(double value) {
    if (!std::isfinite(value)) return "0";
    if (value == 0.0) value = 0.0;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(10) << value;
    return out.str();
}

inline std::string control_id_for(std::string_view id) { return "gui-ctrl-" + std::string(id); }

inline std::string control_id_for_axis(std::string_view id, std::size_t axis) {
    const char suffix = axis == 0 ? 'x' : axis == 1 ? 'y' : 'z';
    return "gui-ctrl-" + std::string(id) + "-" + suffix;
}

inline std::string channel_key(std::string_view id, std::size_t index) {
    return control_id_for(id) + "-channel-" + std::to_string(index);
}

inline void keep_selection(Rml::ElementFormControlInput& input, const Rml::String& before, int start, int end) {
    const auto after = input.GetValue();
    const auto length = static_cast<int>(Rml::StringUtilities::LengthUTF8(before));
    const auto now = static_cast<int>(Rml::StringUtilities::LengthUTF8(after));
    if (after != before && length > 0 && start == 0 && end == length) input.SetSelectionRange(0, now);
    else input.SetSelectionRange(std::min(start, now), std::min(end, now));
}

inline std::vector<std::string> dropdown_choices_for(const GuiControlNode& node) {
    auto choices = node.options;
    if (!node.text_value.empty() &&
            std::find(choices.begin(), choices.end(), node.text_value) == choices.end()) {
        choices.insert(choices.begin(), node.text_value);
    }
    return choices;
}

inline void append_structure_signature(const std::vector<GuiControlNode>& nodes,
        const std::unordered_map<std::string, bool>& expanded, std::string& out) {
    for (const auto& node : nodes) {
        out += node.id + ":" + node.type + ":" + node.label + ":" + node.hint + ":" +
            (node.disabled ? "1" : "0");
        if (node.type == gui_folder_type) {
            const auto it = expanded.find(node.id);
            const bool open = it != expanded.end() ? it->second : node.expand_by_default;
            out += open ? ":open" : ":closed";
        } else if (node.type == gui_dropdown_type) {
            for (const auto& opt : dropdown_choices_for(node)) out += "," + opt;
        } else if (node.type == gui_markdown_type) {
            out += ":" + std::to_string(node.markdown_content.size()) + ":" + node.markdown_content;
        } else if (node.type == gui_plot_type || node.type == gui_scatter_type) {
            out += ":" + node.series_labels + ":" + node.x_label + ":" + node.y_label;
        } else if (node.type == gui_channel_list_type) {
            for (const auto& channel : node.channels)
                out += ":" + std::to_string(channel.id.size()) + ":" + channel.id +
                    ":" + std::to_string(channel.name.size()) + ":" + channel.name;
        } else if (node.type == gui_image_type) {
            out += ":" + node.caption + ":" + node.format;
        }
        out += ";";
        if (!node.children.empty()) {
            out += "{";
            append_structure_signature(node.children, expanded, out);
            out += "}";
        }
    }
}

inline std::string build_structure_signature(const std::vector<GuiControlNode>& tree,
        const std::unordered_map<std::string, bool>& expanded) {
    if (tree.empty()) return "<empty>";
    std::string sig;
    append_structure_signature(tree, expanded, sig);
    return sig;
}

inline Rml::Element& append_text_child(Rml::ElementDocument& doc, Rml::Element& parent, std::string_view tag,
        std::string_view cls, std::string_view text) {
    auto el = doc.CreateElement(Rml::String(tag));
    if (!cls.empty()) el->SetClass(Rml::String(cls), true);
    if (!text.empty()) el->AppendChild(doc.CreateTextNode(Rml::String(text)));
    return *parent.AppendChild(std::move(el));
}

inline void append_labeled_row(Rml::ElementDocument& doc, const GuiControlNode& node, Rml::ElementPtr& row_out,
        bool include_label = true) {
    row_out = doc.CreateElement("div");
    row_out->SetClass("gui-row", true);
    if (include_label) append_text_child(doc, *row_out, "div", "gui-label", node.label);
}

inline void set_checked(Rml::Element& element, bool checked) {
    if (checked) element.SetAttribute("checked", "");
    else element.RemoveAttribute("checked");
}

inline Rml::ElementFormControl& append_data_input(Rml::Element& parent, const GuiControlNode& node,
        const std::string& key, const char* kind, const char* type, const char* css, const std::string& label) {
    auto input = parent.GetOwnerDocument()->CreateElement("input");
    input->SetId(key);
    input->SetClass(css, true);
    input->SetAttribute("type", type);
    input->SetAttribute("data-gui-id", node.id);
    input->SetAttribute("data-gui-kind", kind);
    input->SetAttribute("aria-label", label);
    if (node.disabled) input->SetAttribute("disabled", "");
    return static_cast<Rml::ElementFormControl&>(*parent.AppendChild(std::move(input)));
}

inline Rml::ElementFormControl& append_checkbox(Rml::Element& parent, const GuiControlNode& node,
        const std::string& key, const char* kind, const std::string& label) {
    auto& input = append_data_input(parent, node, key, kind, "checkbox", "gui-checkbox", label);
    input.SetInnerRML("<rv-symbol class=\"gui-checkmark\" aria-hidden=\"true\" name=\"check\" />"
        "<span class=\"gui-check-focus\" aria-hidden=\"true\" />");
    return input;
}

inline double finite_draft(const std::string& draft) {
    std::istringstream input(draft);
    input.imbue(std::locale::classic());
    double value;
    if (input >> value && (input >> std::ws).eof() && std::isfinite(value)) return value;
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace rmlui_visual::inspector_detail
