#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/document.hpp>

#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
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
    });
}
