#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace rmlui_visual::detail {

inline constexpr std::size_t manifest_limit = 64 * 1024;
inline constexpr std::size_t record_limit = 4 * manifest_limit + 512;

std::string read_extension_file(const std::filesystem::path&, std::size_t limit);
std::filesystem::path extension_record_directory(const std::filesystem::path& root);
std::optional<std::string> read_extension_record(const std::filesystem::path&);
void replace_extension_record(const std::filesystem::path&, const std::optional<std::string>& expected,
    std::string_view bytes);

}
