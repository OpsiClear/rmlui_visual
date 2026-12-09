#pragma once

#include <rmlui_visual/document.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/translate.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

inline constexpr auto controls_view = "inspector.controls";

using GuiStreamOverrides = std::map<std::string, Properties, std::less<>>;

struct GuiChannelEntry {
    std::string id, name, color;
    bool visible = true;
    double min_val = 0.0, max_val = 1.0, gamma = 1.0, opacity = 1.0;
};

struct GuiScatterPoint {
    std::string id;
    double x = 0.0, y = 0.0;
    std::optional<double> color;
};

struct GuiControlNode {
    std::string id;
    std::string type;
    std::string label;
    std::string hint;
    double order = 0.0;
    bool disabled = false;
    bool expand_by_default = true;
    bool bool_value = false;
    std::int64_t int_value = 0;
    double real_value = 0.0;
    std::optional<double> min_real;
    std::optional<double> max_real;
    double step = 0.1;
    Vec3 vec3_value{0.0, 0.0, 0.0};
    std::optional<Vec3> min_vec3;
    std::optional<Vec3> max_vec3;
    std::string text_value;
    std::vector<std::string> options;
    DocumentColor color_value{0.78, 0.78, 0.78, 1.0};
    std::string markdown_content;
    std::optional<Blob> blob_x;
    std::optional<Blob> blob_y;
    std::optional<Blob> blob_data;
    std::string series_labels;
    std::string x_label;
    std::string y_label;
    std::string caption;
    std::string format;
    double plot_height = 180.0;
    double image_max_height = 240.0;
    std::vector<double> histogram;
    std::vector<GuiScatterPoint> points;
    std::vector<std::string> selected_ids;
    std::vector<GuiChannelEntry> channels;
    std::string file_mode, file_filters, placeholder;
    std::vector<GuiControlNode> children;
};

struct DecodedPlotSeries {
    struct Series {
        std::string label;
        std::vector<double> values;
    };

    std::vector<double> x;
    std::vector<Series> series;
};

struct MarkdownLine {
    enum class Kind { Heading12, Heading3, Bullet, Paragraph, Blank };

    Kind kind = Kind::Paragraph;
    std::string text;
};

bool is_supported_gui_control_type(std::string_view type);
std::vector<GuiControlNode> project_gui_tree(const EvaluatedView& view, const GuiStreamOverrides* streams = nullptr);
std::vector<std::string> parse_dropdown_options(std::string_view raw);
std::vector<MarkdownLine> parse_markdown_lines(std::string_view content);
DecodedPlotSeries decode_plot_series(const Blob& x, const Blob& y, std::string_view series_labels = {});
std::optional<std::vector<GuiChannelEntry>> parse_gui_channels(std::string_view json);
std::string serialize_gui_channels(const std::vector<GuiChannelEntry>& channels);
std::vector<std::string> parse_gui_ids(std::string_view ids);

OperatorResult commit_gui_range_slider(OperatorRegistry& operators, const Document& document, std::string_view id,
    double min_val, double max_val, double gamma, const Translate* translate = nullptr);
OperatorResult commit_gui_scatter_selection(OperatorRegistry& operators, const Document& document,
    std::string_view id, std::string_view selected_ids, const Translate* translate = nullptr);
OperatorResult commit_gui_channel_list(OperatorRegistry& operators, const Document& document, std::string_view id,
    std::string_view channels_json, const Translate* translate = nullptr);
OperatorResult commit_gui_file_picker(OperatorRegistry& operators, const Document& document, std::string_view id,
    std::string_view path, const Translate* translate = nullptr);

OperatorResult click_gui_button(OperatorRegistry& operators, const EvaluatedView& view, std::string_view id,
    const Translate* translate = nullptr);
OperatorResult commit_gui_checkbox(OperatorRegistry& operators, const Document& document, std::string_view id,
    bool checked, const Translate* translate = nullptr);
OperatorResult commit_gui_number(OperatorRegistry& operators, const EvaluatedView& view, std::string_view id,
    std::string_view draft, const Translate* translate = nullptr);
OperatorResult commit_gui_slider(OperatorRegistry& operators, const Document& document, std::string_view id,
    double value, const Translate* translate = nullptr);
OperatorResult commit_gui_vector3_component(OperatorRegistry& operators, const EvaluatedView& view,
    std::string_view id, std::size_t axis, std::string_view draft, const Translate* translate = nullptr);
OperatorResult commit_gui_text(OperatorRegistry& operators, const Document& document, std::string_view id,
    std::string_view value, const Translate* translate = nullptr);
OperatorResult commit_gui_dropdown(OperatorRegistry& operators, const Document& document, std::string_view id,
    std::string_view value, const Translate* translate = nullptr);
OperatorResult commit_gui_color(OperatorRegistry& operators, const Document& document, std::string_view id,
    std::string_view draft, const Translate* translate = nullptr);

} // namespace rmlui_visual
