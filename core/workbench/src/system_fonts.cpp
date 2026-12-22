#include "system_fonts.hpp"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace rmlui_visual {
namespace {

// Text faces first, then the regional fonts, then symbols and other scripts.
#ifdef _WIN32
constexpr SystemFont fonts[] = {
    {"", nullptr, "segoeui.ttf", "seguisb.ttf"},
    {"zh-CN", nullptr, "msyh.ttc", "msyhbd.ttc"},
    {"zh-CN", nullptr, "simsun.ttc", nullptr},
    {"zh-TW", nullptr, "msjh.ttc", "msjhbd.ttc"},
    {"zh-TW", nullptr, "mingliu.ttc", nullptr},
    {"ja", "Yu Gothic UI", "YuGothM.ttc", "YuGothB.ttc"},
    {"ja", "Meiryo UI", "meiryo.ttc", "meiryob.ttc"},
    {"ja", "MS UI Gothic", "msgothic.ttc", nullptr},
    {"ko", nullptr, "malgun.ttf", "malgunbd.ttf"},
    {"ko", nullptr, "gulim.ttc", nullptr},
    {"", nullptr, "seguisym.ttf", nullptr},
    {"", nullptr, "Nirmala.ttc", nullptr},
    {"", nullptr, "Nirmala.ttf", "NirmalaB.ttf"},
    {"", nullptr, "LeelawUI.ttf", "LeelaUIb.ttf"},
};
#elif defined(__APPLE__)
constexpr SystemFont fonts[] = {
    {"", "Helvetica Neue", "HelveticaNeue.ttc", nullptr},
    {"", nullptr, "Arial.ttf", "Arial Bold.ttf"},
    {"zh-CN", "PingFang SC", "PingFang.ttc", nullptr},
    {"zh-CN", "Hiragino Sans GB", "Hiragino Sans GB.ttc", nullptr},
    {"zh-CN", "Heiti SC", "STHeiti Light.ttc", "STHeiti Medium.ttc"},
    {"zh-TW", "PingFang TC", "PingFang.ttc", nullptr},
    {"zh-TW", "Heiti TC", "STHeiti Light.ttc", "STHeiti Medium.ttc"},
    {"ja", nullptr, "ヒラギノ角ゴシック W3.ttc", "ヒラギノ角ゴシック W6.ttc"},
    {"ko", "Apple SD Gothic Neo", "AppleSDGothicNeo.ttc", nullptr},
    {"", nullptr, "Apple Symbols.ttf", nullptr},
    {"", nullptr, "Arial Unicode.ttf", nullptr},
};
#else
constexpr SystemFont fonts[] = {
    {"", nullptr, "NotoSans-Regular.ttf", "NotoSans-Bold.ttf"},
    {"", nullptr, "DejaVuSans.ttf", "DejaVuSans-Bold.ttf"},
    {"", nullptr, "LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf"},
    {"zh-CN", "Noto Sans CJK SC", "NotoSansCJK-Regular.ttc", "NotoSansCJK-Bold.ttc"},
    {"zh-CN", "Noto Sans CJK SC", "NotoSansCJK-VF.ttc", nullptr},
    {"zh-CN", nullptr, "NotoSansSC-Regular.otf", "NotoSansSC-Bold.otf"},
    {"zh-CN", nullptr, "SourceHanSansSC-Regular.otf", "SourceHanSansSC-Bold.otf"},
    {"zh-CN", nullptr, "SourceHanSansCN-Regular.otf", "SourceHanSansCN-Bold.otf"},
    {"zh-CN", nullptr, "wqy-microhei.ttc", nullptr},
    {"zh-CN", nullptr, "wqy-zenhei.ttc", nullptr},
    {"zh-CN", nullptr, "DroidSansFallbackFull.ttf", nullptr},
    {"zh-CN", nullptr, "DroidSansFallback.ttf", nullptr},
    {"zh-TW", "Noto Sans CJK TC", "NotoSansCJK-Regular.ttc", "NotoSansCJK-Bold.ttc"},
    {"zh-TW", "Noto Sans CJK TC", "NotoSansCJK-VF.ttc", nullptr},
    {"zh-TW", nullptr, "NotoSansTC-Regular.otf", "NotoSansTC-Bold.otf"},
    {"zh-TW", nullptr, "SourceHanSansTC-Regular.otf", "SourceHanSansTC-Bold.otf"},
    {"zh-TW", nullptr, "SourceHanSansTW-Regular.otf", "SourceHanSansTW-Bold.otf"},
    {"zh-TW", nullptr, "uming.ttc", nullptr},
    {"ja", "Noto Sans CJK JP", "NotoSansCJK-Regular.ttc", "NotoSansCJK-Bold.ttc"},
    {"ja", "Noto Sans CJK JP", "NotoSansCJK-VF.ttc", nullptr},
    {"ja", nullptr, "NotoSansJP-Regular.otf", "NotoSansJP-Bold.otf"},
    {"ja", nullptr, "SourceHanSansJP-Regular.otf", "SourceHanSansJP-Bold.otf"},
    {"ja", nullptr, "ipagp.ttf", nullptr},
    {"ja", nullptr, "TakaoPGothic.ttf", nullptr},
    {"ja", nullptr, "VL-PGothic-Regular.ttf", nullptr},
    {"ko", "Noto Sans CJK KR", "NotoSansCJK-Regular.ttc", "NotoSansCJK-Bold.ttc"},
    {"ko", "Noto Sans CJK KR", "NotoSansCJK-VF.ttc", nullptr},
    {"ko", nullptr, "NotoSansKR-Regular.otf", "NotoSansKR-Bold.otf"},
    {"ko", nullptr, "SourceHanSansKR-Regular.otf", "SourceHanSansKR-Bold.otf"},
    {"ko", nullptr, "NanumGothic.ttf", "NanumGothicBold.ttf"},
    {"ko", nullptr, "UnDotum.ttf", "UnDotumBold.ttf"},
    {"", nullptr, "NotoSansSymbols2-Regular.ttf", nullptr},
    {"", nullptr, "NotoSansSymbols-Regular.ttf", nullptr},
    {"", nullptr, "Symbola.ttf", nullptr},
};
#endif

std::filesystem::path home_directory(const char* variable) {
#ifdef _WIN32
    wchar_t value[MAX_PATH];
    const std::wstring name(variable, variable + std::string_view(variable).size());
    const auto length = GetEnvironmentVariableW(name.c_str(), value, MAX_PATH);
    return length && length < MAX_PATH ? std::filesystem::path(value) : std::filesystem::path();
#else
    const char* value = std::getenv(variable);
    return value ? std::filesystem::path(value) : std::filesystem::path();
#endif
}

std::vector<std::filesystem::path> font_directories() {
    std::vector<std::filesystem::path> result;
#ifdef _WIN32
    wchar_t windows[MAX_PATH];
    if (const auto length = GetWindowsDirectoryW(windows, MAX_PATH); length && length < MAX_PATH)
        result.push_back(std::filesystem::path(windows) / "Fonts");
    if (const auto home = home_directory("LOCALAPPDATA"); !home.empty())
        result.push_back(home / "Microsoft" / "Windows" / "Fonts");
#elif defined(__APPLE__)
    result = {"/System/Library/Fonts", "/System/Library/Fonts/Supplemental", "/Library/Fonts"};
    if (const auto home = home_directory("HOME"); !home.empty()) result.push_back(home / "Library" / "Fonts");
#else
    result = {"/usr/share/fonts", "/usr/local/share/fonts"};
    if (const auto home = home_directory("HOME"); !home.empty()) {
        result.push_back(home / ".local" / "share" / "fonts");
        result.push_back(home / ".fonts");
    }
#endif
    return result;
}

}

#ifdef _WIN32

MappedFile::MappedFile(const std::filesystem::path& path) {
    const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0) {
        if (const auto mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr)) {
            data_ = static_cast<const unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
            if (data_) size_ = static_cast<std::size_t>(size.QuadPart);
            // The view keeps the file and its mapping open.
            CloseHandle(mapping);
        }
    }
    CloseHandle(file);
}

MappedFile::~MappedFile() {
    if (data_) UnmapViewOfFile(data_);
}

#else

MappedFile::MappedFile(const std::filesystem::path& path) {
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return;
    struct stat status {};
    if (!fstat(file, &status) && status.st_size > 0) {
        const auto size = static_cast<std::size_t>(status.st_size);
        if (void* view = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0); view != MAP_FAILED) {
            data_ = static_cast<const unsigned char*>(view);
            size_ = size;
        }
    }
    close(file);
}

MappedFile::~MappedFile() {
    if (data_) munmap(const_cast<unsigned char*>(data_), size_);
}

#endif

std::string_view han_region(std::string_view language) {
    const auto base = language.substr(0, language.find_first_of("-_.@"));
    if (base == "ja") return "ja";
    if (base == "ko") return "ko";
    if (base != "zh") return {};
    // Hong Kong and Macau read the Traditional script, as Taiwan does.
    for (const std::string_view mark : {"Hant", "TW", "HK", "MO"})
        if (language.find(mark) != std::string_view::npos) return "zh-TW";
    return "zh-CN";
}

std::vector<const SystemFont*> system_fonts(std::string_view region) {
    std::vector<const SystemFont*> result;
    for (const auto& font : fonts) result.push_back(&font);
    const auto* regional = std::find_if(std::begin(fonts), std::end(fonts),
        [](const auto& font) { return !font.language.empty(); });
    const auto rank = [&](const SystemFont* font) {
        if (font->language.empty()) return font < regional ? 0 : 2;
        return font->language == region ? 1 : 3;
    };
    std::stable_sort(result.begin(), result.end(),
        [&](const auto* left, const auto* right) { return rank(left) < rank(right); });
    return result;
}

std::filesystem::path find_system_font(std::string_view file) {
    std::error_code error;
#if defined(_WIN32) || defined(__APPLE__)
    const auto name = std::filesystem::u8path(file.begin(), file.end());
    for (const auto& directory : font_directories())
        if (auto path = directory / name; std::filesystem::is_regular_file(path, error)) return path;
    return {};
#else
    // Distributions sort their fonts into different folders.
    static const auto installed = [&error] {
        std::map<std::string, std::filesystem::path, std::less<>> result;
        for (const auto& directory : font_directories()) {
            std::filesystem::recursive_directory_iterator at(directory,
                std::filesystem::directory_options::skip_permission_denied, error);
            for (; !error && at != std::filesystem::recursive_directory_iterator(); at.increment(error))
                result.emplace(at->path().filename().string(), at->path());
        }
        return result;
    }();
    const auto found = installed.find(file);
    return found == installed.end() ? std::filesystem::path() : found->second;
#endif
}

std::u32string_view language_letters(std::string_view language) {
    constexpr std::pair<std::string_view, std::u32string_view> letters[] = {
        {"zh-CN", U"简体设置语言"}, {"zh-TW", U"繁體設定語言"}, {"ja", U"日本語カナのガ"}, {"ko", U"한국어설정"},
        {"ru", U"ЖжЩщЯяЁё"}, {"tr", U"ĞğİıŞş"}, {"pl", U"ĄąĆćĘęŁłŃńŚśŹźŻż"}, {"vi", U"ĂăĐđƠơƯưạếộ"},
    };
    const auto region = han_region(language);
    const auto key = region.empty() ? language.substr(0, language.find_first_of("-_.@")) : region;
    const auto found = std::find_if(std::begin(letters), std::end(letters),
        [&](const auto& entry) { return entry.first == key; });
    return found == std::end(letters) ? std::u32string_view() : found->second;
}

}
