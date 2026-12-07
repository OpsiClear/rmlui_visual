#include <rmlui_visual/transport.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rmlui_visual {

namespace {

bool valid(const SequenceRange& range) {
    return range.duration.flicks > 0 && within_time_limit(range.start) && within_time_limit(range.duration) &&
        within_time_limit(range.start + range.duration);
}

bool same(const SequenceRange& a, const SequenceRange& b) {
    return a.start == b.start && a.duration == b.duration && a.rate.numerator == b.rate.numerator &&
        a.rate.denominator == b.rate.denominator;
}

// The flicks of a non-negative number of seconds, rounded to the nearest flick and at most twice time_limit, so a
// playhead plus a gap never overflows.
std::int64_t elapsed_flicks(double seconds) {
    constexpr std::int64_t most = 2 * time_limit;
    if (seconds * double(flicks_per_second) >= double(most)) return most;
    return std::max<std::int64_t>(0, std::llround(seconds * double(flicks_per_second)));
}

}

bool Transport::exact_range() const { return range_ && exact(range_->rate); }

Time Transport::first_time() const { return range_->start; }

Time Transport::last_time() const {
    const auto end = range_->start + range_->duration;
    return exact(range_->rate) ? frame_start(end - Time{1}) : end - Time{1};
}

Time Transport::frame_start(Time time) const {
    // An exact rate gives every frame of a time within time_limit a time within it.
    const auto frame = frame_floor(time, range_->rate);
    const auto start = frame ? frame_time(*frame, range_->rate) : std::nullopt;
    return start ? std::max(range_->start, *start) : range_->start;
}

Time Transport::clamped(Time time) const {
    return std::clamp(time, range_->start, range_->start + range_->duration - Time{1});
}

void Transport::move_to(Time time) {
    if (time == playhead_) return;
    playhead_ = time;
    if (playing_) anchor_pending_ = true;
}

void Transport::set_range(std::optional<SequenceRange> range) {
    if (range && !valid(*range)) range.reset();
    if (!range) {
        range_.reset();
        playing_ = false;
        return;
    }
    if (range_ && same(*range_, *range)) return;
    range_ = range;
    if (!exact(range_->rate)) playing_ = false;
    if (playing_) anchor_pending_ = true;
    if (playhead_ < range_->start || playhead_ >= range_->start + range_->duration) playhead_ = range_->start;
}

const std::optional<SequenceRange>& Transport::range() const { return range_; }

Time Transport::playhead() const { return playhead_; }

bool Transport::playing() const { return playing_; }

bool Transport::loop() const { return loop_; }

void Transport::set_loop(bool loop) {
    if (loop_ && !loop && playing_ && !anchor_pending_) {
        const auto position = (anchor_time_ - range_->start).flicks + elapsed_flicks(last_seconds_ - anchor_seconds_);
        const auto remainder = position % range_->duration.flicks;
        // Keep the current frame and its elapsed fraction when the next advance finishes this pass.
        anchor_time_ = playhead_;
        anchor_seconds_ = last_seconds_ - double(remainder - (playhead_ - range_->start).flicks) /
            double(flicks_per_second);
    }
    loop_ = loop;
}

bool Transport::play(double now) {
    if (!exact_range()) return false;
    if (playing_) return true;
    if (!loop_ && playhead_ >= last_time()) playhead_ = first_time();
    playing_ = true;
    anchor_pending_ = !std::isfinite(now);
    anchor_seconds_ = last_seconds_ = now;
    anchor_time_ = playhead_;
    return true;
}

void Transport::pause() { playing_ = false; }

void Transport::stop() {
    playing_ = false;
    if (range_) playhead_ = first_time();
}

bool Transport::seek(Time time, bool snap) {
    if (!range_) return false;
    auto target = clamped(time);
    if (snap && exact(range_->rate)) target = frame_start(target);
    const auto before = playhead_;
    move_to(target);
    return playhead_ != before;
}

bool Transport::step(std::int64_t frames) {
    if (!exact_range()) return false;
    const auto& rate = range_->rate;
    // Frames of times within time_limit are far from the ends of int64, so the differences below do not overflow.
    auto current = *frame_floor(playhead_, rate);
    if (frames < 0 && playhead_ > frame_start(playhead_)) ++current;
    const auto first = *frame_floor(first_time(), rate), last = *frame_floor(last_time(), rate);
    std::int64_t target;
    if (frames < 0) target = frames <= first - current ? first : current + frames;
    else target = frames >= last - current ? last : current + frames;
    target = std::clamp(target, first, last);
    move_to(target == first ? first_time() : std::max(first_time(), *frame_time(target, rate)));
    return true;
}

bool Transport::first() {
    if (!exact_range()) return false;
    move_to(first_time());
    return true;
}

bool Transport::last() {
    if (!exact_range()) return false;
    move_to(last_time());
    return true;
}

bool Transport::advance(double now) {
    if (!playing_) return false;
    if (!std::isfinite(now)) return true;
    // A clock that runs backward, or a seek or a new range since the last advance, anchors again here.
    if (anchor_pending_ || now < last_seconds_) {
        anchor_seconds_ = last_seconds_ = now;
        anchor_time_ = playhead_;
        anchor_pending_ = false;
        return true;
    }
    last_seconds_ = now;
    const auto start = range_->start, duration = range_->duration;
    const auto position = (anchor_time_ - start).flicks + elapsed_flicks(now - anchor_seconds_);
    if (position < duration.flicks) {
        // Within the first pass the frame never lies before the anchor, which can sit inside a frame.
        playhead_ = std::max(anchor_time_, frame_start(start + Time{position}));
        return true;
    }
    if (!loop_) {
        playhead_ = std::max(playhead_, last_time());
        playing_ = false;
        return false;
    }
    playhead_ = frame_start(start + Time{position % duration.flicks});
    return true;
}

}
