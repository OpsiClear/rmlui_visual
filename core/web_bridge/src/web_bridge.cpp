#include <rmlui_visual/web_bridge.hpp>

#include "http_ws_server.hpp"

#include <rmlui_visual/detail/operator_json.hpp>
#include <rmlui_visual/detail/ui_config_json.hpp>
#include <rmlui_visual/evaluated_view.hpp>
#include <rmlui_visual/grid.hpp>
#include <rmlui_visual/operators.hpp>
#include <rmlui_visual/protocol_contract.hpp>
#include <rmlui_visual/sha256.hpp>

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
#include <random>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {
namespace {

using Json = nlohmann::json;
using Bytes = std::vector<std::uint8_t>;
using operator_json::read_integer;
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
    std::size_t next_doc_prune_ = 256;
    std::unordered_map<std::string, UploadedBlob> uploaded_;
    std::list<std::string> uploaded_lru_;
    std::size_t uploaded_bytes_ = 0;

    void prune_expired_locked() {
        for (auto it = doc_.begin(); it != doc_.end();) {
            if (it->second.data.expired()) it = doc_.erase(it);
            else ++it;
        }
        next_doc_prune_ = std::max<std::size_t>(256, doc_.size() * 2);
    }

public:
    struct Lookup {
        std::shared_ptr<const Bytes> data;
        std::string mime;
    };

    void index_doc_blob(const Blob& blob) {
        if (blob.hash.empty() || !blob.data) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (doc_.size() >= next_doc_prune_) prune_expired_locked();
        doc_[blob.hash] = {blob.data, blob.mime};
    }

    void index_document(const Document& document) {
        std::lock_guard<std::mutex> lock(mutex_);
        prune_expired_locked();
        for (const auto& id : document.preorder()) {
            for (const auto& [name, val] : document.properties(id)) {
                (void)name;
                if (const auto* blob = std::get_if<Blob>(&val); blob && !blob->hash.empty() && blob->data) {
                    doc_[blob->hash] = {blob->data, blob->mime};
                }
            }
        }
    }

    std::optional<std::pair<std::string, std::size_t>> put_uploaded(const Bytes& bytes) {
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
        auto shared = std::make_shared<const Bytes>(bytes);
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
            res.headers["Cache-Control"] = req.auth_required
                ? "private, max-age=31536000, immutable"
                : "public, max-age=31536000, immutable";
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

// Build DOM in a single pass while enforcing the MessagePack nesting cap.
struct BoundedJsonBuilder final : nlohmann::json_sax<Json> {
    struct Frame {
        Json node;
        std::string key;
        bool has_key = false;
    };
    static constexpr std::size_t max_depth = 64;
    static constexpr std::size_t max_reserve = 65536;

    std::vector<Frame> stack;
    Json root;
    std::string pending_key;
    bool has_pending_key = false;
    bool failed = false;

    bool push_value(Json value) {
        if (stack.empty()) {
            root = std::move(value);
            return true;
        }
        auto& top = stack.back();
        if (top.has_key) {
            top.node[std::move(top.key)] = std::move(value);
            top.has_key = false;
        } else {
            top.node.push_back(std::move(value));
        }
        return true;
    }

    bool null() override { return push_value(nullptr); }
    bool boolean(bool value) override { return push_value(value); }
    bool number_integer(number_integer_t value) override { return push_value(value); }
    bool number_unsigned(number_unsigned_t value) override { return push_value(value); }
    bool number_float(number_float_t value, const string_t&) override { return push_value(value); }
    bool string(string_t& value) override { return push_value(std::move(value)); }
    bool binary(binary_t& value) override { return push_value(Json::binary(std::move(value))); }
    bool start_object(std::size_t) override {
        if (stack.size() >= max_depth) {
            failed = true;
            return false;
        }
        stack.push_back({Json::object(), std::move(pending_key), std::exchange(has_pending_key, false)});
        return true;
    }
    bool key(string_t& value) override {
        if (stack.empty()) {
            failed = true;
            return false;
        }
        stack.back().key = std::move(value);
        stack.back().has_key = true;
        return true;
    }
    bool end_object() override {
        if (stack.empty()) {
            failed = true;
            return false;
        }
        auto finished = std::move(stack.back());
        stack.pop_back();
        if (stack.empty()) {
            root = std::move(finished.node);
            return true;
        }
        auto& parent = stack.back();
        if (parent.has_key) {
            parent.node[std::move(parent.key)] = std::move(finished.node);
            parent.has_key = false;
        } else {
            parent.node.push_back(std::move(finished.node));
        }
        return true;
    }
    bool start_array(std::size_t size) override {
        if (stack.size() >= max_depth) {
            failed = true;
            return false;
        }
        Json arr = Json::array();
        if (size != std::size_t(-1) && size <= max_reserve) {
            arr.get_ref<Json::array_t&>().reserve(size);
        }
        stack.push_back({std::move(arr), std::move(pending_key), std::exchange(has_pending_key, false)});
        return true;
    }
    bool end_array() override { return end_object(); }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
        failed = true;
        return false;
    }
};

Json decode(const Bytes& bytes) {
    BoundedJsonBuilder builder;
    if (!Json::sax_parse(bytes, &builder, Json::input_format_t::msgpack) || builder.failed ||
            !builder.stack.empty()) {
        return Json();
    }
    return std::move(builder.root);
}

std::string agent_tool_json(const Json& message) {
    try {
        return message.dump();
    } catch (const Json::type_error&) {
        // A MessagePack string can contain invalid UTF-8. Preserve routing so the host can fail a malformed result.
        if (message.at("op") != "result") throw;
        return Json{{"type", protocol::msg_workbench_agent_tool}, {"op", "result"}, {"id", message.at("id")},
            {"callId", message.at("callId")}}.dump();
    }
}

std::optional<std::string_view> parse_query_param(std::string_view query, std::string_view key) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto part = query.substr(0, amp);
        const auto eq = part.find('=');
        if (eq != std::string_view::npos && part.substr(0, eq) == key) {
            return part.substr(eq + 1);
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

std::optional<std::uint64_t> parse_resume_generation(std::string_view query) {
    const auto val = parse_query_param(query, "resume_broadcast_generation");
    if (!val || val->empty()) return {};
    std::uint64_t generation = 0;
    const auto parsed = std::from_chars(val->data(), val->data() + val->size(), generation);
    if (parsed.ec != std::errc() || parsed.ptr != val->data() + val->size() || generation == 0) return {};
    return generation;
}

std::string make_session_id() {
    std::random_device rd;
    const auto now = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    std::seed_seq seed{rd(), rd(), static_cast<unsigned>(now & 0xffffffffu), static_cast<unsigned>(now >> 32)};
    std::mt19937_64 rng(seed);
    constexpr char hex[] = "0123456789abcdef";
    std::string out(32, '0');
    for (int part = 0; part < 2; ++part) {
        std::uint64_t v = rng();
        for (int i = 0; i < 16; ++i) {
            out[static_cast<std::size_t>(part * 16 + i)] = hex[(v >> (60 - i * 4)) & 0xf];
        }
    }
    return out;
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

DocumentValue read_value(const Json& value, std::optional<ParameterType> expected, BlobStore* store = nullptr) {
    return operator_json::read_value(value, expected, [store](const Json& blob_json, BlobDType dtype,
            std::vector<std::uint64_t> shape, std::string mime) {
        if (const auto data_it = blob_json.find("data"); data_it != blob_json.end() && !data_it->is_null()) {
            if (!data_it->is_binary()) throw std::invalid_argument("Expected MessagePack binary blob data");
            const auto& bin = data_it->get_binary();
            Blob blob = Blob::from_bytes(Bytes(bin.begin(), bin.end()), dtype, std::move(shape), std::move(mime));
            if (store) store->index_doc_blob(blob);
            return blob;
        }
        if (!store) throw std::invalid_argument("Missing blob store");
        const auto& hash = blob_json.at("hash").get_ref<const std::string&>();
        const auto found = store->find(hash);
        if (!found) throw std::invalid_argument("Unknown blob hash");
        return Blob::from_shared_verified(found->data, hash, dtype, std::move(shape), std::move(mime));
    });
}

OperatorParams read_params(const Json& message, const std::optional<OperatorDescription>& description,
        BlobStore* store = nullptr) {
    return operator_json::read_params(message, description, [store](const Json& value, std::optional<ParameterType> type) {
        return read_value(value, type, store);
    });
}

std::optional<std::string_view> command_editor(const Json& message) {
    const auto target = message.find("editorId");
    if (target == message.end()) return std::string_view{};
    if (!target->is_string()) return std::nullopt;
    return target->get_ref<const std::string&>();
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

Json layout_snapshot(std::string snapshot, std::string_view request_id = {}) {
    Json message = {{"type", protocol::msg_layout_snapshot}, {"snapshot", std::move(snapshot)}};
    if (!request_id.empty()) message["requestId"] = request_id;
    return message;
}

Json action_states_json(const ActionRegistry& actions, const ActionContext& context,
        const std::function<bool(std::string_view)>& allow_action) {
    auto states = Json::object();
    for (const auto& entry : actions.all_actions(context)) {
        if (allow_action && !allow_action(entry.definition.id)) continue;
        Json item = {
            {"visible", entry.status.visible},
            {"enabled", entry.status.enabled},
            {"checked", entry.status.checked},
        };
        if (!entry.status.disabled_reason.empty()) item["disabledReason"] = entry.status.disabled_reason;
        states[entry.definition.id] = std::move(item);
    }
    return {{"type", protocol::msg_action_state_snapshot}, {"states", std::move(states)}};
}

Json context_keys_json(const ContextKeyService& keys) {
    auto out = Json::object();
    for (const auto& [key, val] : keys.flatten()) {
        std::visit([&](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, double>) {
                if (std::isfinite(v)) out[key] = v;
            } else {
                out[key] = v;
            }
        }, val);
    }
    return {{"type", protocol::msg_context_keys_snapshot}, {"keys", std::move(out)}};
}

const char* theme_type(ColorThemeType type) {
    switch (type) {
    case ColorThemeType::Light: return "light";
    case ColorThemeType::HighContrastDark: return "hc";
    case ColorThemeType::HighContrastLight: return "hcLight";
    default: return "dark";
    }
}

Json theme_colors(const ResolvedColors& colors) {
    auto result = Json::object();
    for (const auto& [id, color] : colors) result[id] = css_color(color);
    return result;
}

void set_theme_tokens(Json& message, const ColorTheme& theme, const ColorCustomizations& customizations) {
    auto& tokens = message["theme"];
    tokens["name"] = theme.label;
    tokens["type"] = theme_type(theme.type);
    tokens["colors"] = theme_colors(theme.colors);
    auto overrides = Json::object();
    for (const auto& [id, color] : customizations) overrides[id] = color ? Json(css_color(*color)) : Json(nullptr);
    message["customizations"] = std::move(overrides);
}

Json selection_json(const WebSelectionState& selection) {
    return {{"type", protocol::msg_selection_snapshot}, {"primary", selection.primary}, {"objects", selection.objects}};
}

Json timeline_json(const WebTimelineState& timeline) {
    Json message = {{"type", protocol::msg_timeline_state}, {"sequenceId", timeline.sequence_id},
        {"timeFlicks", timeline.time_flicks}, {"startFlicks", timeline.start_flicks},
        {"durationFlicks", timeline.duration_flicks}, {"rateNumerator", timeline.rate_numerator},
        {"rateDenominator", timeline.rate_denominator}, {"playing", timeline.playing}, {"loop", timeline.loop},
        {"keyTimesFlicks", timeline.key_times_flicks}};
    if (timeline.can_play) message["canPlay"] = *timeline.can_play;
    if (const auto& selection = timeline.selection)
        message["selection"] = {{"primary", selection->primary}, {"objects", selection->objects}};
    return message;
}

Json status_bar_json(const std::vector<UiStatusBarItemConfig>& items) {
    auto payload = ui_config_detail::write_status_bar(items);
    // MessagePack accepts malformed UTF-8. Ask the JSON writer for its exact error only on invalid strings.
    for (const auto& item : payload) {
        for (const auto& field : item) {
            const auto* text = field.get_ptr<const std::string*>();
            if (text && !web_bridge_detail::valid_utf8(reinterpret_cast<const std::uint8_t*>(text->data()), text->size()))
                (void)field.dump();
        }
    }
    return {{"type", protocol::msg_status_bar_snapshot}, {"items", std::move(payload)}};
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

template<class Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) return false;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

Json editor_snapshot(const WebEditorSession& session) {
    auto groups = Json::array();
    for (const auto& group : session.groups) {
        auto tabs = Json::array();
        for (const auto& tab : group.tabs) {
            tabs.push_back({{"id", tab.id}, {"title", tab.title}, {"sourceItem", tab.source_item},
                {"pinned", tab.pinned}, {"preview", tab.preview}, {"selected", tab.selected},
                {"modified", tab.modified}, {"closable", tab.closable}, {"split", tab.split}});
            if (!tab.breadcrumb_labels.empty()) tabs.back()["breadcrumbLabels"] = tab.breadcrumb_labels;
        }
        groups.push_back({{"tabs", std::move(tabs)}, {"active", group.active}, {"locked", group.locked}});
    }
    return {{"type", protocol::msg_layout_snapshot}, {"snapshot", ""}, {"editorSession", {
        {"viewId", session.view_id}, {"sourceView", session.source_view}, {"grid", session.grid},
        {"revision", session.revision}, {"focused", session.focused}, {"maximized", session.maximized},
        {"groups", std::move(groups)}}}};
}

std::optional<WebEditorSession> editor_update(const Json& request, const Json& published) {
    if (request.at("viewId") != published.at("viewId") ||
        request.at("revision") != published.at("revision")) return {};
    WebEditorSession session;
    session.view_id = published.at("viewId").get<std::string>();
    session.source_view = published.at("sourceView").get<std::string>();
    session.revision = read_integer<std::uint64_t>(request.at("revision"));
    session.grid = request.at("grid").get<std::string>();
    session.focused = read_integer<std::size_t>(request.at("focused"));
    session.maximized = request.at("maximized").get<bool>();
    const auto& groups = request.at("groups");
    Grid grid;
    if (!groups.is_array() || groups.size() > 64 || session.focused >= groups.size() ||
        !grid.restore(session.grid) || !grid.contains(std::to_string(session.focused))) return {};
    for (const auto& id : grid.leaves()) {
        std::size_t index = 0;
        if (!parse_integer(id, index) || index >= groups.size() || id != std::to_string(index)) return {};
    }

    // Clients can arrange or close existing documents, never invent documents,
    // change ownership or turn a dirty document into a replaceable preview.
    std::map<std::string_view, const Json*, std::less<>> remaining;
    for (const auto& group : published.at("groups"))
        for (const auto& tab : group.at("tabs"))
            remaining.emplace(tab.at("id").get_ref<const std::string&>(), &tab);
    for (const auto& item : groups) {
        auto& group = session.groups.emplace_back();
        group.active = item.at("active").get<std::string>();
        group.locked = item.at("locked").get<bool>();
        const auto& tabs = item.at("tabs");
        if (!tabs.is_array() || (!tabs.empty() && !grid.contains(std::to_string(session.groups.size() - 1)))) return {};
        bool found = false, unpinned = false, preview = false;
        for (const auto& value : tabs) {
            auto& tab = group.tabs.emplace_back();
            tab.id = value.at("id").get<std::string>();
            const auto previous = remaining.find(tab.id);
            if (previous == remaining.end()) return {};
            const auto& source = *previous->second;
            remaining.erase(previous);
            tab.title = source.at("title").get<std::string>();
            tab.source_item = source.at("sourceItem").get<std::string>();
            if (const auto labels = source.find("breadcrumbLabels"); labels != source.end())
                labels->get_to(tab.breadcrumb_labels);
            tab.closable = source.at("closable").get<bool>();
            tab.modified = source.at("modified").get<bool>();
            tab.pinned = value.at("pinned").get<bool>();
            tab.preview = value.at("preview").get<bool>();
            tab.selected = value.at("selected").get<bool>();
            tab.split = value.at("split").get<std::string>();
            if (!tab.split.empty() && tab.split != "horizontal" && tab.split != "vertical") return {};
            if (tab.pinned && unpinned) return {};
            if (tab.preview && (preview || tab.pinned || tab.modified || !source.at("preview").get<bool>())) return {};
            if (!tab.pinned) unpinned = true;
            if (tab.preview) preview = true;
            if (tab.id == group.active) found = true;
        }
        if (tabs.empty() ? !group.active.empty() : !found) return {};
    }
    for (const auto& tab : remaining) if (!tab.second->at("closable").get<bool>()) return {};
    return session;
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
        if (layer.overview_source_pixel_limit &&
                (*layer.overview_source_pixel_limit == 0 || *layer.overview_source_pixel_limit > 64 * 1024 * 1024))
            throw std::invalid_argument("Overview source pixel limit must be between 1 and 67108864");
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
        if (layer.overview_source_pixel_limit)
            layers.back()["overviewSourcePixelLimit"] = *layer.overview_source_pixel_limit;
        if (!layer.overview_tile_url_template.empty())
            layers.back()["overviewTileUrlTemplate"] = layer.overview_tile_url_template;
    }
    for (const auto& item : state.vectors) {
        vectors.push_back({{"id", item.id}, {"layerId", item.layer_id}, {"label", item.label},
            {"geometry", geometry_json(item.geometry)}, {"fill", rgba_json(item.fill)}, {"stroke", rgba_json(item.stroke)},
            {"selectedFill", rgba_json(item.selected_fill)}, {"selectedStroke", rgba_json(item.selected_stroke)},
            {"strokePx", item.stroke_px}, {"radiusPx", item.radius_px}, {"selected", item.selected},
            {"hitTestable", item.hit_testable}});
        if (item.label_anchor && std::isfinite(item.label_anchor->x) && std::isfinite(item.label_anchor->y))
            vectors.back()["labelAnchor"] = {{"x", item.label_anchor->x}, {"y", item.label_anchor->y}};
    }
    Json result = {{"type", protocol::msg_viewport2d_state}, {"viewId", state.view_id}, {"revision", state.revision},
        {"camera", camera_json(state.camera)}, {"activeTool", tools.at(static_cast<std::size_t>(state.active_tool))},
        {"unitName", state.unit_name}, {"unitsPerWorld", state.units_per_world},
        {"layers", std::move(layers)}, {"vectors", std::move(vectors)}};
    if (state.microns_per_world) {
        const auto spacing = *state.microns_per_world;
        if (!(spacing.x > 0 && spacing.y > 0 && std::isfinite(spacing.x) && std::isfinite(spacing.y)))
            throw std::invalid_argument("Physical spacing requires two finite positive axes");
        result["micronsPerWorld"] = {{"x", spacing.x}, {"y", spacing.y}};
        const bool square = spacing.x == spacing.y;
        result["unitName"] = square ? "um" : "px";
        result["unitsPerWorld"] = square ? spacing.x : 1.;
    }
    if (!state.source_scale_caption.empty()) result["sourceScaleCaption"] = state.source_scale_caption;
    if (state.report_size) result["reportSize"] = true;
    if (state.read_only) result["readOnly"] = true;
    if (!state.empty_message.empty()) result["emptyMessage"] = state.empty_message;
    if (!state.fit_layer_id.empty()) result["fitLayerId"] = state.fit_layer_id;
    if (state.camera_epoch) result["cameraEpoch"] = *state.camera_epoch;
    if (state.modified) result["modified"] = true;
    return result;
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

WebHttpResponse unavailable_tile(TileUnavailable reason = TileUnavailable::Missing) {
    WebHttpResponse response;
    const bool superseded = reason == TileUnavailable::Superseded;
    response.status = superseded ? 204 : 404;
    response.status_text = superseded ? "No Content" : "Not Found";
    if (superseded) response.content_type.clear();
    response.headers["Cache-Control"] = "no-store";
    return response;
}

template<class Fetch>
WebHttpHandler tile_http_handler(Fetch fetch) {
    return [fetch = std::move(fetch)](const WebHttpRequest& request) -> std::optional<WebHttpResponse> {
        constexpr std::string_view prefix = "/tiles/";
        const auto path = std::string_view(request.raw_path.empty() ? request.path : request.raw_path);
        if ((request.method != "GET" && request.method != "HEAD") ||
            path.substr(0, prefix.size()) != prefix) return std::nullopt;

        auto rest = path.substr(prefix.size());
        std::array<std::string_view, 4> parts;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const auto slash = rest.find('/');
            if ((i + 1 == parts.size()) != (slash == rest.npos)) return unavailable_tile();
            parts[i] = rest.substr(0, slash);
            if (slash != rest.npos) rest.remove_prefix(slash + 1);
        }
        TileCoord2D coord;
        std::optional<std::uint64_t> revision;
        if (!fetch || parts[0].empty() || !parse_integer(parts[1], coord.level) || coord.level < 0 ||
            !parse_integer(parts[2], coord.tx) || coord.tx < 0 || !parse_integer(parts[3], coord.ty) || coord.ty < 0 ||
            !read_tile_query(request.query, coord, revision)) return unavailable_tile();
        const auto layer_id = request.raw_path.empty()
            ? std::optional<std::string>(parts[0]) : decode_tile_layer(parts[0]);
        if (!layer_id) return unavailable_tile();
        auto result = fetch(*layer_id, coord, revision);
        TileData2D* tile;
        if constexpr (std::is_same_v<Fetch, TileFetchFn>) {
            if (!result) return unavailable_tile();
            tile = &*result;
        } else {
            if (const auto* reason = std::get_if<TileUnavailable>(&result)) return unavailable_tile(*reason);
            tile = &std::get<TileData2D>(result);
        }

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

} // namespace

std::vector<std::string> web_action_items(std::string_view item) {
    static constexpr int max_depth = 1;
    std::vector<std::string> result;
    struct Collector : nlohmann::json_sax<Json> {
        std::vector<std::string>& out;
        int depth = 0;
        bool valid = true;
        explicit Collector(std::vector<std::string>& target) : out(target) {}
        bool null() override { return false; }
        bool boolean(bool) override { return false; }
        bool number_integer(number_integer_t) override { return false; }
        bool number_unsigned(number_unsigned_t) override { return false; }
        bool number_float(number_float_t, const string_t&) override { return false; }
        bool binary(binary_t&) override { return false; }
        bool start_object(std::size_t) override { return false; }
        bool key(string_t&) override { return false; }
        bool end_object() override { return false; }
        bool start_array(std::size_t) override { return ++depth <= max_depth; }
        bool end_array() override { --depth; return depth == 0; }
        bool string(string_t& value) override {
            if (depth != 1) return false;
            out.push_back(std::move(value));
            return true;
        }
        bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
            valid = false;
            return false;
        }
    } sax(result);
    if (!Json::sax_parse(item.begin(), item.end(), &sax) || !sax.valid) return {};
    return result;
}

WebHttpHandler make_tile_http_handler(TileFetchFn fetch) {
    return tile_http_handler(std::move(fetch));
}

WebHttpHandler make_revisioned_tile_http_handler(RevisionedTileFetchFn fetch) {
    return tile_http_handler(std::move(fetch));
}

class WebBridge::Impl {
public:
    struct HistoryEntry {
        std::uint64_t generation = 0;
        Bytes payload;
    };

    struct DialogRequest {
        std::string id;
        std::uint64_t revision;
        std::function<void(const DialogResponse&)> respond;
    };

    Impl(WebBridgeOptions options, WebBridgeHost host, std::optional<std::string> config_text)
        : host(std::move(host)),
          share_agent(this->host.on_agent_command && !options.auth_token.empty()),
          share_agent_tools(this->host.on_agent_tool && !options.auth_token.empty()),
          allow_action(std::move(options.allow_action)),
          config_message(options.ui_config ? Json{{"type", protocol::msg_workbench_config},
              {"config", ui_config_detail::write_config(*options.ui_config, ui_config_detail::PixelEncoding::Binary)}} :
              Json()),
          default_theme(options.ui_config ? resolve_ui_config_theme(*options.ui_config) :
              builtin_color_theme(BuiltinTheme::Dark2026)),
          blobs(std::make_shared<BlobStore>()),
          server({std::move(options.host), options.port, std::move(options.static_dir), std::move(config_text),
              this->host.on_wake, std::move(options.auth_token),
              make_http_handler(blobs, this->host.on_http_request)}) {
        auto customizations = options.ui_config ? std::move(options.ui_config->theme.customizations) :
            ColorCustomizations{};
        for (const auto& [id, color] : this->host.color_customizations) customizations[id] = color;
        set_theme(this->host.theme, customizations);
        for (const auto& [preset, colors] : this->host.preset_colors)
            theme["theme"]["presetColors"][preset] = theme_colors(colors);
    }

    WebBridgeHost host;
    const bool share_agent;
    const bool share_agent_tools;
    const std::function<bool(std::string_view)> allow_action;
    const Json config_message;
    const ColorTheme default_theme;
    Json theme = {{"type", protocol::msg_theme_tokens}};
    std::shared_ptr<BlobStore> blobs;
    HttpWsServer server;
    std::uint64_t runtime_epoch = 0;
    std::uint64_t generation = 1;
    bool ever_replayed = false;
    std::size_t subscription = 0;
    // Only clients that have queued their initial replay or resume can receive incremental broadcasts.
    std::vector<std::uint64_t> ready;
    std::optional<std::uint64_t> current_client;
    std::uint64_t dialog_revision = 0;
    std::map<std::uint64_t, DialogRequest> dialog_requests;
    std::deque<HistoryEntry> history;
    std::size_t history_bytes = 0;
    std::uint64_t resume_floor = 1;
    // A streamed transcript supersedes all its previous revisions; retain only the latest for resume.
    std::uint64_t agent_generation = 0;
    std::uint64_t stream_generation = 0;
    Json agent_state;
    std::map<std::string, Json, std::less<>> collections, panels, tables, jobs, viewports;
    Json selection_state, timeline_state, status_bar_state, stream_state, dialog;
    Json action_states_state, context_keys_state, editor_state;
    std::string layout_state;
    std::string session_id = make_session_id();
    std::map<std::string, std::string, std::less<>> parents;
    std::vector<Json> patches;
    std::size_t patches_bytes = 0;

    void set_theme(const ColorTheme* value, const ColorCustomizations& customizations) {
        const auto& resolved = value ? *value : default_theme;
        set_theme_tokens(theme, resolved, customizations);
        server.set_light_color_scheme(resolved.type == ColorThemeType::Light ||
            resolved.type == ColorThemeType::HighContrastLight);
    }

    bool start(std::string* error);
    void reset_runtime();
    void stop();
    void poll();
    void record_patch(const DocumentChange& change);
    void reset_parents();
    void flush_patches();
    void replay(std::uint64_t client);
    void connect_client(std::uint64_t client, std::string_view query);
    void notify_disconnect(std::uint64_t client) noexcept;
    const Json* collection_snapshot(const std::string& view_id) const;
    void dispatch(const WsEvent& event);
    void dispatch_command(const WsEvent& event, const Json& message, std::string_view type);
    void dispatch_agent(std::uint64_t client, const Json& message);
    void dispatch_agent_tool(std::uint64_t client, const Json& message);
    void send_direct(std::uint64_t client, Json message);
    Bytes pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay = std::nullopt);
    void record_history(std::uint64_t batch_generation, const Bytes& bytes);
    void broadcast(Json messages, std::optional<std::uint64_t> except = {});
    template<class Message>
    void publish(Message&& message, std::optional<std::uint64_t> except = {});
    void send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id, bool done,
        std::string_view reason, std::string_view error, const std::vector<std::string>& created);
    void publish_layout(std::string snapshot, std::string_view request_id = {});
    void layout_changed(std::string_view request_id = {}, std::string snapshot = {});
};

bool WebBridge::Impl::start(std::string* error) {
    if ((host.on_agent_command && !share_agent) || (host.on_agent_tool && !share_agent_tools)) {
        if (error) *error = "Sharing the assistant requires a web authentication token";
        return false;
    }
    if (server.running()) return server.start(error);
    reset_runtime();
    session_id = make_session_id();
    if (!server.start(error)) return false;
    if (host.document) {
        try {
            reset_parents();
            subscription = host.document->subscribe([this](const DocumentChange& change) { record_patch(change); });
        } catch (...) {
            reset_runtime();
            throw;
        }
    }
    return true;
}

void WebBridge::Impl::reset_runtime() {
    ++runtime_epoch;
    current_client.reset();
    dialog_requests.clear();
    if (subscription) {
        host.document->unsubscribe(subscription);
        subscription = 0;
    }
    server.stop();
    for (const auto client : std::exchange(ready, {})) notify_disconnect(client);
    history.clear();
    history_bytes = 0;
    resume_floor = 1;
    agent_generation = 0;
    stream_generation = 0;
    ever_replayed = false;
    layout_state.clear();
    generation = 1;
    patches.clear();
    patches_bytes = 0;
    parents.clear();
    stream_state = Json();
    blobs->clear();
}

void WebBridge::Impl::stop() {
    reset_runtime();
    agent_state = Json();
    dialog = Json();
    action_states_state = Json();
    context_keys_state = Json();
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
        static constexpr std::size_t max_pending_patches = 2048;
        static constexpr std::size_t max_pending_patch_bytes = 16u * 1024 * 1024;
        const std::size_t est_bytes = 128 + changes.size() * 64 + objects.size() * 256 + property_patches.size() * 128;
        if (patches.size() >= max_pending_patches || patches_bytes + est_bytes > max_pending_patch_bytes) {
            patches.clear();
            patches_bytes = 0;
            history.clear();
            history_bytes = 0;
            const auto next_gen = ++generation;
            resume_floor = next_gen;
            if (!ready.empty()) {
                server.broadcast_binary_to(ready,
                    pack(Json::array({document_snapshot(document, blobs.get())}), next_gen));
            }
            return;
        }
        Json msg = {{"type", protocol::msg_document_patch}, {"revision", report.revision}, {"replaced", report.replaced},
            {"roots", document.roots()}, {"changes", std::move(changes)}, {"objects", std::move(objects)}};
        if (!property_patches.empty()) msg["propertyPatches"] = std::move(property_patches);
        patches_bytes += est_bytes;
        patches.push_back(std::move(msg));
    }
}

Bytes WebBridge::Impl::pack(Json messages, std::uint64_t batch_generation, std::optional<bool> replay) {
    const auto seconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    Json batch = {{"messages", std::move(messages)}, {"timestampSec", seconds},
        {"broadcastGeneration", batch_generation}, {"sessionId", session_id}};
    if (replay) batch["replayBroadcast"] = *replay;
    return Json::to_msgpack(batch);
}

void WebBridge::Impl::record_history(std::uint64_t batch_generation, const Bytes& bytes) {
    if (bytes.size() > max_history_bytes) {
        history.clear();
        history_bytes = 0;
        resume_floor = batch_generation;
        return;
    }
    while (!history.empty() &&
            (history.size() >= max_history_entries || history_bytes + bytes.size() > max_history_bytes)) {
        resume_floor = history.front().generation;
        history_bytes -= history.front().payload.size();
        history.pop_front();
    }
    history_bytes += bytes.size();
    history.push_back({batch_generation, bytes});
}

void WebBridge::Impl::broadcast(Json messages, std::optional<std::uint64_t> except) {
    if (!ever_replayed && ready.empty()) return;
    const auto next_gen = ++generation;
    auto bytes = pack(std::move(messages), next_gen);
    record_history(next_gen, bytes);
    if (ready.empty()) return;
    if (!except) return server.broadcast_binary_to(ready, bytes);
    if (ready.size() > 1) {
        std::vector<std::uint64_t> peers;
        peers.reserve(ready.size() - 1);
        for (const auto client : ready)
            if (client != *except) peers.push_back(client);
        server.broadcast_binary_to(peers, bytes);
    }
}

void WebBridge::Impl::flush_patches() {
    if (patches.empty()) return;
    if (ever_replayed || !ready.empty()) broadcast(std::move(patches));
    patches.clear();
    patches_bytes = 0;
}

template<class Message>
void WebBridge::Impl::publish(Message&& message, std::optional<std::uint64_t> except) {
    flush_patches();
    if (!ever_replayed && ready.empty()) return;
    auto messages = Json::array();
    messages.push_back(std::forward<Message>(message));
    broadcast(std::move(messages), except);
}

void WebBridge::Impl::send_direct(std::uint64_t client, Json message) {
    flush_patches();
    auto messages = Json::array();
    messages.push_back(std::move(message));
    server.send_binary(client, pack(std::move(messages), generation));
}

void WebBridge::Impl::send_operator_result(std::uint64_t client, std::string_view request_id, std::string_view id,
        bool done, std::string_view reason, std::string_view error, const std::vector<std::string>& created) {
    send_direct(client, {
        {"type", protocol::msg_workbench_operator_result},
        {"requestId", request_id},
        {"id", id},
        {"done", done},
        {"reason", reason},
        {"error", error},
        {"created", created},
    });
}

void WebBridge::Impl::replay(std::uint64_t client) {
    auto messages = Json::array();
    if (!config_message.is_null()) messages.push_back(config_message);
    messages.push_back(theme);
    if (host.layout) {
        auto snapshot = host.layout->serialize();
        // A late joiner can see an unsynced native edit. No single baseline then covers every peer.
        if (!ever_replayed) layout_state = snapshot;
        else if (layout_state != snapshot) layout_state.clear();
        messages.push_back(layout_snapshot(std::move(snapshot)));
    }
    if (host.document) messages.push_back(document_snapshot(*host.document, blobs.get()));
    for (const auto& item : collections) messages.push_back(item.second);
    for (const auto& item : panels) messages.push_back(item.second);
    for (const auto& item : tables) messages.push_back(item.second);
    for (const auto& item : jobs) messages.push_back(item.second);
    for (const auto& item : viewports) messages.push_back(item.second);
    if (!editor_state.is_null()) messages.push_back(editor_state);
    if (!agent_state.is_null()) messages.push_back(agent_state);
    if (!dialog.is_null()) messages.push_back(dialog);
    if (!selection_state.is_null()) messages.push_back(selection_state);
    if (!timeline_state.is_null()) messages.push_back(timeline_state);
    if (!status_bar_state.is_null()) messages.push_back(status_bar_state);
    if (host.document && host.evaluated) messages.push_back(evaluated_json(*host.document, *host.evaluated, blobs.get()));
    if (!stream_state.is_null()) messages.push_back(stream_state);
    if (!action_states_state.is_null()) {
        messages.push_back(action_states_state);
    } else if (host.actions) {
        auto states = action_states_json(*host.actions, {}, allow_action);
        if (!states.at("states").empty()) {
            action_states_state = states;
            messages.push_back(std::move(states));
        }
    }
    if (!context_keys_state.is_null()) {
        messages.push_back(context_keys_state);
    } else if (host.context_keys) {
        auto keys = context_keys_json(*host.context_keys);
        if (!keys.at("keys").empty()) {
            context_keys_state = keys;
            messages.push_back(std::move(keys));
        }
    }
    server.send_binary(client, pack(std::move(messages), generation, true));
    ever_replayed = true;
    ready.push_back(client);
}

void WebBridge::Impl::connect_client(std::uint64_t client, std::string_view query) {
    const auto resume_sid = parse_query_param(query, "resume_session_id");
    const bool session_ok = !resume_sid || *resume_sid == session_id;
    if (ever_replayed && session_ok) {
        const auto resume = parse_resume_generation(query);
        if (resume && *resume >= resume_floor && *resume <= generation) {
            server.send_binary(client, pack(Json::array(), *resume, false));
            auto entry = history.begin();
            const auto send_through = [&](std::uint64_t last) {
                for (; entry != history.end() && entry->generation <= last; ++entry)
                    if (entry->generation > *resume) server.send_binary(client, entry->payload);
            };
            if (agent_generation > *resume && !stream_state.is_null() && stream_generation > *resume) {
                if (agent_generation <= stream_generation) {
                    send_through(agent_generation);
                    server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
                    send_through(stream_generation);
                    server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
                } else {
                    send_through(stream_generation);
                    server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
                    send_through(agent_generation);
                    server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
                }
            } else if (agent_generation > *resume) {
                send_through(agent_generation);
                server.send_binary(client, pack(Json::array({agent_state}), agent_generation));
            } else if (!stream_state.is_null() && stream_generation > *resume) {
                send_through(stream_generation);
                server.send_binary(client, pack(Json::array({stream_state}), stream_generation));
            }
            if (*resume < generation) send_through(generation);
            ready.push_back(client);
            return;
        }
    }
    replay(client);
}

void WebBridge::Impl::notify_disconnect(std::uint64_t client) noexcept {
    dialog_requests.erase(client);
    if (!host.on_disconnect) return;
    try {
        host.on_disconnect(client);
    } catch (...) {
        // Finish tearing down the other clients even when stop runs from the destructor.
    }
}

void WebBridge::Impl::publish_layout(std::string snapshot, std::string_view request_id) {
    if (!ever_replayed) return;
    // Only the sender gets the acknowledgement. Other peers and resume history get the same
    // canonical layout at the same generation, without this connection's request ID.
    if (request_id.empty() || snapshot != layout_state) {
        layout_state = std::move(snapshot);
        publish(layout_snapshot(layout_state), request_id.empty() ? std::nullopt : current_client);
    }
    if (!request_id.empty() && current_client)
        send_direct(*current_client, layout_snapshot(layout_state, request_id));
}

void WebBridge::Impl::layout_changed(std::string_view request_id, std::string snapshot) {
    if (host.on_layout_changed) host.on_layout_changed();
    if (snapshot.empty() || host.on_layout_changed) snapshot = host.layout->serialize();
    publish_layout(std::move(snapshot), request_id);
}

void WebBridge::Impl::dispatch_agent(std::uint64_t client, const Json& message) {
    if (!share_agent) return;
    const auto refuse = [&](std::string_view reason) {
        if (agent_state.is_null()) return;
        // A refusal is local to the sender. Never invalidate another client's pending approval.
        auto reply = agent_state;
        auto& state = reply.at("state");
        state["status"] = reason;
        if (state["phase"] != "running" && state["phase"] != "approval") state["phase"] = "error";
        send_direct(client, std::move(reply));
    };
    const auto command = message.find("command");
    if (command == message.end() || !command->is_object()) {
        refuse("Expected an assistant command object");
        return;
    }
    try {
        if (host.allow_editor_command) {
            // Even a text-only send can request a document tool or invoke /undo. Keep cancel and reject available.
            const auto op = command->find("op");
            if (op != command->end() && (*op == "send" || *op == "approve" || *op == "allow" || *op == "undo")) {
                const auto editor = command_editor(message);
                if (!editor || !host.allow_editor_command(*editor)) {
                    refuse("The active editor changed. Retry in the intended editor.");
                    return;
                }
            }
        }
        host.on_agent_command(command->dump());
    } catch (const std::invalid_argument& error) {
        refuse(error.what());
    } catch (const std::exception&) {
        refuse("Could not process the assistant command");
    }
}

void WebBridge::Impl::dispatch_agent_tool(std::uint64_t client, const Json& message) {
    if (share_agent_tools) {
        try {
            host.on_agent_tool(client, agent_tool_json(message));
            return;
        } catch (const std::exception&) {
            // Do not send host exceptions to the peer.
        }
    }
    const auto op = message.find("op");
    if (op == message.end() || (*op != "register" && *op != "unregister")) return;
    std::string_view id;
    if (const auto it = message.find("id"); it != message.end() && it->is_string())
        id = it->get_ref<const std::string&>();
    send_direct(client, {{"type", protocol::msg_agent_tool}, {"op", *op == "register" ? "registered" : "unregistered"},
        {"id", id.size() <= 64 ? id : std::string_view{}}, {"ok", false},
        {"text", share_agent_tools ? "Could not process the assistant tool request" :
            "Assistant tool registration is disabled"}});
}

const Json* WebBridge::Impl::collection_snapshot(const std::string& view_id) const {
    // A live publication supersedes the initial binding, even when it withdraws activation.
    if (const auto live = collections.find(view_id); live != collections.end()) return &live->second.at("snapshot");
    if (config_message.is_null()) return nullptr;
    const auto& views = config_message.at("config").at("views");
    const auto binding = views.find(view_id);
    if (binding == views.end() || binding->at("kind") != "collection" || !binding->contains("collection")) return nullptr;
    return &binding->at("collection");
}

void WebBridge::Impl::dispatch(const WsEvent& event) {
    const auto message = decode(event.payload);
    if (!message.is_object()) return;
    const auto type = message.value("type", "");
    struct ClientScope {
        std::optional<std::uint64_t>& current;
        std::optional<std::uint64_t> previous;
        ~ClientScope() { if (current) current = previous; } // stop() invalidates the entire dispatch stack.
    } scope{current_client, std::exchange(current_client, event.client_id)};
    if (type == protocol::msg_workbench_agent_command) return dispatch_agent(event.client_id, message);
    if (type == protocol::msg_workbench_agent_tool) return dispatch_agent_tool(event.client_id, message);
    if (type == protocol::msg_agent_snapshot || type == protocol::msg_agent_tool) return;
    if (!host.on_client_command) return dispatch_command(event, message, type);

    host.on_client_command(event.client_id, true);
    try {
        dispatch_command(event, message, type);
    } catch (...) {
        host.on_client_command(event.client_id, false);
        throw;
    }
    host.on_client_command(event.client_id, false);
}

void WebBridge::Impl::dispatch_command(const WsEvent& event, const Json& message, std::string_view type) {
    const auto read_request_id = [](const Json& msg) -> std::string {
        const auto it = msg.find("requestId");
        return (it != msg.end() && it->is_string()) ? it->get<std::string>() : std::string();
    };
    // Edits can follow a tab switch in the same poll, before the host has
    // committed the new active document. Keep dialog replies and per-viewport
    // commands independently routed by their own identities.
    if (host.allow_editor_command && (type == protocol::msg_workbench_action_invoke ||
            type == protocol::msg_workbench_undo_redo || type == protocol::msg_workbench_operator_invoke ||
            type == protocol::msg_workbench_property_change || type == protocol::msg_workbench_collection_interaction ||
            type == protocol::msg_workbench_table_interaction || type == protocol::msg_workbench_selection_update ||
            type == protocol::msg_workbench_timeline_command || type == protocol::msg_workbench_stream_override ||
            type == protocol::msg_workbench_job_command)) {
        const auto editor = command_editor(message);
        if (!editor) return;
        if (!host.allow_editor_command(*editor)) {
            if (type == protocol::msg_workbench_undo_redo || type == protocol::msg_workbench_operator_invoke) {
                const auto request_id = read_request_id(message);
                if (!request_id.empty())
                    send_operator_result(event.client_id, request_id, message.value("id", message.value("operation", "")),
                        false, "The active editor changed.", "", {});
            } else if (type == protocol::msg_workbench_property_change) {
                const auto view_id = message.value("viewId", "");
                if (const auto it = panels.find(view_id); it != panels.end()) send_direct(event.client_id, it->second);
            }
            return;
        }
    }
    if (type == protocol::msg_workbench_action_invoke) {
        if (!host.actions) return;
        const auto& id = message.at("id").get_ref<const std::string&>();
        if (allow_action && !allow_action(id)) return;
        const auto before = host.layout ? host.layout->serialize() : std::string();
        // The message does not name the browser control, but a user operated one.
        host.actions->invoke(id, read_context(message), ActionTrigger::Click);
        if (host.layout) {
            auto after = host.layout->serialize();
            if (before != after) layout_changed({}, std::move(after));
        }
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
            const auto params = read_params(message, host.operators->describe(id), blobs.get());
            auto context = read_context(message);
            const auto result = host.run_timeline_operator && context.view == "timeline" && !context.scope.empty()
                ? host.run_timeline_operator(id, params, std::move(context))
                : host.operators->run(id, params, context);
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, id, bool(result), result.reason, result.error,
                    result.created);
            }
        } catch (const std::exception& e) {
            if (request_id.empty()) throw;
            send_operator_result(event.client_id, request_id, id, false, "", e.what(), {});
        }
    } else if (type == protocol::msg_workbench_layout_update) {
        if (message.contains("editorSession")) {
            if (editor_state.is_null()) return;
            if (host.on_editor_session_change) {
                const auto update = editor_update(message.at("editorSession"), editor_state.at("editorSession"));
                if (update && host.on_editor_session_change(*update)) return;
            }
            // Undo optimistic local changes for this client without echoing a stale layout to all peers.
            send_direct(event.client_id, editor_state);
        } else if (host.layout) {
            const auto request_id = read_request_id(message);
            const auto snapshot = message.find("snapshot");
            const bool restored = snapshot != message.end() && snapshot->is_string() &&
                host.layout->restore_user_layout(snapshot->get_ref<const std::string&>());
            if (restored) layout_changed(request_id);
            else if (!request_id.empty())
                send_direct(event.client_id, layout_snapshot(host.layout->serialize(), request_id));
        }
    } else if (type == protocol::msg_workbench_undo_redo) {
        const auto request_id = read_request_id(message);
        const auto operation = message.value("operation", message.value("action", ""));
        if (!host.undo && !host.on_undo_redo) {
            if (!request_id.empty()) {
                send_operator_result(event.client_id, request_id, operation, false, "No undo stack.", "", {});
            }
            return;
        }
        bool ok = false;
        try {
            if (operation == "undo") ok = host.undo ? host.undo->undo() : host.on_undo_redo(false);
            else if (operation == "redo") ok = host.undo ? host.undo->redo() : host.on_undo_redo(true);
        } catch (const std::exception& e) {
            if (request_id.empty()) throw;
            send_operator_result(event.client_id, request_id, operation, false, "", e.what(), {});
            return;
        }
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
        WebCollectionInteraction item{message.at("viewId").get<std::string>(), message.at("rowId").get<std::string>(),
            message.value("expandToggle", false), message.value("ctrl", false), message.value("shift", false),
            message.value("activate", false), message.value("scope", "")};
        if (item.activate && (!host.on_collection_event || item.expand_toggle || item.view_id.empty() || item.row_id.empty()))
            return;
        // Legacy selections and disclosures may be unscoped. An activation must always
        // identify an enabled row in the exact collection the host is sharing now.
        if (item.activate || message.contains("scope")) {
            const auto* snapshot = collection_snapshot(item.view_id);
            if (!snapshot || snapshot->at("scope") != item.scope) return;
            if (item.activate) {
                if (!snapshot->value("rowActivation", false) || snapshot->at("state") != "Ready") return;
                const auto& rows = snapshot->at("rows");
                const auto row = std::find_if(rows.begin(), rows.end(), [&](const Json& entry) {
                    return entry.at("id").get_ref<const std::string&>() == item.row_id;
                });
                if (row == rows.end() || row->contains("disabledReason")) return;
            }
        }
        if (host.on_collection_event) host.on_collection_event(item);
        else if (host.on_collection_interaction)
            host.on_collection_interaction(item.view_id, item.row_id, item.expand_toggle);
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
            const auto& known = protocol::timeline_commands;
            if (std::find(known.begin(), known.end(), command.command) == known.end()) return;
            if (command.command == "chooseSequence" || command.command == "selectItems") {
                if (!timeline_state.contains("selection")) return;
                command.sequence_id = message.at("sequenceId").get<std::string>();
                if (command.sequence_id.empty()) return;
                if (command.command == "selectItems") {
                    const auto& selection = message.at("selection");
                    auto& next = command.selection.emplace();
                    next.primary = selection.at("primary").get<std::string>();
                    next.objects = selection.at("objects").get<std::vector<std::string>>();
                }
            }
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
                message.value("ctrl", false), message.value("shift", false), std::nullopt, message.value("scope", "")};
            if (message.contains("query")) interaction.query = read_table_query(message.at("query"));
            if (interaction.query || !interaction.row_id.empty()) host.on_table_interaction(interaction);
        }
    } else if (type == protocol::msg_workbench_job_command) {
        if (host.on_job_command) host.on_job_command({message.at("viewId").get<std::string>(),
            message.at("jobId").get<std::string>(), message.at("command").get<std::string>()});
    } else if (type == protocol::msg_workbench_dialog_response) {
        const auto request = dialog_requests.find(event.client_id);
        if (request != dialog_requests.end()) {
            if (message.at("dialogId") != request->second.id || !message.contains("revision") ||
                    read_integer<std::uint64_t>(message.at("revision")) != request->second.revision) return;
        } else if (!host.on_dialog_response || dialog.is_null() || message.at("dialogId") != dialog.at("id") ||
                (message.contains("revision") &&
                    read_integer<std::uint64_t>(message.at("revision")) != dialog.at("revision").get<std::uint64_t>()))
            return;
        const DialogResponse response{message.at("dialogId").get<std::string>(), message.value("actionId", ""),
            message.value("inputText", ""), message.value("selectedPath", ""), message.value("cancelled", false)};
        if (request == dialog_requests.end()) return host.on_dialog_response(response);

        DialogState closed;
        closed.id = std::move(request->second.id);
        closed.revision = request->second.revision;
        auto respond = std::move(request->second.respond);
        dialog_requests.erase(request);
        send_direct(event.client_id, dialog_json(closed));
        if (respond) respond(response);
    } else if (type == protocol::msg_workbench_viewport2d_command) {
        if (host.on_viewport2d_command) {
            WebViewport2DCommand command;
            command.view_id = message.at("viewId").get<std::string>();
            command.command = message.at("command").get<std::string>();
            const auto view = viewports.find(command.view_id);
            if (command.command == "resize") {
                if (view == viewports.end() || !view->second.contains("reportSize")) return;
                command.width = read_integer<std::uint16_t>(message.at("width"));
                command.height = read_integer<std::uint16_t>(message.at("height"));
                if (!command.width || !command.height) return;
                host.on_viewport2d_command(command);
                return;
            }
            // A camera drag or wheel event can cross a host override in flight.
            // Older clients don't echo an epoch and retain their existing navigation behavior.
            if (command.command == "setCamera" && message.contains("cameraEpoch")) {
                command.camera_epoch = read_integer<std::uint32_t>(message.at("cameraEpoch"));
                if (view == viewports.end() || !view->second.contains("cameraEpoch") ||
                    view->second.at("cameraEpoch") != *command.camera_epoch) return;
            }
            if (message.contains("stateRevision"))
                command.state_revision = read_integer<std::uint64_t>(message.at("stateRevision"));
            if (view != viewports.end()) {
                if (view->second.contains("emptyMessage")) return;
                if (view->second.contains("readOnly") &&
                    (command.command == "createGeometry" || command.command == "editGeometry" ||
                     (command.command == "setTool" && message.at("tool") != "select" && message.at("tool") != "measure")))
                    return;
            }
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
    const auto epoch = runtime_epoch;
    for (const auto& event : server.drain_events()) {
        if (event.kind == WsEvent::Connected) {
            connect_client(event.client_id, event.query);
        } else if (event.kind == WsEvent::Disconnected) {
            const auto peer = std::find(ready.begin(), ready.end(), event.client_id);
            if (peer == ready.end()) continue;
            ready.erase(peer);
            notify_disconnect(event.client_id);
        } else {
            try {
                dispatch(event);
            } catch (const std::exception&) {
                // Invalid inputs and refused edits leave the connection usable.
            }
        }
        // A host callback can stop and even restart the bridge while this batch is being dispatched.
        if (runtime_epoch != epoch) return;
        flush_patches();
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
    impl_->set_theme(theme, customizations);
    impl_->publish(impl_->theme);
}

void WebBridge::publish_layout() {
    if (impl_->host.layout && impl_->ever_replayed) impl_->publish_layout(impl_->host.layout->serialize());
}

void WebBridge::sync_layout() {
    if (!impl_->host.layout || !impl_->ever_replayed) return;
    auto snapshot = impl_->host.layout->serialize();
    if (snapshot != impl_->layout_state) impl_->publish_layout(std::move(snapshot));
}

void WebBridge::publish_editor_session(const WebEditorSession& session) {
    impl_->editor_state = editor_snapshot(session);
    impl_->publish(impl_->editor_state);
}

void WebBridge::clear_editor_session() {
    if (impl_->editor_state.is_null()) return;
    impl_->editor_state = Json();
    impl_->publish(Json{{"type", protocol::msg_layout_snapshot}, {"snapshot", ""}, {"editorSession", nullptr}});
}

void WebBridge::publish_action_states(const ActionContext& context) {
    if (!impl_->host.actions || (!impl_->ever_replayed && impl_->ready.empty())) return;
    auto next = action_states_json(*impl_->host.actions, context, impl_->allow_action);
    if (next == impl_->action_states_state) return;
    impl_->action_states_state = next;
    impl_->publish(std::move(next));
}

void WebBridge::publish_context_keys() {
    if (!impl_->host.context_keys || (!impl_->ever_replayed && impl_->ready.empty())) return;
    auto next = context_keys_json(*impl_->host.context_keys);
    if (next == impl_->context_keys_state) return;
    impl_->context_keys_state = next;
    impl_->publish(std::move(next));
}

void WebBridge::publish_collection(const CollectionSnapshot& snapshot) {
    auto payload = ui_config_detail::write_collection(snapshot, ui_config_detail::PixelEncoding::Binary);
    auto& message = impl_->collections[snapshot.id];
    message = {{"type", protocol::msg_collection_snapshot}, {"viewId", snapshot.id}, {"snapshot", std::move(payload)}};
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

void WebBridge::publish_agent(std::string_view state_json) {
    if (!impl_->share_agent) return;
    auto state = Json::parse(state_json.begin(), state_json.end(), nullptr, false);
    if (!state.is_object()) throw std::invalid_argument("Expected an assistant state object");
    impl_->agent_state = {{"type", protocol::msg_agent_snapshot}, {"state", std::move(state)}};
    impl_->flush_patches();
    if (!impl_->ever_replayed) return;
    impl_->agent_generation = ++impl_->generation;
    if (!impl_->ready.empty())
        impl_->server.broadcast_binary_to(impl_->ready, impl_->pack(Json::array({impl_->agent_state}), impl_->generation));
}

void WebBridge::send_agent_tool(std::uint64_t client_id, std::string_view message_json) {
    if (!impl_->share_agent_tools ||
        std::find(impl_->ready.begin(), impl_->ready.end(), client_id) == impl_->ready.end()) return;
    auto message = Json::parse(message_json.begin(), message_json.end(), nullptr, false);
    const auto type = message.find("type");
    if (type == message.end() || !type->is_string() || type->get_ref<const std::string&>() != protocol::msg_agent_tool)
        throw std::invalid_argument("Expected an AgentToolMessage object");
    impl_->send_direct(client_id, std::move(message));
}

std::optional<std::uint64_t> WebBridge::current_client() const { return impl_->current_client; }

void WebBridge::request_dialog(DialogState state, std::function<void(const DialogResponse&)> respond) {
    if (!impl_->current_client || !impl_->dialog.is_null()) return;
    const auto peer = *impl_->current_client;
    state.open = true;
    state.revision = ++impl_->dialog_revision;
    auto message = dialog_json(state);
    impl_->dialog_requests.insert_or_assign(peer, Impl::DialogRequest{std::move(state.id), state.revision,
        std::move(respond)});
    impl_->send_direct(peer, std::move(message));
}

void WebBridge::publish_dialog(const DialogState& state) {
    auto message = dialog_json(state);
    impl_->dialog_requests.clear();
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
    auto next = viewport_json(state);
    auto& message = impl_->viewports[state.view_id];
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

void WebBridge::remove_viewport2d(std::string_view view_id) {
    const auto it = impl_->viewports.find(view_id);
    if (it == impl_->viewports.end()) return;
    Viewport2DState empty;
    empty.view_id = it->first;
    empty.revision = it->second.at("revision").get<std::uint64_t>();
    impl_->viewports.erase(it);
    auto message = viewport_json(empty);
    message["removed"] = true;
    impl_->publish(std::move(message));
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
    auto payload = ui_config_detail::write_fields(fields, ui_config_detail::PixelEncoding::Binary);
    auto& message = impl_->panels[std::string(view_id)];
    message = {{"type", protocol::msg_property_panel}, {"viewId", view_id}};
    message["fields"] = std::move(payload);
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
    impl_->flush_patches();
    if (!impl_->ever_replayed && impl_->ready.empty()) return;
    impl_->stream_generation = ++impl_->generation;
    if (!impl_->ready.empty())
        impl_->server.broadcast_binary_to(impl_->ready,
            impl_->pack(Json::array({impl_->stream_state}), impl_->generation));
}

void WebBridge::broadcast_message_msgpack(std::string_view message_type, const Bytes& bytes) {
    if (message_type == protocol::msg_agent_snapshot || message_type == protocol::msg_workbench_agent_command ||
        message_type == protocol::msg_agent_tool || message_type == protocol::msg_workbench_agent_tool) return;
    auto message = decode(bytes);
    if (!message.is_object()) return;
    message["type"] = message_type;
    impl_->publish(std::move(message));
}

} // namespace rmlui_visual
