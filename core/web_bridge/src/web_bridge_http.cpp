#include "web_bridge_http.hpp"

#include "web_bridge_codec.hpp"

#include <rmlui_visual/sha256.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace rmlui_visual {
namespace web_bridge_detail {
namespace {

bool is_sha256_hex(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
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

void BlobStore::prune_expired_locked() {
    for (auto it = doc_.begin(); it != doc_.end();) {
        if (it->second.data.expired()) it = doc_.erase(it);
        else ++it;
    }
    next_doc_prune_ = std::max<std::size_t>(256, doc_.size() * 2);
}

void BlobStore::index_doc_blob(const Blob& blob) {
    if (blob.hash.empty() || !blob.data) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (doc_.size() >= next_doc_prune_) prune_expired_locked();
    doc_[blob.hash] = {blob.data, blob.mime};
}

void BlobStore::index_document(const Document& document) {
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

std::optional<std::pair<std::string, std::size_t>> BlobStore::put_uploaded(const Bytes& bytes) {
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

std::optional<BlobStore::Lookup> BlobStore::find(std::string_view hash) {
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

void BlobStore::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    doc_.clear();
    uploaded_.clear();
    uploaded_lru_.clear();
    uploaded_bytes_ = 0;
}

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

} // namespace web_bridge_detail

WebHttpHandler make_tile_http_handler(TileFetchFn fetch) {
    return web_bridge_detail::tile_http_handler(std::move(fetch));
}

WebHttpHandler make_revisioned_tile_http_handler(RevisionedTileFetchFn fetch) {
    return web_bridge_detail::tile_http_handler(std::move(fetch));
}

} // namespace rmlui_visual
