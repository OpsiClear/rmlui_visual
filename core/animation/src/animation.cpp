#include <rmlui_visual/animation.hpp>

#include <cmath>
#include <limits>
#include <type_traits>
#include <variant>

namespace rmlui_visual {
namespace {

// An unsigned 128-bit number, so a time times a numerator never overflows.
struct Wide {
    std::uint64_t high = 0, low = 0;
};

Wide multiply(std::uint64_t a, std::uint64_t b) {
    const std::uint64_t a_low = a & 0xffffffffu, a_high = a >> 32, b_low = b & 0xffffffffu, b_high = b >> 32;
    const auto low_low = a_low * b_low, high_low = a_high * b_low, low_high = a_low * b_high;
    const auto middle = (low_low >> 32) + (high_low & 0xffffffffu) + (low_high & 0xffffffffu);
    return {a_high * b_high + (high_low >> 32) + (low_high >> 32) + (middle >> 32),
            (middle << 32) | (low_low & 0xffffffffu)};
}

// Long division, one bit at a time: the remainder stays below the divisor, so it fits 64 bits with one carry.
Wide divide(Wide dividend, std::uint64_t divisor, std::uint64_t& remainder) {
    Wide quotient;
    remainder = 0;
    for (int bit = 127; bit >= 0; --bit) {
        const auto next = bit >= 64 ? (dividend.high >> (bit - 64)) & 1 : (dividend.low >> bit) & 1;
        const bool carry = remainder >> 63;
        remainder = (remainder << 1) | next;
        if (!carry && remainder < divisor) continue;
        remainder -= divisor;
        if (bit >= 64)
            quotient.high |= std::uint64_t(1) << (bit - 64);
        else
            quotient.low |= std::uint64_t(1) << bit;
    }
    return quotient;
}

double to_double(Wide value) {
    return double(value.high) * 18446744073709551616.0 + double(value.low);
}

// |time| * numerator / (flicks_per_second * denominator) in exact integers: the frames are
// whole + (rest + partial / denominator) / flicks_per_second, counted away from zero.
struct FramePosition {
    bool negative = false;
    Wide whole;
    std::uint64_t rest = 0, partial = 0;
};

// The rate's parts must be positive.
FramePosition frame_position(Time time, FrameRate rate) {
    FramePosition position;
    position.negative = time.flicks < 0;
    const auto flicks = std::uint64_t(time.flicks);
    const auto magnitude = position.negative ? std::uint64_t(0) - flicks : flicks;
    const auto scaled = divide(multiply(magnitude, std::uint64_t(rate.numerator)), std::uint64_t(rate.denominator),
            position.partial);
    position.whole = divide(scaled, std::uint64_t(flicks_per_second), position.rest);
    return position;
}

struct VectorAxis {
    const char* name;
    double Vec3::*axis;
};

constexpr VectorAxis vector_axes[] = {{"x", &Vec3::x}, {"y", &Vec3::y}, {"z", &Vec3::z}};

struct TransformPart {
    const char* name;
    Vec3 Transform::*part;
};

constexpr TransformPart transform_parts[] = {{"translation", &Transform::translation},
        {"rotation_degrees", &Transform::rotation_degrees}, {"scale", &Transform::scale}};

struct ColorChannel {
    const char* name;
    double DocumentColor::*channel;
};

constexpr ColorChannel color_channels[] = {{"r", &DocumentColor::r}, {"g", &DocumentColor::g},
        {"b", &DocumentColor::b}, {"a", &DocumentColor::a}};

// Const when the value is, so reading and writing share one table.
template <typename Value>
using Number = std::conditional_t<std::is_const_v<Value>, const double, double>;

template <typename Vector>
Number<Vector>* vector_axis(Vector& vector, std::string_view component) {
    for (const auto& axis : vector_axes)
        if (component == axis.name) return &(vector.*axis.axis);
    return nullptr;
}

// The number an address names inside the value, or null when it names none. Every address is exact: no case
// folding, no spaces, and a transform's part and axis are joined by one dot.
template <typename Value>
Number<Value>* component_field(Value& value, std::string_view component) {
    if (auto* number = std::get_if<double>(&value)) return component.empty() ? number : nullptr;
    if (auto* vector = std::get_if<Vec3>(&value)) return vector_axis(*vector, component);
    if (auto* transform = std::get_if<Transform>(&value)) {
        const auto dot = component.find('.');
        if (dot == std::string_view::npos) return nullptr;
        for (const auto& part : transform_parts)
            if (component.substr(0, dot) == part.name)
                return vector_axis((*transform).*part.part, component.substr(dot + 1));
        return nullptr;
    }
    if (auto* color = std::get_if<DocumentColor>(&value))
        for (const auto& channel : color_channels)
            if (component == channel.name) return &((*color).*channel.channel);
    return nullptr;
}

}

bool exact(FrameRate rate) {
    if (rate.numerator <= 0 || rate.denominator <= 0) return false;
    if (rate.denominator > std::numeric_limits<std::int64_t>::max() / flicks_per_second) return false;
    return flicks_per_second * rate.denominator % rate.numerator == 0;
}

std::optional<Time> frame_time(std::int64_t frame, FrameRate rate) {
    if (!exact(rate)) return {};
    const auto per_frame = flicks_per_second * rate.denominator / rate.numerator;
    // Refused before multiplying, so the product stays within time_limit and never overflows.
    const auto last = time_limit / per_frame;
    if (frame > last || frame < -last) return {};
    return Time{frame * per_frame};
}

double frame_at(Time time, FrameRate rate) {
    if (rate.numerator <= 0 || rate.denominator <= 0) return std::numeric_limits<double>::quiet_NaN();
    // Split into a whole part and a remainder in integers, so a time on a frame gives that frame exactly.
    const auto [negative, whole, rest, partial] = frame_position(time, rate);
    const auto fraction = (double(rest) + double(partial) / double(rate.denominator)) / double(flicks_per_second);
    const auto base = to_double(whole);
    const bool between = rest != 0 || partial != 0;
    // The whole part and the next frame are doubles exactly up to 2^53, so the result can be kept on the right side.
    const bool representable = whole.high == 0 && whole.low < (std::uint64_t(1) << 53);
    if (!negative) {
        auto value = base + fraction;
        if (representable && value >= base + 1) value = std::nextafter(base + 1, 0.0);
        return value;
    }
    auto value = -(base + fraction);
    if (between && representable && value >= -base)
        value = std::nextafter(-base, -std::numeric_limits<double>::infinity());
    return value;
}

std::optional<std::int64_t> frame_floor(Time time, FrameRate rate) {
    if (rate.numerator <= 0 || rate.denominator <= 0) return {};
    const auto position = frame_position(time, rate);
    constexpr auto largest = std::uint64_t(std::numeric_limits<std::int64_t>::max());
    if (position.whole.high != 0) return {};
    const auto whole = position.whole.low;
    if (!position.negative) {
        if (whole > largest) return {};
        return std::int64_t(whole);
    }
    // Before zero a time inside a frame lies one frame further out than the whole part.
    const bool between = position.rest != 0 || position.partial != 0;
    if (whole > largest + (between ? 0 : 1)) return {};
    const auto frames = whole + (between ? 1 : 0);
    return frames > largest ? std::numeric_limits<std::int64_t>::min() : -std::int64_t(frames);
}

std::vector<std::string> components(const DocumentValue& value) {
    if (std::holds_alternative<double>(value)) return {""};
    if (std::holds_alternative<Vec3>(value)) return {"x", "y", "z"};
    if (std::holds_alternative<Transform>(value)) {
        std::vector<std::string> names;
        for (const auto& part : transform_parts)
            for (const auto& axis : vector_axes) names.push_back(std::string(part.name) + "." + axis.name);
        return names;
    }
    if (std::holds_alternative<DocumentColor>(value)) return {"r", "g", "b", "a"};
    return {};
}

std::optional<double> component_value(const DocumentValue& value, std::string_view component) {
    if (const auto* field = component_field(value, component)) return *field;
    return {};
}

bool set_component(DocumentValue& value, std::string_view component, double number) {
    auto* field = component_field(value, component);
    if (!field) return false;
    *field = number;
    return true;
}

}
