#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual::detail {

inline constexpr std::size_t manifest_limit = 64 * 1024;
inline constexpr std::size_t record_limit = 4 * manifest_limit + 512;

std::string read_extension_file(const std::filesystem::path&, std::size_t limit);
std::filesystem::path extension_record_directory(const std::filesystem::path& root);
std::optional<std::string> read_extension_record(const std::filesystem::path&);
std::string read_preferences(const std::filesystem::path&, std::size_t max_bytes);
void replace_preferences(const std::filesystem::path&, std::string_view expected, std::string_view bytes,
    std::size_t max_bytes);
// Replaces the file with what `edit` makes of its current bytes, or of nothing when it does not exist. The lock spans
// both, so changes by several windows add up.
void update_preferences(const std::filesystem::path&, std::size_t max_bytes,
    const std::function<std::string(const std::optional<std::string>& current)>& edit);
void replace_extension_record(const std::filesystem::path&, const std::optional<std::string>& expected,
    std::string_view bytes);

}
