#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace rmlui_visual {

inline constexpr int project_version = 2;
inline constexpr int project_binary_version = 3;
inline constexpr auto project_extension = ".rvis-project";
// The deepest hierarchy a project holds: the document's cap. Reading refuses a deeper file, and writing checks
// it again as a guard.
inline constexpr std::size_t project_max_depth = document_max_depth;

// Writes deterministic v2 project JSON when the document has no Blob properties, or an "RVIS" v3 binary container when
// any Blob property is present. Throws std::runtime_error, and returns nothing, for a non-finite number in any value,
// color channels included ("Cannot save a non-finite number: <object>.<property>"), for text, mime or a Ref that is
// not UTF-8 and for a hierarchy deeper than project_max_depth.
std::string write_project(const Document& document);
// Always writes an "RVIS" v3 binary container containing 16-byte aligned deduplicated blobs + UTF-8 JSON.
std::string write_project_binary(const Document& document);
// A new document from project bytes (v1/v2 JSON or "RVIS" v3 binary container). Throws std::runtime_error, and builds
// nothing, for a damaged, foreign, older-unsupported or newer file. Reading is strict: an unknown key or tag, a wrong
// JSON type, a duplicate key, a duplicate object ID, or a corrupted/missing blob fails the whole read.
Document read_project(std::string_view text);
// Writes a new temporary file beside the path, flushes it to disk and moves it over the path. Returns the OS
// error on failure, removing the temporary file and leaving the previous file intact.
std::error_code save_file_atomically(const std::filesystem::path& path, std::string_view bytes);
// As above, but never replaces an existing file or link, even if it appeared during the write.
std::error_code create_file_atomically(const std::filesystem::path& path, std::string_view bytes);
// Saves write_project() atomically. Throws std::runtime_error with the operating system's reason on an I/O
// failure, and writes nothing when write_project() throws.
void save_project(const Document& document, const std::filesystem::path& path);
// read_project() on the file's bytes. Throws std::runtime_error when the file cannot be read.
Document load_project(const std::filesystem::path& path);

} // namespace rmlui_visual
