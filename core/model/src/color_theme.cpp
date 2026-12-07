#include <rmlui_visual/color_theme.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace rmlui_visual {

struct ColorValueNode {
    std::vector<ColorValue> values;
    std::string id;
    double factor = 0;
    double transparency = 0;
};

namespace {

// The arithmetic below ports VS Code's color.ts and colorUtils.ts at 1.148.0, including its quantization: RGBA
// channels truncate to integers, alpha and HSL components round to three decimals.
double round_float(double number, int decimals) {
    double scale = std::pow(10.0, decimals);
    return std::round(number * scale) / scale;
}

// Math.min and Math.max propagate NaN, and the constructors below truncate it to 0, so the clamps must too.
double clamp(double value, double low, double high) {
    return std::isnan(value) ? value : std::max(std::min(high, value), low);
}

double to_int(double value) { return std::isnan(value) ? 0 : std::trunc(value); }

double alpha(double value) { return std::isnan(value) ? 0 : round_float(clamp(value, 0, 1), 3); }

struct Rgba {
    double r = 0, g = 0, b = 0, a = 1;
    Rgba() = default;
    Rgba(double r_, double g_, double b_, double a_ = 1)
        : r(to_int(clamp(r_, 0, 255))), g(to_int(clamp(g_, 0, 255))), b(to_int(clamp(b_, 0, 255))),
          a(alpha(a_)) {}
};

struct Hsla {
    double h, s, l, a;
    Hsla(double h_, double s_, double l_, double a_)
        : h(to_int(clamp(h_, 0, 360))), s(round_float(clamp(s_, 0, 1), 3)), l(round_float(clamp(l_, 0, 1), 3)),
          a(alpha(a_)) {}
};

Hsla hsla_from_rgba(const Rgba& rgba) {
    double r = rgba.r / 255, g = rgba.g / 255, b = rgba.b / 255;
    double max = std::max({r, g, b}), min = std::min({r, g, b});
    double h = 0, s = 0, l = (min + max) / 2, chroma = max - min;
    if (chroma > 0) {
        s = std::min(l <= 0.5 ? chroma / (2 * l) : chroma / (2 - 2 * l), 1.0);
        if (max == r) h = (g - b) / chroma + (g < b ? 6 : 0);
        else if (max == g) h = (b - r) / chroma + 2;
        else h = (r - g) / chroma + 4;
        h = std::round(h * 60);
    }
    return Hsla(h, s, l, rgba.a);
}

double hue_to_channel(double p, double q, double t) {
    if (t < 0) t += 1;
    if (t > 1) t -= 1;
    if (t < 1.0 / 6) return p + (q - p) * 6 * t;
    if (t < 1.0 / 2) return q;
    if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}

Rgba rgba_from_hsla(const Hsla& hsla) {
    double h = hsla.h / 360, s = hsla.s, l = hsla.l, r, g, b;
    if (s == 0) {
        r = g = b = l;
    } else {
        double q = l < 0.5 ? l * (1 + s) : l + s - l * s;
        double p = 2 * l - q;
        r = hue_to_channel(p, q, h + 1.0 / 3);
        g = hue_to_channel(p, q, h);
        b = hue_to_channel(p, q, h - 1.0 / 3);
    }
    return Rgba(std::round(r * 255), std::round(g * 255), std::round(b * 255), hsla.a);
}

// VS Code keeps the HSLA a color was built from, so chained lighten and darken do not re-derive it from RGB.
struct Color {
    Rgba rgba;
    std::optional<Hsla> stored_hsla;

    Color() = default;
    explicit Color(const Rgba& value) : rgba(value) {}
    explicit Color(const Hsla& value) : rgba(rgba_from_hsla(value)), stored_hsla(value) {}

    Hsla hsla() const { return stored_hsla ? *stored_hsla : hsla_from_rgba(rgba); }

    double luminance() const {
        auto component = [](double value) {
            double c = value / 255;
            return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        };
        return round_float(0.2126 * component(rgba.r) + 0.7152 * component(rgba.g) + 0.0722 * component(rgba.b), 4);
    }
    bool lighter_than(const Color& other) const { return luminance() > other.luminance(); }
    bool darker_than(const Color& other) const { return luminance() < other.luminance(); }
    bool is_opaque() const { return rgba.a == 1; }

    Color lighten(double factor) const {
        auto value = hsla();
        return Color(Hsla(value.h, value.s, value.l + value.l * factor, value.a));
    }
    Color darken(double factor) const {
        auto value = hsla();
        return Color(Hsla(value.h, value.s, value.l - value.l * factor, value.a));
    }
    Color transparent(double factor) const { return Color(Rgba(rgba.r, rgba.g, rgba.b, rgba.a * factor)); }
    Color mix(const Color& other, double factor) const {
        double t = std::min(std::max(factor, 0.0), 1.0);
        return Color(Rgba(rgba.r + (other.rgba.r - rgba.r) * t, rgba.g + (other.rgba.g - rgba.g) * t,
            rgba.b + (other.rgba.b - rgba.b) * t, rgba.a + (other.rgba.a - rgba.a) * t));
    }
    Color make_opaque(const Color& background) const {
        if (is_opaque() || background.rgba.a != 1) return *this;
        return Color(Rgba(background.rgba.r - rgba.a * (background.rgba.r - rgba.r),
            background.rgba.g - rgba.a * (background.rgba.g - rgba.g),
            background.rgba.b - rgba.a * (background.rgba.b - rgba.b), 1));
    }
};

Color lighter_color(const Color& of, const Color& relative, double factor) {
    if (of.lighter_than(relative)) return of;
    if (!factor) factor = 0.5;
    double lum1 = of.luminance(), lum2 = relative.luminance();
    return of.lighten(factor * (lum2 - lum1) / lum2);
}

Color darker_color(const Color& of, const Color& relative, double factor) {
    if (of.darker_than(relative)) return of;
    if (!factor) factor = 0.5;
    double lum1 = of.luminance(), lum2 = relative.luminance();
    return of.darken(factor * (lum1 - lum2) / lum1);
}

Color to_color(const ThemeColor& value) { return Color(Rgba(value.r, value.g, value.b, value.a)); }
ThemeColor to_theme_color(const Color& value) { return {value.rgba.r, value.rgba.g, value.rgba.b, value.rgba.a}; }

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

ColorValue make(ColorValue::Kind kind, std::shared_ptr<ColorValueNode> node) {
    ColorValue value;
    value.kind = kind;
    value.node = std::move(node);
    return value;
}

ColorValue unary(ColorValue::Kind kind, ColorValue value, double factor) {
    auto node = std::make_shared<ColorValueNode>();
    node->values.push_back(std::move(value));
    node->factor = factor;
    return make(kind, std::move(node));
}

const ColorValue& operand(const ColorValue& value, size_t index) { return value.node->values[index]; }

bool valid_color_value(const ColorValue& value) {
    using Kind = ColorValue::Kind;
    std::size_t count = 0;
    switch (value.kind) {
    case Kind::None:
    case Kind::Literal:
    case Kind::Reference: return true;
    case Kind::Darken:
    case Kind::Lighten:
    case Kind::Transparent:
    case Kind::Opacity: count = 1; break;
    case Kind::Opaque:
    case Kind::LessProminent:
    case Kind::IfDefinedThenElse:
    case Kind::Mix: count = 2; break;
    case Kind::OneOf: break;
    default: return false;
    }
    if (!value.node || (value.kind != Kind::OneOf && value.node->values.size() != count)) return false;
    return std::all_of(value.node->values.begin(), value.node->values.end(), valid_color_value);
}

int to_byte(double value) {
    return std::isnan(value) ? 0 : static_cast<int>(std::round(std::clamp(value, 0.0, 255.0)));
}

class Resolver {
    const ColorRegistry& registry_;
    const ColorTheme& theme_;
    const ColorCustomizations& customizations_;
    std::map<std::string, std::optional<Color>, std::less<>> memo_;
    std::set<std::string, std::less<>> active_;
    std::vector<std::string> path_;
    std::set<std::string, std::less<>> cyclic_;

    bool defines(std::string_view id) const {
        if (auto found = customizations_.find(id); found != customizations_.end()) return found->second.has_value();
        return theme_.colors.count(id) > 0;
    }

    std::optional<Color> evaluate(const ColorValue& value) {
        using Kind = ColorValue::Kind;
        switch (value.kind) {
        case Kind::None: return std::nullopt;
        case Kind::Literal: return to_color(value.color);
        case Kind::Reference: return color(value.id);
        case Kind::Darken: {
            auto from = evaluate(operand(value, 0));
            return from ? std::optional<Color>(from->darken(value.node->factor)) : std::nullopt;
        }
        case Kind::Lighten: {
            auto from = evaluate(operand(value, 0));
            return from ? std::optional<Color>(from->lighten(value.node->factor)) : std::nullopt;
        }
        case Kind::Transparent: {
            auto from = evaluate(operand(value, 0));
            return from ? std::optional<Color>(from->transparent(value.node->factor)) : std::nullopt;
        }
        case Kind::Opacity: {
            auto from = evaluate(operand(value, 0));
            if (!from) return std::nullopt;
            return Color(Rgba(from->rgba.r, from->rgba.g, from->rgba.b, value.node->factor));
        }
        case Kind::Mix: {
            auto primary = evaluate(operand(value, 0)).value_or(Color(Rgba(0, 0, 0, 0)));
            auto other = evaluate(operand(value, 1)).value_or(Color(Rgba(0, 0, 0, 0)));
            return primary.mix(other, value.node->factor);
        }
        case Kind::Opaque: {
            auto from = evaluate(operand(value, 0));
            auto background = evaluate(operand(value, 1));
            if (!background || !from) return from;
            return from->make_opaque(*background);
        }
        case Kind::OneOf:
            for (const auto& candidate : value.node->values)
                if (auto found = evaluate(candidate)) return found;
            return std::nullopt;
        case Kind::IfDefinedThenElse:
            return evaluate(operand(value, defines(value.node->id) ? 0 : 1));
        case Kind::LessProminent: {
            auto from = evaluate(operand(value, 0));
            if (!from) return std::nullopt;
            auto background = evaluate(operand(value, 1));
            double factor = value.node->factor, transparency = value.node->transparency;
            if (!background) return from->transparent(factor * transparency);
            return from->darker_than(*background)
                ? lighter_color(*from, *background, factor).transparent(transparency)
                : darker_color(*from, *background, factor).transparent(transparency);
        }
        }
        return std::nullopt;
    }

public:
    Resolver(const ColorRegistry& registry, const ColorTheme& theme, const ColorCustomizations& customizations)
        : registry_(registry), theme_(theme), customizations_(customizations) {}

    std::optional<Color> color(std::string_view id) {
        auto custom = customizations_.find(id);
        if (custom != customizations_.end() && custom->second) return to_color(*custom->second);
        if (custom == customizations_.end())
            if (auto found = theme_.colors.find(id); found != theme_.colors.end()) return to_color(found->second);
        if (auto found = memo_.find(id); found != memo_.end()) return found->second;
        const auto* defaults = registry_.find(id);
        if (!defaults) return std::nullopt;
        if (active_.count(id)) {
            const auto first = std::find(path_.begin(), path_.end(), id);
            cyclic_.insert(first, path_.end());
            return std::nullopt;
        }
        const ColorValue* chosen = &defaults->dark;
        switch (theme_.type) {
        case ColorThemeType::Dark: break;
        case ColorThemeType::Light: chosen = &defaults->light; break;
        case ColorThemeType::HighContrastDark: chosen = &defaults->high_contrast_dark; break;
        case ColorThemeType::HighContrastLight: chosen = &defaults->high_contrast_light; break;
        }
        active_.emplace(id);
        path_.emplace_back(id);
        auto result = evaluate(*chosen);
        path_.pop_back();
        active_.erase(std::string(id));
        if (cyclic_.count(id)) result.reset();
        memo_[std::string(id)] = result;
        return result;
    }
};

}

bool ThemeColor::operator==(const ThemeColor& other) const {
    return to_byte(r) == to_byte(other.r) && to_byte(g) == to_byte(other.g) && to_byte(b) == to_byte(other.b) &&
        to_byte(a * 255) == to_byte(other.a * 255);
}

bool ThemeColor::operator!=(const ThemeColor& other) const { return !(*this == other); }

std::optional<ThemeColor> parse_theme_color(std::string_view text) {
    if (text.empty() || text[0] != '#') return std::nullopt;
    auto digits = text.substr(1);
    if (digits.size() != 3 && digits.size() != 4 && digits.size() != 6 && digits.size() != 8) return std::nullopt;
    int values[8];
    for (size_t i = 0; i < digits.size(); ++i)
        if ((values[i] = hex_digit(digits[i])) < 0) return std::nullopt;
    double channels[4] = {0, 0, 0, 255};
    if (digits.size() <= 4) {
        for (size_t i = 0; i < digits.size(); ++i) channels[i] = 16 * values[i] + values[i];
    } else {
        for (size_t i = 0; i < digits.size() / 2; ++i) channels[i] = 16 * values[2 * i] + values[2 * i + 1];
    }
    return to_theme_color(Color(Rgba(channels[0], channels[1], channels[2], channels[3] / 255)));
}

std::string css_color(const ThemeColor& color) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string text = "#";
    for (double channel : {color.r, color.g, color.b, color.a * 255}) {
        int value = to_byte(channel);
        text += digits[value >> 4];
        text += digits[value & 15];
    }
    return text;
}

ColorValue no_color() { return {}; }

ColorValue literal(ThemeColor color) {
    ColorValue value;
    value.kind = ColorValue::Kind::Literal;
    value.color = color;
    return value;
}

ColorValue reference(std::string id) {
    ColorValue value;
    value.kind = ColorValue::Kind::Reference;
    value.id = std::move(id);
    return value;
}

ColorValue darken(ColorValue value, double factor) { return unary(ColorValue::Kind::Darken, std::move(value), factor); }

ColorValue lighten(ColorValue value, double factor) {
    return unary(ColorValue::Kind::Lighten, std::move(value), factor);
}

ColorValue transparent(ColorValue value, double factor) {
    return unary(ColorValue::Kind::Transparent, std::move(value), factor);
}

ColorValue opacity(ColorValue value, double opacity) {
    return unary(ColorValue::Kind::Opacity, std::move(value), opacity);
}

ColorValue opaque(ColorValue value, ColorValue background) {
    auto node = std::make_shared<ColorValueNode>();
    node->values.push_back(std::move(value));
    node->values.push_back(std::move(background));
    return make(ColorValue::Kind::Opaque, std::move(node));
}

ColorValue one_of(std::vector<ColorValue> values) {
    auto node = std::make_shared<ColorValueNode>();
    node->values = std::move(values);
    return make(ColorValue::Kind::OneOf, std::move(node));
}

ColorValue less_prominent(ColorValue value, ColorValue background, double factor, double transparency) {
    auto node = std::make_shared<ColorValueNode>();
    node->values.push_back(std::move(value));
    node->values.push_back(std::move(background));
    node->factor = factor;
    node->transparency = transparency;
    return make(ColorValue::Kind::LessProminent, std::move(node));
}

ColorValue if_defined_then_else(std::string id, ColorValue then, ColorValue otherwise) {
    auto node = std::make_shared<ColorValueNode>();
    node->id = std::move(id);
    node->values.push_back(std::move(then));
    node->values.push_back(std::move(otherwise));
    return make(ColorValue::Kind::IfDefinedThenElse, std::move(node));
}

ColorValue mix(ColorValue color, ColorValue with, double ratio) {
    auto node = std::make_shared<ColorValueNode>();
    node->values.push_back(std::move(color));
    node->values.push_back(std::move(with));
    node->factor = ratio;
    return make(ColorValue::Kind::Mix, std::move(node));
}

void ColorRegistry::add(std::string id, ColorDefaults defaults) {
    if (id.empty()) throw std::invalid_argument("Empty color ID");
    if (defaults_.count(id)) throw std::invalid_argument("Duplicate color ID: " + id);
    if (!valid_color_value(defaults.dark) || !valid_color_value(defaults.light) ||
        !valid_color_value(defaults.high_contrast_dark) || !valid_color_value(defaults.high_contrast_light))
        throw std::invalid_argument("Invalid color default: " + id);
    order_.push_back(id);
    defaults_.emplace(std::move(id), std::move(defaults));
}

bool ColorRegistry::contains(std::string_view id) const { return defaults_.count(id) > 0; }

std::vector<std::string> ColorRegistry::ids() const { return order_; }

const ColorDefaults* ColorRegistry::find(std::string_view id) const {
    auto found = defaults_.find(id);
    return found == defaults_.end() ? nullptr : &found->second;
}

ResolvedColors resolve_colors(const ColorRegistry& registry, const ColorTheme& theme,
    const ColorCustomizations& customizations) {
    Resolver resolver(registry, theme, customizations);
    std::set<std::string, std::less<>> ids;
    for (const auto& id : registry.ids()) ids.insert(id);
    for (const auto& entry : theme.colors) ids.insert(entry.first);
    for (const auto& entry : customizations) ids.insert(entry.first);
    ResolvedColors result;
    for (const auto& id : ids)
        if (auto found = resolver.color(id)) result.emplace(id, to_theme_color(*found));
    return result;
}

}
