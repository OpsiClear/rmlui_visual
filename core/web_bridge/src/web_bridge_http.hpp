#pragma once

#include <rmlui_visual/web_bridge.hpp>

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rmlui_visual::web_bridge_detail {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t max_uploaded_blobs = 128;
constexpr std::size_t max_uploaded_blob_bytes = 256 * 1024 * 1024;
constexpr std::size_t blob_stream_chunk_bytes = 64 * 1024;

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

    void prune_expired_locked();

public:
    struct Lookup {
        std::shared_ptr<const Bytes> data;
        std::string mime;
    };

    void index_doc_blob(const Blob& blob);
    void index_document(const Document& document);
    std::optional<std::pair<std::string, std::size_t>> put_uploaded(const Bytes& bytes);
    std::optional<Lookup> find(std::string_view hash);
    void clear();
};

Bytes to_bytes(std::string_view text);
WebHttpHandler make_http_handler(std::shared_ptr<BlobStore> store, WebHttpHandler fallback);
std::optional<std::string_view> parse_query_param(std::string_view query, std::string_view key);
std::optional<std::uint64_t> parse_resume_generation(std::string_view query);

} // namespace rmlui_visual::web_bridge_detail
