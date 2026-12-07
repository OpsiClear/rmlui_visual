#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Element.h>

#include <charconv>
#include <cstddef>
#include <optional>
#include <stdexcept>

namespace rmlui_visual {
namespace {

struct Token {
    const char* name;
    const char* value;
};

// The IDs an ID without a color shows instead, tried in order. A high-contrast type tries its own candidates first.
struct UnsetColor {
    const char* id;
    const char* shows[2];
    const char* high_contrast[2];
};

#include "design_tokens_table.inc"

template <std::size_t N>
void append_tokens(std::string& css, const Token (&tokens)[N]) {
    for (const auto& token : tokens) {
        css += "    ";
        css += token.name;
        css += ": ";
        css += token.value;
        css += ";\n";
    }
}

std::string color_variable(std::string_view id) {
    std::string name = "--vscode-";
    for (const char c : id) name += c == '.' ? '-' : c;
    return name;
}

template <std::size_t N>
void append_color_references(std::string& css, const Token (&tokens)[N]) {
    for (const auto& token : tokens)
        css += "    " + std::string(token.name) + ": var(" + color_variable(token.value) + ");\n";
}

// The first candidate with a color, directly or through its own candidates, or null when VS Code shows nothing.
const char* shown_color(std::string_view id, const ResolvedColors& colors, bool high_contrast) {
    const UnsetColor* unset = nullptr;
    for (const auto& candidate : unset_colors)
        if (id == candidate.id) unset = &candidate;
    if (!unset) return nullptr;
    const auto first_shown = [&](const char* const (&candidates)[2]) -> const char* {
        for (const char* shown : candidates)
            if (shown && (colors.count(std::string_view(shown)) || shown_color(shown, colors, high_contrast)))
                return shown;
        return nullptr;
    };
    const char* shown = high_contrast ? first_shown(unset->high_contrast) : nullptr;
    return shown ? shown : first_shown(unset->shows);
}

}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers) {
    const bool high_contrast = type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight;
    std::string css = "\nbody {\n";
    append_tokens(css, metric_tokens);
    if (layers) append_tokens(css, shadow_tokens);
    else
        for (const auto& token : shadow_tokens) css += "    " + std::string(token.name) + ": none;\n";
    for (const auto& id : vscode_color_registry().ids()) {
        const auto found = colors.find(id);
        std::string value = "#00000000";
        if (found != colors.end()) value = css_color(found->second);
        else if (const char* shown = shown_color(id, colors, high_contrast))
            value = "var(" + color_variable(shown) + ")";
        css += "    " + color_variable(id) + ": " + value + ";\n";
    }
    if (high_contrast) append_color_references(css, contrast_tokens);
    // VS Code's window controls: a 10 % white hover fill, 10 % black in light themes, and a red close button.
    const bool light = type == ColorThemeType::Light || type == ColorThemeType::HighContrastLight;
    const double shade = light ? 0 : 255;
    css += "    --window-control-hover: " + css_color({shade, shade, shade, 0.1}) + ";\n";
    css += "    --window-close-hover: " + css_color({232, 17, 35, 0.9}) + ";\n";
    css += "}\n";
    return css;
}

void refresh_design_metrics(Rml::Element& body) {
    for (const auto& token : metric_tokens) {
        const auto* property = body.GetLocalProperty(token.name);
        const auto original = property && !property->source ? std::optional<std::string>(property->ToString()) : std::nullopt;
        body.SetProperty(token.name, token.value);
        if (original) body.SetProperty(token.name, *original);
        else body.RemoveProperty(token.name);
    }
}

float design_metric(Rml::Element& element, std::string_view name) {
    const Token* token = nullptr;
    for (const auto& candidate : metric_tokens)
        if (name == candidate.name) token = &candidate;
    if (!token) throw std::invalid_argument("Unknown design token: " + std::string(name));
    const auto* property = element.GetProperty(std::string(name));
    const auto text = property ? property->ToString() : std::string(token->value);
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    if (begin != end && *begin == '+') ++begin;
    float value = 0;
    const auto parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || std::string_view(parsed.ptr, end - parsed.ptr) != "dp")
        throw std::invalid_argument("Design token is not a dp length: " + std::string(name));
    return value;
}

}
