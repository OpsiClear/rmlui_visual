#include <rmlui_visual/contrast.hpp>

#ifdef _WIN32
#include <windows.h>
#endif

namespace rmlui_visual {

std::optional<ContrastColors> system_contrast_colors() {
#ifdef _WIN32
    HIGHCONTRASTW setting{};
    setting.cbSize = sizeof(setting);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(setting), &setting, 0) &&
        (setting.dwFlags & HCF_HIGHCONTRASTON)) {
        const auto rgb = [](int role) {
            const auto color = GetSysColor(role);
            return (std::uint32_t(GetRValue(color)) << 16) | (std::uint32_t(GetGValue(color)) << 8) | GetBValue(color);
        };
        return ContrastColors{rgb(COLOR_WINDOW), rgb(COLOR_WINDOWTEXT), rgb(COLOR_HIGHLIGHT),
            rgb(COLOR_HIGHLIGHTTEXT), rgb(COLOR_GRAYTEXT)};
    }
#endif
    return {};
}

}
