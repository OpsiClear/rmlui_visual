#include <rmlui_visual/document_gui_model.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/property_field.hpp>
#include <rmlui_visual/scene_types.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

std::string trimmed(std::string_view text) {
    constexpr auto space = " \t\r\n";
    const auto first = text.find_first_not_of(space);
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(space) - first + 1));
}

template <typename T>
T read_unaligned(const std::uint8_t* ptr) {
    T out{};
    std::memcpy(&out, ptr, sizeof(T));
    return out;
}

template <typename T>
std::vector<double> unpack_numeric_array(const std::uint8_t* raw, std::size_t byte_size) {
    const std::size_t count = byte_size / sizeof(T);
    std::vector<double> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = static_cast<double>(read_unaligned<T>(raw + i * sizeof(T)));
    }
    return out;
}

std::vector<double> decode_blob_numbers(const Blob& blob) {
    if (blob.empty()) return {};
    const auto* raw = blob.bytes();
    const std::size_t nbytes = blob.byte_size();
    switch (blob.dtype) {
    case BlobDType::Float32: return unpack_numeric_array<float>(raw, nbytes);
    case BlobDType::Float64: return unpack_numeric_array<double>(raw, nbytes);
    case BlobDType::Int8: return unpack_numeric_array<std::int8_t>(raw, nbytes);
    case BlobDType::Bytes:
    case BlobDType::UInt8: return unpack_numeric_array<std::uint8_t>(raw, nbytes);
    case BlobDType::Int16: return unpack_numeric_array<std::int16_t>(raw, nbytes);
    case BlobDType::UInt16: return unpack_numeric_array<std::uint16_t>(raw, nbytes);
    case BlobDType::Int32: return unpack_numeric_array<std::int32_t>(raw, nbytes);
    case BlobDType::UInt32: return unpack_numeric_array<std::uint32_t>(raw, nbytes);
    case BlobDType::Int64: return unpack_numeric_array<std::int64_t>(raw, nbytes);
    case BlobDType::UInt64: return unpack_numeric_array<std::uint64_t>(raw, nbytes);
    }
    return {};
}

const DocumentValue* resolve_gui_value(const EvaluatedView& view, const GuiStreamOverrides* streams,
        std::string_view id, std::string_view prop) {
    if (streams) {
        if (const auto obj = streams->find(id); obj != streams->end()) {
            if (const auto it = obj->second.find(prop); it != obj->second.end()) return &it->second;
        }
    }
    return view.get(id, prop);
}

bool prop_bool(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, bool fallback) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* b = std::get_if<bool>(val)) return *b;
    }
    return fallback;
}

std::int64_t prop_int(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, std::int64_t fallback) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* iv = std::get_if<std::int64_t>(val)) return *iv;
        if (const auto* dv = std::get_if<double>(val); dv && std::isfinite(*dv)) return static_cast<std::int64_t>(*dv);
    }
    return fallback;
}

std::optional<double> prop_opt_real(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* dv = std::get_if<double>(val); dv && std::isfinite(*dv)) return *dv;
        if (const auto* iv = std::get_if<std::int64_t>(val)) return static_cast<double>(*iv);
    }
    return std::nullopt;
}

double prop_real(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, double fallback) {
    return prop_opt_real(view, streams, id, prop).value_or(fallback);
}

std::string prop_string(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, std::string fallback = {}) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* s = std::get_if<std::string>(val)) return *s;
    }
    return fallback;
}

std::optional<Vec3> prop_opt_vec3(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* v = std::get_if<Vec3>(val)) return *v;
    }
    return std::nullopt;
}

Vec3 prop_vec3(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, Vec3 fallback = {}) {
    return prop_opt_vec3(view, streams, id, prop).value_or(fallback);
}

DocumentColor prop_color(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop, DocumentColor fallback) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* c = std::get_if<DocumentColor>(val)) return *c;
    }
    return fallback;
}

std::optional<Blob> prop_blob(const EvaluatedView& view, const GuiStreamOverrides* streams, std::string_view id,
        std::string_view prop) {
    if (const auto* val = resolve_gui_value(view, streams, id, prop)) {
        if (const auto* b = std::get_if<Blob>(val)) return *b;
    }
    return std::nullopt;
}

std::optional<double> parse_finite_real(std::string_view draft) {
    const std::string copy = trimmed(draft);
    if (copy.empty()) return std::nullopt;
    std::istringstream input(copy);
    input.imbue(std::locale::classic());
    double value = 0.0;
    if (!(input >> std::noskipws >> value) || !input.eof() || !std::isfinite(value)) return std::nullopt;
    return value;
}

class ChannelJsonReader {
    std::string_view input_;

    std::optional<unsigned> hex_quad() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            if (input_.empty()) return std::nullopt;
            const char digit = input_.front();
            input_.remove_prefix(1);
            value *= 16;
            if (digit >= '0' && digit <= '9') value += digit - '0';
            else if (digit >= 'a' && digit <= 'f') value += digit - 'a' + 10;
            else if (digit >= 'A' && digit <= 'F') value += digit - 'A' + 10;
            else return std::nullopt;
        }
        return value;
    }

    bool append_unicode(std::string& output) {
        auto code = hex_quad();
        if (!code) return false;
        if (*code >= 0xd800 && *code <= 0xdbff) {
            if (input_.substr(0, 2) != "\\u") return false;
            input_.remove_prefix(2);
            const auto tail = hex_quad();
            if (!tail || *tail < 0xdc00 || *tail > 0xdfff) return false;
            *code = 0x10000 + ((*code - 0xd800) << 10) + (*tail - 0xdc00);
        } else if (*code >= 0xdc00 && *code <= 0xdfff) {
            return false;
        }
        if (*code < 0x80) {
            output += static_cast<char>(*code);
            return true;
        }
        const int continuation = *code < 0x800 ? 1 : *code < 0x10000 ? 2 : 3;
        const unsigned prefix = continuation == 1 ? 0xc0 : continuation == 2 ? 0xe0 : 0xf0;
        output += static_cast<char>(prefix | (*code >> (6 * continuation)));
        for (int i = continuation - 1; i >= 0; --i)
            output += static_cast<char>(0x80 | ((*code >> (6 * i)) & 0x3f));
        return true;
    }

    bool digits() {
        const auto size = input_.size();
        while (!input_.empty() && input_.front() >= '0' && input_.front() <= '9') input_.remove_prefix(1);
        return size != input_.size();
    }

    void space() {
        const auto first = input_.find_first_not_of(" \t\r\n");
        input_.remove_prefix(first == std::string_view::npos ? input_.size() : first);
    }

    bool take(char token) {
        if (input_.empty() || input_.front() != token) return false;
        input_.remove_prefix(1);
        return true;
    }

public:
    explicit ChannelJsonReader(std::string_view input) : input_(input) {}

    bool consume(char token) {
        space();
        return take(token);
    }

    bool done() {
        space();
        return input_.empty();
    }

    bool literal(std::string_view token) {
        space();
        if (input_.substr(0, token.size()) != token) return false;
        input_.remove_prefix(token.size());
        return true;
    }

    bool string(std::string& output) {
        if (!consume('"')) return false;
        output.clear();
        while (!input_.empty()) {
            const char character = input_.front();
            input_.remove_prefix(1);
            if (character == '"') return true;
            if (static_cast<unsigned char>(character) < 32) return false;
            if (character != '\\') {
                output += character;
                continue;
            }
            if (input_.empty()) return false;
            const char escape = input_.front();
            input_.remove_prefix(1);
            switch (escape) {
            case '"': case '\\': case '/': output += escape; break;
            case 'b': output += '\b'; break;
            case 'f': output += '\f'; break;
            case 'n': output += '\n'; break;
            case 'r': output += '\r'; break;
            case 't': output += '\t'; break;
            case 'u': if (!append_unicode(output)) return false; break;
            default: return false;
            }
        }
        return false;
    }

    bool number(double& output) {
        space();
        const auto start = input_;
        take('-');
        if (!take('0') && !digits()) return false;
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return false;
        }
        const auto value = parse_finite_real(start.substr(0, start.size() - input_.size()));
        if (!value) return false;
        output = *value;
        return true;
    }

    bool skip_value(int depth = 0) {
        if (depth == 32 || done()) return false;
        const char token = input_.front();
        if (token == '{' || token == '[') {
            take(token);
            const char end = token == '{' ? '}' : ']';
            if (consume(end)) return true;
            do {
                std::string key;
                if (token == '{' && (!string(key) || !consume(':'))) return false;
                if (!skip_value(depth + 1)) return false;
            } while (consume(','));
            return consume(end);
        }
        std::string value;
        double number_value = 0.0;
        if (token == '"') return string(value);
        return literal("true") || literal("false") || literal("null") || number(number_value);
    }
};

void write_json_string(std::ostream& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output << '"';
    for (const unsigned char c : value) {
        if (c == '"' || c == '\\') output << '\\' << c;
        else if (c < 32) output << "\\u00" << hex[c >> 4] << hex[c & 15];
        else output << c;
    }
    output << '"';
}

std::pair<double, double> range_bounds(double lower, double upper) {
    return lower < upper ? std::pair{lower, upper} : std::pair{0.0, 1.0};
}

Vec3 clamp_range(Vec3 range, double lower, double upper) {
    range.x = std::clamp(std::isfinite(range.x) ? range.x : lower, lower, upper);
    range.y = std::clamp(std::isfinite(range.y) ? range.y : upper, range.x, upper);
    range.z = std::max(1e-6, std::isfinite(range.z) ? range.z : 1.0);
    return range;
}

std::vector<double> numeric_values(const std::optional<Blob>& blob) {
    if (!blob || blob->shape.size() > 1) return {};
    const auto stride = blob_dtype_size(blob->dtype);
    return stride && blob->byte_size() % stride == 0 ? decode_blob_numbers(*blob) : std::vector<double>{};
}

std::vector<double> normalized_histogram(const std::optional<Blob>& blob) {
    auto values = numeric_values(blob);
    double peak = 0.0;
    for (auto& value : values) {
        if (!std::isfinite(value) || value < 0.0) value = 0.0;
        peak = std::max(peak, value);
    }
    if (peak > 0.0) for (auto& value : values) value /= peak;
    return values;
}

OperatorResult refuse(const Translate* translate, std::string_view english) {
    OperatorResult result;
    result.reason = translated(translate, english);
    return result;
}

OperatorResult set_gui_property(OperatorRegistry& operators, std::string_view id, std::string_view property,
        DocumentValue value, const Translate* translate) {
    return run_guarded(operators, [&] {
        return operators.run(scene_set_property_operator, {
            {"object", std::string(id)},
            {"property", std::string(property)},
            {"value", std::move(value)},
        });
    }, translate);
}

std::optional<GuiControlNode> build_node(const EvaluatedView& view, const GuiStreamOverrides* streams,
        std::string_view id, std::unordered_set<std::string>& seen) {
    const std::string key(id);
    if (!seen.insert(key).second) return std::nullopt;
    const auto type = std::string(view.document().type(id));
    const auto* schema = find_scene_type_schema(type);
    if (!schema || schema->category != SceneTypeCategory::Gui) return std::nullopt;
    if (!prop_bool(view, streams, id, object_visible_property, true)) return std::nullopt;

    GuiControlNode node;
    node.id = key;
    node.type = type;
    node.label = prop_string(view, streams, id, "label", key);
    if (node.label.empty()) node.label = key;
    node.hint = prop_string(view, streams, id, "hint");
    node.order = prop_real(view, streams, id, "order", 0.0);
    node.disabled = prop_bool(view, streams, id, "disabled", false);

    if (type == gui_folder_type) {
        node.expand_by_default = prop_bool(view, streams, id, "expand_by_default", true);
    } else if (type == gui_button_type) {
        node.int_value = prop_int(view, streams, id, "clicks", 0);
    } else if (type == gui_checkbox_type) {
        node.bool_value = prop_bool(view, streams, id, "value", false);
    } else if (type == gui_number_type) {
        node.real_value = prop_real(view, streams, id, "value", 0.0);
        node.min_real = prop_opt_real(view, streams, id, "min");
        node.max_real = prop_opt_real(view, streams, id, "max");
        node.step = std::max(1e-6, prop_real(view, streams, id, "step", 0.1));
    } else if (type == gui_slider_type) {
        node.min_real = prop_real(view, streams, id, "min", 0.0);
        node.max_real = prop_real(view, streams, id, "max", 1.0);
        if (*node.max_real <= *node.min_real) node.max_real = *node.min_real + 1.0;
        node.step = std::max(1e-6, prop_real(view, streams, id, "step", 0.01));
        node.real_value = prop_real(view, streams, id, "value", 0.5);
    } else if (type == gui_vector3_type) {
        node.vec3_value = prop_vec3(view, streams, id, "value", {0.0, 0.0, 0.0});
        node.min_vec3 = prop_opt_vec3(view, streams, id, "min");
        node.max_vec3 = prop_opt_vec3(view, streams, id, "max");
        node.step = std::max(1e-6, prop_real(view, streams, id, "step", 0.1));
    } else if (type == gui_text_type) {
        node.text_value = prop_string(view, streams, id, "value");
    } else if (type == gui_dropdown_type) {
        node.text_value = prop_string(view, streams, id, "value");
        node.options = parse_dropdown_options(prop_string(view, streams, id, "options"));
    } else if (type == gui_color_type) {
        node.color_value = prop_color(view, streams, id, "value", {0.78, 0.78, 0.78, 1.0});
    } else if (type == gui_markdown_type) {
        node.markdown_content = prop_string(view, streams, id, "content");
    } else if (type == gui_plot_type) {
        node.blob_x = prop_blob(view, streams, id, "x");
        node.blob_y = prop_blob(view, streams, id, "y");
        node.series_labels = prop_string(view, streams, id, "series_labels");
        node.x_label = prop_string(view, streams, id, "x_label");
        node.y_label = prop_string(view, streams, id, "y_label");
        node.plot_height = std::max(80.0, prop_real(view, streams, id, "height", 180.0));
    } else if (type == gui_range_slider_type) {
        const auto [lower, upper] = range_bounds(prop_real(view, streams, id, "bounds_min", 0.0),
            prop_real(view, streams, id, "bounds_max", 1.0));
        node.min_real = lower;
        node.max_real = upper;
        node.step = std::max(1e-6, prop_real(view, streams, id, "step", 0.01));
        node.vec3_value = clamp_range(prop_vec3(view, streams, id, "range", {0.0, 1.0, 1.0}), lower, upper);
        node.histogram = normalized_histogram(prop_blob(view, streams, id, "histogram"));
    } else if (type == gui_scatter_type) {
        const auto x = numeric_values(prop_blob(view, streams, id, "x"));
        const auto y = numeric_values(prop_blob(view, streams, id, "y"));
        const auto colors = numeric_values(prop_blob(view, streams, id, "color_values"));
        const auto ids = parse_gui_ids(prop_string(view, streams, id, "point_ids"));
        const auto count = std::min(x.size(), y.size());
        for (std::size_t i = 0; i < count; ++i) {
            if (!std::isfinite(x[i]) || !std::isfinite(y[i])) continue;
            node.points.push_back({i < ids.size() && !ids[i].empty() ? ids[i] : std::to_string(i), x[i], y[i],
                i < colors.size() && std::isfinite(colors[i]) ? std::optional(colors[i]) : std::nullopt});
        }
        node.selected_ids = parse_gui_ids(prop_string(view, streams, id, "selected_ids"));
        node.x_label = prop_string(view, streams, id, "x_label");
        node.y_label = prop_string(view, streams, id, "y_label");
        node.plot_height = std::max(80.0, prop_real(view, streams, id, "height", 200.0));
    } else if (type == gui_channel_list_type) {
        node.channels = parse_gui_channels(prop_string(view, streams, id, "channels_json", "[]")).value_or(
            std::vector<GuiChannelEntry>{});
    } else if (type == gui_file_picker_type) {
        node.text_value = prop_string(view, streams, id, "path");
        node.file_mode = prop_string(view, streams, id, "mode", "open_file");
        if (node.file_mode != "open_folder" && node.file_mode != "save_file") node.file_mode = "open_file";
        node.file_filters = prop_string(view, streams, id, "filters");
        node.placeholder = prop_string(view, streams, id, "placeholder");
    } else if (type == gui_image_type) {
        node.blob_data = prop_blob(view, streams, id, "data");
        node.format = prop_string(view, streams, id, "format", "png");
        node.caption = prop_string(view, streams, id, "caption");
        node.image_max_height = std::max(40.0, prop_real(view, streams, id, "max_height", 240.0));
    }

    for (const auto& child_id : view.document().children(id)) {
        if (auto child = build_node(view, streams, child_id, seen)) node.children.push_back(std::move(*child));
    }
    std::sort(node.children.begin(), node.children.end(), [](const GuiControlNode& a, const GuiControlNode& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.id < b.id;
    });
    return node;
}

} // namespace

std::vector<std::string> parse_gui_ids(std::string_view ids) {
    std::vector<std::string> result;
    while (!ids.empty()) {
        const auto end = ids.find_first_of(",\r\n");
        result.push_back(trimmed(ids.substr(0, end)));
        if (end == std::string_view::npos) break;
        ids.remove_prefix(end + (ids.substr(end, 2) == "\r\n" ? 2 : 1));
    }
    return result;
}

std::optional<std::vector<GuiChannelEntry>> parse_gui_channels(std::string_view json) {
    ChannelJsonReader reader(json);
    std::vector<GuiChannelEntry> entries;
    std::unordered_set<std::string> ids;
    if (!reader.consume('[')) return std::nullopt;
    if (reader.consume(']')) return reader.done() ? std::optional(entries) : std::nullopt;
    do {
        if (!reader.consume('{')) return std::nullopt;
        GuiChannelEntry entry;
        if (!reader.consume('}')) {
            do {
                std::string key;
                if (!reader.string(key) || !reader.consume(':')) return std::nullopt;
                bool valid;
                if (key == "id") valid = reader.string(entry.id);
                else if (key == "name") valid = reader.string(entry.name);
                else if (key == "color") valid = reader.string(entry.color);
                else if (key == "visible") {
                    entry.visible = reader.literal("true");
                    valid = entry.visible || reader.literal("false");
                } else if (key == "min") valid = reader.number(entry.min_val);
                else if (key == "max") valid = reader.number(entry.max_val);
                else if (key == "gamma") valid = reader.number(entry.gamma);
                else if (key == "opacity") valid = reader.number(entry.opacity);
                else valid = reader.skip_value();
                if (!valid) return std::nullopt;
            } while (reader.consume(','));
            if (!reader.consume('}')) return std::nullopt;
        }
        if (entry.id.empty() || !ids.insert(entry.id).second) return std::nullopt;
        if (entry.name.empty()) entry.name = entry.id;
        if (entry.min_val > entry.max_val) entry.min_val = entry.max_val;
        entry.gamma = std::max(1e-6, entry.gamma);
        entry.opacity = std::clamp(entry.opacity, 0.0, 1.0);
        entries.push_back(std::move(entry));
    } while (reader.consume(','));
    if (!reader.consume(']') || !reader.done()) return std::nullopt;
    return entries;
}

std::string serialize_gui_channels(const std::vector<GuiChannelEntry>& channels) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha << '[';
    const char* separator = "";
    for (const auto& entry : channels) {
        output << separator << "{\"id\":";
        write_json_string(output, entry.id);
        output << ",\"name\":";
        write_json_string(output, entry.name);
        output << ",\"visible\":" << entry.visible << ",\"color\":";
        write_json_string(output, entry.color);
        const auto write_number = [&](const char* key, double value) {
            output << ",\"" << key << "\":";
            if (std::isfinite(value)) output << value;
            else output << "null";
        };
        write_number("min", entry.min_val);
        write_number("max", entry.max_val);
        write_number("gamma", entry.gamma);
        write_number("opacity", entry.opacity);
        output << '}';
        separator = ",";
    }
    output << ']';
    return output.str();
}

OperatorResult commit_gui_range_slider(OperatorRegistry& operators, const Document& document, std::string_view id,
        double min_val, double max_val, double gamma, const Translate* translate) {
    if (!document.contains(id) || document.type(id) != gui_range_slider_type) return refuse(translate, message("The control does not exist."));
    if (!std::isfinite(min_val) || !std::isfinite(max_val) || !std::isfinite(gamma))
        return refuse(translate, message("Enter a finite number."));
    const auto bound = [&](std::string_view key, double fallback) {
        if (const auto* value = document.get(id, key)) {
            if (const auto* number = std::get_if<double>(value); number && std::isfinite(*number)) return *number;
            if (const auto* number = std::get_if<std::int64_t>(value)) return static_cast<double>(*number);
        }
        return fallback;
    };
    const auto [lower, upper] = range_bounds(bound("bounds_min", 0.0), bound("bounds_max", 1.0));
    return set_gui_property(operators, id, "range", clamp_range({min_val, max_val, gamma}, lower, upper), translate);
}

OperatorResult commit_gui_scatter_selection(OperatorRegistry& operators, const Document& document,
        std::string_view id, std::string_view selected_ids, const Translate* translate) {
    if (!document.contains(id) || document.type(id) != gui_scatter_type) return refuse(translate, message("The control does not exist."));
    return set_gui_property(operators, id, "selected_ids", std::string(selected_ids), translate);
}

OperatorResult commit_gui_channel_list(OperatorRegistry& operators, const Document& document,
        std::string_view id, std::string_view channels_json, const Translate* translate) {
    if (!document.contains(id) || document.type(id) != gui_channel_list_type) return refuse(translate, message("The control does not exist."));
    const auto channels = parse_gui_channels(channels_json);
    if (!channels) return refuse(translate, message("Enter a valid channel list."));
    return set_gui_property(operators, id, "channels_json", serialize_gui_channels(*channels), translate);
}

OperatorResult commit_gui_file_picker(OperatorRegistry& operators, const Document& document,
        std::string_view id, std::string_view path, const Translate* translate) {
    if (!document.contains(id) || document.type(id) != gui_file_picker_type) return refuse(translate, message("The control does not exist."));
    return set_gui_property(operators, id, "path", std::string(path), translate);
}

bool is_supported_gui_control_type(std::string_view type) {
    static constexpr std::array<std::string_view, 16> supported = {
        gui_folder_type, gui_button_type, gui_checkbox_type, gui_number_type,
        gui_slider_type, gui_vector3_type, gui_text_type, gui_dropdown_type,
        gui_color_type, gui_markdown_type, gui_plot_type, gui_image_type,
        gui_range_slider_type, gui_scatter_type, gui_channel_list_type, gui_file_picker_type,
    };
    return std::find(supported.begin(), supported.end(), type) != supported.end();
}

std::vector<GuiControlNode> project_gui_tree(const EvaluatedView& view, const GuiStreamOverrides* streams) {
    std::vector<GuiControlNode> out;
    std::unordered_set<std::string> seen;
    for (const auto& root : view.document().roots()) {
        if (auto node = build_node(view, streams, root, seen)) out.push_back(std::move(*node));
    }
    std::sort(out.begin(), out.end(), [](const GuiControlNode& a, const GuiControlNode& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.id < b.id;
    });
    return out;
}

std::vector<std::string> parse_dropdown_options(std::string_view raw) {
    std::vector<std::string> out;
    const bool by_newline = raw.find('\n') != std::string_view::npos || raw.find('\r') != std::string_view::npos;
    std::size_t start = 0;
    while (start <= raw.size()) {
        std::size_t end = raw.size();
        if (by_newline) {
            const auto nl = raw.find('\n', start);
            if (nl != std::string_view::npos) end = nl;
        } else {
            const auto comma = raw.find(',', start);
            if (comma != std::string_view::npos) end = comma;
        }
        auto part = trimmed(raw.substr(start, end - start));
        if (!part.empty()) out.push_back(std::move(part));
        if (end == raw.size()) break;
        start = end + 1;
    }
    return out;
}

std::vector<MarkdownLine> parse_markdown_lines(std::string_view content) {
    std::vector<MarkdownLine> lines;
    std::size_t start = 0;
    while (start <= content.size()) {
        auto end = content.find('\n', start);
        if (end == std::string_view::npos) end = content.size();
        auto raw_line = content.substr(start, end - start);
        if (!raw_line.empty() && raw_line.back() == '\r') raw_line.remove_suffix(1);
        const std::string line = trimmed(raw_line);
        if (line.empty()) {
            lines.push_back({MarkdownLine::Kind::Blank, ""});
        } else if (line.compare(0, 4, "### ") == 0) {
            lines.push_back({MarkdownLine::Kind::Heading3, trimmed(std::string_view(line).substr(4))});
        } else if (line.compare(0, 3, "## ") == 0) {
            lines.push_back({MarkdownLine::Kind::Heading12, trimmed(std::string_view(line).substr(3))});
        } else if (line.compare(0, 2, "# ") == 0) {
            lines.push_back({MarkdownLine::Kind::Heading12, trimmed(std::string_view(line).substr(2))});
        } else if (line.compare(0, 2, "- ") == 0 || line.compare(0, 2, "* ") == 0) {
            lines.push_back({MarkdownLine::Kind::Bullet, trimmed(std::string_view(line).substr(2))});
        } else {
            lines.push_back({MarkdownLine::Kind::Paragraph, line});
        }
        if (end == content.size()) break;
        start = end + 1;
    }
    return lines;
}

DecodedPlotSeries decode_plot_series(const Blob& x, const Blob& y, std::string_view series_labels) {
    DecodedPlotSeries out;
    const auto x_vals = decode_blob_numbers(x);
    const auto y_vals = decode_blob_numbers(y);
    if (x_vals.empty() || y_vals.empty()) return out;

    const std::size_t n = x_vals.size();
    out.x = x_vals;

    std::vector<std::string> labels;
    if (!series_labels.empty()) {
        std::size_t start = 0;
        while (start <= series_labels.size()) {
            auto comma = series_labels.find(',', start);
            if (comma == std::string_view::npos) comma = series_labels.size();
            auto token = trimmed(series_labels.substr(start, comma - start));
            if (!token.empty()) labels.push_back(std::move(token));
            if (comma == series_labels.size()) break;
            start = comma + 1;
        }
    }

    auto label_for = [&](std::size_t s) {
        return s < labels.size() ? labels[s] : ("series " + std::to_string(s + 1));
    };

    if (y.shape.size() == 2 && y.shape[0] > 0 && y.shape[1] > 0) {
        const std::size_t rows = static_cast<std::size_t>(y.shape[0]);
        const std::size_t cols = static_cast<std::size_t>(y.shape[1]);
        if (rows == n && cols != n) {
            out.series.reserve(cols);
            for (std::size_t s = 0; s < cols; ++s) {
                DecodedPlotSeries::Series item;
                item.label = label_for(s);
                item.values.reserve(n);
                for (std::size_t i = 0; i < n; ++i) {
                    const std::size_t idx = i * cols + s;
                    item.values.push_back(idx < y_vals.size() ? y_vals[idx] : 0.0);
                }
                out.series.push_back(std::move(item));
            }
            return out;
        }
        const std::size_t samples = std::min(n, cols);
        out.x.resize(samples);
        out.series.reserve(rows);
        for (std::size_t s = 0; s < rows; ++s) {
            DecodedPlotSeries::Series item;
            item.label = label_for(s);
            item.values.reserve(samples);
            for (std::size_t i = 0; i < samples; ++i) {
                const std::size_t idx = s * cols + i;
                item.values.push_back(idx < y_vals.size() ? y_vals[idx] : 0.0);
            }
            out.series.push_back(std::move(item));
        }
        return out;
    }

    const std::size_t samples = std::min(n, y_vals.size());
    out.x.resize(samples);
    DecodedPlotSeries::Series single;
    single.label = label_for(0);
    single.values.assign(y_vals.begin(), y_vals.begin() + static_cast<std::ptrdiff_t>(samples));
    out.series.push_back(std::move(single));
    return out;
}

OperatorResult click_gui_button(OperatorRegistry& operators, const EvaluatedView& view, std::string_view id,
        const Translate* translate) {
    if (!view.document().contains(id)) return refuse(translate, message("The control does not exist."));
    const std::int64_t current = prop_int(view, nullptr, id, "clicks", 0);
    return set_gui_property(operators, id, "clicks", current + 1, translate);
}

OperatorResult commit_gui_checkbox(OperatorRegistry& operators, const Document& document, std::string_view id,
        bool checked, const Translate* translate) {
    if (!document.contains(id)) return refuse(translate, message("The control does not exist."));
    return set_gui_property(operators, id, "value", checked, translate);
}

OperatorResult commit_gui_number(OperatorRegistry& operators, const EvaluatedView& view, std::string_view id,
        std::string_view draft, const Translate* translate) {
    if (!view.document().contains(id)) return refuse(translate, message("The control does not exist."));
    const auto parsed = parse_finite_real(draft);
    if (!parsed) return refuse(translate, message("Enter a finite number."));
    double value = *parsed;
    if (const auto min_val = prop_opt_real(view, nullptr, id, "min"); min_val && value < *min_val) value = *min_val;
    if (const auto max_val = prop_opt_real(view, nullptr, id, "max"); max_val && value > *max_val) value = *max_val;
    return set_gui_property(operators, id, "value", value, translate);
}

OperatorResult commit_gui_slider(OperatorRegistry& operators, const Document& document, std::string_view id,
        double value, const Translate* translate) {
    if (!document.contains(id)) return refuse(translate, message("The control does not exist."));
    if (!std::isfinite(value)) return refuse(translate, message("Enter a finite number."));
    const auto opt_bound = [&](std::string_view key) -> std::optional<double> {
        const DocumentValue* val = document.get(id, key);
        if (!val) return std::nullopt;
        if (const auto* d = std::get_if<double>(val)) return *d;
        if (const auto* i = std::get_if<std::int64_t>(val)) return static_cast<double>(*i);
        return std::nullopt;
    };
    if (const auto min_val = opt_bound("min"); min_val && value < *min_val) value = *min_val;
    if (const auto max_val = opt_bound("max"); max_val && value > *max_val) value = *max_val;
    return set_gui_property(operators, id, "value", value, translate);
}

OperatorResult commit_gui_vector3_component(OperatorRegistry& operators, const EvaluatedView& view,
        std::string_view id, std::size_t axis, std::string_view draft, const Translate* translate) {
    if (!view.document().contains(id) || axis >= 3) return refuse(translate, message("The control does not exist."));
    const auto parsed = parse_finite_real(draft);
    if (!parsed) return refuse(translate, message("Enter a finite number."));
    double v = *parsed;
    const auto component_of = [axis](const Vec3& vec) { return axis == 0 ? vec.x : axis == 1 ? vec.y : vec.z; };
    if (const auto min_v = prop_opt_vec3(view, nullptr, id, "min"); min_v && v < component_of(*min_v))
        v = component_of(*min_v);
    if (const auto max_v = prop_opt_vec3(view, nullptr, id, "max"); max_v && v > component_of(*max_v))
        v = component_of(*max_v);
    Vec3 next = prop_vec3(view, nullptr, id, "value", {0.0, 0.0, 0.0});
    if (axis == 0) next.x = v;
    else if (axis == 1) next.y = v;
    else next.z = v;
    return set_gui_property(operators, id, "value", next, translate);
}

OperatorResult commit_gui_text(OperatorRegistry& operators, const Document& document, std::string_view id,
        std::string_view value, const Translate* translate) {
    if (!document.contains(id)) return refuse(translate, message("The control does not exist."));
    return set_gui_property(operators, id, "value", std::string(value), translate);
}

OperatorResult commit_gui_dropdown(OperatorRegistry& operators, const Document& document, std::string_view id,
        std::string_view value, const Translate* translate) {
    if (!document.contains(id)) return refuse(translate, message("The control does not exist."));
    return set_gui_property(operators, id, "value", std::string(value), translate);
}

OperatorResult commit_gui_color(OperatorRegistry& operators, const Document& document, std::string_view id,
        std::string_view draft, const Translate* translate) {
    if (!document.contains(id)) return refuse(translate, message("The control does not exist."));
    const auto parsed = parse_color(trimmed(draft));
    if (!parsed) return refuse(translate, message("Enter a #RRGGBB or #RRGGBBAA color."));
    return set_gui_property(operators, id, "value", *parsed, translate);
}

} // namespace rmlui_visual
