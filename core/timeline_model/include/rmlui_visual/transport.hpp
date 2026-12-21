#pragma once

#include <rmlui_visual/animation.hpp>
#include <rmlui_visual/document.hpp>

#include <cstdint>
#include <optional>

namespace rmlui_visual {

// The range a sequence plays: [start, start + duration) at its frame rate.
struct SequenceRange {
    Time start, duration;
    FrameRate rate;
};

// The playhead and play state of one sequence. It is pure: the caller passes the clock's seconds, and nothing reads a
// clock. Playback is anchored: play() records the playhead and the clock, and each advance() computes the playhead
// from that anchor, never by adding up the steps between calls, so an hour of playback lands on exactly the frame an
// hour holds. While playing the playhead never moves backward, except where a loop wraps.
// A frame of an exact rate starts at frame_time() of its number; the first frame of the range starts at the range's
// start even when that lies inside a frame, and the last frame is the one that holds start + duration - 1 flick.
class Transport {
    std::optional<SequenceRange> range_;
    Time playhead_;
    bool playing_ = false, loop_ = true;
    double anchor_seconds_ = 0, last_seconds_ = 0;
    Time anchor_time_;
    // A seek or a new range while playing anchors again at the next advance(), which has the clock.
    bool anchor_pending_ = false;

    Time first_time() const;
    Time last_time() const;
    // The start of the frame that holds the time, never before the range's start. Exact rates only.
    Time frame_start(Time time) const;
    Time clamped(Time time) const;
    void move_to(Time time);

public:
    Transport() = default;
    // Paused at the playhead, without a range, until set_range() gives one.
    explicit Transport(Time playhead) : playhead_(playhead) {}
    // A new range keeps the playhead when it lies inside, else moves it to the start; none pauses. A range whose
    // duration is not positive, or whose start, duration or end lies beyond time_limit, counts as none. A rate that is
    // not exact keeps the range for seeks but pauses playback. While playing, a new range anchors playback again.
    void set_range(std::optional<SequenceRange> range);
    const std::optional<SequenceRange>& range() const;
    // Play and frame commands require a valid range with whole flicks per frame.
    bool exact_range() const;
    Time playhead() const;
    bool playing() const;
    bool loop() const;
    void set_loop(bool loop);
    // False, changing nothing, without a range or for an inexact rate. From the last frame without a loop, play starts
    // at the first frame. Playing already, it changes nothing and returns true.
    bool play(double now);
    void pause();
    // Pauses and moves to the start.
    void stop();
    // Clamps into [start, start + duration); with snap, moves to the frame that holds the time unless the rate is
    // inexact, and without it to the time itself. Returns whether the playhead moved; without a range it changes
    // nothing. While playing, playback continues from the new playhead.
    bool seek(Time time, bool snap = true);
    // False for an inexact rate or no range; clamps at the ends. A playhead inside a frame steps back to that frame's
    // start first.
    bool step(std::int64_t frames);
    bool first();
    bool last();
    // While playing: the playhead from the anchor, floored to a frame, wrapped by a loop or stopped on the last frame
    // without one. Returns whether it is still playing. A clock that runs backward anchors again where the playhead
    // is; a clock that does not move, or a time that is not finite, changes nothing; a gap of more than twice
    // time_limit counts as twice time_limit, so nothing overflows.
    bool advance(double now);
};

}
