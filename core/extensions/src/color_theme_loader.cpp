#include <rmlui_visual/color_theme_loader.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>

namespace rmlui_visual {
namespace {

constexpr int max_include_depth = 16;
constexpr int max_json_depth = 32;
constexpr std::size_t max_theme_bytes = 4 * 1024 * 1024;

size_t skip_trivia(const std::string& text, size_t i) {
    while (i < text.size()) {
        if (std::isspace(static_cast<unsigned char>(text[i]))) ++i;
        else if (text.compare(i, 2, "//") == 0) {
            while (i < text.size() && text[i] != '\n') ++i;
        } else if (text.compare(i, 2, "/*") == 0) {
            const auto end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 2;
        } else break;
    }
    return i;
}

// The pinned nlohmann_json has no trailing-comma option, so commas that directly precede a closing bracket are removed
// outside strings and comments.
std::string strip_trailing_commas(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '"') {
            size_t j = i + 1;
            while (j < text.size() && text[j] != '"') j += text[j] == '\\' ? 2 : 1;
            j = std::min(j, text.size() - 1);
            out.append(text, i, j - i + 1);
            i = j;
        } else if (c == '/' && i + 1 < text.size() && (text[i + 1] == '/' || text[i + 1] == '*')) {
            const size_t end = text[i + 1] == '/' ? text.find('\n', i) : text.find("*/", i + 2);
            const size_t stop = end == std::string::npos ? text.size() : end + (text[i + 1] == '/' ? 0 : 2);
            out.append(text, i, stop - i);
            i = stop - 1;
        } else if (c == ',') {
            const size_t next = skip_trivia(text, i + 1);
            if (next < text.size() && (text[next] == '}' || text[next] == ']')) continue;
            out += c;
        } else out += c;
    }
    return out;
}

bool read_json(const std::filesystem::path& file, nlohmann::json& out, std::string& error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        error = "Cannot read the file: " + file.generic_u8string() + ".";
        return false;
    }
    std::string text(max_theme_bytes + 1, '\0');
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    const auto read_count = static_cast<std::size_t>(in.gcount());
    if (in.bad()) {
        error = "Cannot read the file: " + file.generic_u8string() + ".";
        return false;
    }
    if (read_count > max_theme_bytes) {
        error = "Theme file exceeds size limit: " + file.generic_u8string() + ".";
        return false;
    }
    text.resize(read_count);
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    const nlohmann::json::parser_callback_t depth_guard = [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
        if (depth > max_json_depth) throw std::runtime_error("Theme JSON nesting is too deep");
        return true;
    };
    try {
        out = nlohmann::json::parse(strip_trailing_commas(text), depth_guard, true, true);
    } catch (const std::exception& e) {
        error = "Cannot parse " + file.generic_u8string() + ": " + e.what() + ".";
        return false;
    }
    return true;
}

bool load_into(const std::filesystem::path& file, int depth, std::set<std::filesystem::path>& chain, ColorTheme& theme,
    std::vector<std::string>& diagnostics, std::string& error) {
    if (depth > max_include_depth) {
        error = "Theme includes are nested more than 16 levels deep at " + file.generic_u8string() + ".";
        return false;
    }
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(file, ec);
    if (ec) canonical = file;
    if (!chain.insert(canonical).second) {
        error = "Theme includes form a cycle at " + file.generic_u8string() + ".";
        return false;
    }
    nlohmann::json json;
    if (!read_json(file, json, error)) return false;
    if (!json.is_object()) {
        error = "The theme file is not a JSON object: " + file.generic_u8string() + ".";
        return false;
    }
    if (const auto include = json.find("include"); include != json.end() && include->is_string()) {
        const auto path = file.parent_path() / std::filesystem::u8path(include->get<std::string>());
        if (!std::filesystem::exists(path, ec)) {
            error = "The included theme file does not exist: " + path.generic_u8string() + ".";
            return false;
        }
        if (!load_into(path, depth + 1, chain, theme, diagnostics, error)) return false;
    }
    chain.erase(canonical);
    const auto colors = json.find("colors");
    if (colors == json.end() || !colors->is_object()) return true;
    for (const auto& [id, value] : colors->items()) {
        if (!value.is_string()) continue;
        const auto text = value.get<std::string>();
        if (text == "default") {
            theme.colors.erase(id);
            continue;
        }
        auto color = parse_theme_color(text);
        if (!color) {
            diagnostics.push_back("Invalid color for " + id + ": " + text + ".");
            color = ThemeColor{255, 0, 0, 1};
        }
        theme.colors[id] = *color;
    }
    return true;
}

}

ColorThemeLoad load_color_theme(const std::filesystem::path& file, ColorThemeType type, std::string label) {
    ColorThemeLoad load;
    ColorTheme theme;
    theme.label = std::move(label);
    theme.type = type;
    std::set<std::filesystem::path> chain;
    if (load_into(file, 0, chain, theme, load.diagnostics, load.error)) load.theme = std::move(theme);
    return load;
}

ThemeExtension read_theme_extension(const std::filesystem::path& folder) {
    ThemeExtension result;
    nlohmann::json json;
    if (!read_json(folder / "package.json", json, result.error)) return result;
    if (!json.is_object()) {
        result.error = "The package.json file is not a JSON object.";
        return result;
    }
    const auto contributes = json.find("contributes");
    if (contributes == json.end() || !contributes->is_object()) return result;
    const auto themes = contributes->find("themes");
    if (themes == contributes->end() || !themes->is_array()) return result;
    std::error_code ec;
    const auto base = std::filesystem::absolute(folder, ec);
    for (const auto& item : *themes) {
        if (!item.is_object()) continue;
        const auto string_of = [&](const char* key) {
            const auto found = item.find(key);
            return found != item.end() && found->is_string() ? found->get<std::string>() : std::string();
        };
        const auto path = string_of("path");
        if (path.empty()) continue;
        ThemeContribution theme;
        theme.id = string_of("id");
        theme.label = string_of("label");
        const auto ui = string_of("uiTheme");
        theme.type = ui == "vs" ? ColorThemeType::Light : ui == "hc-black" ? ColorThemeType::HighContrastDark
            : ui == "hc-light" ? ColorThemeType::HighContrastLight : ColorThemeType::Dark;
        theme.file = (base / std::filesystem::u8path(path)).lexically_normal();
        result.themes.push_back(std::move(theme));
    }
    return result;
}

}
