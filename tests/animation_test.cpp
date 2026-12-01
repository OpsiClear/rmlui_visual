#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/document.hpp>

#include "check.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rmlui_visual;

namespace {

constexpr auto int64_max = std::numeric_limits<std::int64_t>::max();
constexpr auto int64_min = std::numeric_limits<std::int64_t>::min();

const std::vector<FrameRate> common_rates = {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
        FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}};

// The flicks of one frame at each common rate, in the order of common_rates.
const std::vector<std::int64_t> common_frame_flicks = {29'400'000, 28'224'000, 23'520'000, 11'760'000, 29'429'400,
        23'543'520, 11'771'760};

// The frame that holds the time.
double frame_of(Time time, FrameRate rate) {
    return std::floor(frame_at(time, rate));
}

bool near(double value, double expected) {
    return std::abs(value - expected) <= std::abs(expected) * 1e-12;
}

// Ten hours of frames, rounded down to whole frames.
std::int64_t ten_hours(FrameRate rate) {
    return 10 * 3600 * rate.numerator / rate.denominator;
}

// Frames near zero, ten hours out on either side and at the limit, where a common rate's frame times end.
std::vector<std::int64_t> sample_frames(FrameRate rate, std::int64_t per_frame) {
    const auto hours = ten_hours(rate), last = time_limit / per_frame;
    return {0, 1, -1, 2, -2, hours, -hours, hours + 1, -hours - 1, last, -last, last - 1, -last + 1};
}

// Each component of the value set to a number of its own, so a write that touches a neighbour shows.
std::vector<DocumentValue> animatable_samples() {
    Transform transform;
    transform.translation = {1, 2, 3};
    transform.rotation_degrees = {4, 5, 6};
    transform.scale = {7, 8, 9};
    return {DocumentValue(1.5), DocumentValue(Vec3{1, 2, 3}), DocumentValue(transform),
            DocumentValue(DocumentColor{0.1, 0.2, 0.3, 0.4})};
}

bool same_bits(double value, double expected) {
    return std::memcmp(&value, &expected, sizeof(double)) == 0;
}

// Keys at increasing times with random gaps, values, interpolations and handles, some handles beyond the segment.
std::vector<Key> random_keys(std::mt19937& random, int count) {
    std::uniform_int_distribution<std::int64_t> gap(1, 50'000'000);
    std::uniform_real_distribution<double> number(-1000, 1000);
    std::uniform_int_distribution<int> kind(0, 2);
    std::vector<Key> keys;
    std::int64_t time = -std::int64_t(count) * 25'000'000;
    for (int i = 0; i < count; ++i) {
        time += gap(random);
        Key key{Time{time}, number(random), Interpolation(kind(random))};
        key.left_time = Time{-gap(random) * 2};
        key.right_time = Time{gap(random) * 2};
        key.left_value = number(random);
        key.right_value = number(random);
        keys.push_back(key);
    }
    return keys;
}

using Seconds = std::chrono::duration<double>;

// The same queries among n keys, so a lookup that walks the keys shows as a cost that grows with n.
Seconds lookups(int n, int queries) {
    std::mt19937 random(1);
    const auto keys = random_keys(random, n);
    std::uniform_int_distribution<std::int64_t> any_time(keys.front().time.flicks, keys.back().time.flicks);
    std::vector<Time> times;
    for (int i = 0; i < queries; ++i) times.push_back(Time{any_time(random)});
    double sum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (const auto time : times) sum += *evaluate_keys(keys, time);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    check(std::isfinite(sum), "a lookup gave a non-finite value");
    return elapsed;
}

// The fastest of three runs at each size, the sizes interleaved so a busy moment slows both alike.
double cost_ratio(const std::function<Seconds()>& small, const std::function<Seconds()>& large) {
    auto best_small = small(), best_large = large();
    for (int i = 0; i < 2; ++i) {
        best_small = std::min(best_small, small());
        best_large = std::min(best_large, large());
    }
    return best_large / best_small;
}

}

int main() {
    return run_cases("animation_test.cpp", {
        {"common_rates_are_exact", [] {
            for (const auto rate : {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
                    FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}})
                check(exact(rate), "a common rate is not exact");
            check(!exact(FrameRate{11, 1}), "11 fps does not divide 705,600,000 flicks");
            check(!exact(FrameRate{0, 1}) && !exact(FrameRate{24, 0}) && !exact(FrameRate{-24, 1}), "invalid rates");
            check(frame_time(1001, {24000, 1001})->flicks == std::int64_t(1001) * 29'429'400,
                    "an NTSC frame drifts");
            check(!frame_time(std::int64_t(1) << 40, {24, 1}), "a frame beyond the limit");
            check(frame_at(Time{705600000 / 48}, {24, 1}) == 0.5, "half a frame");
        }},
        {"components_address_each_type", [] {
            DocumentValue transform = Transform{};
            check(components(transform).size() == 9 && components(DocumentValue(1.0)) == std::vector<std::string>{""},
                    "component lists");
            check(set_component(transform, "scale.y", 2) && std::get<Transform>(transform).scale.y == 2, "scale.y");
            check(!set_component(transform, "w", 1) && *component_value(transform, "scale.y") == 2, "a bad component");
            DocumentValue color = DocumentColor{};
            check(set_component(color, "a", 0.5) && std::get<DocumentColor>(color).a == 0.5, "alpha");
            check(components(DocumentValue(std::string("x"))).empty(), "text is animatable");
        }},
        {"frames_and_times_round_trip_without_drift", [] {
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto per = common_frame_flicks[i];
                const auto hours = ten_hours(rate);
                for (const auto frame : {std::int64_t(0), std::int64_t(1), std::int64_t(-1), std::int64_t(2),
                        std::int64_t(-2), hours, -hours, hours + 1}) {
                    const auto time = frame_time(frame, rate);
                    check(time && time->flicks == frame * per, "a frame's time is not a whole multiple of a frame");
                    check(frame_at(*time, rate) == double(frame), "a frame's time maps to another frame");
                    check(frame_of(*time - Time{1}, rate) == double(frame - 1), "the flick before a frame");
                    check(frame_of(*time + Time{1}, rate) == double(frame), "the flick after a frame");
                    check(frame_of(*time + Time{per - 1}, rate) == double(frame), "the last flick of a frame");
                }
            }
            // 30,000 frames of 29.97 last exactly 1,001 seconds, and 24,000 of 23.976 as long.
            check(frame_time(30'000, {30000, 1001})->flicks == 1001 * flicks_per_second &&
                    frame_time(24'000, {24000, 1001})->flicks == 1001 * flicks_per_second, "29.97 drifted");
        }},
        {"negative_times_floor", [] {
            check(frame_at(Time{-1}, {24, 1}) < 0 && frame_of(Time{-1}, {24, 1}) == -1, "one flick before zero");
            check(frame_time(-1, {24, 1})->flicks == -29'400'000, "frame -1");
            check(frame_at(Time{-29'400'000}, {24, 1}) == -1, "the start of frame -1");
            check(frame_of(Time{-29'400'001}, {24, 1}) == -2, "the last flick of frame -2");
            check(frame_at(Time{-29'400'000 / 2}, {24, 1}) == -0.5, "half a frame before zero");
            check(frame_of(Time{-1}, {24000, 1001}) == -1 && frame_of(Time{-29'429'401}, {24000, 1001}) == -2,
                    "NTSC before zero");
        }},
        {"inexact_and_invalid_rates_have_no_frame_times", [] {
            check(!frame_time(0, {11, 1}) && !frame_time(1, {11, 1}), "an inexact rate gave a frame time");
            for (const auto rate : {FrameRate{0, 1}, FrameRate{24, 0}, FrameRate{-24, 1}, FrameRate{24, -1},
                    FrameRate{-24, -1}})
                check(!exact(rate) && !frame_time(0, rate) && std::isnan(frame_at(Time{1}, rate)), "an invalid rate");
            // A frame of an inexact rate still has a fractional position.
            check(frame_at(Time{flicks_per_second}, {11, 1}) == 11, "eleven frames a second");
            check(frame_of(Time{flicks_per_second / 11}, {11, 1}) == 0, "an inexact frame boundary");
            // flicks_per_second * denominator would overflow.
            check(!exact(FrameRate{1, int64_max}) && !frame_time(0, {1, int64_max}), "a huge denominator");
            const auto widest = int64_max / flicks_per_second;
            check(exact(FrameRate{1, widest}) && frame_time(0, {1, widest})->flicks == 0, "the widest denominator");
            check(!frame_time(1, {1, widest}), "a frame longer than the limit");
            check(exact(FrameRate{flicks_per_second, 1}) && frame_time(5, {flicks_per_second, 1})->flicks == 5,
                    "one flick a frame");
            check(!exact(FrameRate{flicks_per_second * 2, 1}), "half a flick a frame");
        }},
        {"frame_times_stop_at_the_limit", [] {
            const FrameRate rate{24, 1};
            const auto last = time_limit / 29'400'000;
            check(frame_time(last, rate)->flicks == last * 29'400'000 && within_time_limit(*frame_time(last, rate)),
                    "the last frame");
            check(!frame_time(last + 1, rate) && frame_time(-last, rate) && !frame_time(-last - 1, rate),
                    "a frame beyond the limit");
            for (const auto common : common_rates)
                check(!frame_time(int64_max, common) && !frame_time(int64_min, common), "an extreme frame");
            const FrameRate flick{flicks_per_second, 1};
            check(frame_time(time_limit, flick)->flicks == time_limit && frame_time(-time_limit, flick) &&
                    !frame_time(time_limit + 1, flick) && !frame_time(-time_limit - 1, flick), "one flick a frame");
        }},
        {"frame_at_never_overflows", [] {
            const FrameRate ntsc{60000, 1001};
            const auto high = frame_at(Time{int64_max}, ntsc);
            check(std::isfinite(high) && near(high, double(int64_max) / 11'771'760), "the largest time");
            check(near(frame_at(Time{int64_min}, ntsc), -double(int64_max) / 11'771'760), "the smallest time");
            check(near(frame_at(Time{int64_max}, {int64_max, 1}), double(int64_max) * double(int64_max) /
                    flicks_per_second), "the largest numerator");
            check(near(frame_at(Time{int64_min}, {int64_max, 1}), -double(int64_max) * double(int64_max) /
                    flicks_per_second), "the largest numerator before zero");
            check(near(frame_at(Time{int64_max}, {1, int64_max}), 1.0 / flicks_per_second), "the largest denominator");
            check(near(frame_at(Time{int64_min + 1}, {int64_max, int64_max}), -double(int64_max) / flicks_per_second),
                    "both parts at their largest");
        }},
        {"frame_at_floors_far_frames", [] {
            // Far from zero a double cannot hold a frame's last flick apart from the next frame; the floor stays right.
            const FrameRate rate{24, 1};
            const auto frame = std::int64_t(1) << 38;
            const Time last_flick{(frame + 1) * 29'400'000 - 1};
            check(frame_of(last_flick, rate) == double(frame), "the last flick of a far frame");
            check(frame_of(Time{-frame * 29'400'000 - 1}, rate) == -double(frame + 1), "the first flick before");
            check(frame_at(Time{frame * 29'400'000}, rate) == double(frame), "a far frame's start");
        }},
        {"frame_floor_agrees_with_frame_at", [] {
            auto rates = common_rates;
            rates.push_back({11, 1});
            rates.push_back({48000, 2002});
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(int64_min, int64_max);
            std::uniform_int_distribution<std::int64_t> near_time(-time_limit, time_limit);
            for (const auto rate : rates) {
                std::vector<Time> times = {Time{0}, Time{1}, Time{-1}, Time{int64_max}, Time{int64_min},
                        Time{time_limit}, Time{-time_limit}};
                for (int i = 0; i < 2000; ++i) times.push_back(Time{i % 2 ? any_time(random) : near_time(random)});
                for (const auto time : times) {
                    const auto frame = frame_floor(time, rate);
                    check(frame && double(*frame) == frame_of(time, rate), "frame_floor disagrees with frame_at");
                }
            }
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto per = common_frame_flicks[i];
                for (const auto frame : sample_frames(rate, per)) {
                    const auto start = *frame_time(frame, rate);
                    // A frame's first and last flick, and the flicks just outside it.
                    for (const auto time : {start, start + Time{per - 1}, start - Time{1}, start + Time{per}})
                        check(double(*frame_floor(time, rate)) == frame_of(time, rate), "a frame boundary disagrees");
                    check(*frame_floor(start, rate) == frame && *frame_floor(start + Time{per - 1}, rate) == frame &&
                            *frame_floor(start - Time{1}, rate) == frame - 1 &&
                            *frame_floor(start + Time{per}, rate) == frame + 1, "a frame boundary moved");
                }
            }
            // 11 fps: a frame is 64,145,454 and 6/11 flicks, so the grid still falls between whole flicks.
            check(*frame_floor(Time{64'145'454}, {11, 1}) == 0 && *frame_floor(Time{64'145'455}, {11, 1}) == 1 &&
                    *frame_floor(Time{-64'145'454}, {11, 1}) == -1 && *frame_floor(Time{-64'145'455}, {11, 1}) == -2,
                    "an inexact frame boundary");
            check(*frame_floor(Time{flicks_per_second}, {11, 1}) == 11 &&
                    *frame_floor(Time{-flicks_per_second}, {11, 1}) == -11, "eleven frames a second");
        }},
        {"frame_floor_round_trips_exact_frames", [] {
            for (std::size_t i = 0; i < common_rates.size(); ++i) {
                const auto rate = common_rates[i];
                const auto hours = ten_hours(rate);
                for (const auto frame : sample_frames(rate, common_frame_flicks[i]))
                    check(frame_floor(*frame_time(frame, rate), rate) == frame, "a frame does not round-trip");
                check(frame_floor(*frame_time(-hours - 1, rate), rate) == -hours - 1, "ten hours and a frame before");
                std::mt19937_64 random(1);
                const auto last = time_limit / common_frame_flicks[i];
                std::uniform_int_distribution<std::int64_t> any_frame(-last, last);
                for (int j = 0; j < 2000; ++j) {
                    const auto frame = any_frame(random);
                    check(frame_floor(*frame_time(frame, rate), rate) == frame, "a random frame does not round-trip");
                }
            }
        }},
        {"frame_floor_refuses_invalid_rates_and_huge_frames", [] {
            for (const auto rate : {FrameRate{0, 1}, FrameRate{24, 0}, FrameRate{-24, 1}, FrameRate{24, -1},
                    FrameRate{-24, -1}, FrameRate{0, 0}, FrameRate{int64_min, 1}, FrameRate{1, int64_min}})
                for (const auto time : {Time{0}, Time{1}, Time{-1}, Time{int64_max}, Time{int64_min}})
                    check(!frame_floor(time, rate), "an invalid rate gave a frame");
            // A frame shorter than a flick: the frame numbers far from zero lie outside int64.
            const FrameRate sub_flick{int64_max, 1};
            check(!frame_floor(Time{int64_max}, sub_flick) && !frame_floor(Time{int64_min}, sub_flick),
                    "a frame outside int64");
            check(*frame_floor(Time{1}, sub_flick) == int64_max / flicks_per_second &&
                    *frame_floor(Time{-1}, sub_flick) == -(int64_max / flicks_per_second) - 1, "a sub-flick frame");
            // One flick a frame reaches both ends of int64 exactly; half a flick a frame leaves it.
            const FrameRate flick{flicks_per_second, 1}, half{flicks_per_second * 2, 1};
            check(*frame_floor(Time{int64_max}, flick) == int64_max &&
                    *frame_floor(Time{int64_min}, flick) == int64_min, "one flick a frame at the ends of int64");
            check(!frame_floor(Time{int64_max}, half) && !frame_floor(Time{int64_min}, half) &&
                    *frame_floor(Time{int64_max / 2}, half) == int64_max - 1 &&
                    *frame_floor(Time{int64_min / 2}, half) == int64_min, "half a flick a frame at the ends of int64");
            check(!frame_floor(Time{int64_min / 2 - 1}, half), "one frame below int64");
            // The largest parts never overflow the product.
            check(double(*frame_floor(Time{int64_min}, {int64_max, int64_max})) == frame_of(Time{int64_min},
                    {int64_max, int64_max}), "both parts at their largest");
        }},
        {"equivalent_rates_share_frames", [] {
            const FrameRate ntsc{24000, 1001}, doubled{48000, 2002};
            check(exact(doubled), "48000/2002 is not exact");
            const auto hours = ten_hours(ntsc);
            for (const auto frame : {std::int64_t(0), std::int64_t(1), std::int64_t(-1), hours, -hours - 1})
                check(frame_time(frame, doubled) == frame_time(frame, ntsc), "a frame's time differs");
            check(frame_time(1, doubled)->flicks == 29'429'400, "the flicks of a frame differ");
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(int64_min, int64_max);
            for (int i = 0; i < 2000; ++i) {
                const Time time{any_time(random)};
                check(frame_floor(time, doubled) == frame_floor(time, ntsc), "a frame differs");
            }
        }},
        {"addresses_round_trip_and_refuse_unknown_ones", [] {
            check(components(DocumentValue(Vec3{})) == std::vector<std::string>{"x", "y", "z"}, "vector components");
            check(components(DocumentValue(Transform{})) == std::vector<std::string>{"translation.x", "translation.y",
                    "translation.z", "rotation_degrees.x", "rotation_degrees.y", "rotation_degrees.z", "scale.x",
                    "scale.y", "scale.z"}, "transform components");
            check(components(DocumentValue(DocumentColor{})) == std::vector<std::string>{"r", "g", "b", "a"},
                    "color components");
            const std::vector<std::string> addresses = {"", "x", "y", "z", "w", "r", "g", "b", "a", "translation",
                    "translation.", ".x", "translation.x", "translation.x.y", "Translation.x", "translation.w",
                    "rotation.x", "rotation_degrees.z", "scale.z", "scale.z ", " x", "X", "scale..z", "scalex"};
            for (const auto& sample : animatable_samples()) {
                const auto names = components(sample);
                for (const auto& name : names) {
                    // Every listed address reads, and its write leaves each other component as it was.
                    check(component_value(sample, name).has_value(), "a listed component does not read");
                    auto written = sample;
                    check(set_component(written, name, 42) && *component_value(written, name) == 42,
                            "a listed component does not write");
                    for (const auto& other : names)
                        if (other != name)
                            check(*component_value(written, other) == *component_value(sample, other),
                                    "a write changed another component");
                    check(set_component(written, name, *component_value(sample, name)) && written == sample,
                            "a write back did not restore the value");
                }
                for (const auto& address : addresses) {
                    if (std::find(names.begin(), names.end(), address) != names.end()) continue;
                    auto written = sample;
                    check(!component_value(sample, address) && !set_component(written, address, 42) &&
                            written == sample, "an unknown address was accepted");
                }
            }
            DocumentValue number = 1.5;
            check(set_component(number, "", 3) && std::get<double>(number) == 3, "a number's one component");
            for (const auto& value : {DocumentValue(true), DocumentValue(std::int64_t(3)),
                    DocumentValue(std::string("t")), DocumentValue(Ref{"a"}), DocumentValue(Time{5})}) {
                auto written = value;
                check(components(value).empty() && !component_value(value, "") && !component_value(value, "x") &&
                        !set_component(written, "", 1) && !set_component(written, "x", 1) && written == value,
                        "a value without components");
            }
        }},
        {"schema_names", [] {
            check(std::string(sequence_type) == "sequence" && std::string(track_type) == "track" &&
                    std::string(clip_type) == "clip" && std::string(channel_type) == "channel" &&
                    std::string(key_type) == "key", "type names");
            check(std::string(channel_property_property) == "property" &&
                    std::string(left_time_property) == "left_time" &&
                    std::string(frame_rate_denominator_property) == "frame_rate_denominator" &&
                    std::string(animation_track_kind) == "animation", "property names");
        }},
        {"single_and_duplicate_keys", [] {
            check(!evaluate_keys({}, Time{0}), "no keys gave a value");
            const std::vector<Key> one{{Time{100}, 4}};
            check(*evaluate_keys(one, Time{-5}) == 4 && *evaluate_keys(one, Time{1000}) == 4,
                    "one key is not constant");
            const std::vector<Key> twin{{Time{0}, 0}, {Time{10}, 1}, {Time{10}, 5}, {Time{20}, 5}};
            check(*evaluate_keys(twin, Time{9}) < 1 && *evaluate_keys(twin, Time{10}) == 5, "duplicates do not step");
            Key a{Time{10}, 0, Interpolation::Bezier}, b{Time{10}, 1};
            check(*evaluate_keys({a, b}, Time{10}) == 1, "a zero-length bezier segment");
        }},
        {"interpolations_at_ends_and_midpoint", [] {
            Key a{Time{0}, 0}, b{Time{100}, 10};
            check(*evaluate_keys({a, b}, Time{50}) == 5, "linear midpoint");
            a.interpolation = Interpolation::Constant;
            check(*evaluate_keys({a, b}, Time{99}) == 0 && *evaluate_keys({a, b}, Time{100}) == 10, "constant");
            a.interpolation = Interpolation::Bezier;
            a.right_time = Time{33};
            b.left_time = Time{-33};
            const double mid = *evaluate_keys({a, b}, Time{50});
            check(std::abs(mid - 5) < 1e-9, "a symmetric ease is not at the midpoint");
            check(*evaluate_keys({a, b}, Time{10}) < 1, "the ease does not start slowly");
        }},
        {"extreme_handles_stay_finite_and_hit_the_keys", [] {
            // Handles far outside the segment are clamped into it, so the solve stays defined everywhere.
            Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, Time{1'000'000}, 0, 1e6};
            Key b{Time{100}, 1, Interpolation::Linear, Time{-1'000'000}, Time{0}, -1e6, 0};
            for (std::int64_t t = 0; t <= 100; ++t)
                check(std::isfinite(*evaluate_keys({a, b}, Time{t})), "a non-finite value");
            check(*evaluate_keys({a, b}, Time{0}) == 0 && *evaluate_keys({a, b}, Time{100}) == 1, "the ends moved");
        }},
        {"interpolation_names_parse_exactly", [] {
            check(parse_interpolation("constant") == Interpolation::Constant &&
                    parse_interpolation("linear") == Interpolation::Linear &&
                    parse_interpolation("bezier") == Interpolation::Bezier, "the three names");
            for (const auto* name : {"", "Linear", "LINEAR", " linear", "linear ", "cubic", "step", "bezier.", "none"})
                check(!parse_interpolation(name), "an unknown interpolation name");
            check(!parse_interpolation(std::string_view("linear\0", 7)), "a name with a trailing null");
        }},
        {"keys_hold_their_values_exactly", [] {
            std::mt19937 random(1);
            for (int round = 0; round < 20; ++round) {
                auto keys = random_keys(random, 50);
                keys[3].value = -0.0;
                keys[10].value = 1e-310;
                keys[20].value = std::nextafter(1.0, 2.0);
                for (const auto& key : keys)
                    check(same_bits(*evaluate_keys(keys, key.time), key.value), "a key's time does not give its value");
                check(same_bits(*evaluate_keys(keys, keys.front().time - Time{1}), keys.front().value) &&
                        same_bits(*evaluate_keys(keys, Time{-time_limit}), keys.front().value), "before the first key");
                check(same_bits(*evaluate_keys(keys, keys.back().time + Time{1}), keys.back().value) &&
                        same_bits(*evaluate_keys(keys, Time{time_limit}), keys.back().value), "after the last key");
            }
            // Three keys at one time step to the last of them from that time on, whatever their interpolations.
            const std::vector<Key> triple{{Time{0}, 0}, {Time{10}, 1, Interpolation::Bezier},
                    {Time{10}, 2, Interpolation::Constant}, {Time{10}, 3}, {Time{20}, 4}};
            check(*evaluate_keys(triple, Time{9}) == 0.9 && *evaluate_keys(triple, Time{10}) == 3 &&
                    *evaluate_keys(triple, Time{15}) == 3.5, "three keys at one time");
        }},
        {"linear_is_monotone_even_far_apart", [] {
            constexpr auto largest = std::numeric_limits<double>::max();
            const std::vector<std::pair<double, double>> ends = {{0, 1}, {1, 0}, {0.1, 0.3}, {-1e300, 1e300},
                    {-largest, largest}, {largest, -largest}, {largest, largest}, {5, 5}, {1e-300, 2e-300}};
            std::mt19937_64 random(1);
            std::uniform_int_distribution<std::int64_t> any_time(-time_limit, time_limit);
            for (const auto& [from, to] : ends) {
                // Keys at both ends of the evaluated range, 2^53 flicks apart.
                const std::vector<Key> keys{{Time{-time_limit}, from}, {Time{time_limit}, to}};
                std::vector<std::int64_t> times = {-time_limit, -time_limit + 1, -1, 0, 1, time_limit - 1, time_limit};
                for (int i = 0; i < 4000; ++i) times.push_back(any_time(random));
                std::sort(times.begin(), times.end());
                double previous = from;
                for (const auto t : times) {
                    const auto value = *evaluate_keys(keys, Time{t});
                    check(std::isfinite(value), "a linear value is not finite");
                    check(to >= from ? value >= previous : value <= previous, "linear is not monotone");
                    previous = value;
                }
                check(same_bits(previous, to), "the far key moved");
            }
            check(*evaluate_keys({{Time{-time_limit}, 0}, {Time{time_limit}, 1}}, Time{0}) == 0.5, "the far midpoint");
            check(*evaluate_keys({{Time{-time_limit}, 5}, {Time{time_limit}, 5}}, Time{12345}) == 5, "a flat segment");
        }},
        {"bezier_follows_its_handles", [] {
            // Handles a third of the way along a straight line reproduce the line.
            Key a{Time{0}, 2, Interpolation::Bezier, Time{0}, Time{100}, 0, 1};
            Key b{Time{300}, 5, Interpolation::Linear, Time{-100}, Time{0}, -1, 0};
            for (std::int64_t t = 0; t <= 300; ++t)
                check(std::abs(*evaluate_keys({a, b}, Time{t}) - (2 + 3.0 * double(t) / 300)) < 1e-9,
                        "line handles do not give the line");
            // Flat handles of different lengths ease from one value to the next, monotone in time.
            const std::int64_t span = 3'000'000'000;
            a = {Time{0}, 0, Interpolation::Bezier, Time{0}, Time{span / 3}, 0, 0};
            b = {Time{span}, 1, Interpolation::Linear, Time{-span * 2 / 3}, Time{0}, 0, 0};
            double previous = 0;
            for (std::int64_t t = 0; t <= span; t += span / 3000) {
                const auto value = *evaluate_keys({a, b}, Time{t});
                check(value >= previous - 1e-12 && value <= 1 + 1e-12, "an ease is not monotone");
                previous = value;
            }
            // Crossed handles, each reaching the other key: time stays monotone in the curve, so the solve holds.
            a.right_time = Time{span};
            b.left_time = Time{-span};
            for (std::int64_t t = 0; t <= span; t += span / 3000) {
                const auto value = *evaluate_keys({a, b}, Time{t});
                check(std::isfinite(value) && value >= -1e-12 && value <= 1 + 1e-12, "crossed handles");
            }
            check(*evaluate_keys({a, b}, Time{0}) == 0 && *evaluate_keys({a, b}, Time{span}) == 1, "crossed ends");
            // Keys at both ends of the range with handles far beyond it.
            a = {Time{-time_limit}, -1, Interpolation::Bezier, Time{0}, Time{int64_max}, 0, 1};
            b = {Time{time_limit}, 1, Interpolation::Linear, Time{int64_min}, Time{0}, -1, 0};
            check(std::abs(*evaluate_keys({a, b}, Time{0})) < 1e-9, "a far symmetric bezier");
        }},
        {"keys_beyond_the_limit_are_ignored", [] {
            const std::vector<Key> keys{{Time{int64_min}, -100}, {Time{-time_limit - 1}, -50}, {Time{-time_limit}, 0},
                    {Time{time_limit}, 10}, {Time{time_limit + 1}, 50}, {Time{int64_max}, 100}};
            check(*evaluate_keys(keys, Time{-time_limit}) == 0 && *evaluate_keys(keys, Time{0}) == 5 &&
                    *evaluate_keys(keys, Time{time_limit}) == 10, "keys inside the limit");
            check(!evaluate_keys(keys, Time{time_limit + 1}) && !evaluate_keys(keys, Time{-time_limit - 1}) &&
                    !evaluate_keys(keys, Time{int64_max}) && !evaluate_keys(keys, Time{int64_min}),
                    "a time beyond the limit gave a value");
            const std::vector<Key> one_inside{{Time{int64_min}, -1}, {Time{7}, 3}, {Time{int64_max}, 1}};
            check(*evaluate_keys(one_inside, Time{-time_limit}) == 3 && *evaluate_keys(one_inside, Time{0}) == 3 &&
                    *evaluate_keys(one_inside, Time{time_limit}) == 3, "a key beyond the limit was held");
            const std::vector<Key> outside{{Time{int64_min}, -1}, {Time{-time_limit - 1}, 0, Interpolation::Bezier},
                    {Time{time_limit + 1}, 1}, {Time{int64_max}, 2}};
            for (const auto t : {int64_min, -time_limit - 1, -time_limit, std::int64_t(0), time_limit, int64_max})
                check(!evaluate_keys(outside, Time{t}), "keys beyond the limit gave a value");
        }},
        {"malformed_keys_stay_defined", [] {
            // Keys out of order still give a finite value at every time, and linear keys one within their range.
            std::mt19937 random(1);
            auto keys = random_keys(random, 200);
            std::shuffle(keys.begin(), keys.end(), random);
            std::uniform_int_distribution<std::int64_t> any_time(-6'000'000'000, 6'000'000'000);
            std::vector<Time> times = {Time{int64_min}, Time{-time_limit}, Time{0}, Time{time_limit}, Time{int64_max}};
            for (int i = 0; i < 4000; ++i) times.push_back(Time{any_time(random)});
            for (const auto& key : keys) times.push_back(key.time);
            for (const auto time : times) {
                const auto value = evaluate_keys(keys, time);
                check(within_time_limit(time) ? value && std::isfinite(*value) : !value, "keys out of order");
            }
            for (auto& key : keys) key.interpolation = Interpolation::Linear;
            for (const auto time : times) {
                const auto value = evaluate_keys(keys, time);
                check(!value || (*value >= -1000 && *value <= 1000), "linear keys out of order left their range");
            }
            // A non-finite value reaches only the segments beside its key.
            const auto nan = std::numeric_limits<double>::quiet_NaN();
            const auto infinity = std::numeric_limits<double>::infinity();
            const std::vector<Key> holes{{Time{0}, 0}, {Time{10}, nan}, {Time{20}, 2}, {Time{30}, 3},
                    {Time{40}, infinity}, {Time{50}, 5}};
            check(*evaluate_keys(holes, Time{0}) == 0 && std::isnan(*evaluate_keys(holes, Time{5})) &&
                    std::isnan(*evaluate_keys(holes, Time{10})) && std::isnan(*evaluate_keys(holes, Time{15})) &&
                    *evaluate_keys(holes, Time{20}) == 2 && *evaluate_keys(holes, Time{25}) == 2.5 &&
                    *evaluate_keys(holes, Time{30}) == 3 && !std::isfinite(*evaluate_keys(holes, Time{35})) &&
                    *evaluate_keys(holes, Time{40}) == infinity && !std::isfinite(*evaluate_keys(holes, Time{45})) &&
                    *evaluate_keys(holes, Time{50}) == 5, "a non-finite key value");
            // A non-finite handle value spoils its segment only, and the keys keep their values.
            Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, Time{10}, 0, infinity}, b{Time{30}, 1};
            check(!std::isfinite(*evaluate_keys({a, b}, Time{15})) && *evaluate_keys({a, b}, Time{0}) == 0 &&
                    *evaluate_keys({a, b}, Time{30}) == 1, "a non-finite handle value");
            // Handle times on the wrong side of their key are clamped to it, as are handles at int64's ends.
            const Key c{Time{0}, 0, Interpolation::Bezier, Time{5'000}, Time{-5'000}, 7, -7};
            const Key d{Time{100}, 1, Interpolation::Linear, Time{900}, Time{-900}, 3, 3};
            const Key e{Time{0}, 0, Interpolation::Bezier, Time{int64_min}, Time{int64_max}, 0, 1};
            const Key f{Time{100}, 1, Interpolation::Linear, Time{int64_min}, Time{int64_max}, -1, 0};
            for (std::int64_t t = 0; t <= 100; ++t)
                check(std::isfinite(*evaluate_keys({c, d}, Time{t})) && std::isfinite(*evaluate_keys({e, f}, Time{t})),
                        "a handle beyond its segment");
            check(*evaluate_keys({c, d}, Time{0}) == 0 && *evaluate_keys({c, d}, Time{100}) == 1, "clamped ends");
        }},
        {"lookup_cost_is_logarithmic", [] {
            // The same 50,000 lookups among 1,024 and 8,192 keys; a walk over the keys would cost eight times more.
            const auto ratio = cost_ratio([] { return lookups(1024, 50'000); }, [] { return lookups(8192, 50'000); });
            check(ratio < 3, "a lookup grows with the number of keys");
        }},
    });
}
