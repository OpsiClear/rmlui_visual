#include <rmlui_visual/animation.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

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

// An unsigned 192-bit number, low limb first, for a 53-bit frame times the flicks of a second times a denominator.
using Long = std::array<std::uint64_t, 3>;

Long multiply(Wide a, std::uint64_t b) {
    const auto low = multiply(a.low, b), high = multiply(a.high, b);
    const auto middle = low.high + high.low;
    // The caller's operands keep the product within 192 bits.
    return {low.low, middle, high.high + (middle < low.high ? 1 : 0)};
}

bool bit(const Long& value, std::size_t index) {
    return index < 192 && (value[index / 64] >> (index % 64)) & 1;
}

Long shifted_left(const Long& value, std::size_t bits) {
    Long result{};
    for (std::size_t i = 0; i + bits < 192; ++i)
        if (bit(value, i)) result[(i + bits) / 64] |= std::uint64_t(1) << ((i + bits) % 64);
    return result;
}

Long shifted_right(const Long& value, std::size_t bits) {
    Long result{};
    for (std::size_t i = bits; i < 192; ++i)
        if (bit(value, i)) result[(i - bits) / 64] |= std::uint64_t(1) << ((i - bits) % 64);
    return result;
}

// Long division by a divisor below 2^63, so the remainder never needs a carry.
Long divide(const Long& dividend, std::uint64_t divisor, std::uint64_t& remainder) {
    Long quotient{};
    remainder = 0;
    for (std::size_t index = 192; index-- > 0;) {
        remainder = (remainder << 1) | (bit(dividend, index) ? 1 : 0);
        if (remainder < divisor) continue;
        remainder -= divisor;
        quotient[index / 64] |= std::uint64_t(1) << (index % 64);
    }
    return quotient;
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

// The end of the keys in [low, high) that pass the test, halving as std::partition_point does. It needs no ordering to
// stay inside the range, so keys out of order still give a defined answer.
template <typename Test>
std::size_t passing_end(const std::vector<Key>& keys, std::size_t low, std::size_t high, Test test) {
    while (low < high) {
        const auto middle = low + (high - low) / 2;
        if (test(keys[middle]))
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

// The flicks from one time to a later one, exact in uint64 for any two int64 times.
double flicks_between(Time from, Time to) {
    return double(std::uint64_t(to.flicks) - std::uint64_t(from.flicks));
}

double linear(double from, double to, double fraction) {
    const auto delta = to - from;
    if (std::isfinite(delta)) return from + delta * fraction;
    // Finite values whose difference overflows have opposite signs, so their mix cannot overflow. Like the form above,
    // it is monotone in the fraction.
    return from * (1 - fraction) + to * fraction;
}

// The segment from (t0, v0) to (t1, v1), with t1 > t0, and the handles of key i (right) and key i+1 (left).
double bezier(double t0, double v0, double right_dt, double right_dv, double t1, double v1, double left_dt,
        double left_dv, double t) {
    const double span = t1 - t0;
    // Handle times clamped into the segment, so time is monotonic in s.
    const double x1 = std::clamp(right_dt, 0.0, span), x2 = span + std::clamp(left_dt, -span, 0.0);
    const double y0 = v0, y1 = v0 + right_dv, y2 = v1 + left_dv, y3 = v1;
    const double target = t - t0;
    const auto x = [&](double s) {
        const double r = 1 - s;
        return 3 * r * r * s * x1 + 3 * r * s * s * x2 + s * s * s * span;
    };
    const auto dx = [&](double s) {
        const double r = 1 - s;
        return 3 * r * r * x1 + 6 * r * s * (x2 - x1) + 3 * s * s * (span - x2);
    };
    double s = target / span, low = 0, high = 1;
    // Newton's method, kept inside the bracket, then bisection when it did not converge.
    for (int i = 0; i < 8; ++i) {
        const double error = x(s) - target;
        if (std::abs(error) <= span * 1e-12) break;
        if (error > 0)
            high = s;
        else
            low = s;
        const double slope = dx(s);
        s = slope > 0 ? s - error / slope : (low + high) / 2;
        if (s <= low || s >= high) s = (low + high) / 2;
    }
    for (int i = 0; i < 64 && high - low > 1e-12; ++i) {
        if (std::abs(x(s) - target) <= span * 1e-12) break;
        (x(s) > target ? high : low) = s;
        s = (low + high) / 2;
    }
    const double r = 1 - s;
    return r * r * r * y0 + 3 * r * r * s * y1 + 3 * r * s * s * y2 + s * s * s * y3;
}

constexpr const char* name_property = "name";
constexpr FrameRate default_rate{24, 1};
constexpr std::int64_t default_frames = 240;

template <typename Value>
const Value* typed(const Document& document, std::string_view id, std::string_view property) {
    const auto* value = document.get(id, property);
    return value ? std::get_if<Value>(value) : nullptr;
}

template <typename Value>
Value typed_or(const Document& document, std::string_view id, std::string_view property, Value fallback) {
    const auto* value = typed<Value>(document, id, property);
    return value ? *value : fallback;
}

const char* interpolation_name(Interpolation interpolation) {
    switch (interpolation) {
        case Interpolation::Constant: return "constant";
        case Interpolation::Bezier: return "bezier";
        case Interpolation::Linear: break;
    }
    return "linear";
}

// A clip's window as the index reads it: start <= t < end, at content time t - start + offset.
struct Window {
    Time start, end, offset;
};

bool valid(const Window& window) {
    const auto duration = window.end - window.start;
    return duration.flicks > 0 && within_time_limit(window.start) && within_time_limit(duration) &&
            within_time_limit(window.offset) && within_time_limit(window.end);
}

// The window of a clip the index reads, or nothing for one it leaves out.
std::optional<Window> clip_window(const Document& document, const std::string& id) {
    const auto* start = typed<Time>(document, id, start_property);
    const auto* duration = typed<Time>(document, id, duration_property);
    if (!start || !duration || !within_time_limit(*start) || !within_time_limit(*duration)) return {};
    const Window window{*start, *start + *duration, typed_or(document, id, offset_property, Time{})};
    if (!valid(window)) return {};
    return window;
}

// IDs of the form <type>-<N>, with N counted up from the document's size + 1 to the first free one, so an insert
// costs one or two lookups however many objects there are. Each type keeps counting within one change.
class IdMaker {
    const Document& document_;
    std::map<std::string, std::size_t, std::less<>> next_;

public:
    explicit IdMaker(const Document& document) : document_(document) {}
    std::string make(std::string_view type) {
        auto found = next_.find(type);
        if (found == next_.end()) found = next_.emplace(std::string(type), document_.size() + 1).first;
        for (auto& number = found->second;; ++number) {
            auto id = std::string(type) + "-" + std::to_string(number);
            if (!document_.contains(id)) {
                ++number;
                return id;
            }
        }
    }
};

// "<label> N" for a new object of the type under the parent, or among the roots for an empty parent: N is one more than
// the objects of the type there, stepped past a name one of them already has. A parent that the change creates is not
// in the document yet and counts nothing.
std::string fresh_name(const Document& document, const std::string& parent, const char* type, const char* label) {
    std::set<std::string, std::less<>> names;
    std::size_t count = 0;
    if (parent.empty() || document.contains(parent))
        for (const auto& id : parent.empty() ? document.roots() : document.children(parent)) {
            if (document.type(id) != type) continue;
            ++count;
            if (const auto* name = typed<std::string>(document, id, name_property)) names.insert(*name);
        }
    for (auto number = count + 1;; ++number) {
        auto name = std::string(label) + " " + std::to_string(number);
        if (!names.count(name)) return name;
    }
}

// The children of the parent with the type, in sibling order.
std::vector<std::string> children_of(const Document& document, const std::string& parent, const char* type) {
    std::vector<std::string> ids;
    for (const auto& id : document.children(parent))
        if (document.type(id) == type) ids.push_back(id);
    return ids;
}

// Whether the index reads the key: a time within time_limit and finite values.
bool readable_key(const Document& document, const std::string& id) {
    const auto* time = typed<Time>(document, id, time_property);
    const auto* value = typed<double>(document, id, value_property);
    return time && value && within_time_limit(*time) && std::isfinite(*value) &&
            std::isfinite(typed_or(document, id, left_value_property, 0.0)) &&
            std::isfinite(typed_or(document, id, right_value_property, 0.0));
}

// Whether the channel has a key the index reads, so that it writes wherever its clip is active.
bool has_readable_key(const Document& document, const std::string& channel) {
    for (const auto& id : document.children(channel))
        if (document.type(id) == key_type && readable_key(document, id)) return true;
    return false;
}

// Whether a comes after b among the children of their common parent.
bool later_sibling(const Document& document, const std::string& a, const std::string& b) {
    for (const auto& id : document.children(document.parent(a))) {
        if (id == a) return false;
        if (id == b) return true;
    }
    return false;
}

struct TrackClip {
    std::string id;
    Window window;
};

// The clips of the sequence's tracks as the index reads them, each track read once, and how a clip grows to the time.
class Timeline {
    const Document& document_;
    Time time_, sequence_end_;
    std::map<std::string, std::vector<TrackClip>, std::less<>> clips_;

public:
    Timeline(const Document& document, Time time, Time sequence_end)
            : document_(document), time_(time), sequence_end_(sequence_end) {}

    // The track's clips that the index reads, in sibling order.
    const std::vector<TrackClip>& clips(const std::string& track) {
        const auto found = clips_.find(track);
        if (found != clips_.end()) return found->second;
        std::vector<TrackClip> list;
        for (const auto& id : children_of(document_, track, clip_type))
            if (const auto window = clip_window(document_, id)) list.push_back({id, *window});
        return clips_.emplace(track, std::move(list)).first->second;
    }

    bool holds(const Window& window) const { return window.start <= time_ && time_ < window.end; }

    // The clip the index takes at the time, the last sibling that holds it, or null.
    const TrackClip* active(const std::string& track) {
        const TrackClip* found = nullptr;
        for (const auto& clip : clips(track))
            if (holds(clip.window)) found = &clip;
        return found;
    }

    // The window that makes the clip hold the time without overlapping another clip of its track, or nothing. A clip
    // that ends before the time grows to the later of the sequence's end and one flick past the time, but no further
    // than the next clip's start. A clip that starts after it starts at the time, with its offset moved so that its
    // keys keep their sequence times.
    std::optional<Window> grow(const std::string& track, const TrackClip& clip) {
        auto window = clip.window;
        if (holds(window)) return window;
        Time from, to;
        if (window.end <= time_) {
            auto end = std::max(sequence_end_, time_ + Time{1});
            for (const auto& other : clips(track))
                if (other.id != clip.id && window.end <= other.window.start) end = std::min(end, other.window.start);
            from = window.end;
            to = window.end = end;
        } else {
            window.offset = window.offset - (window.start - time_);
            from = time_;
            to = window.start;
            window.start = time_;
        }
        if (!holds(window)) return {};
        for (const auto& other : clips(track))
            if (other.id != clip.id && other.window.start < to && from < other.window.end) return {};
        return window;
    }
};

// A channel of the sequence that writes the requested property and component of the object.
struct Candidate {
    std::string channel, clip, track;
    // The track's place among the sequence's children, so a later track ranks higher; 0 when every candidate shares
    // one track.
    std::size_t track_position = 0;
    bool keyed = false;
};

// The channel's keys at the time that the index reads, whatever their values: a key with a non-finite handle value is
// left out.
std::vector<std::string> keys_at(const Document& document, const std::string& channel, Time time) {
    std::vector<std::string> ids;
    for (const auto& id : children_of(document, channel, key_type)) {
        const auto* key_time = typed<Time>(document, id, time_property);
        if (key_time && *key_time == time && std::isfinite(typed_or(document, id, left_value_property, 0.0)) &&
                std::isfinite(typed_or(document, id, right_value_property, 0.0)))
            ids.push_back(id);
    }
    return ids;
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

std::optional<Time> time_at(double frame, FrameRate rate) {
    if (!std::isfinite(frame) || rate.numerator <= 0 || rate.denominator <= 0) return {};
    // An estimate first, with room for its rounding, so a frame whose time lies far beyond the limit stops here. The
    // exact product below then fits 192 bits: below 2^146 for a frame under 2^53, and below 2^54 times the numerator
    // for a larger one.
    const auto per_frame = double(flicks_per_second) * double(rate.denominator) / double(rate.numerator);
    if (!(std::abs(frame) * per_frame <= 2 * double(time_limit))) return {};
    // |frame| = mantissa * 2^exponent exactly, so |frame| * flicks_per_second * denominator / numerator is the integer
    // product over numerator * 2^-exponent.
    int exponent = 0;
    const auto mantissa = std::uint64_t(std::ldexp(std::frexp(std::abs(frame), &exponent), 53));
    exponent -= 53;
    auto product = multiply(multiply(mantissa, std::uint64_t(flicks_per_second)), std::uint64_t(rate.denominator));
    std::size_t below = 0;
    if (exponent > 0)
        product = shifted_left(product, std::size_t(exponent));
    else
        below = std::size_t(-exponent);
    // The quotient and remainder of the product over 2^below, then over the numerator.
    const auto halfway_bit = below > 0 && bit(product, below - 1);
    std::uint64_t remainder = 0;
    const auto numerator = std::uint64_t(rate.numerator);
    const auto quotient = divide(shifted_right(product, below), numerator, remainder);
    // The fraction left is (remainder * 2^below + lower bits) / (numerator * 2^below), so it reaches one half when
    // 2 * remainder >= numerator, or when 2 * remainder + 1 == numerator and the lower bits reach half of 2^below.
    const bool up = 2 * remainder >= numerator || (2 * remainder + 1 == numerator && halfway_bit);
    if (quotient[1] != 0 || quotient[2] != 0 || quotient[0] > std::uint64_t(time_limit)) return {};
    const auto flicks = std::int64_t(quotient[0]) + (up ? 1 : 0);
    const Time time{frame < 0 ? -flicks : flicks};
    if (!within_time_limit(time)) return {};
    return time;
}

std::optional<Interpolation> parse_interpolation(std::string_view name) {
    if (name == "constant") return Interpolation::Constant;
    if (name == "linear") return Interpolation::Linear;
    if (name == "bezier") return Interpolation::Bezier;
    return {};
}

std::optional<double> evaluate_keys(const std::vector<Key>& sorted, Time time) {
    if (!within_time_limit(time)) return {};
    const auto begin = passing_end(sorted, 0, sorted.size(), [](const Key& key) {
        return key.time.flicks < -time_limit;
    });
    const auto end = passing_end(sorted, begin, sorted.size(), [](const Key& key) {
        return key.time.flicks <= time_limit;
    });
    if (begin == end) return {};
    if (time < sorted[begin].time) return sorted[begin].value;
    // One past the last key at or before the time, so equal times step to the last of them. The floor of begin + 1
    // only matters for keys out of order.
    const auto after = std::max(passing_end(sorted, begin, end, [time](const Key& key) { return key.time <= time; }),
            begin + 1);
    const auto& key = sorted[after - 1];
    if (after == end) return key.value;
    const auto& next = sorted[after];
    // A time on the key gives its value exactly. Out of order, the next key may not lie after the time; the key holds.
    if (key.interpolation == Interpolation::Constant || !(key.time < time && time < next.time)) return key.value;
    const auto span = flicks_between(key.time, next.time), elapsed = flicks_between(key.time, time);
    if (key.interpolation == Interpolation::Bezier)
        return bezier(0, key.value, double(key.right_time.flicks), key.right_value, span, next.value,
                double(next.left_time.flicks), next.left_value, elapsed);
    return linear(key.value, next.value, elapsed / span);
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

AnimationEdit key_property(const Document& document, const KeyRequest& request) {
    const auto refuse = [](const char* reason) { return AnimationEdit{Change(), reason}; };
    if (!document.contains(request.object)) return refuse("The object does not exist.");
    const auto* stored = request.property.empty() ? nullptr : document.get(request.object, request.property);
    if (!stored || components(*stored).empty()) return refuse("The property cannot be animated.");
    std::vector<std::string> keyed;
    for (const auto& component : request.components.empty() ? components(*stored) : request.components)
        if (std::find(keyed.begin(), keyed.end(), component) == keyed.end()) keyed.push_back(component);
    if (request.value.index() != stored->index()) return refuse("The component does not fit the property.");
    for (const auto& component : keyed)
        if (!component_value(*stored, component)) return refuse("The component does not fit the property.");
    for (const auto& component : keyed)
        if (!std::isfinite(*component_value(request.value, component)))
            return refuse("A value must be a finite number.");
    // The property's own order, so the request's order changes neither the placement nor the new IDs.
    const auto order = components(*stored);
    std::sort(keyed.begin(), keyed.end(), [&](const std::string& a, const std::string& b) {
        return std::find(order.begin(), order.end(), a) < std::find(order.begin(), order.end(), b);
    });
    const auto time = request.time;
    const char* beyond = "A time must lie within about 74 days of zero.";
    if (!within_time_limit(time)) return refuse(beyond);
    std::string sequence = request.sequence;
    if (!sequence.empty()) {
        if (!document.contains(sequence) || document.type(sequence) != sequence_type ||
                !document.parent(sequence).empty())
            return refuse("The sequence does not exist.");
    } else {
        for (const auto& root : document.roots())
            if (document.type(root) == sequence_type) {
                sequence = root;
                break;
            }
    }

    // The sequence's range when the index could hold a clip of it, else 240 frames at 24 fps from 0.
    const auto default_duration = *frame_time(default_frames, default_rate);
    Window range{Time{}, default_duration, Time{}};
    // Whether the track is one of the sequence's unmuted animation tracks, the tracks that take keys.
    const auto keyable = [&](std::string_view track) {
        return !sequence.empty() && document.contains(track) && document.type(track) == track_type &&
                document.parent(track) == sequence &&
                typed_or(document, track, kind_property, std::string(animation_track_kind)) == animation_track_kind &&
                !typed_or(document, track, mute_property, false);
    };
    // The last of them, found from the end, so a sequence of many tracks costs only the muted ones after it.
    std::string last_track;
    if (!sequence.empty()) {
        const auto* start = typed<Time>(document, sequence, start_property);
        const auto* duration = typed<Time>(document, sequence, duration_property);
        if (start && duration && within_time_limit(*start) && within_time_limit(*duration) &&
                valid({*start, *start + *duration, Time{}}))
            range = {*start, *start + *duration, Time{}};
        const auto& children = document.children(sequence);
        for (auto id = children.rbegin(); id != children.rend() && last_track.empty(); ++id)
            if (keyable(*id)) last_track = *id;
    }
    Timeline timeline(document, time, range.end);

    // The object's channels in the sequence, found through the references to the object, so the cost follows them
    // and not the size of the clips they share.
    std::map<std::string, std::vector<Candidate>, std::less<>> candidates;
    std::vector<std::string> candidate_tracks;
    if (!last_track.empty())
        for (const auto& referrer : document.referrers(request.object)) {
            const auto& channel = referrer.object;
            if (referrer.property != target_property || document.type(channel) != channel_type) continue;
            const auto* property = typed<std::string>(document, channel, channel_property_property);
            if (!property || *property != request.property) continue;
            const auto component = typed_or(document, channel, component_property, std::string());
            if (std::find(keyed.begin(), keyed.end(), component) == keyed.end()) continue;
            const auto clip = std::string(document.parent(channel));
            if (clip.empty() || document.type(clip) != clip_type) continue;
            if (!clip_window(document, clip)) continue;
            const auto track = std::string(document.parent(clip));
            if (!keyable(track)) continue;
            if (std::find(candidate_tracks.begin(), candidate_tracks.end(), track) == candidate_tracks.end())
                candidate_tracks.push_back(track);
            candidates[component].push_back({channel, clip, track, 0, has_readable_key(document, channel)});
        }
    // Candidates on more than one track are ranked by the tracks' order, which costs one walk of the tracks.
    if (candidate_tracks.size() > 1) {
        std::vector<std::size_t> positions(candidate_tracks.size());
        const auto& children = document.children(sequence);
        for (std::size_t i = 0; i < children.size(); ++i) {
            const auto found = std::find(candidate_tracks.begin(), candidate_tracks.end(), children[i]);
            if (found != candidate_tracks.end()) positions[std::size_t(found - candidate_tracks.begin())] = i;
        }
        for (auto& entry : candidates)
            for (auto& candidate : entry.second)
                candidate.track_position = positions[std::size_t(std::find(candidate_tracks.begin(),
                        candidate_tracks.end(), candidate.track) - candidate_tracks.begin())];
    }

    // Where each component's key goes: a channel, or a new one (empty) in a clip, or in the clip to create (empty).
    struct Placement {
        std::string channel, clip;
        Window window;
    };
    // The clip that holds the time on each track that takes a key, so that a track never has two. The empty ID
    // stands for the track to create.
    std::map<std::string, Placement, std::less<>> holding;
    // The clip that holds the time on a track: its active clip, else the clip that ends last before the time, grown,
    // or else the first that starts after it, grown. Every component keyed on the track uses it, whatever the order
    // of the request. Nothing when the track has no clip.
    std::map<std::string, std::optional<Placement>, std::less<>> designations;
    const auto designated = [&](const std::string& track) -> const std::optional<Placement>& {
        const auto found = designations.find(track);
        if (found != designations.end()) return found->second;
        std::optional<Placement> place;
        const TrackClip* before = nullptr;
        const TrackClip* after = nullptr;
        for (const auto& clip : timeline.clips(track))
            if (clip.window.end <= time && (!before || before->window.end <= clip.window.end))
                before = &clip;
            else if (time < clip.window.start && (!after || clip.window.start < after->window.start))
                after = &clip;
        for (const auto* clip : {timeline.active(track), before, after}) {
            const auto window = clip ? timeline.grow(track, *clip) : std::nullopt;
            if (!window) continue;
            place = Placement{{}, clip->id, *window};
            break;
        }
        return designations.emplace(track, std::move(place)).first->second;
    };
    // The clip of the last unmuted animation track that holds the time, else a new clip.
    const auto fallback = [&]() -> Placement {
        const auto claimed = holding.find(last_track);
        if (claimed != holding.end()) return claimed->second;
        Placement place;
        if (last_track.empty() || timeline.clips(last_track).empty()) {
            place.window = {std::min(range.start, time), std::max(range.end, time + Time{1}), Time{}};
        } else if (const auto& found = designated(last_track)) {
            place = *found;
        } else {
            // The clip that ends last before the time, or the first that starts after it, always grows without
            // crossing a clip the index reads, overlapping or not, so a track with clips always holds the time.
            throw std::logic_error("No clip holds the keyed time");
        }
        holding.emplace(last_track, place);
        return place;
    };
    // The window in which the candidate's clip would hold the time, or nothing when it cannot.
    const auto usable = [&](const Candidate& candidate) -> std::optional<Window> {
        const auto claimed = holding.find(candidate.track);
        if (claimed != holding.end()) {
            if (claimed->second.clip == candidate.clip) return claimed->second.window;
            return {};
        }
        const auto& found = designated(candidate.track);
        if (found && found->clip == candidate.clip) return found->window;
        return {};
    };
    // Between two candidates that can hold the time, which lie in the one clip that holds it on each track: the later
    // track, then the later sibling.
    const auto better = [&](const Candidate& a, const Candidate& b) {
        if (a.track_position != b.track_position) return a.track_position > b.track_position;
        return later_sibling(document, a.channel, b.channel);
    };
    // The clip that will hold the time on the track: the one claimed in this change, else the active one.
    const auto holder = [&](const std::string& track) -> std::optional<std::pair<std::string, Window>> {
        const auto claimed = holding.find(track);
        if (claimed != holding.end()) return std::make_pair(claimed->second.clip, claimed->second.window);
        if (const auto* active = timeline.active(track)) return std::make_pair(active->id, active->window);
        return {};
    };
    std::vector<Placement> placements;
    // A clip grown for one component can hold the time for another component's keyed channel, which then wins, so the
    // components are placed again until a pass claims no further clip.
    std::size_t claims = 0;
    do {
        claims = holding.size();
        placements.clear();
        for (const auto& component : keyed) {
            const auto found = candidates.find(component);
            const Candidate* best = nullptr;
            std::optional<Window> best_window;
            if (found != candidates.end()) {
                // The channel whose write wins at the time, as the index picks it: the last track whose clip at the
                // time has a keyed channel, and the last such channel in that clip.
                for (const auto& candidate : found->second) {
                    const auto held = candidate.keyed ? holder(candidate.track) : std::nullopt;
                    if (!held || held->first != candidate.clip || (best && !better(candidate, *best))) continue;
                    best = &candidate;
                    best_window = held->second;
                }
                // Else a channel that writes nothing at the time, whose clip holds the time or can grow to it.
                if (!best)
                    for (const auto& candidate : found->second) {
                        const auto window = usable(candidate);
                        if (!window || (best && !better(candidate, *best))) continue;
                        best = &candidate;
                        best_window = window;
                    }
            }
            if (!best) {
                placements.push_back(fallback());
                continue;
            }
            holding.emplace(best->track, Placement{{}, best->clip, *best_window});
            placements.push_back({best->channel, best->clip, *best_window});
        }
    } while (holding.size() != claims);
    for (const auto& placement : placements)
        if (!valid(placement.window) || !within_time_limit(time - placement.window.start + placement.window.offset))
            return refuse(beyond);

    Change change;
    IdMaker ids(document);
    const auto create = [&](const std::string& parent, const char* type, Properties properties, const char* label) {
        auto id = ids.make(type);
        if (label) properties.emplace(name_property, fresh_name(document, parent, type, label));
        if (parent.empty())
            change.create(id, type, std::move(properties));
        else
            change.create_child(parent, id, type, std::move(properties));
        return id;
    };
    if (sequence.empty())
        sequence = create({}, sequence_type, {{frame_rate_numerator_property, default_rate.numerator},
                {frame_rate_denominator_property, default_rate.denominator}, {start_property, Time{}},
                {duration_property, default_duration}}, "Sequence");
    if (std::any_of(placements.begin(), placements.end(), [](const Placement& p) { return p.clip.empty(); })) {
        auto track = last_track;
        if (track.empty())
            track = create(sequence, track_type, {{kind_property, std::string(animation_track_kind)},
                    {mute_property, false}}, "Track");
        const auto& window = holding.at(last_track).window;
        const auto clip = create(track, clip_type, {{start_property, window.start},
                {duration_property, window.end - window.start}, {offset_property, Time{}}}, "Clip");
        for (auto& placement : placements)
            if (placement.clip.empty()) placement.clip = clip;
    }
    // A grown clip changes once, however many components it holds.
    std::vector<std::string> grown;
    for (const auto& placement : placements) {
        const auto& clip = placement.clip;
        if (std::find(grown.begin(), grown.end(), clip) != grown.end()) continue;
        grown.push_back(clip);
        const auto before = clip_window(document, clip);
        if (!before) continue;
        const auto& window = placement.window;
        if (window.start != before->start) change.set(clip, start_property, window.start);
        if (window.end - window.start != before->end - before->start)
            change.set(clip, duration_property, window.end - window.start);
        if (window.offset != before->offset) change.set(clip, offset_property, window.offset);
    }
    for (std::size_t i = 0; i < keyed.size(); ++i) {
        const auto& placement = placements[i];
        const auto value = *component_value(request.value, keyed[i]);
        const auto content = time - placement.window.start + placement.window.offset;
        auto channel = placement.channel;
        if (!channel.empty()) {
            const auto existing = keys_at(document, channel, content);
            for (const auto& key : existing) change.set(key, value_property, value);
            if (!existing.empty()) continue;
        } else {
            channel = create(placement.clip, channel_type, {{target_property, Ref{request.object}},
                    {channel_property_property, request.property}, {component_property, keyed[i]}}, nullptr);
        }
        create(channel, key_type, {{time_property, content}, {value_property, value},
                {interpolation_property, std::string(interpolation_name(request.interpolation))}}, nullptr);
    }
    return {std::move(change), {}};
}

}
