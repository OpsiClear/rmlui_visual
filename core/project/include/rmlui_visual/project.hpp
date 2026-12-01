#pragma once

#include <rmlui_visual/document.hpp>

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace rmlui_visual {

inline constexpr int project_version = 1;
inline constexpr auto project_extension = ".rvis-project";
// The deepest hierarchy a project holds, counting a root as depth 1. Reading and writing both refuse a deeper
// one, so every file that loads can be saved again.
inline constexpr std::size_t project_max_depth = 256;

// The document as project JSON: the same document always gives the same bytes. Throws std::runtime_error, and
// returns nothing, for a non-finite number in any value, color channels included ("Cannot save a non-finite
// number: <object>.<property>"), for text that is not UTF-8, and for a hierarchy deeper than project_max_depth.
// A finite color channel outside 0 to 1 is written as it is and reads back unchanged; only format_color() clamps
// it.
std::string write_project(const Document& document);
// A new document from project JSON. Throws std::runtime_error, and builds nothing, for a damaged, foreign,
// older-unsupported or newer file. Reading is strict: an unknown key or tag, a wrong JSON type, a duplicate key
// or a duplicate object ID fails the whole read.
Document read_project(std::string_view text);
// Writes a new temporary file beside the path, flushes it to the disk and moves it over the path, so the path
// holds the old file or all of the new one. A failed save removes the temporary file. Throws std::runtime_error
// with the operating system's reason on an I/O failure, and writes nothing when write_project() throws.
void save_project(const Document& document, const std::filesystem::path& path);
// read_project() on the file's bytes. Throws std::runtime_error when the file cannot be read.
Document load_project(const std::filesystem::path& path);

}
