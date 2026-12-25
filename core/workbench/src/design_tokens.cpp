#include <rmlui_visual/design_scale.hpp>
#include <rmlui_visual/design_tokens.hpp>

#include "color_luminance.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ScrollTypes.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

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
#include "contrast_roles_table.inc"

template <class T, std::size_t N>
void append_tokens(std::string& css, const T (&tokens)[N]) {
    for (const auto& token : tokens) {
        css += "    ";
        css += token.name;
        css += ": ";
        css += token.value;
        css += ";\n";
    }
}

void append_metrics(std::string& css, const WorkbenchAppearance& appearance) {
    if (!std::isfinite(appearance.text_size) || appearance.text_size <= 0)
        throw std::invalid_argument("Invalid workbench text size");
    if (!appearance.compact && appearance.text_size == 1) return append_tokens(css, metric_tokens);
    for (const auto& token : metric_tokens) {
        css += "    ";
        css += token.name;
        css += ": ";
        if (token.dp > 0) {
            const double value = design::resolve_length(token.name, token.dp, appearance.compact, appearance.text_size);
            char buffer[48];
            const auto number = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, 1);
            if (number.ec != std::errc{} || !std::isfinite(value))
                throw std::invalid_argument("Invalid workbench text size");
            css.append(buffer, number.ptr);
            css += "dp";
        } else css += token.value;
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

// Keep the registered colors intact. Only the control that needs a readable edge or label falls back,
// after compositing the theme's translucent fills as in the web color resolver.
void append_view_colors(std::string& css, const ResolvedColors& colors, bool high_contrast) {
    const auto color = [&](std::string_view id) {
        auto it = colors.find(id);
        if (it == colors.end())
            if (const char* shown = shown_color(id, colors, high_contrast)) it = colors.find(shown);
        return it == colors.end() ? ThemeColor{0, 0, 0, 0} : it->second;
    };
    // Exact, unlike the registry's arithmetic: truncated channels misjudge a color at the limit.
    const auto blend = [](const ThemeColor& from, const ThemeColor& to, double share) {
        const auto channel = [share](double x, double y) { return x + share * (y - x); };
        return ThemeColor{channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), 1};
    };
    const auto over = [&](const ThemeColor& ink, const ThemeColor& paper) { return blend(paper, ink, ink.a); };
    const auto contrast = [](const ThemeColor& left, const ThemeColor& right) {
        const double a = relative_luminance(left) + 0.05, b = relative_luminance(right) + 0.05;
        return std::max(a, b) / std::min(a, b);
    };
    // The rail is visible through the button in every state. Round the two contributions
    // before painting the ring so RmlUi doesn't truncate the premultiplied border ink.
    const auto rail = color("activityBar.background");
    const auto focus = color("focusBorder");
    css += "    --workbench-activity-focus: ";
    if (rail.a == 1 && focus.a > 0 && focus.a < 1) {
        const double alpha = std::round(focus.a * 255) / 255;
        const auto channel = [alpha](double ink, double base) {
            return std::round(ink * alpha) + std::round(base * (1 - alpha));
        };
        css += css_color({channel(focus.r, rail.r), channel(focus.g, rail.g), channel(focus.b, rail.b), 1});
    } else css += "var(--vscode-focusBorder)";
    css += ";\n";
    const auto editor = color("editor.background");
    const auto declare = [&](const char* name, const std::string& value) {
        css += "    --workbench-contrast-" + std::string(name) + ": " + value + ";\n";
    };
    const auto variable = [](std::string_view id) { return "var(" + color_variable(id) + ")"; };
    // Match the web resolver: tint a flat surface before rasterizing selection text and outlines.
    const auto selection_fill = [&](const char* name, const char* id, const ThemeColor& surface) {
        const auto ink = color(id);
        declare(name, surface.a == 1 ? css_color(blend(surface, ink, std::round(ink.a * 255) / 255)) : variable(id));
    };
    for (const auto& spec : selection_fill_specs)
        selection_fill(spec.name, spec.id, color(spec.surface));
    const auto extreme = [&](const ThemeColor& paper) {
        constexpr ThemeColor white{255, 255, 255, 1}, black{0, 0, 0, 1};
        return contrast(white, paper) > contrast(black, paper) ? white : black;
    };
    // The color itself, or the nearest one toward black or white that is legible.
    const auto legible = [&](const char* id, const ThemeColor& paper, double minimum) {
        const auto own = over(color(id), paper);
        if (contrast(own, paper) >= minimum) return variable(id);
        auto ink = own;
        for (int step = 1; contrast(ink, paper) < minimum; ++step) {
            ink = blend(own, extreme(paper), step / 20.);
            for (auto* channel : {&ink.r, &ink.g, &ink.b}) *channel = std::round(*channel);
        }
        return css_color(ink);
    };
    const auto painted = [&](const char* fill, const char* surface) {
        return over(color(fill), surface ? over(color(surface), editor) : editor);
    };
    const auto role = [&](const char* name, const char* id, const char* fill, double minimum,
            const char* fallback = nullptr, const char* surface = nullptr) {
        const auto paper = painted(fill, surface);
        const auto readable = [&](const char* candidate) {
            return contrast(over(color(candidate), paper), paper) >= minimum;
        };
        const char* selected = readable(id) ? id : !fallback ? nullptr : readable(fallback) ? fallback :
            readable("foreground") ? "foreground" : nullptr;
        declare(name, selected ? variable(selected) :
            fallback ? legible(id, paper, minimum) : css_color(extreme(paper)));
    };
    // Unlike role(), keeps the hue where it says something: a link, an error, the focus or a muted label.
    const auto tone = [&](const char* name, const char* id, const char* fill, double minimum,
            const char* surface = nullptr) {
        declare(name, legible(id, painted(fill, surface), minimum));
    };
    // Multi-surface contrast roles matching web colorResolver.ts (roleOn).
    const ThemeColor black{0, 0, 0, 1}, white{255, 255, 255, 1};
    const auto paper_of = [&](const ContrastPaperStack& stack) {
        auto paper = over(editor, black);
        for (std::size_t i = stack.count; i-- > 0;) paper = over(color(stack.layers[i]), paper);
        return paper;
    };
    const auto role_on = [&](const ContrastRoleOnSpec& spec) -> std::string {
        std::vector<ThemeColor> surfaces;
        surfaces.reserve(spec.paper_count);
        for (std::size_t i = 0; i < spec.paper_count; ++i) surfaces.push_back(paper_of(spec.papers[i]));
        const auto clears = [&](ThemeColor ink) {
            return std::all_of(surfaces.begin(), surfaces.end(), [&](ThemeColor paper) {
                return contrast(over(ink, paper), paper) >= spec.minimum;
            });
        };
        std::string value;
        for (std::size_t i = 0; i < spec.candidate_count; ++i) {
            const char* id = spec.candidates[i];
            const auto ink = color(id);
            if (ink.a == 0) continue;
            if (clears(ink)) { value = variable(id); break; }
            if (spec.solid && ink.a < 1) {
                const ThemeColor opaque{ink.r, ink.g, ink.b, 1};
                if (clears(opaque)) { value = css_color(opaque); break; }
            }
        }
        if (value.empty()) {
            const auto worst = [&](ThemeColor candidate) {
                double lowest = 1e9;
                for (const auto& paper : surfaces) lowest = std::min(lowest, contrast(candidate, paper));
                return lowest;
            };
            value = worst(white) >= worst(black) ? "#ffffffff" : "#000000ff";
        }
        declare(spec.name, value);
        return value;
    };
    std::vector<std::pair<std::string_view, std::string>> resolved_roles;
    for (const auto& spec : contrast_role_specs)
        role(spec.name, spec.id, spec.fill, spec.minimum, spec.fallback, spec.surface);
    for (const auto& spec : contrast_role_on_specs)
        resolved_roles.emplace_back(spec.name, role_on(spec));
    for (const auto& spec : contrast_tone_specs)
        tone(spec.name, spec.id, spec.fill, spec.minimum, spec.surface);
    for (const auto& alias : contrast_role_alias_specs) {
        for (const auto& [name, value] : resolved_roles) {
            if (name == alias.target) {
                declare(alias.name, value);
                break;
            }
        }
    }
}

}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers) {
    return design_tokens_stylesheet(colors, type, layers, {});
}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers,
        const WorkbenchAppearance& appearance) {
    const bool high_contrast = type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight;
    std::string css = "\nbody {\n";
    append_metrics(css, appearance);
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
    append_view_colors(css, colors, high_contrast);
    if (high_contrast) append_color_references(css, contrast_tokens);
    // VS Code's window controls: a 10 % white hover fill, 10 % black in light themes, and a red close button.
    const bool light = type == ColorThemeType::Light || type == ColorThemeType::HighContrastLight;
    const double shade = light ? 0 : 255;
    css += "    --window-control-hover: " + css_color({shade, shade, shade, 0.1}) + ";\n";
    css += "    --window-close-hover: " + css_color({232, 17, 35, 0.9}) + ";\n";
    css += "}\n";
    if (appearance.reduced_motion) css += "body, body * { transition: none; animation: none; }\n";
    return css;
}

void set_reduced_motion(Rml::Context& context, bool reduced) {
    context.SetDefaultScrollBehavior(reduced ? Rml::ScrollBehavior::Instant : Rml::ScrollBehavior::Smooth, 1);
}

void refresh_design_metrics(Rml::Element& body) {
    for (const auto& token : metric_tokens) {
        const auto* property = body.GetLocalProperty(token.name);
        const auto original = property && !property->source ? std::optional<std::string>(property->ToString()) : std::nullopt;
        body.SetProperty(token.name, token.value);
        if (original) body.SetProperty(token.name, *original);
        else body.RemoveProperty(token.name);
    }
    // RmlUi computes these two before it looks for changed variables, so the outermost element of a view that takes one
    // from var() would keep it, with all that inherits it. A change of an inherited property reaches every element.
    for (const auto id : {Rml::PropertyId::FontSize, Rml::PropertyId::LineHeight}) {
        const auto& declared = body.GetLocalStyleProperties();
        if (const auto own = declared.find(id); own != declared.end()) {
            body.SetProperty(id, own->second);
        } else {
            body.SetProperty(id, Rml::Property(1.f, Rml::Unit::EM));
            body.RemoveProperty(id);
        }
    }
}

float design_metric(Rml::Element& element, std::string_view name) {
    const auto* token = std::find_if(std::begin(metric_tokens), std::end(metric_tokens),
        [name](const auto& candidate) { return name == candidate.name; });
    if (token == std::end(metric_tokens))
        throw std::invalid_argument("Unknown design token: " + std::string(name));
    // Only the element's resolved declaration can differ from the generated default.
    const auto* property = element.GetProperty(token->name);
    if (!property) {
        if (token->dp > 0) return static_cast<float>(token->dp);
        throw std::invalid_argument("Design token is not a dp length: " + std::string(name));
    }
    auto text = property->ToString();
    // Some C++17 standard libraries lack floating-point from_chars. Read 13.5dp as 135dp with one decimal place.
    const auto point = text.find('.');
    if (point != std::string::npos) text.erase(point, 1);
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    if (begin != end && *begin == '+') ++begin;
    std::int64_t digits = 0;
    const auto parsed = std::from_chars(begin, end, digits);
    if (parsed.ec != std::errc{} || std::string_view(parsed.ptr, end - parsed.ptr) != "dp")
        throw std::invalid_argument("Design token is not a dp length: " + std::string(name));
    const auto places = point == std::string::npos ? 0 : parsed.ptr - text.data() - static_cast<std::ptrdiff_t>(point);
    return static_cast<float>(digits / std::pow(10., places));
}

}
