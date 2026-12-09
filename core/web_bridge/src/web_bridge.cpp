#include <rmlui_visual/web_bridge.hpp>

#include "http_ws_server.hpp"

#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/protocol_contract.hpp>
#include <rmlui_visual/sha256.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <list>
#include <mutex>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using web_bridge_detail::HttpWsServer;
using web_bridge_detail::WsEvent;

constexpr std::size_t max_history_entries = 256;
constexpr std::size_t max_history_bytes = 32 * 1024 * 1024;
constexpr std::size_t max_uploaded_blobs = 128;
constexpr std::size_t max_uploaded_blob_bytes = 256 * 1024 * 1024;
constexpr std::size_t blob_stream_chunk_bytes = 64 * 1024;

bool is_sha256_hex(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

class BlobStore {
    struct DocBlobEntry {
        std::weak_ptr<const Bytes> data;
        std::string mime;
    };
    struct UploadedBlob {
        std::shared_ptr<const Bytes> data;
        std::list<std::string>::iterator order;
    };

    std::mutex mutex_;
    std::unordered_map<std::string, DocBlobEntry> doc_;
    std::unordered_map<std::string, UploadedBlob> uploaded_;
    std::list<std::string> uploaded_lru_;
    std::size_t uploaded_bytes_ = 0;

public:
    struct Lookup {
        std::shared_ptr<const Bytes> data;
        std::string mime;
    };

    void index_doc_blob(const Blob& blob) {
        if (blob.hash.empty() || !blob.data) return;
        std::lock_guard<std::mutex> lock(mutex_);
        doc_[blob.hash] = {blob.data, blob.mime};
    }

    void index_document(const Document& document) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = doc_.begin(); it != doc_.end();) {
            if (it->second.data.expired()) it = doc_.erase(it);
            else ++it;
        }
        for (const auto& id : document.preorder()) {
            for (const auto& [name, val] : document.properties(id)) {
                (void)name;
                if (const auto* blob = std::get_if<Blob>(&val); blob && !blob->hash.empty() && blob->data) {
                    doc_[blob->hash] = {blob->data, blob->mime};
                }
            }
        }
    }

    std::optional<std::pair<std::string, std::size_t>> put_uploaded(Bytes bytes) {
        if (bytes.size() > max_uploaded_blob_bytes) return std::nullopt;
        const std::size_t byte_size = bytes.size();
        const std::string hash = sha256_hex(bytes.data(), byte_size);
        std::lock_guard<std::mutex> lock(mutex_);
        if (const auto existing = uploaded_.find(hash); existing != uploaded_.end()) {
            uploaded_lru_.splice(uploaded_lru_.end(), uploaded_lru_, existing->second.order);
            existing->second.order = std::prev(uploaded_lru_.end());
            return std::pair{hash, byte_size};
        }
        while (!uploaded_lru_.empty() &&
                (uploaded_.size() >= max_uploaded_blobs || uploaded_bytes_ + byte_size > max_uploaded_blob_bytes)) {
            const std::string evict_hash = uploaded_lru_.front();
            uploaded_lru_.pop_front();
            if (const auto it = uploaded_.find(evict_hash); it != uploaded_.end()) {
                uploaded_bytes_ -= it->second.data->size();
                uploaded_.erase(it);
            }
        }
        auto shared = std::make_shared<const Bytes>(std::move(bytes));
        uploaded_lru_.push_back(hash);
        uploaded_bytes_ += byte_size;
        uploaded_.emplace(hash, UploadedBlob{std::move(shared), std::prev(uploaded_lru_.end())});
        return std::pair{hash, byte_size};
    }

    std::optional<Lookup> find(std::string_view hash) {
        if (!is_sha256_hex(hash)) return std::nullopt;
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string key(hash);
        if (const auto doc_it = doc_.find(key); doc_it != doc_.end()) {
            if (auto ptr = doc_it->second.data.lock()) return Lookup{std::move(ptr), doc_it->second.mime};
            doc_.erase(doc_it);
        }
        if (const auto up_it = uploaded_.find(key); up_it != uploaded_.end()) {
            return Lookup{up_it->second.data, "application/octet-stream"};
        }
        return std::nullopt;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        doc_.clear();
        uploaded_.clear();
        uploaded_lru_.clear();
        uploaded_bytes_ = 0;
    }
};


Bytes to_bytes(std::string_view text) {
    return Bytes(text.begin(), text.end());
}

WebHttpHandler make_http_handler(std::shared_ptr<BlobStore> store, WebHttpHandler fallback) {
    return [store = std::move(store), fallback = std::move(fallback)](const WebHttpRequest& req)
            -> std::optional<WebHttpResponse> {
        if (req.method == "POST" && req.path == "/blobs") {
            const auto stored = store->put_uploaded(req.body);
            if (!stored) {
                WebHttpResponse res;
                res.status = 413;
                res.status_text = "Payload Too Large";
                res.content_type = "text/plain";
                res.body = to_bytes("Blob exceeds maximum upload size");
                return res;
            }
            WebHttpResponse res;
            res.status = 200;
            res.content_type = "application/json; charset=utf-8";
            res.headers["Cache-Control"] = "no-store";
            res.body = to_bytes(Json{{"hash", stored->first}, {"byteSize", stored->second}}.dump());
            return res;
        }
        if ((req.method == "GET" || req.method == "HEAD") && req.path.compare(0, 7, "/blobs/") == 0) {
            const auto found = store->find(std::string_view(req.path).substr(7));
            if (!found) {
                WebHttpResponse res;
                res.status = 404;
                res.status_text = "Not Found";
                res.content_type = "text/plain";
                res.body = to_bytes("Not Found");
                return res;
            }
            WebHttpResponse res;
            res.status = 200;
            res.content_type = !found->mime.empty() ? found->mime : "application/octet-stream";
            res.headers["Cache-Control"] = "public, max-age=31536000, immutable";
            res.headers["X-Content-Type-Options"] = "nosniff";
            if (req.method == "HEAD") {
                res.headers["Content-Length"] = std::to_string(found->data->size());
            } else {
                auto ptr = std::move(found->data);
                auto offset = std::make_shared<std::size_t>(0);
                res.stream_next = [ptr = std::move(ptr), offset = std::move(offset)]() -> Bytes {
                    if (*offset >= ptr->size()) return {};
                    const std::size_t n = std::min<std::size_t>(blob_stream_chunk_bytes, ptr->size() - *offset);
                    Bytes chunk(ptr->begin() + static_cast<std::ptrdiff_t>(*offset),
                        ptr->begin() + static_cast<std::ptrdiff_t>(*offset + n));
                    *offset += n;
                    return chunk;
                };
            }
            return res;
        }
        if (fallback) return fallback(req);
        return std::nullopt;
    };
}

// Limit nesting before the MessagePack reader recursively builds the DOM.
struct MessageDepth : nlohmann::json_sax<Json> {
    std::size_t depth = 0;
    bool null() override { return true; }
    bool boolean(bool) override { return true; }
    bool number_integer(number_integer_t) override { return true; }
    bool number_unsigned(number_unsigned_t) override { return true; }
    bool number_float(number_float_t, const string_t&) override { return true; }
    bool string(string_t&) override { return true; }
    bool binary(binary_t&) override { return true; }
    bool start_object(std::size_t) override { return ++depth <= 64; }
    bool key(string_t&) override { return true; }
    bool end_object() override { --depth; return true; }
    bool start_array(std::size_t) override { return ++depth <= 64; }
    bool end_array() override { --depth; return true; }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }
};

Json decode(const Bytes& bytes) {
    MessageDepth depth;
    if (!Json::sax_parse(bytes, &depth, Json::input_format_t::msgpack)) return Json();
    return Json::from_msgpack(bytes, true, false);
}

std::optional<std::uint64_t> parse_resume_generation(std::string_view query) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto part = query.substr(0, amp);
        const auto eq = part.find('=');
        if (eq != std::string_view::npos && part.substr(0, eq) == "resume_broadcast_generation") {
            const auto val = part.substr(eq + 1);
            if (val.empty()) return {};
            std::uint64_t generation = 0;
            const auto parsed = std::from_chars(val.data(), val.data() + val.size(), generation);
            if (parsed.ec != std::errc() || parsed.ptr != val.data() + val.size() || generation == 0) return {};
            return generation;
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

Json vec3_json(const Vec3& value) {
    return Json::array({value.x, value.y, value.z});
}

Json value_json(const DocumentValue& value, BlobStore* store = nullptr) {
    return std::visit([store](const auto& v) -> Json {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::int64_t>) return {{"$type", "int"}, {"value", v}};
        else if constexpr (std::is_same_v<T, Vec3>) return {{"$type", "vec3"}, {"value", vec3_json(v)}};
        else if constexpr (std::is_same_v<T, Transform>)
            return {{"$type", "transform"}, {"translation", vec3_json(v.translation)},
                {"rotation", vec3_json(v.rotation_degrees)}, {"scale", vec3_json(v.scale)}};
        else if constexpr (std::is_same_v<T, DocumentColor>) return {{"$type", "color"}, {"value", format_color(v)}};
        else if constexpr (std::is_same_v<T, Ref>) return {{"$type", "ref"}, {"id", v.id}};
        else if constexpr (std::is_same_v<T, Time>) return {{"$type", "time"}, {"flicks", v.flicks}};
        else if constexpr (std::is_same_v<T, Blob>) {
            if (store) store->index_doc_blob(v);
            Json out = {
                {"$type", "blob"},
                {"hash", v.hash},
                {"dtype", std::string(blob_dtype_name(v.dtype))},
                {"shape", v.shape},
                {"byteSize", v.byte_size()},
            };
            if (!v.mime.empty()) out["mime"] = v.mime;
            return out;
        }
        else return v;
    }, value);
}

std::int64_t read_integer(const Json& value) {
    if (!value.is_number_integer() || (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())))
        throw std::invalid_argument("Expected a signed 64-bit integer");
    return value.get<std::int64_t>();
}

double read_real(const Json& value) {
    const auto result = value.get<double>();
    if (!std::isfinite(result)) throw std::invalid_argument("Expected a finite number");
    return result;
}

Vec3 read_vec3(const Json& value) {
    if (!value.is_array() || value.size() != 3) throw std::invalid_argument("Expected three vector components");
    return {read_real(value[0]), read_real(value[1]), read_real(value[2])};
}

DocumentValue read_value(const Json& value, std::optional<ParameterType> expected, BlobStore* store = nullptr) {
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_integer() && expected != ParameterType::Real) return read_integer(value);
    if (value.is_number()) return read_real(value);
    if (value.is_array()) return read_vec3(value);
    if (value.is_string() && expected != ParameterType::Color) return value.get<std::string>();

    const auto type = value.is_string() ? std::string("color") : value.at("$type").get<std::string>();
    if (type == "int") return read_integer(value.at("value"));
    if (type == "vec3") return read_vec3(value.at("value"));
    if (type == "transform")
        return Transform{read_vec3(value.at("translation")), read_vec3(value.at("rotation")),
            read_vec3(value.at("scale"))};
    if (type == "color") {
        const auto color = parse_color((value.is_string() ? value : value.at("value")).get<std::string>());
        if (color) return *color;
    }
    if (type == "ref") return Ref{value.at("id").get<std::string>()};
    if (type == "time") return Time{read_integer(value.at("flicks"))};
    if (type == "blob") {
        const auto dtype = parse_blob_dtype(value.value("dtype", "bytes"));
        if (!dtype) throw std::invalid_argument("Invalid blob dtype");
        std::vector<std::uint64_t> shape;
        if (const auto shape_it = value.find("shape"); shape_it != value.end()) {
            if (!shape_it->is_array()) throw std::invalid_argument("Expected blob shape array");
            for (const auto& dim : *shape_it) {
                const auto signed_dim = read_integer(dim);
                if (signed_dim < 0) throw std::invalid_argument("Negative blob shape dimension");
                shape.push_back(static_cast<std::uint64_t>(signed_dim));
            }
        }
        const auto mime = value.value("mime", std::string());
        if (const auto data_it = value.find("data"); data_it != value.end() && !data_it->is_null()) {
            if (!data_it->is_binary()) throw std::invalid_argument("Expected MessagePack binary blob data");
            const auto& bin = data_it->get_binary();
            Blob blob = Blob::from_bytes(Bytes(bin.begin(), bin.end()), *dtype, std::move(shape), mime);
            if (store) store->index_doc_blob(blob);
            return blob;
        }
        if (!store) throw std::invalid_argument("Missing blob store");
        const auto hash = value.at("hash").get<std::string>();
        const auto found = store->find(hash);
        if (!found) throw std::invalid_argument("Unknown blob hash");
        return Blob::from_shared(found->data, *dtype, std::move(shape), mime);
    }
    throw std::invalid_argument("Invalid document value");
}

OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description,
        BlobStore* store = nullptr) {
    OperatorParams params;
    const auto values = message.find("params");
    if (values == message.end()) return params;
    if (!values->is_object()) throw std::invalid_argument("Expected an operator parameter map");
    for (const auto& [key, value] : values->items()) {
        std::optional<ParameterType> expected;
        if (description) {
            const auto& parameters = description->parameters;
            const auto param = std::find_if(parameters.begin(), parameters.end(),
                [&](const OperatorParameter& item) { return item.name == key; });
            if (param != parameters.end()) expected = param->type;
        }
        params.emplace(key, read_value(value, expected, store));
    }
    return params;
}

ActionContext read_context(const Json& message) {
    const auto context = message.find("context");
    if (context == message.end()) return {};
    return {context->value("view", ""), context->value("scope", ""), context->value("item", ""),
        context->value("documentScope", ""), context->value("documentItem", "")};
}

Json object_json(const Document& document, const std::string& id, BlobStore* store = nullptr) {
    auto properties = Json::object();
    for (const auto& [name, value] : document.properties(id)) properties[name] = value_json(value, store);
    return {{"id", id}, {"type", document.type(id)}, {"parent", document.parent(id)},
        {"children", document.children(id)}, {"properties", std::move(properties)}};
}

Json objects_json(const Document& document, BlobStore* store = nullptr) {
    auto objects = Json::object();
    for (const auto& id : document.preorder()) objects[id] = object_json(document, id, store);
    return objects;
}

Json document_snapshot(const Document& document, BlobStore* store = nullptr) {
    return {{"type", protocol::msg_document_snapshot}, {"revision", document.revision()}, {"roots", document.roots()},
        {"objects", objects_json(document, store)}};
}

Json layout_snapshot(const ViewLayout& layout) {
    return {{"type", protocol::msg_layout_snapshot}, {"snapshot", layout.serialize()}};
}

const char* theme_type(ColorThemeType type) {
    switch (type) {
    case ColorThemeType::Light: return "light";
    case ColorThemeType::HighContrastDark: return "hc";
    case ColorThemeType::HighContrastLight: return "hcLight";
    default: return "dark";
    }
}

Json theme_tokens(const ColorTheme& theme, const ColorCustomizations& customizations) {
    auto colors = Json::object();
    auto overrides = Json::object();
    for (const auto& [id, color] : theme.colors) colors[id] = css_color(color);
    for (const auto& [id, color] : customizations) overrides[id] = color ? Json(css_color(*color)) : Json(nullptr);
    return {{"type", protocol::msg_theme_tokens},
        {"theme", {{"name", theme.label}, {"type", theme_type(theme.type)}, {"colors", std::move(colors)}}},
        {"customizations", std::move(overrides)}};
}

// Use the UI config serializer so live view data and config bindings carry the same field names and values.
Json binding_json(UiViewBinding binding) {
    UiConfig config;
    config.view_bindings.emplace("view", std::move(binding));
    return Json::parse(serialize_ui_config_json(config)).at("views").at("view");
}

Json selection_json(const WebSelectionState& selection) {
    return {{"type", protocol::msg_selection_snapshot}, {"primary", selection.primary}, {"objects", selection.objects}};
}

Json timeline_json(const WebTimelineState& timeline) {
    return {{"type", protocol::msg_timeline_state}, {"sequenceId", timeline.sequence_id},
        {"timeFlicks", timeline.time_flicks}, {"startFlicks", timeline.start_flicks},
        {"durationFlicks", timeline.duration_flicks}, {"rateNumerator", timeline.rate_numerator},
        {"rateDenominator", timeline.rate_denominator}, {"playing", timeline.playing}, {"loop", timeline.loop},
        {"keyTimesFlicks", timeline.key_times_flicks}};
}

Json status_bar_json(const std::vector<UiStatusBarItemConfig>& items) {
    UiConfig config;
    config.status_bar = items;
    return {{"type", protocol::msg_status_bar_snapshot},
        {"items", Json::parse(serialize_ui_config_json(config)).at("contributions").at("statusBar")}};
}

Json evaluated_json(const Document& document, const EvaluatedView& view, BlobStore* store = nullptr) {
    auto values = Json::object();
    for (const auto& id : document.preorder()) {
        Json driven = Json::object();
        for (const auto& [name, stored] : document.properties(id)) {
            (void)stored;
            if (!view.driver(id, name)) continue;
            if (const auto* value = view.get(id, name)) driven[name] = value_json(*value, store);
        }
        if (!driven.empty()) values[id] = std::move(driven);
    }
    return {{"type", protocol::msg_evaluated_values}, {"revision", view.revision()}, {"timeFlicks", view.time().flicks},
        {"values", std::move(values)}};
}

constexpr std::array dialog_kinds{"info", "confirm", "prompt", "file"};
constexpr std::array file_modes{"openFile", "openFolder", "saveFile"};
constexpr std::array layer_kinds{"pyramid", "labelMask", "vector"};
constexpr std::array blend_modes{"normal", "additive"};
constexpr std::array tools{"select", "rect", "ellipse", "polygon", "polyline", "points", "brush", "vertexEdit",
    "measure"};
constexpr std::array geometry_kinds{"point", "points", "rect", "ellipse", "polygon", "polyline"};
constexpr std::array pixel_formats{"RGBA8", "R8", "R16UInt", "R32F", "R8UInt", "R16Label"};

template<class Enum, std::size_t Size>
Enum enum_value(const Json& json, const std::array<const char*, Size>& names) {
    const auto value = json.get<std::string>();
    const auto it = std::find(names.begin(), names.end(), value);
    if (it == names.end()) throw std::invalid_argument("Unknown enum value");
    return static_cast<Enum>(it - names.begin());
}

template<class Integer>
Integer read_integer(const Json& value) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        if (number <= static_cast<std::uint64_t>(std::numeric_limits<Integer>::max()))
            return static_cast<Integer>(number);
    } else if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if constexpr (std::is_signed_v<Integer>) {
            if (number >= std::numeric_limits<Integer>::min() && number <= std::numeric_limits<Integer>::max())
                return static_cast<Integer>(number);
        } else if (number >= 0 && static_cast<std::uint64_t>(number) <= std::numeric_limits<Integer>::max()) {
            return static_cast<Integer>(number);
        }
    }
    throw std::invalid_argument("Integer out of range");
}

double read_finite(const Json& value) {
    const auto number = value.get<double>();
    if (!std::isfinite(number)) throw std::invalid_argument("Expected a finite number");
    return number;
}

Json table_query_json(const TableQuery& query) {
    return {{"sortColumn", query.sort_column}, {"filterText", query.filter_text}, {"ascending", query.ascending},
        {"offset", query.offset}, {"limit", query.limit}};
}

Json table_json(const TableSnapshot& table) {
    auto columns = Json::array(), rows = Json::array();
    for (const auto& col : table.columns)
        columns.push_back({{"id", col.id}, {"label", col.label}, {"numeric", col.numeric},
            {"sortable", col.sortable}, {"widthDp", col.width_dp}});
    for (const auto& row : table.rows) {
        auto cells = Json::array();
        for (const auto& cell : row.cells) {
            Json item = {{"text", cell.text}};
            if (cell.numeric_value && std::isfinite(*cell.numeric_value)) item["numericValue"] = *cell.numeric_value;
            cells.push_back(std::move(item));
        }
        rows.push_back({{"id", row.id}, {"cells", std::move(cells)}, {"selected", row.selected}, {"badge", row.badge}});
    }
    return {{"type", protocol::msg_table_snapshot}, {"viewId", table.view_id}, {"revision", table.revision},
        {"columns", std::move(columns)}, {"rows", std::move(rows)}, {"totalRows", table.total_rows},
        {"totalUnfiltered", table.total_unfiltered}, {"query", table_query_json(table.query)},
        {"selectedIds", table.selected_ids}, {"primaryId", table.primary_id}, {"anchorId", table.anchor_id}};
}

Json jobs_json(const JobsSnapshot& jobs) {
    auto entries = Json::array();
    for (const auto& job : jobs.entries)
        entries.push_back({{"id", job.id}, {"label", job.label}, {"phase", job.phase}, {"error", job.error},
            {"fraction", std::isfinite(job.fraction) ? std::clamp(job.fraction, 0.0, 1.0) : 0.0}, {"running", job.running}, {"cancelled", job.cancelled},
            {"cancellable", job.cancellable}, {"finished", job.finished}});
    return {{"type", protocol::msg_jobs_snapshot}, {"viewId", jobs.view_id}, {"revision", jobs.revision},
        {"entries", std::move(entries)}};
}

Json dialog_json(const DialogState& dialog) {
    auto actions = Json::array();
    for (const auto& action : dialog.actions)
        actions.push_back({{"id", action.id}, {"label", action.label},
            {"primary", action.primary}, {"destructive", action.destructive}});
    return {{"type", protocol::msg_dialog_state}, {"id", dialog.id}, {"revision", dialog.revision},
        {"open", dialog.open}, {"kind", dialog_kinds.at(static_cast<std::size_t>(dialog.kind))},
        {"title", dialog.title}, {"message", dialog.message}, {"promptValue", dialog.prompt_value},
        {"placeholder", dialog.placeholder}, {"filters", dialog.filters}, {"defaultPath", dialog.default_path},
        {"fileMode", file_modes.at(static_cast<std::size_t>(dialog.file_mode))}, {"actions", std::move(actions)}};
}

Json camera_json(const Viewport2DCamera& camera) {
    return {{"centerX", camera.center_x}, {"centerY", camera.center_y}, {"zoom", camera.zoom},
        {"rotationDeg", camera.rotation_deg}, {"planeZ", camera.plane_z}, {"planeT", camera.plane_t}};
}

Json points_json(const std::vector<Point2D>& points) {
    auto result = Json::array();
    for (const auto point : points) result.push_back({{"x", point.x}, {"y", point.y}});
    return result;
}

Json geometry_json(const Viewport2DGeometry& geometry) {
    auto holes = Json::array();
    for (const auto& ring : geometry.holes) holes.push_back(points_json(ring));
    return {{"kind", geometry_kinds.at(static_cast<std::size_t>(geometry.kind))},
        {"points", points_json(geometry.points)}, {"holes", std::move(holes)}, {"label", geometry.label}};
}

Json rgba_json(Rgba8 color) {
    return {color.r, color.g, color.b, color.a};
}

Json viewport_json(const Viewport2DState& state) {
    auto layers = Json::array(), vectors = Json::array();
    for (const auto& layer : state.layers) {
        auto channels = Json::array(), palette = Json::array();
        for (const auto& channel : layer.channels)
            channels.push_back({{"id", channel.id}, {"label", channel.label}, {"minVal", channel.min_val},
                {"maxVal", channel.max_val}, {"gamma", channel.gamma}, {"opacity", channel.opacity},
                {"tint", rgba_json(channel.tint)}, {"visible", channel.visible}});
        for (const auto color : layer.palette) palette.push_back(rgba_json(color));
        layers.push_back({{"id", layer.id}, {"label", layer.label}, {"visible", layer.visible},
            {"kind", layer_kinds.at(static_cast<std::size_t>(layer.kind))}, {"opacity", layer.opacity},
            {"blend", blend_modes.at(static_cast<std::size_t>(layer.blend))}, {"width", layer.width},
            {"height", layer.height}, {"pixelSize", layer.pixel_size}, {"tileSize", layer.tile_size},
            {"levelScales", layer.level_scales}, {"maxLevel", layer.max_level}, {"channels", std::move(channels)},
            {"palette", std::move(palette)}, {"outlineWidthPx", layer.outline_width_px},
            {"tileUrlTemplate", layer.tile_url_template}, {"revision", layer.revision}});
    }
    for (const auto& item : state.vectors)
        vectors.push_back({{"id", item.id}, {"layerId", item.layer_id}, {"label", item.label},
            {"geometry", geometry_json(item.geometry)}, {"fill", rgba_json(item.fill)}, {"stroke", rgba_json(item.stroke)},
            {"selectedFill", rgba_json(item.selected_fill)}, {"selectedStroke", rgba_json(item.selected_stroke)},
            {"strokePx", item.stroke_px}, {"radiusPx", item.radius_px}, {"selected", item.selected},
            {"hitTestable", item.hit_testable}});
    return {{"type", protocol::msg_viewport2d_state}, {"viewId", state.view_id}, {"revision", state.revision},
        {"camera", camera_json(state.camera)}, {"activeTool", tools.at(static_cast<std::size_t>(state.active_tool))},
        {"unitName", state.unit_name}, {"unitsPerWorld", state.units_per_world},
        {"layers", std::move(layers)}, {"vectors", std::move(vectors)}};
}

TableQuery read_table_query(const Json& json) {
    TableQuery query;
    query.sort_column = json.value("sortColumn", "");
    query.filter_text = json.value("filterText", "");
    query.ascending = json.value("ascending", true);
    if (json.contains("offset")) query.offset = read_integer<std::size_t>(json.at("offset"));
    if (json.contains("limit")) query.limit = read_integer<std::size_t>(json.at("limit"));
    return query;
}

Viewport2DCamera read_camera(const Json& json) {
    Viewport2DCamera camera{read_finite(json.at("centerX")), read_finite(json.at("centerY")),
        read_finite(json.at("zoom")), read_finite(json.at("rotationDeg")),
        read_integer<int>(json.at("planeZ")), read_integer<int>(json.at("planeT"))};
    if (camera.zoom <= 0) throw std::invalid_argument("Expected a positive zoom");
    return camera;
}

std::vector<Point2D> read_points(const Json& json) {
    if (!json.is_array()) throw std::invalid_argument("Expected points array");
    std::vector<Point2D> result;
    result.reserve(json.size());
    for (const auto& point : json)
        result.push_back({read_finite(point.at("x")), read_finite(point.at("y"))});
    return result;
}

Viewport2DGeometry read_geometry(const Json& json) {
    Viewport2DGeometry geometry;
    geometry.kind = enum_value<Viewport2DGeometryKind>(json.at("kind"), geometry_kinds);
    geometry.points = read_points(json.at("points"));
    geometry.label = json.value("label", "");
    if (const auto it = json.find("holes"); it != json.end()) {
        if (!it->is_array()) throw std::invalid_argument("Expected holes array");
        for (const auto& ring : *it) geometry.holes.push_back(read_points(ring));
    }
    return geometry;
}

template<class Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

std::string_view trim_http(std::string_view value) {
    const auto first = value.find_first_not_of(" \t");
    if (first == value.npos) return {};
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

bool etag_matches(const WebHttpRequest& request, std::string_view etag) {
    constexpr std::string_view header = "if-none-match";
    for (const auto& [name, value] : request.headers) {
        if (!std::equal(name.begin(), name.end(), header.begin(), header.end(), [](char a, char b) {
            return (a >= 'A' && a <= 'Z' ? a + ('a' - 'A') : a) == b;
        })) continue;
        auto tags = std::string_view(value);
        while (!tags.empty()) {
            const auto comma = tags.find(',');
            auto tag = trim_http(tags.substr(0, comma));
            if (tag.substr(0, 2) == "W/") tag.remove_prefix(2);
            if (tag == etag || tag == "*") return true;
            if (comma == tags.npos) break;
            tags.remove_prefix(comma + 1);
        }
    }
    return false;
}

std::optional<std::string> decode_tile_layer(std::string_view segment) {
    std::string layer;
    layer.reserve(segment.size());
    for (std::size_t i = 0; i < segment.size(); ++i) {
        if (segment[i] != '%') {
            layer += segment[i];
            continue;
        }
        if (segment.size() - i < 3) return {};
        unsigned int byte = 0;
        const auto* start = segment.data() + i + 1;
        const auto [end, error] = std::from_chars(start, start + 2, byte, 16);
        if (error != std::errc{} || end != start + 2 || byte < 32 || byte == 127) return {};
        layer += static_cast<char>(byte);
        i += 2;
    }
    return layer;
}

bool read_tile_query(std::string_view query, TileCoord2D& coord, std::optional<std::uint64_t>& revision) {
    bool has_z = false, has_t = false;
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto item = query.substr(0, amp);
        const auto equals = item.find('=');
        const auto key = item.substr(0, equals);
        const auto value = equals == item.npos ? std::string_view{} : item.substr(equals + 1);
        if (key == "z") {
            if (has_z || !parse_integer(value, coord.plane_z)) return false;
            has_z = true;
        } else if (key == "t") {
            if (has_t || !parse_integer(value, coord.plane_t)) return false;
            has_t = true;
        } else if (key == "rev") {
            std::uint64_t number = 0;
            if (revision || !parse_integer(value, number)) return false;
            revision = number;
        }
        if (amp == query.npos) break;
        query.remove_prefix(amp + 1);
    }
    return true;
}

} // namespace

WebHttpHandler make_tile_http_handler(TileFetchFn fetch) {
    return [fetch = std::move(fetch)](const WebHttpRequest& request) -> std::optional<WebHttpResponse> {
        constexpr std::string_view prefix = "/tiles/";
        const auto path = std::string_view(request.raw_path.empty() ? request.path : request.raw_path);
        if ((request.method != "GET" && request.method != "HEAD") ||
            path.substr(0, prefix.size()) != prefix) return std::nullopt;

        WebHttpResponse not_found;
        not_found.status = 404;
        not_found.status_text = "Not Found";
        not_found.headers["Cache-Control"] = "no-store";
        auto rest = path.substr(prefix.size());
        std::array<std::string_view, 4> parts;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto slash = rest.find('/');
            if ((i + 1 == parts.size()) != (slash == rest.npos)) return not_found;
            parts[i] = rest.substr(0, slash);
            if (slash != rest.npos) rest.remove_prefix(slash + 1);
        }
        TileCoord2D coord;
        std::optional<std::uint64_t> revision;
        if (!fetch || parts[0].empty() || !parse_integer(parts[1], coord.level) || coord.level < 0 ||
            !parse_integer(parts[2], coord.tx) || coord.tx < 0 || !parse_integer(parts[3], coord.ty) || coord.ty < 0 ||
            !read_tile_query(request.query, coord, revision)) return not_found;
        const auto layer_id = request.raw_path.empty()
            ? std::optional<std::string>(parts[0]) : decode_tile_layer(parts[0]);
        if (!layer_id) return not_found;
        auto tile = fetch(*layer_id, coord, revision);
        if (!tile) return not_found;

        const auto format = pixel_formats.at(static_cast<std::size_t>(tile->format));
        const auto width = std::to_string(tile->width), height = std::to_string(tile->height);
        const auto stride = std::to_string(tile->stride_bytes), rev = std::to_string(tile->revision);
        const auto etag = "\"" + rev + "-" + width + "-" + height + "-" + stride + "-" + format + "-" +
            sha256_hex(tile->pixels.data(), tile->pixels.size()) + "\"";
        WebHttpResponse response;
        response.headers = {{"ETag", etag}, {"Cache-Control", request.auth_required ? "private, no-cache" :
            "public, max-age=60, must-revalidate"}, {"X-Tile-Width", width}, {"X-Tile-Height", height},
            {"X-Tile-Stride-Bytes", stride}, {"X-Tile-Format", format}, {"X-Tile-Revision", rev}};
        if (etag_matches(request, etag)) {
            response.status = 304;
            response.status_text = "Not Modified";
        } else if (request.method == "HEAD") {
            response.headers["Content-Length"] = std::to_string(tile->pixels.size());
        } else {
            auto pixels = std::move(tile->pixels);
            if (pixels.size() <= 1024 * 1024) {
                response.body = std::move(pixels);
            } else {
                auto body = std::make_shared<const Bytes>(std::move(pixels));
                response.stream_next = [body = std::move(body), offset = std::size_t{0}]() mutable -> Bytes {
                    const auto end = std::min(body->size(), offset + 1024 * 1024);
                    Bytes chunk(body->begin() + offset, body->begin() + end);
                    offset = end;
                    return chunk;
                };
            }
        }
        return response;
    };
}

class WebBridge::Impl {
public:
    struct HistoryEntry {
        std::uint64_t generation = 0;
        Bytes payload;
    };

    Impl(WebBridgeOptions options, WebBridgeHost host, std::optional<std::string> config_text)
        : host(std::move(host)),
          config_message(config_text ? Json{{"type", protocol::msg_workbench_config}, {"config", Json::parse(*config_text)}} :
              Json()),
          default_theme(options.ui_config ? resolve_ui_config_theme(*options.ui_config) :
              builtin_color_theme(BuiltinTheme::Dark2026)),
          theme(theme_tokens(this->host.theme ? *this->host.theme : default_theme, [&] {
              auto customization = options.ui_config ? options.ui_config->theme.customizations : ColorCustomizations{};
              for (const auto& [id, color] : this->host.color_customizations) customization[id] = color;
              return customization;
          }())),
          blobs(std::make_shared<BlobStore>()),
          server({std::move(options.host), options.port, std::move(options.static_dir), std::move(config_text),
              this->host.on_wake, std::move(options.auth_token),
              make_http_handler(blobs, this->host.on_http_request)}) {}

    WebBridgeHost host;
    const Json config_message;
    const ColorTheme default_theme;
    Json theme;
    std::shared_ptr<BlobStore> blobs;
    HttpWsServer server;
    std::uint64_t generation = 1;
    bool ever_replayed = false;
    std::size_t subscription = 0;
    // Only clients that have queued their initial replay or resume can receive incremental broadcasts.
    std::vector<std::uint64_t> ready;
    std::deque<HistoryEntry> history;
    std::size_t history_bytes = 0;
    std::map<std::string, Json, std::less<>> collections, panels, tables, jobs, viewports;
    Json selection_state, timeline_state, status_bar_state, stream_state, dialog;
    std::map<std::string, std::string, std::less<>> parents;
    std::vector<Json> patches;

    bool start(std::string* error);
    void stop();
    void poll();
    void record_patch(const DocumentChange& change);
    void reset_parents();
    void flush_patches();
    void replay(std::uint64_t client);
    void connect_client(std::uint64_t client, std::string_view query);
    void dispatch(const WsEvent& event);
    Bytes pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay = std::nullopt);
    void record_history(std::uint64_t batch_generation, const Bytes& bytes);
    void broadcast(Json messages);
    void publish(Json message);
    void send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id, bool done,
        std::string_view reason, std::string_view error, const std::vector<std::string>& created);
    void layout_changed();
};

bool WebBridge::Impl::start(std::string* error) {
    if (server.running()) return server.start(error);
    stop();
    if (!server.start(error)) return false;
    if (host.document) {
        try {
            reset_parents();
            subscription = host.document->subscribe([this](const DocumentChange& change) { record_patch(change); });
        } catch (...) {
            stop();
            throw;
        }
    }
    return true;
}

void WebBridge::Impl::stop() {
    if (subscription) {
        host.document->unsubscribe(subscription);
        subscription = 0;
    }
    server.stop();
    ready.clear();
    history.clear();
    history_bytes = 0;
    ever_replayed = false;
    generation = 1;
    patches.clear();
    parents.clear();
    stream_state = Json();
    blobs->clear();
}

void WebBridge::Impl::reset_parents() {
    parents.clear();
    for (const auto& id : host.document->preorder()) parents.emplace(id, host.document->parent(id));
    blobs->index_document(*host.document);
}

void WebBridge::Impl::record_patch(const DocumentChange& report) {
    const auto& document = *host.document;
    const bool track = !ready.empty() || ever_replayed;
    auto changes = Json::array();
    auto objects = Json::object();
    auto property_patches = Json::object();
    if (report.replaced) {
        reset_parents();
        if (track) objects = objects_json(document, blobs.get());
    } else {
        std::set<std::string> touched;
        for (const auto& change : report.changes) {
            const auto& id = change.id;
            const bool exists = document.contains(id);
            const auto previous = parents.find(id);
            if (change.created || change.removed || change.moved) {
                if (previous != parents.end()) {
                    if (track && document.contains(previous->second)) touched.insert(previous->second);
                    parents.erase(previous);
                }
                if (exists) {
                    const auto next = document.parent(id);
                    if (track && document.contains(next)) touched.emplace(next);
                    parents.emplace(id, next);
                }
            } else if (!exists && previous != parents.end()) {
                if (document.contains(previous->second)) {
                    if (track) touched.insert(previous->second);
                    parents.erase(previous);
                } else {
                    parents.erase(previous);
                }
            }
            if (track) {
                changes.push_back({{"id", id}, {"created", change.created && exists}, {"removed", !exists},
                    {"moved", change.moved}, {"properties", change.properties}});
                if (!change.created && !change.removed && !change.moved && exists && !change.properties.empty()) {
                    auto& patch_props = property_patches[id];
                    if (!patch_props.is_object()) patch_props = Json::object();
                    for (const auto& prop : change.properties) {
                        if (const auto* val = document.get(id, prop)) patch_props[prop] = value_json(*val, blobs.get());
                        else patch_props[prop] = nullptr;
                    }
                } else {
                    touched.insert(id);
                }
            }
        }
        if (track) {
            for (const auto& id : touched) {
                property_patches.erase(id);
                if (document.contains(id)) objects[id] = object_json(document, id, blobs.get());
            }
        }
    }
    if (track) {
        Json msg = {{"type", protocol::msg_document_patch}, {"revision", report.revision}, {"replaced", report.replaced},
            {"roots", document.roots()}, {"changes", std::move(changes)}, {"objects", std::move(objects)}};
        if (!property_patches.empty()) msg["propertyPatches"] = std::move(property_patches);
        patches.push_back(std::move(msg));
    }
}

Bytes WebBridge::Impl::pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay) {
    const auto seconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    Json batch = {{"messages", std::move(messages)}, {"timestampSec", seconds},
        {"broadcastGeneration", batch_generation}};
    if (replay) batch["replayBroadcast"] = *replay;
    return Json::to_msgpack(batch);
}

void WebBridge::Impl::record_history(std::uint64_t batch_generation, const Bytes& bytes) {
    if (bytes.size() > max_history_bytes) {
        history.clear();
        history_bytes = 0;
        return;
    }
    while (!history.empty() &&
            (history.size() >= max_history_entries || history_bytes + bytes.size() > max_history_bytes)) {
        history_bytes -= history.front().payload.size();
        history.pop_front();
    }
    history_bytes += bytes.size();
    history.push_back({batch_generation, bytes});
}

void WebBridge::Impl::broadcast(Json messages) {
    if (!ever_replayed && ready.empty()) return;
    const auto next_gen = ++generation;
    auto bytes = pack(std::move(messages), next_gen);
    record_history(next_gen, bytes);
    if (!ready.empty()) server.broadcast_binary_to(ready, bytes);
}

void WebBridge::Impl::flush_patches() {
    if (patches.empty()) return;
    if (ever_replayed || !ready.empty()) broadcast(std::move(patches));
    patches.clear();
}

void WebBridge::Impl::publish(Json message) {
    flush_patches();
    if (!ever_replayed && ready.empty()) return;
    auto messages = Json::array();
    messages.push_back(std::move(message));
    broadcast(std::move(messages));
}

void WebBridge::Impl::send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id,
        bool done, std::string_view reason, std::string_view error, const std::vector<std::string>& created) {
    flush_patches();
    auto messages = Json::array();
    messages.push_back({
        {"type", protocol::msg_workbench_operator_result},
        {"requestId", request_id},
        {"id", id},
        {"done", done},
        {"reason", reason},
        {"error", error},
        {"created", created},
    });
    server.send_binary(client, pack(std::move(messages), generation));
}

void WebBridge::Impl::replay(std::uint64_t client) {
    auto messages = Json::array();
    if (!config_message.is_null()) messages.push_back(config_message);
    messages.push_back(theme);
    if (host.layout) messages.push_back(layout_snapshot(*host.layout));
    if (host.document) messages.push_back(document_snapshot(*host.document, blobs.get()));
    for (const auto& item : collections) messages.push_back(item.second);
    for (const auto& item : panels) messages.push_back(item.second);
    for (const auto& item : tables) messages.push_back(item.second);
    for (const auto& item : jobs) messages.push_back(item.second);
    for (const auto& item : viewports) messages.push_back(item.second);
    if (!dialog.is_null()) messages.push_back(dialog);
    if (!selection_state.is_null()) messages.push_back(selection_state);
    if (!timeline_state.is_null()) messages.push_back(timeline_state);
    if (!status_bar_state.is_null()) messages.push_back(status_bar_state);
    if (host.document && host.evaluated) messages.push_back(evaluated_json(*host.document, *host.evaluated, blobs.get()));
    if (!stream_state.is_null()) messages.push_back(stream_state);
    server.send_binary(client, pack(std::move(messages), generation, true));
    ever_replayed = true;
    ready.push_back(client);
}

void WebBridge::Impl::connect_client(std::uint64_t client, std::string_view query) {
    if (ever_replayed) {
        if (const auto resume = parse_resume_generation(query)) {
            const bool up_to_date = *resume == generation;
            const bool covered = *resume < generation && !history.empty() &&
                history.front().generation <= *resume + 1;
            if (up_to_date || covered) {
                server.send_binary(client, pack(Json::array(), *resume, false));
                if (covered) {
                    for (const auto& entry : history)
                        if (entry.generation > *resume) server.send_binary(client, entry.payload);
                }
                ready.push_back(client);
                return;
            }
        }
    }
    replay(client);
}

void WebBridge::Impl::layout_changed() {
    if (host.on_layout_changed) host.on_layout_changed();
    publish(layout_snapshot(*host.layout));
}

void WebBridge::Impl::dispatch(const WsEvent& event) {
    const auto message = decode(event.payload);
    if (!message.is_object()) return;
    const auto type = message.value("type", "");
    const auto read_request_id = [](const Json& msg) -> std::string {
        const auto it = msg.find("requestId");
        return (it != msg.end() && it->is_string()) ? it->get<std::string>() : std::string();
    };
    if (type == protocol::msg_workbench_action_invoke) {
        if (!host.actions) return;
        const auto before = host.layout ? host.layout->serialize() : std::string();
        host.actions->invoke(message.at("id").get<std::string>(), read_context(message));
        if (host.layout && before != host.layout->serialize()) layout_changed();
    } else if (type == protocol::msg_workbench_operator_invoke) {
        const auto request_id = read_request_id(message);
        const auto id = message.at("id").get<std::string>();
        if (!host.operators) {
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, id, false, "No operator registry.", "", {});
            }
            return;
        }
        try {
            const auto result = host.operators->run(id, read_params(message, host.operators->describe(id), blobs.get()),
                read_context(message));
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, id, bool(result), result.reason, result.error,
                    result.created);
            }
        } catch (const std::exception& e) {
            if (request_id.empty()) throw;
            send_operator_result(event.client_id, request_id, id, false, "", e.what(), {});
        }
    } else if (type == protocol::msg_workbench_layout_update) {
        if (host.layout && host.layout->restore(message.at("snapshot").get<std::string>())) layout_changed();
    } else if (type == protocol::msg_workbench_undo_redo) {
        const auto request_id = read_request_id(message);
        const auto operation = message.value("operation", message.value("action", ""));
        if (!host.undo) {
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, operation, false, "No undo stack.", "", {});
            }
            return;
        }
        bool ok = false;
        if (operation == "undo") ok = host.undo->undo();
        else if (operation == "redo") ok = host.undo->redo();
        if (!request_id.empty()) {
            const std::string_view reason = ok ? std::string_view()
                : (operation == "undo" ? std::string_view("Nothing to undo.")
                    : (operation == "redo" ? std::string_view("Nothing to redo.")
                        : std::string_view("Unknown undo operation.")));
            send_operator_result(event.client_id, request_id, operation, ok, reason, "", {});
        }
    } else if (type == protocol::msg_workbench_property_change) {
        if (host.on_property_change)
            host.on_property_change(message.at("viewId").get<std::string>(), message.at("fieldId").get<std::string>(),
                message.value("value", Json()).dump(), message.value("draft", ""));
    } else if (type == protocol::msg_workbench_collection_interaction) {
        if (host.on_collection_interaction)
            host.on_collection_interaction(message.at("viewId").get<std::string>(), message.at("rowId").get<std::string>(),
                message.value("expandToggle", false));
    } else if (type == protocol::msg_workbench_selection_update) {
        if (host.on_selection_change) {
            WebSelectionState selection;
            selection.primary = message.value("primary", "");
            if (const auto objects = message.find("objects"); objects != message.end()) {
                if (!objects->is_array()) throw std::invalid_argument("Expected selection objects array");
                for (const auto& item : *objects) selection.objects.push_back(item.get<std::string>());
            }
            host.on_selection_change(selection);
        }
    } else if (type == protocol::msg_workbench_timeline_command) {
        if (host.on_timeline_command) {
            WebTimelineCommand command;
            command.command = message.at("command").get<std::string>();
            if (const auto flicks = message.find("timeFlicks"); flicks != message.end() && !flicks->is_null())
                command.time_flicks = read_integer(*flicks);
            if (const auto frames = message.find("frames"); frames != message.end() && !frames->is_null())
                command.frames = read_integer(*frames);
            host.on_timeline_command(command);
        }
    } else if (type == protocol::msg_workbench_stream_override) {
        if (host.on_stream_override) {
            const auto object = message.value("object", "");
            const auto property = message.value("property", "");
            const bool clear = message.value("clear", false);
            const auto value_it = message.find("value");
            if (clear || value_it == message.end() || value_it->is_null()) {
                host.on_stream_override(object, property, std::nullopt);
            } else {
                host.on_stream_override(object, property, read_value(*value_it, std::nullopt, blobs.get()));
            }
        }
    } else if (type == protocol::msg_workbench_table_interaction) {
        if (host.on_table_interaction) {
            WebTableInteraction interaction{message.at("viewId").get<std::string>(), message.value("rowId", ""),
                message.value("ctrl", false), message.value("shift", false), std::nullopt};
            if (message.contains("query")) interaction.query = read_table_query(message.at("query"));
            if (interaction.query || !interaction.row_id.empty()) host.on_table_interaction(interaction);
        }
    } else if (type == protocol::msg_workbench_job_command) {
        if (host.on_job_command) host.on_job_command({message.at("viewId").get<std::string>(),
            message.at("jobId").get<std::string>(), message.at("command").get<std::string>()});
    } else if (type == protocol::msg_workbench_dialog_response) {
        if (message.contains("revision") && (dialog.is_null() ||
            message.at("dialogId") != dialog.at("id") ||
            message.at("revision") != dialog.at("revision"))) return;
        if (host.on_dialog_response) host.on_dialog_response({message.at("dialogId").get<std::string>(),
            message.value("actionId", ""), message.value("inputText", ""), message.value("selectedPath", ""),
            message.value("cancelled", false)});
    } else if (type == protocol::msg_workbench_viewport2d_command) {
        if (host.on_viewport2d_command) {
            WebViewport2DCommand command;
            command.view_id = message.at("viewId").get<std::string>();
            command.command = message.at("command").get<std::string>();
            command.layer_id = message.value("layerId", "");
            command.item_id = message.value("itemId", "");
            if (message.contains("camera")) command.camera = read_camera(message.at("camera"));
            if (message.contains("tool")) command.tool = enum_value<Viewport2DTool>(message.at("tool"), tools);
            if (message.contains("geometry")) command.geometry = read_geometry(message.at("geometry"));
            if (message.contains("visible")) command.visible = message.at("visible").get<bool>();
            if (message.contains("opacity")) command.opacity = read_finite(message.at("opacity"));
            host.on_viewport2d_command(command);
        }
    } else if (host.on_custom_message) {
        host.on_custom_message(event.client_id, event.payload);
    }
}

void WebBridge::Impl::poll() {
    flush_patches();
    for (const auto& event : server.drain_events()) {
        if (event.kind == WsEvent::Connected) {
            connect_client(event.client_id, event.query);
        } else if (event.kind == WsEvent::Disconnected) {
            ready.erase(std::remove(ready.begin(), ready.end(), event.client_id), ready.end());
        } else {
            try {
                dispatch(event);
            } catch (const std::exception&) {
                // Invalid inputs and refused edits leave the connection usable.
            }
            flush_patches();
        }
    }
}

WebBridge::WebBridge(WebBridgeOptions options, WebBridgeHost host) {
    auto config_text = options.ui_config ? std::optional(serialize_ui_config_json(*options.ui_config)) : std::nullopt;
    impl_ = std::make_unique<Impl>(std::move(options), std::move(host), std::move(config_text));
}
WebBridge::~WebBridge() { stop(); }
bool WebBridge::start(std::string* error) { return impl_->start(error); }
void WebBridge::stop() { impl_->stop(); }
bool WebBridge::running() const { return impl_->server.running(); }
std::uint16_t WebBridge::port() const { return impl_->server.bound_port(); }
std::size_t WebBridge::client_count() const { return impl_->server.client_count(); }
void WebBridge::poll() { impl_->poll(); }

void WebBridge::publish_theme(const ColorTheme* theme, const ColorCustomizations& customizations) {
    impl_->theme = theme_tokens(theme ? *theme : impl_->default_theme, customizations);
    impl_->publish(impl_->theme);
}

void WebBridge::publish_layout() {
    if (impl_->host.layout) impl_->publish(layout_snapshot(*impl_->host.layout));
}

void WebBridge::publish_collection(const CollectionSnapshot& snapshot) {
    UiViewBinding binding;
    binding.kind = UiViewKind::Collection;
    binding.collection = snapshot;
    auto& message = impl_->collections[snapshot.id];
    message = {{"type", protocol::msg_collection_snapshot}, {"viewId", snapshot.id},
        {"snapshot", binding_json(std::move(binding)).at("collection")}};
    impl_->publish(message);
}

void WebBridge::publish_table(const TableSnapshot& snapshot) {
    auto& message = impl_->tables[snapshot.view_id];
    message = table_json(snapshot);
    impl_->publish(message);
}

void WebBridge::remove_table(std::string_view view_id) {
    const auto it = impl_->tables.find(view_id);
    if (it == impl_->tables.end()) return;
    TableSnapshot empty;
    empty.view_id = std::string(view_id);
    empty.revision = it->second.at("revision").get<std::uint64_t>();
    impl_->tables.erase(it);
    auto message = table_json(empty);
    message["removed"] = true;
    impl_->publish(std::move(message));
}

void WebBridge::publish_jobs(const JobsSnapshot& snapshot) {
    auto& message = impl_->jobs[snapshot.view_id];
    message = jobs_json(snapshot);
    impl_->publish(message);
}

void WebBridge::publish_dialog(const DialogState& state) {
    auto message = dialog_json(state);
    impl_->dialog = state.open ? message : Json();
    impl_->publish(std::move(message));
}

void WebBridge::clear_dialog() {
    if (impl_->dialog.is_null()) return;
    auto message = std::move(impl_->dialog);
    impl_->dialog = Json();
    message["open"] = false;
    impl_->publish(std::move(message));
}

void WebBridge::publish_viewport2d(const Viewport2DState& state) {
    auto& message = impl_->viewports[state.view_id];
    auto next = viewport_json(state);
    if (!message.is_null()) {
        for (auto& layer : next.at("layers")) {
            const auto& previous = message.at("layers");
            const auto found = std::find_if(previous.begin(), previous.end(),
                [&](const Json& candidate) { return candidate.at("id") == layer.at("id"); });
            if (found != previous.end())
                layer["revision"] = std::max(layer.at("revision").get<std::uint64_t>(),
                    found->at("revision").get<std::uint64_t>());
        }
    }
    message = std::move(next);
    impl_->publish(message);
}

void WebBridge::invalidate_viewport2d(std::string_view view_id, std::string_view layer_id, std::uint64_t revision,
        std::optional<Viewport2DBounds> dirty_world_bounds) {
    const auto retained = impl_->viewports.find(view_id);
    if (retained == impl_->viewports.end()) return;
    auto& layers = retained->second.at("layers");
    const auto layer = std::find_if(layers.begin(), layers.end(), [&](const Json& candidate) {
        return candidate.at("id").get_ref<const std::string&>() == layer_id;
    });
    if (layer == layers.end() || revision < layer->at("revision").get<std::uint64_t>()) return;
    (*layer)["revision"] = revision;
    Json message = {{"type", protocol::msg_viewport2d_invalidate}, {"viewId", view_id}, {"layerId", layer_id},
        {"revision", revision}};
    if (dirty_world_bounds) {
        const auto& b = *dirty_world_bounds;
        message["dirtyWorldBounds"] = {{"minX", b.min_x}, {"minY", b.min_y}, {"maxX", b.max_x}, {"maxY", b.max_y}};
    }
    impl_->publish(std::move(message));
}

void WebBridge::publish_property_panel(std::string_view view_id, const std::vector<UiPropertyFieldConfig>& fields) {
    UiViewBinding binding;
    binding.kind = UiViewKind::PropertyPanel;
    binding.fields = fields;
    auto& message = impl_->panels[std::string(view_id)];
    message = {{"type", protocol::msg_property_panel}, {"viewId", view_id},
        {"fields", binding_json(std::move(binding)).value("fields", Json::array())}};
    impl_->publish(message);
}

void WebBridge::publish_document_snapshot() {
    if (impl_->host.document) impl_->publish(document_snapshot(*impl_->host.document, impl_->blobs.get()));
}

void WebBridge::publish_selection(const WebSelectionState& selection) {
    impl_->selection_state = selection_json(selection);
    impl_->publish(impl_->selection_state);
}

void WebBridge::publish_timeline(const WebTimelineState& timeline) {
    impl_->timeline_state = timeline_json(timeline);
    impl_->publish(impl_->timeline_state);
}

void WebBridge::publish_status_bar(const std::vector<UiStatusBarItemConfig>& items) {
    impl_->status_bar_state = status_bar_json(items);
    impl_->publish(impl_->status_bar_state);
}

void WebBridge::publish_evaluated() {
    if (impl_->host.document && impl_->host.evaluated)
        impl_->publish(evaluated_json(*impl_->host.document, *impl_->host.evaluated, impl_->blobs.get()));
}

void WebBridge::publish_stream_frame(std::uint64_t sequence,
        const std::map<std::string, Properties, std::less<>>& overrides) {
    auto objects = Json::object();
    for (const auto& [id, props] : overrides) {
        if (props.empty()) continue;
        auto obj_props = Json::object();
        for (const auto& [name, value] : props) {
            obj_props[name] = value_json(value, impl_->blobs.get());
        }
        objects[id] = std::move(obj_props);
    }
    impl_->stream_state = {
        {"type", protocol::msg_stream_frame},
        {"sequence", sequence},
        {"overrides", std::move(objects)},
    };
    impl_->publish(impl_->stream_state);
}

void WebBridge::broadcast_viser_message_msgpack(std::string_view message_type, const Bytes& bytes) {
    auto message = decode(bytes);
    if (!message.is_object()) return;
    message["type"] = message_type;
    impl_->publish(std::move(message));
}

} // namespace rmlui_visual
