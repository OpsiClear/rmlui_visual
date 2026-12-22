#pragma once

#include <cstddef>
#include <filesystem>
#include <string_view>
#include <utility>
#include <vector>

namespace rmlui_visual {

// A read-only view of a whole file. A CJK font collection takes about 20 MB, and drawing text reads few of its pages.
class MappedFile {
    const unsigned char* data_ = nullptr;
    std::size_t size_ = 0;

public:
    // Empty when the file cannot be read.
    explicit MappedFile(const std::filesystem::path& path);
    MappedFile(MappedFile&& other) noexcept
        : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)) {}
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    ~MappedFile();
    const unsigned char* data() const { return data_; }
    std::size_t size() const { return size_; }
};

// A font that an operating system installs.
struct SystemFont {
    // The language whose shapes its Han characters have. Empty for a font that serves every language and has none.
    std::string_view language;
    const char* family;  // The face to use from a collection, or null for its first.
    const char* regular;
    const char* strong;  // The file for bold text, or null when it is the same one.
};

// The part of a language tag that decides the shape of Han characters: zh-CN, zh-TW, ja or ko, or empty.
std::string_view han_region(std::string_view language);

// Every known font, in the order to try them for text in this region: the system's text faces, the region's own fonts,
// then the rest. Text faces go first because a CJK font can draw Cyrillic as wide as Han characters.
std::vector<const SystemFont*> system_fonts(std::string_view region);

// Empty when the font is not installed.
std::filesystem::path find_system_font(std::string_view file);

// Characters outside Latin-1 that text in this language needs. Empty for a language that has none.
std::u32string_view language_letters(std::string_view language);

}
